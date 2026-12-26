#include <DxUi/Failure.h>

#include "DxUi.AccessibilityTextUnits.h"
#include "DxUi.Internal.h"
#include "DxUi.MotionPolicy.h"
#include "DxUi.RetainedCaches.h"
#include "DxUi.RichAccessibilityEpoch.h"
#include "DxUi.RichEditorAccessibilityAccess.h"
#include "DxUi.RichSemanticGeometry.h"
#include "DxUi.ScrollMotion.h"
#include "DxUi.TextWindow.h"
#include "Support/Diagnostics.h"
#include "Support/LiveResourceCount.h"
#include "Support/WindowMessages.h"
#include <DxUi/Embedded.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <numeric>
#include <optional>
#include <span>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include <UIAutomation.h>
#include <oleauto.h>
#include <wil/win32_helpers.h>

#pragma comment(lib, "uiautomationcore.lib")

namespace DxUi
{
struct EmbeddedAccessibilityAccess
{
    [[nodiscard]] static std::optional<std::vector<std::pair<size_t, size_t>>> SourceLines(const RichTextEditor& editor, const ControlHost& host)
    {
        if (! editor.LayoutIsCurrent(host))
            return std::nullopt;
        return editor.SourceVisualLineRangesFallible(host);
    }
    [[nodiscard]] static std::shared_ptr<const RichText::Detail::AccessibilityEpoch> RichSemanticEpoch(const RichTextEditor& editor) noexcept
    {
        return editor.AccessibilitySemanticEpoch();
    }
    [[nodiscard]] static uint64_t RichSemanticBindingRevision(const RichTextEditor& editor) noexcept
    {
        return editor.AccessibilityBindingRevision();
    }
    static void*& Target(ControlHost& host) noexcept
    {
        return host._embeddedAccessibilityTarget;
    }
    // The host's record marks (W8.2), or null before its first publication.
    [[nodiscard]] static Detail::AccessibilityRecordMarks* Marks(const ControlHost& host) noexcept
    {
        return host._accessibilityMarks.get();
    }
    // The host's frame schedule changed (a deferred geometry publication now needs a wake).
    static void FrameScheduleChanged(ControlHost& host) noexcept
    {
        host.OnFrameScheduleChanged();
    }
    [[nodiscard]] static Detail::AccessibilityRecordMarks& EnsureMarks(ControlHost& host)
    {
        if (! host._accessibilityMarks)
            host._accessibilityMarks =
                std::unique_ptr<Detail::AccessibilityRecordMarks, Detail::AccessibilityRecordMarksDeleter>(new Detail::AccessibilityRecordMarks{});
        return *host._accessibilityMarks;
    }
    [[nodiscard]] static AccessibilityRevisions Revisions(const ControlHost& host) noexcept
    {
        return {host._interactionRevision, host._hitRevision};
    }
    [[nodiscard]] static uint32_t UnreportedHitControls(const ControlHost& host) noexcept
    {
        return host._unreportedHitControls;
    }
    [[nodiscard]] static bool Coherent(const EmbeddedHost& host) noexcept
    {
        // Grid materialization reads prepared geometry, not cached surface pixels.
        // A paint-only selection change must not hide its still-coherent geometry. A pure check: a query never cancels a gesture.
        return host.PreparedGeometryIsCurrent();
    }
    // Whether the view's geometry is still that of its last preparation, at the size placement reports: a recorded update a
    // first request may build. A pure check, like Coherent.
    [[nodiscard]] static bool GeometryIsPreparedAt(const EmbeddedHost& host, const EmbeddedAccessibilityPlacement& placement) noexcept
    {
        return host.PreparedGeometryIsCurrent() && std::abs(placement.viewport.width - host._host._widthPx) <= 0.01 &&
               std::abs(placement.viewport.height - host._host._heightPx) <= 0.01;
    }

    // Who reports the focus move a window host just published; focusResolutions is how many calls of the fragment
    // root's GetFocus had begun once the snapshot was stored.
    //
    // The system raises a focus event when the window gains focus, and UI Automation answers it in one of two ways. It
    // asks a window it has not reported before with a call of GetFocus, on whatever thread, which reads the snapshot
    // published when the call runs. A window it has reported it answers without GetFocus: it asks the window's root
    // element whether it has the keyboard focus, and reports that element when it does and nothing when the focus is
    // inside a control. The click that activates a window moves focus in the same turn as the gain, before UI Automation
    // has acted on the event, so in a window UI Automation has asked before, the moved-to control is the host's to
    // announce: nothing else reports it. In a window it has never asked, the GetFocus call that answers the event comes
    // after the move and reports the moved-to element, so the host leaves the move to it.
    enum class FocusMoveReporter : uint8_t
    {
        Host,            // The host raises the focus change.
        SystemAtGain,    // Made inside OnSetFocus: the system's focus event for the gain reports it.
        SystemUnanswered // Made later in the gain's turn in a window no GetFocus call has begun on: the call that answers
                         // the system's focus event reads the moved-to element.
    };

    [[nodiscard]] static FocusMoveReporter ReporterOfFocusMove(const ControlHost& host, uint64_t focusResolutions) noexcept
    {
        if (host._focusGainTurn.gainingWindowFocus)
            return FocusMoveReporter::SystemAtGain;
        if (host.IsInFocusGainTurn() && focusResolutions == 0u)
            return FocusMoveReporter::SystemUnanswered;
        return FocusMoveReporter::Host;
    }

    static void CountFocusAnnouncement(ControlHost& host) noexcept
    {
        ++host._debugFocusAnnouncementCount;
    }

    static void CountFocusMoveLeftToSystem(ControlHost& host) noexcept
    {
        ++host._debugFocusMovesLeftToSystemCount;
    }

    // A gain begins while `focusResolutions` fragment-root GetFocus calls have begun.
    static void BeginFocusGain(ControlHost& host, uint64_t focusResolutions) noexcept
    {
        host._focusGainTurn.resolutions = focusResolutions;
        host._focusGainTurn.announced   = false;
    }

    // The host announced a focus move before the gain's turn ended (a move after the turn's 500 ms limit included), so
    // the end of the turn has nothing left to report.
    static void NoteFocusMoveAnnounced(ControlHost& host) noexcept
    {
        if (host._focusGainTurn.IsActive())
            host._focusGainTurn.announced = true;
    }

    // What the gain focused or restored reaches no client unless the host announces it: UI Automation had asked for the
    // window's focus before the gain began, so it answers the gain without asking, and the host announced no move of the
    // turn since.
    [[nodiscard]] static bool FocusGainIsUnreported(const ControlHost& host) noexcept
    {
        return host._focusGainTurn.resolutions != 0u && ! host._focusGainTurn.announced;
    }

    static void CountReactivationAnnouncement(ControlHost& host) noexcept
    {
        ++host._debugReactivationAnnouncementCount;
    }

    // `control`'s native text-input caret as TryReadNativeTextInputState reports it (clamped to the document), read in
    // place without copying or materializing the document; nullopt when the host's text-input cache is not that control's.
    // The length comes from the shared text, or from a rich editor's source revision when its text is not materialized.
    [[nodiscard]] static std::optional<size_t> NativeTextInputCaret(const ControlHost& host, const Control* control) noexcept
    {
        if (! control || control != host._nativeTextInputControl || ! host._nativeTextInputStateCacheValid)
            return std::nullopt;
        const size_t length = host._nativeTextInputCacheText || ! host._nativeTextInputCacheSource ? SharedTextView(host._nativeTextInputCacheText).size()
                                                                                                   : host._nativeTextInputCacheSource->Length();
        return (std::min)(host._nativeTextInputStateCache.caretIndex, length);
    }

    // `control`'s native text-input state without its document, and the document as the host's shared cache text (W8.3): what
    // TryReadNativeTextInputState reports, without its copy. False when the host's text-input cache is not that control's.
    [[nodiscard]] static bool TryReadNativeTextInputState(const ControlHost& host,
                                                          const Control* control,
                                                          NativeTextInputState& state,
                                                          SharedText& text) noexcept
    {
        if (! host.TryReadNativeTextInputStateWithoutText(control, state))
            return false;
        text = host.MaterializeNativeTextInputCacheText();
        return true;
    }

    // W10.3: the Grid's model as a row availability, or null for a model that is not one (the one test the readers of rows
    // make), and the texts that stand for a row whose content is not there: the pending-state text for a Pending row, the
    // failed-state text for a Failed one.
    [[nodiscard]] static IGridRowAvailability* GridRowAvailability(const Grid& grid) noexcept
    {
        return grid.RowAvailability();
    }
    [[nodiscard]] static std::wstring_view GridPendingStateText(const Grid& grid) noexcept
    {
        if (grid._rowState && ! grid._rowState->pendingStateText.empty())
            return grid._rowState->pendingStateText;
        return L"Loading";
    }
    [[nodiscard]] static std::wstring_view GridFailedStateText(const Grid& grid) noexcept
    {
        if (grid._rowState && ! grid._rowState->failedStateText.empty())
            return grid._rowState->failedStateText;
        return L"Unavailable";
    }
    // The same for a Tree (W10.3): its model as an ITreeRowAvailability, and the text that stands for a row in each state.
    [[nodiscard]] static ITreeRowAvailability* TreeRowAvailability(const Tree& tree) noexcept
    {
        return tree.RowAvailability();
    }
    [[nodiscard]] static std::wstring_view TreeRowStateText(const Tree& tree, ModelRowState state) noexcept
    {
        if (state == ModelRowState::Failed)
            return tree._rowState && ! tree._rowState->failedStateText.empty() ? std::wstring_view(tree._rowState->failedStateText) : L"Unavailable";
        return tree._rowState && ! tree._rowState->pendingStateText.empty() ? std::wstring_view(tree._rowState->pendingStateText) : L"Loading";
    }
};

Detail::AccessibilityKindTag::AccessibilityKindTag(Control& owner, AccessibilityControlKind kind) noexcept
{
    ControlModelQueryAccess::SetAccessibilityKind(owner, kind);
}

namespace
{
// Stage arguments before masking first-chance observation for the synchronous
// Windows UI Automation ABI call. Reentrant DxUi provider methods open their
// own scopes and therefore retain fatal observation for application callbacks.
template <typename Function, typename... Args> auto InvokeNativeUia(Function function, Args... args) noexcept
{
    return Failure::InvokeNative(function, args...);
}

constexpr PCWSTR kWindowHostPropName                                = kNativeAccessibilityTargetProperty;
constexpr uint32_t kAccessibilityMaxDepth                           = 16u;
constexpr DWORD kAccessibilityUiActionDispatchTimeoutMs             = 5000u;
constexpr LONG kAccessibilityRuntimeIdTreeItem                      = 1'001;
constexpr LONG kAccessibilityRuntimeIdGridRow                       = 1'002;
constexpr LONG kAccessibilityRuntimeIdGridCell                      = 1'003;
constexpr LONG kAccessibilityRuntimeIdGridHeader                    = 1'004;
constexpr LONG kAccessibilityRuntimeIdPasswordRevealButton          = 1'005;
constexpr LONG kAccessibilityRuntimeIdTabItem                       = 1'006;
constexpr size_t kAccessibilityMaxRuntimeIdValueCount               = kAccessibilityMaxDepth + 16u;
constexpr size_t kAccessibilityMaxMaterializedOffscreenSelectedRows = 256u;

class AccessibilityProvider;
class AccessibilityTextRangeProvider;
class RichSemanticElementProvider;
class RichAnnotationProvider;

struct ControlPath
{
    uint32_t depth = 0u;
    std::array<uint16_t, kAccessibilityMaxDepth> indices{};
};

enum class AccessibilityUiActionKind : uint8_t
{
    SetFocus,
    Invoke,
    Toggle,
    SetStringValue,
    SetRangeValue,
    Select,
    AddToSelection,
    RemoveFromSelection,
    Expand,
    Collapse,
    ExpandTextRangeToVisualLine,
    MoveTextRangeByVisualLine,
    MoveTextRangeEndpointByVisualLine,
    ResolveTextRangeBounds,
    ResolveTextRangeFromPoint,
    ScrollTextRangeIntoView,
    GetGridItem,
    ScrollIntoView,
};

// The characters one text-range call reads, and what keeps them alive (AccessibilityTextRangeProvider::ResolveText).
// Ownership rule, which every reader of `text` relies on:
// - `text` points into the controlAccessibleText of a record of the snapshot `owner` holds, or into the one copy of a field's
//   text a composition or conversion-target range made at creation (CopyRangeTextOverride), which `owner` then holds; either
//   way `owner` keeps the characters alive on whatever thread holds it. An empty view may have no owner.
// - A view is read only while the PinnedRangeText it came from is alive: a local of the provider call that resolved it; the
//   request of a call dispatched to the window's thread, which owns its copy for as long as that thread may run it, also
//   after the waiting caller has given up; or a range's text override, a member that owns its own text copy for the
//   range's life. A view is never stored or returned without its owner, and no range member pins a whole snapshot of a
//   window host (an embedded range already pins its creation snapshot, unchanged).
// - So the owner thread may publish a new snapshot, and the window may detach, while a UI Automation worker reads: the
//   published pointer moves on, and the old snapshot's characters stay valid until the last such reader lets go.
struct PinnedRangeText final
{
    std::shared_ptr<const void> owner;
    std::wstring_view text;
};

struct AccessibilityUiActionRequest
{
    AccessibilityProvider* provider                   = nullptr;
    AccessibilityTextRangeProvider* textRangeProvider = nullptr;
    RichSemanticElementProvider* semanticProvider     = nullptr;
    AccessibilityUiActionKind kind                    = AccessibilityUiActionKind::Invoke;
    std::wstring stringValue{};
    double numberValue                         = 0.0;
    size_t textRangeStart                      = 0u;
    size_t textRangeEnd                        = 0u;
    TextPatternRangeEndpoint textRangeEndpoint = TextPatternRangeEndpoint_Start;
    UiaPoint textRangePoint{};
    int textRangeMoveCount      = 0;
    int textRangeMoved          = 0;
    bool textRangeAlignToTop    = true;
    size_t textRangeResultStart = 0u;
    size_t textRangeResultEnd   = 0u;
    size_t textRangeTextLength  = 0u;
    // A dispatched line request's expected text, pinned by the request itself (see PinnedRangeText).
    PinnedRangeText textRangeExpectedText{};
    std::vector<D2D1_RECT_F> textRangeBoundsDip;
    float textRangeDipToPixelScale = 1.0f;
    ControlPath gridControlPath{};
    uint64_t gridControlIdentity           = 0u;
    const IGridModel* gridModelIdentity    = nullptr;
    uint64_t gridModelAssignmentGeneration = 0u;
    int gridRowIndex                       = -1;
    int gridColumnIndex                    = -1;
    uint64_t gridRowId                     = 0u;
    HRESULT result                         = static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
};

struct AccessibilityUiActionDispatch
{
    // MSVC Debug container proxies must use fallible construction so the
    // dispatch boundary can translate exhaustion to E_OUTOFMEMORY.
    AccessibilityUiActionDispatch() : request{.stringValue = std::wstring(0u, L' '), .textRangeBoundsDip = std::vector<D2D1_RECT_F>(0u)}
    {
    }
    AccessibilityUiActionDispatch(const AccessibilityUiActionDispatch&)            = delete;
    AccessibilityUiActionDispatch& operator=(const AccessibilityUiActionDispatch&) = delete;
    AccessibilityUiActionDispatch(AccessibilityUiActionDispatch&&)                 = delete;
    AccessibilityUiActionDispatch& operator=(AccessibilityUiActionDispatch&&)      = delete;

    AccessibilityUiActionRequest request;
    wil::com_ptr_nothrow<IRawElementProviderSimple> providerKeepAlive;
    wil::com_ptr_nothrow<ITextRangeProvider> textRangeProviderKeepAlive;
    wil::unique_event_nothrow completedEvent;

    enum class State : uint8_t
    {
        Pending,
        Taken,
        Abandoned,
    };
    std::atomic<State> state{State::Pending};
};

struct AccessibilityUiActionPayload
{
    AccessibilityUiActionPayload()                                               = default;
    AccessibilityUiActionPayload(const AccessibilityUiActionPayload&)            = delete;
    AccessibilityUiActionPayload& operator=(const AccessibilityUiActionPayload&) = delete;
    AccessibilityUiActionPayload(AccessibilityUiActionPayload&&)                 = delete;
    AccessibilityUiActionPayload& operator=(AccessibilityUiActionPayload&&)      = delete;

    ~AccessibilityUiActionPayload() noexcept
    {
        if (! dispatch)
        {
            return;
        }

        AccessibilityUiActionDispatch::State expected = AccessibilityUiActionDispatch::State::Pending;
        if (dispatch->state.compare_exchange_strong(
                expected, AccessibilityUiActionDispatch::State::Abandoned, std::memory_order_acq_rel, std::memory_order_acquire))
        {
            dispatch->request.result = HRESULT_FROM_WIN32(ERROR_CANCELLED);
        }
        if (dispatch->completedEvent)
        {
            static_cast<void>(::SetEvent(dispatch->completedEvent.get()));
        }
    }

    std::shared_ptr<AccessibilityUiActionDispatch> dispatch;
};

struct AccessibilityProviderCreationResult
{
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
};

struct AccessibilityProviderCreationPayload
{
    std::shared_ptr<AccessibilityProviderCreationResult> result;
};

#if DXUI_ENABLE_DIAGNOSTICS
std::atomic<HANDLE> g_accessibilityUiActionHandlerEnteredEvent{nullptr};
std::atomic<HANDLE> g_accessibilityUiActionHandlerReleaseEvent{nullptr};
std::atomic<HANDLE> g_accessibilityUiActionHandlerTakenEnteredEvent{nullptr};
std::atomic<HANDLE> g_accessibilityUiActionHandlerTakenReleaseEvent{nullptr};
std::atomic<HANDLE> g_accessibilityUiActionPostedEvent{nullptr};
std::atomic<DWORD> g_accessibilityUiActionDispatchTimeoutOverrideMs{0u};
std::atomic<uint32_t> g_accessibilityUiActionExecutionCount{0u};
std::atomic<uint64_t> g_accessibilitySnapshotBuildCount{0u};
// W8.2: every publication whole (the reference), and the verification of every incremental publication against a whole build.
std::atomic<bool> g_accessibilityWholePublicationForTest{false};
std::atomic<bool> g_accessibilityIncrementalVerificationForTest{false};
std::atomic<uint64_t> g_accessibilityIncrementalMismatchCount{0u};
std::atomic<uint64_t> g_accessibilityIncrementalVerificationCount{0u};
std::atomic<uint64_t> g_accessibilityPublicationCount{0u};
// Never reset by a test: what a test program's run verified in all (DebugGetAccessibilityIncrementalVerificationTotalsForTest).
std::atomic<uint64_t> g_accessibilityIncrementalVerificationTotal{0u};
std::atomic<uint64_t> g_accessibilityIncrementalMismatchTotal{0u};
thread_local std::wstring g_accessibilityFirstIncrementalMismatch;
thread_local std::wstring g_accessibilityFirstProgramMismatch;
thread_local HRESULT g_richAccessibilityFontFailure = S_OK;
thread_local size_t g_richAccessibilityFontFailureCount{};
std::atomic<size_t> g_accessibilityOffscreenSelectedRowMaterializationLimitOverride{0u};
thread_local bool g_accessibilityResolutionCounting       = false;
thread_local uint64_t g_accessibilityResolutionVisitCount = 0u;
struct AccessibilityMutationInterestOverrideForTest
{
    HWND hwnd                  = nullptr;
    uintptr_t attachmentCookie = 0u;
    std::optional<bool> interested;
};
thread_local AccessibilityMutationInterestOverrideForTest g_accessibilityMutationInterestOverride;
// -1 asks UiaClientsAreListening; 0 or 1 stands for its answer in the build gate (SystemClientsAreListening) only.
std::atomic<int> g_accessibilitySystemListenersOverride{-1};

// The window whose GetFocus calls a test holds, and the events it uses. The window is stored last when arming and first
// when clearing, so a call never meets events the test has not armed; the holders are the calls that met the gate.
std::atomic<HWND> g_accessibilityFocusResolutionGateWindow{nullptr};
std::atomic<HANDLE> g_accessibilityFocusResolutionGateEnteredEvent{nullptr};
std::atomic<HANDLE> g_accessibilityFocusResolutionGateReleaseEvent{nullptr};
std::atomic<uint32_t> g_accessibilityFocusResolutionGateHolders{0u};
std::atomic<bool> g_accessibilityFocusResolutionGateAfterSnapshot{false};
std::atomic<HWND> g_accessibilityPeerCreationGateWindow{nullptr};
std::atomic<HANDLE> g_accessibilityPeerCreationGateEnteredEvent{nullptr};
std::atomic<HANDLE> g_accessibilityPeerCreationGateReleaseEvent{nullptr};
std::atomic<uint32_t> g_accessibilityPeerCreationGateHolders{0u};
std::atomic<bool> g_accessibilityPeerCreationGateArmed{false};
std::atomic<ControlHost*> g_accessibilityPropertyDeliveryGateHost{nullptr};
std::atomic<HANDLE> g_accessibilityPropertyDeliveryGateEnteredEvent{nullptr};
std::atomic<HANDLE> g_accessibilityPropertyDeliveryGateReleaseEvent{nullptr};
std::atomic<uint32_t> g_accessibilityPropertyDeliveryGateHolders{0u};
std::atomic<bool> g_accessibilityPropertyDeliveryGateArmed{false};
std::atomic<bool> g_accessibilityPropertyDeliveryGateAfterScope{false};
struct AccessibilityPropertyRegistrationHookState final
{
    ControlHost* host                                 = nullptr;
    unsigned stage                                    = 0;
    AccessibilityPropertyRegistrationHookForTest hook = nullptr;
    void* context                                     = nullptr;
};
thread_local AccessibilityPropertyRegistrationHookState g_accessibilityPropertyRegistrationHook;
constexpr DWORD kAccessibilityFocusResolutionGateTimeoutMs = 5000u;

void NotifyAccessibilityPropertyRegistrationForTest(ControlHost* host, unsigned stage) noexcept
{
    const auto state = g_accessibilityPropertyRegistrationHook;
    if (state.hook && state.host == host && state.stage == stage)
    {
        g_accessibilityPropertyRegistrationHook = {};
        state.hook(state.context);
    }
}

// Test-only: while set, queued notifications are not handed to the thread-pool work item; the owner completes them with
// DebugCompletePendingAccessibilityNotificationsForTest at a point of its choosing (see the declaration).
std::atomic<bool> g_accessibilityNotificationDeliveryManualForTest{false};
[[nodiscard]] bool SubmitsAccessibilityNotificationWork() noexcept
{
    return ! g_accessibilityNotificationDeliveryManualForTest.load(std::memory_order_acquire);
}

void HoldAccessibilityPropertyDeliveryForTest(ControlHost* host, bool afterScope = false) noexcept
{
    if (! host || g_accessibilityPropertyDeliveryGateAfterScope.load(std::memory_order_acquire) != afterScope ||
        g_accessibilityPropertyDeliveryGateHost.load(std::memory_order_seq_cst) != host ||
        ! g_accessibilityPropertyDeliveryGateArmed.load(std::memory_order_acquire))
        return;
    g_accessibilityPropertyDeliveryGateHolders.fetch_add(1u, std::memory_order_seq_cst);
    const auto leave = wil::scope_exit([]() noexcept
    {
        g_accessibilityPropertyDeliveryGateHolders.fetch_sub(1u, std::memory_order_seq_cst);
        g_accessibilityPropertyDeliveryGateHolders.notify_all();
    });
    if (g_accessibilityPropertyDeliveryGateHost.load(std::memory_order_seq_cst) != host ||
        ! g_accessibilityPropertyDeliveryGateArmed.exchange(false, std::memory_order_acq_rel))
        return;
    const HANDLE enteredEvent = g_accessibilityPropertyDeliveryGateEnteredEvent.load(std::memory_order_acquire);
    const auto resetWitness   = wil::scope_exit([enteredEvent, afterScope]() noexcept
    {
        if (afterScope && enteredEvent)
            static_cast<void>(ResetEvent(enteredEvent));
    });
    if (enteredEvent)
        static_cast<void>(::SetEvent(enteredEvent));
    if (const HANDLE releaseEvent = g_accessibilityPropertyDeliveryGateReleaseEvent.load(std::memory_order_acquire))
        static_cast<void>(::WaitForSingleObject(releaseEvent, 20000u));
}

// Holds a call of `hwnd`'s GetFocus while a test has gated that window: sets the test's entered event and waits, bounded,
// for its release event. Dormant (two loads) otherwise.
void HoldFocusResolutionForTest(HWND hwnd, bool afterSnapshot = false) noexcept
{
    if (! hwnd || g_accessibilityFocusResolutionGateAfterSnapshot.load(std::memory_order_acquire) != afterSnapshot ||
        g_accessibilityFocusResolutionGateWindow.load(std::memory_order_seq_cst) != hwnd)
        return;
    // Registered before the window is read again and the events are used: clearing the gate stores the window first and
    // then waits for the calls registered, so the test's events outlive every use of them here.
    g_accessibilityFocusResolutionGateHolders.fetch_add(1u, std::memory_order_seq_cst);
    const auto leave = wil::scope_exit([]() noexcept
    {
        g_accessibilityFocusResolutionGateHolders.fetch_sub(1u, std::memory_order_seq_cst);
        g_accessibilityFocusResolutionGateHolders.notify_all();
    });
    if (g_accessibilityFocusResolutionGateWindow.load(std::memory_order_seq_cst) != hwnd)
        return;
    if (const HANDLE enteredEvent = g_accessibilityFocusResolutionGateEnteredEvent.load(std::memory_order_acquire))
        static_cast<void>(::SetEvent(enteredEvent));
    if (const HANDLE releaseEvent = g_accessibilityFocusResolutionGateReleaseEvent.load(std::memory_order_acquire))
        static_cast<void>(::WaitForSingleObject(releaseEvent, kAccessibilityFocusResolutionGateTimeoutMs));
}

// The records, slots and tree nodes that resolving a control examined on this thread. Dormant unless a test enables
// it, and per thread so that other threads' UI Automation calls neither add to it nor contend on it.
void CountAccessibilityResolutionVisits(size_t visited) noexcept
{
    if (g_accessibilityResolutionCounting)
    {
        g_accessibilityResolutionVisitCount += visited;
    }
}

// What a test runs after each selection event a host raises (DebugSetAccessibilitySelectionEventHookForTest). The context is
// stored before the hook and cleared after it. Dormant (one load) otherwise.
std::atomic<AccessibilitySelectionEventHookForTest> g_accessibilitySelectionEventHook{nullptr};
std::atomic<void*> g_accessibilitySelectionEventHookContext{nullptr};

void NotifySelectionEventRaisedForTest() noexcept
{
    if (const AccessibilitySelectionEventHookForTest hook = g_accessibilitySelectionEventHook.load(std::memory_order_acquire))
    {
        hook(g_accessibilitySelectionEventHookContext.load(std::memory_order_acquire));
    }
}

std::atomic<AccessibilityPropertyEventHookForTest> g_accessibilityPropertyEventHook{nullptr};
std::atomic<void*> g_accessibilityPropertyEventHookContext{nullptr};

void NotifyPropertyEventRaisedForTest(PROPERTYID propertyId) noexcept
{
    if (const AccessibilityPropertyEventHookForTest hook = g_accessibilityPropertyEventHook.load(std::memory_order_acquire))
        hook(propertyId, g_accessibilityPropertyEventHookContext.load(std::memory_order_acquire));
}

std::atomic<AccessibilityEventRecorderForTest> g_accessibilityEventRecorder{nullptr};
std::atomic<void*> g_accessibilityEventRecorderContext{nullptr};

[[nodiscard]] std::wstring DescribeVariantForTest(const VARIANT* value)
{
    if (! value)
        return {};
    switch (value->vt)
    {
        case VT_EMPTY: return L"-";
        case VT_BSTR: return value->bstrVal ? std::wstring(value->bstrVal, SysStringLen(value->bstrVal)) : std::wstring{};
        case VT_I4: return std::to_wstring(value->lVal);
        case VT_BOOL: return value->boolVal == VARIANT_TRUE ? L"true" : L"false";
        case VT_R8: return std::format(L"{:.6f}", value->dblVal);
        case VT_ARRAY | VT_R8:
            if (value->parray && SafeArrayGetDim(value->parray) == 1u)
            {
                LONG lower = 0, upper = -1;
                if (SUCCEEDED(SafeArrayGetLBound(value->parray, 1u, &lower)) && SUCCEEDED(SafeArrayGetUBound(value->parray, 1u, &upper)) && upper - lower == 3)
                {
                    const double* elems = nullptr;
                    if (SUCCEEDED(SafeArrayAccessData(value->parray, reinterpret_cast<void**>(const_cast<double**>(&elems)))) && elems)
                    {
                        const std::wstring formatted = std::format(L"[{:.1f},{:.1f},{:.1f},{:.1f}]", elems[0], elems[1], elems[2], elems[3]);
                        static_cast<void>(SafeArrayUnaccessData(value->parray));
                        return formatted;
                    }
                }
            }
            return L"r8[]";
        case VT_UNKNOWN: return L"element";
        default: return std::format(L"vt{}", static_cast<int>(value->vt));
    }
}

// Every event a publication raises (or, embedded, queues), with its sender's path and identity and its values, for a test
// that compares two runs event by event (W8.2). Dormant (one load) otherwise.
void RecordAccessibilityEventForTest(
    AccessibilityRaisedEventKindForTest kind, long id, const ControlPath* path, uint64_t identity, const VARIANT* oldValue, const VARIANT* newValue) noexcept
{
    const AccessibilityEventRecorderForTest recorder = g_accessibilityEventRecorder.load(std::memory_order_acquire);
    if (! recorder)
        return;
    try
    {
        AccessibilityRaisedEventForTest event;
        event.kind     = kind;
        event.id       = id;
        event.identity = identity;
        if (path)
            for (uint32_t level = 0u; level < path->depth; ++level)
                event.sender += std::format(L"/{}", path->indices[level]);
        event.oldValue = DescribeVariantForTest(oldValue);
        event.newValue = DescribeVariantForTest(newValue);
        recorder(event, g_accessibilityEventRecorderContext.load(std::memory_order_acquire));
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

[[nodiscard]] DWORD AccessibilityUiActionDispatchTimeoutMs() noexcept
{
    const DWORD timeoutOverride = g_accessibilityUiActionDispatchTimeoutOverrideMs.load(std::memory_order_acquire);
    return timeoutOverride != 0u ? timeoutOverride : kAccessibilityUiActionDispatchTimeoutMs;
}

[[nodiscard]] size_t AccessibilityOffscreenSelectedRowMaterializationLimit() noexcept
{
    const size_t limitOverride = g_accessibilityOffscreenSelectedRowMaterializationLimitOverride.load(std::memory_order_acquire);
    return limitOverride != 0u ? limitOverride : kAccessibilityMaxMaterializedOffscreenSelectedRows;
}

[[nodiscard]] std::wstring_view AccessibilityGridSnapshotPerfDetail() noexcept
{
    const size_t limitOverride = g_accessibilityOffscreenSelectedRowMaterializationLimitOverride.load(std::memory_order_acquire);
    if (limitOverride > kAccessibilityMaxMaterializedOffscreenSelectedRows)
    {
        return L"selection-baseline-unbounded";
    }
    if (limitOverride != 0u)
    {
        return L"selection-candidate-capped";
    }
    return L"selection";
}

void MaybeStallAccessibilityUiActionHandlerForTest() noexcept
{
    const HANDLE enteredEvent = g_accessibilityUiActionHandlerEnteredEvent.load(std::memory_order_acquire);
    const HANDLE releaseEvent = g_accessibilityUiActionHandlerReleaseEvent.load(std::memory_order_acquire);
    if (enteredEvent)
    {
        static_cast<void>(::SetEvent(enteredEvent));
    }
    if (releaseEvent)
    {
        static_cast<void>(::WaitForSingleObject(releaseEvent, AccessibilityUiActionDispatchTimeoutMs() + 2000u));
    }
}

void MaybeStallTakenAccessibilityUiActionHandlerForTest() noexcept
{
    const HANDLE enteredEvent = g_accessibilityUiActionHandlerTakenEnteredEvent.load(std::memory_order_acquire);
    const HANDLE releaseEvent = g_accessibilityUiActionHandlerTakenReleaseEvent.load(std::memory_order_acquire);
    if (enteredEvent)
    {
        static_cast<void>(::SetEvent(enteredEvent));
    }
    if (releaseEvent)
    {
        static_cast<void>(::WaitForSingleObject(releaseEvent, AccessibilityUiActionDispatchTimeoutMs() + 2000u));
    }
}
#else
[[nodiscard]] constexpr DWORD AccessibilityUiActionDispatchTimeoutMs() noexcept
{
    return kAccessibilityUiActionDispatchTimeoutMs;
}

[[nodiscard]] constexpr size_t AccessibilityOffscreenSelectedRowMaterializationLimit() noexcept
{
    return kAccessibilityMaxMaterializedOffscreenSelectedRows;
}

[[nodiscard]] constexpr std::wstring_view AccessibilityGridSnapshotPerfDetail() noexcept
{
    return L"selection";
}

constexpr void CountAccessibilityResolutionVisits(size_t) noexcept
{
}

constexpr void HoldFocusResolutionForTest(HWND, bool = false) noexcept
{
}

constexpr void NotifySelectionEventRaisedForTest() noexcept
{
}

constexpr void NotifyPropertyEventRaisedForTest(PROPERTYID) noexcept
{
}

constexpr void RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest, long, const ControlPath*, uint64_t, const VARIANT*, const VARIANT*) noexcept
{
}

constexpr void HoldAccessibilityPropertyDeliveryForTest(ControlHost*, bool = false) noexcept
{
}
constexpr void NotifyAccessibilityPropertyRegistrationForTest(ControlHost*, unsigned) noexcept
{
}
constexpr bool SubmitsAccessibilityNotificationWork() noexcept
{
    return true;
}
#endif

// W8.3: the record reads before W8.3, for a test that shows its gate failing on them (DebugSetAccessibilityLegacyRecordReadsForTest).
#if DXUI_ENABLE_DIAGNOSTICS
std::atomic<bool> g_accessibilityLegacyRecordReadsForTest{false};
[[nodiscard]] bool AccessibilityLegacyRecordReads() noexcept
{
    return g_accessibilityLegacyRecordReadsForTest.load(std::memory_order_relaxed);
}
#else
[[nodiscard]] constexpr bool AccessibilityLegacyRecordReads() noexcept
{
    return false;
}
#endif

// The library control classes UI Automation tells apart, by the kind their constructors record (W8.3): the kinds a class
// and the classes derived from it in the library carry, first to last (Detail::AccessibilityControlKind keeps each family
// contiguous). A class derived outside the library carries the kind of the library class it derives from.
template <typename T> struct AccessibilityKindRange;
#define DXUI_ACCESSIBILITY_KIND_RANGE(Type, First, Last)                                                                                                       \
    template <> struct AccessibilityKindRange<Type>                                                                                                            \
    {                                                                                                                                                          \
        static constexpr Detail::AccessibilityControlKind first = Detail::AccessibilityControlKind::First;                                                     \
        static constexpr Detail::AccessibilityControlKind last  = Detail::AccessibilityControlKind::Last;                                                      \
    };
DXUI_ACCESSIBILITY_KIND_RANGE(Label, Label, Label)
DXUI_ACCESSIBILITY_KIND_RANGE(Button, Button, RadioButton)
DXUI_ACCESSIBILITY_KIND_RANGE(Toggle, Toggle, Checkbox)
DXUI_ACCESSIBILITY_KIND_RANGE(Checkbox, Checkbox, Checkbox)
DXUI_ACCESSIBILITY_KIND_RANGE(RadioButton, RadioButton, RadioButton)
DXUI_ACCESSIBILITY_KIND_RANGE(RadioButtons, RadioButtons, RadioButtons)
DXUI_ACCESSIBILITY_KIND_RANGE(ProgressBar, ProgressBar, ProgressBar)
DXUI_ACCESSIBILITY_KIND_RANGE(PageIndicator, PageIndicator, PageIndicator)
DXUI_ACCESSIBILITY_KIND_RANGE(ThroughputGraph, ThroughputGraph, ThroughputGraph)
DXUI_ACCESSIBILITY_KIND_RANGE(Slider, Slider, Slider)
DXUI_ACCESSIBILITY_KIND_RANGE(TabControl, TabControl, TabControl)
DXUI_ACCESSIBILITY_KIND_RANGE(ColorSwatch, ColorSwatch, ColorSwatch)
DXUI_ACCESSIBILITY_KIND_RANGE(RichTextEditor, RichTextEditor, RichTextEditor)
DXUI_ACCESSIBILITY_KIND_RANGE(TextField, TextField, TextField)
DXUI_ACCESSIBILITY_KIND_RANGE(ComboBox, ComboBox, ComboBox)
DXUI_ACCESSIBILITY_KIND_RANGE(ScrollPanel, ScrollPanel, ScrollPanel)
DXUI_ACCESSIBILITY_KIND_RANGE(Tree, Tree, Tree)
DXUI_ACCESSIBILITY_KIND_RANGE(Grid, Grid, Grid)
DXUI_ACCESSIBILITY_KIND_RANGE(Splitter, Splitter, Splitter)
DXUI_ACCESSIBILITY_KIND_RANGE(Expander, Expander, Expander)
#undef DXUI_ACCESSIBILITY_KIND_RANGE

// `control` as a T when it is one (a T or a class derived from it), else null: what dynamic_cast answers, from the kind its
// constructor recorded (W8.3). A build of a 10,000-control window made about 10^5 casts this way before.
template <typename T, typename C> [[nodiscard]] auto AccessibilityAs(C* control) noexcept -> std::conditional_t<std::is_const_v<C>, const T*, T*>
{
    static_assert(std::is_base_of_v<Control, T> && std::is_base_of_v<Control, std::remove_const_t<C>>);
    using Result      = std::conditional_t<std::is_const_v<C>, const T*, T*>;
    using Base        = std::conditional_t<std::is_const_v<C>, const Control*, Control*>;
    const Base erased = control;
    if (AccessibilityLegacyRecordReads())
    {
        ++Detail::Work().accessibility.dynamicCasts;
        return dynamic_cast<Result>(erased);
    }
    if (! erased)
        return nullptr;
    const Detail::AccessibilityControlKind kind = ControlModelQueryAccess::AccessibilityKind(*erased);
    return kind >= AccessibilityKindRange<T>::first && kind <= AccessibilityKindRange<T>::last ? static_cast<Result>(erased) : nullptr;
}

[[nodiscard]] bool AreControlPathsEqual(const ControlPath& left, const ControlPath& right) noexcept
{
    if (left.depth != right.depth)
    {
        return false;
    }

    for (uint32_t index = 0u; index < left.depth; ++index)
    {
        if (left.indices[index] != right.indices[index])
        {
            return false;
        }
    }
    return true;
}

enum class AccessibilityFragmentKind : uint8_t
{
    Root,
    Control,
    TreeItem,
    GridHeader,
    GridRow,
    GridCell,
    TextFieldPasswordRevealButton,
    // A TabControl's tab, named by its stable id in the gridRowId fields (an item id within its control, as for a row).
    TabItem,
};

struct AccessibilityFocusedFragmentSnapshot
{
    AccessibilityFragmentKind kind = AccessibilityFragmentKind::Control;
    ControlPath path{};
    size_t treeVisibleIndex = 0u;
    uint64_t treeItemId     = 0u;
    uint64_t gridRowId      = 0u;
};

// A fragment's bounding rectangle (W8.3: container-relative). `hitRectDip` is in the content coordinates of the scroll scope
// the fragment lies in, as its control reports it, before any scroll offset or viewport clip; the window rectangle is resolved
// when it is read (ResolveAccessibilityHitRect), from the scope's context. So a scroll changes its scope's context alone.
struct AccessibilityPointHitSnapshot
{
    AccessibilityFragmentKind kind = AccessibilityFragmentKind::Control;
    ControlPath path{};
    D2D1_RECT_F hitRectDip  = D2D1::RectF();
    size_t treeVisibleIndex = 0u;
    uint64_t gridRowId      = 0u;
    size_t gridColumnIndex  = 0u;
    uint32_t scope          = 0u; // the scroll scope `hitRectDip` is relative to
    uint32_t gate           = 0u; // a ScrollPanel's own rectangle: its content's scope, which must be on screen too (0: none)
};

// `transformDip` takes a scope's rectangles to window coordinates: a translation (the scroll offsets around it) until a render
// transform (W5.3) joins it, whose rectangles then resolve to the boxes of their transformed corners.
struct AccessibilityPointHitBuildContext
{
    D2D1_MATRIX_3X2_F transformDip = D2D1::Matrix3x2F::Identity();
    std::optional<D2D1_RECT_F> clipRectDip;
};

// A scroll scope (W8.3): the content of a ScrollPanel. Scope 0 is the window. A scope's context takes its content to window
// coordinates and clips it by every viewport it is drawn through; a scope that is not shown (its viewport clipped out) shows
// nothing. An overlay scope is a PopupLayer's content: the overlay pass draws it with the offsets of the ScrollPanels around
// it but through none of their viewports, so its context translates and does not clip, and it shows while it is drawn.
// Rectangles inside a scope are kept relative to it, so a scroll recomputes the contexts and shares every rectangle.
struct AccessibilityScrollScope
{
    ControlPath path{}; // the ScrollPanel's (the PopupLayer's), by which the owner finds it again on a scroll
    uint32_t parent = 0u;
    bool shown      = true;
    bool overlay    = false;
    bool effects    = false; // a control's render effects (W5.3): its transform and clip, about its own subtree
    AccessibilityPointHitBuildContext context{};
};

// A Label with a mnemonic target (W8.3), indexed by its target, then in tree order (`order`: the position of the visible
// control the count pass met it at, in the high half, and its position inside a deferred subtree, in the low half). Read on
// the owner thread only, while the label is alive.
struct AccessibilityLabelLink
{
    uintptr_t target   = 0u;
    const Label* label = nullptr;
    std::weak_ptr<int> lifetime;
    uint64_t order = 0u;
};

// A subtree the count pass does not enter (W8.3): below a hidden control, or a path too wide for a record. Its labels join
// the index only when a record's name looks a label up (CompleteAccessibilityLabelIndex), so a build whose records are all
// named reads nothing below a hidden control.
struct AccessibilityDeferredLabelRoot
{
    const Control* control = nullptr;
    std::weak_ptr<int> lifetime;
    uint32_t depth = 0u;
    uint64_t order = 0u;
};

// The label index a build looks names up in (W8.3). A whole build's is its snapshot's own, completed on its first lookup
// when the count pass deferred subtrees; a successor's is the previous generation's, and a lookup in it while incomplete
// makes the publication whole (`incompleteMet`).
struct AccessibilityLabelIndexBuild
{
    std::vector<AccessibilityLabelLink>* building = nullptr; // whole build only
    std::vector<AccessibilityDeferredLabelRoot> deferred;
    bool complete      = true;
    bool incompleteMet = false;
};

struct AccessibilityTreeItemSnapshotRecord
{
    size_t visibleIndex = 0u;
    uint64_t itemId     = 0u;
    std::wstring text;
    std::wstring badgeText;
    size_t depth     = 0u;
    bool hasChildren = false;
    bool expanded    = false;
    // W10.3: the model reported the row Pending or Failed; its name and status are the Tree's text for that state.
    bool notReady = false;
};

struct AccessibilityTabItemSnapshotRecord
{
    uint64_t tabId = 0u;
    std::wstring title;
};

struct AccessibilityGridHeaderSnapshotRecord
{
    size_t columnIndex = 0u;
    std::wstring gridHeaderName;
};

struct AccessibilityGridRowSnapshotRecord
{
    size_t rowIndex = 0u;
    uint64_t rowId  = 0u;
    std::wstring gridRowAccessibleName;
    bool gridRowPending = false; // W10.3: the model reported the row Pending or Failed; its name is the pending-state text
    bool gridRowFailed  = false; // W10.3: of those, Failed; its name is the failed-state text instead
};

struct AccessibilityGridCellStateSnapshotRecord
{
    size_t rowIndex                     = 0u;
    uint64_t rowId                      = 0u;
    size_t columnIndex                  = 0u;
    CONTROLTYPEID gridCellControlTypeId = UIA_TextControlTypeId;
    std::wstring gridCellAccessibleText;
    std::wstring gridCellHelpText;
    bool gridCellEnabled            = false;
    bool gridCellChecked            = false;
    bool gridCellSupportsToggle     = false;
    bool gridCellSupportsValue      = false;
    bool gridCellSupportsRangeValue = false;
    bool gridCellPending            = false; // W10.3: not read; no Name, no pattern, the pending-state text as ItemStatus
    bool gridCellFailed             = false; // W10.3: of those, a Failed row's: the failed-state text as ItemStatus instead
    double gridCellRangeValue       = 0.0;
};

// W10.3: a cell of a row the model reports Pending or Failed, read from nothing: no Name, no Toggle, Value or RangeValue
// pattern (what its column would offer is unknown without its content), and the pending-state text as its ItemStatus, or
// the failed-state text for a Failed row.
[[nodiscard]] AccessibilityGridCellStateSnapshotRecord MakePendingGridCellRecord(size_t rowIndex, uint64_t rowId, size_t columnIndex, bool failed) noexcept
{
    return AccessibilityGridCellStateSnapshotRecord{
        .rowIndex = rowIndex, .rowId = rowId, .columnIndex = columnIndex, .gridCellEnabled = true, .gridCellPending = true, .gridCellFailed = failed};
}

// W10.3: the states of rows asked in increasing order, one GetRowRun per run of rows that share a state.
struct GridRowStateCursor
{
    const IGridRowAvailability* availability = nullptr;
    size_t first                             = 0u;
    size_t end                               = 0u;
    ModelRowState state                      = ModelRowState::Ready;

    // Whether the row's content is not there (Pending or Failed); `maxCount` bounds the run asked for. False, with no call,
    // without an availability.
    [[nodiscard]] bool IsPending(size_t row, size_t maxCount) noexcept
    {
        if (! availability)
            return false;
        if (row < first || row >= end)
        {
            const size_t asked    = (std::max)(maxCount, size_t{1u});
            const ModelRowRun run = availability->GetRowRun(row, asked);
            // As the paint's cursor: a run longer than asked is cut to what was asked, so it never covers a later row it
            // was not asked about (a selected row far below the view).
            const size_t count = std::clamp(run.count, size_t{1u}, asked);
            first              = row;
            end                = count > SIZE_MAX - row ? SIZE_MAX : row + count;
            state              = run.state;
        }
        return state != ModelRowState::Ready;
    }
};

struct TextRangeSpan
{
    size_t start = 0u;
    size_t end   = 0u;
};

// Optional data belongs only to a semantic editor. Menus/trees/grids do not pay
// for extra strings, vector proxies or one rectangle per rich semantic element.
struct AccessibilityRichAnnotation
{
    RichText::MarkdownRange source;
    RichTextAnnotationKind kind{};
    std::optional<D2D1_RECT_F> bounds;
};
struct AccessibilityAnnotationTypes
{
    RichText::MarkdownRange source;
    unsigned mask{};
};
struct AccessibilityRichTextSnapshot
{
    AccessibilityRichTextSnapshot(std::shared_ptr<const RichText::SemanticDocument> source,
                                  std::shared_ptr<const RichText::Detail::AccessibilityEpoch> currentEpoch,
                                  uint64_t capturedRevision,
                                  uint64_t capturedBinding)
        : document(std::move(source)),
          epoch(std::move(currentEpoch)),
          bounds(0u),
          copyBounds(0u),
          underlinedLinks(0u),
          annotations(0u),
          annotationTypes(0u),
          formatRuns(0u),
          bodyFont(0u, L' '),
          codeFont(0u, L' '),
          copyName(0u, L' '),
          semanticRevision(capturedRevision),
          bindingRevision(capturedBinding)
    {
    }
    std::shared_ptr<const RichText::SemanticDocument> document;
    std::shared_ptr<const RichText::Detail::AccessibilityEpoch> epoch;
    std::vector<std::optional<D2D1_RECT_F>> bounds, copyBounds;
    std::vector<RichText::MarkdownRange> underlinedLinks;
    std::vector<AccessibilityRichAnnotation> annotations;
    std::vector<AccessibilityAnnotationTypes> annotationTypes;
    std::vector<RichText::StyleRun> formatRuns;
    [[nodiscard]] RichText::RecordSequence<RichText::StyleRun> SourceFormats() const noexcept
    {
        return formatRuns.empty() ? document->SourceRuns()
                                  : RichText::RecordSequence<RichText::StyleRun>(
                                        formatRuns.data(), formatRuns.size(), &RichText::Detail::ContiguousReader<RichText::StyleRun>);
    }
    std::wstring bodyFont, codeFont, copyName;
    bool externalLinkActivationEnabled = false;
    bool readOnlyTasksInteractive      = false;
    double fontSizePoints              = 0.0;
    double codeFontSizePoints          = 0.0;
    double headingScaleStep            = 0.15;
    std::array<float, 6> headingFontSizeDip{};
    uint64_t semanticRevision;
    uint64_t bindingRevision;
    [[nodiscard]] bool IsCurrent() const noexcept
    {
        return epoch && semanticRevision == epoch->revision.load(std::memory_order_acquire);
    }
};
struct RadioGroupSnapshot
{
    std::vector<ControlPath> childPaths    = std::vector<ControlPath>(0u);
    std::vector<ControlPath> selectedPaths = std::vector<ControlPath>(0u);
};
// Text a record publishes (W8.3): a text control's own immutable buffer, shared with the control and with every generation
// that holds the record, never a copy of it (SharedText, DxUi.Internal.h). Text the library composes for a record (a combo
// box's displayed item, a rich editor's source) is one buffer of its own. Never null once assigned; reads as empty otherwise.
class AccessibilityRecordText final
{
public:
    AccessibilityRecordText() = default;
    explicit AccessibilityRecordText(SharedText text) noexcept : _text(std::move(text))
    {
    }
    [[nodiscard]] std::wstring_view View() const noexcept
    {
        return SharedTextView(_text);
    }
    operator std::wstring_view() const noexcept
    {
        return View();
    }
    [[nodiscard]] size_t size() const noexcept
    {
        return View().size();
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return View().empty();
    }
    [[nodiscard]] const wchar_t* data() const noexcept
    {
        return View().data();
    }
    [[nodiscard]] wchar_t operator[](size_t index) const noexcept
    {
        return View()[index];
    }
    [[nodiscard]] const SharedText& Shared() const noexcept
    {
        return _text;
    }
    // The heap bytes this record keeps alive beyond what its control already holds: none for a borrowed buffer.
    [[nodiscard]] bool SharesBufferOf(const SharedText& other) const noexcept
    {
        return _text && _text == other;
    }
    [[nodiscard]] friend bool operator==(const AccessibilityRecordText& left, const AccessibilityRecordText& right) noexcept
    {
        return SharedTextEquals(left._text, right._text);
    }
    [[nodiscard]] friend bool operator==(const AccessibilityRecordText& left, std::wstring_view right) noexcept
    {
        return SharedTextEquals(left._text, right);
    }

private:
    SharedText _text;
};

// The parts of a record that only some controls have (W8.3). A record holds a pointer to each part its control has, so the
// record of a label, a button or a check box carries none of them: its hot core. Like the record, a part is written only
// while its record is being built, and is then shared by every generation that holds the record.
struct AccessibilityTextRecord
{
    AccessibilityRecordText controlAccessibleText;
    size_t controlTextSelectionStart = 0u;
    size_t controlTextSelectionEnd   = 0u;
    size_t controlTextCaretIndex     = 0;
    std::optional<std::pair<size_t, size_t>> controlTextVisibleRange;
    // Shared immutable semantic/source-format data. A pending or failed layout
    // publishes no semantic document; source TextPattern remains available.
    std::shared_ptr<const AccessibilityRichTextSnapshot> controlRichText;
    std::vector<D2D1_RECT_F> controlTextSelectionBoundsDip;
    std::optional<size_t> controlTextCompositionStart;
    std::optional<size_t> controlTextCompositionEnd;
    std::optional<size_t> controlTextConversionTargetStart;
    std::optional<size_t> controlTextConversionTargetEnd;
    bool passwordRevealButtonEnabled = false;
    std::wstring passwordRevealButtonAccessibleName;
};
struct AccessibilityRangeRecord
{
    double controlRangeValue       = 0.0;
    double controlRangeMinimum     = 0.0;
    double controlRangeMaximum     = 0.0;
    double controlRangeSmallChange = 0.0;
    double controlRangeLargeChange = 0.0;
};
struct AccessibilityGridRecord
{
    bool gridCanSelectMultiple             = false;
    bool gridIsEnabled                     = false;
    size_t gridRowCount                    = 0u;
    size_t gridColumnCount                 = 0u;
    const IGridModel* gridModelIdentity    = nullptr;
    uint64_t gridModelAssignmentGeneration = 0u;
    std::vector<AccessibilityGridHeaderSnapshotRecord> gridHeaders;
    std::vector<AccessibilityGridRowSnapshotRecord> gridRows;
    std::vector<AccessibilityGridCellStateSnapshotRecord> gridCells;
    std::vector<size_t> gridVisibleColumns;
    // Every model column at its display position: a reorder moves headers, pixels and Ctrl+C, and UI Automation with them.
    std::vector<size_t> gridColumnDisplayOrder;
    std::vector<size_t> gridVisibleRows;
    std::vector<uint64_t> gridVisibleRowIds;
    std::vector<uint64_t> selectedGridRowIds;
    // W10.3: what a pending or failed row and its cells answer; empty for a model that is not an IGridRowAvailability.
    std::wstring gridPendingStateText;
    std::wstring gridFailedStateText; // W10.3: what a failed row and its cells answer instead
};
struct AccessibilityTreeRecord
{
    bool treeCanSelectMultiple  = false;
    bool treeIsEnabled          = false;
    size_t treeVisibleItemCount = 0u;
    // The tree's selected (focused) item. With multi-select it is the focused item, which need not be selected:
    // selectedTreeItemIds holds the selection, in visible order.
    std::optional<size_t> focusedTreeVisibleIndex;
    std::vector<uint64_t> selectedTreeItemIds;
    std::vector<AccessibilityTreeItemSnapshotRecord> treeItems;
    uint64_t treeBindingRevision = 0u;
    std::shared_ptr<const IPreparedTreeAccessibilityRows> preparedTreeRows;
};
// A TabControl's visible tabs in header order, and the selected one's id (0 for none).
struct AccessibilityTabRecord
{
    std::vector<AccessibilityTabItemSnapshotRecord> tabItems;
    uint64_t selectedTabId = 0u;
};

// One part of a record: read through Part() (an empty part when the record has none), written through Building() while the
// record is built, which makes the part on first use and never writes one another record holds.
template <typename T> class AccessibilityRecordPart final
{
public:
    [[nodiscard]] const T& Part() const noexcept
    {
        return _part ? *_part : kEmpty;
    }
    [[nodiscard]] T& Building()
    {
        if (! _part)
            _part = std::make_shared<T>();
        else if (_part.use_count() != 1)
            _part = std::make_shared<T>(*_part);
        return *_part;
    }
    [[nodiscard]] bool Present() const noexcept
    {
        return static_cast<bool>(_part);
    }

private:
    // The part a record without one reads, made when the program starts: Part(), on any thread, then never allocates (a
    // standard container allocates even when empty in Debug), so no read can meet an allocation failure.
    static inline const T kEmpty{};

    std::shared_ptr<T> _part;
};

struct AccessibilityControlNavigationSnapshot
{
    ControlPath path{};
    std::weak_ptr<int> controlLifetime;
    uint64_t controlIdentity    = 0;
    CONTROLTYPEID controlTypeId = UIA_TextControlTypeId;
    std::wstring controlAccessibleName;
    std::wstring controlAccessibleHelpText;
    std::wstring controlAccessibleItemStatus;
    uint64_t controlLabelIdentity = 0;
    bool controlRequiredForForm   = false;
    bool controlDataValidForForm  = true;
    std::wstring controlAutomationId;
    AccessibilityRecordText controlAccessibleValue;
    bool controlVisible            = false;
    bool controlEnabled            = false;
    bool controlFocusable          = false;
    bool controlHasFocus           = false;
    bool controlIsPassword         = false;
    bool controlSupportsInvoke     = false;
    bool controlSupportsToggle     = false;
    bool controlSupportsValue      = false;
    bool controlSupportsText       = false;
    bool controlSupportsText2      = false;
    bool controlSupportsRangeValue = false;
    bool controlSupportsSelection  = false;
    bool controlSupportsTable      = false;
    // A radio button: an item of its group's single selection, selected while it is checked.
    bool controlSupportsSelectionItem = false;
    bool controlSelectionItemSelected = false;
    bool controlValueReadOnly         = true;
    bool isGrid                       = false;
    bool isTree                       = false;
    bool isTabControl                 = false;
    bool hasPasswordRevealButton      = false;
    ToggleState controlToggleState    = ToggleState_Off;
    std::optional<bool> controlDisclosureExpanded;
    std::shared_ptr<const RadioGroupSnapshot> radioGroup;
    // A choice's place among its group's present choices (1-based) and their count; 0 when it belongs to no group. The
    // group exposes these values directly so a screen reader can report "2 of 3".
    size_t controlPositionInSet = 0u;
    size_t controlSizeOfSet     = 0u;
    // The parts only some controls have (W8.3).
    AccessibilityRecordPart<AccessibilityTextRecord> text;
    AccessibilityRecordPart<AccessibilityRangeRecord> range;
    AccessibilityRecordPart<AccessibilityGridRecord> grid;
    AccessibilityRecordPart<AccessibilityTreeRecord> tree;
    AccessibilityRecordPart<AccessibilityTabRecord> tabs;
    [[nodiscard]] const AccessibilityTextRecord& Text() const noexcept
    {
        return text.Part();
    }
    [[nodiscard]] AccessibilityTextRecord& BuildingText()
    {
        return text.Building();
    }
    [[nodiscard]] const AccessibilityRangeRecord& Range() const noexcept
    {
        return range.Part();
    }
    [[nodiscard]] AccessibilityRangeRecord& BuildingRange()
    {
        return range.Building();
    }
    [[nodiscard]] const AccessibilityGridRecord& Grid() const noexcept
    {
        return grid.Part();
    }
    [[nodiscard]] AccessibilityGridRecord& BuildingGrid()
    {
        return grid.Building();
    }
    [[nodiscard]] const AccessibilityTreeRecord& Tree() const noexcept
    {
        return tree.Part();
    }
    [[nodiscard]] AccessibilityTreeRecord& BuildingTree()
    {
        return tree.Building();
    }
    [[nodiscard]] const AccessibilityTabRecord& Tabs() const noexcept
    {
        return tabs.Part();
    }
    [[nodiscard]] AccessibilityTabRecord& BuildingTabs()
    {
        return tabs.Building();
    }
    [[nodiscard]] const std::shared_ptr<const RichText::SemanticDocument>& RichSemantic() const noexcept
    {
        // Historical data stays immutable for diffs and for a query already in
        // flight. Check HasCurrentRichSemantic at the query boundary; filtering
        // this pointer dynamically would race a later dereference on a UIA thread.
        static const std::shared_ptr<const RichText::SemanticDocument> empty;
        const auto& rich = Text().controlRichText;
        return rich ? rich->document : empty;
    }
    [[nodiscard]] uint64_t RichSemanticRevision() const noexcept
    {
        const auto& rich = Text().controlRichText;
        return rich ? rich->semanticRevision : 0u;
    }
    [[nodiscard]] bool HasCurrentRichSemantic() const noexcept
    {
        const auto& rich = Text().controlRichText;
        return rich && rich->document && rich->IsCurrent();
    }
};
// Size probe (W9.1, lowered by W8.3): the hot core of a record, measured on 2026-11-24, equal on x64 and ARM64; Debug STL
// containers add their proxies. A ratchet for the G13 memory budget (plan section 1); W9.7 holds a non-text record to 512 B.
#if _ITERATOR_DEBUG_LEVEL != 0
static_assert(sizeof(AccessibilityControlNavigationSnapshot) <= 408u, "the UI Automation record grew: lower memory first, or re-measure with the reason");
#else
static_assert(sizeof(AccessibilityControlNavigationSnapshot) <= 376u, "the UI Automation record grew: lower memory first, or re-measure with the reason");
#endif

// The display position of a model column, and the model column at a display position (the identity without an order).
[[nodiscard]] std::optional<size_t> GridDisplayIndexOfColumn(const AccessibilityControlNavigationSnapshot& record, size_t columnIndex) noexcept
{
    if (record.Grid().gridColumnDisplayOrder.empty())
        return columnIndex < record.Grid().gridColumnCount ? std::optional<size_t>{columnIndex} : std::nullopt;
    const auto found = std::ranges::find(record.Grid().gridColumnDisplayOrder, columnIndex);
    return found != record.Grid().gridColumnDisplayOrder.end()
               ? std::optional<size_t>{static_cast<size_t>(found - record.Grid().gridColumnDisplayOrder.begin())}
               : std::nullopt;
}

[[nodiscard]] std::optional<size_t> GridColumnAtDisplayIndex(const AccessibilityControlNavigationSnapshot& record, size_t displayIndex) noexcept
{
    if (record.Grid().gridColumnDisplayOrder.empty())
        return displayIndex < record.Grid().gridColumnCount ? std::optional<size_t>{displayIndex} : std::nullopt;
    return displayIndex < record.Grid().gridColumnDisplayOrder.size() ? std::optional<size_t>{record.Grid().gridColumnDisplayOrder[displayIndex]}
                                                                      : std::nullopt;
}

// A row's name joins its cells' texts in display order, as a sighted reader meets them.
template <typename TextOfColumn>
[[nodiscard]] std::wstring ComposeGridRowAccessibleName(const AccessibilityControlNavigationSnapshot& record, size_t columnCount, TextOfColumn&& textOfColumn)
{
    std::wstring name;
    for (size_t displayIndex = 0u; displayIndex < columnCount; ++displayIndex)
    {
        const std::optional<size_t> column = GridColumnAtDisplayIndex(record, displayIndex);
        if (! column || column.value() >= columnCount)
            continue;
        const std::wstring_view text = textOfColumn(column.value());
        if (text.empty())
            continue;
        if (! name.empty())
            name.append(L" | ");
        name.append(text);
    }
    return name;
}

struct AccessibilityNavigationTarget
{
    AccessibilityFragmentKind kind = AccessibilityFragmentKind::Root;
    ControlPath path{};
    uint64_t treeItemId    = 0u;
    uint64_t gridRowId     = 0u;
    size_t gridColumnIndex = 0u;
};

struct AccessibilityGridCellSnapshotRecord
{
    const AccessibilityControlNavigationSnapshot* controlRecord = nullptr;
    const AccessibilityGridCellStateSnapshotRecord* cellRecord  = nullptr;
    size_t rowIndex                                             = 0u;
    size_t columnIndex                                          = 0u;
};

// What a generation's standard-allocator block asks the heap for (W8.3, RetainedAccessibilitySnapshotBytes).
// MSVC's xmemory manually aligns requests of 4096 bytes or more on x86 and x64. ARM64 requests the original size.
// Debug iterator proxies are excluded from snapshot accounting.
[[nodiscard]] constexpr uint64_t AccessibilityAllocationBytes(uint64_t bytes) noexcept
{
#if defined(_M_IX86) || defined(_M_X64)
#if defined(_DEBUG)
    constexpr uint64_t header = 2u * sizeof(void*) + 31u;
#else
    constexpr uint64_t header = sizeof(void*) + 31u;
#endif
    return bytes >= 4096u ? bytes + header : bytes;
#else
    return bytes;
#endif
}
constexpr uint64_t kAccessibilitySharedCountsBytes = sizeof(void*) + 2u * sizeof(long);
[[nodiscard]] constexpr uint64_t AccessibilitySharedObjectBytes(uint64_t objectBytes) noexcept
{
    return kAccessibilitySharedCountsBytes + objectBytes;
}
[[nodiscard]] uint64_t AccessibilityStringBytes(const std::wstring& value) noexcept
{
    const auto* object = reinterpret_cast<const unsigned char*>(&value);
    const auto* data   = reinterpret_cast<const unsigned char*>(value.data());
    // A string's characters in its own object (the small-string buffer) own no allocation. std::less orders pointers into
    // different objects, which the built-in comparisons do not.
    constexpr std::less<const unsigned char*> before{};
    return ! before(data, object) && before(data, object + sizeof(std::wstring))
               ? 0u
               : AccessibilityAllocationBytes((uint64_t(value.capacity()) + 1u) * sizeof(wchar_t));
}
template <typename T> [[nodiscard]] uint64_t AccessibilityVectorBytes(const std::vector<T>& value) noexcept
{
    return AccessibilityAllocationBytes(uint64_t(value.capacity()) * sizeof(T));
}

// A hash table of record ordinals. The caller hashes a key; probing steps from the slot that hash picks (by growing
// strides, which visit every slot of a power-of-two table without the clusters that unit strides build) until the
// caller's test accepts a record (its whole key matches) or a slot is empty. It is sized once, to a power of two of at
// least four times its entries, when a snapshot is published and only read afterwards, so a lookup allocates nothing
// and examines a slot or two however many records the snapshot holds. Generations that keep the same records in the same
// places share one table (W8.2): copying an index copies a pointer.
class AccessibilityOrdinalIndex final
{
public:
    void Reserve(size_t entryCount)
    {
        const size_t slotCount = std::bit_ceil((std::max)(entryCount, size_t{1u}) * 4u);
        _table                 = std::make_shared<std::vector<uint32_t>>(slotCount, 0u);
        _mask                  = slotCount - 1u;
    }

    // Places the record unless the test accepts one placed on the way: the first record of a key is the one found. Only on a
    // table Reserve just made, which no published generation holds yet.
    template <typename Matches> void Place(uint64_t hash, uint32_t ordinal, const Matches& matches) noexcept
    {
        std::vector<uint32_t>& slots = *_table;
        size_t stride                = 0u;
        for (size_t slot = static_cast<size_t>(hash) & _mask;; slot = (slot + ++stride) & _mask)
        {
            if (slots[slot] == 0u)
            {
                slots[slot] = ordinal + 1u;
                return;
            }
            if (matches(slots[slot] - 1u))
            {
                return;
            }
        }
    }

    template <typename Matches> [[nodiscard]] std::optional<uint32_t> Find(uint64_t hash, const Matches& matches) const noexcept
    {
        if (! _table || _table->empty())
        {
            return std::nullopt;
        }
        const std::vector<uint32_t>& slots = *_table;

        size_t examined = 0u;
        size_t stride   = 0u;
        std::optional<uint32_t> found;
        for (size_t slot = static_cast<size_t>(hash) & _mask; slots[slot] != 0u; slot = (slot + ++stride) & _mask)
        {
            ++examined;
            if (matches(slots[slot] - 1u))
            {
                found = slots[slot] - 1u;
                break;
            }
        }
        CountAccessibilityResolutionVisits(found ? examined : examined + 1u); // A miss also examines the empty slot that ends it.
        return found;
    }

    [[nodiscard]] size_t SlotBytes() const noexcept
    {
        return _table ? _table->size() * sizeof(uint32_t) : 0u;
    }
    // The table's heap storage: its shared vector and the slots (W8.3 accounting).
    [[nodiscard]] uint64_t HeapBytes() const noexcept
    {
        return _table ? AccessibilitySharedObjectBytes(sizeof(std::vector<uint32_t>)) + AccessibilityVectorBytes(*_table) : 0u;
    }

private:
    std::shared_ptr<std::vector<uint32_t>> _table; // A record's ordinal plus one; zero marks an empty slot.
    size_t _mask = 0u;
};

// Where a record's control lived when it was published: compared, never dereferenced, so an event naming a control
// that has since been removed (and perhaps destroyed) is safe.
struct AccessibilityControlAddress
{
    uintptr_t address = 0u;
    uint32_t ordinal  = 0u;
};

// A vector that generations share (W8.2): filled while its snapshot is unpublished, then only read. A successor generation
// copies the pointer, never the elements.
template <typename T> class AccessibilitySharedVector final
{
public:
    [[nodiscard]] size_t size() const noexcept
    {
        return _items ? _items->size() : 0u;
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return size() == 0u;
    }
    [[nodiscard]] size_t capacity() const noexcept
    {
        return _items ? _items->capacity() : 0u;
    }
    [[nodiscard]] const T& operator[](size_t index) const noexcept
    {
        return (*_items)[index];
    }
    [[nodiscard]] const T& front() const noexcept
    {
        return _items->front();
    }
    [[nodiscard]] const T* begin() const noexcept
    {
        return _items ? _items->data() : nullptr;
    }
    [[nodiscard]] const T* end() const noexcept
    {
        return _items ? _items->data() + _items->size() : nullptr;
    }
    // The builder's vector, made on first use. A vector another generation holds is never written: a UI Automation thread may
    // be reading it.
    [[nodiscard]] std::vector<T>& Building()
    {
        if (! _items)
            _items = std::make_shared<std::vector<T>>();
        else if (_items.use_count() != 1)
            Failure::FailContract(E_UNEXPECTED);
        return *_items;
    }
    [[nodiscard]] bool SharedWith(const AccessibilitySharedVector& other) const noexcept
    {
        return _items && _items == other._items;
    }
    // The shared vector and its elements' storage; `element` adds what each element owns (W8.3 accounting).
    template <typename ElementBytes> [[nodiscard]] uint64_t HeapBytes(const ElementBytes& element) const noexcept
    {
        if (! _items)
            return 0u;
        uint64_t bytes = AccessibilitySharedObjectBytes(sizeof(std::vector<T>)) + AccessibilityVectorBytes(*_items);
        for (const T& item : *_items)
            bytes += element(item);
        return bytes;
    }
    [[nodiscard]] uint64_t HeapBytes() const noexcept
    {
        return HeapBytes([](const T&) noexcept { return uint64_t{0u}; });
    }

private:
    std::shared_ptr<std::vector<T>> _items;
};

// The records of a snapshot (W8.2). While its snapshot is built they are one vector the builder writes. Sealed for
// publication, the vector moves whole into one shared block, and the snapshot reaches each record through a chunked spine of
// pointers into it: a successor generation copies the spine (one pointer per chunk), clones the chunk of each replaced record
// and allocates only the replaced records, sharing every other record and chunk with the generations before it. Nothing
// reachable from a sealed array is ever written.
class AccessibilityRecordArray final
{
public:
    using Record                       = AccessibilityControlNavigationSnapshot;
    static constexpr size_t kChunkSize = 32u;
    struct Chunk final
    {
        std::array<std::shared_ptr<const Record>, kChunkSize> records{};
    };
    struct Replacement final
    {
        size_t ordinal = 0u;
        std::shared_ptr<const Record> record;
    };
    // What a successor cost: records allocated, chunks cloned, and bytes of spine and chunks copied.
    struct SuccessorCost final
    {
        size_t records = 0u;
        size_t chunks  = 0u;
        size_t bytes   = 0u;
    };

    class Iterator final
    {
    public:
        using iterator_concept  = std::forward_iterator_tag;
        using iterator_category = std::forward_iterator_tag;
        using value_type        = Record;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const Record*;
        using reference         = const Record&;
        Iterator() noexcept     = default;
        Iterator(const AccessibilityRecordArray* array, size_t index) noexcept : _array(array), _index(index)
        {
        }
        [[nodiscard]] reference operator*() const noexcept
        {
            return (*_array)[_index];
        }
        [[nodiscard]] pointer operator->() const noexcept
        {
            return &(*_array)[_index];
        }
        Iterator& operator++() noexcept
        {
            ++_index;
            return *this;
        }
        Iterator operator++(int) noexcept
        {
            Iterator before = *this;
            ++_index;
            return before;
        }
        [[nodiscard]] bool operator==(const Iterator& other) const noexcept
        {
            return _index == other._index;
        }

    private:
        const AccessibilityRecordArray* _array = nullptr;
        size_t _index                          = 0u;
    };

    [[nodiscard]] size_t size() const noexcept
    {
        return _sealed ? _size : _building.size();
    }
    [[nodiscard]] bool empty() const noexcept
    {
        return size() == 0u;
    }
    [[nodiscard]] size_t capacity() const noexcept
    {
        return _sealed ? _size : _building.capacity();
    }
    [[nodiscard]] const Record& operator[](size_t ordinal) const noexcept
    {
        return _sealed ? *_chunks[ordinal / kChunkSize]->records[ordinal % kChunkSize] : _building[ordinal];
    }
    [[nodiscard]] const Record& front() const noexcept
    {
        return (*this)[0u];
    }
    [[nodiscard]] Iterator begin() const noexcept
    {
        return {this, 0u};
    }
    [[nodiscard]] Iterator end() const noexcept
    {
        return {this, size()};
    }
    [[nodiscard]] bool IsSealed() const noexcept
    {
        return _sealed;
    }
    // The builder's records, before the array is sealed.
    [[nodiscard]] std::vector<Record>& Building()
    {
        if (_sealed)
            Failure::FailContract(E_UNEXPECTED);
        return _building;
    }
    // Whether a record owns storage that a stale copy must not pin (W9.7): a text, grid, tree or tab part, a shared text buffer or a
    // string of more than 256 units. The block of a whole build lives as long as any record in it is shared, so a record
    // replaced by a successor stays in it, with everything it owns, until the next whole build; such a record is allocated on
    // its own, and goes with the last generation that reads it.
    [[nodiscard]] static bool OwnsHeavyStorage(const Record& record) noexcept
    {
        constexpr size_t kLightUnits = 256u;
        return record.text.Present() || record.grid.Present() || record.tree.Present() || record.tabs.Present() ||
               record.controlAccessibleValue.Shared() != nullptr || record.controlAccessibleValue.View().size() > kLightUnits ||
               record.controlAccessibleName.capacity() > kLightUnits || record.controlAccessibleHelpText.capacity() > kLightUnits ||
               record.controlAccessibleItemStatus.capacity() > kLightUnits || record.controlAutomationId.capacity() > kLightUnits;
    }
    // One allocation for the light records' block, one for each record that owns heavy storage, one per chunk of the spine; the
    // records do not move.
    void Seal()
    {
        if (_sealed)
            return;
        const size_t total = _building.size();
        size_t light       = 0u;
        for (const Record& record : _building)
            light += OwnsHeavyStorage(record) ? 0u : 1u;
        std::vector<Record> lightRecords;
        lightRecords.reserve(light);
        std::vector<std::shared_ptr<const Record>> heavyRecords(total);
        for (size_t ordinal = 0u; ordinal < total; ++ordinal)
            if (OwnsHeavyStorage(_building[ordinal]))
                heavyRecords[ordinal] = std::make_shared<const Record>(std::move(_building[ordinal]));
            else
                lightRecords.push_back(std::move(_building[ordinal]));
        std::vector<Record>().swap(_building); // not `= {}`, which empties the vector and keeps its storage
        const auto block = std::make_shared<const std::vector<Record>>(std::move(lightRecords));
        _block           = block;
        _size            = total;
        _chunks.reserve((_size + kChunkSize - 1u) / kChunkSize);
        size_t nextLight = 0u;
        for (size_t first = 0u; first < _size; first += kChunkSize)
        {
            auto chunk = std::make_shared<Chunk>();
            for (size_t ordinal = first; ordinal < _size && ordinal < first + kChunkSize; ++ordinal)
                chunk->records[ordinal - first] =
                    heavyRecords[ordinal] ? std::move(heavyRecords[ordinal]) : std::shared_ptr<const Record>(block, &(*block)[nextLight++]);
            _chunks.push_back(std::move(chunk));
        }
        _sealed = true;
    }
    // A successor of a sealed array with `replacements` (ascending ordinals) in place of its records.
    [[nodiscard]] AccessibilityRecordArray WithReplaced(std::span<const Replacement> replacements, SuccessorCost& cost) const
    {
        if (! _sealed)
            Failure::FailContract(E_UNEXPECTED);
        AccessibilityRecordArray successor;
        successor._sealed = true;
        successor._size   = _size;
        successor._chunks = _chunks;
        successor._block  = _block;
        cost.bytes += _chunks.size() * sizeof(std::shared_ptr<const Chunk>);
        size_t clonedIndex = (std::numeric_limits<size_t>::max)();
        std::shared_ptr<Chunk> cloned; // Owned by the successor alone until it is published.
        for (const Replacement& replacement : replacements)
        {
            const size_t chunkIndex = replacement.ordinal / kChunkSize;
            if (chunkIndex != clonedIndex)
            {
                cloned                        = std::make_shared<Chunk>(*_chunks[chunkIndex]);
                successor._chunks[chunkIndex] = cloned;
                clonedIndex                   = chunkIndex;
                ++cost.chunks;
                cost.bytes += sizeof(Chunk);
            }
            cloned->records[replacement.ordinal % kChunkSize] = replacement.record;
            ++cost.records;
        }
        return successor;
    }
    [[nodiscard]] bool SameRecord(const AccessibilityRecordArray& other, size_t ordinal) const noexcept
    {
        return _sealed && other._sealed && ordinal < _size && ordinal < other._size &&
               _chunks[ordinal / kChunkSize]->records[ordinal % kChunkSize] == other._chunks[ordinal / kChunkSize]->records[ordinal % kChunkSize];
    }
    [[nodiscard]] bool SameChunk(const AccessibilityRecordArray& other, size_t chunk) const noexcept
    {
        return _sealed && other._sealed && chunk < _chunks.size() && chunk < other._chunks.size() && _chunks[chunk] == other._chunks[chunk];
    }
    [[nodiscard]] size_t ChunkCount() const noexcept
    {
        return _sealed ? _chunks.size() : 0u;
    }
    [[nodiscard]] size_t SpineBytes() const noexcept
    {
        return _chunks.capacity() * sizeof(std::shared_ptr<const Chunk>) + _chunks.size() * sizeof(Chunk);
    }
    // A sealed array's heap storage (W8.3 accounting), each block once: the spine, every chunk, the whole build's block of
    // records and each record a successor allocated on its own; `record` adds what each record owns.
    template <typename RecordBytes> [[nodiscard]] uint64_t HeapBytes(const RecordBytes& record) const noexcept
    {
        if (! _sealed)
            return 0u;
        uint64_t bytes                 = AccessibilityVectorBytes(_chunks);
        const auto block               = _block.lock();
        const Record* const blockBegin = block ? block->data() : nullptr;
        const Record* const blockEnd   = block && ! block->empty() ? blockBegin + block->size() : blockBegin;
        bool countedBlock              = false;
        for (const std::shared_ptr<const Chunk>& chunk : _chunks)
        {
            bytes += AccessibilitySharedObjectBytes(sizeof(Chunk));
            for (const std::shared_ptr<const Record>& held : chunk->records)
            {
                if (! held)
                    continue;
                if (block && ! std::less<const Record*>{}(held.get(), blockBegin) && std::less<const Record*>{}(held.get(), blockEnd))
                {
                    if (! std::exchange(countedBlock, true))
                    {
                        bytes += AccessibilitySharedObjectBytes(sizeof(std::vector<Record>)) + AccessibilityVectorBytes(*block);
                        // Any alias keeps the entire original block and its records' storage alive.
                        for (const Record& original : *block)
                            bytes += record(original);
                    }
                }
                else
                    bytes += AccessibilitySharedObjectBytes(sizeof(Record)) + record(*held);
            }
        }
        return bytes;
    }

private:
    std::vector<Record> _building;
    std::vector<std::shared_ptr<const Chunk>> _chunks;
    // The records' aliasing shared_ptrs own this block. Keeping only a weak descriptor here lets a successor
    // release the whole-build allocation as soon as its last unchanged light record is replaced.
    std::weak_ptr<const std::vector<Record>> _block;
    size_t _size = 0u;
    bool _sealed = false;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
// A published snapshot never changes (W8.2): UI Automation threads read it through a shared_ptr<const> without a lock. A later
// generation is a new object; it may share records, chunks and tables with this one, all immutable once published.
struct AccessibilitySnapshot
{
    HWND hwnd     = nullptr;
    bool embedded = false;
    EmbeddedAccessibilityPlacement placement{};
    DWORD buildThreadId           = 0u;
    DWORD windowThreadId          = 0u;
    bool alive                    = false;
    bool hasRetainedRoot          = false;
    bool hasCollapsedSemanticRoot = false;
    float pixelsToDipScale        = 1.0f;
    // A process-wide serial: the generation a host's record marks apply to (0 for a stand-in).
    uint64_t generation = 0u;
    // Geometry-only successors can keep the same semantic event state as their predecessor.
    uint64_t semanticEventGeneration = 0u;
    std::wstring windowName;
    std::optional<AccessibilityFocusedFragmentSnapshot> focusedFragment;
    // Every fragment's rectangle relative to its scroll scope, in hit-test order (W8.3), and the scopes (scope 0, the window,
    // first; a scope after the one around it). A scroll replaces the scopes alone.
    AccessibilitySharedVector<AccessibilityPointHitSnapshot> pointHitRecords;
    AccessibilitySharedVector<AccessibilityScrollScope> scrollScopes;
    // The mnemonic labels a build looked names up in (W8.3), by target address: owner thread only. Incomplete when the count
    // pass deferred subtrees and no record's name looked a label up: their labels are not in it.
    AccessibilitySharedVector<AccessibilityLabelLink> labelLinks;
    bool labelIndexComplete = true;
    // semanticControlOrder[i] is the path of controlNavigationRecords[i], both in tree order.
    AccessibilitySharedVector<ControlPath> semanticControlOrder;
    AccessibilityRecordArray controlNavigationRecords;
    // Resolving what a provider or an event names costs a probe or two whatever the size of the tree: these tables
    // over the records above are filled once when the snapshot is published (IndexAccessibilitySnapshot) and only read
    // afterwards. A control's record is found by its path, a fragment's hit rectangle by its kind, path and item, and a
    // control's record by its address (sorted, so a search takes about log2 of the records).
    AccessibilityOrdinalIndex controlRecordsByPath;
    AccessibilityOrdinalIndex pointHitsByFragment;
    AccessibilitySharedVector<AccessibilityControlAddress> controlsByAddress;
    // What DebugGetContextMenuResources reports for a snapshot of a menu popup while anything still holds it.
    Detail::LiveResourceCount liveMenuRecords;
};
#pragma warning(pop)

// Two generations that share their structure (W8.2) hold the same controls, at the same places, in the same order: a record
// at an ordinal of one is the other's record at that ordinal, and one they share is the same record, which no diff needs to
// read. Only a successor shares its predecessor's structure; a whole build makes its own.
[[nodiscard]] bool SharesAccessibilityStructure(const AccessibilitySnapshot& before, const AccessibilitySnapshot& after) noexcept
{
    return after.semanticControlOrder.SharedWith(before.semanticControlOrder) && after.controlNavigationRecords.IsSealed() &&
           before.controlNavigationRecords.IsSealed() && after.controlNavigationRecords.size() == before.controlNavigationRecords.size();
}

// For a loop over ordinals: whether `ordinal` names a record the two generations share. At the start of a chunk they share,
// it moves `ordinal` to that chunk's last record, so the loop's increment steps over the whole chunk.
[[nodiscard]] bool SkipsSharedAccessibilityRecord(const AccessibilitySnapshot& before,
                                                  const AccessibilitySnapshot& after,
                                                  bool sharedStructure,
                                                  size_t& ordinal) noexcept
{
    if (! sharedStructure)
        return false;
    constexpr size_t chunkSize = AccessibilityRecordArray::kChunkSize;
    if (ordinal % chunkSize == 0u && after.controlNavigationRecords.SameChunk(before.controlNavigationRecords, ordinal / chunkSize))
    {
        ordinal = (std::min)(ordinal + chunkSize, after.controlNavigationRecords.size()) - 1u;
        return true;
    }
    return after.controlNavigationRecords.SameRecord(before.controlNavigationRecords, ordinal);
}

[[nodiscard]] bool IsSemanticAccessibilityControl(const Control* control) noexcept;
[[nodiscard]] bool TryResolveSingleSemanticRootControlPath(const Control* root, ControlPath& outPath) noexcept;
[[nodiscard]] bool SnapshotHasCollapsedSemanticRoot(const AccessibilitySnapshot& snapshot) noexcept;
[[nodiscard]] const AccessibilityControlNavigationSnapshot* FindControlNavigationRecord(const AccessibilitySnapshot& snapshot,
                                                                                        const ControlPath& path) noexcept;
[[nodiscard]] std::optional<uint32_t> FindControlRecordOrdinalByAddress(const AccessibilitySnapshot& snapshot, const Control* control) noexcept;
[[nodiscard]] std::optional<uint32_t> FindControlRecordOrdinal(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept;
void IndexAccessibilitySnapshot(AccessibilitySnapshot& snapshot);
void IndexAccessibilityPointHits(AccessibilitySnapshot& snapshot);
struct AccessibilitySnapshotBuild;
[[nodiscard]] std::wstring_view GetControlAccessibleName(const AccessibilitySnapshotBuild& build, const Control* root, const Control* control);
[[nodiscard]] std::wstring_view GetControlAccessibleValue(const Control* control) noexcept;
[[nodiscard]] std::wstring GetControlAccessibleTextRangeText(const Control* control);
[[nodiscard]] TextRangeSpan GetControlAccessibleSelectionRange(const ControlHost* host, const Control* control, size_t textLength) noexcept;
[[nodiscard]] TextRangeSpan GetTextRangeSpanFromState(size_t caretIndex, std::optional<size_t> selectionAnchorIndex, size_t textLength) noexcept;
[[nodiscard]] D2D1_RECT_F ResolveTextPatternViewportRect(const Control* control) noexcept;
[[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> TryResolveTextRangeCaretRects(const ControlHost& host,
                                                                                    const Control& control,
                                                                                    std::wstring_view text,
                                                                                    const TextRangeSpan& range);
// W5.3: a TextPattern range's rectangles, resolved in the control's own coordinates, placed where the control is shown.
void MapTextRangeRectsOut(const Control& control, std::vector<D2D1_RECT_F>& rects) noexcept
{
    for (D2D1_RECT_F& rect : rects)
        rect = RenderEffectsAccess::MapRectOut(control, rect);
}
[[nodiscard]] std::wstring BuildGridCellAccessibleText(const GridCellData& cellData);
[[nodiscard]] std::wstring_view GetGridHeaderAccessibleName(const GridColumnDesc& columnDesc) noexcept;
[[nodiscard]] CONTROLTYPEID GetGridCellControlTypeId(const GridCellData& cellData) noexcept;
[[nodiscard]] CONTROLTYPEID GetControlTypeId(const Control* control) noexcept;
[[nodiscard]] bool SupportsInvokePattern(const Control* control) noexcept;
[[nodiscard]] bool SupportsTogglePattern(const Control* control) noexcept;
[[nodiscard]] bool SupportsValuePattern(const Control* control) noexcept;
[[nodiscard]] bool SupportsTextPattern(const Control* control) noexcept;
[[nodiscard]] bool SupportsRangeValuePattern(const Control* control) noexcept;
[[nodiscard]] bool IsValueReadOnly(const Control* control) noexcept;
[[nodiscard]] bool GridCellSupportsTogglePattern(const GridCellData& cellData) noexcept;
[[nodiscard]] bool GridCellSupportsValuePattern(const GridCellData& cellData) noexcept;
[[nodiscard]] bool GridCellSupportsRangeValuePattern(const GridCellData& cellData) noexcept;
[[nodiscard]] double GetGridCellRangeValue(const GridCellData& cellData) noexcept;
[[nodiscard]] bool FindAccessibilityPathForTarget(const Control* current, const ControlPath& basePath, const Control* target, ControlPath& outPath) noexcept;
struct AccessibilitySnapshotBuild;
template <typename TControl> [[nodiscard]] TControl* ResolveControlAtPath(TControl* root, const ControlPath& path) noexcept;
[[nodiscard]] bool AppendAccessibilitySnapshotPointHits(
    ControlHost& host, const Control* current, const ControlPath& basePath, AccessibilitySnapshot& snapshot, const AccessibilitySnapshotBuild& build);
[[nodiscard]] bool AppendAccessibilitySnapshotPointHits(ControlHost& host,
                                                        const Control* current,
                                                        const ControlPath& basePath,
                                                        AccessibilitySnapshot& snapshot,
                                                        uint32_t scope,
                                                        const AccessibilitySnapshotBuild& build);
[[nodiscard]] std::optional<D2D1_RECT_F> ResolveAccessibilityHitRect(const AccessibilitySnapshot& snapshot, const AccessibilityPointHitSnapshot& hit) noexcept;
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityScrollScope(const AccessibilityScrollScope& outer,
                                                                    uint32_t parent,
                                                                    const ScrollPanel& panel,
                                                                    const ControlPath& path) noexcept;
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityOverlayScope(const AccessibilityScrollScope& outer, uint32_t parent, const ControlPath& path) noexcept;
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityEffectsScope(const AccessibilityScrollScope& outer,
                                                                     uint32_t parent,
                                                                     const Control& control,
                                                                     const ControlPath& path) noexcept;
[[nodiscard]] size_t CountAccessibilitySnapshotNavigation(
    const Control* current, const ControlPath& basePath, uint32_t depth, AccessibilityLabelIndexBuild& labels, uint64_t& sequence);
[[nodiscard]] bool AppendAccessibilitySnapshotNavigation(ControlHost& host,
                                                         const Control* root,
                                                         const Control* current,
                                                         const ControlPath& basePath,
                                                         AccessibilitySnapshot& snapshot,
                                                         const AccessibilitySnapshotBuild& build,
                                                         bool ancestorsEnabled = true);
[[nodiscard]] bool FillAccessibilityControlRecord(ControlHost& host,
                                                  const Control* root,
                                                  const Control* current,
                                                  const ControlPath& basePath,
                                                  const AccessibilitySnapshotBuild& build,
                                                  bool effectiveEnabled,
                                                  AccessibilityControlNavigationSnapshot& record);
[[nodiscard]] const AccessibilityPointHitSnapshot* FindSnapshotPointHit(const AccessibilitySnapshot& snapshot, D2D1_POINT_2F pointDip) noexcept;
[[nodiscard]] std::optional<D2D1_RECT_F> FindSnapshotFragmentBounds(const AccessibilitySnapshot& snapshot,
                                                                    AccessibilityFragmentKind kind,
                                                                    const ControlPath& path,
                                                                    size_t treeVisibleIndex,
                                                                    uint64_t gridRowId,
                                                                    size_t gridColumnIndex) noexcept;
[[nodiscard]] const AccessibilityScrollScope* FindSnapshotControlScope(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept;
[[nodiscard]] std::optional<D2D1_RECT_F> ResolveInControlScope(const AccessibilityScrollScope* scope, const D2D1_RECT_F& rect) noexcept;
[[nodiscard]] std::optional<AccessibilityNavigationTarget> ResolveSnapshotNavigationTarget(const AccessibilitySnapshot& snapshot,
                                                                                           AccessibilityFragmentKind kind,
                                                                                           const ControlPath& path,
                                                                                           uint64_t treeItemId,
                                                                                           uint64_t gridRowId,
                                                                                           size_t gridColumnIndex,
                                                                                           NavigateDirection direction) noexcept;

constexpr size_t kAccessibilityRequestedGridRowLimit = 16u;

struct AccessibilityPropertyRegistration final
{
    AccessibilityPropertyRegistration() noexcept                                           = default;
    AccessibilityPropertyRegistration(const AccessibilityPropertyRegistration&)            = delete;
    AccessibilityPropertyRegistration& operator=(const AccessibilityPropertyRegistration&) = delete;
    AccessibilityPropertyRegistration(AccessibilityPropertyRegistration&&)                 = delete;
    AccessibilityPropertyRegistration& operator=(AccessibilityPropertyRegistration&&)      = delete;
    wil::com_ptr_nothrow<IGlobalInterfaceTable> git;
    DWORD cookie = 0;
    ~AccessibilityPropertyRegistration() noexcept
    {
        if (git && cookie != 0)
        {
            const HRESULT revoked = Failure::InvokeNative(
                +[](IGlobalInterfaceTable* table, DWORD registration) -> HRESULT { return table->RevokeInterfaceFromGlobal(registration); }, git.get(), cookie);
            // This sole final lease owns a valid cookie until revocation. Even
            // an invalid-cookie result violates that retirement invariant; do
            // not conceal premature apartment teardown or a second revoke.
            if (FAILED(revoked))
                Failure::FailContract(revoked);
        }
    }
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct AccessibilitySemanticPropertyIdentity final
{
    uint64_t sourceRevision{}, publication{};
    RichText::MarkdownRange source;
    RichText::SemanticRole role{};
    bool operator==(const AccessibilitySemanticPropertyIdentity&) const = default;
};
struct AccessibilityPendingProperty final
{
    ControlPath path{};
    uint64_t controlIdentity               = 0;
    AccessibilityFragmentKind fragmentKind = AccessibilityFragmentKind::Control;
    std::optional<uint64_t> treeItemId;
    std::optional<AccessibilitySemanticPropertyIdentity> semanticKey;
    PROPERTYID propertyId = 0;
    std::shared_ptr<AccessibilityPropertyRegistration> registration;
    wil::unique_variant previous;
    wil::unique_variant current;
    std::shared_ptr<AccessibilityPropertyRegistration> previousInterface;
    std::shared_ptr<AccessibilityPropertyRegistration> currentInterface;
};
#pragma warning(pop)

// Relationship values are COM providers too. Capture them on the owning apartment without putting a raw
// interface pointer in the cross-apartment batch; delivery resolves its own proxy before handing it to UIA.
HRESULT CaptureAccessibilityPropertyValue(const VARIANT& value, wil::unique_variant& scalar, std::shared_ptr<AccessibilityPropertyRegistration>& interfaceValue)
{
    if (value.vt != VT_UNKNOWN || ! value.punkVal)
        return VariantCopy(&scalar, &value);
    auto registration = std::make_shared<AccessibilityPropertyRegistration>();
    HRESULT result    = CoCreateInstance(CLSID_StdGlobalInterfaceTable, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(registration->git.put()));
    if (SUCCEEDED(result))
        result = registration->git->RegisterInterfaceInGlobal(value.punkVal, __uuidof(IUnknown), &registration->cookie);
    if (FAILED(result))
        return result;
    interfaceValue = std::move(registration);
    return S_OK;
}

HRESULT ResolveAccessibilityPropertyValue(const std::shared_ptr<AccessibilityPropertyRegistration>& interfaceValue, wil::unique_variant& value) noexcept
{
    if (! interfaceValue)
        return S_OK;
    wil::com_ptr_nothrow<IUnknown> provider;
    const HRESULT result = interfaceValue->git->GetInterfaceFromGlobal(interfaceValue->cookie, IID_PPV_ARGS(provider.put()));
    if (FAILED(result))
        return result;
    value.vt      = VT_UNKNOWN;
    value.punkVal = provider.detach();
    return S_OK;
}

struct RequestedGridRow
{
    ControlPath path{};
    uint64_t controlIdentity           = 0u;
    const IGridModel* modelIdentity    = nullptr;
    uint64_t modelAssignmentGeneration = 0u;
    uint64_t rowId                     = 0u;
};

void CALLBACK DeliverAccessibilityNotifications(PTP_CALLBACK_INSTANCE, void*, PTP_WORK) noexcept;

struct WindowHostAccessibilityTarget final
{
    // Retire application-owned snapshots before releasing the module pin.
    Failure::ObjectLifetime failureLifetime;

    explicit WindowHostAccessibilityTarget(HWND hwnd, ControlHost* host) noexcept : hwnd(hwnd), host(host)
    {
#if DXUI_ENABLE_DIAGNOSTICS
        liveCount.fetch_add(1u, std::memory_order_relaxed);
#endif
    }

    ~WindowHostAccessibilityTarget()
    {
#if DXUI_ENABLE_DIAGNOSTICS
        liveCount.fetch_sub(1u, std::memory_order_relaxed);
#endif
    }

#if DXUI_ENABLE_DIAGNOSTICS
    // Targets alive in this process: a window destroyed before its host detaches must not leave one behind.
    static inline std::atomic<size_t> liveCount{0u};
#endif

    WindowHostAccessibilityTarget(const WindowHostAccessibilityTarget&)            = delete;
    WindowHostAccessibilityTarget& operator=(const WindowHostAccessibilityTarget&) = delete;
    WindowHostAccessibilityTarget(WindowHostAccessibilityTarget&&)                 = delete;
    WindowHostAccessibilityTarget& operator=(WindowHostAccessibilityTarget&&)      = delete;

    [[nodiscard]] ULONG AddRef() noexcept
    {
        return _referenceCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
    }

    [[nodiscard]] ULONG Release() noexcept
    {
        const ULONG remaining = _referenceCount.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
        if (remaining == 0u)
        {
            // The object's module pin keeps this lease active through retirement.
            const Failure::Scope retirementScope{std::nothrow};
            delete this;
        }
        return remaining;
    }

    [[nodiscard]] ControlHost* ResolveHost() const noexcept
    {
        if (embedded)
        {
            if (threadId != GetCurrentThreadId() || rootLifetime.expired())
                return nullptr;
            return host.load(std::memory_order_acquire);
        }
        if (! hwnd || IsWindow(hwnd) == FALSE)
        {
            return nullptr;
        }

        ControlHost* const resolvedHost = host.load(std::memory_order_acquire);
        if (! resolvedHost)
        {
            return nullptr;
        }

        const DWORD windowThreadId = GetWindowThreadProcessId(hwnd, nullptr);
        if (windowThreadId != 0u && windowThreadId != GetCurrentThreadId())
        {
            return nullptr;
        }
        if (resolvedHost->GetHwnd() != hwnd)
            return nullptr;

        return resolvedHost;
    }

    std::atomic<ULONG> _referenceCount{1u};
    HWND hwnd = nullptr;
    // Decided once: only a menu popup's snapshots count for DebugGetContextMenuResources.
    const bool menuPopup        = IsNativeMenuPopupWindow(hwnd);
    bool embedded               = false;
    EmbeddedHost* embeddedOwner = nullptr; // Borrowed on the owner thread; cleared before disconnect.
    DWORD threadId              = GetCurrentThreadId();
    uint64_t runtimeId          = 0;
    uint64_t preparation        = 0;
    std::weak_ptr<int> rootLifetime;
    std::shared_ptr<EmbeddedAccessibilitySite> site;
    EmbeddedAccessibilityPlacement placement{};
    std::atomic<ControlHost*> host{nullptr};
    std::atomic<std::shared_ptr<const AccessibilitySnapshot>> snapshot;
    // A window host's immutable stand-in for a detached or swapped root, made at registration so that publishing it from
    // the noexcept retirement paths allocates nothing.
    std::shared_ptr<const AccessibilitySnapshot> emptySnapshot;
    // Native revisions and event baselines are confined to the owner thread. The attachment registry lock also guards
    // the cookie and query request when read or changed by a worker.
    uint64_t dirtyRevision     = 1u;
    uint64_t publishedRevision = 0u;
    uintptr_t attachmentCookie = 0u;
    bool flushPosted           = false;
    bool publishing            = false;
    // W8.2: a native window's geometry-only publication is deferred (set and cleared on the owner thread), and a client's
    // query off the owner thread posted the flush that publishes it (set by the query, cleared when the flush runs), so a
    // burst of queries posts once.
    std::atomic<bool> geometryDeferredForQuery{false};
    std::atomic<bool> queryFlushPosted{false}; // Read unlocked as a hint only; the registry lock guards every change.
    // A native window's mutations since its last publication that a client could hear (interest at the time) or not (W8.2).
    bool heardChanges   = false;
    bool unheardChanges = false;
    std::atomic<bool> providerRequested{false};
    // An embedded view (owner thread): no provider call has reached it during this attachment yet, and its last changed
    // UpdateAccessibility only recorded its preparation and placement (deferredPlacement), since no client had asked and
    // none listened. The first provider call latches embeddedRequested and builds the recorded update; see
    // RequestEmbeddedAccessibility.
    bool embeddedRequested           = false;
    bool embeddedPublicationDeferred = false;
    // A first request built a recorded update while a client listened: the next UpdateAccessibility raises the delta from
    // the event baseline, which the request left in place, even when that update is otherwise unchanged. Events are raised
    // only from UpdateAccessibility, never on the stack of a provider call.
    bool embeddedRaisePending = false;
    // UpdateAccessibility is raising: the elements its events create are not a client's request.
    bool embeddedRaising = false;
    EmbeddedAccessibilityPlacement deferredPlacement{};
    std::shared_ptr<const AccessibilitySnapshot> eventBaseline;
    std::optional<EmbeddedAccessibilityAccess::FocusMoveReporter> pendingFocusReporter;
    struct PendingTextEvents
    {
        ControlPath path{};
        std::weak_ptr<int> lifetime;
        uint32_t kinds = 0u;
        size_t caret   = 0u;
    };
    std::array<PendingTextEvents, 128u> pendingTextEvents{};
    size_t pendingTextEventCount = 0u;
    struct PendingTreeExpansion
    {
        uint64_t identity = 0u, binding = 0u, itemId = 0u, serial = 0u;
        bool expanded = false;
    };
    std::array<PendingTreeExpansion, 128u> pendingTreeExpansions{};
    size_t pendingTreeExpansionCount    = 0u;
    uint64_t pendingTreeExpansionSerial = 0u;
    // Owner-thread admission for semantic UIA actions. Hints contain scalar/weak identity only;
    // they never retain a document, prepared graph, control or retired provider.
    struct PendingSemanticState
    {
        std::weak_ptr<int> lifetime;
        uint64_t identity{}, serial{}, sourceRevision{}, blockIdentity{}, bindingRevision{};
        RichText::MarkdownRange source;
        RichText::SemanticRole role{};
        PROPERTYID property{};
        LONG previous{}, current{};
        bool committed{};
    };
    std::array<PendingSemanticState, 128u> pendingSemanticStates{};
    size_t pendingSemanticStateCount{};
    uint64_t pendingSemanticStateSerial{};
    // Mutable text-range helpers may recurse on one target; immutable provider reads do not take this lock.
    std::recursive_mutex snapshotMutex;
    std::mutex providerMutex;
    // UIA Grid.GetItem may request an offscreen row. Retain only a small recent set in published snapshots so a client
    // can query returned cells without copying the whole model or touching controls from its thread.
    std::array<RequestedGridRow, kAccessibilityRequestedGridRowLimit> requestedGridRows{};
    size_t requestedGridRowCount = 0u;
    // Calls of a provider's GetFocus (the fragment root's, for the system's focus event) that have begun. Each counts
    // itself, then reads the snapshot; a publish stores the snapshot, then reads the count, so a call the count does
    // not include reads the snapshot after the store: see RefreshWindowHostAccessibilitySnapshot. All four operations are
    // sequentially consistent.
    std::atomic<uint64_t> focusResolutions{0u};
    // The last live snapshot while an empty one stands in during a root swap, so the publish after the swap reports
    // what it changed. Set and consumed under the accessibility mutex; never held past that publish.
    std::shared_ptr<const AccessibilitySnapshot> diffBaseline;
    wil::com_ptr_nothrow<IRawElementProviderSimple> rootProvider;
    // One reusable notification slot. Event handlers may synchronously invoke an owner action: raising the
    // event on that owner would prevent its message pump from acknowledging the action. The work owns a
    // target reference until it returns and never borrows controls or the host; teardown never joins it.
    std::mutex structureNotificationMutex;
    bool structureNotificationPending   = false;
    bool structureNotificationScheduled = false;
    bool structureInvalidationPending   = false;
    // One coalesced property per live control/property key. Entries hold scalar/BSTR values and
    // marshalled weak-identity senders/relationships, never snapshots or prepared row sources.
    std::vector<AccessibilityPendingProperty> pendingProperties;
    wil::com_ptr_nothrow<IRawElementProviderSimple> structureNotificationProvider;
    // Embedded public providers belong to the owner's STA. Resolve a COM-marshalled proxy in the delivery
    // apartment; never pass the raw provider to a worker. The owner revokes the registration on disconnect.
    std::shared_ptr<AccessibilityPropertyRegistration> structureNotificationRegistration;
    std::shared_ptr<const AccessibilitySnapshot> structureNotificationSnapshot;
    wil::unique_threadpool_work_nowait structureNotificationWork;
};

// A model getter is application code. Never finish or publish the partially built tree after it changes an owner.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4626 5027)
struct AccessibilitySnapshotBuild
{
    WindowHostAccessibilityTarget& target;
    ControlHost& host;
    const Control* root;
    std::weak_ptr<int> rootLifetime;
    uint64_t revision;
    HRESULT& failure;
    // The label index a record's name is looked up in (W8.3): the whole build's own, or the one a successor shares, and its
    // completion state.
    const AccessibilitySharedVector<AccessibilityLabelLink>* labels = nullptr;
    AccessibilityLabelIndexBuild* labelIndex                        = nullptr;

    [[nodiscard]] bool IsCurrent() const noexcept
    {
        return (! root || ! rootLifetime.expired()) && target.host.load(std::memory_order_acquire) == &host && host.GetRoot() == root &&
               target.dirtyRevision == revision;
    }

    [[nodiscard]] bool IsCurrent(const Control* control, const std::weak_ptr<int>& lifetime, const ControlPath& path) const noexcept
    {
        return ! lifetime.expired() && IsCurrent() && ResolveControlAtPath(const_cast<Control*>(root), path) == control;
    }
};
#pragma warning(pop)

[[nodiscard]] std::recursive_mutex& AccessibilitySnapshotMutex(WindowHostAccessibilityTarget* target) noexcept
{
    // Unattached diagnostic providers have no live target or mutable host state.
    static std::recursive_mutex unattachedMutex;
    return target ? target->snapshotMutex : unattachedMutex;
}

HRESULT FlushNativeAccessibilitySnapshot(WindowHostAccessibilityTarget& target) noexcept;
// Set only on the owner thread while a native snapshot build may invoke a model or window callback.
thread_local bool g_buildingNativeAccessibilitySnapshot = false;
void DrainNativeAccessibilityPublication(WindowHostAccessibilityTarget& target) noexcept;
void FlushForClientRequest(WindowHostAccessibilityTarget& target) noexcept;
[[nodiscard]] bool AppendRequestedGridRows(ControlHost& host,
                                           WindowHostAccessibilityTarget& target,
                                           AccessibilitySnapshot& snapshot,
                                           const AccessibilitySnapshotBuild& build);

[[nodiscard]] UiaRect EmbeddedScreenBounds(const AccessibilitySnapshot& snapshot, const D2D1_RECT_F& bounds) noexcept
{
    const auto& box     = snapshot.placement.viewport;
    const double scale  = 1.0 / snapshot.pixelsToDipScale;
    const double left   = std::clamp(box.left + bounds.left * scale, box.left, box.left + box.width);
    const double top    = std::clamp(box.top + bounds.top * scale, box.top, box.top + box.height);
    const double right  = std::clamp(box.left + bounds.right * scale, left, box.left + box.width);
    const double bottom = std::clamp(box.top + bounds.bottom * scale, top, box.top + box.height);
    return {left, top, right - left, bottom - top};
}

[[nodiscard]] std::mutex& GetAccessibilityTargetMutex() noexcept
{
    static std::mutex mutex;
    return mutex;
}

// Every target this process registered on a window, guarded by the target mutex. Another process can write a window's
// property, so a pointer read from it is used only when it names a target registered for that very window.
[[nodiscard]] std::unordered_set<const WindowHostAccessibilityTarget*>& GetRegisteredAccessibilityTargets() noexcept
{
    static std::unordered_set<const WindowHostAccessibilityTarget*> targets;
    return targets;
}

// Call with the target mutex held. A window destroyed before its host detached has lost its property list: the target
// registered for it is then found among the registered targets, so its retirement still releases and disconnects it.
[[nodiscard]] WindowHostAccessibilityTarget* FindRegisteredAccessibilityTarget(HWND hwnd) noexcept
{
    const auto& registered = GetRegisteredAccessibilityTargets();
    auto* const target     = static_cast<WindowHostAccessibilityTarget*>(GetPropW(hwnd, kWindowHostPropName));
    if (! target)
    {
        const auto found =
            std::ranges::find_if(registered, [hwnd](const WindowHostAccessibilityTarget* candidate) noexcept { return candidate->hwnd == hwnd; });
        return found != registered.end() ? const_cast<WindowHostAccessibilityTarget*>(*found) : nullptr;
    }
    if (! registered.contains(target) || target->hwnd != hwnd)
        return nullptr;
    return target;
}

[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> MakeEmptyAccessibilitySnapshot(HWND hwnd)
{
    auto snapshot            = std::make_shared<AccessibilitySnapshot>();
    snapshot->hwnd           = hwnd;
    snapshot->buildThreadId  = GetCurrentThreadId();
    snapshot->windowThreadId = hwnd ? GetWindowThreadProcessId(hwnd, nullptr) : 0u;
    snapshot->alive          = false;
    return snapshot;
}

void PublishAccessibilitySnapshot(WindowHostAccessibilityTarget& target, std::shared_ptr<const AccessibilitySnapshot> snapshot) noexcept
{
    // Sequentially consistent: the publisher's read of the GetFocus count that follows this store is ordered with the
    // count GetFocus makes before it loads the snapshot (RefreshWindowHostAccessibilitySnapshot).
    target.snapshot.store(std::move(snapshot), std::memory_order_seq_cst);
}

void PublishEmptyAccessibilitySnapshot(WindowHostAccessibilityTarget& target) noexcept
{
    PublishAccessibilitySnapshot(target, target.emptySnapshot);
}

// How a publish changed the selection of a Tree or a Grid, for the UI Automation selection events. A tree's items are its
// visible items, of which it selects several with multi-select and otherwise one; a grid's are its rows, of which it may
// select several. The rules are WPF's for its selectors: a selection that became exactly one item that was not selected
// before is reported as that item being selected (the others left it, which that event says); any other change is reported
// item by item, as items added to and removed from the selection, and more than kAccessibilityMaxSelectionEvents of them as
// one invalidation of the container, so that selecting everything in a large tree or grid raises one event.
constexpr size_t kAccessibilityMaxSelectionEvents = 20u;

struct SelectionChange
{
    ControlPath path{};
    uint64_t controlIdentity           = 0u; // The tree's or grid's: its events are raised while it is still the one published there.
    AccessibilityFragmentKind itemKind = AccessibilityFragmentKind::TreeItem; // TreeItem or GridRow.
    std::vector<uint64_t> added;                                              // Selected now, not before.
    std::vector<uint64_t> removed; // Selected before, not now, and an element of the new snapshot (a tree's visible item, a grid's row on screen).
    bool replaced    = false;      // The selection is now exactly one item, which was not selected before.
    bool invalidated = false;      // Too many changes to name, or one that cannot be named: an item that left has no element now and
                                   // the selection did not become one new item, whose event would say that it left.
};

// What the selection of each tree and grid of `after` gained and lost since `before`, the snapshot published before it. A control
// that is another control there has nothing to compare with and reports nothing.
[[nodiscard]] std::vector<SelectionChange> CollectSelectionChanges(const AccessibilitySnapshot& before, const AccessibilitySnapshot& after);

// What a window-host publish changed for UI Automation clients; an embedded host diffs the rest of its snapshots itself.
struct WindowHostSnapshotChanges
{
    HRESULT result        = S_OK;
    bool focusMoved       = false;           // Another element (control, tree item, grid row, or none) has focus.
    bool structureChanged = false;           // A semantic control was added, removed or replaced at its path.
    std::vector<SelectionChange> selections; // Trees and grids whose selection changed (embedded hosts too).
    std::shared_ptr<const AccessibilitySnapshot> previous;
    std::shared_ptr<const AccessibilitySnapshot> current;
};

[[nodiscard]] bool SameControlLifetime(const std::weak_ptr<int>& first, const std::weak_ptr<int>& second) noexcept
{
    return ! first.owner_before(second) && ! second.owner_before(first);
}

[[nodiscard]] bool SameFocusedElement(const AccessibilitySnapshot& before, const AccessibilitySnapshot& after) noexcept
{
    if (before.focusedFragment.has_value() != after.focusedFragment.has_value())
        return false;
    if (! after.focusedFragment.has_value())
        return true;
    const AccessibilityFocusedFragmentSnapshot& old = before.focusedFragment.value();
    const AccessibilityFocusedFragmentSnapshot& now = after.focusedFragment.value();
    const AccessibilityControlNavigationSnapshot* a = FindControlNavigationRecord(before, old.path);
    const AccessibilityControlNavigationSnapshot* b = FindControlNavigationRecord(after, now.path);
    return old.kind == now.kind && AreControlPathsEqual(old.path, now.path) && old.treeItemId == now.treeItemId && old.gridRowId == now.gridRowId && a && b &&
           SameControlLifetime(a->controlLifetime, b->controlLifetime);
}

[[nodiscard]] bool SameSemanticControls(const AccessibilitySnapshot& before, const AccessibilitySnapshot& after) noexcept
{
    if (before.controlNavigationRecords.size() != after.controlNavigationRecords.size())
        return false;
    const bool sharedStructure = SharesAccessibilityStructure(before, after);
    for (size_t index = 0u; index < after.controlNavigationRecords.size(); ++index)
    {
        if (SkipsSharedAccessibilityRecord(before, after, sharedStructure, index))
            continue;
        const AccessibilityControlNavigationSnapshot& old = before.controlNavigationRecords[index];
        const AccessibilityControlNavigationSnapshot& now = after.controlNavigationRecords[index];
        if (! AreControlPathsEqual(old.path, now.path) || ! SameControlLifetime(old.controlLifetime, now.controlLifetime))
            return false;
        if (old.RichSemantic() != now.RichSemantic() || old.RichSemanticRevision() != now.RichSemanticRevision())
            return false;
        if ((old.Tree().preparedTreeRows || now.Tree().preparedTreeRows) && old.Tree().preparedTreeRows != now.Tree().preparedTreeRows)
            return false; // A complete immutable row source is also the Tree's semantic epoch.
    }
    return true;
}

// The focused element of `snapshot`, from the host's focused control: a control, or the item a focused tree, grid or tab
// control focuses. False when a model callback changed the tree under the build.
[[nodiscard]] bool ResolveAccessibilityFocusedFragment(ControlHost& host,
                                                       const Control* root,
                                                       AccessibilitySnapshot& snapshot,
                                                       const AccessibilitySnapshotBuild& build)
{
    snapshot.focusedFragment.reset();
    // The host prunes a focused control that left the tree only at its next message, so find it by pointer before
    // touching it: one removed with its panel's children in the meantime is gone, not focused. The records are the
    // semantic controls the tree holds, and their addresses are only compared.
    Control* const focused = host.GetFocusControl();
    if (! root || ! focused)
        return true;
    const std::optional<uint32_t> focusedOrdinal = FindControlRecordOrdinalByAddress(snapshot, focused);
    if (! focusedOrdinal)
        return true;
    AccessibilityFocusedFragmentSnapshot focusedFragment{};
    focusedFragment.path = snapshot.controlNavigationRecords[focusedOrdinal.value()].path;
    if (const auto* tree = AccessibilityAs<Tree>(focused))
    {
        if (const auto* model = tree->GetModel(); model && tree->GetFocusedItemId())
        {
            const auto lifetime = GetControlLifetimeToken(*tree);
            const BorrowedControlModelGuard<Tree, ITreeModel> modelGuard(*tree, lifetime, model);
            const auto itemId                        = tree->GetFocusedItemId().value();
            const std::optional<size_t> visibleIndex = model->FindVisibleItemById(itemId);
            if (! modelGuard.IsCurrent() || ! build.IsCurrent(tree, lifetime, focusedFragment.path))
                return false;
            if (visibleIndex)
            {
                focusedFragment.kind             = AccessibilityFragmentKind::TreeItem;
                focusedFragment.treeVisibleIndex = visibleIndex.value();
                focusedFragment.treeItemId       = itemId;
            }
        }
    }
    else if (const auto* grid = AccessibilityAs<Grid>(focused))
    {
        if (const auto* model = grid->GetModel(); model)
        {
            if (const std::optional<uint64_t> focusedRow = grid->GetFocusedRowId())
            {
                focusedFragment.kind      = AccessibilityFragmentKind::GridRow;
                focusedFragment.gridRowId = focusedRow.value();
            }
        }
    }
    else if (const auto* tabs = AccessibilityAs<TabControl>(focused))
    {
        // A focused tab control's focus is its selected tab, which its arrow keys move.
        const auto items = ControlModelQueryAccess::Tabs(*tabs);
        if (const std::optional<size_t> selected = tabs->GetSelectedIndex(); selected && *selected < items.size() && items[*selected].visible)
        {
            focusedFragment.kind      = AccessibilityFragmentKind::TabItem;
            focusedFragment.gridRowId = items[*selected].id;
        }
    }
    snapshot.focusedFragment = focusedFragment;
    return true;
}

[[nodiscard]] uint64_t NextAccessibilitySnapshotGeneration() noexcept
{
    static std::atomic<uint64_t> serial{0u};
    return serial.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

// Builds the whole window's snapshot from the tree, unpublished and not yet sealed. Null when the build stopped: `failure` says
// why when it failed, and stays S_OK when a callback changed the tree under it. `counted` false for the verification build of
// a test (DebugSetAccessibilityIncrementalVerificationForTest), which no counter sees.
[[nodiscard]] std::shared_ptr<AccessibilitySnapshot> BuildWholeAccessibilitySnapshot(
    WindowHostAccessibilityTarget& target, ControlHost& host, uint64_t revision, std::wstring_view windowText, bool counted, HRESULT& buildFailure)
{
    if (counted)
    {
#if DXUI_ENABLE_DIAGNOSTICS
        g_accessibilitySnapshotBuildCount.fetch_add(1u, std::memory_order_relaxed);
#endif
        ++Detail::Work().accessibility.snapshotBuilds;
    }
    auto snapshot              = std::make_shared<AccessibilitySnapshot>();
    snapshot->hwnd             = target.hwnd;
    snapshot->buildThreadId    = GetCurrentThreadId();
    snapshot->windowThreadId   = target.hwnd ? GetWindowThreadProcessId(target.hwnd, nullptr) : 0u;
    snapshot->alive            = true;
    snapshot->embedded         = target.embedded;
    snapshot->placement        = target.placement;
    snapshot->pixelsToDipScale = USER_DEFAULT_SCREEN_DPI / host.GetDpi();
    const Control* const root  = host.GetRoot();
    buildFailure               = S_OK;
    snapshot->hasRetainedRoot  = root != nullptr;
    // Sized once: a menu's rows make thousands of records, which growing vectors would move again and again. The same walk
    // indexes the mnemonic labels every record's name is looked up in (W8.3), in tree order, then by target.
    AccessibilityLabelIndexBuild labels{.building = &snapshot->labelLinks.Building()};
    uint64_t sequence             = 0u;
    const size_t semanticControls = CountAccessibilitySnapshotNavigation(root, ControlPath{}, 0u, labels, sequence);
    labels.complete               = labels.deferred.empty();
    std::ranges::stable_sort(*labels.building, {}, &AccessibilityLabelLink::target);
    // Runs after "return snapshot" has moved the pointer out: it writes through the object, which the result then owns.
    AccessibilitySnapshot* const built = snapshot.get();
    const auto keepCompletion          = wil::scope_exit([&]() noexcept { built->labelIndexComplete = labels.complete; });
    const AccessibilitySnapshotBuild build{
        target, host, root, root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{}, revision, buildFailure, &snapshot->labelLinks, &labels};
    snapshot->semanticControlOrder.Building().reserve(semanticControls);
    snapshot->controlsByAddress.Building().reserve(semanticControls);
    snapshot->controlNavigationRecords.Building().reserve(semanticControls);
    if (! AppendAccessibilitySnapshotNavigation(host, root, root, ControlPath{}, *snapshot, build))
        return nullptr;
    if (! AppendRequestedGridRows(host, target, *snapshot, build))
        return nullptr;
    if (root && ! target.embedded)
    {
        ControlPath collapsedRootPath{};
        const bool explicitStatusRoot      = root->GetAccessibilityRole() == AccessibilityRole::Status;
        snapshot->hasCollapsedSemanticRoot = TryResolveSingleSemanticRootControlPath(root, collapsedRootPath) && ! snapshot->semanticControlOrder.empty() &&
                                             (snapshot->semanticControlOrder.size() == 1u || explicitStatusRoot ||
                                              (! snapshot->controlNavigationRecords.empty() && snapshot->controlNavigationRecords.front().radioGroup)) &&
                                             AreControlPathsEqual(snapshot->semanticControlOrder.front(), collapsedRootPath);
    }
    if (! AppendAccessibilitySnapshotPointHits(host, root, ControlPath{}, *snapshot, build))
        return nullptr;
    IndexAccessibilitySnapshot(*snapshot);
    if (counted)
    {
        auto& accessibilityWork = Detail::Work().accessibility;
        accessibilityWork.snapshotNodes += snapshot->controlNavigationRecords.size();
    }
    if (! ResolveAccessibilityFocusedFragment(host, root, *snapshot, build))
        return nullptr;
    snapshot->windowName.assign(windowText);
    if (target.embedded)
        snapshot->windowName = root && ! root->GetAccessibleName().empty() ? root->GetAccessibleName() : L"Embedded controls";

    if (target.embedded && ! target.placement.hasKeyboardFocus)
    {
        snapshot->focusedFragment.reset();
        for (auto& record : snapshot->controlNavigationRecords.Building())
            record.controlHasFocus = false;
    }
    if (target.menuPopup)
        snapshot->liveMenuRecords = Detail::LiveResourceCount(Detail::LiveResource::MenuAccessibilityRecord, snapshot->controlNavigationRecords.size());
    if (! build.IsCurrent())
        return nullptr;
    return snapshot;
}

// Everything a generation holds on the heap (W8.3), each block once: the snapshot object, its records (the whole build's
// block, each record a successor allocated, the chunks and spine) with every string and part a record owns and the parts'
// own storage, the rectangles, the scope table, the label index, the paths, the address and ordinal tables and the window's
// name. A text buffer counts only where this generation alone holds it: one its control still shows is the control's, and a
// value and a text that are the same buffer count once. A rich editor's semantic document and a tree's prepared rows belong
// to their controls; a rich record's own tables count.
[[nodiscard]] uint64_t AccessibilitySnapshotHeapBytes(const AccessibilitySnapshot& snapshot) noexcept
{
    const auto shared = [](const SharedText& buffer, long holders) noexcept -> uint64_t
    {
        if (! buffer || buffer.use_count() != holders)
            return 0u;
        return 3u * sizeof(void*) + sizeof(std::wstring) + AccessibilityStringBytes(*buffer);
    };
    const auto record = [&](const AccessibilityControlNavigationSnapshot& held) noexcept
    {
        uint64_t bytes          = AccessibilityStringBytes(held.controlAccessibleName) + AccessibilityStringBytes(held.controlAccessibleHelpText) +
                                  AccessibilityStringBytes(held.controlAccessibleItemStatus) + AccessibilityStringBytes(held.controlAutomationId);
        const SharedText& value = held.controlAccessibleValue.Shared();
        const SharedText& text  = held.Text().controlAccessibleText.Shared();
        if (value && value == text)
            bytes += shared(value, 2);
        else
            bytes += shared(value, 1) + shared(text, 1);
        if (held.radioGroup)
            bytes += AccessibilitySharedObjectBytes(sizeof(RadioGroupSnapshot)) + AccessibilityVectorBytes(held.radioGroup->childPaths) +
                     AccessibilityVectorBytes(held.radioGroup->selectedPaths);
        if (held.text.Present())
        {
            const AccessibilityTextRecord& part = held.Text();
            bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityTextRecord)) + AccessibilityVectorBytes(part.controlTextSelectionBoundsDip) +
                     AccessibilityStringBytes(part.passwordRevealButtonAccessibleName);
            if (const auto& rich = part.controlRichText)
                bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityRichTextSnapshot)) + AccessibilityVectorBytes(rich->bounds) +
                         AccessibilityVectorBytes(rich->copyBounds) + AccessibilityVectorBytes(rich->underlinedLinks) +
                         AccessibilityVectorBytes(rich->annotations) + AccessibilityVectorBytes(rich->annotationTypes) +
                         AccessibilityVectorBytes(rich->formatRuns) + AccessibilityStringBytes(rich->bodyFont) + AccessibilityStringBytes(rich->codeFont) +
                         AccessibilityStringBytes(rich->copyName);
        }
        if (held.range.Present())
            bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityRangeRecord));
        if (held.grid.Present())
        {
            const AccessibilityGridRecord& part = held.Grid();
            bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityGridRecord)) + AccessibilityVectorBytes(part.gridHeaders) +
                     AccessibilityVectorBytes(part.gridRows) + AccessibilityVectorBytes(part.gridCells) + AccessibilityVectorBytes(part.gridVisibleColumns) +
                     AccessibilityVectorBytes(part.gridColumnDisplayOrder) + AccessibilityVectorBytes(part.gridVisibleRows) +
                     AccessibilityVectorBytes(part.gridVisibleRowIds) + AccessibilityVectorBytes(part.selectedGridRowIds) +
                     AccessibilityStringBytes(part.gridPendingStateText) + AccessibilityStringBytes(part.gridFailedStateText);
            for (const auto& header : part.gridHeaders)
                bytes += AccessibilityStringBytes(header.gridHeaderName);
            for (const auto& row : part.gridRows)
                bytes += AccessibilityStringBytes(row.gridRowAccessibleName);
            for (const auto& cell : part.gridCells)
                bytes += AccessibilityStringBytes(cell.gridCellAccessibleText) + AccessibilityStringBytes(cell.gridCellHelpText);
        }
        if (held.tree.Present())
        {
            const AccessibilityTreeRecord& part = held.Tree();
            bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityTreeRecord)) + AccessibilityVectorBytes(part.selectedTreeItemIds) +
                     AccessibilityVectorBytes(part.treeItems);
            for (const auto& item : part.treeItems)
                bytes += AccessibilityStringBytes(item.text) + AccessibilityStringBytes(item.badgeText);
        }
        if (held.tabs.Present())
        {
            const AccessibilityTabRecord& part = held.Tabs();
            bytes += AccessibilitySharedObjectBytes(sizeof(AccessibilityTabRecord)) + AccessibilityVectorBytes(part.tabItems);
            for (const auto& item : part.tabItems)
                bytes += AccessibilityStringBytes(item.title);
        }
        return bytes;
    };
    return AccessibilitySharedObjectBytes(sizeof(AccessibilitySnapshot)) + AccessibilityStringBytes(snapshot.windowName) +
           snapshot.controlNavigationRecords.HeapBytes(record) + snapshot.pointHitRecords.HeapBytes() + snapshot.scrollScopes.HeapBytes() +
           snapshot.labelLinks.HeapBytes() + snapshot.semanticControlOrder.HeapBytes() + snapshot.controlsByAddress.HeapBytes() +
           snapshot.controlRecordsByPath.HeapBytes() + snapshot.pointHitsByFragment.HeapBytes();
}

// Whether the next publication may be a successor of `previous` that shares its unmarked records (W8.2): the host's marks
// apply to that very generation, no whole-window mutation and no undeclared invalidation came since, every move of the
// interaction and hit revisions was a marked one, the host can see every attached control's hit testing (so a structure
// change would have moved a revision), and the scale and placement are those `previous` was built at.
[[nodiscard]] bool MayPublishAccessibilitySuccessor(const WindowHostAccessibilityTarget& target,
                                                    const ControlHost& host,
                                                    const AccessibilitySnapshot* previous,
                                                    const Detail::AccessibilityRecordMarks& marks) noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (g_accessibilityWholePublicationForTest.load(std::memory_order_acquire))
        return false;
#endif
    if (marks.wholeOwed || marks.overflow || marks.unattested || ! previous || ! previous->alive || ! previous->hasRetainedRoot ||
        ! previous->controlNavigationRecords.IsSealed() || previous->generation == 0u || previous->generation != marks.baseGeneration || ! host.GetRoot())
        return false;
    const AccessibilityRevisions revisions = ReadAccessibilityRevisions(host);
    if (revisions.interaction != marks.interactionRevision || revisions.hit != marks.hitRevision ||
        EmbeddedAccessibilityAccess::UnreportedHitControls(host) != 0u)
        return false;
    if (previous->pixelsToDipScale != USER_DEFAULT_SCREEN_DPI / host.GetDpi())
        return false;
    const auto& was = previous->placement;
    const auto& now = target.placement;
    return ! target.embedded || (was.viewport.left == now.viewport.left && was.viewport.top == now.viewport.top && was.viewport.width == now.viewport.width &&
                                 was.viewport.height == now.viewport.height && was.hasKeyboardFocus == now.hasKeyboardFocus);
}

// A publication that was not deferred: one that carried a geometry mark is the host's last geometry publication (the interval
// runs from it), and it spends any deferral it published.
void NoteGeometryPublished(Detail::AccessibilityRecordMarks& marks, WindowHostAccessibilityTarget& target, uint64_t now, bool anyGeometry) noexcept
{
    if (anyGeometry)
    {
        marks.geometryPublished         = true;
        marks.lastGeometryPublicationMs = now;
    }
    marks.geometryDeferred = false;
    target.geometryDeferredForQuery.store(false, std::memory_order_release);
}

// Coalescing of geometry-only publications (W8.2): called where a publication is about to follow from marks (a window host's
// posted flush, an embedded UpdateAccessibility), never for a client's query. A publication whose marks are all geometry
// and that would be incremental waits when the last geometry publication is less than kGeometryPublicationIntervalMs old on
// the host's clock, unless the layout settled (no geometry mark since it was last deferred) or a wake made it due. The
// deferral asks the host's frame schedule for a wake (AccessibilityGeometryWakeDueTickMs, SettleAccessibilityGeometry).
[[nodiscard]] bool DeferGeometryOnlyPublication(WindowHostAccessibilityTarget& target, ControlHost& host) noexcept
{
    Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(host);
    if (! marks || marks->count == 0u)
        return false;
    // A provider query can publish geometry ahead of the event baseline without creating a semantic event. Drain
    // any semantic delta and explicit caret/conversion events before coalescing later geometry.
    const auto published     = target.snapshot.load(std::memory_order_acquire);
    const bool eventsPending = target.pendingTextEventCount != 0u ||
                               (target.eventBaseline && published && target.eventBaseline->semanticEventGeneration != published->semanticEventGeneration);
    // Geometry and scroll updates both defer/coalesce within kGeometryPublicationIntervalMs so bursts settle cleanly;
    // any query reader still flushes pending marks immediately through FlushForClientRequest.
    constexpr auto geometry = static_cast<uint8_t>(AccessibilityRecordAspect::Geometry) | static_cast<uint8_t>(AccessibilityRecordAspect::Scroll);
    bool geometryOnly = true, anyGeometry = false;
    for (size_t index = 0u; index < marks->count; ++index)
    {
        const uint8_t aspects = marks->marks[index].aspects;
        geometryOnly          = geometryOnly && aspects != 0u && (aspects & ~geometry) == 0u;
        anyGeometry           = anyGeometry || (aspects & geometry) != 0u;
    }
    // A window host that presents no frame (hidden, minimized, presentation off, hidden through an ancestor: the frame
    // schedule's own predicate) holds its schedule, so nothing would publish a deferral: it publishes at once. An embedded
    // view is not this case: its application's next UpdateAccessibility publishes its deferral or ends it.
    if (! target.embedded && HostPresentsNoFrame(host))
    {
        marks->geometryDeferred = false;
        marks->geometryDue      = false;
        target.geometryDeferredForQuery.store(false, std::memory_order_release);
        return false;
    }
    const uint64_t now = host.GetAnimationTickMs();
    if (target.embedded && target.ResolveHost() != &host)
        return false; // The application clock can retire the attachment before we use its marks again.
    const bool due    = std::exchange(marks->geometryDue, false);
    const bool recent = marks->geometryPublished && (now < marks->lastGeometryPublicationMs ||
                                                     now - marks->lastGeometryPublicationMs < Detail::AccessibilityRecordMarks::kGeometryPublicationIntervalMs);
    const bool settled = marks->geometryDeferred && marks->geometryMarks == marks->geometryMarksAtDeferral;
    if (geometryOnly && ! eventsPending && ! due && recent && ! settled && MayPublishAccessibilitySuccessor(target, host, published.get(), *marks))
    {
        const bool wasDeferred         = std::exchange(marks->geometryDeferred, true);
        marks->geometryMarksAtDeferral = marks->geometryMarks;
        marks->geometryDeferredAtMs    = now;
        // A clock still at the time of the host's last wake, or of the dispatcher's last periodic tick, holds a frame's time:
        // the deferral is later than it reads, so the next wake dates it (SettleAccessibilityGeometry).
        marks->geometryDeferralUndated = now == marks->geometryWakeMs || AnimationClockHoldsAtTick(now);
        ++Detail::Work().accessibility.geometryPublicationsDeferred;
        // A client's query off the owner thread reads the published snapshot: it asks the owner for a publication instead.
        if (! target.embedded)
            target.geometryDeferredForQuery.store(true, std::memory_order_release);
        if (! wasDeferred)
        {
            // An embedded view's schedule change invalidates it so the application prepares again; that repaint is declared.
            const AttestedInvalidation attested(&host);
            EmbeddedAccessibilityAccess::FrameScheduleChanged(host);
        }
        return true;
    }
    NoteGeometryPublished(*marks, target, now, anyGeometry);
    return false;
}

// A client's request (a root provider request, a query on the owner thread, a query from another thread that asked the owner to publish) publishes the pending
// marks at once: such a publication is never coalesced (W8.2) and is counted apart (accessibility.queryPublications). One that carried a geometry change is the
// host's last geometry publication, so the interval runs from it, and it spends a deferral it published (the publication itself also ends the deferral and the
// due flag; the schedule needs no notice, as on the flush side).
void FlushForClientRequest(WindowHostAccessibilityTarget& target) noexcept
{
    ControlHost* const host                       = target.embedded ? nullptr : target.ResolveHost();
    Detail::AccessibilityRecordMarks* const marks = host ? EmbeddedAccessibilityAccess::Marks(*host) : nullptr;
    bool anyGeometry                              = false;
    constexpr auto geometry = static_cast<uint8_t>(AccessibilityRecordAspect::Geometry) | static_cast<uint8_t>(AccessibilityRecordAspect::Scroll);
    if (marks && host)
        for (size_t index = 0u; index < marks->count; ++index)
            anyGeometry = anyGeometry || (marks->marks[index].aspects & geometry) != 0u;
    const uint64_t published = target.publishedRevision;
    static_cast<void>(FlushNativeAccessibilitySnapshot(target));
    if (target.publishedRevision == published)
        return;
    ++Detail::Work().accessibility.queryPublications;
    if (marks && host && target.ResolveHost() == host)
        NoteGeometryPublished(*marks, target, host->GetAnimationTickMs(), anyGeometry);
}

// The path of `control` below `root` through the live tree, and whether every ancestor is enabled. False when it is not there.
[[nodiscard]] bool LiveAccessibilityPathOf(const Control* root, const Control& control, ControlPath& path, bool& ancestorsEnabled) noexcept
{
    std::array<uint16_t, kAccessibilityMaxDepth> reversed{};
    uint32_t depth   = 0u;
    ancestorsEnabled = true;
    for (const Control* child = &control; child != root;)
    {
        const Control* const parent = ControlModelQueryAccess::LogicalParent(*child);
        if (! parent || depth >= kAccessibilityMaxDepth)
            return false;
        size_t index = (std::numeric_limits<size_t>::max)();
        size_t read  = 0u;
        for (size_t candidate = 0u; candidate < parent->GetLogicalChildCount(); ++candidate)
        {
            ++read;
            if (parent->GetLogicalChild(candidate) == child)
            {
                index = candidate;
                break;
            }
        }
        Detail::Work().accessibility.pathChildReads += read;
        if (index > (std::numeric_limits<uint16_t>::max)())
            return false;
        reversed[depth++] = static_cast<uint16_t>(index);
        ancestorsEnabled  = ancestorsEnabled && parent->IsEnabled();
        child             = parent;
    }
    path.depth = depth;
    for (uint32_t level = 0u; level < depth; ++level)
        path.indices[level] = reversed[depth - 1u - level];
    return true;
}

// The control a record's path names, reached as the whole build reaches it: down from `root` by child index, every control on
// the way visible, with whether all of them are enabled. O(depth): the upward LiveAccessibilityPathOf searches each parent's
// children for the index, which costs a re-read record the size of its siblings (W8.3: 2,000 fields of one 10,000-control
// panel made 10^7 child reads, more than a whole build). Null when the path no longer leads to a visible control.
[[nodiscard]] const Control* ResolveAccessibilityRecordControl(const Control* root, const ControlPath& path, bool& ancestorsEnabled) noexcept
{
    CountAccessibilityResolutionVisits(path.depth + 1u);
    Detail::Work().accessibility.pathChildReads += path.depth;
    ancestorsEnabled       = true;
    const Control* current = root;
    for (uint32_t depth = 0u; depth < path.depth; ++depth)
    {
        if (! current || ! current->IsVisible() || path.indices[depth] >= current->GetLogicalChildCount())
            return nullptr;
        ancestorsEnabled = ancestorsEnabled && current->IsEnabled();
        current          = current->GetLogicalChild(path.indices[depth]);
    }
    return current && current->IsVisible() ? current : nullptr;
}

std::optional<uint32_t> FindControlRecordOrdinalByAddress(const AccessibilitySnapshot& snapshot, const Control* control) noexcept;

// The live path of a marked control (W8.3): a control `previous` holds a record of is still at that record's path when the
// path leads to it (the same control, the same lifetime), found in O(depth); any other control (a panel holding no record,
// one moved) is found by the upward walk. False when it is no longer below `root`.
[[nodiscard]] bool MarkedAccessibilityPath(const Control* root, const AccessibilitySnapshot& previous, const Control& control, ControlPath& path) noexcept
{
    if (! AccessibilityLegacyRecordReads())
        if (const std::optional<uint32_t> ordinal = FindControlRecordOrdinalByAddress(previous, &control))
        {
            const AccessibilityControlNavigationSnapshot& held = previous.controlNavigationRecords[ordinal.value()];
            bool ancestorsEnabled                              = true;
            if (ResolveAccessibilityRecordControl(root, held.path, ancestorsEnabled) == &control &&
                SameControlLifetime(held.controlLifetime, GetControlLifetimeToken(control)))
            {
                path = held.path;
                return true;
            }
        }
    bool ancestorsEnabled = true;
    return LiveAccessibilityPathOf(root, control, path, ancestorsEnabled);
}

// Tree order is the order of paths compared index by index, a path before its extensions: the order of a snapshot's records.
[[nodiscard]] bool AccessibilityPathPrecedes(const ControlPath& first, const ControlPath& second) noexcept
{
    const uint32_t shared = (std::min)(first.depth, second.depth);
    for (uint32_t level = 0u; level < shared; ++level)
        if (first.indices[level] != second.indices[level])
            return first.indices[level] < second.indices[level];
    return first.depth < second.depth;
}

[[nodiscard]] bool AccessibilityPathStartsWith(const ControlPath& path, const ControlPath& prefix) noexcept
{
    if (path.depth < prefix.depth)
        return false;
    for (uint32_t level = 0u; level < prefix.depth; ++level)
        if (path.indices[level] != prefix.indices[level])
            return false;
    return true;
}

// Whether `path` names a ScrollPanel that is a scroll scope of `snapshot` (W8.3).
[[nodiscard]] bool FindAccessibilityScrollScope(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    for (size_t index = 1u; index < snapshot.scrollScopes.size(); ++index)
        if (! snapshot.scrollScopes[index].effects && AreControlPathsEqual(snapshot.scrollScopes[index].path, path))
            return true;
    return false;
}

// The scroll scopes of `previous` with their contexts read again from their panels (W8.3), as the rectangle walk computes
// them: a scope after the one around it. False when a panel is no longer at its path; the publication then builds whole.
[[nodiscard]] bool RecomputeAccessibilityScrollScopes(const Control* root, const AccessibilitySnapshot& previous, AccessibilitySnapshot& successor)
{
    std::vector<AccessibilityScrollScope>& scopes = successor.scrollScopes.Building();
    scopes.reserve(previous.scrollScopes.size());
    for (size_t index = 0u; index < previous.scrollScopes.size(); ++index)
    {
        const AccessibilityScrollScope& was = previous.scrollScopes[index];
        if (index == 0u)
        {
            scopes.push_back(was);
            continue;
        }
        if (was.parent >= index)
            return false;
        if (was.overlay)
        {
            const Control* const layer = ResolveControlAtPath(root, was.path);
            if (! layer || PaintExtentAccess::Kind(*layer) != PaintKind::PopupLayer)
                return false;
            scopes.push_back(MakeAccessibilityOverlayScope(scopes[was.parent], was.parent, was.path));
            continue;
        }
        if (was.effects)
        {
            const Control* const control = ResolveControlAtPath(root, was.path);
            if (! control || ! RenderEffectsAccess::Has(*control))
                return false;
            scopes.push_back(MakeAccessibilityEffectsScope(scopes[was.parent], was.parent, *control, was.path));
            continue;
        }
        const auto* panel = AccessibilityAs<ScrollPanel>(ResolveControlAtPath(root, was.path));
        if (! panel)
            return false;
        scopes.push_back(MakeAccessibilityScrollScope(scopes[was.parent], was.parent, *panel, was.path));
    }
    return true;
}

// The successor of `previous` for the host's marks (W8.2): each marked record, and every record of a marked geometry's subtree,
// re-read from its control; every bounding rectangle again when geometry moved; everything else shared. Null with `whole` set
// when the marks cannot be followed (a control no longer at its place, too many records), so the caller builds the whole
// window; null with `whole` clear when the build stopped as a whole build would (a failure, a callback changing the tree).
[[nodiscard]] std::shared_ptr<AccessibilitySnapshot> BuildAccessibilitySuccessor(WindowHostAccessibilityTarget& target,
                                                                                 ControlHost& host,
                                                                                 const AccessibilitySnapshot& previous,
                                                                                 const Detail::AccessibilityRecordMarks& marks,
                                                                                 uint64_t revision,
                                                                                 std::wstring_view windowText,
                                                                                 HRESULT& buildFailure,
                                                                                 bool& whole,
                                                                                 AccessibilityRecordArray::SuccessorCost& cost)
{
    whole                     = true;
    buildFailure              = S_OK;
    const Control* const root = host.GetRoot();
    // The label index is the previous generation's: a successor shares its structure, and a label's new target builds whole.
    AccessibilityLabelIndexBuild labels{.complete = previous.labelIndexComplete};
    const AccessibilitySnapshotBuild build{target, host, root, GetControlLifetimeToken(*root), revision, buildFailure, &previous.labelLinks, &labels};
    const auto& records = previous.controlNavigationRecords;
    std::vector<uint32_t> ordinals;
    ordinals.reserve(marks.count * 2u);
    bool geometry      = false;
    bool scrolled      = false;
    bool geometryOnly  = marks.count != 0u;
    const auto addPath = [&](const ControlPath& path)
    {
        if (const std::optional<uint32_t> ordinal = FindControlRecordOrdinal(previous, path))
            ordinals.push_back(ordinal.value());
    };
    for (size_t index = 0u; index < marks.count; ++index)
    {
        const Detail::AccessibilityRecordMark& mark = marks.marks[index];
        ControlPath path{};
        if (! mark.control || mark.lifetime.expired() || ! MarkedAccessibilityPath(root, previous, *mark.control, path))
            return nullptr;
        constexpr auto geometryAspect = static_cast<uint8_t>(AccessibilityRecordAspect::Geometry);
        constexpr auto scrollAspect   = static_cast<uint8_t>(AccessibilityRecordAspect::Scroll);
        uint8_t aspects               = mark.aspects;
        geometryOnly                  = geometryOnly && aspects != 0u && (aspects & ~(geometryAspect | scrollAspect)) == 0u;
        // A scroll of a ScrollPanel that is a scroll scope of the previous generation moves that scope alone (W8.3): nothing
        // in its content changed. Any other scroll mark, or one with a geometry change besides, is a geometry change.
        if ((aspects & scrollAspect) != 0u)
        {
            if ((aspects & geometryAspect) == 0u && FindAccessibilityScrollScope(previous, path))
                scrolled = true;
            else
                aspects = static_cast<uint8_t>(aspects | geometryAspect);
            aspects = static_cast<uint8_t>(aspects & ~scrollAspect);
        }
        if ((aspects & geometryAspect) != 0u)
        {
            // Every rectangle is rebuilt. Of the subtree's records (contiguous in tree order: the first at or after the path,
            // then while it is a prefix) only those whose published content follows their bounds through the library's own
            // geometry are read again: a text control's selection rectangles and visible range, a grid's visible rows and
            // columns, a tree's rows, and the marked tab control's own headers (its header offset follows its width). A
            // control whose record otherwise changes with its bounds marks it itself (a Splitter's range and clamped position,
            // in its OnBoundsChanged). A button, a label, a slider or a panel holds none: what a panel's resize changes
            // reaches its children through their own SetBounds.
            geometry   = true;
            auto first = std::ranges::lower_bound(previous.semanticControlOrder, path, AccessibilityPathPrecedes);
            for (; first != previous.semanticControlOrder.end() && AccessibilityPathStartsWith(*first, path); ++first)
            {
                const size_t ordinal                               = static_cast<size_t>(first - previous.semanticControlOrder.begin());
                const AccessibilityControlNavigationSnapshot& held = records[ordinal];
                const bool marked                                  = first->depth == path.depth;
                if (held.controlSupportsText || held.isGrid || held.isTree || held.Text().controlRichText || held.hasPasswordRevealButton ||
                    (marked && held.isTabControl))
                    ordinals.push_back(static_cast<uint32_t>(ordinal));
            }
        }
        if (aspects != 0u && (aspects & geometryAspect) != aspects)
        {
            addPath(path);
            // A control that publishes rectangles of its own parts (a tab control's headers, a grid's or tree's rows and cells,
            // a field's reveal button, a combo box's open popup) can move them when its name or value changes, without any
            // bounds change (a longer tab title widens its header and moves the next ones): its rectangles are rebuilt too.
            if (const std::optional<uint32_t> ordinal = FindControlRecordOrdinal(previous, path))
            {
                const AccessibilityControlNavigationSnapshot& held = records[ordinal.value()];
                if (held.isTabControl || held.isGrid || held.isTree || held.hasPasswordRevealButton || AccessibilityAs<ComboBox>(mark.control))
                    geometry = true;
            }
        }
        // A label's text names its mnemonic target too. Resolve that target from the previous immutable
        // generation: Label keeps only the consumer's raw pointer, which can already name a retired object.
        if ((mark.aspects & static_cast<uint8_t>(AccessibilityRecordAspect::Name)) != 0u)
            if (const auto* label = AccessibilityAs<Label>(mark.control))
            {
                const uintptr_t currentTarget = reinterpret_cast<uintptr_t>(label->GetMnemonicTarget());
                const auto link               = std::ranges::find_if(previous.labelLinks, [&](const AccessibilityLabelLink& candidate) noexcept {
                    return candidate.label == label && SameControlLifetime(candidate.lifetime, mark.lifetime);
                });
                // Binding changes publish whole. Keep that fail-closed here too, so a target added or rebound after
                // the previous generation can never be mistaken for that generation's address-only association.
                if ((link == previous.labelLinks.end() && currentTarget != 0u) || (link != previous.labelLinks.end() && link->target != currentTarget))
                    return nullptr;
                if (link != previous.labelLinks.end())
                {
                    const auto address = std::ranges::lower_bound(previous.controlsByAddress, link->target, {}, &AccessibilityControlAddress::address);
                    if (address != previous.controlsByAddress.end() && address->address == link->target)
                        ordinals.push_back(address->ordinal);
                }
            }
    }
    std::ranges::sort(ordinals);
    ordinals.erase(std::ranges::unique(ordinals).begin(), ordinals.end());
    if (ordinals.size() > (std::max)(size_t{16u}, records.size() / 4u))
        return nullptr;
    std::vector<AccessibilityRecordArray::Replacement> replacements;
    replacements.reserve(ordinals.size());
    for (const uint32_t ordinal : ordinals)
    {
        const AccessibilityControlNavigationSnapshot& old = records[ordinal];
        // A grid's record also carries the rows clients asked for (AppendRequestedGridRows): the whole build adds them.
        if (old.isGrid && target.requestedGridRowCount != 0u)
            return nullptr;
        // The control at the record's path, the same one (its lifetime) and still a record: then its path is the record's.
        bool ancestorsEnabled        = true;
        const Control* const control = ResolveAccessibilityRecordControl(root, old.path, ancestorsEnabled);
        if (! control || ! SameControlLifetime(old.controlLifetime, GetControlLifetimeToken(*control)) || ! IsSemanticAccessibilityControl(control))
            return nullptr;
        // Before W8.3 the path was also found upward, searching each parent's children (the test seam keeps that read).
        if (ControlPath live{};
            AccessibilityLegacyRecordReads() && (! LiveAccessibilityPathOf(root, *control, live, ancestorsEnabled) || ! AreControlPathsEqual(live, old.path)))
            return nullptr;
        auto record = std::make_shared<AccessibilityControlNavigationSnapshot>();
        if (! FillAccessibilityControlRecord(host, root, control, old.path, build, ancestorsEnabled && control->IsEnabled(), *record))
        {
            whole = false;
            return nullptr;
        }
        // Its name looked a label up in an index without the deferred subtrees' labels: the whole build completes it.
        if (labels.incompleteMet)
            return nullptr;
        if (target.embedded && ! target.placement.hasKeyboardFocus)
            record->controlHasFocus = false;
        geometryOnly = geometryOnly && old.controlHasFocus == record->controlHasFocus;
        replacements.push_back({ordinal, std::move(record)});
    }

    auto successor                      = std::make_shared<AccessibilitySnapshot>();
    successor->hwnd                     = previous.hwnd;
    successor->embedded                 = previous.embedded;
    successor->placement                = target.placement;
    successor->buildThreadId            = GetCurrentThreadId();
    successor->windowThreadId           = previous.windowThreadId;
    successor->alive                    = true;
    successor->hasRetainedRoot          = true;
    successor->hasCollapsedSemanticRoot = previous.hasCollapsedSemanticRoot;
    successor->pixelsToDipScale         = previous.pixelsToDipScale;
    successor->semanticControlOrder     = previous.semanticControlOrder;
    successor->controlsByAddress        = previous.controlsByAddress;
    successor->controlRecordsByPath     = previous.controlRecordsByPath;
    successor->controlNavigationRecords = records.WithReplaced(replacements, cost);
    successor->labelLinks               = previous.labelLinks;
    successor->labelIndexComplete       = previous.labelIndexComplete;
    if (geometry)
    {
        // A move rebuilds every rectangle and scroll scope, once, with no record.
        ++Detail::Work().accessibility.pointHitRebuilds;
        if (! AppendAccessibilitySnapshotPointHits(host, root, ControlPath{}, *successor, build))
        {
            whole = false;
            return nullptr;
        }
        IndexAccessibilityPointHits(*successor);
    }
    else
    {
        // Rectangles are relative to their scroll scopes (W8.3): a scroll recomputes the scopes' contexts and shares them all.
        successor->pointHitRecords     = previous.pointHitRecords;
        successor->pointHitsByFragment = previous.pointHitsByFragment;
        if (! scrolled)
            successor->scrollScopes = previous.scrollScopes;
        else if (RecomputeAccessibilityScrollScopes(root, previous, *successor))
            ++Detail::Work().accessibility.scrollScopeUpdates;
        else
            return nullptr;
    }
    if (! ResolveAccessibilityFocusedFragment(host, root, *successor, build))
    {
        whole = false;
        return nullptr;
    }
    successor->windowName.assign(windowText);
    if (target.embedded)
    {
        successor->windowName = ! root->GetAccessibleName().empty() ? root->GetAccessibleName() : L"Embedded controls";
        if (! target.placement.hasKeyboardFocus)
            successor->focusedFragment.reset();
    }
    if (target.menuPopup)
        successor->liveMenuRecords = Detail::LiveResourceCount(Detail::LiveResource::MenuAccessibilityRecord, successor->controlNavigationRecords.size());
    whole = false;
    if (! build.IsCurrent())
        return nullptr;
    // This path inherits the event state only for marks recording bounds changes alone. A focus change found while
    // rebuilding the geometry starts its own generation too.
    if (geometryOnly && SameFocusedElement(previous, *successor))
        successor->semanticEventGeneration = previous.semanticEventGeneration;
    return successor;
}

#if DXUI_ENABLE_DIAGNOSTICS
void VerifyAccessibilitySuccessor(
    WindowHostAccessibilityTarget& target, ControlHost& host, uint64_t revision, std::wstring_view windowText, const AccessibilitySnapshot& successor);
#endif

WindowHostSnapshotChanges PublishWindowHostAccessibilitySnapshot(WindowHostAccessibilityTarget& target, ControlHost& host)
{
    const uint64_t revision = target.dirtyRevision;
    // WM_GETTEXT can run application code. Read it before borrowing any control/model, then revalidate the attachment.
    wchar_t windowText[128]{};
    const int length = target.hwnd ? GetWindowTextW(target.hwnd, windowText, static_cast<int>(std::size(windowText))) : 0;
    if (target.ResolveHost() != &host || (! target.embedded && revision != target.dirtyRevision))
        return {};
    const std::wstring_view text(windowText, static_cast<size_t>((std::max)(0, length)));
    // What the host noted since the publication its marks apply to, read before the build: a note the build's callbacks make
    // moves the epoch, and the next publication is then whole.
    Detail::AccessibilityRecordMarks& marks = EmbeddedAccessibilityAccess::EnsureMarks(host);
    const uint64_t epoch                    = marks.epoch;
    const AccessibilityRevisions revisions  = ReadAccessibilityRevisions(host);
    const auto published                    = target.snapshot.load(std::memory_order_acquire);
    HRESULT buildFailure                    = S_OK;
    bool whole                              = true;
    AccessibilityRecordArray::SuccessorCost cost{};
    std::shared_ptr<AccessibilitySnapshot> snapshot;
    if (MayPublishAccessibilitySuccessor(target, host, published.get(), marks))
    {
        snapshot = BuildAccessibilitySuccessor(target, host, *published, marks, revision, text, buildFailure, whole, cost);
        // A failed successor may have called a model that retired the attachment. Its old host cannot build a fallback.
        if (! snapshot && whole && (target.ResolveHost() != &host || revision != target.dirtyRevision))
            return WindowHostSnapshotChanges{.result = buildFailure};
    }
    if (! snapshot && whole)
        snapshot = BuildWholeAccessibilitySnapshot(target, host, revision, text, true, buildFailure);
    if (! snapshot)
    {
        WindowHostSnapshotChanges failure;
        failure.result = buildFailure;
        return failure;
    }
    snapshot->controlNavigationRecords.Seal();
#if DXUI_ENABLE_DIAGNOSTICS
    if (! whole)
    {
        VerifyAccessibilitySuccessor(target, host, revision, text, *snapshot);
        // The verification build also reads application models. Keep any mutation it observed for the next turn.
        if (target.ResolveHost() != &host || target.dirtyRevision != revision)
            return {};
    }
#endif
    snapshot->generation = NextAccessibilitySnapshotGeneration();
    if (snapshot->semanticEventGeneration == 0u)
        snapshot->semanticEventGeneration = snapshot->generation;
    if (whole)
        Detail::Work().accessibility.snapshotBytes += AccessibilitySnapshotHeapBytes(*snapshot);
#if DXUI_ENABLE_DIAGNOSTICS
    g_accessibilityPublicationCount.fetch_add(1u, std::memory_order_relaxed);
#endif
    if (! whole)
    {
        auto& accessibilityWork = Detail::Work().accessibility;
        ++accessibilityWork.incrementalPublications;
        accessibilityWork.recordsCloned += cost.records;
        accessibilityWork.chunksCloned += cost.chunks;
        accessibilityWork.spineBytes += cost.bytes;
    }
    WindowHostSnapshotChanges changes{};
    // An embedded view diffs against the snapshot its last UpdateAccessibility raised events for, so a publication made in
    // between (an uncached GetItem row) leaves the changes since then to be raised.
    std::shared_ptr<const AccessibilitySnapshot> previous =
        target.embedded && ! target.eventBaseline ? target.snapshot.load(std::memory_order_acquire) : target.eventBaseline;
    if (! previous || ! previous->alive)
        previous = std::move(target.diffBaseline); // A root swap's stand-in: compare with the tree before it.
    target.diffBaseline.reset();
    if (target.embedded && previous && previous->alive && previous->hasRetainedRoot && InvokeNativeUia(UiaClientsAreListening))
    {
        changes.focusMoved = ! SameFocusedElement(*previous, *snapshot);
        changes.selections = CollectSelectionChanges(*previous, *snapshot);
    }
    const uint64_t generation = snapshot->generation;
    PublishAccessibilitySnapshot(target, std::move(snapshot));
    // The marks are spent: the next ones apply to this generation. A note made during the build may not be in it.
    for (size_t index = 0u; index < marks.count; ++index)
        marks.marks[index] = {};
    marks.count            = 0u;
    marks.overflow         = false;
    marks.unattested       = false;
    marks.flushRequested   = false;
    marks.dormant          = false;
    marks.geometryDeferred = false; // Whatever published carried the deferred geometry too.
    marks.geometryDue      = false;
    target.geometryDeferredForQuery.store(false, std::memory_order_release);
    marks.wholeOwed           = marks.epoch != epoch;
    marks.baseGeneration      = generation;
    marks.interactionRevision = revisions.interaction;
    marks.hitRevision         = revisions.hit;
    if (! target.embedded)
    {
        target.publishedRevision = revision;
        // A publication only unheard changes led to (made while no client listened, and published by a later query) becomes
        // the event baseline: nobody is owed their events, and a client that then queried reads them. Left in place, the
        // baseline would hold a state no client saw last, and a change back to it would raise nothing.
        if (! target.eventBaseline || (target.unheardChanges && ! target.heardChanges))
            target.eventBaseline = target.snapshot.load(std::memory_order_acquire);
        target.heardChanges   = false;
        target.unheardChanges = false;
    }
    return changes;
}

#if DXUI_ENABLE_DIAGNOSTICS
// The verification of an incremental publication (W8.2, test only): a whole build of the same tree at the same moment, never
// published and never counted, compared field by field with the successor. The first difference names the field.
[[nodiscard]] bool SameAccessibilityRect(const D2D1_RECT_F& first, const D2D1_RECT_F& second) noexcept
{
    const auto sameFloat = [](float a, float b) noexcept { return std::isfinite(a) && std::isfinite(b) && a == b; };
    return sameFloat(first.left, second.left) && sameFloat(first.top, second.top) && sameFloat(first.right, second.right) &&
           sameFloat(first.bottom, second.bottom);
}

[[nodiscard]] bool SameAccessibilityTransform(const D2D1_MATRIX_3X2_F& first, const D2D1_MATRIX_3X2_F& second) noexcept
{
    return first._11 == second._11 && first._12 == second._12 && first._21 == second._21 && first._22 == second._22 && first._31 == second._31 &&
           first._32 == second._32;
}

[[nodiscard]] bool SameAccessibilityRects(std::span<const D2D1_RECT_F> first, std::span<const D2D1_RECT_F> second) noexcept
{
    return std::ranges::equal(first, second, SameAccessibilityRect);
}

[[nodiscard]] bool SameOptionalAccessibilityRects(std::span<const std::optional<D2D1_RECT_F>> first,
                                                  std::span<const std::optional<D2D1_RECT_F>> second) noexcept
{
    return std::ranges::equal(first, second, [](const std::optional<D2D1_RECT_F>& a, const std::optional<D2D1_RECT_F>& b) noexcept {
        return a.has_value() == b.has_value() && (! a || SameAccessibilityRect(*a, *b));
    });
}

// A rich text record's links, annotations, annotation types and format runs, element by element.
[[nodiscard]] bool SameAccessibilityRichContent(const AccessibilityRichTextSnapshot& x, const AccessibilityRichTextSnapshot& y) noexcept
{
    const auto sameAnnotation = [](const AccessibilityRichAnnotation& first, const AccessibilityRichAnnotation& second) noexcept
    {
        return first.source == second.source && first.kind == second.kind && first.bounds.has_value() == second.bounds.has_value() &&
               (! first.bounds || SameAccessibilityRect(*first.bounds, *second.bounds));
    };
    const auto sameTypes = [](const AccessibilityAnnotationTypes& first, const AccessibilityAnnotationTypes& second) noexcept
    { return first.source == second.source && first.mask == second.mask; };
    const auto sameRun = [](const RichText::StyleRun& first, const RichText::StyleRun& second) noexcept
    { return first.start == second.start && first.length == second.length && first.flags == second.flags && first.heading == second.heading; };
    return x.underlinedLinks == y.underlinedLinks && std::ranges::equal(x.annotations, y.annotations, sameAnnotation) &&
           std::ranges::equal(x.annotationTypes, y.annotationTypes, sameTypes) && std::ranges::equal(x.formatRuns, y.formatRuns, sameRun);
}

[[nodiscard]] const char* FirstAccessibilityRecordDifference(const AccessibilityControlNavigationSnapshot& a,
                                                             const AccessibilityControlNavigationSnapshot& b) noexcept
{
#define DXUI_SAME_FIELD(field)                                                                                                                                 \
    if (! (a.field == b.field))                                                                                                                                \
        return #field;
#define DXUI_SAME_PART_FIELD(part, field)                                                                                                                      \
    if (! (a.part().field == b.part().field))                                                                                                                  \
        return #field;
    if (! AreControlPathsEqual(a.path, b.path))
        return "path";
    if (! SameControlLifetime(a.controlLifetime, b.controlLifetime))
        return "controlLifetime";
    DXUI_SAME_FIELD(controlIdentity)
    DXUI_SAME_FIELD(controlTypeId)
    DXUI_SAME_FIELD(controlAccessibleName)
    DXUI_SAME_FIELD(controlAccessibleHelpText)
    DXUI_SAME_FIELD(controlAccessibleItemStatus)
    DXUI_SAME_FIELD(controlLabelIdentity)
    DXUI_SAME_FIELD(controlRequiredForForm)
    DXUI_SAME_FIELD(controlDataValidForForm)
    DXUI_SAME_FIELD(controlAutomationId)
    DXUI_SAME_FIELD(controlAccessibleValue)
    DXUI_SAME_PART_FIELD(Text, controlAccessibleText)
    DXUI_SAME_FIELD(controlVisible)
    DXUI_SAME_FIELD(controlEnabled)
    DXUI_SAME_FIELD(controlFocusable)
    DXUI_SAME_FIELD(controlHasFocus)
    DXUI_SAME_FIELD(controlIsPassword)
    DXUI_SAME_FIELD(controlSupportsInvoke)
    DXUI_SAME_FIELD(controlSupportsToggle)
    DXUI_SAME_FIELD(controlSupportsValue)
    DXUI_SAME_FIELD(controlSupportsText)
    DXUI_SAME_FIELD(controlSupportsText2)
    DXUI_SAME_FIELD(controlSupportsRangeValue)
    DXUI_SAME_FIELD(controlSupportsSelection)
    DXUI_SAME_FIELD(controlSupportsTable)
    DXUI_SAME_FIELD(controlSupportsSelectionItem)
    DXUI_SAME_FIELD(controlSelectionItemSelected)
    if (bool(a.radioGroup) != bool(b.radioGroup) ||
        (a.radioGroup && (! std::ranges::equal(a.radioGroup->childPaths, b.radioGroup->childPaths, AreControlPathsEqual) ||
                          ! std::ranges::equal(a.radioGroup->selectedPaths, b.radioGroup->selectedPaths, AreControlPathsEqual))))
        return "radioGroup";
    DXUI_SAME_FIELD(controlPositionInSet)
    DXUI_SAME_FIELD(controlSizeOfSet)
    DXUI_SAME_FIELD(controlValueReadOnly)
    DXUI_SAME_FIELD(controlToggleState)
    DXUI_SAME_FIELD(controlDisclosureExpanded)
    DXUI_SAME_PART_FIELD(Text, controlTextSelectionStart)
    DXUI_SAME_PART_FIELD(Text, controlTextSelectionEnd)
    DXUI_SAME_PART_FIELD(Text, controlTextCaretIndex)
    DXUI_SAME_PART_FIELD(Text, controlTextVisibleRange)
    if (bool(a.Text().controlRichText) != bool(b.Text().controlRichText))
        return "controlRichText";
    if (a.Text().controlRichText)
    {
        const auto& x = *a.Text().controlRichText;
        const auto& y = *b.Text().controlRichText;
        if (x.document != y.document || x.epoch != y.epoch || x.semanticRevision != y.semanticRevision || x.bindingRevision != y.bindingRevision ||
            ! SameOptionalAccessibilityRects(x.bounds, y.bounds) || ! SameOptionalAccessibilityRects(x.copyBounds, y.copyBounds) ||
            ! SameAccessibilityRichContent(x, y) || x.bodyFont != y.bodyFont || x.codeFont != y.codeFont || x.copyName != y.copyName ||
            x.externalLinkActivationEnabled != y.externalLinkActivationEnabled || x.readOnlyTasksInteractive != y.readOnlyTasksInteractive ||
            x.fontSizePoints != y.fontSizePoints || x.codeFontSizePoints != y.codeFontSizePoints || x.headingScaleStep != y.headingScaleStep ||
            x.headingFontSizeDip != y.headingFontSizeDip)
            return "controlRichText";
    }
    if (! SameAccessibilityRects(a.Text().controlTextSelectionBoundsDip, b.Text().controlTextSelectionBoundsDip))
        return "controlTextSelectionBoundsDip";
    DXUI_SAME_PART_FIELD(Text, controlTextCompositionStart)
    DXUI_SAME_PART_FIELD(Text, controlTextCompositionEnd)
    DXUI_SAME_PART_FIELD(Text, controlTextConversionTargetStart)
    DXUI_SAME_PART_FIELD(Text, controlTextConversionTargetEnd)
    DXUI_SAME_PART_FIELD(Range, controlRangeValue)
    DXUI_SAME_PART_FIELD(Range, controlRangeMinimum)
    DXUI_SAME_PART_FIELD(Range, controlRangeMaximum)
    DXUI_SAME_PART_FIELD(Range, controlRangeSmallChange)
    DXUI_SAME_PART_FIELD(Range, controlRangeLargeChange)
    DXUI_SAME_FIELD(isGrid)
    DXUI_SAME_FIELD(isTree)
    DXUI_SAME_PART_FIELD(Grid, gridCanSelectMultiple)
    DXUI_SAME_PART_FIELD(Tree, treeCanSelectMultiple)
    DXUI_SAME_FIELD(hasPasswordRevealButton)
    DXUI_SAME_PART_FIELD(Text, passwordRevealButtonEnabled)
    DXUI_SAME_PART_FIELD(Tree, treeIsEnabled)
    DXUI_SAME_PART_FIELD(Grid, gridIsEnabled)
    DXUI_SAME_PART_FIELD(Grid, gridRowCount)
    DXUI_SAME_PART_FIELD(Grid, gridColumnCount)
    DXUI_SAME_PART_FIELD(Tree, treeVisibleItemCount)
    DXUI_SAME_PART_FIELD(Grid, gridModelIdentity)
    DXUI_SAME_PART_FIELD(Grid, gridModelAssignmentGeneration)
    DXUI_SAME_PART_FIELD(Text, passwordRevealButtonAccessibleName)
    DXUI_SAME_PART_FIELD(Tree, focusedTreeVisibleIndex)
    DXUI_SAME_PART_FIELD(Tree, selectedTreeItemIds)
    if (! std::ranges::equal(a.Tree().treeItems,
                             b.Tree().treeItems,
                             [](const AccessibilityTreeItemSnapshotRecord& x, const AccessibilityTreeItemSnapshotRecord& y)
    {
        return x.visibleIndex == y.visibleIndex && x.itemId == y.itemId && x.text == y.text && x.badgeText == y.badgeText && x.depth == y.depth &&
               x.hasChildren == y.hasChildren && x.expanded == y.expanded && x.notReady == y.notReady;
    }))
        return "treeItems";
    DXUI_SAME_PART_FIELD(Tree, treeBindingRevision)
    DXUI_SAME_PART_FIELD(Tree, preparedTreeRows)
    if (! std::ranges::equal(a.Grid().gridHeaders, b.Grid().gridHeaders, [](const auto& x, const auto& y) {
        return x.columnIndex == y.columnIndex && x.gridHeaderName == y.gridHeaderName;
    }))
        return "gridHeaders";
    if (! std::ranges::equal(a.Grid().gridRows,
                             b.Grid().gridRows,
                             [](const auto& x, const auto& y)
    {
        return x.rowIndex == y.rowIndex && x.rowId == y.rowId && x.gridRowAccessibleName == y.gridRowAccessibleName && x.gridRowPending == y.gridRowPending &&
               x.gridRowFailed == y.gridRowFailed;
    }))
        return "gridRows";
    if (! std::ranges::equal(a.Grid().gridCells,
                             b.Grid().gridCells,
                             [](const AccessibilityGridCellStateSnapshotRecord& x, const AccessibilityGridCellStateSnapshotRecord& y)
    {
        return x.rowIndex == y.rowIndex && x.rowId == y.rowId && x.columnIndex == y.columnIndex && x.gridCellControlTypeId == y.gridCellControlTypeId &&
               x.gridCellAccessibleText == y.gridCellAccessibleText && x.gridCellHelpText == y.gridCellHelpText && x.gridCellEnabled == y.gridCellEnabled &&
               x.gridCellChecked == y.gridCellChecked && x.gridCellSupportsToggle == y.gridCellSupportsToggle &&
               x.gridCellSupportsValue == y.gridCellSupportsValue && x.gridCellSupportsRangeValue == y.gridCellSupportsRangeValue &&
               x.gridCellPending == y.gridCellPending && x.gridCellFailed == y.gridCellFailed && x.gridCellRangeValue == y.gridCellRangeValue;
    }))
        return "gridCells";
    DXUI_SAME_PART_FIELD(Grid, gridPendingStateText)
    DXUI_SAME_PART_FIELD(Grid, gridFailedStateText)
    DXUI_SAME_PART_FIELD(Grid, gridVisibleColumns)
    DXUI_SAME_PART_FIELD(Grid, gridColumnDisplayOrder)
    DXUI_SAME_PART_FIELD(Grid, gridVisibleRows)
    DXUI_SAME_PART_FIELD(Grid, gridVisibleRowIds)
    DXUI_SAME_PART_FIELD(Grid, selectedGridRowIds)
    DXUI_SAME_FIELD(isTabControl)
    if (! std::ranges::equal(a.Tabs().tabItems, b.Tabs().tabItems, [](const auto& x, const auto& y) { return x.tabId == y.tabId && x.title == y.title; }))
        return "tabItems";
    DXUI_SAME_PART_FIELD(Tabs, selectedTabId)
#undef DXUI_SAME_PART_FIELD
#undef DXUI_SAME_FIELD
    return nullptr;
}

[[nodiscard]] std::wstring DescribeAccessibilitySnapshotDifference(const AccessibilitySnapshot& successor, const AccessibilitySnapshot& whole)
{
    const auto widen = [](const char* text) { return std::wstring(text, text + std::strlen(text)); };
    if (successor.controlNavigationRecords.size() != whole.controlNavigationRecords.size())
        return std::format(L"{} records, whole build {}", successor.controlNavigationRecords.size(), whole.controlNavigationRecords.size());
    for (size_t ordinal = 0u; ordinal < whole.controlNavigationRecords.size(); ++ordinal)
        if (const char* field = FirstAccessibilityRecordDifference(successor.controlNavigationRecords[ordinal], whole.controlNavigationRecords[ordinal]))
            return std::format(L"record {} ({}): {}", ordinal, whole.controlNavigationRecords[ordinal].controlAccessibleName, widen(field));
    if (! std::ranges::equal(successor.semanticControlOrder, whole.semanticControlOrder, AreControlPathsEqual))
        return L"semanticControlOrder";
    // Rectangles relative to their scopes (W8.3), the scopes, and the window rectangles they resolve to: a successor that kept
    // a scope's rectangles while it scrolled must resolve each to what the whole build reads.
    if (! std::ranges::equal(successor.pointHitRecords,
                             whole.pointHitRecords,
                             [](const AccessibilityPointHitSnapshot& x, const AccessibilityPointHitSnapshot& y)
    {
        return x.kind == y.kind && AreControlPathsEqual(x.path, y.path) && SameAccessibilityRect(x.hitRectDip, y.hitRectDip) &&
               x.treeVisibleIndex == y.treeVisibleIndex && x.gridRowId == y.gridRowId && x.gridColumnIndex == y.gridColumnIndex && x.scope == y.scope &&
               x.gate == y.gate;
    }))
        return L"pointHitRecords (bounding rectangles)";
    const auto sameContext = [](const AccessibilityPointHitBuildContext& x, const AccessibilityPointHitBuildContext& y) noexcept
    {
        return SameAccessibilityTransform(x.transformDip, y.transformDip) && x.clipRectDip.has_value() == y.clipRectDip.has_value() &&
               (! x.clipRectDip || SameAccessibilityRect(*x.clipRectDip, *y.clipRectDip));
    };
    if (! std::ranges::equal(successor.scrollScopes,
                             whole.scrollScopes,
                             [&](const AccessibilityScrollScope& x, const AccessibilityScrollScope& y)
    {
        return AreControlPathsEqual(x.path, y.path) && x.parent == y.parent && x.shown == y.shown && x.overlay == y.overlay && x.effects == y.effects &&
               sameContext(x.context, y.context);
    }))
        return L"scrollScopes";
    for (size_t index = 0u; index < whole.pointHitRecords.size(); ++index)
    {
        const std::optional<D2D1_RECT_F> x = ResolveAccessibilityHitRect(successor, successor.pointHitRecords[index]);
        const std::optional<D2D1_RECT_F> y = ResolveAccessibilityHitRect(whole, whole.pointHitRecords[index]);
        if (x.has_value() != y.has_value() || (x && ! SameAccessibilityRect(*x, *y)))
            return std::format(L"bounding rectangle {} (resolved)", index);
    }
    // The same labels in the same order; a successor sharing a completed index may hold the deferred subtrees' labels a whole
    // build of a tree whose names need no label leaves out (W8.3), never fewer.
    const auto sameLink = [](const AccessibilityLabelLink& x, const AccessibilityLabelLink& y) noexcept
    { return x.target == y.target && x.label == y.label && x.order == y.order; };
    const auto linkPrecedes = [](const AccessibilityLabelLink& x, const AccessibilityLabelLink& y) noexcept
    { return x.target != y.target ? x.target < y.target : x.order < y.order; };
    if (successor.labelIndexComplete == whole.labelIndexComplete
            ? ! std::ranges::equal(successor.labelLinks, whole.labelLinks, sameLink)
            : ! successor.labelIndexComplete || ! std::ranges::includes(successor.labelLinks, whole.labelLinks, linkPrecedes))
        return L"labelLinks";
    if (! std::ranges::equal(successor.controlsByAddress, whole.controlsByAddress, [](const auto& x, const auto& y) {
        return x.address == y.address && x.ordinal == y.ordinal;
    }))
        return L"controlsByAddress";
    const auto& f = successor.focusedFragment;
    const auto& g = whole.focusedFragment;
    if (f.has_value() != g.has_value() || (f && (f->kind != g->kind || ! AreControlPathsEqual(f->path, g->path) || f->treeVisibleIndex != g->treeVisibleIndex ||
                                                 f->treeItemId != g->treeItemId || f->gridRowId != g->gridRowId)))
        return L"focusedFragment";
    if (successor.windowName != whole.windowName)
        return L"windowName";
    if (successor.hasCollapsedSemanticRoot != whole.hasCollapsedSemanticRoot || successor.hasRetainedRoot != whole.hasRetainedRoot ||
        successor.pixelsToDipScale != whole.pixelsToDipScale || successor.embedded != whole.embedded)
        return L"snapshot header";
    return {};
}

void VerifyAccessibilitySuccessor(
    WindowHostAccessibilityTarget& target, ControlHost& host, uint64_t revision, std::wstring_view windowText, const AccessibilitySnapshot& successor)
{
    if (! g_accessibilityIncrementalVerificationForTest.load(std::memory_order_acquire))
        return;
    // Neither its counters, its build count nor (through the observer) a test program's allocation counts are the
    // publication's.
    if (const auto observer = Detail::verificationScopeObserver)
        observer(true);
    const Detail::WorkCounters saved = Detail::Work();
    std::wstring difference;
    bool verified = false;
    {
        HRESULT failure = S_OK;
        auto whole      = BuildWholeAccessibilitySnapshot(target, host, revision, windowText, false, failure);
        if (whole)
        {
            whole->controlNavigationRecords.Seal();
            verified   = true;
            difference = DescribeAccessibilitySnapshotDifference(successor, *whole);
        }
    }
    Detail::Work() = saved;
    if (verified)
    {
        g_accessibilityIncrementalVerificationCount.fetch_add(1u, std::memory_order_relaxed);
        g_accessibilityIncrementalVerificationTotal.fetch_add(1u, std::memory_order_relaxed);
        if (! difference.empty())
        {
            g_accessibilityIncrementalMismatchTotal.fetch_add(1u, std::memory_order_relaxed);
            if (g_accessibilityFirstProgramMismatch.empty())
                g_accessibilityFirstProgramMismatch = difference;
            if (g_accessibilityIncrementalMismatchCount.fetch_add(1u, std::memory_order_relaxed) == 0u || g_accessibilityFirstIncrementalMismatch.empty())
                g_accessibilityFirstIncrementalMismatch = std::move(difference);
        }
    }
    if (const auto observer = Detail::verificationScopeObserver)
        observer(false);
}
#endif

// The build gate's system half: whether any UI Automation client of the desktop listens for events. A host builds a snapshot
// on a mutation (or an embedded update) when a client requested its provider during this attachment, or when this answers
// true. Not an advise count: UI Automation advises a window's root of no focus-changed handler and no subscription at the
// desktop, which is how a screen reader subscribes.
[[nodiscard]] bool SystemClientsAreListening() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    if (const int systemOverride = g_accessibilitySystemListenersOverride.load(std::memory_order_acquire); systemOverride >= 0)
        return systemOverride != 0;
#endif
    return InvokeNativeUia(UiaClientsAreListening) != FALSE;
}

// W9.7: when no client of the desktop listens any more (UI Automation announces no departure, so this is read where an embedded
// view next acts: a provider call or UpdateAccessibility), an embedded view's event baseline stops being an older generation.
// What it was kept for, the events from it to the published snapshot, is owed to a listener, and none is left; a listener that
// arrives later reads the state through its queries and hears what changes after it, as it does after a view that no client
// ever listened to. So the baseline becomes the published generation itself, which holds no bytes of its own, and an owed raise
// (embeddedRaisePending) is dropped. The older generation then lives only as long as a provider, a text range or a queued
// notification of a client still holds it. Owner thread only, like the baseline: UI Automation threads read the published
// snapshot through the atomic pointer, which this never touches, and a reference they hold is theirs. A window host is not
// collapsed here: its baseline is advanced by the drain of the publication that made it, which raises from it.
void ReleaseUnheardEmbeddedBaseline(WindowHostAccessibilityTarget& target) noexcept
{
    if (! target.embedded || target.threadId != GetCurrentThreadId() || (! target.eventBaseline && ! target.embeddedRaisePending))
        return;
    if (SystemClientsAreListening())
        return;
    target.embeddedRaisePending = false;
    if (target.eventBaseline)
        target.eventBaseline = target.snapshot.load(std::memory_order_acquire);
}

// An embedded view's first provider call latches it as requested for the attachment, and builds the update its last changed
// UpdateAccessibility only recorded, when the view's geometry is still prepared at that update's placement (a pure check: a
// query never cancels a gesture). Without a listener that snapshot becomes the event baseline silently: nobody had asked or
// listened, so no event of it is owed; with one the baseline stays and the next update raises the delta. A view whose
// geometry changed since keeps the last built snapshot, which `placement` describes; the next update builds, since the view
// is now requested. Element creation while UpdateAccessibility raises is not a request.
void RequestEmbeddedAccessibility(WindowHostAccessibilityTarget& target) noexcept
{
    if (! target.embedded || target.threadId != GetCurrentThreadId() || ! target.embeddedOwner || target.embeddedRaising)
        return;
    target.embeddedRequested = true;
    if (target.publishing)
        return;
    ReleaseUnheardEmbeddedBaseline(target);
    if (! target.embeddedPublicationDeferred || ! target.embeddedOwner ||
        ! EmbeddedAccessibilityAccess::GeometryIsPreparedAt(*target.embeddedOwner, target.deferredPlacement))
        return;
    ControlHost* const host = target.ResolveHost();
    if (! host)
        return;
    target.publishing = true;
    const auto finish = wil::scope_exit([&] { target.publishing = false; });
    try
    {
        const auto before    = target.snapshot.load(std::memory_order_acquire);
        const auto published = target.placement;
        target.placement     = target.deferredPlacement;
        const auto changes   = PublishWindowHostAccessibilitySnapshot(target, *host);
        if (target.host.load(std::memory_order_acquire) != host)
            return;
        const auto current = target.snapshot.load(std::memory_order_acquire);
        if (FAILED(changes.result) || current == before)
        {
            target.placement = published; // Still the placement of the snapshot that stays published.
            return;
        }
        target.embeddedPublicationDeferred = false;
        // The build reads the controls as they are now, which may include a change made after a client began to listen: with
        // a listener, the baseline stays and the next UpdateAccessibility raises the delta (what was recorded unheard is raised
        // too, redundantly), not this provider call; without one, nothing is owed and the baseline moves silently.
        if (SystemClientsAreListening())
            target.embeddedRaisePending = true;
        else
            target.eventBaseline = current;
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

[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureAccessibilitySnapshot(WindowHostAccessibilityTarget* target, HWND hwnd) noexcept
{
    if (! target || (target->embedded && (! target->host.load(std::memory_order_acquire) || target->rootLifetime.expired())))
    {
        return nullptr;
    }

    if (target->embedded)
        RequestEmbeddedAccessibility(*target);
    else if (target->threadId == GetCurrentThreadId())
        FlushForClientRequest(*target);
    else if (target->geometryDeferredForQuery.load(std::memory_order_acquire) && ! target->queryFlushPosted.load(std::memory_order_relaxed))
    {
        // W8.2: this query reads the bounds published before a deferred geometry-only publication; it asks the owner thread
        // to publish now. Keep the cookie, the post and its pending flag in the same registered attachment.
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        if (FindRegisteredAccessibilityTarget(target->hwnd) == target && target->geometryDeferredForQuery.load(std::memory_order_acquire) &&
            ! target->queryFlushPosted.load(std::memory_order_relaxed))
        {
            const auto message = WndMsg::AccessibilityFlush();
            if (message && PostMessageW(target->hwnd, message.value, static_cast<WPARAM>(target->attachmentCookie), 0) != FALSE)
                target->queryFlushPosted.store(true, std::memory_order_relaxed);
        }
    }

    // Sequentially consistent, for a GetFocus that counted itself just before: see PublishAccessibilitySnapshot.
    if (auto snapshot = target->snapshot.load(std::memory_order_seq_cst))
    {
        return snapshot;
    }

    // After a detach published no snapshot. Its callers are noexcept provider paths: an allocation failure takes the fatal
    // path with its context, as the registration that makes the same stand-in does.
    try
    {
        return MakeEmptyAccessibilitySnapshot(hwnd);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation(sizeof(AccessibilitySnapshot));
    }
}

[[nodiscard]] WindowHostAccessibilityTarget* AcquireWindowHostAccessibilityTarget(HWND hwnd) noexcept
{
    if (! hwnd || IsWindow(hwnd) == FALSE)
    {
        return nullptr;
    }

    const std::scoped_lock lock(GetAccessibilityTargetMutex());
    auto* target = FindRegisteredAccessibilityTarget(hwnd);
    if (! target)
    {
        return nullptr;
    }

    static_cast<void>(target->AddRef());
    return target;
}

[[nodiscard]] bool TryAppendPathIndex(const ControlPath& source, size_t childIndex, ControlPath& outPath) noexcept
{
    if (source.depth >= source.indices.size() || childIndex > (std::numeric_limits<uint16_t>::max)())
    {
        return false;
    }

    outPath                        = source;
    outPath.indices[outPath.depth] = static_cast<uint16_t>(childIndex);
    ++outPath.depth;
    return true;
}

template <typename TControl> [[nodiscard]] TControl* ResolveControlAtPath(TControl* root, const ControlPath& path) noexcept
{
    CountAccessibilityResolutionVisits(path.depth + 1u);
    TControl* current = root;
    for (uint32_t depth = 0u; depth < path.depth; ++depth)
    {
        if (! current)
        {
            return nullptr;
        }

        const size_t index = path.indices[depth];
        if (index >= current->GetLogicalChildCount())
        {
            return nullptr;
        }

        current = current->GetLogicalChild(index);
    }

    return current;
}

[[nodiscard]] bool IsControlPathVisible(const Control* root, const ControlPath& path) noexcept
{
    CountAccessibilityResolutionVisits(path.depth + 1u);
    const Control* current = root;
    if (! current || ! current->IsVisible())
    {
        return false;
    }

    for (uint32_t depth = 0u; depth < path.depth; ++depth)
    {
        if (! current)
        {
            return false;
        }

        const size_t index = path.indices[depth];
        if (index >= current->GetLogicalChildCount())
        {
            return false;
        }

        current = current->GetLogicalChild(index);
        if (! current || ! current->IsVisible())
        {
            return false;
        }
    }

    return true;
}

// A page indicator with pages to choose between: one with fewer is hidden and inert, and no element.
[[nodiscard]] bool IsPagedPageIndicator(const Control* control) noexcept
{
    const auto* const indicator = AccessibilityAs<PageIndicator>(control);
    return indicator && indicator->GetPageCount() >= 2u;
}

[[nodiscard]] bool IsSemanticAccessibilityControl(const Control* control) noexcept
{
    return AccessibilityAs<RichTextEditor>(control) != nullptr || (control && control->GetAccessibilityRole() != AccessibilityRole::Default) ||
           AccessibilityAs<Label>(control) != nullptr || AccessibilityAs<Button>(control) != nullptr || AccessibilityAs<RadioButtons>(control) != nullptr ||
           AccessibilityAs<TextField>(control) != nullptr || AccessibilityAs<ComboBox>(control) != nullptr || AccessibilityAs<Tree>(control) != nullptr ||
           AccessibilityAs<Grid>(control) != nullptr || AccessibilityAs<Slider>(control) != nullptr || AccessibilityAs<ProgressBar>(control) != nullptr ||
           AccessibilityAs<ThroughputGraph>(control) != nullptr || AccessibilityAs<ColorSwatch>(control) != nullptr ||
           AccessibilityAs<Splitter>(control) != nullptr || AccessibilityAs<TabControl>(control) != nullptr || AccessibilityAs<Expander>(control) != nullptr ||
           IsPagedPageIndicator(control);
}

[[nodiscard]] bool FindFirstSemanticControl(const Control* current, const ControlPath& basePath, ControlPath& outPath) noexcept
{
    if (! current || ! current->IsVisible())
    {
        return false;
    }

    if (IsSemanticAccessibilityControl(current))
    {
        outPath = basePath;
        return true;
    }

    for (size_t index = 0u; index < current->GetLogicalChildCount(); ++index)
    {
        const Control* child = current->GetLogicalChild(index);
        if (! child)
        {
            continue;
        }

        ControlPath childPath{};
        if (! TryAppendPathIndex(basePath, index, childPath))
        {
            continue;
        }

        if (FindFirstSemanticControl(child, childPath, outPath))
        {
            return true;
        }
    }

    return false;
}

[[nodiscard]] bool FindNextSemanticControl(const Control* root, const ControlPath& currentPath, ControlPath& outPath) noexcept
{
    if (! root)
    {
        return false;
    }

    ControlPath cursor = currentPath;
    while (cursor.depth != 0u)
    {
        const uint32_t parentDepth = cursor.depth - 1u;
        ControlPath parentPath     = cursor;
        parentPath.depth           = parentDepth;
        const Control* parent      = ResolveControlAtPath(const_cast<Control*>(root), parentPath);
        if (! parent)
        {
            return false;
        }

        const size_t currentIndex = cursor.indices[parentDepth];
        for (size_t siblingIndex = currentIndex + 1u; siblingIndex < parent->GetLogicalChildCount(); ++siblingIndex)
        {
            const Control* sibling = parent->GetLogicalChild(siblingIndex);
            if (! sibling)
            {
                continue;
            }

            ControlPath siblingPath{};
            if (! TryAppendPathIndex(parentPath, siblingIndex, siblingPath))
            {
                continue;
            }

            if (FindFirstSemanticControl(sibling, siblingPath, outPath))
            {
                return true;
            }
        }

        cursor.depth = parentDepth;
    }

    return false;
}

[[nodiscard]] bool ShouldExposeSingleSemanticRootControl(const Control* control) noexcept
{
    return AccessibilityAs<RichTextEditor>(control) != nullptr || AccessibilityAs<Checkbox>(control) != nullptr ||
           AccessibilityAs<Toggle>(control) != nullptr || AccessibilityAs<Button>(control) != nullptr || AccessibilityAs<TextField>(control) != nullptr ||
           AccessibilityAs<ComboBox>(control) != nullptr || AccessibilityAs<Tree>(control) != nullptr || AccessibilityAs<Slider>(control) != nullptr ||
           AccessibilityAs<Grid>(control) != nullptr || AccessibilityAs<ColorSwatch>(control) != nullptr;
}

[[nodiscard]] bool TryResolveSingleSemanticRootControlPath(const Control* root, ControlPath& outPath) noexcept
{
    if (root && (root->GetAccessibilityRole() == AccessibilityRole::Status || AccessibilityAs<RadioButtons>(root)))
    {
        outPath = {};
        return true;
    }

    ControlPath firstPath{};
    if (! FindFirstSemanticControl(root, ControlPath{}, firstPath))
    {
        return false;
    }

    const Control* control = ResolveControlAtPath(const_cast<Control*>(root), firstPath);
    if (! ShouldExposeSingleSemanticRootControl(control))
    {
        return false;
    }

    // A Panel is the stable window root even when it currently contains only one semantic control.
    if (firstPath.depth != 0u)
        return false;

    ControlPath nextPath{};
    if (FindNextSemanticControl(root, firstPath, nextPath))
    {
        return false;
    }

    outPath = firstPath;
    return true;
}

[[nodiscard]] bool IsNonEmptyAccessibilityRect(const D2D1_RECT_F& rect) noexcept
{
    return rect.right > rect.left && rect.bottom > rect.top;
}

[[nodiscard]] std::optional<D2D1_RECT_F> IntersectAccessibilityRects(const D2D1_RECT_F& left, const D2D1_RECT_F& right) noexcept
{
    const D2D1_RECT_F intersection = D2D1::RectF(
        (std::max)(left.left, right.left), (std::max)(left.top, right.top), (std::min)(left.right, right.right), (std::min)(left.bottom, right.bottom));
    if (! IsNonEmptyAccessibilityRect(intersection))
    {
        return std::nullopt;
    }
    return intersection;
}

[[nodiscard]] std::optional<D2D1_RECT_F> ApplyAccessibilityPointHitContext(const D2D1_RECT_F& rect, const AccessibilityPointHitBuildContext& context) noexcept
{
    // Translated exactly while the scope is a translation (every scope without render effects), else the box (W5.3).
    const D2D1_RECT_F translated = RenderEffectsAccess::BoxOf(rect, context.transformDip);
    if (! IsNonEmptyAccessibilityRect(translated))
    {
        return std::nullopt;
    }
    if (context.clipRectDip)
    {
        return IntersectAccessibilityRects(translated, context.clipRectDip.value());
    }
    return translated;
}

// A fragment's rectangle, relative to the scroll scope it lies in (W8.3). `gate`: a ScrollPanel's own rectangle shows only
// while its content's scope does, as before a rectangle of a panel whose viewport was clipped out was left out.
void AppendAccessibilityPointHit(AccessibilitySnapshot& snapshot,
                                 AccessibilityFragmentKind kind,
                                 const ControlPath& path,
                                 const D2D1_RECT_F& hitRectDip,
                                 uint32_t scope,
                                 size_t treeVisibleIndex = 0u,
                                 uint64_t gridRowId      = 0u,
                                 size_t gridColumnIndex  = 0u,
                                 uint32_t gate           = 0u)
{
    // An empty rectangle stays empty wherever its scope moves it.
    if (! IsNonEmptyAccessibilityRect(hitRectDip))
    {
        return;
    }

    snapshot.pointHitRecords.Building().push_back(AccessibilityPointHitSnapshot{.kind             = kind,
                                                                                .path             = path,
                                                                                .hitRectDip       = hitRectDip,
                                                                                .treeVisibleIndex = treeVisibleIndex,
                                                                                .gridRowId        = gridRowId,
                                                                                .gridColumnIndex  = gridColumnIndex,
                                                                                .scope            = scope,
                                                                                .gate             = gate});
}

// The window rectangle of a fragment: its scope's translation and clip applied to its relative rectangle, exactly as a build
// applied them before W8.3; none while the fragment is scrolled or clipped out of view.
std::optional<D2D1_RECT_F> ResolveAccessibilityHitRect(const AccessibilitySnapshot& snapshot, const AccessibilityPointHitSnapshot& hit) noexcept
{
    const auto& scopes = snapshot.scrollScopes;
    if (hit.scope >= scopes.size() || ! scopes[hit.scope].shown || (hit.gate != 0u && (hit.gate >= scopes.size() || ! scopes[hit.gate].shown)))
        return std::nullopt;
    return ApplyAccessibilityPointHitContext(hit.hitRectDip, scopes[hit.scope].context);
}

// The context of a ScrollPanel's content inside `outer`: its offset added to the translation, its viewport (as `outer` shows
// it) the clip. The translation is kept for a scope not shown, which an overlay scope inside it still draws through.
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityScrollScope(const AccessibilityScrollScope& outer,
                                                                    uint32_t parent,
                                                                    const ScrollPanel& panel,
                                                                    const ControlPath& path) noexcept
{
    AccessibilityScrollScope scope{.path = path, .parent = parent, .shown = false};
    // The content offset by the scroll, then taken through the outer transform: a translation stays exactly the old sum.
    const float offset         = Detail::ScrollFeelAccess::DrawnScrollOffset(panel);
    scope.context.transformDip = outer.context.transformDip;
    scope.context.transformDip._31 -= offset * outer.context.transformDip._21;
    scope.context.transformDip._32 -= offset * outer.context.transformDip._22;
    if (! outer.shown)
        return scope;
    const std::optional<D2D1_RECT_F> viewport = ApplyAccessibilityPointHitContext(panel.GetViewportRect(), outer.context);
    if (! viewport)
        return scope;
    scope.shown               = true;
    scope.context.clipRectDip = viewport.value();
    return scope;
}

// The context of a PopupLayer's content inside `outer` (W8.3): the translation of every ScrollPanel around it and no clip, as
// the overlay pass draws it (PaintExtentAccess maps overlay content the same way).
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityOverlayScope(const AccessibilityScrollScope& outer, uint32_t parent, const ControlPath& path) noexcept
{
    AccessibilityScrollScope scope{.path = path, .parent = parent, .shown = true, .overlay = true};
    scope.context.transformDip = outer.context.transformDip;
    return scope;
}

// The context of a control's subtree under its render effects inside `outer` (W5.3), as its paint draws it: its transform
// (about the centre of its bounds) composed before the outer one, and its clip, as the box of the transformed clip, cutting
// the outer clip. Opacity does not hide it: a transparent control is hit as an opaque one (UI_ControlsAndLayout.md, "Render
// effects"). A non-invertible transform shows nothing.
[[nodiscard]] AccessibilityScrollScope MakeAccessibilityEffectsScope(const AccessibilityScrollScope& outer,
                                                                     uint32_t parent,
                                                                     const Control& control,
                                                                     const ControlPath& path) noexcept
{
    AccessibilityScrollScope scope{.path = path, .parent = parent, .shown = false, .effects = true};
    const RenderEffectsAccess::Sample sample = RenderEffectsAccess::Current(control);
    const D2D1_MATRIX_3X2_F& e               = sample.matrix;
    const D2D1_MATRIX_3X2_F& o               = outer.context.transformDip;
    scope.context.transformDip               = D2D1::Matrix3x2F(e._11 * o._11 + e._12 * o._21,
                                                                e._11 * o._12 + e._12 * o._22,
                                                                e._21 * o._11 + e._22 * o._21,
                                                                e._21 * o._12 + e._22 * o._22,
                                                                e._31 * o._11 + e._32 * o._21 + o._31,
                                                                e._31 * o._12 + e._32 * o._22 + o._32);
    scope.context.clipRectDip                = outer.context.clipRectDip;
    if (! outer.shown || ! sample.invertible)
        return scope;
    if (sample.clip)
    {
        // An empty or inverted clip shows nothing, as its paint skips it: checked before the transform, whose box of an inverted
        // rectangle would be a normal one.
        if (! IsNonEmptyAccessibilityRect(sample.clipRect.rect))
            return scope;
        // The clip is in the control's own coordinates, under its transform as its paint pushes it.
        const D2D1_RECT_F clip = RenderEffectsAccess::BoxOf(sample.clipRect.rect, scope.context.transformDip);
        const std::optional<D2D1_RECT_F> cut =
            outer.context.clipRectDip ? IntersectAccessibilityRects(clip, outer.context.clipRectDip.value()) : std::optional<D2D1_RECT_F>(clip);
        if (! cut || ! IsNonEmptyAccessibilityRect(clip))
            return scope;
        scope.context.clipRectDip = cut;
    }
    scope.shown = true;
    return scope;
}
[[nodiscard]] bool AppendTreeAccessibilityPointHits(
    const Tree& tree, const ControlPath& path, AccessibilitySnapshot& snapshot, uint32_t scope, const AccessibilitySnapshotBuild& build)
{
    const auto* model = tree.GetModel();
    if (! model)
    {
        return true;
    }

    const auto lifetime = GetControlLifetimeToken(tree);
    const BorrowedControlModelGuard<Tree, ITreeModel> modelGuard(tree, lifetime, model);
    const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && build.IsCurrent(&tree, lifetime, path); };

    const D2D1_RECT_F treeHitBounds = tree.GetHitBounds();
    const size_t visibleItemCount   = model->GetVisibleItemCount();
    if (! isCurrent())
        return false;
    const size_t firstVisibleIndex = tree.GetFirstVisibleItemIndex();
    if (! isCurrent())
        return false;
    for (size_t visibleIndex = firstVisibleIndex; visibleIndex < visibleItemCount; ++visibleIndex)
    {
        const std::optional<D2D1_RECT_F> rowRect = tree.GetVisibleItemHitRect(visibleIndex);
        if (! isCurrent())
            return false;
        if (! rowRect)
        {
            // Rows are visited from the first viewport row; absent bounds end this viewport.
            // The complete immutable source still exposes every offscreen semantic row.
            break;
        }
        if (rowRect->bottom < treeHitBounds.top)
        {
            continue;
        }
        if (rowRect->top > treeHitBounds.bottom)
        {
            break;
        }

        AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::TreeItem, path, rowRect.value(), scope, visibleIndex);
    }
    return true;
}

[[nodiscard]] bool AppendGridAccessibilityPointHits(
    const Grid& grid, const ControlPath& path, AccessibilitySnapshot& snapshot, uint32_t scope, const AccessibilitySnapshotBuild& build)
{
    const auto* model = grid.GetModel();
    if (! model)
    {
        return true;
    }

    const auto lifetime = GetControlLifetimeToken(grid);
    const BorrowedControlModelGuard<Grid, IGridModel> modelGuard(grid, lifetime, model);
    const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && build.IsCurrent(&grid, lifetime, path); };

    const size_t visibleColumnCount = grid.GetVisibleColumnCount();
    if (! isCurrent())
        return false;
    std::vector<size_t> visibleColumns;
    visibleColumns.reserve(visibleColumnCount);
    for (size_t visibleColumnIndex = 0u; visibleColumnIndex < visibleColumnCount; ++visibleColumnIndex)
    {
        const std::optional<size_t> columnIndex = grid.GetVisibleColumnAt(visibleColumnIndex);
        if (! isCurrent())
            return false;
        if (! columnIndex)
        {
            continue;
        }

        visibleColumns.push_back(columnIndex.value());
        const std::optional<D2D1_RECT_F> headerRect = grid.GetVisibleColumnHeaderRect(columnIndex.value());
        if (! isCurrent())
            return false;
        if (headerRect)
        {
            AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::GridHeader, path, headerRect.value(), scope, 0u, 0u, columnIndex.value());
        }
    }

    const size_t visibleRowCount = grid.GetVisibleRowCount();
    if (! isCurrent())
        return false;
    for (size_t visibleRowIndex = 0u; visibleRowIndex < visibleRowCount; ++visibleRowIndex)
    {
        const std::optional<size_t> rowIndex = grid.GetVisibleRowAt(visibleRowIndex);
        if (! isCurrent())
            return false;
        if (! rowIndex)
        {
            continue;
        }

        const uint64_t rowId = model->GetStableRowId(rowIndex.value());
        if (! isCurrent())
            return false;
        for (const size_t columnIndex : visibleColumns)
        {
            const std::optional<D2D1_RECT_F> cellRect = grid.GetVisibleCellRect(rowIndex.value(), columnIndex);
            if (! isCurrent())
                return false;
            if (cellRect)
            {
                AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::GridCell, path, cellRect.value(), scope, 0u, rowId, columnIndex);
            }
        }

        const std::optional<D2D1_RECT_F> rowRect = grid.GetVisibleRowRect(rowIndex.value());
        if (! isCurrent())
            return false;
        if (rowRect)
        {
            AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::GridRow, path, rowRect.value(), scope, 0u, rowId);
        }
    }
    return true;
}

// Every fragment's rectangle and every scroll scope of the window, from scope 0 (the window itself) on.
bool AppendAccessibilitySnapshotPointHits(
    ControlHost& host, const Control* current, const ControlPath& basePath, AccessibilitySnapshot& snapshot, const AccessibilitySnapshotBuild& build)
{
    snapshot.scrollScopes.Building().push_back(AccessibilityScrollScope{});
    if (! AppendAccessibilitySnapshotPointHits(host, current, basePath, snapshot, 0u, build))
        return false;
    AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::Root, ControlPath{}, host.GetClientBoundsDip(), 0u);
    return true;
}

bool AppendAccessibilitySnapshotPointHits(ControlHost& host,
                                          const Control* current,
                                          const ControlPath& basePath,
                                          AccessibilitySnapshot& snapshot,
                                          uint32_t scope,
                                          const AccessibilitySnapshotBuild& build)
{
    if (! current || ! current->IsVisible())
    {
        return true;
    }

    // A ScrollPanel's content is a scroll scope of its own (W8.3): its rectangles stay in content coordinates, and the scope
    // holds the scroll offset and the viewport clip, so a scroll moves the scope alone. A scope scrolled or clipped out of
    // view still holds its rectangles, which then resolve to none, as the build left them out before.
    // A control with render effects (W5.3) puts its own rectangles and its subtree in a scope of its own, under its transform
    // and clip; a ScrollPanel's content scope then lies inside it.
    if (RenderEffectsAccess::Has(*current))
    {
        std::vector<AccessibilityScrollScope>& scopes = snapshot.scrollScopes.Building();
        const AccessibilityScrollScope effects        = MakeAccessibilityEffectsScope(scopes[scope], scope, *current, basePath);
        scope                                         = static_cast<uint32_t>(scopes.size());
        scopes.push_back(effects);
    }
    uint32_t childScope = scope;
    if (const auto* scrollPanel = AccessibilityAs<ScrollPanel>(current))
    {
        std::vector<AccessibilityScrollScope>& scopes = snapshot.scrollScopes.Building();
        const AccessibilityScrollScope inner          = MakeAccessibilityScrollScope(scopes[scope], scope, *scrollPanel, basePath);
        childScope                                    = static_cast<uint32_t>(scopes.size());
        scopes.push_back(inner);
    }
    else if (PaintExtentAccess::Kind(*current) == PaintKind::PopupLayer && scope != 0u)
    {
        // Overlay content inside a ScrollPanel: drawn through none of the viewports around it (outside any, it is scope 0's).
        std::vector<AccessibilityScrollScope>& scopes = snapshot.scrollScopes.Building();
        const AccessibilityScrollScope overlay        = MakeAccessibilityOverlayScope(scopes[scope], scope, basePath);
        childScope                                    = static_cast<uint32_t>(scopes.size());
        scopes.push_back(overlay);
    }

    for (size_t index = current->GetLogicalChildCount(); index-- > 0u;)
    {
        const Control* child = current->GetLogicalChild(index);
        if (! child)
        {
            continue;
        }
        ControlPath childPath{};
        if (! TryAppendPathIndex(basePath, index, childPath))
            continue;
        if (! AppendAccessibilitySnapshotPointHits(host, child, childPath, snapshot, childScope, build))
            return false;
    }

    if (! IsSemanticAccessibilityControl(current))
    {
        return true;
    }

    if (const auto* textField = AccessibilityAs<TextField>(current); textField && textField->IsPasswordRevealButtonVisibleForAccessibility())
    {
        AppendAccessibilityPointHit(
            snapshot, AccessibilityFragmentKind::TextFieldPasswordRevealButton, basePath, textField->GetPasswordRevealButtonAccessibilityRect(), scope);
    }
    if (const auto* tree = AccessibilityAs<Tree>(current))
    {
        if (! AppendTreeAccessibilityPointHits(*tree, basePath, snapshot, scope, build))
            return false;
    }
    else if (const auto* grid = AccessibilityAs<Grid>(current))
    {
        if (! AppendGridAccessibilityPointHits(*grid, basePath, snapshot, scope, build))
            return false;
    }
    else if (const auto* tabs = AccessibilityAs<TabControl>(current))
    {
        // The headers the strip shows, in front of the tab control's own bounds.
        const auto items = ControlModelQueryAccess::Tabs(*tabs);
        for (size_t index = 0u; index < items.size(); ++index)
        {
            const D2D1_RECT_F header = items[index].visible ? ControlModelQueryAccess::TabHeaderVisibleRect(*tabs, index) : D2D1::RectF();
            if (header.right > header.left)
                AppendAccessibilityPointHit(snapshot, AccessibilityFragmentKind::TabItem, basePath, header, scope, 0u, items[index].id);
        }
    }

    AppendAccessibilityPointHit(
        snapshot, AccessibilityFragmentKind::Control, basePath, current->GetHitBounds(), scope, 0u, 0u, 0u, childScope != scope ? childScope : 0u);
    return true;
}

const AccessibilityPointHitSnapshot* FindSnapshotPointHit(const AccessibilitySnapshot& snapshot, D2D1_POINT_2F pointDip) noexcept
{
    size_t visited = 0u;
    for (const AccessibilityPointHitSnapshot& hit : snapshot.pointHitRecords)
    {
        ++visited;
        if (const std::optional<D2D1_RECT_F> rect = ResolveAccessibilityHitRect(snapshot, hit); rect && PointInRect(*rect, pointDip))
        {
            CountAccessibilityResolutionVisits(visited);
            return &hit;
        }
    }

    CountAccessibilityResolutionVisits(visited);
    return nullptr;
}

bool SnapshotPointHitMatchesFragment(const AccessibilityPointHitSnapshot& hit,
                                     AccessibilityFragmentKind kind,
                                     const ControlPath& path,
                                     size_t treeVisibleIndex,
                                     uint64_t gridRowId,
                                     size_t gridColumnIndex) noexcept
{
    if (hit.kind != kind || ! AreControlPathsEqual(hit.path, path))
    {
        return false;
    }

    switch (kind)
    {
        case AccessibilityFragmentKind::TreeItem: return hit.treeVisibleIndex == treeVisibleIndex;
        case AccessibilityFragmentKind::GridHeader: return hit.gridColumnIndex == gridColumnIndex;
        case AccessibilityFragmentKind::GridRow: return hit.gridRowId == gridRowId;
        case AccessibilityFragmentKind::TabItem: return hit.gridRowId == gridRowId;
        case AccessibilityFragmentKind::GridCell: return hit.gridRowId == gridRowId && hit.gridColumnIndex == gridColumnIndex;
        case AccessibilityFragmentKind::Control:
        case AccessibilityFragmentKind::TextFieldPasswordRevealButton: return true;
        case AccessibilityFragmentKind::Root: return false;
    }

    return false;
}

// MurmurHash3's fmix64, as the retained text layouts' keys use it: every input bit reaches the low bits that pick a slot.
[[nodiscard]] uint64_t MixAccessibilityHash(uint64_t hash) noexcept
{
    hash ^= hash >> 33u;
    hash *= 0xFF51AFD7ED558CCDull;
    hash ^= hash >> 33u;
    hash *= 0xC4CEB9FE1A85EC53ull;
    hash ^= hash >> 33u;
    return hash;
}

[[nodiscard]] uint64_t HashControlPath(const ControlPath& path) noexcept
{
    uint64_t hash = (0xCBF29CE484222325ull ^ path.depth) * 0x100000001B3ull;
    for (uint32_t depth = 0u; depth < path.depth; ++depth)
    {
        hash = (hash ^ path.indices[depth]) * 0x100000001B3ull;
    }
    return MixAccessibilityHash(hash);
}

// What identifies a hit record: its kind, its path and, as SnapshotPointHitMatchesFragment decides, the item within
// the control that the kind names.
[[nodiscard]] uint64_t HashPointHitKey(
    AccessibilityFragmentKind kind, const ControlPath& path, size_t treeVisibleIndex, uint64_t gridRowId, size_t gridColumnIndex) noexcept
{
    constexpr uint64_t kRowFactor    = 0xD6E8FEB86659FD93ull;
    constexpr uint64_t kColumnFactor = 0x165667B19E3779F9ull;
    uint64_t hash                    = HashControlPath(path) + (static_cast<uint64_t>(kind) + 1u) * 0x9E3779B97F4A7C15ull;
    switch (kind)
    {
        case AccessibilityFragmentKind::TreeItem: hash += treeVisibleIndex * 0xC2B2AE3D27D4EB4Full; break;
        case AccessibilityFragmentKind::GridHeader: hash += gridColumnIndex * kColumnFactor; break;
        case AccessibilityFragmentKind::TabItem:
        case AccessibilityFragmentKind::GridRow: hash += gridRowId * kRowFactor; break;
        case AccessibilityFragmentKind::GridCell: hash += gridRowId * kRowFactor + gridColumnIndex * kColumnFactor; break;
        case AccessibilityFragmentKind::Root:
        case AccessibilityFragmentKind::Control:
        case AccessibilityFragmentKind::TextFieldPasswordRevealButton: break;
    }
    return MixAccessibilityHash(hash);
}

// Fills the snapshot's lookup tables from its finished records, as the last step of building it.
void IndexAccessibilitySnapshot(AccessibilitySnapshot& snapshot)
{
    const auto& records = snapshot.controlNavigationRecords;
    snapshot.controlRecordsByPath.Reserve(records.size());
    for (size_t ordinal = 0u; ordinal < records.size(); ++ordinal)
    {
        const ControlPath& path = records[ordinal].path;
        snapshot.controlRecordsByPath.Place(
            HashControlPath(path), static_cast<uint32_t>(ordinal), [&](uint32_t placed) noexcept { return AreControlPathsEqual(records[placed].path, path); });
    }

    IndexAccessibilityPointHits(snapshot);

    std::ranges::sort(snapshot.controlsByAddress.Building(), [](const AccessibilityControlAddress& first, const AccessibilityControlAddress& second) noexcept {
        return first.address != second.address ? first.address < second.address : first.ordinal < second.ordinal;
    });
}

// The point-hit table alone: a successor whose geometry moved (W8.2) rebuilds its hits and this table, and shares the rest.
void IndexAccessibilityPointHits(AccessibilitySnapshot& snapshot)
{
    const auto& hits = snapshot.pointHitRecords;
    snapshot.pointHitsByFragment.Reserve(hits.size());
    for (size_t ordinal = 0u; ordinal < hits.size(); ++ordinal)
    {
        const AccessibilityPointHitSnapshot& hit = hits[ordinal];
        if (hit.kind == AccessibilityFragmentKind::Root)
        {
            continue; // The window's own rectangle is never looked up by fragment.
        }

        snapshot.pointHitsByFragment.Place(HashPointHitKey(hit.kind, hit.path, hit.treeVisibleIndex, hit.gridRowId, hit.gridColumnIndex),
                                           static_cast<uint32_t>(ordinal),
                                           [&](uint32_t placed) noexcept
        { return SnapshotPointHitMatchesFragment(hits[placed], hit.kind, hit.path, hit.treeVisibleIndex, hit.gridRowId, hit.gridColumnIndex); });
    }
}

std::optional<uint32_t> FindControlRecordOrdinalByAddress(const AccessibilitySnapshot& snapshot, const Control* control) noexcept
{
    const auto address = reinterpret_cast<uintptr_t>(control);
    const auto& sorted = snapshot.controlsByAddress;
    size_t low         = 0u;
    size_t high        = sorted.size();
    size_t examined    = 0u;
    while (low < high)
    {
        ++examined;
        const size_t middle = low + (high - low) / 2u;
        if (sorted[middle].address < address)
        {
            low = middle + 1u;
        }
        else
        {
            high = middle;
        }
    }

    CountAccessibilityResolutionVisits(examined);
    return low < sorted.size() && sorted[low].address == address ? std::optional<uint32_t>(sorted[low].ordinal) : std::nullopt;
}

[[nodiscard]] const AccessibilityPointHitSnapshot* FindSnapshotPointHitRecord(const AccessibilitySnapshot& snapshot,
                                                                              AccessibilityFragmentKind kind,
                                                                              const ControlPath& path,
                                                                              size_t treeVisibleIndex,
                                                                              uint64_t gridRowId,
                                                                              size_t gridColumnIndex) noexcept
{
    const std::optional<uint32_t> ordinal = snapshot.pointHitsByFragment.Find(HashPointHitKey(kind, path, treeVisibleIndex, gridRowId, gridColumnIndex),
                                                                              [&](uint32_t placed) noexcept
    { return SnapshotPointHitMatchesFragment(snapshot.pointHitRecords[placed], kind, path, treeVisibleIndex, gridRowId, gridColumnIndex); });
    return ordinal ? &snapshot.pointHitRecords[ordinal.value()] : nullptr;
}

std::optional<D2D1_RECT_F> FindSnapshotFragmentBounds(const AccessibilitySnapshot& snapshot,
                                                      AccessibilityFragmentKind kind,
                                                      const ControlPath& path,
                                                      size_t treeVisibleIndex,
                                                      uint64_t gridRowId,
                                                      size_t gridColumnIndex) noexcept
{
    const AccessibilityPointHitSnapshot* const hit = FindSnapshotPointHitRecord(snapshot, kind, path, treeVisibleIndex, gridRowId, gridColumnIndex);
    return hit ? ResolveAccessibilityHitRect(snapshot, *hit) : std::nullopt;
}

// W5.3: the scope a control's own fragment lies in (its render effects, the scrolls around it): what takes a rectangle in the
// control's own coordinates to the window as shown. None when the control has no fragment or its scope is not shown.
const AccessibilityScrollScope* FindSnapshotControlScope(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    const AccessibilityPointHitSnapshot* const hit = FindSnapshotPointHitRecord(snapshot, AccessibilityFragmentKind::Control, path, 0u, 0u, 0u);
    const auto& scopes                             = snapshot.scrollScopes;
    return hit && hit->scope < scopes.size() && scopes[hit->scope].shown ? &scopes[hit->scope] : nullptr;
}

std::optional<D2D1_RECT_F> ResolveInControlScope(const AccessibilityScrollScope* scope, const D2D1_RECT_F& rect) noexcept
{
    return scope ? ApplyAccessibilityPointHitContext(rect, scope->context) : std::nullopt;
}

// A control's identity in runtime ids: a process-wide serial kept in its lifetime token (whose value is otherwise
// unused), assigned when the control is first published on its host's thread. A later control can reuse the token's
// address once every weak reference to an old one is gone; a serial does not repeat until 2^32 controls are published.
[[nodiscard]] uint64_t ControlIdentityOf(const std::weak_ptr<int>& lifetime) noexcept
{
    static std::atomic<uint32_t> nextSerial{0u};
    const std::shared_ptr<int> token = lifetime.lock();
    if (! token)
        return 0u;
    if (*token == 0)
    {
        uint32_t serial = 0u;
        while (serial == 0u)
            serial = nextSerial.fetch_add(1u, std::memory_order_relaxed) + 1u;
        *token = static_cast<int>(serial);
    }
    return static_cast<uint32_t>(*token);
}

// The records AppendAccessibilitySnapshotNavigation makes: the same visibility, semantic and path-depth rules. The same walk
// indexes every Label with a mnemonic target (W8.3) among the controls it enters, in tree order. A hidden control, or a child
// whose path is too wide for a record, is not entered: it is kept as a deferred root, with its tree-order position, when it
// is less than kAccessibilityMaxDepth levels below the root, where the label lookup the index replaced also looked
// (hidden controls included). `sequence` numbers the controls met, in tree order.
size_t CountAccessibilitySnapshotNavigation(
    const Control* current, const ControlPath& basePath, uint32_t depth, AccessibilityLabelIndexBuild& labels, uint64_t& sequence)
{
    if (! current)
        return 0u;
    const uint64_t order = ++sequence << 32u;
    if (! current->IsVisible())
    {
        if (depth < kAccessibilityMaxDepth)
            labels.deferred.push_back(AccessibilityDeferredLabelRoot{current, GetControlLifetimeToken(*current), depth, order});
        return 0u;
    }
    if (depth < kAccessibilityMaxDepth)
        if (const auto* label = AccessibilityAs<Label>(current); label && label->GetMnemonicTarget())
            labels.building->push_back(
                AccessibilityLabelLink{reinterpret_cast<uintptr_t>(label->GetMnemonicTarget()), label, GetControlLifetimeToken(*label), order});
    size_t count = IsSemanticAccessibilityControl(current) ? 1u : 0u;
    for (size_t index = 0u; index < current->GetLogicalChildCount(); ++index)
    {
        const Control* child = current->GetLogicalChild(index);
        if (! child)
            continue;
        ControlPath childPath{};
        if (TryAppendPathIndex(basePath, index, childPath))
            count += CountAccessibilitySnapshotNavigation(child, childPath, depth + 1u, labels, sequence);
        else if (depth + 1u < kAccessibilityMaxDepth)
            labels.deferred.push_back(AccessibilityDeferredLabelRoot{child, GetControlLifetimeToken(*child), depth + 1u, ++sequence << 32u});
    }
    return count;
}

// The labels of a deferred subtree, in tree order below its root's position, read the first time a record's name looks a
// label up (W8.3); each control read counts in accessibility.hiddenLabelReads.
void IndexDeferredAccessibilityLabels(const Control* current, uint32_t depth, uint64_t major, uint64_t& minor, std::vector<AccessibilityLabelLink>& links)
{
    if (! current)
        return;
    ++Detail::Work().accessibility.hiddenLabelReads;
    const uint64_t order = major | minor++;
    if (const auto* label = AccessibilityAs<Label>(current); label && label->GetMnemonicTarget())
        links.push_back(AccessibilityLabelLink{reinterpret_cast<uintptr_t>(label->GetMnemonicTarget()), label, GetControlLifetimeToken(*label), order});
    if (depth + 1u >= kAccessibilityMaxDepth)
        return;
    for (size_t index = 0u; index < current->GetLogicalChildCount(); ++index)
        IndexDeferredAccessibilityLabels(current->GetLogicalChild(index), depth + 1u, major, minor, links);
}

void CompleteAccessibilityLabelIndex(AccessibilityLabelIndexBuild& labels)
{
    for (const AccessibilityDeferredLabelRoot& root : labels.deferred)
    {
        if (root.lifetime.expired())
            continue; // A callback changed the tree: the build is not current and is dropped.
        uint64_t minor = 0u;
        IndexDeferredAccessibilityLabels(root.control, root.depth, root.order, minor, *labels.building);
    }
    labels.deferred.clear();
    std::ranges::sort(*labels.building, [](const AccessibilityLabelLink& x, const AccessibilityLabelLink& y) noexcept {
        return x.target != y.target ? x.target < y.target : x.order < y.order;
    });
    labels.complete = true;
}
// The text of `target`'s mnemonic label: the first Label in tree order whose target it is and whose text is not empty, as
// the label index of the build holds them (W8.3). Owner thread; a label is read only while it is alive.
[[nodiscard]] std::wstring_view FindIndexedLabelText(const AccessibilitySharedVector<AccessibilityLabelLink>& labels, const Control* target) noexcept
{
    const auto address = reinterpret_cast<uintptr_t>(target);
    const auto* link   = std::lower_bound(
        labels.begin(), labels.end(), address, [](const AccessibilityLabelLink& entry, uintptr_t value) noexcept { return entry.target < value; });
    for (; link != labels.end() && link->target == address; ++link)
        if (! link->lifetime.expired())
            if (const std::wstring_view text = link->label->GetText(); ! text.empty())
                return text;
    return {};
}

bool AppendAccessibilitySnapshotNavigation(ControlHost& host,
                                           const Control* root,
                                           const Control* current,
                                           const ControlPath& basePath,
                                           AccessibilitySnapshot& snapshot,
                                           const AccessibilitySnapshotBuild& build,
                                           bool ancestorsEnabled)
{
    if (! current || ! current->IsVisible())
    {
        return true;
    }

    const bool effectiveEnabled = ancestorsEnabled && current->IsEnabled();

    if (IsSemanticAccessibilityControl(current))
    {
        snapshot.semanticControlOrder.Building().push_back(basePath);
        snapshot.controlsByAddress.Building().push_back(AccessibilityControlAddress{
            .address = reinterpret_cast<uintptr_t>(current), .ordinal = static_cast<uint32_t>(snapshot.controlNavigationRecords.size())});

        // Made in place, and complete before the children below add theirs.
        if (! FillAccessibilityControlRecord(
                host, root, current, basePath, build, effectiveEnabled, snapshot.controlNavigationRecords.Building().emplace_back()))
            return false;
    }

    for (size_t index = 0u; index < current->GetLogicalChildCount(); ++index)
    {
        const Control* child = current->GetLogicalChild(index);
        if (! child)
        {
            continue;
        }
        ControlPath childPath{};
        if (! TryAppendPathIndex(basePath, index, childPath))
            continue;
        if (! AppendAccessibilitySnapshotNavigation(host, root, child, childPath, snapshot, build, effectiveEnabled))
            return false;
    }
    return true;
}

// A text control's document copied into a record (W8.3: counted). A build makes one only for a rich editor, whose source is a
// piece tree, and on the legacy test path, which copies as every build did before.
[[nodiscard]] AccessibilityRecordText CopyAccessibleText(std::wstring_view text)
{
    if (text.empty())
        return {};
    ++Detail::Work().accessibility.textCopies;
    return AccessibilityRecordText(MakeSharedText(std::wstring(text)));
}

// The value a record publishes (W8.3): a field's or an editable combo box's own buffer, shared, never copied.
[[nodiscard]] AccessibilityRecordText ReadAccessibleValueText(const Control* control)
{
    if (AccessibilityLegacyRecordReads())
        return CopyAccessibleText(GetControlAccessibleValue(control));
    if (const auto* field = AccessibilityAs<TextField>(control))
        return field->IsMasked() ? AccessibilityRecordText{} : AccessibilityRecordText(SharedTextInputAccess::Text(*field));
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
    {
        if (comboBox->IsEditable())
            return AccessibilityRecordText(SharedTextInputAccess::Text(*comboBox));
        // A chosen item's display text: a label of the list, not a document.
        const std::wstring_view displayed = comboBox->GetDisplayedText();
        return displayed.empty() ? AccessibilityRecordText{} : AccessibilityRecordText(MakeSharedText(std::wstring(displayed)));
    }
    return {};
}

// The text a record's TextPattern reads when the host's text-input cache is not its control's (W8.3): the control's own
// buffer, shared; a rich editor's source flattened, a copy.
[[nodiscard]] AccessibilityRecordText ReadAccessibleRangeText(const Control* control)
{
    if (AccessibilityLegacyRecordReads())
        return CopyAccessibleText(GetControlAccessibleTextRangeText(control));
    if (const auto* editor = AccessibilityAs<RichTextEditor>(control))
        return CopyAccessibleText(editor->GetText());
    if (const auto* field = AccessibilityAs<TextField>(control))
        return field->IsMasked() ? AccessibilityRecordText{} : AccessibilityRecordText(SharedTextInputAccess::Text(*field));
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
        return comboBox->IsEditable() ? AccessibilityRecordText(SharedTextInputAccess::Text(*comboBox)) : AccessibilityRecordText{};
    return {};
}
// Everything a semantic control's record holds, read from the control as it is now: a whole build fills one per control, an
// incremental publication (W8.2) one per marked control. `effectiveEnabled` is the control's enabled state with its ancestors'.
bool FillAccessibilityControlRecord(ControlHost& host,
                                    const Control* root,
                                    const Control* current,
                                    const ControlPath& basePath,
                                    const AccessibilitySnapshotBuild& build,
                                    bool effectiveEnabled,
                                    AccessibilityControlNavigationSnapshot& record)
{
    {
        record.path                        = basePath;
        record.controlLifetime             = GetControlLifetimeToken(*current);
        record.controlIdentity             = ControlIdentityOf(record.controlLifetime);
        record.controlTypeId               = GetControlTypeId(current);
        record.controlAccessibleName       = std::wstring(GetControlAccessibleName(build, root, current));
        record.controlAccessibleHelpText   = current->GetAccessibleHelpText();
        record.controlAccessibleItemStatus = current->GetAccessibleItemStatus();
        if (const auto* label = current->GetAccessibleLabelledBy())
            record.controlLabelIdentity = ControlIdentityOf(GetControlLifetimeToken(*label));
        record.controlRequiredForForm  = current->IsAccessibleRequiredForForm();
        record.controlDataValidForForm = current->IsAccessibleDataValidForForm();
        record.controlAutomationId     = current->GetAccessibleAutomationId();
        record.controlVisible          = current->IsVisible();
        record.controlEnabled          = effectiveEnabled;
        record.controlFocusable        = current->IsFocusable();
        record.controlHasFocus         = current->HasFocus();
        if (const auto* textField = AccessibilityAs<TextField>(current))
        {
            record.controlIsPassword = textField->IsMasked();
        }
        record.controlSupportsInvoke = SupportsInvokePattern(current);
        record.controlSupportsToggle = SupportsTogglePattern(current);
        if (const auto* group = AccessibilityAs<RadioButtons>(current))
        {
            auto radioGroup = std::make_shared<RadioGroupSnapshot>();
            for (size_t index = 0u; index < group->GetLogicalChildCount(); ++index)
            {
                const auto* choice = AccessibilityAs<RadioButton>(group->GetLogicalChild(index));
                ControlPath childPath{};
                if (choice && choice->IsVisible() && TryAppendPathIndex(basePath, index, childPath))
                {
                    radioGroup->childPaths.push_back(childPath);
                    if (choice->IsChecked())
                        radioGroup->selectedPaths.push_back(childPath);
                }
            }
            record.radioGroup = std::move(radioGroup);
        }
        if (const auto* radio = AccessibilityAs<RadioButton>(current))
        {
            record.controlSupportsSelectionItem = true;
            record.controlSelectionItemSelected = radio->IsChecked();
            if (const auto* group = AccessibilityAs<RadioButtons>(ControlModelQueryAccess::LogicalParent(*radio)))
            {
                for (size_t index = 0u; index < group->GetLogicalChildCount(); ++index)
                {
                    const auto* choice = AccessibilityAs<RadioButton>(group->GetLogicalChild(index));
                    if (! choice || ! choice->IsVisible())
                        continue;
                    ++record.controlSizeOfSet;
                    if (choice == radio)
                        record.controlPositionInSet = record.controlSizeOfSet;
                }
                if (record.controlPositionInSet == 0u)
                    record.controlSizeOfSet = 0u;
            }
        }
        if (const auto* button = AccessibilityAs<Button>(current))
        {
            record.controlDisclosureExpanded = button->GetDisclosureExpanded();
        }
        else if (const auto* expander = AccessibilityAs<Expander>(current))
        {
            record.controlDisclosureExpanded = expander->IsExpanded();
        }
        record.controlSupportsValue      = SupportsValuePattern(current);
        record.controlSupportsText       = SupportsTextPattern(current);
        record.controlSupportsText2      = AccessibilityAs<RichTextEditor>(current) != nullptr;
        record.controlSupportsRangeValue = SupportsRangeValuePattern(current);
        record.controlValueReadOnly      = IsValueReadOnly(current);
        if (record.controlSupportsValue)
        {
            record.controlAccessibleValue = ReadAccessibleValueText(current);
        }
        if (record.controlSupportsText)
        {
            TextRangeSpan selectionRange{};
            bool hasSelectionRange = false;
            NativeTextInputState nativeState{};
            SharedText nativeText;
            const bool legacy = AccessibilityLegacyRecordReads();
            if (legacy ? host.TryReadNativeTextInputState(current, nativeState)
                       : EmbeddedAccessibilityAccess::TryReadNativeTextInputState(host, current, nativeState, nativeText))
            {
                AccessibilityTextRecord& text = record.BuildingText();
                // The host's shared cache text (W8.3); before, a copy of it.
                text.controlAccessibleText = legacy ? CopyAccessibleText(nativeState.text) : AccessibilityRecordText(std::move(nativeText));
                text.controlTextCaretIndex = nativeState.caretIndex;
                selectionRange    = GetTextRangeSpanFromState(nativeState.caretIndex, nativeState.selectionAnchorIndex, text.controlAccessibleText.size());
                hasSelectionRange = true;
                text.controlTextSelectionStart        = selectionRange.start;
                text.controlTextSelectionEnd          = selectionRange.end;
                text.controlTextCompositionStart      = nativeState.compositionStartIndex;
                text.controlTextCompositionEnd        = nativeState.compositionEndIndex;
                text.controlTextConversionTargetStart = nativeState.conversionTargetStartIndex;
                text.controlTextConversionTargetEnd   = nativeState.conversionTargetEndIndex;
            }
            else
            {
                AccessibilityTextRecord& text  = record.BuildingText();
                text.controlAccessibleText     = ReadAccessibleRangeText(current);
                selectionRange                 = GetControlAccessibleSelectionRange(&host, current, text.controlAccessibleText.size());
                hasSelectionRange              = true;
                text.controlTextSelectionStart = selectionRange.start;
                text.controlTextSelectionEnd   = selectionRange.end;
            }

            if (const auto* editor = AccessibilityAs<RichTextEditor>(current))
            {
                const auto view                               = Detail::RichEditorAccessibilityAccess::Capture(*editor, host);
                record.BuildingText().controlTextCaretIndex   = view.selection.caret;
                record.BuildingText().controlTextVisibleRange = view.visibleRange;
                if (const auto& document = view.document)
                {
                    const auto epoch            = EmbeddedAccessibilityAccess::RichSemanticEpoch(*editor);
                    const auto semanticRevision = epoch ? epoch->revision.load(std::memory_order_acquire) : 0u;
                    // Capture the source/epoch pair before fallible preparation;
                    // a retired pair cannot be restamped as a newer publication.
                    const auto binding    = EmbeddedAccessibilityAccess::RichSemanticBindingRevision(*editor);
                    auto rich             = std::make_shared<AccessibilityRichTextSnapshot>(document, epoch, semanticRevision, binding);
                    const auto readFamily = [](IDWriteTextFormat* format, std::wstring& family) -> HRESULT
                    {
                        if (! format)
                            return E_UNEXPECTED;
                        family.resize(static_cast<size_t>(format->GetFontFamilyNameLength()) + 1u);
                        auto result = format->GetFontFamilyName(family.data(), static_cast<UINT32>(family.size()));
#if DXUI_ENABLE_DIAGNOSTICS
                        if (FAILED(g_richAccessibilityFontFailure))
                        {
                            ++g_richAccessibilityFontFailureCount;
                            result = g_richAccessibilityFontFailure;
                        }
#endif
                        if (FAILED(result))
                            return result;
                        family.pop_back();
                        return S_OK;
                    };
                    auto* body               = host.GetTextFormat(FontRole::Body);
                    const HRESULT bodyResult = readFamily(body, rich->bodyFont);
                    if (FAILED(bodyResult))
                    {
                        build.failure = bodyResult;
                        return false;
                    }
                    const HRESULT codeResult = readFamily(host.GetTextFormat(FontRole::Monospace), rich->codeFont);
                    if (FAILED(codeResult))
                    {
                        build.failure = codeResult;
                        return false;
                    }
                    rich->fontSizePoints                = static_cast<double>(body->GetFontSize()) * 72.0 / 96.0;
                    rich->externalLinkActivationEnabled = editor->HasLinkActivationHandler();
                    rich->readOnlyTasksInteractive      = editor->GetTaskTogglePolicy() == RichTextTaskTogglePolicy::AlwaysInteractive;
                    const auto& appearance              = editor->GetAppearance();
                    if (! appearance.bodyFontFamily.empty())
                        rich->bodyFont = appearance.bodyFontFamily;
                    if (! appearance.codeFontFamily.empty())
                        rich->codeFont = appearance.codeFontFamily;
                    if (appearance.bodyFontSizeDip > 0.0f)
                        rich->fontSizePoints = static_cast<double>(appearance.bodyFontSizeDip) * 72.0 / 96.0;
                    rich->codeFontSizePoints =
                        appearance.codeFontSizeDip > 0.0f ? static_cast<double>(appearance.codeFontSizeDip) * 72.0 / 96.0 : rich->fontSizePoints;
                    rich->headingScaleStep   = appearance.headingScaleStep;
                    rich->headingFontSizeDip = appearance.headingFontSizeDip;
                    if (editor->GetDecorationStatus() == RichTextDecorationStatus::Ready)
                        for (const auto& decoration : editor->GetDecorations())
                            if (decoration.annotation != RichTextAnnotationKind::None)
                            {
                                std::optional<D2D1_RECT_F> bounds;
                                if (const auto rectangles = editor->TryGetTextInputRangeRects(host, decoration.start, decoration.start + decoration.length))
                                    for (const auto& rectangle : rectangles.value())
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
                                rich->annotations.push_back({{decoration.start, decoration.start + decoration.length}, decoration.annotation, bounds});
                            }
                    if (! rich->annotations.empty())
                    {
                        std::vector<size_t> boundaries(0u);
                        boundaries.reserve(rich->annotations.size() * 2u + 2u);
                        boundaries.push_back(0u);
                        boundaries.push_back(document->Map().SourceLength());
                        for (const auto& annotation : rich->annotations)
                        {
                            boundaries.push_back(annotation.source.first);
                            boundaries.push_back(annotation.source.last);
                        }
                        std::ranges::sort(boundaries);
                        const auto duplicate = std::ranges::unique(boundaries);
                        boundaries.erase(duplicate.begin(), duplicate.end());
                        rich->annotationTypes.reserve(boundaries.size() - 1u);
                        for (size_t boundary = 1u; boundary < boundaries.size(); ++boundary)
                        {
                            const auto first = boundaries[boundary - 1u], last = boundaries[boundary];
                            unsigned mask{};
                            for (const auto& annotation : rich->annotations)
                                if (annotation.source.first <= first && first < annotation.source.last)
                                    mask |= 1u << (static_cast<unsigned>(annotation.kind) - 1u);
                            if (! rich->annotationTypes.empty() && rich->annotationTypes.back().mask == mask)
                                rich->annotationTypes.back().source.last = last;
                            else
                                rich->annotationTypes.push_back({{first, last}, mask});
                        }
                        rich->formatRuns.reserve(document->SourceRuns().size() + boundaries.size());
                        for (const auto& run : document->SourceRuns())
                        {
                            auto first      = run.start;
                            const auto last = run.start + run.length;
                            for (auto boundary = std::upper_bound(boundaries.begin(), boundaries.end(), first);
                                 boundary != boundaries.end() && *boundary < last;
                                 ++boundary)
                            {
                                auto split   = run;
                                split.start  = first;
                                split.length = *boundary - first;
                                rich->formatRuns.push_back(split);
                                first = *boundary;
                            }
                            auto split   = run;
                            split.start  = first;
                            split.length = last - first;
                            rich->formatRuns.push_back(split);
                        }
                    }
                    for (const auto& run : document->SourceRuns())
                        if ((run.flags & RichText::Link) && editor->IsLinkUnderlineVisible(run.start))
                            rich->underlinedLinks.push_back({run.start, run.start + run.length});
                    rich->bounds.reserve(document->Elements().size());
                    const auto copyName    = editor->GetCodeCopyAccessibleName();
                    const bool copyEnabled = ! copyName.empty() && appearance.markdownPresentation == RichText::MarkdownPresentationStyle::Subtle &&
                                             ! document->Syntax()->SourceRegion();
                    if (copyEnabled)
                    {
                        rich->copyName.assign(copyName);
                        rich->copyBounds.resize(document->Elements().size());
                    }
                    for (size_t element = 0u; element < document->Elements().size(); ++element)
                    {
                        auto bounds = editor->GetSemanticElementBounds(host, element);
                        rich->bounds.push_back(bounds);
                        const auto& value = document->Elements()[element];
                        const auto& nodes = document->Syntax()->Nodes();
                        if (copyEnabled && value.role == RichText::SemanticRole::Code && value.syntaxNode < nodes.size() &&
                            (nodes[value.syntaxNode].block.kind == RichText::MarkdownBlockKind::FencedCode ||
                             nodes[value.syntaxNode].block.kind == RichText::MarkdownBlockKind::IndentedCode))
                            rich->copyBounds[element] = editor->GetSemanticCodeCopyBounds(host, element);
                    }
                    record.BuildingText().controlRichText = std::move(rich);
                }
            }

            if (hasSelectionRange && selectionRange.start != selectionRange.end)
            {
                if (std::optional<std::vector<D2D1_RECT_F>> bounds =
                        TryResolveTextRangeCaretRects(host, *current, record.BuildingText().controlAccessibleText, selectionRange);
                    bounds.has_value() && ! bounds->empty())
                {
                    record.BuildingText().controlTextSelectionBoundsDip = std::move(bounds.value());
                }
                else if (! AccessibilityAs<RichTextEditor>(current))
                {
                    record.BuildingText().controlTextSelectionBoundsDip.push_back(ResolveTextPatternViewportRect(current));
                }
                MapTextRangeRectsOut(*current, record.BuildingText().controlTextSelectionBoundsDip);
            }
        }
        if (const auto* toggle = AccessibilityAs<Toggle>(current))
        {
            const auto* const checkbox = AccessibilityAs<Checkbox>(toggle);
            record.controlToggleState =
                checkbox && checkbox->IsIndeterminate() ? ToggleState_Indeterminate : (toggle->IsChecked() ? ToggleState_On : ToggleState_Off);
        }
        else if (const auto* button = AccessibilityAs<Button>(current); button && button->GetToggleState().has_value())
        {
            record.controlToggleState = button->GetToggleState().value() ? ToggleState_On : ToggleState_Off;
        }
        if (const auto* slider = AccessibilityAs<Slider>(current))
        {
            record.BuildingRange().controlRangeValue       = slider->GetValue();
            record.BuildingRange().controlRangeMinimum     = slider->GetMinimum();
            record.BuildingRange().controlRangeMaximum     = slider->GetMaximum();
            record.BuildingRange().controlRangeSmallChange = slider->GetStep();
            record.BuildingRange().controlRangeLargeChange = slider->GetLargeStep();
        }
        else if (const auto* progress = AccessibilityAs<ProgressBar>(current))
        {
            record.BuildingRange().controlRangeValue       = progress->GetValue();
            record.BuildingRange().controlRangeMinimum     = progress->GetMinimum();
            record.BuildingRange().controlRangeMaximum     = progress->GetMaximum();
            record.BuildingRange().controlRangeSmallChange = 0.0;
            record.BuildingRange().controlRangeLargeChange = 0.0;
        }
        else if (const auto* splitter = AccessibilityAs<Splitter>(current))
        {
            // The separator position in DIPs between the limits the pane minimums allow, stepped like the keyboard.
            record.BuildingRange().controlRangeValue       = splitter->GetPosition();
            record.BuildingRange().controlRangeMinimum     = splitter->ClampPosition(std::numeric_limits<float>::lowest());
            record.BuildingRange().controlRangeMaximum     = splitter->ClampPosition((std::numeric_limits<float>::max)());
            record.BuildingRange().controlRangeSmallChange = Splitter::kKeyboardStepDip;
            record.BuildingRange().controlRangeLargeChange = Splitter::kKeyboardLargeStepDip;
        }
        else if (const auto* indicator = AccessibilityAs<PageIndicator>(current))
        {
            // The page counted from 1 among the indicator's pages, one page a step.
            record.BuildingRange().controlRangeValue       = static_cast<double>(indicator->GetSelectedIndex()) + 1.0;
            record.BuildingRange().controlRangeMinimum     = 1.0;
            record.BuildingRange().controlRangeMaximum     = static_cast<double>((std::max)(indicator->GetPageCount(), 1u));
            record.BuildingRange().controlRangeSmallChange = 1.0;
            record.BuildingRange().controlRangeLargeChange = 1.0;
        }
        if (const auto* textField = AccessibilityAs<TextField>(current))
        {
            record.hasPasswordRevealButton = textField->IsPasswordRevealButtonVisibleForAccessibility();
            if (record.hasPasswordRevealButton)
            {
                record.BuildingText().passwordRevealButtonAccessibleName = textField->GetPasswordRevealAccessibleName();
                record.BuildingText().passwordRevealButtonEnabled        = effectiveEnabled;
            }
        }
        else if (const auto* tree = AccessibilityAs<Tree>(current))
        {
            record.isTree                               = true;
            record.BuildingTree().treeBindingRevision   = ControlModelQueryAccess::BindingRevision(*tree);
            record.BuildingTree().treeIsEnabled         = effectiveEnabled;
            record.BuildingTree().treeCanSelectMultiple = tree->MultiSelectEnabled();
            if (const auto* model = tree->GetModel())
            {
                const BorrowedControlModelGuard<Tree, ITreeModel> modelGuard(*tree, record.controlLifetime, model);
                const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && build.IsCurrent(tree, record.controlLifetime, basePath); };
                record.BuildingTree().treeVisibleItemCount = model->GetVisibleItemCount();
                if (! isCurrent())
                    return false;
                record.BuildingTree().preparedTreeRows = model->CapturePreparedAccessibilityRows();
                if (! isCurrent())
                    return false;
                if (record.BuildingTree().preparedTreeRows && record.BuildingTree().preparedTreeRows->GetCount() != record.BuildingTree().treeVisibleItemCount)
                    record.BuildingTree().preparedTreeRows.reset();
                if (! isCurrent())
                    return false;
                if (! record.BuildingTree().preparedTreeRows)
                    record.BuildingTree().treeItems.reserve(record.BuildingTree().treeVisibleItemCount);
                const std::optional<uint64_t> focusedItemId = tree->GetFocusedItemId();
                // With multi-select the selection is the tree's set, reported for the rows that are visible. A single
                // selection builds no set.
                std::optional<std::unordered_set<uint64_t>> selectedItemIds;
                if (record.BuildingTree().treeCanSelectMultiple && ! record.BuildingTree().preparedTreeRows)
                {
                    const std::vector<uint64_t> selection = tree->GetSelectedItemIds();
                    selectedItemIds.emplace(selection.begin(), selection.end());
                }
                if (record.BuildingTree().preparedTreeRows)
                {
                    const auto selection = tree->GetSelectedItemIds();
                    if (focusedItemId)
                    {
                        const auto focused = record.BuildingTree().preparedTreeRows->FindItem(*focusedItemId);
                        if (focused && focused->itemId == *focusedItemId && focused->visibleIndex < record.BuildingTree().treeVisibleItemCount)
                            record.BuildingTree().focusedTreeVisibleIndex = focused->visibleIndex;
                        if (! isCurrent())
                            return false;
                    }
                    for (const auto id : selection)
                    {
                        const auto item = record.BuildingTree().preparedTreeRows->FindItem(id);
                        if (! isCurrent())
                            return false;
                        if (item && item->itemId == id && item->visibleIndex < record.BuildingTree().treeVisibleItemCount)
                            record.BuildingTree().selectedTreeItemIds.push_back(id);
                    }
                    if (! isCurrent())
                        return false;
                }
                else
                {
                    // W10.3: a row the model has not got is named, and given its status, by the Tree's text for its state; its
                    // content is not used. One GetRowRun per run of rows that share a state.
                    const ITreeRowAvailability* const rowAvailability = EmbeddedAccessibilityAccess::TreeRowAvailability(*tree);
                    size_t runEnd                                     = 0u;
                    ModelRowState runState                            = ModelRowState::Ready;
                    for (size_t visibleIndex = 0u; visibleIndex < record.BuildingTree().treeVisibleItemCount; ++visibleIndex)
                    {
                        if (rowAvailability && visibleIndex >= runEnd)
                        {
                            const size_t asked    = record.BuildingTree().treeVisibleItemCount - visibleIndex;
                            const ModelRowRun run = rowAvailability->GetRowRun(visibleIndex, asked);
                            if (! isCurrent())
                                return false;
                            runEnd   = visibleIndex + std::clamp(run.count, size_t{1u}, asked); // a longer answer is cut to the rows asked
                            runState = run.state;
                        }
                        TreeItemData item{};
                        model->GetVisibleItem(visibleIndex, item);
                        if (! isCurrent())
                            return false;
                        const bool notReady = rowAvailability && runState != ModelRowState::Ready;
                        if (notReady)
                        {
                            item.text      = std::wstring(EmbeddedAccessibilityAccess::TreeRowStateText(*tree, runState));
                            item.badgeText = item.text;
                        }
                        record.BuildingTree().treeItems.push_back(AccessibilityTreeItemSnapshotRecord{.visibleIndex = visibleIndex,
                                                                                                      .itemId       = item.id,
                                                                                                      .text         = item.text,
                                                                                                      .badgeText    = item.badgeText,
                                                                                                      .depth        = item.depth,
                                                                                                      .hasChildren  = item.hasChildren,
                                                                                                      .expanded     = item.expanded,
                                                                                                      .notReady     = notReady});
                        if (focusedItemId && focusedItemId.value() == item.id)
                        {
                            record.BuildingTree().focusedTreeVisibleIndex = visibleIndex;
                        }
                        if (selectedItemIds ? selectedItemIds->contains(item.id) : tree->IsItemSelected(item.id))
                        {
                            record.BuildingTree().selectedTreeItemIds.push_back(item.id);
                        }
                    }
                }
            }
        }
        else if (const auto* grid = AccessibilityAs<Grid>(current))
        {
            const bool captureGridSnapshotPerf          = Debug::Perf::IsCaptureEnabled();
            const auto gridSnapshotStartedAt            = std::chrono::steady_clock::now();
            size_t materializedOffscreenRowCount        = 0u;
            record.isGrid                               = true;
            record.BuildingGrid().gridCanSelectMultiple = grid->GetSelectionMode() != GridSelectionMode::Single;
            record.BuildingGrid().gridIsEnabled         = effectiveEnabled;
            if (const auto* model = grid->GetModel())
            {
                record.BuildingGrid().gridModelIdentity             = model;
                record.BuildingGrid().gridModelAssignmentGeneration = grid->GetModelAssignmentGeneration();
                const BorrowedControlModelGuard<Grid, IGridModel> modelGuard(*grid, record.controlLifetime, model);
                const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && build.IsCurrent(grid, record.controlLifetime, basePath); };
                record.BuildingGrid().gridRowCount = model->GetRowCount();
                if (! isCurrent())
                    return false;
                record.BuildingGrid().gridColumnCount = model->GetColumnCount();
                if (! isCurrent())
                    return false;

                const size_t visibleColumnCount = grid->GetVisibleColumnCount();
                if (! isCurrent())
                    return false;
                record.BuildingGrid().gridVisibleColumns.reserve(visibleColumnCount);
                for (size_t visibleColumnIndex = 0u; visibleColumnIndex < visibleColumnCount; ++visibleColumnIndex)
                {
                    const std::optional<size_t> columnIndex = grid->GetVisibleColumnAt(visibleColumnIndex);
                    if (! isCurrent())
                        return false;
                    if (columnIndex)
                        record.BuildingGrid().gridVisibleColumns.push_back(columnIndex.value());
                }
                // Every column has its header element, in display order, so a cell of a scrolled-out column names its header.
                record.BuildingGrid().gridColumnDisplayOrder = ControlModelQueryAccess::GridColumnDisplayOrder(*grid);
                if (! isCurrent())
                    return false;
                {
                    std::vector<bool> seen(record.BuildingGrid().gridColumnCount, false);
                    const bool permutation = record.BuildingGrid().gridColumnDisplayOrder.size() == record.BuildingGrid().gridColumnCount &&
                                             std::ranges::all_of(record.BuildingGrid().gridColumnDisplayOrder,
                                                                 [&](size_t column)
                    {
                        if (column >= seen.size() || seen[column])
                            return false;
                        seen[column] = true;
                        return true;
                    });
                    if (! permutation)
                    {
                        record.BuildingGrid().gridColumnDisplayOrder.resize(record.BuildingGrid().gridColumnCount);
                        std::iota(record.BuildingGrid().gridColumnDisplayOrder.begin(), record.BuildingGrid().gridColumnDisplayOrder.end(), size_t{0u});
                    }
                }
                record.BuildingGrid().gridHeaders.reserve(record.BuildingGrid().gridColumnCount);
                for (const size_t columnIndex : record.BuildingGrid().gridColumnDisplayOrder)
                {
                    const GridColumnDesc columnDesc = model->GetColumn(columnIndex);
                    if (! isCurrent())
                        return false;
                    record.BuildingGrid().gridHeaders.push_back(AccessibilityGridHeaderSnapshotRecord{
                        .columnIndex = columnIndex, .gridHeaderName = std::wstring(GetGridHeaderAccessibleName(columnDesc))});
                }

                const size_t visibleRowCount = grid->GetVisibleRowCount();
                if (! isCurrent())
                    return false;
                record.BuildingGrid().gridVisibleRows.reserve(visibleRowCount);
                record.BuildingGrid().gridVisibleRowIds.reserve(visibleRowCount);
                record.BuildingGrid().gridRows.reserve(visibleRowCount);
                for (size_t visibleRowIndex = 0u; visibleRowIndex < visibleRowCount; ++visibleRowIndex)
                {
                    const std::optional<size_t> rowIndex = grid->GetVisibleRowAt(visibleRowIndex);
                    if (! isCurrent())
                        return false;
                    if (rowIndex)
                    {
                        const uint64_t rowId = model->GetStableRowId(rowIndex.value());
                        if (! isCurrent())
                            return false;
                        record.BuildingGrid().gridVisibleRows.push_back(rowIndex.value());
                        record.BuildingGrid().gridVisibleRowIds.push_back(rowId);
                        record.BuildingGrid().gridRows.push_back(AccessibilityGridRowSnapshotRecord{.rowIndex = rowIndex.value(), .rowId = rowId});
                    }
                }

                record.BuildingGrid().gridCells.reserve(record.BuildingGrid().gridVisibleRows.size() * record.BuildingGrid().gridColumnCount);
                // W10.3: a row the model reports Pending or Failed is listed with its index and id, and none of its content is
                // read. A model that is not an availability costs this one test per row.
                const IGridRowAvailability* const rowAvailability = EmbeddedAccessibilityAccess::GridRowAvailability(*grid);
                if (rowAvailability)
                {
                    record.BuildingGrid().gridPendingStateText = std::wstring(EmbeddedAccessibilityAccess::GridPendingStateText(*grid));
                    record.BuildingGrid().gridFailedStateText  = std::wstring(EmbeddedAccessibilityAccess::GridFailedStateText(*grid));
                }
                GridRowStateCursor rowStates{.availability = rowAvailability};
                for (size_t rowOrdinal = 0u; rowOrdinal < record.BuildingGrid().gridVisibleRows.size(); ++rowOrdinal)
                {
                    const size_t rowIndex      = record.BuildingGrid().gridVisibleRows[rowOrdinal];
                    const uint64_t rowId       = record.BuildingGrid().gridVisibleRowIds[rowOrdinal];
                    const size_t rowCellsBegin = record.BuildingGrid().gridCells.size();
                    if (rowAvailability && rowStates.IsPending(rowIndex, record.BuildingGrid().gridVisibleRows.size() - rowOrdinal))
                    {
                        if (! isCurrent())
                            return false;
                        const bool failed = rowStates.state == ModelRowState::Failed;
                        for (size_t columnIndex = 0u; columnIndex < record.BuildingGrid().gridColumnCount; ++columnIndex)
                            record.BuildingGrid().gridCells.push_back(MakePendingGridCellRecord(rowIndex, rowId, columnIndex, failed));
                        if (rowOrdinal < record.BuildingGrid().gridRows.size())
                        {
                            record.BuildingGrid().gridRows[rowOrdinal].gridRowAccessibleName =
                                failed ? record.BuildingGrid().gridFailedStateText : record.BuildingGrid().gridPendingStateText;
                            record.BuildingGrid().gridRows[rowOrdinal].gridRowPending = true;
                            record.BuildingGrid().gridRows[rowOrdinal].gridRowFailed  = failed;
                        }
                        continue;
                    }
                    for (size_t columnIndex = 0u; columnIndex < record.BuildingGrid().gridColumnCount; ++columnIndex)
                    {
                        GridCellData cellData{};
                        model->GetCellData(rowIndex, columnIndex, cellData);
                        if (! isCurrent())
                            return false;

                        std::wstring helpText;
                        std::wstring accessibleText = BuildGridCellAccessibleText(cellData);
                        if (! cellData.tooltipText.empty() && cellData.tooltipText != cellData.text && cellData.tooltipText != accessibleText)
                        {
                            helpText = cellData.tooltipText;
                        }

                        record.BuildingGrid().gridCells.push_back(
                            AccessibilityGridCellStateSnapshotRecord{.rowIndex                   = rowIndex,
                                                                     .rowId                      = rowId,
                                                                     .columnIndex                = columnIndex,
                                                                     .gridCellControlTypeId      = GetGridCellControlTypeId(cellData),
                                                                     .gridCellAccessibleText     = std::move(accessibleText),
                                                                     .gridCellHelpText           = std::move(helpText),
                                                                     .gridCellEnabled            = cellData.enabled,
                                                                     .gridCellChecked            = cellData.checked,
                                                                     .gridCellSupportsToggle     = GridCellSupportsTogglePattern(cellData),
                                                                     .gridCellSupportsValue      = GridCellSupportsValuePattern(cellData),
                                                                     .gridCellSupportsRangeValue = GridCellSupportsRangeValuePattern(cellData),
                                                                     .gridCellRangeValue         = GetGridCellRangeValue(cellData)});
                    }
                    if (rowOrdinal < record.BuildingGrid().gridRows.size())
                    {
                        record.BuildingGrid().gridRows[rowOrdinal].gridRowAccessibleName =
                            ComposeGridRowAccessibleName(record,
                                                         record.BuildingGrid().gridColumnCount,
                                                         [&](size_t column) noexcept -> std::wstring_view
                        {
                            return rowCellsBegin + column < record.BuildingGrid().gridCells.size()
                                       ? std::wstring_view(record.BuildingGrid().gridCells[rowCellsBegin + column].gridCellAccessibleText)
                                       : std::wstring_view{};
                        });
                    }
                }

                const auto selection = grid->GetSelectionModel().GetOrderedSelection();
                record.BuildingGrid().selectedGridRowIds.reserve(selection.size());
                std::unordered_set<uint64_t> visibleRowIds(record.BuildingGrid().gridVisibleRowIds.begin(), record.BuildingGrid().gridVisibleRowIds.end());
                for (const uint64_t rowId : selection)
                {
                    const std::optional<size_t> selectedRowIndex = model->FindRowByStableId(rowId);
                    if (! isCurrent())
                        return false;
                    if (selectedRowIndex)
                    {
                        record.BuildingGrid().selectedGridRowIds.push_back(rowId);
                        if (! visibleRowIds.contains(rowId) && materializedOffscreenRowCount < AccessibilityOffscreenSelectedRowMaterializationLimit())
                        {
                            ++materializedOffscreenRowCount;
                            AccessibilityGridRowSnapshotRecord rowRecord{.rowIndex = selectedRowIndex.value(), .rowId = rowId};
                            if (rowAvailability && rowStates.IsPending(selectedRowIndex.value(), 1u))
                            {
                                // W10.3: listed by its id and named by the pending-state text (the failed-state text for a
                                // Failed row); none of its cells is read.
                                if (! isCurrent())
                                    return false;
                                rowRecord.gridRowFailed = rowStates.state == ModelRowState::Failed;
                                rowRecord.gridRowAccessibleName =
                                    rowRecord.gridRowFailed ? record.BuildingGrid().gridFailedStateText : record.BuildingGrid().gridPendingStateText;
                                rowRecord.gridRowPending = true;
                                record.BuildingGrid().gridRows.push_back(std::move(rowRecord));
                                continue;
                            }
                            std::vector<std::wstring> cellTexts;
                            cellTexts.reserve(record.BuildingGrid().gridColumnCount);
                            for (size_t columnIndex = 0u; columnIndex < record.BuildingGrid().gridColumnCount; ++columnIndex)
                            {
                                GridCellData cellData{};
                                model->GetCellData(selectedRowIndex.value(), columnIndex, cellData);
                                if (! isCurrent())
                                    return false;
                                cellTexts.push_back(BuildGridCellAccessibleText(cellData));
                            }
                            rowRecord.gridRowAccessibleName =
                                ComposeGridRowAccessibleName(record, cellTexts.size(), [&](size_t column) noexcept -> std::wstring_view {
                                return column < cellTexts.size() ? std::wstring_view(cellTexts[column]) : std::wstring_view{};
                            });
                            record.BuildingGrid().gridRows.push_back(std::move(rowRecord));
                        }
                    }
                }
            }
            if (captureGridSnapshotPerf)
            {
                Debug::Perf::Emit(L"dxui.accessibility.grid_snapshot_rebuild_us",
                                  AccessibilityGridSnapshotPerfDetail(),
                                  Debug::Perf::ElapsedUs(gridSnapshotStartedAt),
                                  record.BuildingGrid().selectedGridRowIds.size(),
                                  materializedOffscreenRowCount,
                                  S_OK);
            }
        }

        if (const auto* tabs = AccessibilityAs<TabControl>(current))
        {
            // The tabs a user can choose: hidden ones are none, and the selected one is the tab control's selection.
            record.isTabControl                  = true;
            const auto items                     = ControlModelQueryAccess::Tabs(*tabs);
            const std::optional<size_t> selected = tabs->GetSelectedIndex();
            record.BuildingTabs().tabItems.reserve(items.size());
            for (size_t index = 0u; index < items.size(); ++index)
            {
                if (! items[index].visible)
                    continue;
                record.BuildingTabs().tabItems.push_back(AccessibilityTabItemSnapshotRecord{.tabId = items[index].id, .title = items[index].title});
                if (selected == index)
                    record.BuildingTabs().selectedTabId = items[index].id;
            }
        }
        record.controlSupportsSelection = record.isTree || record.isGrid || record.isTabControl || static_cast<bool>(record.radioGroup);
        record.controlSupportsTable     = record.isGrid && record.Grid().gridColumnCount > 0u;
    }
    return true;
}

std::optional<uint32_t> FindControlRecordOrdinal(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    return snapshot.controlRecordsByPath.Find(
        HashControlPath(path), [&](uint32_t placed) noexcept { return AreControlPathsEqual(snapshot.controlNavigationRecords[placed].path, path); });
}

const AccessibilityControlNavigationSnapshot* FindControlNavigationRecord(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    const std::optional<uint32_t> ordinal = FindControlRecordOrdinal(snapshot, path);
    return ordinal ? &snapshot.controlNavigationRecords[ordinal.value()] : nullptr;
}

// Resolve relationships from the complete immutable tree, including label removal or ancestor visibility changes.
// A previous snapshot still names its former label after that control dies; provider creation retains its identity,
// never the Control pointer. Zero is the manual-layout fast path and requires no extra index or storage.
[[nodiscard]] const AccessibilityControlNavigationSnapshot* FindSnapshotFormLabel(const AccessibilitySnapshot& snapshot, uint64_t identity) noexcept
{
    if (! identity)
        return nullptr;
    const auto label = std::ranges::find_if(snapshot.controlNavigationRecords,
                                            [identity](const auto& record) noexcept { return record.controlIdentity == identity && record.controlVisible; });
    return label == snapshot.controlNavigationRecords.end() ? nullptr : &*label;
}

const AccessibilityControlNavigationSnapshot* ResolveSnapshotControlRecord(const AccessibilitySnapshot& snapshot,
                                                                           AccessibilityFragmentKind kind,
                                                                           const ControlPath& path) noexcept
{
    if (kind == AccessibilityFragmentKind::Control)
    {
        return FindControlNavigationRecord(snapshot, path);
    }
    if (kind == AccessibilityFragmentKind::Root && SnapshotHasCollapsedSemanticRoot(snapshot))
    {
        return FindControlNavigationRecord(snapshot, snapshot.semanticControlOrder.front());
    }
    return nullptr;
}

// What the window's root element answers when UI Automation asks whether it has the keyboard focus, as its provider's
// GetPropertyValue does: true only for a root that stands for its single semantic control while that control is focused.
// It is how UI Automation reports the gain of a window it asked for its focus before (EndWindowHostFocusGainTurn).
[[nodiscard]] bool RootElementHasKeyboardFocus(const AccessibilitySnapshot& snapshot) noexcept
{
    const AccessibilityControlNavigationSnapshot* const record = ResolveSnapshotControlRecord(snapshot, AccessibilityFragmentKind::Root, ControlPath{});
    return record && record->controlVisible && record->controlHasFocus;
}

std::optional<size_t> FindSemanticControlOrderIndex(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    // The order lists the records' paths, so a record's place in it is its ordinal.
    const std::optional<uint32_t> ordinal = FindControlRecordOrdinal(snapshot, path);
    return ordinal ? std::optional<size_t>(ordinal.value()) : std::nullopt;
}

bool SnapshotHasCollapsedSemanticRoot(const AccessibilitySnapshot& snapshot) noexcept
{
    return snapshot.hasCollapsedSemanticRoot;
}

bool SnapshotPathIsCollapsedSemanticRoot(const AccessibilitySnapshot& snapshot, const ControlPath& path) noexcept
{
    return SnapshotHasCollapsedSemanticRoot(snapshot) && AreControlPathsEqual(snapshot.semanticControlOrder.front(), path);
}

std::optional<size_t> FindU64ValueIndex(std::span<const uint64_t> values, uint64_t value) noexcept
{
    for (size_t index = 0u; index < values.size(); ++index)
    {
        if (values[index] == value)
        {
            return index;
        }
    }

    return std::nullopt;
}

bool SnapshotContainsGridRow(const AccessibilityControlNavigationSnapshot& record, uint64_t rowId) noexcept
{
    return FindU64ValueIndex(record.Grid().gridVisibleRowIds, rowId).has_value();
}

// A row whose cells the snapshot holds: a row on screen, or one materialized offscreen for GridPattern.GetItem. Its cells
// are its children however it was reached; only the rows on screen are the grid's children.
bool SnapshotGridRowHasCells(const AccessibilityControlNavigationSnapshot& record, uint64_t rowId) noexcept
{
    return SnapshotContainsGridRow(record, rowId) ||
           std::ranges::any_of(record.Grid().gridCells, [rowId](const AccessibilityGridCellStateSnapshotRecord& cell) noexcept { return cell.rowId == rowId; });
}

[[nodiscard]] const AccessibilityTabItemSnapshotRecord* FindSnapshotTabItemRecord(const AccessibilityControlNavigationSnapshot& record, uint64_t tabId) noexcept
{
    const auto item = std::ranges::find(record.Tabs().tabItems, tabId, &AccessibilityTabItemSnapshotRecord::tabId);
    return record.isTabControl && item != record.Tabs().tabItems.end() ? &*item : nullptr;
}

const AccessibilityGridRowSnapshotRecord* FindSnapshotGridRowRecord(const AccessibilityControlNavigationSnapshot& record, uint64_t rowId) noexcept
{
    if (! record.isGrid)
    {
        return nullptr;
    }

    for (const AccessibilityGridRowSnapshotRecord& row : record.Grid().gridRows)
    {
        if (row.rowId == rowId)
        {
            return &row;
        }
    }

    return nullptr;
}

void RemoveRequestedGridRow(WindowHostAccessibilityTarget& target, size_t requestIndex) noexcept
{
    if (requestIndex >= target.requestedGridRowCount)
    {
        return;
    }
    for (size_t index = requestIndex + 1u; index < target.requestedGridRowCount; ++index)
    {
        target.requestedGridRows[index - 1u] = target.requestedGridRows[index];
    }
    --target.requestedGridRowCount;
    target.requestedGridRows[target.requestedGridRowCount] = {};
}

void RememberRequestedGridRow(WindowHostAccessibilityTarget& target,
                              const ControlPath& path,
                              uint64_t controlIdentity,
                              const IGridModel* modelIdentity,
                              uint64_t modelAssignmentGeneration,
                              uint64_t rowId) noexcept
{
    // The requested row joins the grid's record at the next publication, which a successor would not re-read (W8.2).
    if (ControlHost* const owner = target.ResolveHost())
        if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*owner))
            marks->wholeOwed = true;
    size_t existingIndex = target.requestedGridRowCount;
    for (size_t index = 0u; index < target.requestedGridRowCount; ++index)
    {
        const RequestedGridRow& existing = target.requestedGridRows[index];
        if (existing.controlIdentity == controlIdentity && existing.modelIdentity == modelIdentity &&
            existing.modelAssignmentGeneration == modelAssignmentGeneration && existing.rowId == rowId && AreControlPathsEqual(existing.path, path))
        {
            existingIndex = index;
            break;
        }
    }

    if (existingIndex == 0u && existingIndex < target.requestedGridRowCount)
    {
        return;
    }
    if (existingIndex < target.requestedGridRowCount)
    {
        const RequestedGridRow promoted = target.requestedGridRows[existingIndex];
        for (size_t index = existingIndex; index > 0u; --index)
        {
            target.requestedGridRows[index] = target.requestedGridRows[index - 1u];
        }
        target.requestedGridRows[0u] = promoted;
        return;
    }

    const size_t lastIndex = std::min(target.requestedGridRowCount, kAccessibilityRequestedGridRowLimit - 1u);
    for (size_t index = lastIndex; index > 0u; --index)
    {
        target.requestedGridRows[index] = target.requestedGridRows[index - 1u];
    }
    target.requestedGridRows[0u] = RequestedGridRow{.path                      = path,
                                                    .controlIdentity           = controlIdentity,
                                                    .modelIdentity             = modelIdentity,
                                                    .modelAssignmentGeneration = modelAssignmentGeneration,
                                                    .rowId                     = rowId};
    target.requestedGridRowCount = std::min(target.requestedGridRowCount + 1u, kAccessibilityRequestedGridRowLimit);
}

bool AppendRequestedGridRows(ControlHost& host, WindowHostAccessibilityTarget& target, AccessibilitySnapshot& snapshot, const AccessibilitySnapshotBuild& build)
{
    if (target.ResolveHost() != &host)
    {
        return false;
    }
    const Control* const originalRoot             = host.GetRoot();
    const std::weak_ptr<int> originalRootLifetime = originalRoot ? GetControlLifetimeToken(*originalRoot) : std::weak_ptr<int>{};
    const auto rootStillCurrent                   = [&]() noexcept
    { return build.IsCurrent() && target.ResolveHost() == &host && host.GetRoot() == originalRoot && (! originalRoot || ! originalRootLifetime.expired()); };
    size_t requestIndex = 0u;
    while (requestIndex < target.requestedGridRowCount)
    {
        const RequestedGridRow request = target.requestedGridRows[requestIndex];
        auto& building                 = snapshot.controlNavigationRecords.Building();
        const auto recordIterator      = std::ranges::find_if(
            building, [&](const AccessibilityControlNavigationSnapshot& record) { return AreControlPathsEqual(record.path, request.path); });
        AccessibilityControlNavigationSnapshot* const record = recordIterator != building.end() ? &*recordIterator : nullptr;
        if (! record || ! record->isGrid || record->controlIdentity != request.controlIdentity || ! request.modelIdentity ||
            record->BuildingGrid().gridModelIdentity != request.modelIdentity ||
            record->BuildingGrid().gridModelAssignmentGeneration != request.modelAssignmentGeneration)
        {
            RemoveRequestedGridRow(target, requestIndex);
            continue;
        }

        // Model methods are application callbacks and can synchronously rebuild or detach the host. Re-resolve the grid,
        // its lifetime, and its model identity after every callback before touching either object again.
        std::optional<BorrowedControlModelGuard<Grid, IGridModel>> modelGuard;
        const auto resolveLiveGrid = [&]() noexcept -> Grid*
        {
            ControlHost* const currentHost = target.ResolveHost();
            if (currentHost != &host || ! build.IsCurrent() || (modelGuard && ! modelGuard->IsCurrent()))
            {
                return nullptr;
            }
            Control* const currentRoot = const_cast<Control*>(currentHost->GetRoot());
            Grid* const currentGrid    = currentRoot ? AccessibilityAs<Grid>(ResolveControlAtPath(currentRoot, request.path)) : nullptr;
            if (! currentGrid || currentGrid->GetModel() != request.modelIdentity ||
                currentGrid->GetModelAssignmentGeneration() != request.modelAssignmentGeneration)
            {
                return nullptr;
            }
            const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*currentGrid);
            const bool sameLifetime =
                ! record->controlLifetime.expired() && ! record->controlLifetime.owner_before(lifetime) && ! lifetime.owner_before(record->controlLifetime);
            return sameLifetime ? currentGrid : nullptr;
        };

        Grid* grid = resolveLiveGrid();
        if (! grid)
        {
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }
        const IGridModel* const model = request.modelIdentity;
        modelGuard.emplace(*grid, record->controlLifetime, model);
        const std::optional<size_t> rowIndex = model->FindRowByStableId(request.rowId);
        grid                                 = resolveLiveGrid();
        if (! grid)
        {
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }
        const size_t currentRowCount = model->GetRowCount();
        grid                         = resolveLiveGrid();
        if (! grid || currentRowCount != record->BuildingGrid().gridRowCount)
        {
            // The grid or its model changed while this snapshot was being built: abandon the whole build.
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }
        if (! rowIndex || rowIndex.value() >= currentRowCount)
        {
            // The row left the model after a client requested it. That stale request must not hold back the rest of the
            // window's publication: drop it and keep building.
            RemoveRequestedGridRow(target, requestIndex);
            continue;
        }

        const size_t existingCellCount = static_cast<size_t>(std::ranges::count_if(
            record->BuildingGrid().gridCells, [&](const AccessibilityGridCellStateSnapshotRecord& cell) { return cell.rowId == request.rowId; }));
        if (FindSnapshotGridRowRecord(*record, request.rowId) && existingCellCount == record->BuildingGrid().gridColumnCount)
        {
            ++requestIndex;
            continue;
        }
        std::erase_if(record->BuildingGrid().gridCells, [&](const AccessibilityGridCellStateSnapshotRecord& cell) { return cell.rowId == request.rowId; });
        std::erase_if(record->BuildingGrid().gridRows, [&](const AccessibilityGridRowSnapshotRecord& row) { return row.rowId == request.rowId; });

        const size_t currentColumnCount = model->GetColumnCount();
        grid                            = resolveLiveGrid();
        if (! grid || currentColumnCount != record->BuildingGrid().gridColumnCount)
        {
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }
        const uint64_t currentRowId = model->GetStableRowId(rowIndex.value());
        grid                        = resolveLiveGrid();
        if (! grid || currentRowId != request.rowId)
        {
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }

        // These rows are absent from the ordinary visible/selected snapshot. Avoid geometry helpers here: they may
        // query the model again and add no useful data to this bounded single-row request.
        AccessibilityGridRowSnapshotRecord rowRecord{.rowIndex = rowIndex.value(), .rowId = request.rowId};
        if (const IGridRowAvailability* const availability = EmbeddedAccessibilityAccess::GridRowAvailability(*grid))
        {
            // W10.3: a requested row the model reports Pending or Failed answers as one in view does; none of it is read.
            const ModelRowState rowState = availability->GetRowRun(rowIndex.value(), 1u).state;
            const bool pending           = rowState != ModelRowState::Ready;
            const bool failed            = rowState == ModelRowState::Failed;
            grid                         = resolveLiveGrid();
            if (! grid)
            {
                RemoveRequestedGridRow(target, requestIndex);
                return false;
            }
            if (pending)
            {
                record->BuildingGrid().gridCells.reserve(record->BuildingGrid().gridCells.size() + currentColumnCount);
                for (size_t columnIndex = 0u; columnIndex < currentColumnCount; ++columnIndex)
                    record->BuildingGrid().gridCells.push_back(MakePendingGridCellRecord(rowIndex.value(), request.rowId, columnIndex, failed));
                rowRecord.gridRowAccessibleName =
                    std::wstring(failed ? EmbeddedAccessibilityAccess::GridFailedStateText(*grid) : EmbeddedAccessibilityAccess::GridPendingStateText(*grid));
                rowRecord.gridRowPending = true;
                rowRecord.gridRowFailed  = failed;
                record->BuildingGrid().gridRows.push_back(std::move(rowRecord));
                ++requestIndex;
                continue;
            }
        }
        std::vector<AccessibilityGridCellStateSnapshotRecord> requestedCells;
        bool rowReadSucceeded = true;
        bool rowReadFailed    = false;
        try
        {
            requestedCells.reserve(currentColumnCount);
            for (size_t columnIndex = 0u; columnIndex < currentColumnCount; ++columnIndex)
            {
                const size_t rowCountBeforeRead = model->GetRowCount();
                grid                            = resolveLiveGrid();
                if (! grid || rowCountBeforeRead != record->BuildingGrid().gridRowCount || rowIndex.value() >= rowCountBeforeRead)
                {
                    rowReadSucceeded = false;
                    break;
                }
                const uint64_t rowIdBeforeRead = model->GetStableRowId(rowIndex.value());
                grid                           = resolveLiveGrid();
                if (! grid || rowIdBeforeRead != request.rowId)
                {
                    rowReadSucceeded = false;
                    break;
                }
                GridCellData cellData{};
                model->GetCellData(rowIndex.value(), columnIndex, cellData);
                grid = resolveLiveGrid();
                if (! grid)
                {
                    rowReadSucceeded = false;
                    break;
                }
                const size_t rowCountAfterRead = model->GetRowCount();
                grid                           = resolveLiveGrid();
                if (! grid || rowCountAfterRead != record->BuildingGrid().gridRowCount || rowIndex.value() >= rowCountAfterRead)
                {
                    rowReadSucceeded = false;
                    break;
                }
                const uint64_t rowIdAfterCellCallback = model->GetStableRowId(rowIndex.value());
                grid                                  = resolveLiveGrid();
                if (! grid || rowIdAfterCellCallback != request.rowId)
                {
                    rowReadSucceeded = false;
                    break;
                }
                std::wstring accessibleText = BuildGridCellAccessibleText(cellData);
                std::wstring helpText;
                if (! cellData.tooltipText.empty() && cellData.tooltipText != cellData.text && cellData.tooltipText != accessibleText)
                {
                    helpText = cellData.tooltipText;
                }
                requestedCells.push_back(AccessibilityGridCellStateSnapshotRecord{.rowIndex                   = rowIndex.value(),
                                                                                  .rowId                      = request.rowId,
                                                                                  .columnIndex                = columnIndex,
                                                                                  .gridCellControlTypeId      = GetGridCellControlTypeId(cellData),
                                                                                  .gridCellAccessibleText     = std::move(accessibleText),
                                                                                  .gridCellHelpText           = std::move(helpText),
                                                                                  .gridCellEnabled            = cellData.enabled,
                                                                                  .gridCellChecked            = cellData.checked,
                                                                                  .gridCellSupportsToggle     = GridCellSupportsTogglePattern(cellData),
                                                                                  .gridCellSupportsValue      = GridCellSupportsValuePattern(cellData),
                                                                                  .gridCellSupportsRangeValue = GridCellSupportsRangeValuePattern(cellData),
                                                                                  .gridCellRangeValue         = GetGridCellRangeValue(cellData)});
            }
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        if (rowReadFailed)
        {
            RemoveRequestedGridRow(target, requestIndex);
            if (! resolveLiveGrid())
                return false;
            continue;
        }
        if (! rowReadSucceeded)
        {
            RemoveRequestedGridRow(target, requestIndex);
            return false;
        }
        rowRecord.gridRowAccessibleName = ComposeGridRowAccessibleName(*record, requestedCells.size(), [&](size_t column) noexcept -> std::wstring_view {
            return column < requestedCells.size() ? std::wstring_view(requestedCells[column].gridCellAccessibleText) : std::wstring_view{};
        });
        record->BuildingGrid().gridCells.reserve(record->BuildingGrid().gridCells.size() + requestedCells.size());
        for (AccessibilityGridCellStateSnapshotRecord& cell : requestedCells)
        {
            record->BuildingGrid().gridCells.push_back(std::move(cell));
        }
        record->BuildingGrid().gridRows.push_back(std::move(rowRecord));
        ++requestIndex;
    }
    return rootStillCurrent();
}

std::optional<TreeAccessibilityItemView> FindSnapshotTreeItemRecordByVisibleIndex(const AccessibilityControlNavigationSnapshot& record,
                                                                                  size_t treeVisibleIndex) noexcept
{
    if (! record.isTree || treeVisibleIndex >= record.Tree().treeVisibleItemCount)
    {
        return std::nullopt;
    }
    if (record.Tree().preparedTreeRows)
    {
        const auto item = record.Tree().preparedTreeRows->GetItem(treeVisibleIndex);
        return item && item->visibleIndex == treeVisibleIndex ? item : std::nullopt;
    }
    const AccessibilityTreeItemSnapshotRecord& item = record.Tree().treeItems[treeVisibleIndex];
    return item.visibleIndex == treeVisibleIndex ? std::optional<TreeAccessibilityItemView>{{item.visibleIndex,
                                                                                             item.itemId,
                                                                                             item.text,
                                                                                             item.depth,
                                                                                             item.hasChildren,
                                                                                             item.expanded,
                                                                                             item.badgeText}}
                                                 : std::nullopt;
}

std::optional<TreeAccessibilityItemView> FindSnapshotTreeItemRecord(const AccessibilityControlNavigationSnapshot& record, uint64_t itemId) noexcept
{
    if (! record.isTree)
    {
        return std::nullopt;
    }
    if (record.Tree().preparedTreeRows)
    {
        const auto item = record.Tree().preparedTreeRows->FindItem(itemId);
        return item && item->itemId == itemId && item->visibleIndex < record.Tree().treeVisibleItemCount ? item : std::nullopt;
    }
    const auto item = std::ranges::find(record.Tree().treeItems, itemId, &AccessibilityTreeItemSnapshotRecord::itemId);
    return item != record.Tree().treeItems.end() ? FindSnapshotTreeItemRecordByVisibleIndex(record, item->visibleIndex) : std::nullopt;
}

// A header's place among the grid's headers, which follow the display order.
[[nodiscard]] std::optional<size_t> FindGridHeaderOrdinal(const AccessibilityControlNavigationSnapshot& record, size_t gridColumnIndex) noexcept
{
    const auto found = std::ranges::find(record.Grid().gridHeaders, gridColumnIndex, &AccessibilityGridHeaderSnapshotRecord::columnIndex);
    return found != record.Grid().gridHeaders.end() ? std::optional<size_t>{static_cast<size_t>(found - record.Grid().gridHeaders.begin())} : std::nullopt;
}

const AccessibilityGridHeaderSnapshotRecord* FindSnapshotGridHeaderRecord(const AccessibilityControlNavigationSnapshot& record, size_t gridColumnIndex) noexcept
{
    if (! record.isGrid)
    {
        return nullptr;
    }

    for (const AccessibilityGridHeaderSnapshotRecord& header : record.Grid().gridHeaders)
    {
        if (header.columnIndex == gridColumnIndex)
        {
            return &header;
        }
    }

    return nullptr;
}

bool SnapshotContainsTreeItem(const AccessibilityControlNavigationSnapshot& record, uint64_t itemId) noexcept
{
    return FindSnapshotTreeItemRecord(record, itemId).has_value();
}

bool SnapshotSupportsSelectionProvider(const AccessibilityControlNavigationSnapshot& record) noexcept
{
    return record.isTree || record.isGrid || record.isTabControl || static_cast<bool>(record.radioGroup);
}

// Focus is independent from membership in both single- and multiple-selection trees.
bool SnapshotTreeItemIsFocused(const AccessibilityControlNavigationSnapshot& record, uint64_t itemId) noexcept
{
    if (! record.Tree().focusedTreeVisibleIndex)
    {
        return false;
    }

    const auto focused = FindSnapshotTreeItemRecordByVisibleIndex(record, record.Tree().focusedTreeVisibleIndex.value());
    return focused && focused->itemId == itemId;
}

bool SnapshotTreeItemIsSelected(const AccessibilityControlNavigationSnapshot& record, uint64_t itemId) noexcept
{
    return FindU64ValueIndex(record.Tree().selectedTreeItemIds, itemId).has_value();
}

bool SnapshotGridRowIsSelected(const AccessibilityControlNavigationSnapshot& record, uint64_t rowId) noexcept
{
    return FindU64ValueIndex(record.Grid().selectedGridRowIds, rowId).has_value();
}

bool SnapshotSupportsGridSelectionItem(const AccessibilityControlNavigationSnapshot& record, uint64_t rowId) noexcept
{
    // GetSelection can return selected rows beyond the bounded visible/materialized row cache.
    return record.isGrid && (SnapshotContainsGridRow(record, rowId) || SnapshotGridRowIsSelected(record, rowId));
}

// Membership is stored independently of focus in both selector modes, in the snapshot's visible order.
[[nodiscard]] std::span<const uint64_t> SnapshotSelectedIds(const AccessibilityControlNavigationSnapshot& record) noexcept
{
    if (record.isGrid)
    {
        return record.Grid().selectedGridRowIds;
    }
    return record.Tree().selectedTreeItemIds;
}

// Membership in one side of a selection change: a scan of a few ids, or a binary search of a sorted copy of many, so that two
// large selections whose rows only moved are compared in O(n log n) with one allocation a side.
class SelectionIdLookup final
{
public:
    explicit SelectionIdLookup(std::span<const uint64_t> ids) : _ids(ids)
    {
        if (ids.size() > kScanLimit)
        {
            _sorted.assign(ids.begin(), ids.end());
            std::ranges::sort(_sorted);
        }
    }

    [[nodiscard]] bool Contains(uint64_t id) const noexcept
    {
        return _sorted.empty() ? std::ranges::find(_ids, id) != _ids.end() : std::ranges::binary_search(_sorted, id);
    }

private:
    static constexpr size_t kScanLimit = 16u;
    std::span<const uint64_t> _ids;
    std::vector<uint64_t> _sorted;
};

std::vector<SelectionChange> CollectSelectionChanges(const AccessibilitySnapshot& before, const AccessibilitySnapshot& after)
{
    std::vector<SelectionChange> changes;
    const bool sharedStructure = SharesAccessibilityStructure(before, after);
    for (size_t ordinal = 0u; ordinal < after.controlNavigationRecords.size(); ++ordinal)
    {
        // A record both generations share selects what it selected (W8.2).
        if (SkipsSharedAccessibilityRecord(before, after, sharedStructure, ordinal))
            continue;
        const AccessibilityControlNavigationSnapshot& record = after.controlNavigationRecords[ordinal];
        if (record.isTabControl)
        {
            // A tab control holds one selected tab: a new one is that tab being selected, which says the old one left.
            const AccessibilityControlNavigationSnapshot* const previous = FindControlNavigationRecord(before, record.path);
            if (! previous || ! previous->isTabControl || previous->controlIdentity != record.controlIdentity ||
                previous->Tabs().selectedTabId == record.Tabs().selectedTabId)
                continue;
            SelectionChange change;
            change.path            = record.path;
            change.controlIdentity = record.controlIdentity;
            change.itemKind        = AccessibilityFragmentKind::TabItem;
            if (record.Tabs().selectedTabId != 0u)
            {
                change.added.push_back(record.Tabs().selectedTabId);
                change.replaced = true;
            }
            if (previous->Tabs().selectedTabId != 0u)
            {
                if (FindSnapshotTabItemRecord(record, previous->Tabs().selectedTabId))
                    change.removed.push_back(previous->Tabs().selectedTabId);
                else if (record.Tabs().selectedTabId == 0u)
                    change.invalidated = true;
            }
            changes.push_back(std::move(change));
            continue;
        }
        if (! record.isTree && ! record.isGrid)
        {
            continue;
        }
        const AccessibilityControlNavigationSnapshot* const previous = FindControlNavigationRecord(before, record.path);
        if (! previous || previous->isTree != record.isTree || previous->isGrid != record.isGrid || previous->controlIdentity != record.controlIdentity)
        {
            continue;
        }
        const std::span<const uint64_t> was = SnapshotSelectedIds(*previous);
        const std::span<const uint64_t> now = SnapshotSelectedIds(record);
        if (std::ranges::equal(was, now))
        {
            continue;
        }

        SelectionChange change;
        change.path            = record.path;
        change.controlIdentity = record.controlIdentity;
        change.itemKind        = record.isGrid ? AccessibilityFragmentKind::GridRow : AccessibilityFragmentKind::TreeItem;
        if (now.size() == 1u)
        {
            const bool newlySelected = std::ranges::find(was, now.front()) == was.end();
            if (newlySelected)
                change.added.push_back(now.front());
            change.replaced = newlySelected;
            // Replacement suppresses removed-item automation events, but still reports the observable property change.
            for (const uint64_t id : was)
            {
                if (id == now.front())
                    continue;
                if (record.isGrid ? FindSnapshotGridRowRecord(record, id) != nullptr : SnapshotContainsTreeItem(record, id))
                {
                    if (change.removed.size() == kAccessibilityMaxSelectionEvents)
                    {
                        if (! newlySelected)
                            change.invalidated = true;
                        break; // The selected event itself reports a larger replacement; bound supplementary property events.
                    }
                    change.removed.push_back(id);
                }
                else if (! newlySelected)
                    change.invalidated = true;
            }
            if (! newlySelected && change.removed.size() > kAccessibilityMaxSelectionEvents)
            {
                change.removed.clear();
                change.invalidated = true;
            }
            changes.push_back(std::move(change));
            continue;
        }
        const auto tooMany = [&]() noexcept { return change.added.size() + change.removed.size() > kAccessibilityMaxSelectionEvents; };
        // An id has one place in a selection, so the ids added and removed are at least as many as the two sizes differ by: a
        // change too large to name (selecting everything) is known before an id is compared.
        if ((std::max)(was.size(), now.size()) - (std::min)(was.size(), now.size()) > kAccessibilityMaxSelectionEvents)
        {
            change.invalidated = true;
            changes.push_back(std::move(change));
            continue;
        }

        // A gesture adds or removes a few ids and the others keep their places: only the ids between the longest common start
        // and the longest common end of the two can have joined or left.
        size_t start = 0u;
        while (start < was.size() && start < now.size() && was[start] == now[start])
        {
            ++start;
        }
        size_t end = 0u;
        while (start + end < was.size() && start + end < now.size() && was[was.size() - 1u - end] == now[now.size() - 1u - end])
        {
            ++end;
        }
        const std::span<const uint64_t> left   = was.subspan(start, was.size() - start - end);
        const std::span<const uint64_t> joined = now.subspan(start, now.size() - start - end);
        const SelectionIdLookup wasSelected(left);
        const SelectionIdLookup isSelected(joined);
        for (size_t index = 0u; index < joined.size() && ! tooMany(); ++index)
        {
            if (! wasSelected.Contains(joined[index]))
            {
                change.added.push_back(joined[index]);
            }
        }
        change.replaced = now.size() == 1u && change.added.size() == 1u;
        // An item that left the selection is named by its element, which `after` must hold for a client to read it: a tree holds
        // its visible items, a grid the rows on screen (and the selected ones). One it does not hold cannot be named: a tree's
        // item that left the rows (removed, or hidden by a collapsed ancestor), or a grid's row that is out of view or gone. Of
        // a selection that became one new item, the new item's event says that the others left it, so such an item needs no
        // event of its own there.
        for (size_t index = 0u; index < left.size() && ! tooMany() && ! change.invalidated; ++index)
        {
            const uint64_t id = left[index];
            if (isSelected.Contains(id))
            {
                continue;
            }
            if (record.isGrid ? FindSnapshotGridRowRecord(record, id) != nullptr : SnapshotContainsTreeItem(record, id))
            {
                change.removed.push_back(id);
            }
            else if (! change.replaced)
            {
                change.invalidated = true; // There is nothing to say about it but that the selection changed.
            }
        }
        if (change.added.empty() && change.removed.empty() && ! change.invalidated)
        {
            continue; // The same items in another order: the model moved rows.
        }

        if (tooMany())
        {
            change.invalidated = true;
        }
        changes.push_back(std::move(change));
    }
    return changes;
}

std::optional<AccessibilityGridCellSnapshotRecord> FindSnapshotGridCellRecord(const AccessibilitySnapshot& snapshot,
                                                                              const ControlPath& path,
                                                                              uint64_t rowId,
                                                                              size_t columnIndex) noexcept
{
    const AccessibilityControlNavigationSnapshot* record = FindControlNavigationRecord(snapshot, path);
    if (! record || ! record->isGrid || columnIndex >= record->Grid().gridColumnCount)
    {
        return std::nullopt;
    }

    const auto it = std::ranges::find_if(record->Grid().gridCells, [&](const AccessibilityGridCellStateSnapshotRecord& cell) noexcept {
        return cell.rowId == rowId && cell.columnIndex == columnIndex;
    });
    if (it == record->Grid().gridCells.end())
    {
        return std::nullopt;
    }

    return AccessibilityGridCellSnapshotRecord{.controlRecord = record, .cellRecord = &*it, .rowIndex = it->rowIndex, .columnIndex = it->columnIndex};
}

bool SnapshotGridCellSupportsTogglePattern(const AccessibilityGridCellSnapshotRecord& cell) noexcept
{
    return cell.cellRecord && cell.cellRecord->gridCellSupportsToggle;
}

bool SnapshotGridCellSupportsValuePattern(const AccessibilityGridCellSnapshotRecord& cell) noexcept
{
    return cell.cellRecord && cell.cellRecord->gridCellSupportsValue;
}

bool SnapshotGridCellSupportsRangeValuePattern(const AccessibilityGridCellSnapshotRecord& cell) noexcept
{
    return cell.cellRecord && cell.cellRecord->gridCellSupportsRangeValue;
}

enum class AccessibilityPatternKind
{
    Invoke,
    Toggle,
    Value,
    Text,
    Text2,
    TextEdit,
    RangeValue,
    Selection,
    Grid,
    Table,
    SelectionItem,
    ExpandCollapse,
    GridItem,
    TableItem,
    ScrollItem,
};

struct AccessibilityPatternQueryResult
{
    void* queryInterface      = nullptr;
    IUnknown* patternProvider = nullptr;
};

std::optional<AccessibilityPatternKind> PatternKindFromInterfaceId(REFIID riid) noexcept
{
    if (riid == __uuidof(IInvokeProvider))
    {
        return AccessibilityPatternKind::Invoke;
    }
    if (riid == __uuidof(IToggleProvider))
    {
        return AccessibilityPatternKind::Toggle;
    }
    if (riid == __uuidof(IValueProvider))
    {
        return AccessibilityPatternKind::Value;
    }
    if (riid == __uuidof(ITextProvider))
    {
        return AccessibilityPatternKind::Text;
    }
    if (riid == __uuidof(ITextEditProvider))
    {
        return AccessibilityPatternKind::TextEdit;
    }
    if (riid == __uuidof(ITextProvider2))
        return AccessibilityPatternKind::Text2;
    if (riid == __uuidof(IRangeValueProvider))
    {
        return AccessibilityPatternKind::RangeValue;
    }
    if (riid == __uuidof(ISelectionProvider))
    {
        return AccessibilityPatternKind::Selection;
    }
    if (riid == __uuidof(IGridProvider))
    {
        return AccessibilityPatternKind::Grid;
    }
    if (riid == __uuidof(ITableProvider))
    {
        return AccessibilityPatternKind::Table;
    }
    if (riid == __uuidof(ISelectionItemProvider))
    {
        return AccessibilityPatternKind::SelectionItem;
    }
    if (riid == __uuidof(IExpandCollapseProvider))
    {
        return AccessibilityPatternKind::ExpandCollapse;
    }
    if (riid == __uuidof(IGridItemProvider))
    {
        return AccessibilityPatternKind::GridItem;
    }
    if (riid == __uuidof(ITableItemProvider))
    {
        return AccessibilityPatternKind::TableItem;
    }
    if (riid == __uuidof(IScrollItemProvider))
    {
        return AccessibilityPatternKind::ScrollItem;
    }
    return std::nullopt;
}

std::optional<AccessibilityPatternKind> PatternKindFromPatternId(PATTERNID patternId) noexcept
{
    switch (patternId)
    {
        case UIA_InvokePatternId: return AccessibilityPatternKind::Invoke;
        case UIA_TogglePatternId: return AccessibilityPatternKind::Toggle;
        case UIA_ValuePatternId: return AccessibilityPatternKind::Value;
        case UIA_TextPatternId: return AccessibilityPatternKind::Text;
        case UIA_TextPattern2Id: return AccessibilityPatternKind::Text2;
        case UIA_TextEditPatternId: return AccessibilityPatternKind::TextEdit;
        case UIA_RangeValuePatternId: return AccessibilityPatternKind::RangeValue;
        case UIA_SelectionPatternId: return AccessibilityPatternKind::Selection;
        case UIA_GridPatternId: return AccessibilityPatternKind::Grid;
        case UIA_TablePatternId: return AccessibilityPatternKind::Table;
        case UIA_SelectionItemPatternId: return AccessibilityPatternKind::SelectionItem;
        case UIA_ExpandCollapsePatternId: return AccessibilityPatternKind::ExpandCollapse;
        case UIA_GridItemPatternId: return AccessibilityPatternKind::GridItem;
        case UIA_TableItemPatternId: return AccessibilityPatternKind::TableItem;
        case UIA_ScrollItemPatternId: return AccessibilityPatternKind::ScrollItem;
        default: return std::nullopt;
    }
}

AccessibilityNavigationTarget MakeControlNavigationTarget(const ControlPath& path) noexcept
{
    AccessibilityNavigationTarget target{};
    target.kind = AccessibilityFragmentKind::Control;
    target.path = path;
    return target;
}

AccessibilityNavigationTarget MakeNavigationTarget(
    AccessibilityFragmentKind kind, const ControlPath& path, uint64_t treeItemId = 0u, uint64_t gridRowId = 0u, size_t gridColumnIndex = 0u) noexcept
{
    AccessibilityNavigationTarget target{};
    target.kind            = kind;
    target.path            = path;
    target.treeItemId      = treeItemId;
    target.gridRowId       = gridRowId;
    target.gridColumnIndex = gridColumnIndex;
    return target;
}

// The first and the last of the fragments a control exposes of its own, which are the children of its element: a tree's items, a
// grid's headers and then its rows, a text field's reveal button. A control with none has no children of its own.
std::optional<AccessibilityNavigationTarget> FirstControlFragmentTarget(const AccessibilityControlNavigationSnapshot& controlRecord) noexcept
{
    if (controlRecord.radioGroup && ! controlRecord.radioGroup->childPaths.empty())
        return MakeControlNavigationTarget(controlRecord.radioGroup->childPaths.front());
    if (! controlRecord.Tabs().tabItems.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::TabItem, controlRecord.path, 0u, controlRecord.Tabs().tabItems.front().tabId);
    }
    if (controlRecord.Tree().treeVisibleItemCount != 0u)
    {
        const auto item = FindSnapshotTreeItemRecordByVisibleIndex(controlRecord, 0u);
        return item ? std::optional<AccessibilityNavigationTarget>{MakeNavigationTarget(AccessibilityFragmentKind::TreeItem, controlRecord.path, item->itemId)}
                    : std::nullopt;
    }
    if (! controlRecord.Grid().gridHeaders.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::GridHeader, controlRecord.path, 0u, 0u, controlRecord.Grid().gridHeaders.front().columnIndex);
    }
    if (! controlRecord.Grid().gridVisibleRowIds.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, controlRecord.path, 0u, controlRecord.Grid().gridVisibleRowIds.front());
    }
    if (controlRecord.hasPasswordRevealButton)
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::TextFieldPasswordRevealButton, controlRecord.path);
    }
    return std::nullopt;
}

std::optional<AccessibilityNavigationTarget> LastControlFragmentTarget(const AccessibilityControlNavigationSnapshot& controlRecord) noexcept
{
    if (controlRecord.radioGroup && ! controlRecord.radioGroup->childPaths.empty())
        return MakeControlNavigationTarget(controlRecord.radioGroup->childPaths.back());
    if (! controlRecord.Tabs().tabItems.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::TabItem, controlRecord.path, 0u, controlRecord.Tabs().tabItems.back().tabId);
    }
    if (controlRecord.Tree().treeVisibleItemCount != 0u)
    {
        const auto item = FindSnapshotTreeItemRecordByVisibleIndex(controlRecord, controlRecord.Tree().treeVisibleItemCount - 1u);
        return item ? std::optional<AccessibilityNavigationTarget>{MakeNavigationTarget(AccessibilityFragmentKind::TreeItem, controlRecord.path, item->itemId)}
                    : std::nullopt;
    }
    if (! controlRecord.Grid().gridVisibleRowIds.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, controlRecord.path, 0u, controlRecord.Grid().gridVisibleRowIds.back());
    }
    if (! controlRecord.Grid().gridHeaders.empty())
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::GridHeader, controlRecord.path, 0u, 0u, controlRecord.Grid().gridHeaders.back().columnIndex);
    }
    if (controlRecord.hasPasswordRevealButton)
    {
        return MakeNavigationTarget(AccessibilityFragmentKind::TextFieldPasswordRevealButton, controlRecord.path);
    }
    return std::nullopt;
}

std::optional<AccessibilityNavigationTarget> ResolveSnapshotNavigationTarget(const AccessibilitySnapshot& snapshot,
                                                                             AccessibilityFragmentKind kind,
                                                                             const ControlPath& path,
                                                                             uint64_t treeItemId,
                                                                             uint64_t gridRowId,
                                                                             size_t gridColumnIndex,
                                                                             NavigateDirection direction) noexcept
{
    const AccessibilityControlNavigationSnapshot* controlRecord = FindControlNavigationRecord(snapshot, path);
    const auto findRadioChild                                   = [](const RadioGroupSnapshot& group, const ControlPath& candidate) noexcept
    {
        const auto index = candidate.indices[candidate.depth - 1u];
        return std::lower_bound(group.childPaths.begin(), group.childPaths.end(), index, [](const ControlPath& child, uint16_t value) {
            return child.indices[child.depth - 1u] < value;
        });
    };
    const auto radioParent = [&](const ControlPath& candidate) noexcept -> const AccessibilityControlNavigationSnapshot*
    {
        if (candidate.depth == 0u)
            return nullptr;
        auto parent = candidate;
        --parent.depth;
        const auto* group = FindControlNavigationRecord(snapshot, parent);
        if (! group || ! static_cast<bool>(group->radioGroup))
            return nullptr;
        const auto found = findRadioChild(*group->radioGroup, candidate);
        return found != group->radioGroup->childPaths.end() && AreControlPathsEqual(*found, candidate) ? group : nullptr;
    };
    const auto treeItem = kind == AccessibilityFragmentKind::TreeItem && controlRecord ? FindSnapshotTreeItemRecord(*controlRecord, treeItemId) : std::nullopt;
    switch (direction)
    {
        case NavigateDirection_FirstChild:
            if (kind == AccessibilityFragmentKind::Root)
            {
                if (SnapshotHasCollapsedSemanticRoot(snapshot))
                {
                    if (snapshot.semanticControlOrder.size() > 1u)
                    {
                        return MakeControlNavigationTarget(snapshot.semanticControlOrder[1u]);
                    }
                    // The root stands for its only control, whose own fragments (a tree's items, a grid's headers and rows, a
                    // field's reveal button) are therefore the root's children. A control that has other semantic controls below
                    // it (a status root) is a panel, which has no fragments of its own, so the two never both apply.
                    const AccessibilityControlNavigationSnapshot* const collapsed = ResolveSnapshotControlRecord(snapshot, kind, path);
                    return collapsed ? FirstControlFragmentTarget(*collapsed) : std::nullopt;
                }
                if (! snapshot.semanticControlOrder.empty())
                {
                    return MakeControlNavigationTarget(snapshot.semanticControlOrder.front());
                }
                return std::nullopt;
            }
            if (kind == AccessibilityFragmentKind::Control && controlRecord)
            {
                return FirstControlFragmentTarget(*controlRecord);
            }
            if (kind == AccessibilityFragmentKind::GridRow && controlRecord && SnapshotGridRowHasCells(*controlRecord, gridRowId) &&
                controlRecord->Grid().gridColumnCount > 0u)
            {
                return MakeNavigationTarget(
                    AccessibilityFragmentKind::GridCell, path, 0u, gridRowId, GridColumnAtDisplayIndex(*controlRecord, 0u).value_or(0u));
            }
            return std::nullopt;
        case NavigateDirection_LastChild:
            if (kind == AccessibilityFragmentKind::Root)
            {
                if (SnapshotHasCollapsedSemanticRoot(snapshot))
                {
                    const AccessibilityControlNavigationSnapshot* const collapsed = ResolveSnapshotControlRecord(snapshot, kind, path);
                    if (collapsed && collapsed->radioGroup)
                        return LastControlFragmentTarget(*collapsed);
                    if (snapshot.semanticControlOrder.size() > 1u)
                    {
                        for (size_t index = snapshot.semanticControlOrder.size(); index-- > 1u;)
                            if (! radioParent(snapshot.semanticControlOrder[index]))
                                return MakeControlNavigationTarget(snapshot.semanticControlOrder[index]);
                        return std::nullopt;
                    }
                    return collapsed ? LastControlFragmentTarget(*collapsed) : std::nullopt;
                }
                if (! snapshot.semanticControlOrder.empty())
                {
                    for (size_t index = snapshot.semanticControlOrder.size(); index-- > 0u;)
                        if (! radioParent(snapshot.semanticControlOrder[index]))
                            return MakeControlNavigationTarget(snapshot.semanticControlOrder[index]);
                    return std::nullopt;
                }
                return std::nullopt;
            }
            if (kind == AccessibilityFragmentKind::Control && controlRecord)
            {
                return LastControlFragmentTarget(*controlRecord);
            }
            if (kind == AccessibilityFragmentKind::GridRow && controlRecord && SnapshotGridRowHasCells(*controlRecord, gridRowId) &&
                controlRecord->Grid().gridColumnCount > 0u)
            {
                const size_t lastDisplayIndex = controlRecord->Grid().gridColumnCount - 1u;
                return MakeNavigationTarget(AccessibilityFragmentKind::GridCell,
                                            path,
                                            0u,
                                            gridRowId,
                                            GridColumnAtDisplayIndex(*controlRecord, lastDisplayIndex).value_or(lastDisplayIndex));
            }
            return std::nullopt;
        case NavigateDirection_Parent:
            if (kind == AccessibilityFragmentKind::Control)
            {
                if (SnapshotPathIsCollapsedSemanticRoot(snapshot, path))
                {
                    return std::nullopt;
                }
                if (const auto* group = radioParent(path))
                    return MakeControlNavigationTarget(group->path);
                return MakeNavigationTarget(AccessibilityFragmentKind::Root, ControlPath{});
            }
            if (kind == AccessibilityFragmentKind::GridCell)
            {
                return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, path, 0u, gridRowId);
            }
            if (kind == AccessibilityFragmentKind::TreeItem || kind == AccessibilityFragmentKind::GridHeader || kind == AccessibilityFragmentKind::GridRow ||
                kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton || kind == AccessibilityFragmentKind::TabItem)
            {
                return MakeControlNavigationTarget(path);
            }
            return std::nullopt;
        case NavigateDirection_NextSibling:
            if (kind == AccessibilityFragmentKind::Control)
            {
                if (SnapshotPathIsCollapsedSemanticRoot(snapshot, path))
                {
                    return std::nullopt;
                }
                const std::optional<size_t> ordinal = FindSemanticControlOrderIndex(snapshot, path);
                const auto* group                   = radioParent(path);
                if (group)
                {
                    const auto found = findRadioChild(*group->radioGroup, path);
                    if (found != group->radioGroup->childPaths.end() && std::next(found) != group->radioGroup->childPaths.end())
                        return MakeControlNavigationTarget(*std::next(found));
                }
                else if (ordinal)
                    for (size_t index = ordinal.value() + 1u; index < snapshot.semanticControlOrder.size(); ++index)
                        if (! radioParent(snapshot.semanticControlOrder[index]))
                            return MakeControlNavigationTarget(snapshot.semanticControlOrder[index]);
            }
            else if (treeItem && (treeItem->visibleIndex + 1u) < controlRecord->Tree().treeVisibleItemCount)
            {
                const auto next = FindSnapshotTreeItemRecordByVisibleIndex(*controlRecord, treeItem->visibleIndex + 1u);
                return next ? std::optional<AccessibilityNavigationTarget>{MakeNavigationTarget(AccessibilityFragmentKind::TreeItem, path, next->itemId)}
                            : std::nullopt;
            }
            else if (kind == AccessibilityFragmentKind::GridHeader && controlRecord)
            {
                const std::optional<size_t> ordinal = FindGridHeaderOrdinal(*controlRecord, gridColumnIndex);
                if (ordinal && (ordinal.value() + 1u) < controlRecord->Grid().gridHeaders.size())
                {
                    return MakeNavigationTarget(
                        AccessibilityFragmentKind::GridHeader, path, 0u, 0u, controlRecord->Grid().gridHeaders[ordinal.value() + 1u].columnIndex);
                }
                if (ordinal && ! controlRecord->Grid().gridVisibleRowIds.empty())
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, path, 0u, controlRecord->Grid().gridVisibleRowIds.front());
                }
            }
            else if (kind == AccessibilityFragmentKind::TabItem && controlRecord)
            {
                const auto& items = controlRecord->Tabs().tabItems;
                const auto item   = std::ranges::find(items, gridRowId, &AccessibilityTabItemSnapshotRecord::tabId);
                if (item != items.end() && std::next(item) != items.end())
                    return MakeNavigationTarget(AccessibilityFragmentKind::TabItem, path, 0u, std::next(item)->tabId);
            }
            else if (kind == AccessibilityFragmentKind::GridRow && controlRecord)
            {
                const std::optional<size_t> ordinal = FindU64ValueIndex(controlRecord->Grid().gridVisibleRowIds, gridRowId);
                if (ordinal && (ordinal.value() + 1u) < controlRecord->Grid().gridVisibleRowIds.size())
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, path, 0u, controlRecord->Grid().gridVisibleRowIds[ordinal.value() + 1u]);
                }
            }
            else if (kind == AccessibilityFragmentKind::GridCell && controlRecord && SnapshotGridRowHasCells(*controlRecord, gridRowId))
            {
                const std::optional<size_t> displayIndex = GridDisplayIndexOfColumn(*controlRecord, gridColumnIndex);
                const std::optional<size_t> next         = displayIndex ? GridColumnAtDisplayIndex(*controlRecord, displayIndex.value() + 1u) : std::nullopt;
                if (next)
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridCell, path, 0u, gridRowId, next.value());
                }
            }
            return std::nullopt;
        case NavigateDirection_PreviousSibling:
            if (kind == AccessibilityFragmentKind::Control)
            {
                if (SnapshotPathIsCollapsedSemanticRoot(snapshot, path))
                {
                    return std::nullopt;
                }
                const std::optional<size_t> ordinal = FindSemanticControlOrderIndex(snapshot, path);
                const size_t firstSiblingOrdinal    = SnapshotHasCollapsedSemanticRoot(snapshot) ? 1u : 0u;
                const auto* group                   = radioParent(path);
                if (group)
                {
                    const auto found = findRadioChild(*group->radioGroup, path);
                    if (found != group->radioGroup->childPaths.end() && found != group->radioGroup->childPaths.begin())
                        return MakeControlNavigationTarget(*std::prev(found));
                }
                else if (ordinal)
                    for (size_t index = ordinal.value(); index-- > firstSiblingOrdinal;)
                        if (! radioParent(snapshot.semanticControlOrder[index]))
                            return MakeControlNavigationTarget(snapshot.semanticControlOrder[index]);
            }
            else if (treeItem && treeItem->visibleIndex > 0u)
            {
                const auto previous = FindSnapshotTreeItemRecordByVisibleIndex(*controlRecord, treeItem->visibleIndex - 1u);
                return previous
                           ? std::optional<AccessibilityNavigationTarget>{MakeNavigationTarget(AccessibilityFragmentKind::TreeItem, path, previous->itemId)}
                           : std::nullopt;
            }
            else if (kind == AccessibilityFragmentKind::GridHeader && controlRecord)
            {
                const std::optional<size_t> ordinal = FindGridHeaderOrdinal(*controlRecord, gridColumnIndex);
                if (ordinal && ordinal.value() > 0u)
                {
                    return MakeNavigationTarget(
                        AccessibilityFragmentKind::GridHeader, path, 0u, 0u, controlRecord->Grid().gridHeaders[ordinal.value() - 1u].columnIndex);
                }
            }
            else if (kind == AccessibilityFragmentKind::TabItem && controlRecord)
            {
                const auto& items = controlRecord->Tabs().tabItems;
                const auto item   = std::ranges::find(items, gridRowId, &AccessibilityTabItemSnapshotRecord::tabId);
                if (item != items.end() && item != items.begin())
                    return MakeNavigationTarget(AccessibilityFragmentKind::TabItem, path, 0u, std::prev(item)->tabId);
            }
            else if (kind == AccessibilityFragmentKind::GridRow && controlRecord)
            {
                const std::optional<size_t> ordinal = FindU64ValueIndex(controlRecord->Grid().gridVisibleRowIds, gridRowId);
                if (ordinal && ordinal.value() > 0u)
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridRow, path, 0u, controlRecord->Grid().gridVisibleRowIds[ordinal.value() - 1u]);
                }
                if (ordinal && ! controlRecord->Grid().gridHeaders.empty())
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridHeader, path, 0u, 0u, controlRecord->Grid().gridHeaders.back().columnIndex);
                }
            }
            else if (kind == AccessibilityFragmentKind::GridCell && controlRecord && SnapshotGridRowHasCells(*controlRecord, gridRowId))
            {
                const std::optional<size_t> displayIndex = GridDisplayIndexOfColumn(*controlRecord, gridColumnIndex);
                const std::optional<size_t> previous =
                    displayIndex && displayIndex.value() > 0u ? GridColumnAtDisplayIndex(*controlRecord, displayIndex.value() - 1u) : std::nullopt;
                if (previous)
                {
                    return MakeNavigationTarget(AccessibilityFragmentKind::GridCell, path, 0u, gridRowId, previous.value());
                }
            }
            return std::nullopt;
        default: return std::nullopt;
    }
}

[[nodiscard]] std::wstring_view FindAssociatedLabelText(const Control* root, const Control* target, uint32_t depth = 0u) noexcept
{
    if (! root || ! target || depth >= kAccessibilityMaxDepth)
    {
        return {};
    }

    if (const auto* label = AccessibilityAs<Label>(root))
    {
        if (label->GetMnemonicTarget() == target)
        {
            return label->GetText();
        }
    }

    for (size_t index = 0u; index < root->GetLogicalChildCount(); ++index)
    {
        const Control* child = root->GetLogicalChild(index);
        if (! child)
        {
            continue;
        }
        if (const std::wstring_view text = FindAssociatedLabelText(child, target, depth + 1u); ! text.empty())
        {
            return text;
        }
    }

    return {};
}

// A control's label text: from the build's label index (W8.3), or, on the legacy test path or with no index, by the tree walk
// the index replaced, counted.
// A whole build's index is completed with its deferred subtrees' labels at its first lookup; a successor whose shared index is
// incomplete notes that its publication must be whole.
[[nodiscard]] std::wstring_view FindLabelText(const AccessibilitySnapshotBuild& build, const Control* root, const Control* target)
{
    if (! build.labels || AccessibilityLegacyRecordReads())
    {
        ++Detail::Work().accessibility.labelLookupWalks;
        return FindAssociatedLabelText(root, target);
    }
    if (AccessibilityLabelIndexBuild* const index = build.labelIndex; index && ! index->complete)
    {
        if (! index->building)
        {
            index->incompleteMet = true;
            return {};
        }
        CompleteAccessibilityLabelIndex(*index);
    }
    return FindIndexedLabelText(*build.labels, target);
}

[[nodiscard]] std::wstring_view GetControlAccessibleName(const AccessibilitySnapshotBuild& build, const Control* root, const Control* control)
{
    if (! control)
    {
        return {};
    }

    if (const std::wstring_view explicitName = control->GetAccessibleName(); ! explicitName.empty())
    {
        return explicitName;
    }

    if (const auto* group = AccessibilityAs<RadioButtons>(control))
    {
        if (const auto header = ControlModelQueryAccess::RadioGroupHeader(*group); ! header.empty())
            return header;
    }
    if (const auto* expander = AccessibilityAs<Expander>(control))
        return expander->GetTitle();
    if (const auto* toggle = AccessibilityAs<Toggle>(control))
    {
        if (const std::wstring_view labelText = FindLabelText(build, root, toggle); ! labelText.empty())
        {
            return labelText;
        }
        return toggle->GetDisplayedText();
    }
    if (const auto* button = AccessibilityAs<Button>(control))
    {
        return button->GetText();
    }
    if (const auto* label = AccessibilityAs<Label>(control))
    {
        return label->GetText();
    }
    // A TextField or ComboBox is named by its label or stays unnamed: its content is its Value and Text, never its Name.
    if (const auto* slider = AccessibilityAs<Slider>(control))
    {
        if (const std::wstring_view labelText = FindLabelText(build, root, slider); ! labelText.empty())
        {
            return labelText;
        }
    }

    return FindLabelText(build, root, control);
}

[[nodiscard]] std::wstring_view GetControlAccessibleValue(const Control* control) noexcept
{
    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        if (textField->IsMasked())
        {
            return {};
        }
        return textField->GetText();
    }
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
    {
        return comboBox->GetDisplayedText();
    }
    return {};
}

[[nodiscard]] bool SupportsTextPattern(const Control* control) noexcept
{
    if (AccessibilityAs<RichTextEditor>(control))
        return true;
    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        return ! textField->IsMasked();
    }
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
    {
        return comboBox->IsEditable();
    }
    return false;
}

[[nodiscard]] std::wstring GetControlAccessibleTextRangeText(const Control* control)
{
    // ACP, TextPattern and application selections share source UTF-16 offsets.
    // The control maps them to its prepared rich projection for geometry.
    if (const auto* editor = AccessibilityAs<RichTextEditor>(control))
        return editor->GetText();
    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        if (textField->IsMasked())
        {
            return {};
        }
        return std::wstring(textField->GetText());
    }
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
    {
        if (! comboBox->IsEditable())
        {
            return {};
        }
        return std::wstring(comboBox->GetText());
    }
    return {};
}

[[nodiscard]] D2D1_RECT_F ResolveTextPatternViewportRect(const Control* control) noexcept
{
    if (! control)
    {
        return D2D1::RectF();
    }
    if (const std::optional<D2D1_RECT_F> viewport = control->TryGetTextInputViewportRect(); viewport.has_value())
    {
        return viewport.value();
    }
    return control->GetHitBounds();
}

[[nodiscard]] bool IsSimpleTextRangeCaretGeometrySupported(const Control& control, std::wstring_view text) noexcept
{
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(control.GetFlowDirection());
    return ! ShouldEmitSingleLineBiDiTextMetric(text, readingDirection);
}

[[nodiscard]] bool TextRangeContainsLineBreak(std::wstring_view text, const TextRangeSpan& range) noexcept
{
    const size_t start = (std::min)(range.start, text.size());
    const size_t end   = (std::min)(range.end, text.size());
    return text.substr(start, end - start).find_first_of(L"\r\n") != std::wstring_view::npos;
}

[[nodiscard]] size_t FindNextLineBreak(std::wstring_view text, size_t start, size_t end) noexcept
{
    const size_t clampedStart = (std::min)(start, text.size());
    const size_t clampedEnd   = (std::min)(end, text.size());
    const size_t breakIndex   = text.substr(clampedStart, clampedEnd - clampedStart).find_first_of(L"\r\n");
    return breakIndex == std::wstring_view::npos ? clampedEnd : clampedStart + breakIndex;
}

[[nodiscard]] size_t AdvancePastLineBreak(std::wstring_view text, size_t index, size_t end) noexcept
{
    const size_t clampedIndex = (std::min)(index, text.size());
    const size_t clampedEnd   = (std::min)(end, text.size());
    if (clampedIndex >= clampedEnd)
    {
        return clampedIndex;
    }
    if (text[clampedIndex] == L'\r' && clampedIndex + 1u < clampedEnd && text[clampedIndex + 1u] == L'\n')
    {
        return clampedIndex + 2u;
    }
    return clampedIndex + 1u;
}

[[nodiscard]] bool CaretRectsShareVisualLine(const D2D1_RECT_F& first, const D2D1_RECT_F& second) noexcept
{
    constexpr float kLineToleranceDip = 1.0f;
    return std::fabs(first.top - second.top) <= kLineToleranceDip && std::fabs(first.bottom - second.bottom) <= kLineToleranceDip;
}

[[nodiscard]] D2D1_RECT_F ClipRectToBounds(D2D1_RECT_F rect, const D2D1_RECT_F& bounds) noexcept
{
    rect.left   = std::clamp(rect.left, bounds.left, bounds.right);
    rect.right  = std::clamp(rect.right, rect.left, bounds.right);
    rect.top    = std::clamp(rect.top, bounds.top, bounds.bottom);
    rect.bottom = std::clamp(rect.bottom, rect.top, bounds.bottom);
    if (rect.right <= rect.left)
    {
        rect.right = (std::min)(bounds.right, rect.left + 1.0f);
    }
    if (rect.bottom <= rect.top)
    {
        rect.bottom = (std::min)(bounds.bottom, rect.top + 1.0f);
    }
    return rect;
}

[[nodiscard]] std::optional<D2D1_RECT_F> TryResolveSimpleTextRangeCaretRect(const ControlHost& host,
                                                                            const Control& control,
                                                                            std::wstring_view text,
                                                                            const TextRangeSpan& range) noexcept
{
    if (range.start == range.end || ! IsSimpleTextRangeCaretGeometrySupported(control, text) || TextRangeContainsLineBreak(text, range))
    {
        return std::nullopt;
    }

    const std::optional<D2D1_RECT_F> startRect = control.TryGetTextInputCaretRect(host, range.start);
    const std::optional<D2D1_RECT_F> endRect   = control.TryGetTextInputCaretRect(host, range.end);
    if (! startRect.has_value() || ! endRect.has_value())
    {
        return std::nullopt;
    }
    if (! CaretRectsShareVisualLine(startRect.value(), endRect.value()))
    {
        return std::nullopt;
    }

    const D2D1_RECT_F viewport = ResolveTextPatternViewportRect(&control);
    const D2D1_RECT_F rect     = D2D1::RectF((std::min)(startRect->left, endRect->left),
                                             (std::min)(startRect->top, endRect->top),
                                             (std::max)(startRect->right, endRect->right),
                                             (std::max)(startRect->bottom, endRect->bottom));
    return ClipRectToBounds(rect, viewport);
}

[[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> TryResolveTextRangeCaretRects(const ControlHost& host,
                                                                                    const Control& control,
                                                                                    std::wstring_view text,
                                                                                    const TextRangeSpan& range)
{
    if (AccessibilityAs<RichTextEditor>(&control))
    {
        auto rectangles = control.TryGetTextInputRangeRects(host, range.start, range.end);
        if (! rectangles)
            return std::nullopt;
        const auto viewport = ResolveTextPatternViewportRect(&control);
        for (auto& rectangle : *rectangles)
        {
            rectangle.left   = std::clamp(rectangle.left, viewport.left, viewport.right);
            rectangle.right  = std::clamp(rectangle.right, viewport.left, viewport.right);
            rectangle.top    = std::clamp(rectangle.top, viewport.top, viewport.bottom);
            rectangle.bottom = std::clamp(rectangle.bottom, viewport.top, viewport.bottom);
        }
        std::erase_if(*rectangles, [](const auto& rect) { return rect.right <= rect.left || rect.bottom <= rect.top; });
        return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, rectangles.value());
    }
    if (range.start == range.end)
    {
        return std::nullopt;
    }

    if (! IsSimpleTextRangeCaretGeometrySupported(control, text))
    {
        if (std::optional<std::vector<D2D1_RECT_F>> rects = control.TryGetTextInputRangeRects(host, range.start, range.end);
            rects.has_value() && ! rects->empty())
        {
            return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, rects.value());
        }
        return std::nullopt;
    }

    if (! TextRangeContainsLineBreak(text, range))
    {
        if (std::optional<D2D1_RECT_F> rect = TryResolveSimpleTextRangeCaretRect(host, control, text, range); rect.has_value())
        {
            return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, 1u, rect.value());
        }
        if (std::optional<std::vector<D2D1_RECT_F>> rects = control.TryGetTextInputRangeRects(host, range.start, range.end);
            rects.has_value() && ! rects->empty())
        {
            return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, rects.value());
        }
        return std::nullopt;
    }

    const D2D1_RECT_F viewport = ResolveTextPatternViewportRect(&control);
    std::vector<D2D1_RECT_F> rects(0u);
    size_t segmentStart   = (std::min)(range.start, text.size());
    const size_t rangeEnd = (std::min)(range.end, text.size());
    while (segmentStart < rangeEnd)
    {
        const size_t segmentEnd = FindNextLineBreak(text, segmentStart, rangeEnd);
        if (segmentStart < segmentEnd)
        {
            const std::optional<D2D1_RECT_F> startRect = control.TryGetTextInputCaretRect(host, segmentStart);
            const std::optional<D2D1_RECT_F> endRect   = control.TryGetTextInputCaretRect(host, segmentEnd);
            if (! startRect.has_value() || ! endRect.has_value())
            {
                return std::nullopt;
            }

            if (CaretRectsShareVisualLine(startRect.value(), endRect.value()))
            {
                const D2D1_RECT_F rect = D2D1::RectF((std::min)(startRect->left, endRect->left),
                                                     (std::min)(startRect->top, endRect->top),
                                                     (std::max)(startRect->right, endRect->right),
                                                     (std::max)(startRect->bottom, endRect->bottom));
                rects.push_back(ClipRectToBounds(rect, viewport));
            }
            else if (std::optional<std::vector<D2D1_RECT_F>> segmentRects = control.TryGetTextInputRangeRects(host, segmentStart, segmentEnd);
                     segmentRects.has_value() && ! segmentRects->empty())
            {
                rects.insert(rects.end(), segmentRects->begin(), segmentRects->end());
            }
            else
            {
                return std::nullopt;
            }
        }

        if (segmentEnd >= rangeEnd)
        {
            break;
        }
        segmentStart = AdvancePastLineBreak(text, segmentEnd, rangeEnd);
    }

    if (rects.empty())
    {
        return std::nullopt;
    }
    return std::optional<std::vector<D2D1_RECT_F>>(std::in_place, rects);
}

[[nodiscard]] size_t GetTextRangeEndpointPosition(const TextRangeSpan& range, TextPatternRangeEndpoint endpoint) noexcept
{
    return endpoint == TextPatternRangeEndpoint_Start ? range.start : range.end;
}

[[nodiscard]] TextRangeUnitMoveResult MoveTextRangePositionByUnit(std::wstring_view text, size_t position, TextUnit unit, int count) noexcept
{
    const size_t clampedPosition = std::min(position, text.size());
    if (count == 0)
    {
        return TextRangeUnitMoveResult{clampedPosition, 0};
    }

    if (unit == TextUnit_Character)
    {
        size_t cursor = SnapCaretIndexToTextElementBoundary(text, clampedPosition);
        int moved     = 0;
        if (count > 0)
        {
            // Snapping established a complete grapheme boundary. Walk forward
            // from there rather than rescanning the same prefix for each unit.
            while (moved < count && cursor < text.size())
            {
                cursor = FindNextTextElementBoundary(text, cursor);
                ++moved;
            }
        }
        else if (count == -1)
        {
            // The common single-step command needs one predecessor walk, not
            // a count followed by a second visit through nearly the same prefix.
            const auto previous = StepToPreviousTextElement(text, cursor);
            moved               = previous == cursor ? 0 : -1;
            cursor              = previous;
        }
        else
        {
            // Backward bulk movement counts the bounded prefix once, then
            // visits its target ordinal in a second forward pass. Negating
            // after widening preserves INT_MIN without overflow or allocation.
            const auto availableElements = CountTextElements(text.substr(0, cursor));
            const auto requestedSteps    = static_cast<size_t>(-static_cast<std::int64_t>(count));
            const auto actualSteps       = std::min(availableElements, requestedSteps);
            const auto targetOrdinal     = availableElements - actualSteps;
            cursor                       = 0u;
            for (size_t ordinal = 0u; ordinal < targetOrdinal; ++ordinal)
                cursor = FindNextTextElementBoundary(text, cursor);
            moved = static_cast<int>(-static_cast<std::int64_t>(actualSteps));
        }

        return TextRangeUnitMoveResult{cursor, moved};
    }

    if (unit != TextUnit_Word)
    {
        return TextRangeUnitMoveResult{clampedPosition, 0};
    }

    size_t cursor = clampedPosition;
    int moved     = 0;
    if (count > 0)
    {
        while (moved < count)
        {
            const size_t next = FindNextWordBoundary(text, cursor);
            if (next == cursor)
            {
                break;
            }

            cursor = next;
            ++moved;
        }
    }
    else
    {
        while (moved > count)
        {
            const size_t previous = FindPreviousWordBoundary(text, cursor);
            if (previous == cursor)
            {
                break;
            }

            cursor = previous;
            --moved;
        }
    }

    Detail::Work().accessibility.wordUnitsVisited += cursor > clampedPosition ? cursor - clampedPosition : clampedPosition - cursor;
    return TextRangeUnitMoveResult{cursor, moved};
}

[[nodiscard]] TextRangeSpan ClampTextRangeSpan(size_t start, size_t end, size_t textLength) noexcept
{
    start = (std::min)(start, textLength);
    end   = (std::min)(end, textLength);
    if (start > end)
    {
        std::swap(start, end);
    }
    return TextRangeSpan{start, end};
}

[[nodiscard]] bool IsAccessibilityTextRangeWhitespace(wchar_t value) noexcept
{
    WORD charType = 0u;
    return GetStringTypeW(CT_CTYPE1, &value, 1, &charType) && ((charType & C1_SPACE) != 0u);
}

[[nodiscard]] size_t TrimTrailingTextRangeWhitespace(std::wstring_view text, size_t start, size_t end) noexcept
{
    start = (std::min)(start, text.size());
    end   = (std::min)(end, text.size());
    while (end > start)
    {
        const size_t previous = StepToPreviousCodePoint(text, end);
        if (! IsAccessibilityTextRangeWhitespace(text[previous]))
        {
            break;
        }

        end = previous;
    }

    return end;
}

[[nodiscard]] TextRangeSpan GetTextRangeWordSpanAtPosition(std::wstring_view text, size_t position) noexcept
{
    const size_t start = (std::min)(position, text.size());
    if (start >= text.size())
    {
        return TextRangeSpan{text.size(), text.size()};
    }

    const TextRangeUnitMoveResult endBoundary = MoveTextRangePositionByUnit(text, start, TextUnit_Word, 1);
    const size_t end                          = TrimTrailingTextRangeWhitespace(text, start, endBoundary.position);
    return TextRangeSpan{start, end};
}

[[nodiscard]] TextRangeSpan GetEnclosingTextRangeCharacterSpan(std::wstring_view text, size_t position) noexcept
{
    if (text.empty())
    {
        return {};
    }

    const size_t clampedPosition = (std::min)(position, text.size());
    if (clampedPosition == text.size())
    {
        return TextRangeSpan{StepToPreviousTextElement(text, clampedPosition), text.size()};
    }
    // The element holding the position, the one the walk from 0 finds: one backward search to an established boundary,
    // then one forward walk, instead of a snap, a step back and a step forward that each read the same units again.
    for (size_t cursor = FindTextElementSearchAnchor(text, clampedPosition); cursor < text.size();)
    {
        const size_t next = FindNextTextElementBoundary(text, cursor);
        if (next <= cursor)
            break;
        if (clampedPosition < next)
            return TextRangeSpan{cursor, next};
        cursor = next;
    }
    return TextRangeSpan{StepToPreviousTextElement(text, text.size()), text.size()};
}

// How FindNextWordBoundary classes a code point: it skips whitespace, then takes one run of path separators, of word
// characters, or of anything else, then skips whitespace again.
enum class TextRangeWordClass : uint8_t
{
    Whitespace,
    PathSeparator,
    WordCharacter,
    Other,
};

[[nodiscard]] TextRangeWordClass ClassifyTextRangeWordCodePoint(std::wstring_view text, size_t index) noexcept
{
    if (IsAccessibilityTextRangeWhitespace(text[index]))
        return TextRangeWordClass::Whitespace;
    if (IsPathSeparator(text[index]))
        return TextRangeWordClass::PathSeparator;
    return IsWordCharacter(ReadCodePointAt(text, index).value) ? TextRangeWordClass::WordCharacter : TextRangeWordClass::Other;
}

// The word units are the spans between successive FindNextWordBoundary results from offset 0, each without its trailing
// whitespace. Those results are 0, the end, and every code point that is not whitespace and whose class differs from the
// code point before it, except the first one when only whitespace precedes it (the first step from 0 skips leading
// whitespace). The unit holding a position is therefore found locally: walk back to the nearest such start, then one
// FindNextWordBoundary gives its end. The work is the unit and the whitespace before it, never the offset, and the span
// equals the scan from 0 at every position (Tests/Embedded/Embedded.Tests.UiaTextProvider.h).
[[nodiscard]] TextRangeSpan GetEnclosingTextRangeWordSpan(std::wstring_view text, size_t position) noexcept
{
    if (text.empty())
    {
        return {};
    }

    const size_t clampedPosition = (std::min)(position, text.size());
    if (clampedPosition == text.size())
    {
        const size_t lastUnitStart = FindPreviousWordBoundary(text, text.size());
        Detail::Work().accessibility.wordUnitsVisited += text.size() - lastUnitStart;
        return TextRangeSpan{lastUnitStart, TrimTrailingTextRangeWhitespace(text, lastUnitStart, text.size())};
    }

    // Code-point pairing is local: a position between surrogate halves belongs to the code point its lead starts.
    size_t unitStart = clampedPosition;
    if (unitStart > 0u && IsUtf16TrailSurrogate(text[unitStart]) && IsUtf16LeadSurrogate(text[unitStart - 1u]))
        --unitStart;
    size_t visited = clampedPosition - unitStart;
    while (unitStart > 0u)
    {
        const TextRangeWordClass current = ClassifyTextRangeWordCodePoint(text, unitStart);
        const size_t previous            = StepToPreviousCodePoint(text, unitStart);
        const TextRangeWordClass before  = ClassifyTextRangeWordCodePoint(text, previous);
        if (current != TextRangeWordClass::Whitespace && before != current)
        {
            if (before != TextRangeWordClass::Whitespace)
                break;
            // Whitespace before: a unit starts here unless that whitespace reaches offset 0.
            size_t cursor = previous;
            while (cursor > 0u && IsAccessibilityTextRangeWhitespace(text[StepToPreviousCodePoint(text, cursor)]))
                cursor = StepToPreviousCodePoint(text, cursor);
            visited += unitStart - cursor;
            if (cursor == 0u)
                unitStart = 0u;
            break;
        }
        visited += unitStart - previous;
        unitStart = previous;
    }

    const size_t next = FindNextWordBoundary(text, unitStart);
    visited += next > unitStart ? next - unitStart : 0u;
    Detail::Work().accessibility.wordUnitsVisited += visited;
    if (next <= unitStart)
    {
        return GetEnclosingTextRangeCharacterSpan(text, clampedPosition);
    }
    const size_t unitEnd = TrimTrailingTextRangeWhitespace(text, unitStart, next);
    return TextRangeSpan{unitStart, (std::max)(unitStart, unitEnd)};
}

struct TextRangeSpanMoveResult
{
    TextRangeSpan range{};
    int moved = 0;
};

[[nodiscard]] TextRangeSpanMoveResult MoveTextRangeSpanByWord(std::wstring_view text, const TextRangeSpan& range, int count) noexcept
{
    const TextRangeSpan clampedRange = ClampTextRangeSpan(range.start, range.end, text.size());
    if (count == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    size_t cursor = clampedRange.start;
    int moved     = 0;
    if (count > 0)
    {
        while (moved < count)
        {
            const TextRangeUnitMoveResult moveResult = MoveTextRangePositionByUnit(text, cursor, TextUnit_Word, 1);
            if (moveResult.position == cursor || moveResult.moved == 0)
            {
                break;
            }

            cursor = moveResult.position;
            ++moved;
        }
    }
    else
    {
        while (moved > count)
        {
            const TextRangeUnitMoveResult moveResult = MoveTextRangePositionByUnit(text, cursor, TextUnit_Word, -1);
            if (moveResult.position == cursor || moveResult.moved == 0)
            {
                break;
            }

            cursor = moveResult.position;
            --moved;
        }
    }

    if (moved == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    return TextRangeSpanMoveResult{GetTextRangeWordSpanAtPosition(text, cursor), moved};
}

[[nodiscard]] bool IsAccessibilityTextRangeLineBreak(wchar_t value) noexcept
{
    return value == L'\r' || value == L'\n';
}

[[nodiscard]] size_t GetTextRangeLineStart(std::wstring_view text, size_t position) noexcept
{
    size_t cursor = (std::min)(position, text.size());
    while (cursor > 0u)
    {
        const size_t previous = StepToPreviousCodePoint(text, cursor);
        if (IsAccessibilityTextRangeLineBreak(text[previous]))
        {
            return cursor;
        }

        cursor = previous;
    }

    return 0u;
}

[[nodiscard]] size_t GetTextRangeLineEnd(std::wstring_view text, size_t lineStart) noexcept
{
    size_t cursor = (std::min)(lineStart, text.size());
    while (cursor < text.size() && ! IsAccessibilityTextRangeLineBreak(text[cursor]))
    {
        cursor = StepToNextCodePoint(text, cursor);
    }

    return cursor;
}

[[nodiscard]] size_t AdvancePastTextRangeLineBreak(std::wstring_view text, size_t position) noexcept
{
    position = (std::min)(position, text.size());
    if (position >= text.size())
    {
        return text.size();
    }

    if (text[position] == L'\r')
    {
        const size_t afterCarriageReturn = StepToNextCodePoint(text, position);
        if (afterCarriageReturn < text.size() && text[afterCarriageReturn] == L'\n')
        {
            return StepToNextCodePoint(text, afterCarriageReturn);
        }

        return afterCarriageReturn;
    }

    if (text[position] == L'\n')
    {
        return StepToNextCodePoint(text, position);
    }

    return position;
}

[[nodiscard]] TextRangeSpan GetTextRangeLineSpanAtPosition(std::wstring_view text, size_t position) noexcept
{
    const size_t lineStart = GetTextRangeLineStart(text, position);
    return TextRangeSpan{lineStart, GetTextRangeLineEnd(text, lineStart)};
}

[[nodiscard]] size_t GetPreviousTextRangeLineStart(std::wstring_view text, size_t lineStart) noexcept
{
    lineStart = (std::min)(lineStart, text.size());
    if (lineStart == 0u)
    {
        return 0u;
    }

    size_t previousLineEnd = StepToPreviousCodePoint(text, lineStart);
    if (text[previousLineEnd] == L'\n' && previousLineEnd > 0u)
    {
        const size_t beforeLineFeed = StepToPreviousCodePoint(text, previousLineEnd);
        if (text[beforeLineFeed] == L'\r')
        {
            previousLineEnd = beforeLineFeed;
        }
    }

    return GetTextRangeLineStart(text, previousLineEnd);
}

[[nodiscard]] TextRangeSpanMoveResult MoveTextRangeSpanByLine(std::wstring_view text, const TextRangeSpan& range, int count) noexcept
{
    const TextRangeSpan clampedRange = ClampTextRangeSpan(range.start, range.end, text.size());
    if (count == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    size_t cursor = GetTextRangeLineStart(text, clampedRange.start);
    int moved     = 0;
    if (count > 0)
    {
        while (moved < count)
        {
            const size_t lineEnd = GetTextRangeLineEnd(text, cursor);
            if (lineEnd >= text.size())
            {
                break;
            }

            const size_t nextLineStart = AdvancePastTextRangeLineBreak(text, lineEnd);
            if (nextLineStart == cursor)
            {
                break;
            }

            cursor = nextLineStart;
            ++moved;
        }
    }
    else
    {
        while (moved > count)
        {
            const size_t previousLineStart = GetPreviousTextRangeLineStart(text, cursor);
            if (previousLineStart == cursor)
            {
                break;
            }

            cursor = previousLineStart;
            --moved;
        }
    }

    if (moved == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    return TextRangeSpanMoveResult{GetTextRangeLineSpanAtPosition(text, cursor), moved};
}

[[nodiscard]] std::optional<std::vector<TextRangeSpan>> TryResolveTextRangeVisualLineSpans(const ControlHost& host,
                                                                                           const Control& control,
                                                                                           std::wstring_view text)
{
    if (const auto* editor = AccessibilityAs<RichTextEditor>(&control))
    {
        const auto ranges = EmbeddedAccessibilityAccess::SourceLines(*editor, host);
        if (! ranges)
            return std::nullopt;
        std::vector<TextRangeSpan> spans(0u);
        spans.reserve(ranges->size());
        for (const auto& [start, end] : *ranges)
            spans.push_back({start, end});
        return std::optional<std::vector<TextRangeSpan>>(std::in_place, spans);
    }
    if (text.empty() || ! IsSimpleTextRangeCaretGeometrySupported(control, text))
    {
        return std::nullopt;
    }

    std::vector<TextRangeSpan> spans(0u);
    size_t logicalLineCount = 0u;
    size_t logicalLineStart = 0u;
    while (logicalLineStart <= text.size())
    {
        ++logicalLineCount;
        const size_t logicalLineEnd = GetTextRangeLineEnd(text, logicalLineStart);
        if (logicalLineStart == logicalLineEnd)
        {
            spans.push_back(TextRangeSpan{logicalLineStart, logicalLineEnd});
        }
        else
        {
            size_t visualLineStart                    = logicalLineStart;
            std::optional<D2D1_RECT_F> visualLineRect = control.TryGetTextInputCaretRect(host, visualLineStart);
            if (! visualLineRect.has_value())
            {
                return std::nullopt;
            }

            size_t cursor = logicalLineStart;
            while (cursor < logicalLineEnd)
            {
                const size_t next                         = StepToNextCodePoint(text, cursor);
                const std::optional<D2D1_RECT_F> nextRect = control.TryGetTextInputCaretRect(host, next);
                if (! nextRect.has_value())
                {
                    return std::nullopt;
                }

                if (! CaretRectsShareVisualLine(visualLineRect.value(), nextRect.value()))
                {
                    if (visualLineStart < next)
                    {
                        spans.push_back(TextRangeSpan{visualLineStart, next});
                    }
                    visualLineStart = next;
                    visualLineRect  = nextRect;
                }

                cursor = next;
            }

            if (visualLineStart < logicalLineEnd)
            {
                spans.push_back(TextRangeSpan{visualLineStart, logicalLineEnd});
            }
        }

        if (logicalLineEnd >= text.size())
        {
            break;
        }

        const size_t nextLogicalLineStart = AdvancePastTextRangeLineBreak(text, logicalLineEnd);
        if (nextLogicalLineStart <= logicalLineStart)
        {
            break;
        }
        logicalLineStart = nextLogicalLineStart;
    }

    if (spans.size() <= logicalLineCount)
    {
        return std::nullopt;
    }
    return std::optional<std::vector<TextRangeSpan>>(std::in_place, spans);
}

[[nodiscard]] size_t FindTextRangeVisualLineIndex(std::span<const TextRangeSpan> spans, size_t position) noexcept
{
    if (spans.empty())
    {
        return 0u;
    }

    for (size_t index = 0u; index < spans.size(); ++index)
    {
        const TextRangeSpan& span = spans[index];
        if (position == span.start || (position > span.start && position < span.end))
        {
            return index;
        }
        if (position < span.start)
        {
            return index == 0u ? 0u : index - 1u;
        }
    }

    return spans.size() - 1u;
}

[[nodiscard]] std::optional<TextRangeSpan> TryGetEnclosingTextRangeVisualLineSpan(const ControlHost& host,
                                                                                  const Control& control,
                                                                                  std::wstring_view text,
                                                                                  size_t position)
{
    const std::optional<std::vector<TextRangeSpan>> spans = TryResolveTextRangeVisualLineSpans(host, control, text);
    if (! spans || spans->empty())
    {
        return std::nullopt;
    }

    return spans->at(FindTextRangeVisualLineIndex(*spans, (std::min)(position, text.size())));
}

[[nodiscard]] std::optional<TextRangeSpanMoveResult> TryMoveTextRangeSpanByVisualLine(
    const ControlHost& host, const Control& control, std::wstring_view text, const TextRangeSpan& range, int count)
{
    const TextRangeSpan clampedRange = ClampTextRangeSpan(range.start, range.end, text.size());
    if (count == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    const std::optional<std::vector<TextRangeSpan>> spans = TryResolveTextRangeVisualLineSpans(host, control, text);
    if (! spans.has_value() || spans->empty())
    {
        return std::nullopt;
    }

    const size_t currentIndex = FindTextRangeVisualLineIndex(*spans, clampedRange.start);
    const size_t lastIndex    = spans->size() - 1u;
    size_t targetIndex        = currentIndex;
    int moved                 = 0;
    if (count > 0)
    {
        const size_t requested = static_cast<size_t>(count);
        const size_t remaining = lastIndex - currentIndex;
        if (requested > remaining)
        {
            targetIndex = lastIndex;
            moved       = static_cast<int>(remaining);
        }
        else
        {
            targetIndex = currentIndex + requested;
            moved       = count;
        }
    }
    else
    {
        const uint64_t requested = static_cast<uint64_t>(-static_cast<int64_t>(count));
        if (currentIndex > requested)
        {
            targetIndex = currentIndex - static_cast<size_t>(requested);
            moved       = count;
        }
        else
        {
            targetIndex = 0u;
            moved       = currentIndex == requested ? count : -static_cast<int>(currentIndex);
        }
    }
    if (moved == 0)
    {
        return TextRangeSpanMoveResult{clampedRange, 0};
    }

    return TextRangeSpanMoveResult{spans->at(static_cast<size_t>(targetIndex)), moved};
}

[[nodiscard]] TextRangeUnitMoveResult MoveTextRangePositionByLine(std::wstring_view text, size_t position, int count) noexcept
{
    const size_t clampedPosition = (std::min)(position, text.size());
    if (count == 0)
    {
        return TextRangeUnitMoveResult{clampedPosition, 0};
    }

    const TextRangeSpan lineRange            = GetTextRangeLineSpanAtPosition(text, clampedPosition);
    const TextRangeSpanMoveResult moveResult = MoveTextRangeSpanByLine(text, lineRange, count);
    if (moveResult.moved == 0)
    {
        return TextRangeUnitMoveResult{clampedPosition, 0};
    }

    return TextRangeUnitMoveResult{moveResult.range.start, moveResult.moved};
}

[[nodiscard]] std::optional<TextRangeUnitMoveResult> TryMoveTextRangePositionByVisualLine(
    const ControlHost& host, const Control& control, std::wstring_view text, size_t position, int count)
{
    const size_t clampedPosition = (std::min)(position, text.size());
    if (count == 0)
    {
        return TextRangeUnitMoveResult{clampedPosition, 0};
    }

    const std::optional<TextRangeSpanMoveResult> moveResult =
        TryMoveTextRangeSpanByVisualLine(host, control, text, TextRangeSpan{clampedPosition, clampedPosition}, count);
    if (! moveResult.has_value())
    {
        return std::nullopt;
    }

    return TextRangeUnitMoveResult{moveResult->range.start, moveResult->moved};
}

[[nodiscard]] TextRangeSpan GetTextRangeSpanFromState(size_t caretIndex, std::optional<size_t> selectionAnchorIndex, size_t textLength) noexcept
{
    const size_t clampedCaret = (std::min)(caretIndex, textLength);
    if (! selectionAnchorIndex)
    {
        return TextRangeSpan{clampedCaret, clampedCaret};
    }

    return ClampTextRangeSpan(selectionAnchorIndex.value(), clampedCaret, textLength);
}

[[nodiscard]] TextRangeSpan GetControlAccessibleSelectionRange(const ControlHost* host, const Control* control, size_t textLength) noexcept
{
    if (const auto* editor = AccessibilityAs<RichTextEditor>(control))
    {
        const auto selection = editor->GetSelection();
        return ClampTextRangeSpan(selection.anchor, selection.caret, textLength);
    }
    if (host && control)
    {
        NativeTextInputState nativeState{};
        if (host->TryReadNativeTextInputState(control, nativeState))
        {
            return GetTextRangeSpanFromState(nativeState.caretIndex, nativeState.selectionAnchorIndex, textLength);
        }

        TextInputState textInputState{};
        if (host->TryReadTextInputState(control, textInputState))
        {
            return GetTextRangeSpanFromState(textInputState.caretIndex, textInputState.selectionAnchorIndex, textLength);
        }
    }

    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        if (const std::optional<std::pair<size_t, size_t>> selectionRange = textField->GetSelectionRange())
        {
            return ClampTextRangeSpan(selectionRange->first, selectionRange->second, textLength);
        }
    }
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control); comboBox && comboBox->IsEditable())
    {
        if (const std::optional<std::pair<size_t, size_t>> selectionRange = comboBox->GetEditableSelectionRange())
        {
            return ClampTextRangeSpan(selectionRange->first, selectionRange->second, textLength);
        }
    }

    return TextRangeSpan{textLength, textLength};
}

[[nodiscard]] std::wstring BuildGridCellAccessibleText(const GridCellData& cellData)
{
    std::wstring text;
    if (cellData.kind == GridCellKind::Checkbox)
    {
        text.assign(cellData.checked ? L"[x]" : L"[ ]");
        if (! cellData.text.empty())
        {
            text.push_back(L' ');
        }
    }

    if (! cellData.text.empty())
    {
        text.append(cellData.text);
    }
    else if (cellData.kind == GridCellKind::ColorSwatch && cellData.hasSwatchValue)
    {
        text.append(std::format(L"#{:08X}", cellData.swatchArgb));
    }
    else if (cellData.kind == GridCellKind::IconText && ! cellData.iconText.empty())
    {
        text.append(cellData.iconText);
    }

    if (! cellData.badgeText.empty())
    {
        if (! text.empty())
        {
            text.push_back(L' ');
        }
        text.push_back(L'[');
        text.append(cellData.badgeText);
        text.push_back(L']');
    }

    return text;
}

[[nodiscard]] std::wstring_view GetGridHeaderAccessibleName(const GridColumnDesc& columnDesc) noexcept
{
    if (! columnDesc.title.empty())
    {
        return columnDesc.title;
    }

    return columnDesc.id;
}

[[nodiscard]] CONTROLTYPEID GetGridCellControlTypeId(const GridCellData& cellData) noexcept
{
    switch (cellData.kind)
    {
        case GridCellKind::Checkbox: return UIA_CheckBoxControlTypeId;
        case GridCellKind::ColorSwatch: return UIA_ImageControlTypeId;
        case GridCellKind::Spinner:
        case GridCellKind::Marquee: return UIA_ProgressBarControlTypeId;
        case GridCellKind::IconText: return (! cellData.iconText.empty() && cellData.text.empty()) ? UIA_ImageControlTypeId : UIA_TextControlTypeId;
        case GridCellKind::Text:
        default: return UIA_TextControlTypeId;
    }
}

[[nodiscard]] bool GridCellSupportsTogglePattern(const GridCellData& cellData) noexcept
{
    return cellData.kind == GridCellKind::Checkbox && cellData.enabled;
}

[[nodiscard]] bool GridCellSupportsValuePattern(const GridCellData& cellData) noexcept
{
    switch (cellData.kind)
    {
        case GridCellKind::Text:
        case GridCellKind::ColorSwatch: return true;
        case GridCellKind::IconText: return ! cellData.text.empty();
        case GridCellKind::Checkbox:
        case GridCellKind::Spinner:
        case GridCellKind::Marquee:
        default: return false;
    }
}

[[nodiscard]] bool GridCellSupportsRangeValuePattern(const GridCellData& cellData) noexcept
{
    return cellData.kind == GridCellKind::Marquee && std::isfinite(cellData.progress) && cellData.progress > 0.0f;
}

[[nodiscard]] double GetGridCellRangeValue(const GridCellData& cellData) noexcept
{
    return std::clamp(static_cast<double>(cellData.progress), 0.0, 1.0);
}

[[nodiscard]] CONTROLTYPEID GetControlTypeId(const Control* control) noexcept
{
    if (control && control->GetAccessibilityRole() == AccessibilityRole::MenuItem)
    {
        return UIA_MenuItemControlTypeId;
    }
    if (control && control->GetAccessibilityRole() == AccessibilityRole::Status)
    {
        return UIA_StatusBarControlTypeId;
    }
    if (control && control->GetAccessibilityRole() == AccessibilityRole::Separator)
    {
        return UIA_SeparatorControlTypeId;
    }

    if (AccessibilityAs<RichTextEditor>(control))
        return UIA_DocumentControlTypeId;

    if (AccessibilityAs<Checkbox>(control) != nullptr)
    {
        return UIA_CheckBoxControlTypeId;
    }
    if (AccessibilityAs<RadioButton>(control) != nullptr)
    {
        return UIA_RadioButtonControlTypeId;
    }
    if (AccessibilityAs<RadioButtons>(control) != nullptr)
    {
        return UIA_GroupControlTypeId;
    }
    if (AccessibilityAs<Expander>(control) != nullptr)
    {
        // A collapsible section (W5.15): a group with ExpandCollapse, as a WinUI Expander is; its children are its content.
        return UIA_GroupControlTypeId;
    }
    if (AccessibilityAs<Toggle>(control) != nullptr || AccessibilityAs<Button>(control) != nullptr)
    {
        return UIA_ButtonControlTypeId;
    }
    if (AccessibilityAs<TextField>(control) != nullptr)
    {
        return UIA_EditControlTypeId;
    }
    if (AccessibilityAs<ComboBox>(control) != nullptr)
    {
        return UIA_ComboBoxControlTypeId;
    }
    if (AccessibilityAs<Slider>(control) != nullptr)
    {
        return UIA_SliderControlTypeId;
    }
    if (AccessibilityAs<ProgressBar>(control) != nullptr)
    {
        return UIA_ProgressBarControlTypeId;
    }
    if (AccessibilityAs<PageIndicator>(control) != nullptr)
    {
        // The page within 1 to the page count, chosen with the arrow keys or SetValue as on a slider.
        return UIA_SliderControlTypeId;
    }
    if (AccessibilityAs<Splitter>(control) != nullptr)
    {
        // A focusable separator maps to a Thumb with RangeValue (Core-AAM), which screen readers speak with its position.
        return UIA_ThumbControlTypeId;
    }
    if (AccessibilityAs<ThroughputGraph>(control) != nullptr)
    {
        return UIA_CustomControlTypeId;
    }
    if (AccessibilityAs<TabControl>(control) != nullptr)
    {
        return UIA_TabControlTypeId;
    }
    if (AccessibilityAs<Tree>(control) != nullptr)
    {
        return UIA_TreeControlTypeId;
    }
    if (AccessibilityAs<Grid>(control) != nullptr)
    {
        return UIA_DataGridControlTypeId;
    }
    if (AccessibilityAs<ColorSwatch>(control) != nullptr)
    {
        return UIA_ImageControlTypeId;
    }
    return UIA_TextControlTypeId;
}

[[nodiscard]] bool SupportsInvokePattern(const Control* control) noexcept
{
    // A radio button is selected, not invoked (UI Automation's RadioButton control type): SelectionItem stands for it. A
    // button with a toggle state is toggled: a button supports Invoke or Toggle but not both (Button control type).
    if (const auto* button = AccessibilityAs<Button>(control); button && button->GetToggleState().has_value())
        return false;
    return (control && control->SupportsAccessibleInvoke()) ||
           (AccessibilityAs<Button>(control) != nullptr && AccessibilityAs<Toggle>(control) == nullptr && AccessibilityAs<RadioButton>(control) == nullptr);
}

[[nodiscard]] bool SupportsTogglePattern(const Control* control) noexcept
{
    if (AccessibilityAs<Toggle>(control) != nullptr)
        return true;
    const auto* button = AccessibilityAs<Button>(control);
    return button && button->GetToggleState().has_value();
}

[[nodiscard]] bool SupportsValuePattern(const Control* control) noexcept
{
    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        return ! textField->IsMultiline();
    }
    return AccessibilityAs<ComboBox>(control) != nullptr;
}

[[nodiscard]] bool SupportsRangeValuePattern(const Control* control) noexcept
{
    return AccessibilityAs<Slider>(control) != nullptr || AccessibilityAs<ProgressBar>(control) != nullptr || AccessibilityAs<Splitter>(control) != nullptr ||
           AccessibilityAs<PageIndicator>(control) != nullptr;
}

[[nodiscard]] bool IsValueReadOnly(const Control* control) noexcept
{
    if (const auto* editor = AccessibilityAs<RichTextEditor>(control))
        return editor->IsReadOnly();
    if (const auto* textField = AccessibilityAs<TextField>(control))
    {
        return textField->IsReadOnly();
    }
    if (const auto* comboBox = AccessibilityAs<ComboBox>(control))
    {
        return ! comboBox->IsEditable();
    }
    if (AccessibilityAs<Slider>(control) != nullptr || AccessibilityAs<Splitter>(control) != nullptr || AccessibilityAs<PageIndicator>(control) != nullptr)
    {
        return false;
    }
    if (AccessibilityAs<ProgressBar>(control) != nullptr)
    {
        return true;
    }
    return true;
}

[[nodiscard]] VARIANT VariantFromBool(bool value) noexcept
{
    VARIANT variant{};
    variant.vt      = VT_BOOL;
    variant.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    return variant;
}

[[nodiscard]] VARIANT VariantFromInt(int value) noexcept
{
    VARIANT variant{};
    variant.vt   = VT_I4;
    variant.lVal = value;
    return variant;
}

[[nodiscard]] VARIANT VariantFromDouble(double value) noexcept
{
    VARIANT variant{};
    variant.vt     = VT_R8;
    variant.dblVal = value;
    return variant;
}

HRESULT SetVariantFromString(VARIANT* outVariant, std::wstring_view value) noexcept
{
    if (! outVariant)
    {
        return E_POINTER;
    }

    VariantInit(outVariant);
    BSTR text = SysAllocStringLen(value.data(), static_cast<UINT>(value.size()));
    if (! text && ! value.empty())
    {
        return E_OUTOFMEMORY;
    }

    outVariant->vt      = VT_BSTR;
    outVariant->bstrVal = text;
    return S_OK;
}

using RuntimeIdValueBuffer = std::array<LONG, kAccessibilityMaxRuntimeIdValueCount>;

[[nodiscard]] bool AppendRuntimeIdValue(RuntimeIdValueBuffer& values, size_t& valueCount, LONG value) noexcept
{
    if (valueCount >= values.size())
    {
        return false;
    }

    values[valueCount] = value;
    ++valueCount;
    return true;
}

[[nodiscard]] bool AppendControlPathRuntimeIdPrefix(RuntimeIdValueBuffer& values, size_t& valueCount, const ControlPath& path) noexcept
{
    for (uint32_t depth = 0u; depth < path.depth; ++depth)
    {
        if (! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(path.indices[depth])))
        {
            return false;
        }
    }

    return AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(path.depth));
}

[[nodiscard]] bool AppendWindowRuntimeIdPrefix(RuntimeIdValueBuffer& values, size_t& valueCount, HWND hwnd) noexcept
{
    return AppendRuntimeIdValue(values, valueCount, UiaAppendRuntimeId) && AppendRuntimeIdValue(values, valueCount, HandleToLong(hwnd)) &&
           AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((static_cast<ULONG_PTR>(reinterpret_cast<ULONG_PTR>(hwnd)) >> 32) & 0x7FFFFFFF));
}

// A window-host fragment (tree item, grid header/row/cell, reveal button) also carries its control's identity, so a
// replacement control at the same path never reuses an old fragment's runtime id.
[[nodiscard]] bool AppendFragmentRuntimeIdPrefix(RuntimeIdValueBuffer& values, size_t& valueCount, const ControlPath& path, uint64_t controlIdentity) noexcept
{
    return AppendRuntimeIdValue(values, valueCount, UiaAppendRuntimeId) && AppendControlPathRuntimeIdPrefix(values, valueCount, path) &&
           (controlIdentity == 0u || (AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(controlIdentity)) &&
                                      AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(controlIdentity >> 32))));
}

HRESULT BuildRuntimeId(SAFEARRAY** outArray, std::span<const LONG> values) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    *outArray = nullptr;
    unique_safearray array(SafeArrayCreateVector(VT_I4, 0, static_cast<ULONG>(values.size())));
    if (! array)
    {
        return E_OUTOFMEMORY;
    }

    for (size_t valueIndex = 0u; valueIndex < values.size(); ++valueIndex)
    {
        LONG arrayIndex  = static_cast<LONG>(valueIndex);
        LONG value       = values[valueIndex];
        const HRESULT hr = SafeArrayPutElement(array.get(), &arrayIndex, &value);
        if (FAILED(hr))
        {
            return hr;
        }
    }

    *outArray = array.release();
    return S_OK;
}

HRESULT SetRuntimeId(SAFEARRAY** outArray, HWND hwnd, const ControlPath* path, uint64_t controlIdentity = 0u) noexcept
{
    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendWindowRuntimeIdPrefix(values, valueCount, hwnd))
    {
        return E_INVALIDARG;
    }

    if (path)
    {
        if (! AppendControlPathRuntimeIdPrefix(values, valueCount, *path))
        {
            return E_INVALIDARG;
        }
    }
    if (controlIdentity != 0u && (! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(controlIdentity)) ||
                                  ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(controlIdentity >> 32))))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetTextFieldPasswordRevealButtonRuntimeId(SAFEARRAY** outArray, const ControlPath& path, uint64_t controlIdentity) noexcept
{
    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdPasswordRevealButton))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetTreeItemRuntimeId(SAFEARRAY** outArray, const ControlPath& path, uint64_t itemId, uint64_t controlIdentity) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdTreeItem) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(itemId & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((itemId >> 32u) & 0xFFFFFFFFull)))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetTabItemRuntimeId(SAFEARRAY** outArray, const ControlPath& path, uint64_t tabId, uint64_t controlIdentity) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdTabItem) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(tabId & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((tabId >> 32u) & 0xFFFFFFFFull)))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetGridRowRuntimeId(
    SAFEARRAY** outArray, const ControlPath& path, uint64_t rowId, uint64_t controlIdentity, uint64_t modelAssignmentGeneration) noexcept
{
    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdGridRow) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(rowId & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((rowId >> 32u) & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(modelAssignmentGeneration & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((modelAssignmentGeneration >> 32u) & 0xFFFFFFFFull)))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetGridHeaderRuntimeId(SAFEARRAY** outArray, const ControlPath& path, size_t columnIndex, uint64_t controlIdentity) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    if (columnIndex > static_cast<size_t>((std::numeric_limits<LONG>::max)()))
    {
        return E_INVALIDARG;
    }

    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdGridHeader) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(columnIndex)))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetGridCellRuntimeId(
    SAFEARRAY** outArray, const ControlPath& path, uint64_t rowId, size_t columnIndex, uint64_t controlIdentity, uint64_t modelAssignmentGeneration) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    if (columnIndex > static_cast<size_t>((std::numeric_limits<LONG>::max)()))
    {
        return E_INVALIDARG;
    }

    RuntimeIdValueBuffer values{};
    size_t valueCount = 0u;
    if (! AppendFragmentRuntimeIdPrefix(values, valueCount, path, controlIdentity) ||
        ! AppendRuntimeIdValue(values, valueCount, kAccessibilityRuntimeIdGridCell) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(rowId & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((rowId >> 32u) & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(columnIndex)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>(modelAssignmentGeneration & 0xFFFFFFFFull)) ||
        ! AppendRuntimeIdValue(values, valueCount, static_cast<LONG>((modelAssignmentGeneration >> 32u) & 0xFFFFFFFFull)))
    {
        return E_INVALIDARG;
    }

    return BuildRuntimeId(outArray, std::span<const LONG>(values.data(), valueCount));
}

HRESULT SetProviderArray(SAFEARRAY** outArray, std::span<IRawElementProviderSimple* const> providers) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    *outArray = nullptr;
    unique_safearray array(SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(providers.size())));
    if (! array)
    {
        return E_OUTOFMEMORY;
    }

    for (LONG index = 0; index < static_cast<LONG>(providers.size()); ++index)
    {
        IRawElementProviderSimple* provider = providers[static_cast<size_t>(index)];
        const HRESULT hr                    = SafeArrayPutElement(array.get(), &index, provider);
        if (FAILED(hr))
        {
            return hr;
        }
    }

    *outArray = array.release();
    return S_OK;
}

HRESULT SetTextRangeProviderArray(SAFEARRAY** outArray, std::span<ITextRangeProvider* const> providers) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    *outArray = nullptr;
    unique_safearray array(SafeArrayCreateVector(VT_UNKNOWN, 0, static_cast<ULONG>(providers.size())));
    if (! array)
    {
        return E_OUTOFMEMORY;
    }

    for (LONG index = 0; index < static_cast<LONG>(providers.size()); ++index)
    {
        ITextRangeProvider* provider = providers[static_cast<size_t>(index)];
        const HRESULT hr             = SafeArrayPutElement(array.get(), &index, provider);
        if (FAILED(hr))
        {
            return hr;
        }
    }

    *outArray = array.release();
    return S_OK;
}

HRESULT SetDoubleArray(SAFEARRAY** outArray, std::span<const double> values) noexcept
{
    if (! outArray)
    {
        return E_POINTER;
    }

    *outArray = nullptr;
    unique_safearray array(SafeArrayCreateVector(VT_R8, 0, static_cast<ULONG>(values.size())));
    if (! array)
    {
        return E_OUTOFMEMORY;
    }

    for (LONG index = 0; index < static_cast<LONG>(values.size()); ++index)
    {
        double value     = values[static_cast<size_t>(index)];
        const HRESULT hr = SafeArrayPutElement(array.get(), &index, &value);
        if (FAILED(hr))
        {
            return hr;
        }
    }

    *outArray = array.release();
    return S_OK;
}

HRESULT SetScreenRectDoubleArray(
    SAFEARRAY** outArray, WindowHostAccessibilityTarget* target, HWND hwnd, std::span<const D2D1_RECT_F> boundsDip, float dipToPixelScale)
{
    if (! std::isfinite(dipToPixelScale) || dipToPixelScale <= 0.0f)
    {
        dipToPixelScale = 1.0f;
    }

    std::vector<double> values(0u);
    values.reserve(boundsDip.size() * 4u);
    const auto snapshot = CaptureAccessibilitySnapshot(target, hwnd);
    if (target && target->embedded && (! snapshot || ! snapshot->alive))
        return UIA_E_ELEMENTNOTAVAILABLE;
    for (const D2D1_RECT_F& rectDip : boundsDip)
    {
        if (snapshot && snapshot->embedded)
        {
            const auto rect = EmbeddedScreenBounds(*snapshot, rectDip);
            if (rect.width > 0 && rect.height > 0)
                values.insert(values.end(), {rect.left, rect.top, rect.width, rect.height});
            continue;
        }
        POINT topLeft{static_cast<LONG>(std::lround(rectDip.left * dipToPixelScale)), static_cast<LONG>(std::lround(rectDip.top * dipToPixelScale))};
        POINT bottomRight{static_cast<LONG>(std::lround(rectDip.right * dipToPixelScale)), static_cast<LONG>(std::lround(rectDip.bottom * dipToPixelScale))};
        ClientToScreen(hwnd, &topLeft);
        ClientToScreen(hwnd, &bottomRight);
        values.push_back(static_cast<double>(topLeft.x));
        values.push_back(static_cast<double>(topLeft.y));
        values.push_back(static_cast<double>(bottomRight.x - topLeft.x));
        values.push_back(static_cast<double>(bottomRight.y - topLeft.y));
    }

    return SetDoubleArray(outArray, values);
}

// A window-host element keeps the identity of the control it was created for, read from the published snapshot, so a
// different control that later sits at the same path (a rebuilt list) is never reached through it and gets a
// different runtime id. Embedded elements check the same identity against the snapshot they pin. An unknown identity
// (the control was not published yet) resolves by path alone.
struct AccessibilityControlIdentity
{
    std::weak_ptr<int> lifetime;
    uint64_t value = 0u;
};

[[nodiscard]] AccessibilityControlIdentity CaptureControlIdentity(const AccessibilityControlNavigationSnapshot& record) noexcept
{
    return {record.controlLifetime, record.controlIdentity};
}

// One-shot gate used to replace a tree/control after a worker has captured its source snapshot but before it creates a peer.
#if DXUI_ENABLE_DIAGNOSTICS
void HoldAccessibilityPeerCreationForTest(HWND hwnd) noexcept
{
    if (! hwnd || g_accessibilityPeerCreationGateWindow.load(std::memory_order_seq_cst) != hwnd ||
        ! g_accessibilityPeerCreationGateArmed.exchange(false, std::memory_order_seq_cst))
        return;
    g_accessibilityPeerCreationGateHolders.fetch_add(1u, std::memory_order_seq_cst);
    const auto leave = wil::scope_exit([]() noexcept
    {
        g_accessibilityPeerCreationGateHolders.fetch_sub(1u, std::memory_order_seq_cst);
        g_accessibilityPeerCreationGateHolders.notify_all();
    });
    if (g_accessibilityPeerCreationGateWindow.load(std::memory_order_seq_cst) != hwnd)
        return;
    if (const HANDLE entered = g_accessibilityPeerCreationGateEnteredEvent.load(std::memory_order_acquire))
        static_cast<void>(::SetEvent(entered));
    if (const HANDLE release = g_accessibilityPeerCreationGateReleaseEvent.load(std::memory_order_acquire))
        static_cast<void>(::WaitForSingleObject(release, kAccessibilityFocusResolutionGateTimeoutMs));
}
#else
constexpr void HoldAccessibilityPeerCreationForTest(HWND) noexcept
{
}
#endif

[[nodiscard]] bool SameControlIdentity(const AccessibilityControlIdentity& left, const AccessibilityControlIdentity& right) noexcept
{
    return left.value == right.value && (left.value == 0u || SameControlLifetime(left.lifetime, right.lifetime));
}

[[nodiscard]] AccessibilityControlIdentity RootIdentityForSnapshot(const AccessibilitySnapshot& snapshot) noexcept
{
    if (! SnapshotHasCollapsedSemanticRoot(snapshot) || snapshot.semanticControlOrder.empty())
        return {};
    const auto* record = FindControlNavigationRecord(snapshot, snapshot.semanticControlOrder.front());
    return record ? CaptureControlIdentity(*record) : AccessibilityControlIdentity{};
}

[[nodiscard]] AccessibilityControlIdentity CaptureWindowHostElementIdentity(WindowHostAccessibilityTarget* target,
                                                                            const ControlPath& path,
                                                                            AccessibilityFragmentKind kind) noexcept;

[[nodiscard]] AccessibilityControlIdentity CaptureElementIdentity(WindowHostAccessibilityTarget* target,
                                                                  const std::shared_ptr<const AccessibilitySnapshot>& snapshot,
                                                                  const ControlPath& path,
                                                                  AccessibilityFragmentKind kind) noexcept
{
    if (target && target->embedded)
    {
        if (! snapshot)
            return {};
        if (kind == AccessibilityFragmentKind::Root)
            return RootIdentityForSnapshot(*snapshot);
        const auto* record = FindControlNavigationRecord(*snapshot, path);
        return record ? CaptureControlIdentity(*record) : AccessibilityControlIdentity{};
    }
    return CaptureWindowHostElementIdentity(target, path, kind);
}

[[nodiscard]] AccessibilityControlIdentity CaptureWindowHostControlIdentity(WindowHostAccessibilityTarget* target,
                                                                            const ControlPath& path,
                                                                            bool hasControl) noexcept
{
    if (! target || target->embedded || ! hasControl)
        return {};
    const auto snapshot = target->snapshot.load(std::memory_order_acquire);
    const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, path) : nullptr;
    return record ? AccessibilityControlIdentity{record->controlLifetime, record->controlIdentity} : AccessibilityControlIdentity{};
}

// The identity a window-host element binds to: its control's, or, for the window's root element, the identity of the
// single semantic control collapsed into it, whose element it then is. A root that stands for no control has none and
// represents the host.
[[nodiscard]] AccessibilityControlIdentity CaptureWindowHostElementIdentity(WindowHostAccessibilityTarget* target,
                                                                            const ControlPath& path,
                                                                            AccessibilityFragmentKind kind) noexcept
{
    if (kind != AccessibilityFragmentKind::Root)
        return CaptureWindowHostControlIdentity(target, path, true);
    if (! target || target->embedded)
        return {};
    const auto snapshot = target->snapshot.load(std::memory_order_acquire);
    if (! snapshot || ! SnapshotHasCollapsedSemanticRoot(*snapshot))
        return {};
    const auto* record = FindControlNavigationRecord(*snapshot, snapshot->semanticControlOrder.front());
    return record ? AccessibilityControlIdentity{record->controlLifetime, record->controlIdentity} : AccessibilityControlIdentity{};
}

template <typename TControl>
[[nodiscard]] TControl* ResolveIdentifiedControlAtPath(TControl* root, const ControlPath& path, const AccessibilityControlIdentity& identity) noexcept
{
    TControl* const control = ResolveControlAtPath(root, path);
    if (! control || identity.value == 0u)
        return control;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*control);
    const bool sameControl = ! identity.lifetime.expired() && ! identity.lifetime.owner_before(lifetime) && ! lifetime.owner_before(identity.lifetime);
    return sameControl ? control : nullptr;
}

[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureProviderCreationSnapshot(WindowHostAccessibilityTarget* target, HWND hwnd) noexcept;

// The one exception boundary of the UI actions (A5 of the 10 October review), for an action run on the window's thread
// whether it was dispatched there or called there. Actions run application code (control callbacks, delegates and model
// getters); supported standard exceptions end the action with E_FAIL (allocation failure uses E_OUTOFMEMORY), and
// `republish` publishes what the action left. Callbacks translate unsupported non-standard exceptions themselves.
template <typename Action, typename Republish> HRESULT ContainAccessibilityUiAction(Action&& action, Republish&& republish) noexcept
{
    HRESULT failure = E_FAIL;
    try
    {
        return action();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    republish();
    return failure;
}

class AccessibilityTextRangeProvider final : public ITextRangeProvider
{
    Failure::ObjectLifetime _failureLifetime;

public:
    [[nodiscard]] bool HasControlIdentity(const AccessibilityControlIdentity& identity) const noexcept
    {
        return SameControlIdentity(_identity, identity);
    }
    AccessibilityTextRangeProvider(WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path, size_t start, size_t end) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _rangeStart(start),
          _rangeEnd(end)
    {
    }

    AccessibilityTextRangeProvider(
        WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path, size_t start, size_t end, PinnedRangeText textOverride) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _textOverride(std::move(textOverride)),
          _path(path),
          _rangeStart(start),
          _rangeEnd(end)
    {
    }

    AccessibilityTextRangeProvider(WindowHostAccessibilityTarget* target,
                                   HWND hwnd,
                                   const ControlPath& path,
                                   size_t start,
                                   size_t end,
                                   std::vector<D2D1_RECT_F> boundsOverrideDip) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _boundsOverrideDip(std::move(boundsOverrideDip)),
          _path(path),
          _rangeStart(start),
          _rangeEnd(end)
    {
    }

    AccessibilityTextRangeProvider(const AccessibilityTextRangeProvider&)            = delete;
    AccessibilityTextRangeProvider& operator=(const AccessibilityTextRangeProvider&) = delete;
    AccessibilityTextRangeProvider(AccessibilityTextRangeProvider&&)                 = delete;
    AccessibilityTextRangeProvider& operator=(AccessibilityTextRangeProvider&&)      = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) noexcept override;
    ULONG STDMETHODCALLTYPE AddRef() noexcept override;
    ULONG STDMETHODCALLTYPE Release() noexcept override;

    HRESULT STDMETHODCALLTYPE Clone(ITextRangeProvider** outClone) noexcept override;
    HRESULT STDMETHODCALLTYPE Compare(ITextRangeProvider* range, BOOL* outSame) noexcept override;
    HRESULT STDMETHODCALLTYPE CompareEndpoints(TextPatternRangeEndpoint endpoint,
                                               ITextRangeProvider* targetRange,
                                               TextPatternRangeEndpoint targetEndpoint,
                                               int* outResult) noexcept override;
    HRESULT STDMETHODCALLTYPE ExpandToEnclosingUnit(TextUnit unit) noexcept override;
    HRESULT STDMETHODCALLTYPE FindAttribute(TEXTATTRIBUTEID attributeId, VARIANT value, BOOL backward, ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE FindText(BSTR text, BOOL backward, BOOL ignoreCase, ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE GetAttributeValue(TEXTATTRIBUTEID attributeId, VARIANT* outValue) noexcept override;
    HRESULT STDMETHODCALLTYPE GetBoundingRectangles(SAFEARRAY** outRectangles) noexcept override;
    HRESULT STDMETHODCALLTYPE GetEnclosingElement(IRawElementProviderSimple** outElement) noexcept override;
    HRESULT STDMETHODCALLTYPE GetText(int maxLength, BSTR* outText) noexcept override;
    HRESULT STDMETHODCALLTYPE Move(TextUnit unit, int count, int* outMoved) noexcept override;
    HRESULT STDMETHODCALLTYPE MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count, int* outMoved) noexcept override;
    HRESULT STDMETHODCALLTYPE MoveEndpointByRange(TextPatternRangeEndpoint endpoint,
                                                  ITextRangeProvider* targetRange,
                                                  TextPatternRangeEndpoint targetEndpoint) noexcept override;
    HRESULT STDMETHODCALLTYPE Select() noexcept override;
    HRESULT STDMETHODCALLTYPE AddToSelection() noexcept override;
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() noexcept override;
    HRESULT STDMETHODCALLTYPE ScrollIntoView(BOOL alignToTop) noexcept override;
    HRESULT STDMETHODCALLTYPE GetChildren(SAFEARRAY** outChildren) noexcept override;
    // An action or query dispatched to the window's thread, through the boundary every UI action shares.
    HRESULT RunUiThreadAction(AccessibilityUiActionRequest& request) noexcept
    {
        return RunUiThreadAction([&] { return ExecuteUiThreadAction(request); });
    }
    HRESULT ExecuteSelectOnWindowThread(AccessibilityUiActionKind kind = AccessibilityUiActionKind::Select);
    HRESULT ExecuteScrollIntoViewOnWindowThread(bool alignToTop);
    HRESULT ExecuteExpandToVisualLineOnWindowThread(size_t start, size_t end, size_t& outStart, size_t& outEnd, std::wstring_view expectedText);
    HRESULT ExecuteMoveByVisualLineOnWindowThread(
        size_t start, size_t end, int count, size_t& outStart, size_t& outEnd, int& outMoved, std::wstring_view expectedText);
    HRESULT ExecuteMoveEndpointByVisualLineOnWindowThread(size_t start,
                                                          size_t end,
                                                          TextPatternRangeEndpoint endpoint,
                                                          int count,
                                                          size_t& outStart,
                                                          size_t& outEnd,
                                                          int& outMoved,
                                                          std::wstring_view expectedText);
    HRESULT ExecuteResolveBoundsOnWindowThread(size_t start, size_t end, std::vector<D2D1_RECT_F>& outBoundsDip, float& outDipToPixelScale);
    void BindSemanticElement(const std::shared_ptr<const RichText::SemanticDocument>& document, size_t element) noexcept
    {
        _semanticDocument = document;
        _semanticElement  = element;
    }

private:
    // An action run on the window's thread, dispatched there or called there, through the boundary every UI action shares;
    // a failed action republishes what it left.
    template <typename Action> HRESULT RunUiThreadAction(Action&& action) noexcept
    {
        return ContainAccessibilityUiAction(std::forward<Action>(action),
                                            [this]() noexcept
        {
            if (ControlHost* const host = ResolveHost())
                RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
        });
    }
    HRESULT ExecuteUiThreadAction(AccessibilityUiActionRequest& request);
    [[nodiscard]] bool IsCurrentThreadWindowThread() const noexcept;
    HRESULT ChangeSelection(AccessibilityUiActionKind kind) noexcept;
    HRESULT DispatchActionToWindowThread(AccessibilityUiActionRequest& request) const noexcept;
    HRESULT DispatchVisualLineExpansionToWindowThread(size_t start, size_t end, size_t& outStart, size_t& outEnd, const PinnedRangeText& expectedText) noexcept;
    HRESULT DispatchLineMovementToWindowThread(
        size_t start, size_t end, int count, size_t& outStart, size_t& outEnd, int& outMoved, const PinnedRangeText& expectedText) noexcept;
    HRESULT DispatchEndpointLineMovementToWindowThread(size_t start,
                                                       size_t end,
                                                       TextPatternRangeEndpoint endpoint,
                                                       int count,
                                                       size_t& outStart,
                                                       size_t& outEnd,
                                                       int& outMoved,
                                                       const PinnedRangeText& expectedText) noexcept;
    HRESULT DispatchBoundingRectanglesToWindowThread(size_t start, size_t end, std::vector<D2D1_RECT_F>& outBoundsDip, float& outDipToPixelScale) noexcept;
    [[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureSnapshot() const noexcept;
    [[nodiscard]] ControlHost* ResolveHost() const noexcept;
    [[nodiscard]] const Control* ResolveControl() const noexcept;
    [[nodiscard]] Control* ResolveMutableControl() const noexcept;
    // The range's text in its current snapshot, without a copy; read it only while the result is alive (PinnedRangeText).
    [[nodiscard]] PinnedRangeText ResolveText() const noexcept;
    [[nodiscard]] bool HasTextOverride() const noexcept
    {
        return _textOverride.owner != nullptr;
    }
    [[nodiscard]] std::wstring ResolveControlText(const Control* control) const;
    [[nodiscard]] TextRangeSpan ClampCurrentRange(size_t textLength) const noexcept;
    [[nodiscard]] size_t SemanticEnclosing(const AccessibilityControlNavigationSnapshot& record, TextRangeSpan range) const noexcept;
    [[nodiscard]] ITextRangeProvider* CreateRange(size_t start, size_t end) const noexcept;
    HRESULT CommitDispatchedRange(size_t expectedStart, size_t expectedEnd, size_t resultStart, size_t resultEnd, std::wstring_view expectedText) noexcept;

    std::atomic<ULONG> _referenceCount{1u};
    WindowHostAccessibilityTarget* _target = nullptr;
    HWND _hwnd                             = nullptr;
    std::shared_ptr<const AccessibilitySnapshot> _snapshot;
    // A composition or conversion-target range reads the field's text as it was when the range was created: one copy made then
    // (CopyRangeTextOverride), which this member owns for the range's life, never the snapshot it came from. Immutable once
    // constructed and shared by clones; a null owner means no override.
    PinnedRangeText _textOverride{};
    std::optional<std::vector<D2D1_RECT_F>> _boundsOverrideDip;
    std::weak_ptr<const RichText::SemanticDocument> _semanticDocument;
    size_t _semanticElement = RichText::MarkdownNoNode;
    ControlPath _path{};
    size_t _rangeStart                     = 0u;
    size_t _rangeEnd                       = 0u;
    AccessibilityControlIdentity _identity = CaptureElementIdentity(_target, _snapshot, _path, AccessibilityFragmentKind::Control);
};

// Only embedded providers compare against the snapshot they were created with (lifetime guard, runtime id); a
// window-host provider always reads the current snapshot. UI Automation keeps event providers alive while a client
// listens, so pinning an O(controls) snapshot in each window-host provider would accumulate until the window closes.
[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureProviderCreationSnapshot(WindowHostAccessibilityTarget* target, HWND hwnd) noexcept
{
    return target && target->embedded ? CaptureAccessibilitySnapshot(target, hwnd) : nullptr;
}

class AccessibilityProvider final : public IRawElementProviderSimple,
                                    public IRawElementProviderFragment,
                                    public IRawElementProviderFragmentRoot,
                                    public IInvokeProvider,
                                    public ITextEditProvider,
                                    public ITextProvider2,
                                    public ITableProvider,
                                    public IToggleProvider,
                                    public IValueProvider,
                                    public IRangeValueProvider,
                                    public ISelectionProvider,
                                    public IGridProvider,
                                    public ISelectionItemProvider,
                                    public IExpandCollapseProvider,
                                    public IGridItemProvider,
                                    public ITableItemProvider,
                                    public IScrollItemProvider
{
    Failure::ObjectLifetime _failureLifetime;

public:
    struct TreeItemTag
    {
    };

    struct GridHeaderTag
    {
    };

    struct EventTag
    {
    };

    // UIA may retain an event sender after delivery. Identity is enough to guard its current
    // properties; retaining a creation snapshot here would keep every prepared row source alive.
    AccessibilityProvider(WindowHostAccessibilityTarget* target,
                          const ControlPath& path,
                          const AccessibilityControlIdentity& identity,
                          EventTag,
                          AccessibilityFragmentKind kind = AccessibilityFragmentKind::Control) noexcept
        : _target(target),
          _path(path),
          _kind(kind),
          _identity(identity)
    {
    }

    // Root identity follows the retained target, not an initial control path. Root guards only read the
    // current snapshot; holding its creation snapshot would pin a superseded complete row graph forever.
    AccessibilityProvider(WindowHostAccessibilityTarget* target, HWND hwnd) noexcept : _target(target), _hwnd(hwnd)
    {
    }

    // Whether this element's control is gone for its clients (see CaptureSnapshot), as a window's cached root is once the
    // control it stood for no longer collapses into it.
    [[nodiscard]] bool IsElementGone() const noexcept
    {
        return ! CaptureSnapshot();
    }

    [[nodiscard]] bool HasControlIdentity(const AccessibilityControlNavigationSnapshot& record) const noexcept
    {
        return HasControlIdentity(CaptureControlIdentity(record));
    }

    [[nodiscard]] bool HasControlIdentity(const AccessibilityControlIdentity& identity) const noexcept
    {
        return SameControlIdentity(_identity, identity);
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(AccessibilityFragmentKind::Control)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path, AccessibilityFragmentKind kind) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(kind)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path, uint64_t treeItemId, TreeItemTag) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(AccessibilityFragmentKind::TreeItem),
          _treeItemId(treeItemId)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target,
                          HWND hwnd,
                          const ControlPath& path,
                          uint64_t treeItemId,
                          const AccessibilityControlIdentity& identity,
                          TreeItemTag,
                          EventTag) noexcept
        : _target(target),
          _hwnd(hwnd),
          _path(path),
          _kind(AccessibilityFragmentKind::TreeItem),
          _treeItemId(treeItemId),
          _identity(identity)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target, HWND hwnd, const ControlPath& path, size_t gridColumnIndex, GridHeaderTag) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(AccessibilityFragmentKind::GridHeader),
          _gridColumnIndex(gridColumnIndex)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target,
                          HWND hwnd,
                          const ControlPath& path,
                          uint64_t gridRowId,
                          AccessibilityFragmentKind kind,
                          uint64_t gridModelAssignmentGeneration) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(kind),
          _gridRowId(gridRowId),
          _gridModelAssignmentGeneration(gridModelAssignmentGeneration)
    {
    }

    AccessibilityProvider(WindowHostAccessibilityTarget* target,
                          HWND hwnd,
                          const ControlPath& path,
                          uint64_t gridRowId,
                          size_t gridColumnIndex,
                          const IGridModel* gridModelIdentity,
                          uint64_t gridModelAssignmentGeneration) noexcept
        : _target(target),
          _hwnd(hwnd),
          _snapshot(CaptureProviderCreationSnapshot(target, hwnd)),
          _path(path),
          _kind(AccessibilityFragmentKind::GridCell),
          _gridRowId(gridRowId),
          _gridColumnIndex(gridColumnIndex),
          _gridModelIdentity(gridModelIdentity),
          _gridModelAssignmentGeneration(gridModelAssignmentGeneration)
    {
    }

    AccessibilityProvider(const AccessibilityProvider&)            = delete;
    AccessibilityProvider& operator=(const AccessibilityProvider&) = delete;
    AccessibilityProvider(AccessibilityProvider&&)                 = delete;
    AccessibilityProvider& operator=(AccessibilityProvider&&)      = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) noexcept override;
    ULONG STDMETHODCALLTYPE AddRef() noexcept override;
    ULONG STDMETHODCALLTYPE Release() noexcept override;

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* outOptions) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID patternId, IUnknown** outProvider) noexcept override;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID propertyId, VARIANT* outValue) noexcept override;
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** outProvider) noexcept override;
    HRESULT STDMETHODCALLTYPE GetItem(int row, int column, IRawElementProviderSimple** outProvider) noexcept override;
    HRESULT STDMETHODCALLTYPE get_RowCount(int* outCount) noexcept override;
    HRESULT STDMETHODCALLTYPE get_ColumnCount(int* outCount) noexcept override;

    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction, IRawElementProviderFragment** outProvider) noexcept override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** outRuntimeId) noexcept override;
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* outRect) noexcept override;
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** outRoots) noexcept override;
    HRESULT STDMETHODCALLTYPE SetFocus() noexcept override;
    HRESULT STDMETHODCALLTYPE get_FragmentRoot(IRawElementProviderFragmentRoot** outRoot) noexcept override;

    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** outProvider) noexcept override;
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** outProvider) noexcept override;

    HRESULT STDMETHODCALLTYPE Invoke() noexcept override;
    HRESULT STDMETHODCALLTYPE Toggle() noexcept override;
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* outState) noexcept override;
    HRESULT STDMETHODCALLTYPE GetVisibleRanges(SAFEARRAY** outRanges) noexcept override;
    HRESULT STDMETHODCALLTYPE RangeFromChild(IRawElementProviderSimple* childElement, ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE RangeFromPoint(UiaPoint point, ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE get_DocumentRange(ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE get_SupportedTextSelection(SupportedTextSelection* outSupportedSelection) noexcept override;
    HRESULT STDMETHODCALLTYPE GetActiveComposition(ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE GetConversionTarget(ITextRangeProvider** outRange) noexcept override;
    HRESULT STDMETHODCALLTYPE GetCaretRange(BOOL* active, ITextRangeProvider** range) noexcept override;
    HRESULT STDMETHODCALLTYPE RangeFromAnnotation(IRawElementProviderSimple* annotation, ITextRangeProvider** range) noexcept override;
    HRESULT STDMETHODCALLTYPE SetValue(LPCWSTR value) noexcept override;
    HRESULT STDMETHODCALLTYPE SetValue(double value) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* outValue) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Value(double* outValue) noexcept override;
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* outReadOnly) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Maximum(double* outMaximum) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Minimum(double* outMinimum) noexcept override;
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* outLargeChange) noexcept override;
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* outSmallChange) noexcept override;
    HRESULT STDMETHODCALLTYPE GetSelection(SAFEARRAY** outSelection) noexcept override;
    HRESULT STDMETHODCALLTYPE get_CanSelectMultiple(BOOL* outCanSelectMultiple) noexcept override;
    HRESULT STDMETHODCALLTYPE get_IsSelectionRequired(BOOL* outIsSelectionRequired) noexcept override;
    HRESULT STDMETHODCALLTYPE GetRowHeaders(SAFEARRAY** outRowHeaders) noexcept override;
    HRESULT STDMETHODCALLTYPE GetColumnHeaders(SAFEARRAY** outColumnHeaders) noexcept override;
    HRESULT STDMETHODCALLTYPE get_RowOrColumnMajor(RowOrColumnMajor* outRowOrColumnMajor) noexcept override;
    HRESULT STDMETHODCALLTYPE Select() noexcept override;
    HRESULT STDMETHODCALLTYPE AddToSelection() noexcept override;
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() noexcept override;
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* outSelected) noexcept override;
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(IRawElementProviderSimple** outContainer) noexcept override;
    HRESULT STDMETHODCALLTYPE Expand() noexcept override;
    HRESULT STDMETHODCALLTYPE Collapse() noexcept override;
    HRESULT STDMETHODCALLTYPE get_ExpandCollapseState(ExpandCollapseState* outState) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Row(int* outRow) noexcept override;
    HRESULT STDMETHODCALLTYPE get_Column(int* outColumn) noexcept override;
    HRESULT STDMETHODCALLTYPE get_RowSpan(int* outRowSpan) noexcept override;
    HRESULT STDMETHODCALLTYPE get_ColumnSpan(int* outColumnSpan) noexcept override;
    HRESULT STDMETHODCALLTYPE get_ContainingGrid(IRawElementProviderSimple** outContainingGrid) noexcept override;
    HRESULT STDMETHODCALLTYPE GetRowHeaderItems(SAFEARRAY** outRowHeaderItems) noexcept override;
    HRESULT STDMETHODCALLTYPE GetColumnHeaderItems(SAFEARRAY** outColumnHeaderItems) noexcept override;
    HRESULT STDMETHODCALLTYPE ScrollIntoView() noexcept override;
    // An action dispatched to the window's thread, through the one boundary below.
    HRESULT RunUiThreadAction(AccessibilityUiActionRequest& request) noexcept
    {
        return RunUiThreadAction([&] { return ExecuteUiThreadAction(request); });
    }

private:
    // An action run on the window's thread, dispatched there or called there, through the boundary every UI action shares;
    // a failed action republishes what it left.
    template <typename Action> HRESULT RunUiThreadAction(Action&& action) noexcept
    {
        return ContainAccessibilityUiAction(std::forward<Action>(action),
                                            [this]() noexcept
        {
            if (ControlHost* const host = ResolveHost())
                RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
        });
    }
    HRESULT ExecuteUiThreadAction(AccessibilityUiActionRequest& request);
    [[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> CaptureSnapshot() const noexcept;
    [[nodiscard]] ControlHost* ResolveHost() const noexcept;
    [[nodiscard]] const Control* ResolveRootControl() const noexcept;
    [[nodiscard]] bool ResolveControlPath(ControlPath& outPath) const noexcept;
    [[nodiscard]] const Control* ResolveControl() const noexcept;
    [[nodiscard]] Control* ResolveMutableControl() const noexcept;
    [[nodiscard]] const Tree* ResolveTreeControl() const noexcept;
    [[nodiscard]] Tree* ResolveMutableTreeControl() const noexcept;
    [[nodiscard]] const Grid* ResolveGridControl() const noexcept;
    [[nodiscard]] Grid* ResolveMutableGridControl() const noexcept;
    [[nodiscard]] bool ResolveTreeVisibleIndex(size_t& outVisibleIndex) const noexcept;
    [[nodiscard]] bool ResolveTreeItemData(TreeItemData& outItem) const noexcept;
    [[nodiscard]] bool ResolveGridRowIndex(size_t& outRowIndex) const noexcept;
    [[nodiscard]] bool ResolveGridCellData(size_t& outRowIndex, size_t& outColumnIndex, GridCellData& outCellData) const noexcept;
    [[nodiscard]] AccessibilityPatternQueryResult QueryPattern(AccessibilityPatternKind patternKind) noexcept;
    template <typename TInterface, typename TProvider, typename... Args> [[nodiscard]] TInterface* MakeProvider(Args&&... args) const noexcept
    {
        WindowHostAccessibilityTarget* target = AddRefTarget();
        auto* provider                        = new (std::nothrow) TProvider(target, std::forward<Args>(args)...);
        if (! provider && target)
        {
            static_cast<void>(target->Release());
        }
        return provider ? static_cast<TInterface*>(provider) : nullptr;
    }
    template <typename TInterface, typename TProvider, typename... Args>
    [[nodiscard]] TInterface* MakeIdentifiedProvider(const AccessibilityControlIdentity& expectedIdentity, Args&&... args) const noexcept
    {
        HoldAccessibilityPeerCreationForTest(_hwnd);
        if (expectedIdentity.value == 0u)
            return nullptr; // Only a canonical host root may have no control identity.
        auto* provider = MakeProvider<TInterface, TProvider>(std::forward<Args>(args)...);
        if (provider && ! static_cast<TProvider*>(provider)->HasControlIdentity(expectedIdentity))
        {
            static_cast<void>(provider->Release());
            return nullptr;
        }
        return provider;
    }
    [[nodiscard]] IRawElementProviderFragmentRoot* CreateRootProvider(const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateRootFragmentProvider(const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateControlProvider(const ControlPath& path, const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateTextFieldPasswordRevealButtonProvider(const ControlPath& path,
                                                                                           const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateTreeItemProvider(const ControlPath& path,
                                                                      uint64_t itemId,
                                                                      const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateTabItemProvider(const ControlPath& path,
                                                                     uint64_t tabId,
                                                                     const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateGridHeaderProvider(const ControlPath& path,
                                                                        size_t columnIndex,
                                                                        const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateGridRowProvider(const AccessibilitySnapshot& sourceSnapshot,
                                                                     const ControlPath& path,
                                                                     uint64_t rowId,
                                                                     const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateGridCellProvider(const AccessibilitySnapshot& sourceSnapshot,
                                                                      const ControlPath& path,
                                                                      uint64_t rowId,
                                                                      size_t columnIndex,
                                                                      const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] IRawElementProviderFragment* CreateProviderFromNavigationTarget(const AccessibilitySnapshot& sourceSnapshot,
                                                                                  const AccessibilityNavigationTarget& navigationTarget,
                                                                                  const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] ITextRangeProvider* CreateTextRangeProvider(const ControlPath& path,
                                                              size_t start,
                                                              size_t end,
                                                              const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] ITextRangeProvider* CreateTextRangeProvider(const ControlPath& path,
                                                              size_t start,
                                                              size_t end,
                                                              std::vector<D2D1_RECT_F> boundsOverrideDip,
                                                              const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] ITextRangeProvider* CreateTextRangeProvider(
        const ControlPath& path, size_t start, size_t end, PinnedRangeText textOverride, const AccessibilityControlIdentity& expectedIdentity) noexcept;
    [[nodiscard]] ITextRangeProvider* CreateTextDocumentRangeProvider(const AccessibilityControlNavigationSnapshot& record) noexcept;
    [[nodiscard]] WindowHostAccessibilityTarget* AddRefTarget() const noexcept;
    [[nodiscard]] bool IsCurrentThreadWindowThread() const noexcept;
    HRESULT DispatchActionToWindowThread(AccessibilityUiActionRequest& request) noexcept;
    [[nodiscard]] HRESULT ValidateActionEnabled() const noexcept;
    HRESULT ExecuteSetFocusOnWindowThread();
    HRESULT ExecuteInvokeOnWindowThread();
    HRESULT ExecuteToggleOnWindowThread();
    HRESULT ExecuteSetStringValueOnWindowThread(LPCWSTR value);
    HRESULT ExecuteSetRangeValueOnWindowThread(double value);
    HRESULT ExecuteResolveTextRangeFromPointOnWindowThread(UiaPoint point, size_t& outCaretIndex, size_t& outTextLength);
    HRESULT ExecuteSelectOnWindowThread();
    HRESULT ExecuteAddToSelectionOnWindowThread();
    HRESULT ExecuteRemoveFromSelectionOnWindowThread();
    HRESULT ExecuteRadioSelectionOnWindowThread(AccessibilityUiActionKind kind);
    HRESULT ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind kind);
    HRESULT ExecuteExpandOnWindowThread(bool expanded);
    HRESULT ExecuteGetGridItemOnWindowThread(AccessibilityUiActionRequest& request);
    HRESULT ExecuteScrollIntoViewOnWindowThread();
    // Scrolls a grid row, and a cell's column, into the grid's viewport.
    HRESULT RevealGridItemOnWindowThread(bool includeColumn);

    std::atomic<ULONG> _referenceCount{1u};
    WindowHostAccessibilityTarget* _target = nullptr;
    HWND _hwnd                             = nullptr;
    std::shared_ptr<const AccessibilitySnapshot> _snapshot;
    ControlPath _path{};
    AccessibilityFragmentKind _kind         = AccessibilityFragmentKind::Root;
    uint64_t _treeItemId                    = 0u;
    uint64_t _gridRowId                     = 0u;
    size_t _gridColumnIndex                 = 0u;
    AccessibilityControlIdentity _identity  = CaptureElementIdentity(_target, _snapshot, _path, _kind);
    const IGridModel* _gridModelIdentity    = nullptr;
    uint64_t _gridModelAssignmentGeneration = 0u;
};

[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> AcquireCanonicalRootProvider(WindowHostAccessibilityTarget* target) noexcept
{
    const Failure::Scope failureScope;
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> root;
    if (! target)
    {
        return root;
    }

    const bool firstRequest = ! target->providerRequested.exchange(true, std::memory_order_acq_rel);
    if (! target->embedded && target->threadId == GetCurrentThreadId())
    {
        // Marks left dormant while nobody listened (NoteAccessibilityRecordChange) now have a client. Wake them before the
        // flush: if it cannot publish, the next mark still requests one instead of waiting for an owner-thread query. A first
        // request off the owner thread cannot happen (CreateWindowHostAccessibilityProvider marshals to the owner, and every
        // other caller holds a provider already), and the marks are confined to the owner thread.
        if (firstRequest)
            if (ControlHost* const owner = target->ResolveHost())
                if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*owner))
                    marks->dormant = false;
        // A flush that cannot finish (a throwing model getter, allocation failure, or state that changes during every
        // attempt) keeps the last coherent snapshot published. The root reads the published snapshot at each call, so it
        // still answers from that snapshot; the next state change or queued flush publishes again.
        FlushForClientRequest(*target);
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> cached;
    {
        const std::scoped_lock cacheLock(target->providerMutex);
        cached = target->rootProvider;
    }
    const bool cachedGone = cached && ! target->embedded && static_cast<AccessibilityProvider*>(cached.get())->IsElementGone();
    const std::scoped_lock accessibilityLock(target->providerMutex);
    // Retirement clears host before taking this cache lock. A query that held
    // an earlier live snapshot must not recreate a target/root ownership cycle
    // after the owner moved the canonical provider out for disconnection.
    if (! target->host.load(std::memory_order_acquire) || (target->embedded && target->rootLifetime.expired()))
        return root;
    // A cached root that stood for a control no longer collapsed into the window is gone for the clients that hold it; a
    // newly acquiring client gets a fresh root, which stands for what the window shows now.
    if (cachedGone && target->rootProvider.get() == cached.get())
        target->rootProvider.reset();
    if (! target->rootProvider)
    {
        static_cast<void>(target->AddRef());
        auto* provider = new (std::nothrow) AccessibilityProvider(target, target->hwnd);
        if (! provider)
        {
            static_cast<void>(target->Release());
            return root;
        }

        // The target-owned cache retains the sole canonical root identity. Every root
        // path QIs/AddRefs this object instead of constructing an equivalent provider.
        target->rootProvider.attach(static_cast<IRawElementProviderSimple*>(provider));
    }

    static_cast<void>(target->rootProvider.query_to(root.put()));
    return root;
}

// The element of the control at `path`, as a client reaches it. When the published snapshot's collapsed semantic root stands for
// that control, the element is the window's canonical root element and no other: the control has no second element, so what
// reports through it (an event, a selection container, a containing grid, the enclosing element of a text range) is one that
// UI Automation reaches from the window. Otherwise it is a provider of its own, which takes a reference of `target` (borrowed
// here). Null when out of memory.
[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderSimple> CreateControlElement(WindowHostAccessibilityTarget* target,
                                                                                   HWND hwnd,
                                                                                   const ControlPath& path) noexcept
{
    const Failure::Scope failureScope;
    wil::com_ptr_nothrow<IRawElementProviderSimple> element;
    if (! target)
    {
        return element;
    }

    const auto snapshot = target->snapshot.load(std::memory_order_acquire);
    if (snapshot && SnapshotPathIsCollapsedSemanticRoot(*snapshot, path))
    {
        if (const auto root = AcquireCanonicalRootProvider(target))
        {
            static_cast<void>(root.query_to(element.put()));
        }
        return element;
    }

    static_cast<void>(target->AddRef());
    auto* provider = new (std::nothrow) AccessibilityProvider(target, hwnd, path);
    if (! provider)
    {
        static_cast<void>(target->Release());
        return element;
    }

    element.attach(static_cast<IRawElementProviderSimple*>(provider));
    return element;
}

[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderSimple> CreateControlElement(WindowHostAccessibilityTarget* target,
                                                                                   HWND hwnd,
                                                                                   const ControlPath& path,
                                                                                   const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    const Failure::Scope failureScope;
    HoldAccessibilityPeerCreationForTest(hwnd);
    auto element = CreateControlElement(target, hwnd, path);
    if (element && ! static_cast<AccessibilityProvider*>(element.get())->HasControlIdentity(expectedIdentity))
        element.reset();
    return element;
}

[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderSimple> CreateControlEventElement(WindowHostAccessibilityTarget& target,
                                                                                        const AccessibilityControlNavigationSnapshot& record) noexcept
{
    const Failure::Scope failureScope;
    if (! target.embedded)
        return CreateControlElement(&target, target.hwnd, record.path, CaptureControlIdentity(record));
    static_cast<void>(target.AddRef());
    auto* provider = new (std::nothrow) AccessibilityProvider(&target, record.path, CaptureControlIdentity(record), AccessibilityProvider::EventTag{});
    wil::com_ptr_nothrow<IRawElementProviderSimple> element;
    if (provider)
        element.attach(provider);
    else
        static_cast<void>(target.Release());
    return element;
}

[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderSimple> CreateFragmentEventElement(WindowHostAccessibilityTarget& target,
                                                                                         const AccessibilityControlNavigationSnapshot& record,
                                                                                         AccessibilityFragmentKind kind) noexcept
{
    if (kind == AccessibilityFragmentKind::Control)
        return CreateControlEventElement(target, record);
    const Failure::Scope failureScope;
    if (! target.embedded)
    {
        HoldAccessibilityPeerCreationForTest(target.hwnd);
        static_cast<void>(target.AddRef());
        auto* provider = new (std::nothrow) AccessibilityProvider(&target, target.hwnd, record.path, kind);
        wil::com_ptr_nothrow<IRawElementProviderSimple> element;
        if (! provider)
        {
            static_cast<void>(target.Release());
            return element;
        }
        element.attach(static_cast<IRawElementProviderSimple*>(provider));
        if (! provider->HasControlIdentity(CaptureControlIdentity(record)))
            element.reset();
        return element;
    }
    static_cast<void>(target.AddRef());
    auto* provider = new (std::nothrow) AccessibilityProvider(&target, record.path, CaptureControlIdentity(record), AccessibilityProvider::EventTag{}, kind);
    wil::com_ptr_nothrow<IRawElementProviderSimple> element;
    if (provider)
        element.attach(provider);
    else
        static_cast<void>(target.Release());
    return element;
}

wil::com_ptr_nothrow<IRawElementProviderSimple> CreateFirstAnnotation(WindowHostAccessibilityTarget* target,
                                                                      HWND hwnd,
                                                                      const AccessibilityControlNavigationSnapshot& record) noexcept;
#include "DxUi.RichAccessibility.h"
#include "DxUi.RichAnnotations.h"

size_t AccessibilityTextRangeProvider::SemanticEnclosing(const AccessibilityControlNavigationSnapshot& record, TextRangeSpan range) const noexcept
{
    if (_semanticDocument.lock() == record.RichSemantic() && _semanticElement < record.RichSemantic()->Elements().size())
    {
        const auto source = record.RichSemantic()->Elements()[_semanticElement].source;
        if (source.first == range.start && source.last == range.end)
            return _semanticElement;
    }
    return EnclosingSemanticElement(*record.RichSemantic(), range);
}

HRESULT AccessibilityTextRangeProvider::QueryInterface(REFIID riid, void** ppvObject) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! ppvObject)
    {
        return E_POINTER;
    }

    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(ITextRangeProvider))
    {
        *ppvObject = static_cast<ITextRangeProvider*>(this);
        AddRef();
        return S_OK;
    }

    return E_NOINTERFACE;
}

ULONG AccessibilityTextRangeProvider::AddRef() noexcept
{
    return _referenceCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

ULONG AccessibilityTextRangeProvider::Release() noexcept
{
    const ULONG remaining = _referenceCount.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    if (remaining == 0u)
    {
        const Failure::Scope retirementScope{std::nothrow};
        if (_target)
        {
            static_cast<void>(_target->Release());
            _target = nullptr;
        }
        delete this;
    }
    return remaining;
}

HRESULT AccessibilityTextRangeProvider::Clone(ITextRangeProvider** outClone) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outClone)
        *outClone = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    if (! outClone)
    {
        return E_POINTER;
    }

    *outClone = CreateRange(_rangeStart, _rangeEnd);
    if (*outClone)
    {
        auto* clone              = static_cast<AccessibilityTextRangeProvider*>(*outClone);
        clone->_semanticDocument = _semanticDocument;
        clone->_semanticElement  = _semanticElement;
    }
    return *outClone ? S_OK : E_OUTOFMEMORY;
}

HRESULT AccessibilityTextRangeProvider::Compare(ITextRangeProvider* range, BOOL* outSame) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outSame)
        *outSame = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outSame)
    {
        return E_POINTER;
    }

    const auto* other = dynamic_cast<AccessibilityTextRangeProvider*>(range);
    if (! other)
        return E_INVALIDARG;
    if (! other->CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    *outSame = (other && _target == other->_target && _hwnd == other->_hwnd && AreControlPathsEqual(_path, other->_path) && _rangeStart == other->_rangeStart &&
                _rangeEnd == other->_rangeEnd)
                   ? TRUE
                   : FALSE;
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::CompareEndpoints(TextPatternRangeEndpoint endpoint,
                                                         ITextRangeProvider* targetRange,
                                                         TextPatternRangeEndpoint targetEndpoint,
                                                         int* outResult) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outResult)
        *outResult = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outResult)
    {
        return E_POINTER;
    }
    if (! targetRange)
    {
        return E_INVALIDARG;
    }

    const auto* other = dynamic_cast<AccessibilityTextRangeProvider*>(targetRange);
    if ((endpoint != TextPatternRangeEndpoint_Start && endpoint != TextPatternRangeEndpoint_End) ||
        (targetEndpoint != TextPatternRangeEndpoint_Start && targetEndpoint != TextPatternRangeEndpoint_End) || ! other || _target != other->_target ||
        _hwnd != other->_hwnd || ! AreControlPathsEqual(_path, other->_path) || ! SameControlIdentity(_identity, other->_identity))
    {
        return E_INVALIDARG;
    }
    if (! other->CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;

    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    const size_t textLength        = ResolveText().text.size();
    const TextRangeSpan range      = ClampCurrentRange(textLength);
    const TextRangeSpan otherRange = other->ClampCurrentRange(textLength);
    const size_t position          = GetTextRangeEndpointPosition(range, endpoint);
    const size_t targetPosition    = GetTextRangeEndpointPosition(otherRange, targetEndpoint);

    *outResult = position < targetPosition ? -1 : (position > targetPosition ? 1 : 0);
    return S_OK;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

// Attribute values borrow the immutable snapshot. Comparing runs therefore
// allocates no BSTR; only the final COM result owns a string.
struct RichSourceAttribute
{
    VARTYPE type  = VT_EMPTY;
    double number = 0.0;
    std::wstring_view text;
    bool operator==(const RichSourceAttribute&) const noexcept = default;
};
[[nodiscard]] RichSourceAttribute SourceAttribute(const AccessibilityControlNavigationSnapshot& record,
                                                  const RichText::StyleRun& run,
                                                  TEXTATTRIBUTEID id) noexcept
{
    const auto flags = run.flags;
    switch (id)
    {
        case UIA_IsReadOnlyAttributeId: return {VT_BOOL, record.controlValueReadOnly || ! record.controlEnabled ? 1.0 : 0.0};
        case UIA_IsItalicAttributeId: return {VT_BOOL, (flags & RichText::Italic) ? 1.0 : 0.0};
        case UIA_IsSuperscriptAttributeId: return {VT_BOOL, (flags & RichText::Superscript) ? 1.0 : 0.0};
        case UIA_IsSubscriptAttributeId: return {VT_BOOL, (flags & RichText::Subscript) ? 1.0 : 0.0};
        case UIA_FontWeightAttributeId: return {VT_I4, (flags & RichText::Bold) ? 700.0 : run.heading ? 600.0 : 400.0};
        case UIA_UnderlineStyleAttributeId:
        {
            const auto& ranges   = record.Text().controlRichText->underlinedLinks;
            const auto found     = std::lower_bound(ranges.begin(), ranges.end(), run.start, [](const auto& range, auto start) { return range.last <= start; });
            const bool underline = (flags & RichText::Underline) || ((flags & RichText::Link) && found != ranges.end() && found->first <= run.start);
            return {VT_I4, static_cast<double>(underline ? TextDecorationLineStyle_Single : TextDecorationLineStyle_None)};
        }
        case UIA_StrikethroughStyleAttributeId:
            return {VT_I4, static_cast<double>((flags & RichText::Strike) ? TextDecorationLineStyle_Single : TextDecorationLineStyle_None)};
        case UIA_StyleIdAttributeId: return {VT_I4, run.heading ? StyleId_Heading1 + static_cast<double>(run.heading - 1u) : StyleId_Normal};
        case UIA_FontNameAttributeId:
            return {VT_BSTR, 0.0, (flags & RichText::Code) ? record.Text().controlRichText->codeFont : record.Text().controlRichText->bodyFont};
        case UIA_FontSizeAttributeId:
        {
            const auto scale = flags & (RichText::Superscript | RichText::Subscript) ? .75 : 1.0;
            if (run.heading && record.Text().controlRichText->headingFontSizeDip[run.heading - 1u] > 0.0f)
                return {VT_R8, scale * static_cast<double>(record.Text().controlRichText->headingFontSizeDip[run.heading - 1u]) * 72.0 / 96.0};
            return {VT_R8,
                    scale * ((flags & RichText::Code) ? record.Text().controlRichText->codeFontSizePoints : record.Text().controlRichText->fontSizePoints) *
                        (run.heading ? (1.0 + record.Text().controlRichText->headingScaleStep * static_cast<double>(7u - run.heading)) : 1.0)};
        }
        default: return {};
    }
}
[[nodiscard]] size_t SourceFormatIndex(const AccessibilityControlNavigationSnapshot& record, size_t offset) noexcept
{
    const auto runs     = record.Text().controlRichText->SourceFormats();
    const auto position = std::min(offset, record.Text().controlAccessibleText.empty() ? 0u : record.Text().controlAccessibleText.size() - 1u);
    const auto found    = std::lower_bound(runs.begin(), runs.end(), position, [](const auto& run, auto value) { return run.start + run.length <= value; });
    return static_cast<size_t>(found - runs.begin());
}
[[nodiscard]] RichText::StyleRun SourceFormatAt(const AccessibilityControlNavigationSnapshot& record, size_t offset) noexcept
{
    const auto runs  = record.Text().controlRichText->SourceFormats();
    const auto index = SourceFormatIndex(record, offset);
    return index < runs.size() ? runs[index] : RichText::StyleRun{};
}
HRESULT SetSourceAttribute(VARIANT* result, const RichSourceAttribute& value) noexcept
{
    switch (value.type)
    {
        case VT_BOOL: *result = VariantFromBool(value.number != 0.0); return S_OK;
        case VT_I4: *result = VariantFromInt(static_cast<int>(value.number)); return S_OK;
        case VT_R8: *result = VariantFromDouble(value.number); return S_OK;
        case VT_BSTR: return SetVariantFromString(result, value.text);
        default: result->vt = VT_UNKNOWN; return InvokeNativeUia(UiaGetReservedNotSupportedValue, &result->punkVal);
    }
}
[[nodiscard]] bool MatchesSourceAttribute(const RichSourceAttribute& expected, const VARIANT& value) noexcept
{
    if (expected.type != value.vt)
        return false;
    switch (value.vt)
    {
        case VT_BOOL: return (value.boolVal != VARIANT_FALSE) == (expected.number != 0.0);
        case VT_I4: return expected.number == value.lVal;
        case VT_R8: return expected.number == value.dblVal;
        case VT_BSTR: return expected.text == std::wstring_view(value.bstrVal ? value.bstrVal : L"", SysStringLen(value.bstrVal));
        default: return false;
    }
}
// Format navigation is bounded by prepared run count, including INT_MIN. It
// never reparses or asks the owner to create layout on an accessibility call.
[[nodiscard]] TextRangeUnitMoveResult MoveSourceFormat(const AccessibilityControlNavigationSnapshot& record,
                                                       size_t position,
                                                       int count,
                                                       bool nondegenerate = false) noexcept
{
    const auto runs = record.Text().controlRichText->SourceFormats();
    if (runs.empty() || count == 0)
        return {position, 0};
    size_t index         = position == record.Text().controlAccessibleText.size() && ! nondegenerate ? runs.size() : SourceFormatIndex(record, position);
    const size_t maximum = nondegenerate ? runs.size() - 1u : runs.size();
    index                = std::min(index, maximum);
    // Moving an endpoint backwards from inside a unit first reaches that
    // unit's start. Nondegenerate Move normalizes to a whole unit first.
    if (count < 0 && ! nondegenerate && index < runs.size() && position > runs[index].start)
        ++index;
    const auto step   = count > 0 ? std::min(static_cast<uint64_t>(count), static_cast<uint64_t>(maximum - index))
                                  : std::min(static_cast<uint64_t>(-static_cast<int64_t>(count)), static_cast<uint64_t>(index));
    const auto target = count > 0 ? index + static_cast<size_t>(step) : index - static_cast<size_t>(step);
    return {target == runs.size() ? record.Text().controlAccessibleText.size() : runs[target].start,
            count > 0 ? static_cast<int>(step) : -static_cast<int>(step)};
}

HRESULT AccessibilityTextRangeProvider::ExpandToEnclosingUnit(TextUnit unit) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (unit < TextUnit_Character || unit > TextUnit_Document)
        return E_INVALIDARG;
    if (unit == TextUnit_Format)
    {
        const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->HasCurrentRichSemantic())
        {
            const auto format = SourceFormatAt(*record, ClampCurrentRange(record->Text().controlAccessibleText.size()).start);
            _rangeStart       = format.start;
            _rangeEnd         = format.start + format.length;
            _boundsOverrideDip.reset();
            return S_OK;
        }
    }
    const auto startedAt         = std::chrono::steady_clock::now();
    const TextUnit supportedUnit = NormalizeAccessibilityTextUnit(unit);

    if (supportedUnit == TextUnit_Line && ! IsCurrentThreadWindowThread())
    {
        size_t expectedStart = 0u;
        size_t expectedEnd   = 0u;
        size_t rangeStart    = 0u;
        size_t rangeEnd      = 0u;
        size_t textLength    = 0u;
        PinnedRangeText expectedText{};
        {
            const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
            expectedText              = ResolveText();
            const TextRangeSpan range = ClampCurrentRange(expectedText.text.size());
            expectedStart             = _rangeStart;
            expectedEnd               = _rangeEnd;
            rangeStart                = range.start;
            rangeEnd                  = range.end;
            textLength                = expectedText.text.size();
        }

        size_t resultStart = rangeStart;
        size_t resultEnd   = rangeEnd;
        HRESULT hr         = DispatchVisualLineExpansionToWindowThread(rangeStart, rangeEnd, resultStart, resultEnd, expectedText);
        if (SUCCEEDED(hr))
        {
            hr = CommitDispatchedRange(expectedStart, expectedEnd, resultStart, resultEnd, expectedText.text);
        }
        Debug::Perf::Emit(L"dxui.uia.text_range_us",
                          L"expand-line-dispatch",
                          Debug::Perf::ElapsedUs(startedAt),
                          SUCCEEDED(hr) ? resultEnd - resultStart : 0u,
                          textLength,
                          hr);
        return hr;
    }

    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    const PinnedRangeText pinned = ResolveText();
    const std::wstring_view text = pinned.text;
    TextRangeSpan expandedRange{};
    if (supportedUnit == TextUnit_Document)
    {
        expandedRange = TextRangeSpan{0u, text.size()};
    }
    else if (supportedUnit == TextUnit_Character)
    {
        const TextRangeSpan range = ClampCurrentRange(text.size());
        expandedRange             = GetEnclosingTextRangeCharacterSpan(text, range.start);
    }
    else if (supportedUnit == TextUnit_Word)
    {
        const TextRangeSpan range = ClampCurrentRange(text.size());
        expandedRange             = GetEnclosingTextRangeWordSpan(text, range.start);
    }
    else
    {
        const TextRangeSpan range    = ClampCurrentRange(text.size());
        ControlHost* const host      = ResolveHost();
        const Control* const control = ResolveControl();
        expandedRange =
            (host && control)
                ? TryGetEnclosingTextRangeVisualLineSpan(*host, *control, text, range.start).value_or(GetTextRangeLineSpanAtPosition(text, range.start))
                : GetTextRangeLineSpanAtPosition(text, range.start);
    }

    _rangeStart = expandedRange.start;
    _rangeEnd   = expandedRange.end;
    _boundsOverrideDip.reset();
    const wchar_t* detail = supportedUnit == TextUnit_Character ? L"expand-character"
                            : supportedUnit == TextUnit_Word    ? L"expand-word"
                            : supportedUnit == TextUnit_Line    ? L"expand-line"
                                                                : L"expand-document";
    Debug::Perf::Emit(L"dxui.uia.text_range_us", detail, Debug::Perf::ElapsedUs(startedAt), _rangeEnd - _rangeStart, text.size(), S_OK);
    return S_OK;
}

catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::FindAttribute(TEXTATTRIBUTEID attributeId, VARIANT value, BOOL backward, ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRange)
    {
        return E_POINTER;
    }

    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* record = FindControlNavigationRecord(*snapshot, _path);
    if (! record)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (record->HasCurrentRichSemantic())
    {
        if (attributeId == UIA_AnnotationTypesAttributeId)
        {
            if (value.vt != (VT_ARRAY | VT_I4) || ! value.parray || SafeArrayGetDim(value.parray) != 1u)
                return E_INVALIDARG;
            VARTYPE elementType{};
            if (FAILED(SafeArrayGetVartype(value.parray, &elementType)) || elementType != VT_I4)
                return E_INVALIDARG;
            LONG lower{}, upper{};
            RETURN_IF_FAILED(SafeArrayGetLBound(value.parray, 1u, &lower));
            RETURN_IF_FAILED(SafeArrayGetUBound(value.parray, 1u, &upper));
            const auto length = static_cast<int64_t>(upper) - lower + 1;
            if (length < 0 || length > 4)
                return S_OK;
            std::array<LONG, 4u> expected{};
            for (LONG index = 0; index < length; ++index)
            {
                LONG sourceIndex = lower + index;
                RETURN_IF_FAILED(SafeArrayGetElement(value.parray, &sourceIndex, &expected[static_cast<size_t>(index)]));
            }
            std::sort(expected.begin(), expected.begin() + static_cast<ptrdiff_t>(length));
            const auto matches = [&](size_t position) noexcept
            {
                std::array<LONG, 4u> actual{};
                const auto count = AnnotationTypesAt(*record, position, actual);
                return count == static_cast<size_t>(length) && std::equal(actual.begin(), actual.begin() + static_cast<ptrdiff_t>(count), expected.begin());
            };
            const auto range = ClampCurrentRange(record->Text().controlAccessibleText.size());
            std::optional<TextRangeSpan> found;
            for (const auto& run : record->Text().controlRichText->annotationTypes)
            {
                const auto first = std::max(range.start, run.source.first), last = std::min(range.end, run.source.last);
                if (first >= last)
                    continue;
                if (matches(first))
                {
                    if (found && found->end == first)
                        found->end = last;
                    else if (! found || backward)
                        found = TextRangeSpan{first, last};
                }
                else if (found && ! backward)
                    break;
            }
            if (record->Text().controlRichText->annotationTypes.empty() && matches(range.start))
                found = range;
            if (range.start == range.end && matches(range.start))
                found = range;
            if (! found)
                return S_OK;
            *outRange = CreateRange(found->start, found->end);
            return *outRange ? S_OK : E_OUTOFMEMORY;
        }
        const auto expected = SourceAttribute(*record, {}, attributeId);
        if (expected.type == VT_EMPTY)
            return UIA_E_NOTSUPPORTED;
        if (value.vt != expected.type)
            return E_INVALIDARG;
        const auto range = ClampCurrentRange(record->Text().controlAccessibleText.size());
        std::optional<TextRangeSpan> found;
        for (const auto& run : record->Text().controlRichText->SourceFormats())
        {
            const auto first = std::max(range.start, run.start), last = std::min(range.end, run.start + run.length);
            if (first >= last)
                continue;
            if (MatchesSourceAttribute(SourceAttribute(*record, run, attributeId), value))
            {
                if (found && found->end == first)
                    found->end = last;
                else if (! found || backward)
                    found = TextRangeSpan{first, last};
            }
            else if (found && ! backward)
                break;
        }
        if (range.start == range.end && MatchesSourceAttribute(SourceAttribute(*record, SourceFormatAt(*record, range.start), attributeId), value))
            found = range;
        if (! found)
            return S_OK;
        *outRange = CreateRange(found->start, found->end);
        return *outRange ? S_OK : E_OUTOFMEMORY;
    }
    if (attributeId != UIA_IsReadOnlyAttributeId)
        return UIA_E_NOTSUPPORTED;
    if (value.vt != VT_BOOL)
        return E_INVALIDARG;
    if ((value.boolVal != VARIANT_FALSE) != (record->controlValueReadOnly || ! record->controlEnabled))
        return S_OK;
    const auto range = ClampCurrentRange(record->Text().controlAccessibleText.size());
    *outRange        = CreateRange(range.start, range.end);
    if (! *outRange)
        return E_OUTOFMEMORY;
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::FindText(BSTR text, BOOL backward, BOOL ignoreCase, ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRange)
    {
        return E_POINTER;
    }

    const std::wstring_view needle(text ? text : L"", SysStringLen(text));
    if (needle.empty() || ! RichText::IsValidSourceUtf16(needle) || needle.size() > static_cast<size_t>(INT_MAX))
        return E_INVALIDARG;
    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* record = FindControlNavigationRecord(*snapshot, _path);
    if (! record)
        return UIA_E_ELEMENTNOTAVAILABLE;
    // Text2 identifies the retained RichText source contract in every view.
    // A semantic snapshot is optional (Source/v0/pending views have none).
    if (! record->controlSupportsText2 && ! RichText::IsValidUtf16(needle))
        return E_INVALIDARG;
    const std::wstring_view source =
        HasTextOverride() && ! record->controlSupportsText2 ? _textOverride.text : std::wstring_view(record->Text().controlAccessibleText);
    const auto range = ClampCurrentRange(source.size());
    size_t first     = range.start;
    size_t last      = range.end;
    // Ordinal Unicode comparison is independent of the user's current locale.
    // Search exact source (including hidden syntax), without returning a match
    // that bisects a supplementary scalar or an original CRLF pair.
    while (last - first >= needle.size())
    {
        if (last - first > static_cast<size_t>(INT_MAX))
            return E_INVALIDARG;
        const int found = FindStringOrdinal(backward ? FIND_FROMEND : FIND_FROMSTART,
                                            source.data() + first,
                                            static_cast<int>(last - first),
                                            needle.data(),
                                            static_cast<int>(needle.size()),
                                            ignoreCase);
        if (found < 0)
            break;
        const size_t start = first + static_cast<size_t>(found);
        const size_t end   = start + needle.size();
        if (! record->controlSupportsText2 || (RichText::IsEditBoundary(source, start) && RichText::IsEditBoundary(source, end)))
        {
            *outRange = CreateRange(start, end);
            return *outRange ? S_OK : E_OUTOFMEMORY;
        }
        if (backward)
            last = end - 1;
        else
            first = start + 1;
    }
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::GetAttributeValue(TEXTATTRIBUTEID attributeId, VARIANT* outValue) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outValue)
        *outValue = {};

    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outValue)
    {
        return E_POINTER;
    }

    VariantInit(outValue);
    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* semanticRecord = FindControlNavigationRecord(*snapshot, _path);
    if (semanticRecord && semanticRecord->HasCurrentRichSemantic())
    {
        const auto range = ClampCurrentRange(semanticRecord->Text().controlAccessibleText.size());
        if (attributeId == UIA_AnnotationTypesAttributeId || attributeId == UIA_AnnotationObjectsAttributeId)
            return AnnotationAttribute(_target, _hwnd, *semanticRecord, range, attributeId, outValue);
        const auto first = SourceAttribute(*semanticRecord, SourceFormatAt(*semanticRecord, range.start), attributeId);
        for (const auto& run : semanticRecord->Text().controlRichText->SourceFormats())
        {
            if (run.start >= range.end)
                break;
            if (run.start + run.length > range.start && SourceAttribute(*semanticRecord, run, attributeId) != first)
            {
                outValue->vt = VT_UNKNOWN;
                return InvokeNativeUia(UiaGetReservedMixedAttributeValue, &outValue->punkVal);
            }
        }
        return SetSourceAttribute(outValue, first);
    }
    if (attributeId == UIA_IsReadOnlyAttributeId)
    {
        const auto* record = FindControlNavigationRecord(*snapshot, _path);
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        *outValue = VariantFromBool(record->controlValueReadOnly || ! record->controlEnabled);
        return S_OK;
    }
    outValue->vt = VT_UNKNOWN;
    return InvokeNativeUia(UiaGetReservedNotSupportedValue, &outValue->punkVal);
}

HRESULT AccessibilityTextRangeProvider::GetBoundingRectangles(SAFEARRAY** outRectangles) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outRectangles)
        *outRectangles = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRectangles)
    {
        return E_POINTER;
    }

    const auto startedAt = std::chrono::steady_clock::now();
    *outRectangles       = nullptr;

    TextRangeSpan range{};
    std::optional<std::vector<D2D1_RECT_F>> boundsOverrideDip;
    size_t textLength = 0u;
    {
        const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
        textLength = ResolveText().text.size();
        range      = ClampCurrentRange(textLength);
        if (_boundsOverrideDip && ! _boundsOverrideDip->empty())
        {
            boundsOverrideDip = _boundsOverrideDip.value();
        }
    }

    if (range.start == range.end)
    {
        const HRESULT hr = SetDoubleArray(outRectangles, {});
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"bounding-rectangles-empty", Debug::Perf::ElapsedUs(startedAt), 0u, 0u, hr);
        return hr;
    }

    if (boundsOverrideDip && ! boundsOverrideDip->empty())
    {
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        const float dipToPixelScale = snapshot->pixelsToDipScale > 0.0f ? 1.0f / snapshot->pixelsToDipScale : 1.0f;
        const HRESULT hr            = SetScreenRectDoubleArray(outRectangles, _target, _hwnd, boundsOverrideDip.value(), dipToPixelScale);
        Debug::Perf::Emit(L"dxui.uia.text_range_us",
                          L"bounding-rectangles-snapshot",
                          Debug::Perf::ElapsedUs(startedAt),
                          boundsOverrideDip->size(),
                          range.end - range.start,
                          hr);
        return hr;
    }

    if (! IsCurrentThreadWindowThread())
    {
        std::vector<D2D1_RECT_F> boundsDip(0u);
        float dipToPixelScale    = 1.0f;
        const HRESULT dispatchHr = DispatchBoundingRectanglesToWindowThread(range.start, range.end, boundsDip, dipToPixelScale);
        if (FAILED(dispatchHr))
        {
            Debug::Perf::Emit(L"dxui.uia.text_range_us", L"bounding-rectangles-dispatch", Debug::Perf::ElapsedUs(startedAt), 0u, textLength, dispatchHr);
            return dispatchHr;
        }

        const HRESULT hr = SetScreenRectDoubleArray(outRectangles, _target, _hwnd, boundsDip, dipToPixelScale);
        Debug::Perf::Emit(
            L"dxui.uia.text_range_us", L"bounding-rectangles-dispatch", Debug::Perf::ElapsedUs(startedAt), boundsDip.size(), range.end - range.start, hr);
        return hr;
    }

    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    ControlHost* const host      = ResolveHost();
    const Control* const control = ResolveControl();
    if (! host || ! control)
    {
        const HRESULT hr = SetDoubleArray(outRectangles, {});
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"bounding-rectangles-empty", Debug::Perf::ElapsedUs(startedAt), 0u, 0u, hr);
        return hr;
    }

    const std::wstring text = ResolveControlText(control);
    range                   = ClampCurrentRange(text.size());
    if (range.start == range.end)
    {
        const HRESULT hr = SetDoubleArray(outRectangles, {});
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"bounding-rectangles-empty", Debug::Perf::ElapsedUs(startedAt), 0u, 0u, hr);
        return hr;
    }

    auto resolved = TryResolveTextRangeCaretRects(*host, *control, text, range);
    if (AccessibilityAs<RichTextEditor>(control))
    {
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        // Generic viewport bounds are not measured rich-text extents. A held
        // embedded range may still describe its last acknowledged source.
        if (! resolved || ! record || record->Text().controlAccessibleText != text)
            return SetDoubleArray(outRectangles, {});
    }
    std::vector<D2D1_RECT_F> boundsDip(0u);
    if (resolved)
        boundsDip.swap(resolved.value());
    else
        boundsDip.push_back(ResolveTextPatternViewportRect(control));
    MapTextRangeRectsOut(*control, boundsDip);
    const float dipToPixelScale = static_cast<float>(host->GetDpi()) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
    const HRESULT hr            = SetScreenRectDoubleArray(outRectangles, _target, _hwnd, boundsDip, dipToPixelScale);
    Debug::Perf::Emit(L"dxui.uia.text_range_us", L"bounding-rectangles", Debug::Perf::ElapsedUs(startedAt), boundsDip.size(), range.end - range.start, hr);
    return hr;
}

catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::GetEnclosingElement(IRawElementProviderSimple** outElement) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outElement)
        *outElement = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outElement)
    {
        return E_POINTER;
    }

    *outElement         = nullptr;
    const auto snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    if (record->HasCurrentRichSemantic())
    {
        const auto enclosing = SemanticEnclosing(*record, ClampCurrentRange(record->Text().controlAccessibleText.size()));
        if (enclosing != 0u)
        {
            HRESULT failure{};
            auto element = RichSemanticElementProvider::Create(_target, _hwnd, *record, enclosing, false, &failure);
            if (! element)
                return failure;
            *outElement = element.detach();
            return S_OK;
        }
    }
    // The field's element: the window's own when the field is the one control the window's root stands for.
    wil::com_ptr_nothrow<IRawElementProviderSimple> element = CreateControlElement(_target, _hwnd, record->path, CaptureControlIdentity(*record));
    if (! element)
    {
        return E_OUTOFMEMORY;
    }

    *outElement = element.detach();
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::GetText(int maxLength, BSTR* outText) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outText)
        *outText = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    if (! outText)
    {
        return E_POINTER;
    }

    *outText = nullptr;
    if (maxLength < -1)
        return E_INVALIDARG;
    const PinnedRangeText pinned = ResolveText();
    const std::wstring_view text = pinned.text;
    const TextRangeSpan range    = ClampCurrentRange(text.size());
    std::wstring_view value(text.data() + range.start, range.end - range.start);
    if (maxLength >= 0)
    {
        size_t count        = (std::min)(value.size(), static_cast<size_t>(maxLength));
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (record && record->controlSupportsText2)
            while (count && ! RichText::IsEditBoundary(text, range.start + count))
                --count;
        value = value.substr(0u, count);
    }

    *outText         = SysAllocStringLen(value.data(), static_cast<UINT>(value.size()));
    const HRESULT hr = (*outText || value.empty()) ? S_OK : E_OUTOFMEMORY;
    Debug::Perf::Emit(L"dxui.uia.text_range_us", L"gettext", Debug::Perf::ElapsedUs(startedAt), value.size(), text.size(), hr);
    return hr;
}

catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::Move(TextUnit unit, int count, int* outMoved) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outMoved)
        *outMoved = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outMoved)
    {
        return E_POINTER;
    }

    *outMoved = 0;
    if (unit < TextUnit_Character || unit > TextUnit_Document)
        return E_INVALIDARG;
    if (unit == TextUnit_Format)
    {
        const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->HasCurrentRichSemantic())
        {
            if (count == 0)
                return S_OK;
            const auto range  = ClampCurrentRange(record->Text().controlAccessibleText.size());
            const auto result = MoveSourceFormat(*record, range.start, count, range.start != range.end);
            _rangeStart = _rangeEnd = result.position;
            if (range.start != range.end)
            {
                const auto format = SourceFormatAt(*record, result.position);
                _rangeStart       = format.start;
                _rangeEnd         = format.start + format.length;
            }
            _boundsOverrideDip.reset();
            *outMoved = result.moved;
            return S_OK;
        }
    }
    unit = NormalizeAccessibilityTextUnit(unit);
    if (count == 0)
    {
        const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
        const size_t textLength = ResolveText().text.size();
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-unsupported", Debug::Perf::ElapsedUs(startedAt), 0u, textLength, S_OK);
        return S_OK;
    }

    if (unit == TextUnit_Line && ! IsCurrentThreadWindowThread())
    {
        size_t expectedStart = 0u;
        size_t expectedEnd   = 0u;
        size_t rangeStart    = 0u;
        size_t rangeEnd      = 0u;
        size_t textLength    = 0u;
        PinnedRangeText expectedText{};
        {
            const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
            expectedText              = ResolveText();
            const TextRangeSpan range = ClampCurrentRange(expectedText.text.size());
            expectedStart             = _rangeStart;
            expectedEnd               = _rangeEnd;
            rangeStart                = range.start;
            rangeEnd                  = range.end;
            textLength                = expectedText.text.size();
        }

        size_t resultStart = rangeStart;
        size_t resultEnd   = rangeEnd;
        int moved          = 0;
        HRESULT hr         = DispatchLineMovementToWindowThread(rangeStart, rangeEnd, count, resultStart, resultEnd, moved, expectedText);
        if (SUCCEEDED(hr))
        {
            hr = CommitDispatchedRange(expectedStart, expectedEnd, resultStart, resultEnd, expectedText.text);
            if (SUCCEEDED(hr))
                *outMoved = moved;
        }
        Debug::Perf::Emit(
            L"dxui.uia.text_range_us", L"move-line-dispatch", Debug::Perf::ElapsedUs(startedAt), SUCCEEDED(hr) ? resultEnd - resultStart : 0u, textLength, hr);
        return hr;
    }

    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    const PinnedRangeText pinned = ResolveText();
    const std::wstring_view text = pinned.text;
    const TextRangeSpan range    = ClampCurrentRange(text.size());
    if (unit == TextUnit_Line)
    {
        ControlHost* const host      = ResolveHost();
        const Control* const control = ResolveControl();
        const TextRangeSpanMoveResult moveResult =
            (host && control) ? TryMoveTextRangeSpanByVisualLine(*host, *control, text, range, count).value_or(MoveTextRangeSpanByLine(text, range, count))
                              : MoveTextRangeSpanByLine(text, range, count);
        _boundsOverrideDip.reset();
        _rangeStart = moveResult.range.start;
        _rangeEnd   = moveResult.range.end;
        *outMoved   = moveResult.moved;
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-line", Debug::Perf::ElapsedUs(startedAt), _rangeEnd - _rangeStart, text.size(), S_OK);
        return S_OK;
    }

    if (unit == TextUnit_Word)
    {
        if (range.start != range.end)
        {
            const TextRangeSpanMoveResult moveResult = MoveTextRangeSpanByWord(text, range, count);
            _boundsOverrideDip.reset();
            _rangeStart = moveResult.range.start;
            _rangeEnd   = moveResult.range.end;
            *outMoved   = moveResult.moved;
            Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-word", Debug::Perf::ElapsedUs(startedAt), _rangeEnd - _rangeStart, text.size(), S_OK);
            return S_OK;
        }

        const TextRangeUnitMoveResult moveResult = MoveTextRangePositionByUnit(text, range.start, unit, count);
        _boundsOverrideDip.reset();
        _rangeStart = moveResult.position;
        _rangeEnd   = moveResult.position;
        *outMoved   = moveResult.moved;
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-word", Debug::Perf::ElapsedUs(startedAt), 0u, text.size(), S_OK);
        return S_OK;
    }

    if (unit == TextUnit_Character || unit == TextUnit_Document)
    {
        const bool collapsed                      = range.start == range.end;
        const TextRangeUnitMoveResult moveResult  = MoveAccessibilityTextPositionByUnit(text, range.start, unit, count);
        const AccessibilityTextUnitSpan movedSpan = GetEnclosingAccessibilityTextUnitSpan(text, moveResult.position, unit);
        _boundsOverrideDip.reset();
        const size_t nextStart = collapsed ? moveResult.position : movedSpan.start;
        const size_t nextEnd   = collapsed ? moveResult.position : movedSpan.end;
        _rangeStart            = nextStart;
        _rangeEnd              = nextEnd;
        *outMoved              = nextStart == range.start && nextEnd == range.end ? 0 : moveResult.moved;
        if (! collapsed && unit == TextUnit_Document)
            *outMoved = 0; // Normalizing a partial range to the only document unit does not move that unit.
        else if (! collapsed && count > 0 && moveResult.position == text.size() && *outMoved > 0)
            --*outMoved; // A nondegenerate range stops on the last character, before the end caret boundary.
        Debug::Perf::Emit(L"dxui.uia.text_range_us",
                          unit == TextUnit_Document ? L"move-document" : L"move-character",
                          Debug::Perf::ElapsedUs(startedAt),
                          _rangeEnd - _rangeStart,
                          text.size(),
                          S_OK);
        return S_OK;
    }

    Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-unsupported", Debug::Perf::ElapsedUs(startedAt), 0u, text.size(), S_OK);
    return S_OK;
}

catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::MoveEndpointByUnit(TextPatternRangeEndpoint endpoint, TextUnit unit, int count, int* outMoved) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outMoved)
        *outMoved = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outMoved)
    {
        return E_POINTER;
    }

    *outMoved = 0;
    if ((endpoint != TextPatternRangeEndpoint_Start && endpoint != TextPatternRangeEndpoint_End) || unit < TextUnit_Character || unit > TextUnit_Document)
        return E_INVALIDARG;
    if (unit == TextUnit_Format)
    {
        const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (! record)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (record->HasCurrentRichSemantic())
        {
            if (count == 0)
                return S_OK;
            const auto range  = ClampCurrentRange(record->Text().controlAccessibleText.size());
            const auto result = MoveSourceFormat(*record, GetTextRangeEndpointPosition(range, endpoint), count);
            if (endpoint == TextPatternRangeEndpoint_Start)
            {
                _rangeStart = result.position;
                _rangeEnd   = std::max(range.end, result.position);
            }
            else
            {
                _rangeEnd   = result.position;
                _rangeStart = std::min(range.start, result.position);
            }
            _boundsOverrideDip.reset();
            *outMoved = result.moved;
            return S_OK;
        }
    }
    unit = NormalizeAccessibilityTextUnit(unit);
    if (count == 0)
    {
        const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
        const size_t textLength = ResolveText().text.size();
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"move-endpoint-unsupported", Debug::Perf::ElapsedUs(startedAt), 0u, textLength, S_OK);
        return S_OK;
    }

    if (unit == TextUnit_Line && ! IsCurrentThreadWindowThread())
    {
        size_t expectedStart = 0u;
        size_t expectedEnd   = 0u;
        size_t rangeStart    = 0u;
        size_t rangeEnd      = 0u;
        size_t textLength    = 0u;
        PinnedRangeText expectedText{};
        {
            const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
            expectedText              = ResolveText();
            const TextRangeSpan range = ClampCurrentRange(expectedText.text.size());
            expectedStart             = _rangeStart;
            expectedEnd               = _rangeEnd;
            rangeStart                = range.start;
            rangeEnd                  = range.end;
            textLength                = expectedText.text.size();
        }

        size_t resultStart = rangeStart;
        size_t resultEnd   = rangeEnd;
        int moved          = 0;
        HRESULT hr         = DispatchEndpointLineMovementToWindowThread(rangeStart, rangeEnd, endpoint, count, resultStart, resultEnd, moved, expectedText);
        if (SUCCEEDED(hr))
        {
            hr = CommitDispatchedRange(expectedStart, expectedEnd, resultStart, resultEnd, expectedText.text);
            if (SUCCEEDED(hr))
                *outMoved = moved;
        }
        Debug::Perf::Emit(L"dxui.uia.text_range_us",
                          L"move-endpoint-line-dispatch",
                          Debug::Perf::ElapsedUs(startedAt),
                          SUCCEEDED(hr) ? resultEnd - resultStart : 0u,
                          textLength,
                          hr);
        return hr;
    }

    const std::scoped_lock accessibilityLock(AccessibilitySnapshotMutex(_target));
    const PinnedRangeText pinned  = ResolveText();
    const std::wstring_view text  = pinned.text;
    const TextRangeSpan range     = ClampCurrentRange(text.size());
    const size_t endpointPosition = GetTextRangeEndpointPosition(range, endpoint);
    TextRangeUnitMoveResult moveResult{};
    if (unit == TextUnit_Line)
    {
        ControlHost* const host      = ResolveHost();
        const Control* const control = ResolveControl();
        moveResult                   = (host && control) ? TryMoveTextRangePositionByVisualLine(*host, *control, text, endpointPosition, count)
                                                               .value_or(MoveTextRangePositionByLine(text, endpointPosition, count))
                                                         : MoveTextRangePositionByLine(text, endpointPosition, count);
    }
    else
    {
        moveResult = MoveAccessibilityTextPositionByUnit(text, endpointPosition, unit, count);
    }
    const size_t movedTo = moveResult.position;
    *outMoved            = moveResult.moved;
    _boundsOverrideDip.reset();
    if (endpoint == TextPatternRangeEndpoint_Start)
    {
        _rangeStart = movedTo;
        _rangeEnd   = range.end < _rangeStart ? _rangeStart : range.end;
    }
    else
    {
        _rangeEnd   = movedTo;
        _rangeStart = _rangeEnd < range.start ? _rangeEnd : range.start;
    }
    const wchar_t* detail = unit == TextUnit_Line ? L"move-endpoint-line" : unit == TextUnit_Word ? L"move-endpoint-word" : L"move-endpoint-character";
    Debug::Perf::Emit(L"dxui.uia.text_range_us", detail, Debug::Perf::ElapsedUs(startedAt), _rangeEnd - _rangeStart, text.size(), S_OK);
    return S_OK;
}

catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::MoveEndpointByRange(TextPatternRangeEndpoint endpoint,
                                                            ITextRangeProvider* targetRange,
                                                            TextPatternRangeEndpoint targetEndpoint) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if ((endpoint != TextPatternRangeEndpoint_Start && endpoint != TextPatternRangeEndpoint_End) ||
        (targetEndpoint != TextPatternRangeEndpoint_Start && targetEndpoint != TextPatternRangeEndpoint_End))
        return E_INVALIDARG;
    const auto* other = dynamic_cast<AccessibilityTextRangeProvider*>(targetRange);
    if (! other || _target != other->_target || _hwnd != other->_hwnd || ! AreControlPathsEqual(_path, other->_path) ||
        ! SameControlIdentity(_identity, other->_identity))
        return E_INVALIDARG;
    if (! other->CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* record      = FindControlNavigationRecord(*snapshot, _path);
    const size_t textLength = HasTextOverride() && (! record || ! record->controlSupportsText2) ? _textOverride.text.size()
                                                                                                : (record ? record->Text().controlAccessibleText.size() : 0);
    const auto current      = ClampCurrentRange(textLength);
    const auto position     = GetTextRangeEndpointPosition(other->ClampCurrentRange(textLength), targetEndpoint);
    _boundsOverrideDip.reset();
    if (endpoint == TextPatternRangeEndpoint_Start)
    {
        _rangeStart = position;
        _rangeEnd   = std::max(position, current.end);
    }
    else
    {
        _rangeEnd   = position;
        _rangeStart = std::min(position, current.start);
    }
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::Select() noexcept
{
    const Failure::Scope outerFailureScope;
    return ChangeSelection(AccessibilityUiActionKind::Select);
}

HRESULT AccessibilityTextRangeProvider::ChangeSelection(AccessibilityUiActionKind kind) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.textRangeProvider = this;
        request.kind              = kind;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteSelectOnWindowThread(kind); });
}

HRESULT AccessibilityTextRangeProvider::ExecuteUiThreadAction(AccessibilityUiActionRequest& request)
{
    const Failure::Scope outerFailureScope;
    switch (request.kind)
    {
        case AccessibilityUiActionKind::Select:
        case AccessibilityUiActionKind::AddToSelection:
        case AccessibilityUiActionKind::RemoveFromSelection: return ExecuteSelectOnWindowThread(request.kind);
        case AccessibilityUiActionKind::ScrollTextRangeIntoView: return ExecuteScrollIntoViewOnWindowThread(request.textRangeAlignToTop);
        case AccessibilityUiActionKind::ExpandTextRangeToVisualLine:
            return ExecuteExpandToVisualLineOnWindowThread(
                request.textRangeStart, request.textRangeEnd, request.textRangeResultStart, request.textRangeResultEnd, request.textRangeExpectedText.text);
        case AccessibilityUiActionKind::MoveTextRangeByVisualLine:
            return ExecuteMoveByVisualLineOnWindowThread(request.textRangeStart,
                                                         request.textRangeEnd,
                                                         request.textRangeMoveCount,
                                                         request.textRangeResultStart,
                                                         request.textRangeResultEnd,
                                                         request.textRangeMoved,
                                                         request.textRangeExpectedText.text);
        case AccessibilityUiActionKind::MoveTextRangeEndpointByVisualLine:
            return ExecuteMoveEndpointByVisualLineOnWindowThread(request.textRangeStart,
                                                                 request.textRangeEnd,
                                                                 request.textRangeEndpoint,
                                                                 request.textRangeMoveCount,
                                                                 request.textRangeResultStart,
                                                                 request.textRangeResultEnd,
                                                                 request.textRangeMoved,
                                                                 request.textRangeExpectedText.text);
        case AccessibilityUiActionKind::ResolveTextRangeBounds:
            return ExecuteResolveBoundsOnWindowThread(
                request.textRangeStart, request.textRangeEnd, request.textRangeBoundsDip, request.textRangeDipToPixelScale);
        case AccessibilityUiActionKind::SetFocus:
        case AccessibilityUiActionKind::Invoke:
        case AccessibilityUiActionKind::Toggle:
        case AccessibilityUiActionKind::SetStringValue:
        case AccessibilityUiActionKind::SetRangeValue:
        case AccessibilityUiActionKind::Expand:
        case AccessibilityUiActionKind::Collapse:
        case AccessibilityUiActionKind::ResolveTextRangeFromPoint:
        case AccessibilityUiActionKind::GetGridItem:
        case AccessibilityUiActionKind::ScrollIntoView: return UIA_E_NOTSUPPORTED;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityTextRangeProvider::ExecuteSelectOnWindowThread(AccessibilityUiActionKind kind)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    ControlHost* host    = ResolveHost();
    Control* control     = ResolveMutableControl();
    if (! host || ! control || ! SupportsTextPattern(control))
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    if (! IsControlEffectivelyInteractive(host->GetRoot(), control))
        return UIA_E_ELEMENTNOTENABLED;

    const auto lifetime     = GetControlLifetimeToken(*control);
    const std::wstring text = GetControlAccessibleTextRangeText(control);
    TextRangeSpan range{};
    {
        const std::scoped_lock rangeLock(AccessibilitySnapshotMutex(_target));
        range = ClampCurrentRange(text.size());
    }
    const auto stillCurrent = [&]() noexcept
    { return ! lifetime.expired() && _target && _target->ResolveHost() == host && ResolveMutableControl() == control; };
    bool backwards = false;
    if (kind != AccessibilityUiActionKind::Select)
    {
        auto* editor = AccessibilityAs<RichTextEditor>(control);
        if (! editor)
            return UIA_E_NOTSUPPORTED;
        const auto selection = editor->GetSelection();
        const auto current   = ClampTextRangeSpan(selection.anchor, selection.caret, text.size());
        backwards            = selection.caret < selection.anchor;
        if (kind == AccessibilityUiActionKind::AddToSelection)
        {
            if (range.start != range.end && current.start != current.end)
            {
                if (range.end < current.start || range.start > current.end)
                    return UIA_E_INVALIDOPERATION; // Single-selection editor cannot create a second island.
                range = {std::min(range.start, current.start), std::max(range.end, current.end)};
            }
        }
        else
        {
            if (range.start == range.end || current.start == current.end || range.end <= current.start || range.start >= current.end)
                return S_OK;
            if (range.start > current.start && range.end < current.end)
                return UIA_E_INVALIDOPERATION; // Subtracting the middle would leave two islands.
            if (range.start <= current.start && range.end >= current.end)
                range = {selection.caret, selection.caret};
            else if (range.start <= current.start)
                range = {range.end, current.end};
            else
                range = {current.start, range.start};
        }
    }
    if (auto* editor = AccessibilityAs<RichTextEditor>(control))
    {
        try
        {
            editor->SetSelection(backwards ? RichText::Selection{range.end, range.start} : RichText::Selection{range.start, range.end});
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->SyncTextInput(editor);
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->Invalidate();
        return S_OK;
    }
    if (auto* textField = AccessibilityAs<TextField>(control))
    {
        textField->SetSelectionRange(range.start, range.end);
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->SyncTextInput(textField);
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->Invalidate();
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"select", Debug::Perf::ElapsedUs(startedAt), range.end - range.start, text.size(), S_OK);
        return S_OK;
    }
    if (auto* comboBox = AccessibilityAs<ComboBox>(control); comboBox && comboBox->IsEditable())
    {
        comboBox->SetEditableSelectionRange(range.start, range.end);
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->SyncTextInput(comboBox);
        if (! stillCurrent())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->Invalidate();
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"select", Debug::Perf::ElapsedUs(startedAt), range.end - range.start, text.size(), S_OK);
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityTextRangeProvider::ExecuteExpandToVisualLineOnWindowThread(
    size_t start, size_t end, size_t& outStart, size_t& outEnd, std::wstring_view expectedText)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    ControlHost* const host      = ResolveHost();
    const Control* const control = ResolveControl();
    const std::wstring text      = control ? ResolveControlText(control) : std::wstring(ResolveText().text);
    if (text != expectedText)
        return UIA_E_INVALIDOPERATION;
    const TextRangeSpan range = ClampTextRangeSpan(start, end, text.size());
    const TextRangeSpan expandedRange =
        (host && control)
            ? TryGetEnclosingTextRangeVisualLineSpan(*host, *control, text, range.start).value_or(GetTextRangeLineSpanAtPosition(text, range.start))
            : GetTextRangeLineSpanAtPosition(text, range.start);

    outStart = expandedRange.start;
    outEnd   = expandedRange.end;
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::ExecuteMoveByVisualLineOnWindowThread(
    size_t start, size_t end, int count, size_t& outStart, size_t& outEnd, int& outMoved, std::wstring_view expectedText)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    ControlHost* const host      = ResolveHost();
    const Control* const control = ResolveControl();
    const std::wstring text      = control ? ResolveControlText(control) : std::wstring(ResolveText().text);
    if (text != expectedText)
        return UIA_E_INVALIDOPERATION;
    const TextRangeSpan range = ClampTextRangeSpan(start, end, text.size());
    const TextRangeSpanMoveResult moveResult =
        (host && control) ? TryMoveTextRangeSpanByVisualLine(*host, *control, text, range, count).value_or(MoveTextRangeSpanByLine(text, range, count))
                          : MoveTextRangeSpanByLine(text, range, count);

    outStart = moveResult.range.start;
    outEnd   = moveResult.range.end;
    outMoved = moveResult.moved;
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::ExecuteMoveEndpointByVisualLineOnWindowThread(
    size_t start, size_t end, TextPatternRangeEndpoint endpoint, int count, size_t& outStart, size_t& outEnd, int& outMoved, std::wstring_view expectedText)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    ControlHost* const host      = ResolveHost();
    const Control* const control = ResolveControl();
    const std::wstring text      = control ? ResolveControlText(control) : std::wstring(ResolveText().text);
    if (text != expectedText)
        return UIA_E_INVALIDOPERATION;
    const TextRangeSpan range     = ClampTextRangeSpan(start, end, text.size());
    const size_t endpointPosition = GetTextRangeEndpointPosition(range, endpoint);

    const TextRangeUnitMoveResult moveResult = (host && control) ? TryMoveTextRangePositionByVisualLine(*host, *control, text, endpointPosition, count)
                                                                       .value_or(MoveTextRangePositionByLine(text, endpointPosition, count))
                                                                 : MoveTextRangePositionByLine(text, endpointPosition, count);
    outMoved                                 = moveResult.moved;
    const size_t movedTo                     = moveResult.position;
    if (endpoint == TextPatternRangeEndpoint_Start)
    {
        outStart = movedTo;
        outEnd   = range.end < outStart ? outStart : range.end;
    }
    else
    {
        outEnd   = movedTo;
        outStart = outEnd < range.start ? outEnd : range.start;
    }

    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::ExecuteResolveBoundsOnWindowThread(size_t start,
                                                                           size_t end,
                                                                           std::vector<D2D1_RECT_F>& outBoundsDip,
                                                                           float& outDipToPixelScale)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    outBoundsDip.clear();
    outDipToPixelScale = 1.0f;

    ControlHost* const host      = ResolveHost();
    const Control* const control = ResolveControl();
    if (! host || ! control)
    {
        return S_OK;
    }

    outDipToPixelScale        = static_cast<float>(host->GetDpi()) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
    const std::wstring text   = ResolveControlText(control);
    const TextRangeSpan range = ClampTextRangeSpan(start, end, text.size());
    if (range.start == range.end)
    {
        return S_OK;
    }

    auto resolved = TryResolveTextRangeCaretRects(*host, *control, text, range);
    if (AccessibilityAs<RichTextEditor>(control))
    {
        const auto snapshot = CaptureSnapshot();
        const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (! resolved || ! record || record->Text().controlAccessibleText != text)
            return S_OK; // Output was cleared; never fabricate pending geometry.
    }
    outBoundsDip = resolved.value_or(std::vector<D2D1_RECT_F>{ResolveTextPatternViewportRect(control)});
    MapTextRangeRectsOut(*control, outBoundsDip);
    return S_OK;
}

HRESULT AccessibilityTextRangeProvider::AddToSelection() noexcept
{
    const Failure::Scope outerFailureScope;
    return ChangeSelection(AccessibilityUiActionKind::AddToSelection);
}

HRESULT AccessibilityTextRangeProvider::RemoveFromSelection() noexcept
{
    const Failure::Scope outerFailureScope;
    return ChangeSelection(AccessibilityUiActionKind::RemoveFromSelection);
}

HRESULT AccessibilityTextRangeProvider::ScrollIntoView(BOOL alignToTop) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.textRangeProvider   = this;
        request.kind                = AccessibilityUiActionKind::ScrollTextRangeIntoView;
        request.textRangeAlignToTop = alignToTop != FALSE;
        return DispatchActionToWindowThread(request);
    }
    return RunUiThreadAction([&] { return ExecuteScrollIntoViewOnWindowThread(alignToTop != FALSE); });
}

HRESULT AccessibilityTextRangeProvider::ExecuteScrollIntoViewOnWindowThread(bool alignToTop)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    auto* host    = ResolveHost();
    auto* control = ResolveMutableControl();
    if (! host || ! control)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsControlEffectivelyInteractive(host->GetRoot(), control))
        return UIA_E_ELEMENTNOTENABLED;
    auto* editor = AccessibilityAs<RichTextEditor>(control);
    if (! editor)
        return UIA_E_NOTSUPPORTED;
    const auto lifetime = GetControlLifetimeToken(*control);
    TextRangeSpan range;
    {
        const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
        range = ClampCurrentRange(editor->Snapshot().Length());
    }
    const bool scrolled = editor->ScrollSourceRangeIntoView(*host, range.start, range.end, alignToTop);
    if (lifetime.expired() || ! _target || _target->ResolveHost() != host || ResolveMutableControl() != control)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (scrolled)
        RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    return scrolled ? S_OK : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
}

HRESULT AccessibilityTextRangeProvider::GetChildren(SAFEARRAY** outChildren) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outChildren)
        *outChildren = nullptr;

    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outChildren)
    {
        return E_POINTER;
    }

    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* record = FindControlNavigationRecord(*snapshot, _path);
    if (! record || ! record->HasCurrentRichSemantic())
        return SetProviderArray(outChildren, {});
    const auto range     = ClampCurrentRange(record->Text().controlAccessibleText.size());
    const auto elements  = record->RichSemantic()->Elements();
    const auto enclosing = SemanticEnclosing(*record, range);
    try
    {
        std::vector<size_t> children(0u);
        for (auto child = elements[enclosing].firstChild; child != RichText::MarkdownNoNode; child = elements[child].nextSibling)
        {
            const auto source = elements[child].source;
            if (range.start == range.end      ? source.first <= range.start && range.start < source.last
                : source.first == source.last ? range.start <= source.first && source.first <= range.end
                                              : source.first < range.end && source.last > range.start)
                children.push_back(child);
        }
        std::ranges::stable_sort(children, [&](size_t first, size_t second) { return elements[first].source.first < elements[second].source.first; });
        std::vector<wil::com_ptr_nothrow<IRawElementProviderSimple>> owners(0u);
        std::vector<IRawElementProviderSimple*> raw(0u);
        for (const auto child : children)
        {
            auto peer = RichSemanticElementProvider::Create(_target, _hwnd, *record, child);
            if (! peer)
                return record->HasCurrentRichSemantic() ? E_OUTOFMEMORY : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
            raw.push_back(peer.get());
            owners.push_back(std::move(peer));
        }
        return SetProviderArray(outChildren, raw);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

bool AccessibilityTextRangeProvider::IsCurrentThreadWindowThread() const noexcept
{
    return _target &&
           (_target->embedded ? _target->threadId == GetCurrentThreadId() : _hwnd && GetWindowThreadProcessId(_hwnd, nullptr) == GetCurrentThreadId());
}

HRESULT DispatchAccessibilityUiActionToWindowThread(HWND hwnd, AccessibilityUiActionRequest& request) noexcept
try
{
    if (! hwnd || IsWindow(hwnd) == FALSE)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    // Without its registered message the action cannot reach the window's thread: it fails as a post that reports no
    // Win32 error does.
    const WndMsg::RegisteredMessage actionMessage = WndMsg::AccessibilityUiThreadAction();
    if (! actionMessage)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    auto dispatch = std::shared_ptr<AccessibilityUiActionDispatch>(new (std::nothrow) AccessibilityUiActionDispatch());
    if (! dispatch)
    {
        return E_OUTOFMEMORY;
    }

    dispatch->request = std::move(request);
    if (dispatch->request.provider)
    {
        dispatch->providerKeepAlive = static_cast<IRawElementProviderSimple*>(dispatch->request.provider);
    }
    if (dispatch->request.semanticProvider)
        dispatch->providerKeepAlive = static_cast<IRawElementProviderSimple*>(dispatch->request.semanticProvider);
    if (dispatch->request.textRangeProvider)
    {
        dispatch->textRangeProviderKeepAlive = static_cast<ITextRangeProvider*>(dispatch->request.textRangeProvider);
    }

    dispatch->completedEvent.reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (! dispatch->completedEvent)
    {
        const DWORD lastError = ::GetLastError();
        return lastError != 0u ? HRESULT_FROM_WIN32(lastError) : E_OUTOFMEMORY;
    }

    auto payload = std::unique_ptr<AccessibilityUiActionPayload>(new (std::nothrow) AccessibilityUiActionPayload());
    if (! payload)
    {
        return E_OUTOFMEMORY;
    }
    payload->dispatch = dispatch;

    ::SetLastError(ERROR_SUCCESS);
    LPARAM token = 0;
    if (! PostMessagePayload(hwnd, actionMessage.value, 0, std::move(payload), &token))
    {
        const DWORD lastError = ::GetLastError();
        return lastError != 0u ? HRESULT_FROM_WIN32(lastError) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

#if DXUI_ENABLE_DIAGNOSTICS
    if (const HANDLE postedEvent = g_accessibilityUiActionPostedEvent.load(std::memory_order_acquire); postedEvent)
    {
        static_cast<void>(::SetEvent(postedEvent));
    }
#endif

    const DWORD waitResult = ::WaitForSingleObject(dispatch->completedEvent.get(), AccessibilityUiActionDispatchTimeoutMs());
    if (waitResult != WAIT_OBJECT_0)
    {
        if (waitResult == WAIT_TIMEOUT)
        {
            AccessibilityUiActionDispatch::State expected = AccessibilityUiActionDispatch::State::Pending;
            if (dispatch->state.compare_exchange_strong(
                    expected, AccessibilityUiActionDispatch::State::Abandoned, std::memory_order_acq_rel, std::memory_order_acquire))
            {
                // The window's thread will not run it now: its payload slot, and the provider references it holds, are given back.
                static_cast<void>(ReclaimMessagePayload<AccessibilityUiActionPayload>(hwnd, actionMessage.value, token));
                return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            }

            if (expected == AccessibilityUiActionDispatch::State::Taken && ::WaitForSingleObject(dispatch->completedEvent.get(), 0u) == WAIT_OBJECT_0)
            {
                request = std::move(dispatch->request);
                return request.result;
            }
            return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
        }

        const DWORD lastError = ::GetLastError();
        return lastError != 0u ? HRESULT_FROM_WIN32(lastError) : E_FAIL;
    }

    request = std::move(dispatch->request);
    return request.result;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityTextRangeProvider::DispatchActionToWindowThread(AccessibilityUiActionRequest& request) const noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (_target && _target->embedded)
        return RPC_E_WRONG_THREAD;
    return DispatchAccessibilityUiActionToWindowThread(_hwnd, request);
}

HRESULT AccessibilityTextRangeProvider::DispatchVisualLineExpansionToWindowThread(
    size_t start, size_t end, size_t& outStart, size_t& outEnd, const PinnedRangeText& expectedText) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    AccessibilityUiActionRequest request{};
    request.textRangeProvider     = this;
    request.kind                  = AccessibilityUiActionKind::ExpandTextRangeToVisualLine;
    request.textRangeExpectedText = expectedText;
    request.textRangeStart        = start;
    request.textRangeEnd          = end;
    request.textRangeResultStart  = start;
    request.textRangeResultEnd    = end;

    const HRESULT hr = DispatchActionToWindowThread(request);
    outStart         = request.textRangeResultStart;
    outEnd           = request.textRangeResultEnd;
    return hr;
}

HRESULT AccessibilityTextRangeProvider::DispatchLineMovementToWindowThread(
    size_t start, size_t end, int count, size_t& outStart, size_t& outEnd, int& outMoved, const PinnedRangeText& expectedText) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    AccessibilityUiActionRequest request{};
    request.textRangeProvider     = this;
    request.kind                  = AccessibilityUiActionKind::MoveTextRangeByVisualLine;
    request.textRangeExpectedText = expectedText;
    request.textRangeStart        = start;
    request.textRangeEnd          = end;
    request.textRangeMoveCount    = count;
    request.textRangeMoved        = 0;
    request.textRangeResultStart  = start;
    request.textRangeResultEnd    = end;

    const HRESULT hr = DispatchActionToWindowThread(request);
    outStart         = request.textRangeResultStart;
    outEnd           = request.textRangeResultEnd;
    outMoved         = request.textRangeMoved;
    return hr;
}

HRESULT AccessibilityTextRangeProvider::DispatchEndpointLineMovementToWindowThread(size_t start,
                                                                                   size_t end,
                                                                                   TextPatternRangeEndpoint endpoint,
                                                                                   int count,
                                                                                   size_t& outStart,
                                                                                   size_t& outEnd,
                                                                                   int& outMoved,
                                                                                   const PinnedRangeText& expectedText) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    AccessibilityUiActionRequest request{};
    request.textRangeProvider     = this;
    request.kind                  = AccessibilityUiActionKind::MoveTextRangeEndpointByVisualLine;
    request.textRangeExpectedText = expectedText;
    request.textRangeStart        = start;
    request.textRangeEnd          = end;
    request.textRangeEndpoint     = endpoint;
    request.textRangeMoveCount    = count;
    request.textRangeMoved        = 0;
    request.textRangeResultStart  = start;
    request.textRangeResultEnd    = end;

    const HRESULT hr = DispatchActionToWindowThread(request);
    outStart         = request.textRangeResultStart;
    outEnd           = request.textRangeResultEnd;
    outMoved         = request.textRangeMoved;
    return hr;
}

HRESULT AccessibilityTextRangeProvider::DispatchBoundingRectanglesToWindowThread(size_t start,
                                                                                 size_t end,
                                                                                 std::vector<D2D1_RECT_F>& outBoundsDip,
                                                                                 float& outDipToPixelScale) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    AccessibilityUiActionRequest request{};
    request.textRangeProvider        = this;
    request.kind                     = AccessibilityUiActionKind::ResolveTextRangeBounds;
    request.textRangeStart           = start;
    request.textRangeEnd             = end;
    request.textRangeDipToPixelScale = outDipToPixelScale;

    const HRESULT hr   = DispatchActionToWindowThread(request);
    outBoundsDip       = std::move(request.textRangeBoundsDip);
    outDipToPixelScale = request.textRangeDipToPixelScale;
    return hr;
}

// The current snapshot, or null when the element's control is gone: an embedded element compares the control at its
// path with the one in the snapshot it pinned, a window-host element with the identity it recorded at creation.
[[nodiscard]] std::shared_ptr<const AccessibilitySnapshot> GuardedElementSnapshot(WindowHostAccessibilityTarget* target,
                                                                                  HWND hwnd,
                                                                                  const std::shared_ptr<const AccessibilitySnapshot>& original,
                                                                                  const ControlPath* path,
                                                                                  const AccessibilityControlIdentity& identity) noexcept
{
    auto snapshot = CaptureAccessibilitySnapshot(target, hwnd);
    if (! target || ! snapshot)
        return snapshot;
    if (! target->embedded)
    {
        if (! path || identity.value == 0u)
            return snapshot;
        const auto* now = FindControlNavigationRecord(*snapshot, *path);
        const bool same = now && ! identity.lifetime.expired() && ! identity.lifetime.owner_before(now->controlLifetime) &&
                          ! now->controlLifetime.owner_before(identity.lifetime);
        return same ? snapshot : nullptr;
    }
    if (path)
    {
        if (! original && identity.value != 0u)
        {
            const auto* now = FindControlNavigationRecord(*snapshot, *path);
            const bool same = now && now->controlIdentity == identity.value && ! identity.lifetime.expired() &&
                              ! identity.lifetime.owner_before(now->controlLifetime) && ! now->controlLifetime.owner_before(identity.lifetime);
            return same ? snapshot : nullptr;
        }
        const auto* before = original ? FindControlNavigationRecord(*original, *path) : nullptr;
        const auto* now    = FindControlNavigationRecord(*snapshot, *path);
        if (! before || ! now || before->controlLifetime.expired() || before->controlLifetime.owner_before(now->controlLifetime) ||
            now->controlLifetime.owner_before(before->controlLifetime))
            return nullptr;
    }
    return snapshot;
}
std::shared_ptr<const AccessibilitySnapshot> AccessibilityTextRangeProvider::CaptureSnapshot() const noexcept
{
    return GuardedElementSnapshot(_target, _hwnd, _snapshot, &_path, _identity);
}
std::shared_ptr<const AccessibilitySnapshot> AccessibilityProvider::CaptureSnapshot() const noexcept
{
    if (_kind != AccessibilityFragmentKind::Root || ! _target || _target->embedded)
    {
        auto snapshot = GuardedElementSnapshot(_target, _hwnd, _snapshot, _kind == AccessibilityFragmentKind::Root ? nullptr : &_path, _identity);
        if (snapshot && (_kind == AccessibilityFragmentKind::GridCell || _kind == AccessibilityFragmentKind::GridRow))
        {
            const AccessibilityControlNavigationSnapshot* const record = FindControlNavigationRecord(*snapshot, _path);
            if (! record || ! record->isGrid || _gridModelAssignmentGeneration == 0u ||
                record->Grid().gridModelAssignmentGeneration != _gridModelAssignmentGeneration ||
                (_kind == AccessibilityFragmentKind::GridCell && record->Grid().gridModelIdentity != _gridModelIdentity))
            {
                return nullptr;
            }
        }
        if (snapshot && _kind == AccessibilityFragmentKind::TabItem)
        {
            // A tab item lives as long as its tab: a closed or hidden one is gone for its clients.
            const AccessibilityControlNavigationSnapshot* const record = FindControlNavigationRecord(*snapshot, _path);
            if (! record || ! FindSnapshotTabItemRecord(*record, _gridRowId))
                return nullptr;
        }
        return snapshot;
    }
    // A window's root element that stands for the semantic control collapsed into it is that control's element, and lives
    // as long as that control stays collapsed into it, as every element lives with its control: neither a retained root
    // nor an action queued on it reaches a control that replaced it, and the window gives newly acquiring clients a fresh
    // root (AcquireCanonicalRootProvider). A root that stood for no control represents the host until one collapses into it.
    auto snapshot = CaptureAccessibilitySnapshot(_target, _hwnd);
    if (! snapshot)
        return snapshot;
    const bool collapsed = SnapshotHasCollapsedSemanticRoot(*snapshot);
    if (_identity.value == 0u)
        return collapsed ? nullptr : snapshot;
    const auto* now = collapsed ? FindControlNavigationRecord(*snapshot, snapshot->semanticControlOrder.front()) : nullptr;
    return now && ! _identity.lifetime.expired() && SameControlLifetime(_identity.lifetime, now->controlLifetime) ? snapshot : nullptr;
}

ControlHost* AccessibilityTextRangeProvider::ResolveHost() const noexcept
{
    if (! CaptureSnapshot())
        return nullptr;
    return (_target && _target->hwnd == _hwnd) ? _target->ResolveHost() : nullptr;
}

const Control* AccessibilityTextRangeProvider::ResolveControl() const noexcept
{
    ControlHost* host = ResolveHost();
    if (! host || ! IsControlPathVisible(host->GetRoot(), _path))
    {
        return nullptr;
    }

    return ResolveIdentifiedControlAtPath(host->GetRoot(), _path, _identity);
}

Control* AccessibilityTextRangeProvider::ResolveMutableControl() const noexcept
{
    ControlHost* host = ResolveHost();
    if (! host || ! IsControlPathVisible(host->GetRoot(), _path))
    {
        return nullptr;
    }

    return ResolveIdentifiedControlAtPath(host->GetRoot(), _path, _identity);
}

PinnedRangeText AccessibilityTextRangeProvider::ResolveText() const noexcept
{
    auto snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    PinnedRangeText pinned{};
    // Rich source ranges retain bounded offsets in the current published
    // document. Never combine an old text view with a new projection's pixels.
    if (record && (record->controlSupportsText2 || (! HasTextOverride() && record->controlSupportsText)))
        pinned = PinnedRangeText{std::move(snapshot), record->Text().controlAccessibleText};
    else if (HasTextOverride())
        pinned = _textOverride;
#if DXUI_ENABLE_DIAGNOSTICS
    if (Detail::textRangeResolvedObserver)
        Detail::textRangeResolvedObserver(pinned.owner, pinned.text);
#endif
    return pinned;
}
std::wstring AccessibilityTextRangeProvider::ResolveControlText(const Control* control) const
{
    if (AccessibilityAs<RichTextEditor>(control))
        return GetControlAccessibleTextRangeText(control);
    return HasTextOverride() ? std::wstring(_textOverride.text) : GetControlAccessibleTextRangeText(control);
}

HRESULT AccessibilityTextRangeProvider::CommitDispatchedRange(
    size_t expectedStart, size_t expectedEnd, size_t resultStart, size_t resultEnd, std::wstring_view expectedText) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    const std::scoped_lock lock(AccessibilitySnapshotMutex(_target));
    const auto* record = FindControlNavigationRecord(*snapshot, _path);
    if (! record || ! record->controlSupportsText)
        return UIA_E_ELEMENTNOTAVAILABLE;
    // Dispatch must not hold the range lock while waiting for its owner. A concurrent range mutation wins.
    const std::wstring_view text =
        HasTextOverride() && ! record->controlSupportsText2 ? _textOverride.text : std::wstring_view(record->Text().controlAccessibleText);
    if (_rangeStart != expectedStart || _rangeEnd != expectedEnd || text != expectedText)
        return UIA_E_INVALIDOPERATION;
    const auto range = ClampTextRangeSpan(resultStart, resultEnd, text.size());
    _boundsOverrideDip.reset();
    _rangeStart = range.start;
    _rangeEnd   = range.end;
    return S_OK;
}

TextRangeSpan AccessibilityTextRangeProvider::ClampCurrentRange(size_t textLength) const noexcept
{
    auto range          = ClampTextRangeSpan(_rangeStart, _rangeEnd, textLength);
    const auto snapshot = CaptureSnapshot();
    const auto* record  = snapshot ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    if (record && record->controlSupportsText2 && record->Text().controlAccessibleText.size() == textLength)
    {
        const auto& text     = record->Text().controlAccessibleText;
        const bool collapsed = range.start == range.end;
        while (range.start && ! RichText::IsEditBoundary(text, range.start))
            --range.start;
        if (collapsed)
            range.end = range.start;
        else
            while (range.end < textLength && ! RichText::IsEditBoundary(text, range.end))
                ++range.end;
    }
    return range;
}

ITextRangeProvider* AccessibilityTextRangeProvider::CreateRange(size_t start, size_t end) const noexcept
{
    const Failure::Scope failureScope;
    HoldAccessibilityPeerCreationForTest(_hwnd);
    WindowHostAccessibilityTarget* target = _target;
    if (target)
    {
        static_cast<void>(target->AddRef());
    }

    AccessibilityTextRangeProvider* provider = nullptr;
    if (HasTextOverride())
    {
        provider = new (std::nothrow) AccessibilityTextRangeProvider(target, _hwnd, _path, start, end, _textOverride);
    }
    else if (_boundsOverrideDip && start == _rangeStart && end == _rangeEnd)
    {
        provider = new (std::nothrow) AccessibilityTextRangeProvider(target, _hwnd, _path, start, end, _boundsOverrideDip.value());
    }
    else
    {
        provider = new (std::nothrow) AccessibilityTextRangeProvider(target, _hwnd, _path, start, end);
    }

    if (! provider && target)
    {
        static_cast<void>(target->Release());
    }
    if (provider && ! provider->HasControlIdentity(_identity))
    {
        static_cast<void>(provider->Release());
        provider = nullptr;
    }
    return provider ? static_cast<ITextRangeProvider*>(provider) : nullptr;
}

AccessibilityPatternQueryResult AccessibilityProvider::QueryPattern(AccessibilityPatternKind patternKind) noexcept
{
    const auto makeResult = []<typename TInterface>(TInterface* provider) noexcept -> AccessibilityPatternQueryResult
    { return AccessibilityPatternQueryResult{.queryInterface = static_cast<void*>(provider), .patternProvider = static_cast<IUnknown*>(provider)}; };

    if (_kind == AccessibilityFragmentKind::TreeItem && patternKind == AccessibilityPatternKind::SelectionItem)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        return (record && SnapshotContainsTreeItem(*record, _treeItemId)) ? makeResult(static_cast<ISelectionItemProvider*>(this))
                                                                          : AccessibilityPatternQueryResult{};
    }

    if (_kind == AccessibilityFragmentKind::TreeItem && patternKind == AccessibilityPatternKind::ExpandCollapse)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const auto item = record ? FindSnapshotTreeItemRecord(*record, _treeItemId) : std::nullopt;
        return (item && item->hasChildren) ? makeResult(static_cast<IExpandCollapseProvider*>(this)) : AccessibilityPatternQueryResult{};
    }

    if (_kind == AccessibilityFragmentKind::TabItem)
    {
        if (patternKind != AccessibilityPatternKind::SelectionItem)
        {
            return {};
        }

        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        return (record && FindSnapshotTabItemRecord(*record, _gridRowId)) ? makeResult(static_cast<ISelectionItemProvider*>(this))
                                                                          : AccessibilityPatternQueryResult{};
    }

    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        if (patternKind != AccessibilityPatternKind::SelectionItem && patternKind != AccessibilityPatternKind::ScrollItem)
        {
            return {};
        }

        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (patternKind == AccessibilityPatternKind::ScrollItem)
        {
            return (record && SnapshotContainsGridRow(*record, _gridRowId)) ? makeResult(static_cast<IScrollItemProvider*>(this))
                                                                            : AccessibilityPatternQueryResult{};
        }
        return (record && SnapshotSupportsGridSelectionItem(*record, _gridRowId)) ? makeResult(static_cast<ISelectionItemProvider*>(this))
                                                                                  : AccessibilityPatternQueryResult{};
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell)
        {
            return {};
        }

        switch (patternKind)
        {
            case AccessibilityPatternKind::Invoke:
            case AccessibilityPatternKind::Text:
            case AccessibilityPatternKind::TextEdit:
            case AccessibilityPatternKind::Selection:
            case AccessibilityPatternKind::Grid:
            case AccessibilityPatternKind::Table:
            case AccessibilityPatternKind::SelectionItem:
            case AccessibilityPatternKind::ExpandCollapse: return {};
            case AccessibilityPatternKind::Toggle:
                return SnapshotGridCellSupportsTogglePattern(cell.value()) ? makeResult(static_cast<IToggleProvider*>(this))
                                                                           : AccessibilityPatternQueryResult{};
            case AccessibilityPatternKind::Value:
                return SnapshotGridCellSupportsValuePattern(cell.value()) ? makeResult(static_cast<IValueProvider*>(this)) : AccessibilityPatternQueryResult{};
            case AccessibilityPatternKind::RangeValue:
                return SnapshotGridCellSupportsRangeValuePattern(cell.value()) ? makeResult(static_cast<IRangeValueProvider*>(this))
                                                                               : AccessibilityPatternQueryResult{};
            case AccessibilityPatternKind::GridItem: return makeResult(static_cast<IGridItemProvider*>(this));
            case AccessibilityPatternKind::ScrollItem: return makeResult(static_cast<IScrollItemProvider*>(this));
            case AccessibilityPatternKind::TableItem:
                return (cell->controlRecord && cell->controlRecord->Grid().gridColumnCount > 0u) ? makeResult(static_cast<ITableItemProvider*>(this))
                                                                                                 : AccessibilityPatternQueryResult{};
            case AccessibilityPatternKind::Text2: break;
        }
        return {};
    }

    if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
    {
        if (patternKind != AccessibilityPatternKind::Invoke)
        {
            return {};
        }

        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        return (record && record->hasPasswordRevealButton) ? makeResult(static_cast<IInvokeProvider*>(this)) : AccessibilityPatternQueryResult{};
    }

    if (_kind != AccessibilityFragmentKind::Control && _kind != AccessibilityFragmentKind::Root)
    {
        return {};
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record)
    {
        return {};
    }

    switch (patternKind)
    {
        case AccessibilityPatternKind::Invoke:
            return record->controlSupportsInvoke ? makeResult(static_cast<IInvokeProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Toggle:
            return record->controlSupportsToggle ? makeResult(static_cast<IToggleProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Value:
            return record->controlSupportsValue ? makeResult(static_cast<IValueProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Text:
            return record->controlSupportsText ? makeResult(static_cast<ITextProvider*>(static_cast<ITextEditProvider*>(this)))
                                               : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::TextEdit:
            return record->controlSupportsText ? makeResult(static_cast<ITextEditProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Text2:
            return record->controlSupportsText2 ? makeResult(static_cast<ITextProvider2*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::RangeValue:
            return record->controlSupportsRangeValue ? makeResult(static_cast<IRangeValueProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Selection:
            return record->controlSupportsSelection ? makeResult(static_cast<ISelectionProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Grid: return record->isGrid ? makeResult(static_cast<IGridProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::Table:
            return record->controlSupportsTable ? makeResult(static_cast<ITableProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::SelectionItem:
            return record->controlSupportsSelectionItem ? makeResult(static_cast<ISelectionItemProvider*>(this)) : AccessibilityPatternQueryResult{};
        case AccessibilityPatternKind::GridItem:
        case AccessibilityPatternKind::TableItem:
        case AccessibilityPatternKind::ScrollItem: return {};
        case AccessibilityPatternKind::ExpandCollapse:
            return record->controlDisclosureExpanded.has_value() ? makeResult(static_cast<IExpandCollapseProvider*>(this)) : AccessibilityPatternQueryResult{};
    }
    return {};
}

HRESULT AccessibilityProvider::QueryInterface(REFIID riid, void** ppvObject) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! ppvObject)
    {
        return E_POINTER;
    }

    *ppvObject = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IRawElementProviderSimple))
    {
        *ppvObject = static_cast<IRawElementProviderSimple*>(this);
        AddRef();
        return S_OK;
    }
    if (riid == __uuidof(IRawElementProviderFragment))
    {
        *ppvObject = static_cast<IRawElementProviderFragment*>(this);
        AddRef();
        return S_OK;
    }
    if (_kind == AccessibilityFragmentKind::Root && riid == __uuidof(IRawElementProviderFragmentRoot))
    {
        *ppvObject = static_cast<IRawElementProviderFragmentRoot*>(this);
        AddRef();
        return S_OK;
    }

    const std::optional<AccessibilityPatternKind> patternKind = PatternKindFromInterfaceId(riid);
    if (! patternKind)
    {
        return E_NOINTERFACE;
    }

    const AccessibilityPatternQueryResult pattern = QueryPattern(patternKind.value());
    if (! pattern.queryInterface)
    {
        return E_NOINTERFACE;
    }

    *ppvObject = pattern.queryInterface;
    AddRef();
    return S_OK;
}

ULONG AccessibilityProvider::AddRef() noexcept
{
    return _referenceCount.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

ULONG AccessibilityProvider::Release() noexcept
{
    const ULONG remaining = _referenceCount.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    if (remaining == 0u)
    {
        const Failure::Scope retirementScope{std::nothrow};
        if (_target)
        {
            static_cast<void>(_target->Release());
            _target = nullptr;
        }
        delete this;
    }
    return remaining;
}

HRESULT AccessibilityProvider::get_ProviderOptions(ProviderOptions* outOptions) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! outOptions)
    {
        return E_POINTER;
    }

    *outOptions =
        _target && _target->embedded
            ? static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading | ProviderOptions_ProviderOwnsSetFocus)
            : ProviderOptions_ServerSideProvider;
    return S_OK;
}

HRESULT AccessibilityProvider::GetPatternProvider(PATTERNID patternId, IUnknown** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outProvider)
        *outProvider = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outProvider)
    {
        return E_POINTER;
    }

    *outProvider                                              = nullptr;
    const std::optional<AccessibilityPatternKind> patternKind = PatternKindFromPatternId(patternId);
    if (! patternKind)
    {
        return S_OK;
    }

    const AccessibilityPatternQueryResult pattern = QueryPattern(patternKind.value());
    if (pattern.patternProvider)
    {
        *outProvider = pattern.patternProvider;
        AddRef();
    }

    return S_OK;
}

HRESULT AccessibilityProvider::GetItem(int row, int column, IRawElementProviderSimple** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        if (outProvider)
        {
            *outProvider = nullptr;
        }
        if (! outProvider)
        {
            return E_POINTER;
        }

        std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        if (! snapshot)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const AccessibilityControlNavigationSnapshot* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
        if (! record || ! record->isGrid)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (row < 0 || column < 0 || static_cast<size_t>(row) >= record->Grid().gridRowCount || static_cast<size_t>(column) >= record->Grid().gridColumnCount)
        {
            return E_INVALIDARG;
        }
        // `column` counts displayed columns, as headers, pixels and Ctrl+C do; the cell is the model column shown there.
        const std::optional<size_t> displayedColumn = GridColumnAtDisplayIndex(*record, static_cast<size_t>(column));
        if (! displayedColumn || displayedColumn.value() >= record->Grid().gridColumnCount)
        {
            return E_INVALIDARG;
        }
        const size_t modelColumn = displayedColumn.value();

        const ControlPath gridPath                   = record->path;
        const uint64_t gridControlIdentity           = record->controlIdentity;
        const IGridModel* const gridModelIdentity    = record->Grid().gridModelIdentity;
        const uint64_t gridModelAssignmentGeneration = record->Grid().gridModelAssignmentGeneration;
        if (! gridModelIdentity)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const auto cachedRow  = std::ranges::find(record->Grid().gridRows, static_cast<size_t>(row), &AccessibilityGridRowSnapshotRecord::rowIndex);
        uint64_t rowId        = cachedRow != record->Grid().gridRows.end() ? cachedRow->rowId : 0u;
        const bool cellCached = cachedRow != record->Grid().gridRows.end() && FindSnapshotGridCellRecord(*snapshot, gridPath, rowId, modelColumn).has_value();
        if (! cellCached)
        {
            if (_target && _target->embedded && ! IsCurrentThreadWindowThread())
            {
                return RPC_E_WRONG_THREAD;
            }

            AccessibilityUiActionRequest request{};
            request.provider                      = this;
            request.kind                          = AccessibilityUiActionKind::GetGridItem;
            request.gridControlPath               = gridPath;
            request.gridControlIdentity           = gridControlIdentity;
            request.gridModelIdentity             = gridModelIdentity;
            request.gridModelAssignmentGeneration = gridModelAssignmentGeneration;
            request.gridRowIndex                  = row;
            request.gridColumnIndex               = static_cast<int>(modelColumn);
            const HRESULT hr                      = IsCurrentThreadWindowThread() ? RunUiThreadAction(request) : DispatchActionToWindowThread(request);
            if (FAILED(hr))
            {
                return hr;
            }
            rowId    = request.gridRowId;
            snapshot = CaptureSnapshot();
            if (! snapshot)
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
            record = FindControlNavigationRecord(*snapshot, gridPath);
            if (! record || ! record->isGrid || record->controlIdentity != gridControlIdentity || record->Grid().gridModelIdentity != gridModelIdentity ||
                record->Grid().gridModelAssignmentGeneration != gridModelAssignmentGeneration ||
                ! FindSnapshotGridCellRecord(*snapshot, gridPath, rowId, modelColumn))
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
        }
        HoldAccessibilityPeerCreationForTest(_hwnd);
        wil::com_ptr_nothrow<IRawElementProviderFragment> cellProvider;
        cellProvider.attach(
            CreateGridCellProvider(*snapshot, gridPath, rowId, modelColumn, AccessibilityControlIdentity{record->controlLifetime, record->controlIdentity}));
        return cellProvider ? cellProvider->QueryInterface(IID_PPV_ARGS(outProvider)) : E_OUTOFMEMORY;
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

HRESULT AccessibilityProvider::get_RowCount(int* outCount) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! outCount)
    {
        return E_POINTER;
    }
    *outCount                                                   = 0;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const AccessibilityControlNavigationSnapshot* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
    if (! record || ! record->isGrid)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *outCount = static_cast<int>((std::min)(record->Grid().gridRowCount, static_cast<size_t>((std::numeric_limits<int>::max)())));
    return S_OK;
}

HRESULT AccessibilityProvider::get_ColumnCount(int* outCount) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! outCount)
    {
        return E_POINTER;
    }
    *outCount                                                   = 0;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const AccessibilityControlNavigationSnapshot* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
    if (! record || ! record->isGrid)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *outCount = static_cast<int>((std::min)(record->Grid().gridColumnCount, static_cast<size_t>((std::numeric_limits<int>::max)())));
    return S_OK;
}

HRESULT AccessibilityProvider::GetPropertyValue(PROPERTYID propertyId, VARIANT* outValue) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outValue)
        *outValue = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outValue)
    {
        return E_POINTER;
    }

    VariantInit(outValue);
    if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const bool buttonVisible = record && record->hasPasswordRevealButton;

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_ButtonControlTypeId); return S_OK;
            case UIA_NamePropertyId:
            {
                const std::wstring_view name = buttonVisible ? std::wstring_view(record->Text().passwordRevealButtonAccessibleName) : std::wstring_view{};
                return SetVariantFromString(outValue, name);
            }
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId: *outValue = VariantFromBool(buttonVisible); return S_OK;
            case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(buttonVisible && record->Text().passwordRevealButtonEnabled); return S_OK;
            case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(buttonVisible); return S_OK;
            case UIA_HasKeyboardFocusPropertyId: *outValue = VariantFromBool(false); return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! buttonVisible || ! FindSnapshotFragmentBounds(*snapshot, _kind, _path, 0u, 0u, 0u).has_value());
                return S_OK;
            default: return S_OK;
        }
    }

    if (propertyId == UIA_SelectionItemIsSelectedPropertyId && (_kind == AccessibilityFragmentKind::TreeItem || _kind == AccessibilityFragmentKind::GridRow))
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (_kind == AccessibilityFragmentKind::TreeItem)
        {
            if (! record || ! SnapshotContainsTreeItem(*record, _treeItemId))
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
            *outValue = VariantFromBool(SnapshotTreeItemIsSelected(*record, _treeItemId));
            return S_OK;
        }

        if (record && SnapshotSupportsGridSelectionItem(*record, _gridRowId))
        {
            *outValue = VariantFromBool(SnapshotGridRowIsSelected(*record, _gridRowId));
        }
        return S_OK;
    }
    if (_kind == AccessibilityFragmentKind::TabItem)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const AccessibilityTabItemSnapshotRecord* tab = record ? FindSnapshotTabItemRecord(*record, _gridRowId) : nullptr;
        if (! record || ! tab)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_TabItemControlTypeId); return S_OK;
            case UIA_NamePropertyId: return SetVariantFromString(outValue, tab->title);
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId: *outValue = VariantFromBool(true); return S_OK;
            case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(record->controlFocusable); return S_OK;
            case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(record->controlEnabled); return S_OK;
            case UIA_HasKeyboardFocusPropertyId:
                *outValue = VariantFromBool(record->controlHasFocus && record->Tabs().selectedTabId == _gridRowId);
                return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! FindSnapshotFragmentBounds(*snapshot, _kind, _path, 0u, _gridRowId, 0u).has_value());
                return S_OK;
            case UIA_SelectionItemIsSelectedPropertyId: *outValue = VariantFromBool(record->Tabs().selectedTabId == _gridRowId); return S_OK;
            case UIA_PositionInSetPropertyId:
                *outValue = VariantFromInt(static_cast<LONG>(
                    (std::min)(static_cast<size_t>(tab - record->Tabs().tabItems.data()) + 1u, static_cast<size_t>((std::numeric_limits<LONG>::max)()))));
                return S_OK;
            case UIA_SizeOfSetPropertyId:
                *outValue =
                    VariantFromInt(static_cast<LONG>((std::min)(record->Tabs().tabItems.size(), static_cast<size_t>((std::numeric_limits<LONG>::max)()))));
                return S_OK;
            default: return S_OK;
        }
    }
    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const AccessibilityGridRowSnapshotRecord* row = record ? FindSnapshotGridRowRecord(*record, _gridRowId) : nullptr;
        if (! record || ! row)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_DataItemControlTypeId); return S_OK;
            case UIA_NamePropertyId: return SetVariantFromString(outValue, row->gridRowAccessibleName);
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId:
            case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(true); return S_OK;
            case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(record->Grid().gridIsEnabled); return S_OK;
            case UIA_HasKeyboardFocusPropertyId:
                *outValue = VariantFromBool(record->controlHasFocus && snapshot->focusedFragment.has_value() &&
                                            snapshot->focusedFragment->kind == AccessibilityFragmentKind::GridRow &&
                                            AreControlPathsEqual(snapshot->focusedFragment->path, _path) && snapshot->focusedFragment->gridRowId == _gridRowId);
                return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! FindSnapshotFragmentBounds(*snapshot, _kind, _path, 0u, _gridRowId, 0u).has_value());
                return S_OK;
            case UIA_SelectionItemIsSelectedPropertyId: *outValue = VariantFromBool(SnapshotGridRowIsSelected(*record, _gridRowId)); return S_OK;
            default: return S_OK;
        }
    }
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const auto item = record ? FindSnapshotTreeItemRecord(*record, _treeItemId) : std::nullopt;
        if (! record || ! item)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_TreeItemControlTypeId); return S_OK;
            case UIA_NamePropertyId: return SetVariantFromString(outValue, item->text);
            case UIA_ItemStatusPropertyId: return SetVariantFromString(outValue, item->badgeText);
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId:
            case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(true); return S_OK;
            case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(record->Tree().treeIsEnabled); return S_OK;
            case UIA_HasKeyboardFocusPropertyId:
                *outValue = VariantFromBool(record->controlHasFocus && SnapshotTreeItemIsFocused(*record, _treeItemId));
                return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! FindSnapshotFragmentBounds(*snapshot, _kind, _path, item->visibleIndex, 0u, 0u).has_value());
                return S_OK;
            case UIA_LevelPropertyId:
                *outValue = VariantFromInt(static_cast<LONG>((std::min)(item->depth + 1u, static_cast<size_t>((std::numeric_limits<LONG>::max)()))));
                return S_OK;
            case UIA_ExpandCollapseExpandCollapseStatePropertyId:
                if (item->hasChildren)
                {
                    *outValue = VariantFromInt(item->expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
                }
                return S_OK;
            default: return S_OK;
        }
    }
    if (_kind == AccessibilityFragmentKind::Control && (propertyId == UIA_GridRowCountPropertyId || propertyId == UIA_GridColumnCountPropertyId))
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        if (! record || ! record->isGrid)
        {
            return S_OK;
        }

        const size_t count = propertyId == UIA_GridRowCountPropertyId ? record->Grid().gridRowCount : record->Grid().gridColumnCount;
        *outValue          = VariantFromInt(static_cast<LONG>((std::min)(count, static_cast<size_t>((std::numeric_limits<LONG>::max)()))));
        return S_OK;
    }
    if (_kind == AccessibilityFragmentKind::GridHeader)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* record =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
        const AccessibilityGridHeaderSnapshotRecord* header = record ? FindSnapshotGridHeaderRecord(*record, _gridColumnIndex) : nullptr;
        if (! record || ! header)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_HeaderItemControlTypeId); return S_OK;
            case UIA_NamePropertyId: return SetVariantFromString(outValue, header->gridHeaderName);
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId: *outValue = VariantFromBool(true); return S_OK;
            case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(record->Grid().gridIsEnabled); return S_OK;
            case UIA_IsKeyboardFocusablePropertyId:
            case UIA_HasKeyboardFocusPropertyId: *outValue = VariantFromBool(false); return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! FindSnapshotFragmentBounds(*snapshot, _kind, _path, 0u, 0u, _gridColumnIndex).has_value());
                return S_OK;
            default: return S_OK;
        }
    }
    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        const AccessibilityGridCellStateSnapshotRecord* cellRecord    = cell ? cell->cellRecord : nullptr;
        if (! cell || ! cellRecord)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        switch (propertyId)
        {
            case UIA_ControlTypePropertyId: *outValue = VariantFromInt(cellRecord->gridCellControlTypeId); return S_OK;
            case UIA_NamePropertyId: return SetVariantFromString(outValue, cellRecord->gridCellAccessibleText);
            case UIA_ItemStatusPropertyId:
                // W10.3: a cell of a pending or failed row says so, each by its own text; a ready cell reports no status.
                if (cellRecord->gridCellPending && cell->controlRecord)
                    return SetVariantFromString(outValue,
                                                cellRecord->gridCellFailed ? cell->controlRecord->Grid().gridFailedStateText
                                                                           : cell->controlRecord->Grid().gridPendingStateText);
                return S_OK;
            case UIA_HelpTextPropertyId:
                if (! cellRecord->gridCellHelpText.empty())
                {
                    return SetVariantFromString(outValue, cellRecord->gridCellHelpText);
                }
                return S_OK;
            case UIA_IsControlElementPropertyId:
            case UIA_IsContentElementPropertyId: *outValue = VariantFromBool(true); return S_OK;
            case UIA_IsEnabledPropertyId:
                *outValue = VariantFromBool(cell->controlRecord && cell->controlRecord->Grid().gridIsEnabled && cellRecord->gridCellEnabled);
                return S_OK;
            case UIA_IsKeyboardFocusablePropertyId:
            case UIA_HasKeyboardFocusPropertyId: *outValue = VariantFromBool(false); return S_OK;
            case UIA_IsOffscreenPropertyId:
                *outValue = VariantFromBool(! FindSnapshotFragmentBounds(*snapshot, _kind, _path, 0u, _gridRowId, _gridColumnIndex).has_value());
                return S_OK;
            case UIA_ToggleToggleStatePropertyId:
                if (SnapshotGridCellSupportsTogglePattern(cell.value()))
                {
                    *outValue = VariantFromInt(cellRecord->gridCellChecked ? ToggleState_On : ToggleState_Off);
                }
                return S_OK;
            case UIA_ValueValuePropertyId:
                if (SnapshotGridCellSupportsValuePattern(cell.value()))
                {
                    return SetVariantFromString(outValue, cellRecord->gridCellAccessibleText);
                }
                return S_OK;
            case UIA_ValueIsReadOnlyPropertyId:
                if (SnapshotGridCellSupportsValuePattern(cell.value()) || SnapshotGridCellSupportsRangeValuePattern(cell.value()))
                {
                    *outValue = VariantFromBool(true);
                }
                return S_OK;
            case UIA_RangeValueValuePropertyId:
                if (SnapshotGridCellSupportsRangeValuePattern(cell.value()))
                {
                    *outValue = VariantFromDouble(cellRecord->gridCellRangeValue);
                }
                return S_OK;
            case UIA_RangeValueMinimumPropertyId:
                if (SnapshotGridCellSupportsRangeValuePattern(cell.value()))
                {
                    *outValue = VariantFromDouble(0.0);
                }
                return S_OK;
            case UIA_RangeValueMaximumPropertyId:
                if (SnapshotGridCellSupportsRangeValuePattern(cell.value()))
                {
                    *outValue = VariantFromDouble(1.0);
                }
                return S_OK;
            case UIA_RangeValueLargeChangePropertyId:
            case UIA_RangeValueSmallChangePropertyId:
                if (SnapshotGridCellSupportsRangeValuePattern(cell.value()))
                {
                    *outValue = VariantFromDouble(0.0);
                }
                return S_OK;
            default: return S_OK;
        }
    }

    if (_kind != AccessibilityFragmentKind::Control && _kind != AccessibilityFragmentKind::Root)
    {
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record)
    {
        if (_kind == AccessibilityFragmentKind::Root)
        {
            switch (propertyId)
            {
                case UIA_ControlTypePropertyId: *outValue = VariantFromInt(UIA_PaneControlTypeId); return S_OK;
                case UIA_IsControlElementPropertyId:
                case UIA_IsContentElementPropertyId:
                case UIA_IsEnabledPropertyId:
                case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(true); return S_OK;
                case UIA_HasKeyboardFocusPropertyId: *outValue = VariantFromBool(false); return S_OK;
                case UIA_NamePropertyId:
                    if (snapshot)
                    {
                        return SetVariantFromString(outValue, snapshot->windowName);
                    }
                    return S_OK;
                default: return S_OK;
            }
        }
        return S_OK;
    }

    switch (propertyId)
    {
        case UIA_ControlTypePropertyId: *outValue = VariantFromInt(record->controlTypeId); return S_OK;
        case UIA_NamePropertyId: return SetVariantFromString(outValue, record->controlAccessibleName);
        case UIA_HelpTextPropertyId: return SetVariantFromString(outValue, record->controlAccessibleHelpText);
        case UIA_ItemStatusPropertyId: return SetVariantFromString(outValue, record->controlAccessibleItemStatus);
        case UIA_IsRequiredForFormPropertyId: *outValue = VariantFromBool(record->controlRequiredForForm); return S_OK;
        case UIA_IsDataValidForFormPropertyId: *outValue = VariantFromBool(record->controlDataValidForForm); return S_OK;
        case UIA_LabeledByPropertyId:
        {
            const auto* label = FindSnapshotFormLabel(*snapshot, record->controlLabelIdentity);
            if (! label || label->controlLifetime.expired())
                return S_OK;
            auto provider = CreateControlElement(_target, _hwnd, label->path, CaptureControlIdentity(*label));
            if (! provider)
                return E_OUTOFMEMORY;
            outValue->vt      = VT_UNKNOWN;
            outValue->punkVal = provider.detach();
            return S_OK;
        }
        case UIA_AutomationIdPropertyId: return SetVariantFromString(outValue, record->controlAutomationId);
        case UIA_PositionInSetPropertyId:
        case UIA_SizeOfSetPropertyId:
            if (record->controlSizeOfSet != 0u)
            {
                const size_t value = propertyId == UIA_PositionInSetPropertyId ? record->controlPositionInSet : record->controlSizeOfSet;
                *outValue          = VariantFromInt(static_cast<LONG>((std::min)(value, static_cast<size_t>((std::numeric_limits<LONG>::max)()))));
            }
            return S_OK;
        case UIA_ExpandCollapseExpandCollapseStatePropertyId:
            if (record->controlVisible && record->controlDisclosureExpanded.has_value())
            {
                *outValue = VariantFromInt(record->controlDisclosureExpanded.value() ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed);
            }
            return S_OK;
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId: *outValue = VariantFromBool(record->controlVisible); return S_OK;
        case UIA_IsEnabledPropertyId: *outValue = VariantFromBool(record->controlVisible && record->controlEnabled); return S_OK;
        case UIA_IsKeyboardFocusablePropertyId: *outValue = VariantFromBool(record->controlVisible && record->controlFocusable); return S_OK;
        case UIA_HasKeyboardFocusPropertyId: *outValue = VariantFromBool(record->controlVisible && record->controlHasFocus); return S_OK;
        case UIA_IsOffscreenPropertyId:
        {
            // A control stays a semantic element while the viewport of an ancestor ScrollPanel shows none of it, as a menu
            // keeps a row its viewport scrolled away so that UIA focus can reveal it. The snapshot publishes no visible
            // rectangle for it (BoundingRectangle is empty): it is offscreen. A root element that stands for its single
            // control keeps the window's rectangle when that control has none, so it follows the control only in a menu
            // popup, as before.
            const bool followsBounds = _kind == AccessibilityFragmentKind::Control || (_target && _target->menuPopup);
            const bool scrolledAway  = record->controlVisible && followsBounds &&
                                       ! FindSnapshotFragmentBounds(*snapshot, AccessibilityFragmentKind::Control, record->path, 0u, 0u, 0u).has_value();
            *outValue                = VariantFromBool(! record->controlVisible || scrolledAway);
            return S_OK;
        }
        case UIA_IsPasswordPropertyId: *outValue = VariantFromBool(record->controlVisible && record->controlIsPassword); return S_OK;
        case UIA_ValueValuePropertyId:
            if (record->controlVisible && record->controlSupportsValue)
            {
                return SetVariantFromString(outValue, record->controlAccessibleValue);
            }
            return S_OK;
        case UIA_ValueIsReadOnlyPropertyId:
            if (record->controlVisible && (record->controlSupportsValue || record->controlSupportsRangeValue))
            {
                *outValue = VariantFromBool(record->controlValueReadOnly);
            }
            return S_OK;
        case UIA_RangeValueValuePropertyId:
            if (record->controlVisible && record->controlSupportsRangeValue)
            {
                *outValue = VariantFromDouble(record->Range().controlRangeValue);
            }
            return S_OK;
        case UIA_RangeValueMinimumPropertyId:
            if (record->controlVisible && record->controlSupportsRangeValue)
            {
                *outValue = VariantFromDouble(record->Range().controlRangeMinimum);
            }
            return S_OK;
        case UIA_RangeValueMaximumPropertyId:
            if (record->controlVisible && record->controlSupportsRangeValue)
            {
                *outValue = VariantFromDouble(record->Range().controlRangeMaximum);
            }
            return S_OK;
        case UIA_RangeValueSmallChangePropertyId:
            if (record->controlVisible && record->controlSupportsRangeValue)
            {
                *outValue = VariantFromDouble(record->Range().controlRangeSmallChange);
            }
            return S_OK;
        case UIA_RangeValueLargeChangePropertyId:
            if (record->controlVisible && record->controlSupportsRangeValue)
            {
                *outValue = VariantFromDouble(record->Range().controlRangeLargeChange);
            }
            return S_OK;
        default: return S_OK;
    }
}

HRESULT AccessibilityProvider::get_HostRawElementProvider(IRawElementProviderSimple** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outProvider)
        *outProvider = nullptr;

    if (! outProvider)
    {
        return E_POINTER;
    }

    *outProvider = nullptr;
    if (_kind != AccessibilityFragmentKind::Root)
    {
        return S_OK;
    }
    if (_target && _target->embedded)
        return S_OK;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    return InvokeNativeUia(UiaHostProviderFromHwnd, _hwnd, outProvider);
}

HRESULT AccessibilityProvider::Navigate(NavigateDirection direction, IRawElementProviderFragment** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outProvider)
        *outProvider = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outProvider)
    {
        return E_POINTER;
    }

    *outProvider                                                = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot || ! snapshot->alive || ! snapshot->hasRetainedRoot)
    {
        return S_OK;
    }

    if (_kind == AccessibilityFragmentKind::Root && _target->embedded &&
        (direction == NavigateDirection_Parent || direction == NavigateDirection_NextSibling || direction == NavigateDirection_PreviousSibling))
    {
        if (! IsCurrentThreadWindowThread())
            return RPC_E_WRONG_THREAD;
        const auto site = _target->site;
        return site ? site->Navigate(direction, outProvider) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        const AccessibilityControlNavigationSnapshot* record = FindControlNavigationRecord(*snapshot, _path);
        if (! record || ! SnapshotContainsTreeItem(*record, _treeItemId))
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
    }

    if (direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild)
    {
        const auto* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
        if (record && record->HasCurrentRichSemantic())
        {
            const auto elements = record->RichSemantic()->Elements();
            auto child          = elements[0u].firstChild;
            const auto count    = record->Text().controlRichText->annotations.size();
            if (count && (direction == NavigateDirection_LastChild || child == RichText::MarkdownNoNode))
            {
                auto peer = RichAnnotationProvider::Create(_target, _hwnd, *record, direction == NavigateDirection_LastChild ? count - 1u : 0u);
                return peer ? peer.query_to(outProvider) : S_OK;
            }
            if (direction == NavigateDirection_LastChild && child != RichText::MarkdownNoNode)
                while (elements[child].nextSibling != RichText::MarkdownNoNode)
                    child = elements[child].nextSibling;
            if (child == RichText::MarkdownNoNode)
                return S_OK;
            auto peer = RichSemanticElementProvider::Create(_target, _hwnd, *record, child);
            return peer ? peer.query_to(outProvider) : S_OK;
        }
    }
    const std::optional<AccessibilityNavigationTarget> navigationTarget =
        ResolveSnapshotNavigationTarget(*snapshot, _kind, _path, _treeItemId, _gridRowId, _gridColumnIndex, direction);
    if (! navigationTarget)
    {
        return S_OK;
    }

    const AccessibilityControlIdentity expectedIdentity = navigationTarget->kind == AccessibilityFragmentKind::Root ? RootIdentityForSnapshot(*snapshot)
                                                                                                                    : [&]() noexcept
    {
        const auto* record = FindControlNavigationRecord(*snapshot, navigationTarget->path);
        return record ? CaptureControlIdentity(*record) : AccessibilityControlIdentity{};
    }();
    *outProvider                                        = CreateProviderFromNavigationTarget(*snapshot, navigationTarget.value(), expectedIdentity);
    return S_OK; // A child retired after the captured snapshot is a transient empty answer for its surviving parent.
}

HRESULT AccessibilityProvider::GetRuntimeId(SAFEARRAY** outRuntimeId) noexcept
{
    const Failure::Scope outerFailureScope;
    if (_target && _target->embedded)
    {
        if (! outRuntimeId)
            return E_POINTER;
        *outRuntimeId = nullptr;
        RuntimeIdValueBuffer values{};
        size_t count = 0;
        if (! (AppendRuntimeIdValue(values, count, UiaAppendRuntimeId) && AppendRuntimeIdValue(values, count, static_cast<LONG>(_target->runtimeId)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_target->runtimeId >> 32)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_kind)) && AppendControlPathRuntimeIdPrefix(values, count, _path) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_treeItemId)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_treeItemId >> 32)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_gridRowId)) && AppendRuntimeIdValue(values, count, static_cast<LONG>(_gridRowId >> 32)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_gridColumnIndex))))
            return E_INVALIDARG;
        if ((_kind == AccessibilityFragmentKind::GridRow || _kind == AccessibilityFragmentKind::GridCell) &&
            ! (AppendRuntimeIdValue(values, count, static_cast<LONG>(_gridModelAssignmentGeneration)) &&
               AppendRuntimeIdValue(values, count, static_cast<LONG>(_gridModelAssignmentGeneration >> 32))))
        {
            return E_INVALIDARG;
        }
        if (_kind != AccessibilityFragmentKind::Root)
        {
            // Identity outlives the element. UIA still queries it while releasing
            // a retired event sender; no current snapshot or control is needed.
            if (_identity.value == 0u || ! AppendRuntimeIdValue(values, count, static_cast<LONG>(_identity.value)) ||
                ! AppendRuntimeIdValue(values, count, static_cast<LONG>(_identity.value >> 32)))
                return E_INVALIDARG;
        }
        return BuildRuntimeId(outRuntimeId, std::span<const LONG>(values.data(), count));
    }
    // Immutable identity remains available for UIA's provider retirement. State,
    // navigation and actions still refuse a retired element through CaptureSnapshot.
    if (_kind == AccessibilityFragmentKind::Root)
    {
        return SetRuntimeId(outRuntimeId, _hwnd, nullptr);
    }
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        return SetTreeItemRuntimeId(outRuntimeId, _path, _treeItemId, _identity.value);
    }
    if (_kind == AccessibilityFragmentKind::TabItem)
    {
        return SetTabItemRuntimeId(outRuntimeId, _path, _gridRowId, _identity.value);
    }
    if (_kind == AccessibilityFragmentKind::GridHeader)
    {
        return SetGridHeaderRuntimeId(outRuntimeId, _path, _gridColumnIndex, _identity.value);
    }
    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        return SetGridRowRuntimeId(outRuntimeId, _path, _gridRowId, _identity.value, _gridModelAssignmentGeneration);
    }
    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        return SetGridCellRuntimeId(outRuntimeId, _path, _gridRowId, _gridColumnIndex, _identity.value, _gridModelAssignmentGeneration);
    }
    if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
    {
        return SetTextFieldPasswordRevealButtonRuntimeId(outRuntimeId, _path, _identity.value);
    }
    return SetRuntimeId(outRuntimeId, _hwnd, &_path, _identity.value);
}

HRESULT AccessibilityProvider::get_BoundingRectangle(UiaRect* outRect) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRect)
        *outRect = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRect)
    {
        return E_POINTER;
    }

    *outRect                                                    = UiaRect{};
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot || ! snapshot->alive)
    {
        return S_OK;
    }

    if (snapshot->embedded)
    {
        if (_kind == AccessibilityFragmentKind::Root)
        {
            *outRect = snapshot->placement.viewport;
            return S_OK;
        }
        size_t visibleIndex = 0;
        if (_kind == AccessibilityFragmentKind::TreeItem)
        {
            const auto* record = FindControlNavigationRecord(*snapshot, _path);
            const auto item    = record ? FindSnapshotTreeItemRecord(*record, _treeItemId) : std::nullopt;
            if (! item)
                return UIA_E_ELEMENTNOTAVAILABLE;
            visibleIndex = item->visibleIndex;
        }
        const auto bounds = FindSnapshotFragmentBounds(*snapshot, _kind, _path, visibleIndex, _gridRowId, _gridColumnIndex);
        if (bounds)
            *outRect = EmbeddedScreenBounds(*snapshot, *bounds);
        return S_OK;
    }
    if (_kind == AccessibilityFragmentKind::Root)
    {
        if (SnapshotHasCollapsedSemanticRoot(*snapshot) && snapshot->hwnd && snapshot->pixelsToDipScale > 0.0f)
        {
            const std::optional<D2D1_RECT_F> boundsDip =
                FindSnapshotFragmentBounds(*snapshot, AccessibilityFragmentKind::Control, snapshot->semanticControlOrder.front(), 0u, 0u, 0u);
            if (boundsDip)
            {
                const float dipToPixelsScale = 1.0f / snapshot->pixelsToDipScale;
                POINT topLeft{static_cast<LONG>(std::lround(boundsDip->left * dipToPixelsScale)),
                              static_cast<LONG>(std::lround(boundsDip->top * dipToPixelsScale))};
                POINT bottomRight{static_cast<LONG>(std::lround(boundsDip->right * dipToPixelsScale)),
                                  static_cast<LONG>(std::lround(boundsDip->bottom * dipToPixelsScale))};
                if (ClientToScreen(snapshot->hwnd, &topLeft) != FALSE && ClientToScreen(snapshot->hwnd, &bottomRight) != FALSE)
                {
                    outRect->left   = static_cast<double>(topLeft.x);
                    outRect->top    = static_cast<double>(topLeft.y);
                    outRect->width  = static_cast<double>(bottomRight.x - topLeft.x);
                    outRect->height = static_cast<double>(bottomRight.y - topLeft.y);
                    return S_OK;
                }
            }
        }

        RECT windowRect{};
        if (! snapshot->hwnd || GetWindowRect(snapshot->hwnd, &windowRect) == FALSE)
        {
            return S_OK;
        }

        outRect->left   = static_cast<double>(windowRect.left);
        outRect->top    = static_cast<double>(windowRect.top);
        outRect->width  = static_cast<double>(windowRect.right - windowRect.left);
        outRect->height = static_cast<double>(windowRect.bottom - windowRect.top);
        return S_OK;
    }

    if (! snapshot->hasRetainedRoot || ! snapshot->hwnd || snapshot->pixelsToDipScale <= 0.0f)
    {
        return S_OK;
    }

    size_t treeVisibleIndex = 0u;
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        const AccessibilityControlNavigationSnapshot* record = FindControlNavigationRecord(*snapshot, _path);
        const auto item                                      = record ? FindSnapshotTreeItemRecord(*record, _treeItemId) : std::nullopt;
        if (! item)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        treeVisibleIndex = item->visibleIndex;
    }

    const std::optional<D2D1_RECT_F> boundsDip = FindSnapshotFragmentBounds(*snapshot, _kind, _path, treeVisibleIndex, _gridRowId, _gridColumnIndex);
    if (! boundsDip)
    {
        return S_OK;
    }

    const float dipToPixelsScale = 1.0f / snapshot->pixelsToDipScale;
    POINT topLeft{static_cast<LONG>(std::lround(boundsDip->left * dipToPixelsScale)), static_cast<LONG>(std::lround(boundsDip->top * dipToPixelsScale))};
    POINT bottomRight{static_cast<LONG>(std::lround(boundsDip->right * dipToPixelsScale)),
                      static_cast<LONG>(std::lround(boundsDip->bottom * dipToPixelsScale))};
    if (ClientToScreen(snapshot->hwnd, &topLeft) == FALSE || ClientToScreen(snapshot->hwnd, &bottomRight) == FALSE)
    {
        return S_OK;
    }

    outRect->left   = static_cast<double>(topLeft.x);
    outRect->top    = static_cast<double>(topLeft.y);
    outRect->width  = static_cast<double>(bottomRight.x - topLeft.x);
    outRect->height = static_cast<double>(bottomRight.y - topLeft.y);
    return S_OK;
}

HRESULT AccessibilityProvider::GetEmbeddedFragmentRoots(SAFEARRAY** outRoots) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRoots)
        *outRoots = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRoots)
    {
        return E_POINTER;
    }

    *outRoots = nullptr;
    return S_OK;
}

HRESULT AccessibilityProvider::SetFocus() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::SetFocus;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteSetFocusOnWindowThread(); });
}

HRESULT AccessibilityProvider::get_FragmentRoot(IRawElementProviderFragmentRoot** outRoot) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRoot)
        *outRoot = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRoot)
    {
        return E_POINTER;
    }

    *outRoot = nullptr;
    if (_target && _target->embedded)
    {
        if (! CaptureSnapshot())
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! IsCurrentThreadWindowThread())
            return RPC_E_WRONG_THREAD;
        const auto site = _target->site;
        return site ? site->FragmentRoot(outRoot) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }
    const auto snapshot = CaptureSnapshot();
    *outRoot            = snapshot ? CreateRootProvider(RootIdentityForSnapshot(*snapshot)) : nullptr;
    return *outRoot ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
}

HRESULT AccessibilityProvider::ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outProvider)
        *outProvider = nullptr;

    if (! CaptureSnapshot())
    {
        // A window's root element whose control is gone (see CaptureSnapshot) still answers for its window, where it finds
        // nothing any more; an embedded view's replaced root is gone for every call.
        if (_kind != AccessibilityFragmentKind::Root || ! _target || _target->embedded)
            return UIA_E_ELEMENTNOTAVAILABLE;
        return outProvider ? S_OK : E_POINTER;
    }
    if (! outProvider)
    {
        return E_POINTER;
    }

    *outProvider                                                = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot || ! snapshot->alive || ! snapshot->hasRetainedRoot)
    {
        return S_OK;
    }

    if (! std::isfinite(x) || ! std::isfinite(y) || x < LONG_MIN || x > LONG_MAX || y < LONG_MIN || y > LONG_MAX)
        return E_INVALIDARG;
    if (snapshot->embedded)
    {
        const auto& box = snapshot->placement.viewport;
        if (x < box.left || y < box.top || x >= box.left + box.width || y >= box.top + box.height)
            return S_OK;
        x -= box.left;
        y -= box.top;
    }
    POINT pointPx{static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))};
    if (! snapshot->embedded && (! snapshot->hwnd || ScreenToClient(snapshot->hwnd, &pointPx) == FALSE))
    {
        return S_OK;
    }

    const D2D1_POINT_2F pointDip =
        D2D1::Point2F(static_cast<float>(pointPx.x) * snapshot->pixelsToDipScale, static_cast<float>(pointPx.y) * snapshot->pixelsToDipScale);
    const AccessibilityPointHitSnapshot* hit = FindSnapshotPointHit(*snapshot, pointDip);
    if (! hit)
    {
        return S_OK;
    }
    const AccessibilityControlNavigationSnapshot* hitRecord =
        hit->kind == AccessibilityFragmentKind::Root ? nullptr : FindControlNavigationRecord(*snapshot, hit->path);
    const AccessibilityControlIdentity hitIdentity = hit->kind == AccessibilityFragmentKind::Root
                                                         ? RootIdentityForSnapshot(*snapshot)
                                                         : (hitRecord ? CaptureControlIdentity(*hitRecord) : AccessibilityControlIdentity{});
    if (hitRecord && hitRecord->HasCurrentRichSemantic())
    {
        // W5.3: the elements' rectangles are in the editor's own coordinates; the point is as shown.
        const AccessibilityScrollScope* const editorScope = FindSnapshotControlScope(*snapshot, hitRecord->path);
        const auto isIn                                   = [&](const std::optional<D2D1_RECT_F>& rect) noexcept
        {
            const std::optional<D2D1_RECT_F> shown = rect ? ResolveInControlScope(editorScope, *rect) : std::nullopt;
            return shown && PointInRect(*shown, pointDip);
        };
        for (size_t index = hitRecord->Text().controlRichText->bounds.size(); index > 1u; --index)
            if (isIn(hitRecord->Text().controlRichText->bounds[index - 1u]))
            {
                const auto element = index - 1u;
                const bool copy =
                    element < hitRecord->Text().controlRichText->copyBounds.size() && isIn(hitRecord->Text().controlRichText->copyBounds[element]);
                auto peer = RichSemanticElementProvider::Create(_target, _hwnd, *hitRecord, element, copy);
                return peer ? peer.query_to(outProvider) : S_OK;
            }
    }

    switch (hit->kind)
    {
        case AccessibilityFragmentKind::TextFieldPasswordRevealButton:
            *outProvider = CreateTextFieldPasswordRevealButtonProvider(hit->path, hitIdentity);
            break;
        case AccessibilityFragmentKind::TreeItem:
        {
            const AccessibilityControlNavigationSnapshot* record = FindControlNavigationRecord(*snapshot, hit->path);
            const auto item = record ? FindSnapshotTreeItemRecordByVisibleIndex(*record, hit->treeVisibleIndex) : std::nullopt;
            if (! item)
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
            *outProvider = CreateTreeItemProvider(hit->path, item->itemId, hitIdentity);
            break;
        }
        case AccessibilityFragmentKind::TabItem: *outProvider = CreateTabItemProvider(hit->path, hit->gridRowId, hitIdentity); break;
        case AccessibilityFragmentKind::GridHeader: *outProvider = CreateGridHeaderProvider(hit->path, hit->gridColumnIndex, hitIdentity); break;
        case AccessibilityFragmentKind::GridRow: *outProvider = CreateGridRowProvider(*snapshot, hit->path, hit->gridRowId, hitIdentity); break;
        case AccessibilityFragmentKind::GridCell:
            *outProvider = CreateGridCellProvider(*snapshot, hit->path, hit->gridRowId, hit->gridColumnIndex, hitIdentity);
            break;
        case AccessibilityFragmentKind::Control: *outProvider = CreateControlProvider(hit->path, hitIdentity); break;
        case AccessibilityFragmentKind::Root: *outProvider = CreateRootFragmentProvider(hitIdentity); break;
    }

    return S_OK;
}

HRESULT AccessibilityProvider::GetFocus(IRawElementProviderFragment** outProvider) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outProvider)
        *outProvider = nullptr;

    // UI Automation calls this on any thread, to answer the system's focus event for a window it has not reported before
    // among other things, and the answer comes from the published snapshot, not from the window's thread. The call counts
    // itself before it reads the snapshot so a window host that publishes a focus move can tell, from the count it reads
    // after storing the snapshot, whether this read can still come before the move (ReporterOfFocusMove).
    HoldFocusResolutionForTest(_hwnd);
    if (_target)
        static_cast<void>(_target->focusResolutions.fetch_add(1u, std::memory_order_seq_cst));

    if (! CaptureSnapshot())
    {
        // A window's root element whose control is gone (see CaptureSnapshot) still answers for its window, through which
        // nothing has focus any more; an embedded view's replaced root is gone for every call.
        if (_kind != AccessibilityFragmentKind::Root || ! _target || _target->embedded)
            return UIA_E_ELEMENTNOTAVAILABLE;
        return outProvider ? S_OK : E_POINTER;
    }
    if (! outProvider)
    {
        return E_POINTER;
    }

    *outProvider                                                = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (! snapshot || ! snapshot->alive || ! snapshot->hasRetainedRoot || ! snapshot->focusedFragment.has_value())
    {
        return S_OK;
    }

    const AccessibilityFocusedFragmentSnapshot& focusedFragment = snapshot->focusedFragment.value();
    HoldFocusResolutionForTest(_hwnd, true);
    switch (focusedFragment.kind)
    {
        case AccessibilityFragmentKind::TreeItem:
        case AccessibilityFragmentKind::GridRow:
        case AccessibilityFragmentKind::TabItem:
        case AccessibilityFragmentKind::Control:
        {
            const auto* expected = FindControlNavigationRecord(*snapshot, focusedFragment.path);
            if (! expected)
                return S_OK;
            const auto identity = CaptureControlIdentity(*expected);
            if (focusedFragment.kind == AccessibilityFragmentKind::TreeItem)
                *outProvider = CreateTreeItemProvider(focusedFragment.path, focusedFragment.treeItemId, identity);
            else if (focusedFragment.kind == AccessibilityFragmentKind::GridRow)
                *outProvider = CreateGridRowProvider(*snapshot, focusedFragment.path, focusedFragment.gridRowId, identity);
            else if (focusedFragment.kind == AccessibilityFragmentKind::TabItem)
                *outProvider = CreateTabItemProvider(focusedFragment.path, focusedFragment.gridRowId, identity);
            else
                *outProvider = CreateControlProvider(focusedFragment.path, identity);
            break;
        }
        case AccessibilityFragmentKind::Root:
        case AccessibilityFragmentKind::GridHeader:
        case AccessibilityFragmentKind::GridCell:
        case AccessibilityFragmentKind::TextFieldPasswordRevealButton: return S_OK;
    }

    return S_OK;
}

HRESULT AccessibilityProvider::Invoke() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::Invoke;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteInvokeOnWindowThread(); });
}

HRESULT AccessibilityProvider::Toggle() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::Toggle;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteToggleOnWindowThread(); });
}

HRESULT AccessibilityProvider::get_ToggleState(ToggleState* outState) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outState)
        *outState = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outState)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsTogglePattern(cell.value()) || ! cell->cellRecord)
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outState = cell->cellRecord->gridCellChecked ? ToggleState_On : ToggleState_Off;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsToggle)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outState = record->controlToggleState;
    return S_OK;
}

HRESULT AccessibilityProvider::GetVisibleRanges(SAFEARRAY** outRanges) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRanges)
        *outRanges = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outRanges)
    {
        return E_POINTER;
    }

    *outRanges                                                  = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    wil::com_ptr_nothrow<ITextRangeProvider> range;
    if (record->controlSupportsText2)
    {
        if (! record->Text().controlTextVisibleRange)
            return SetTextRangeProviderArray(outRanges, {});
        const auto [first, last] = *record->Text().controlTextVisibleRange;
        range.attach(CreateTextRangeProvider(record->path, first, last, CaptureControlIdentity(*record)));
    }
    else
        range.attach(CreateTextDocumentRangeProvider(*record));
    if (! range)
    {
        return E_OUTOFMEMORY;
    }

    ITextRangeProvider* rawRanges[] = {range.get()};
    const HRESULT hr                = SetTextRangeProviderArray(outRanges, rawRanges);
    Debug::Perf::Emit(L"dxui.uia.text_range_us", L"visible-ranges", Debug::Perf::ElapsedUs(startedAt), 1u, record->Text().controlAccessibleText.size(), hr);
    return hr;
}

HRESULT AccessibilityProvider::RangeFromChild(IRawElementProviderSimple* childElement, ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRange)
        return E_POINTER;
    const auto* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
    const auto* child  = dynamic_cast<RichSemanticElementProvider*>(childElement);
    if (! child || ! record || ! record->HasCurrentRichSemantic() || ! child->Matches(*record))
        return E_INVALIDARG;
    const auto source = record->RichSemantic()->Elements()[child->Element()].source;
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    range.attach(CreateTextRangeProvider(record->path, source.first, source.last, CaptureControlIdentity(*record)));
    if (! range)
        return E_OUTOFMEMORY;
    const auto latest        = CaptureSnapshot();
    const auto* latestRecord = latest ? ResolveSnapshotControlRecord(*latest, _kind, _path) : nullptr;
    if (! latestRecord || ! child->Matches(*latestRecord))
        return UIA_E_ELEMENTNOTAVAILABLE;
    static_cast<AccessibilityTextRangeProvider*>(range.get())->BindSemanticElement(record->RichSemantic(), child->Element());
    *outRange = range.detach();
    return S_OK;
}

HRESULT AccessibilityProvider::RangeFromPoint(UiaPoint point, ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outRange)
    {
        return E_POINTER;
    }

    *outRange                                                   = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    AccessibilityUiActionRequest request{};
    request.provider       = this;
    request.kind           = AccessibilityUiActionKind::ResolveTextRangeFromPoint;
    request.textRangePoint = point;

    const HRESULT resolveHr = IsCurrentThreadWindowThread() ? RunUiThreadAction(request) : DispatchActionToWindowThread(request);
    if (FAILED(resolveHr) || resolveHr != S_OK)
    {
        return resolveHr;
    }

    *outRange        = CreateTextRangeProvider(record->path, request.textRangeResultStart, request.textRangeResultStart, CaptureControlIdentity(*record));
    const HRESULT hr = *outRange ? S_OK : E_OUTOFMEMORY;
    Debug::Perf::Emit(
        L"dxui.uia.text_range_us", L"range-from-point", Debug::Perf::ElapsedUs(startedAt), request.textRangeResultStart, request.textRangeTextLength, hr);
    return hr;
}

HRESULT AccessibilityProvider::ExecuteResolveTextRangeFromPointOnWindowThread(UiaPoint point, size_t& outCaretIndex, size_t& outTextLength)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    outCaretIndex = 0u;
    outTextLength = 0u;

    ControlHost* host      = ResolveHost();
    const Control* control = ResolveControl();
    if (! host || ! control || ! SupportsTextPattern(control))
    {
        return UIA_E_NOTSUPPORTED;
    }

    const std::wstring text = GetControlAccessibleTextRangeText(control);
    outTextLength           = text.size();
    if (! std::isfinite(point.x) || ! std::isfinite(point.y) || point.x < LONG_MIN || point.x > LONG_MAX || point.y < LONG_MIN || point.y > LONG_MAX)
        return E_INVALIDARG;
    const POINT pointScreen{static_cast<LONG>(std::lround(point.x)), static_cast<LONG>(std::lround(point.y))};
    std::optional<PointDip> pointDip;
    if (_target->embedded)
    {
        const auto snapshot = CaptureSnapshot();
        if (! snapshot)
            return UIA_E_ELEMENTNOTAVAILABLE;
        pointDip = PointDip{static_cast<float>((point.x - snapshot->placement.viewport.left) * snapshot->pixelsToDipScale),
                            static_cast<float>((point.y - snapshot->placement.viewport.top) * snapshot->pixelsToDipScale)};
    }
    else
        pointDip = host->ScreenPointToDipPoint(pointScreen);
    if (! pointDip)
    {
        return E_INVALIDARG;
    }

    // W5.3: the point as shown, in the control's own coordinates (every hit test below reads them).
    const D2D1_POINT_2F hitPoint = RenderEffectsAccess::MapPointIn(*control, D2D1::Point2F(pointDip->x, pointDip->y));
    size_t caretIndex            = 0u;
    if (const std::optional<size_t> hitIndex = control->TryHitTestTextInputPoint(*host, hitPoint); hitIndex.has_value())
    {
        caretIndex = (std::min)(hitIndex.value(), text.size());
    }
    else if (const auto* comboBox = AccessibilityAs<ComboBox>(control); comboBox && comboBox->IsEditable())
    {
        caretIndex = comboBox->HitTestEditableCaretIndex(*host, hitPoint);
    }
    else
    {
        caretIndex = HitTestCaretIndexDip(
            host, text, FontRole::Body, ResolveTextPatternViewportRect(control), 0.0f, hitPoint, ResolveReadingDirection(control->GetFlowDirection()));
    }

    outCaretIndex = caretIndex;
    return S_OK;
}

HRESULT AccessibilityProvider::get_DocumentRange(ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outRange)
    {
        return E_POINTER;
    }

    *outRange                                                   = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outRange        = CreateTextDocumentRangeProvider(*record);
    const HRESULT hr = *outRange ? S_OK : E_OUTOFMEMORY;
    Debug::Perf::Emit(L"dxui.uia.text_range_us", L"document-range", Debug::Perf::ElapsedUs(startedAt), record->Text().controlAccessibleText.size(), 0u, hr);
    return hr;
}

HRESULT AccessibilityProvider::get_SupportedTextSelection(SupportedTextSelection* outSupportedSelection) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outSupportedSelection)
        *outSupportedSelection = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outSupportedSelection)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outSupportedSelection = SupportedTextSelection_Single;
    return S_OK;
}

// The text a composition or conversion-target range keeps: one copy of the field's text, made once when the range is
// created and shared by its clones. A held range therefore retains that text, never the snapshot it was read from, however
// long a client holds it; reading it costs no copy per call.
[[nodiscard]] PinnedRangeText CopyRangeTextOverride(std::wstring_view text) noexcept
{
    try
    {
        auto copy = std::make_shared<const std::wstring>(text);
        const std::wstring_view view(*copy);
        return PinnedRangeText{std::move(copy), view};
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation(text.size() * sizeof(wchar_t));
    }
}

HRESULT AccessibilityProvider::GetActiveComposition(ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outRange)
    {
        return E_POINTER;
    }

    *outRange                                                   = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    if (! record->Text().controlTextCompositionStart || ! record->Text().controlTextCompositionEnd)
    {
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"active-composition", Debug::Perf::ElapsedUs(startedAt), 0u, 0u, S_OK);
        return S_OK;
    }

    const TextRangeSpan range = ClampTextRangeSpan(
        record->Text().controlTextCompositionStart.value(), record->Text().controlTextCompositionEnd.value(), record->Text().controlAccessibleText.size());
    *outRange = record->controlSupportsText2
                    ? CreateTextRangeProvider(record->path, range.start, range.end, CaptureControlIdentity(*record))
                    : CreateTextRangeProvider(
                          record->path, range.start, range.end, CopyRangeTextOverride(record->Text().controlAccessibleText), CaptureControlIdentity(*record));
    const HRESULT hr = *outRange ? S_OK : E_OUTOFMEMORY;
    Debug::Perf::Emit(L"dxui.uia.text_range_us",
                      L"active-composition",
                      Debug::Perf::ElapsedUs(startedAt),
                      range.end - range.start,
                      record->Text().controlAccessibleText.size(),
                      hr);
    return hr;
}

HRESULT AccessibilityProvider::GetConversionTarget(ITextRangeProvider** outRange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRange)
        *outRange = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto startedAt = std::chrono::steady_clock::now();
    if (! outRange)
    {
        return E_POINTER;
    }

    *outRange                                                   = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsText)
    {
        return UIA_E_NOTSUPPORTED;
    }

    if (! record->Text().controlTextConversionTargetStart || ! record->Text().controlTextConversionTargetEnd)
    {
        Debug::Perf::Emit(L"dxui.uia.text_range_us", L"conversion-target", Debug::Perf::ElapsedUs(startedAt), 0u, 0u, S_OK);
        return S_OK;
    }

    const TextRangeSpan range = ClampTextRangeSpan(record->Text().controlTextConversionTargetStart.value(),
                                                   record->Text().controlTextConversionTargetEnd.value(),
                                                   record->Text().controlAccessibleText.size());
    *outRange = record->controlSupportsText2
                    ? CreateTextRangeProvider(record->path, range.start, range.end, CaptureControlIdentity(*record))
                    : CreateTextRangeProvider(
                          record->path, range.start, range.end, CopyRangeTextOverride(record->Text().controlAccessibleText), CaptureControlIdentity(*record));
    const HRESULT hr = *outRange ? S_OK : E_OUTOFMEMORY;
    Debug::Perf::Emit(L"dxui.uia.text_range_us",
                      L"conversion-target",
                      Debug::Perf::ElapsedUs(startedAt),
                      range.end - range.start,
                      record->Text().controlAccessibleText.size(),
                      hr);
    return hr;
}

HRESULT AccessibilityProvider::GetCaretRange(BOOL* active, ITextRangeProvider** range) noexcept
{
    const Failure::Scope outerFailureScope;
    if (active)
        *active = FALSE;
    if (range)
        *range = nullptr;
    if (! active || ! range)
        return E_POINTER;
    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
    if (! record || ! record->controlSupportsText2)
        return UIA_E_NOTSUPPORTED;
    *active          = record->controlHasFocus && record->controlEnabled;
    const auto caret = std::min(record->Text().controlTextCaretIndex, record->Text().controlAccessibleText.size());
    // Rich ranges retain offsets and identity; their source already belongs to
    // the immutable published record. No full-document copy per caret query.
    *range = CreateTextRangeProvider(record->path, caret, caret, CaptureControlIdentity(*record));
    return *range ? S_OK : E_OUTOFMEMORY;
}
HRESULT AccessibilityProvider::RangeFromAnnotation(IRawElementProviderSimple* annotation, ITextRangeProvider** range) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! range)
        return E_POINTER;
    *range              = nullptr;
    const auto snapshot = CaptureSnapshot();
    if (! snapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    const auto* record = ResolveSnapshotControlRecord(*snapshot, _kind, _path);
    const auto* peer   = dynamic_cast<const RichAnnotationProvider*>(annotation);
    if (! record || ! record->controlSupportsText2)
        return UIA_E_NOTSUPPORTED;
    if (! peer || ! peer->BelongsTo(_target, _hwnd, *record))
        return E_INVALIDARG;
    const auto source = peer->Source(*record);
    *range            = CreateTextRangeProvider(record->path, source.first, source.last, CaptureControlIdentity(*record));
    return *range ? S_OK : E_OUTOFMEMORY;
}

HRESULT AccessibilityProvider::SetValue(LPCWSTR value) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        // The client's string is bounded before it is copied for the window thread, as the window-thread path bounds it.
        if (value && wcsnlen(value, 65537) > 65536)
            return E_INVALIDARG;
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::SetStringValue;
        try
        {
            request.stringValue = value ? value : L"";
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteSetStringValueOnWindowThread(value); });
}

HRESULT AccessibilityProvider::SetValue(double value) noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider    = this;
        request.kind        = AccessibilityUiActionKind::SetRangeValue;
        request.numberValue = value;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteSetRangeValueOnWindowThread(value); });
}

HRESULT AccessibilityProvider::get_Value(BSTR* outValue) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outValue)
        *outValue = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outValue)
    {
        return E_POINTER;
    }

    *outValue = nullptr;
    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsValuePattern(cell.value()) || ! cell->cellRecord)
        {
            return UIA_E_NOTSUPPORTED;
        }

        const std::wstring& value = cell->cellRecord->gridCellAccessibleText;
        *outValue                 = SysAllocStringLen(value.data(), static_cast<UINT>(value.size()));
        return (*outValue || value.empty()) ? S_OK : E_OUTOFMEMORY;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->controlSupportsValue)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outValue = SysAllocStringLen(record->controlAccessibleValue.data(), static_cast<UINT>(record->controlAccessibleValue.size()));
    return (*outValue || record->controlAccessibleValue.empty()) ? S_OK : E_OUTOFMEMORY;
}

HRESULT AccessibilityProvider::get_Value(double* outValue) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outValue)
        *outValue = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outValue)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsRangeValuePattern(cell.value()) || ! cell->cellRecord)
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outValue = cell->cellRecord->gridCellRangeValue;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && record->controlSupportsRangeValue)
    {
        *outValue = record->Range().controlRangeValue;
        return S_OK;
    }
    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_IsReadOnly(BOOL* outReadOnly) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outReadOnly)
        *outReadOnly = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outReadOnly)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || (! SnapshotGridCellSupportsValuePattern(cell.value()) && ! SnapshotGridCellSupportsRangeValuePattern(cell.value())))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outReadOnly = TRUE;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || (! record->controlSupportsValue && ! record->controlSupportsRangeValue))
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outReadOnly = record->controlValueReadOnly ? TRUE : FALSE;
    return S_OK;
}

HRESULT AccessibilityProvider::get_Maximum(double* outMaximum) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outMaximum)
        *outMaximum = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outMaximum)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsRangeValuePattern(cell.value()))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outMaximum = 1.0;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && record->controlSupportsRangeValue)
    {
        *outMaximum = record->Range().controlRangeMaximum;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_Minimum(double* outMinimum) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outMinimum)
        *outMinimum = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outMinimum)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsRangeValuePattern(cell.value()))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outMinimum = 0.0;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && record->controlSupportsRangeValue)
    {
        *outMinimum = record->Range().controlRangeMinimum;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_LargeChange(double* outLargeChange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outLargeChange)
        *outLargeChange = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outLargeChange)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsRangeValuePattern(cell.value()))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outLargeChange = 0.0;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && record->controlSupportsRangeValue)
    {
        *outLargeChange = record->Range().controlRangeLargeChange;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_SmallChange(double* outSmallChange) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outSmallChange)
        *outSmallChange = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outSmallChange)
    {
        return E_POINTER;
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot   = CaptureSnapshot();
        const std::optional<AccessibilityGridCellSnapshotRecord> cell = (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
                                                                            ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex)
                                                                            : std::nullopt;
        if (! cell || ! SnapshotGridCellSupportsRangeValuePattern(cell.value()))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outSmallChange = 0.0;
        return S_OK;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && record->controlSupportsRangeValue)
    {
        *outSmallChange = record->Range().controlRangeSmallChange;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::GetSelection(SAFEARRAY** outSelection) noexcept
try
{
    const Failure::Scope outerFailureScope;
    if (outSelection)
        *outSelection = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outSelection)
    {
        return E_POINTER;
    }

    *outSelection                                               = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (record && SnapshotSupportsSelectionProvider(*record))
    {
        std::vector<wil::com_ptr_nothrow<IRawElementProviderSimple>> selectionProviders(0u);
        if (record->isTree)
        {
            if (! record->Tree().selectedTreeItemIds.empty())
            {
                // Every selected item that is a visible row, in visible order.
                selectionProviders.reserve(record->Tree().selectedTreeItemIds.size());
                for (const uint64_t itemId : record->Tree().selectedTreeItemIds)
                {
                    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
                    fragment.attach(CreateTreeItemProvider(record->path, itemId, CaptureControlIdentity(*record)));
                    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
                    if (! fragment || FAILED(fragment.query_to(simple.put())))
                    {
                        return E_OUTOFMEMORY;
                    }
                    selectionProviders.push_back(std::move(simple));
                }
            }
        }
        else if (record->isGrid)
        {
            selectionProviders.reserve(record->Grid().selectedGridRowIds.size());
            for (const uint64_t rowId : record->Grid().selectedGridRowIds)
            {
                wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
                fragment.attach(CreateGridRowProvider(*snapshot, record->path, rowId, CaptureControlIdentity(*record)));
                wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
                if (! fragment || FAILED(fragment.query_to(simple.put())))
                {
                    return E_OUTOFMEMORY;
                }
                selectionProviders.push_back(std::move(simple));
            }
        }
        else if (record->isTabControl && record->Tabs().selectedTabId != 0u)
        {
            wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
            fragment.attach(CreateTabItemProvider(record->path, record->Tabs().selectedTabId, CaptureControlIdentity(*record)));
            wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
            if (! fragment || FAILED(fragment.query_to(simple.put())))
            {
                return E_OUTOFMEMORY;
            }
            selectionProviders.push_back(std::move(simple));
        }
        else if (static_cast<bool>(record->radioGroup))
        {
            selectionProviders.reserve(record->radioGroup->selectedPaths.size());
            for (const auto& path : record->radioGroup->selectedPaths)
            {
                const auto* choice = FindControlNavigationRecord(*snapshot, path);
                if (! choice || ! choice->controlSupportsSelectionItem || ! choice->controlSelectionItemSelected)
                    continue;
                auto simple = CreateControlElement(_target, _hwnd, path, CaptureControlIdentity(*choice));
                if (! simple)
                    return E_OUTOFMEMORY;
                selectionProviders.push_back(std::move(simple));
            }
        }

        std::vector<IRawElementProviderSimple*> rawProviders(0u);
        rawProviders.reserve(selectionProviders.size());
        for (const auto& provider : selectionProviders)
        {
            rawProviders.push_back(provider.get());
        }

        return SetProviderArray(outSelection, rawProviders);
    }

    const AccessibilityControlNavigationSnapshot* textRecord =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (textRecord && textRecord->controlSupportsText)
    {
        wil::com_ptr_nothrow<ITextRangeProvider> range;
        if (! textRecord->controlSupportsText2 && ! textRecord->Text().controlTextSelectionBoundsDip.empty())
        {
            range.attach(CreateTextRangeProvider(textRecord->path,
                                                 textRecord->Text().controlTextSelectionStart,
                                                 textRecord->Text().controlTextSelectionEnd,
                                                 textRecord->Text().controlTextSelectionBoundsDip,
                                                 CaptureControlIdentity(*textRecord)));
        }
        else
        {
            range.attach(CreateTextRangeProvider(textRecord->path,
                                                 textRecord->Text().controlTextSelectionStart,
                                                 textRecord->Text().controlTextSelectionEnd,
                                                 CaptureControlIdentity(*textRecord)));
        }
        if (! range)
        {
            return E_OUTOFMEMORY;
        }

        ITextRangeProvider* rawRanges[] = {range.get()};
        return SetTextRangeProviderArray(outSelection, rawRanges);
    }

    return UIA_E_NOTSUPPORTED;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}

HRESULT AccessibilityProvider::get_CanSelectMultiple(BOOL* outCanSelectMultiple) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outCanSelectMultiple)
        *outCanSelectMultiple = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outCanSelectMultiple)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! SnapshotSupportsSelectionProvider(*record))
    {
        return UIA_E_NOTSUPPORTED;
    }

    if (record->isTree)
    {
        *outCanSelectMultiple = record->Tree().treeCanSelectMultiple ? TRUE : FALSE;
        return S_OK;
    }
    if (record->isGrid)
    {
        *outCanSelectMultiple = record->Grid().gridCanSelectMultiple ? TRUE : FALSE;
        return S_OK;
    }
    if (record->isTabControl || static_cast<bool>(record->radioGroup))
    {
        *outCanSelectMultiple = FALSE;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_IsSelectionRequired(BOOL* outIsSelectionRequired) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outIsSelectionRequired)
        *outIsSelectionRequired = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outIsSelectionRequired)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! SnapshotSupportsSelectionProvider(*record))
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outIsSelectionRequired = record->isTabControl ? TRUE : FALSE;
    return S_OK;
}

HRESULT AccessibilityProvider::GetRowHeaders(SAFEARRAY** outRowHeaders) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRowHeaders)
        *outRowHeaders = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRowHeaders)
    {
        return E_POINTER;
    }

    *outRowHeaders                                              = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->isGrid)
    {
        return UIA_E_NOTSUPPORTED;
    }

    return SetProviderArray(outRowHeaders, {});
}

HRESULT AccessibilityProvider::GetColumnHeaders(SAFEARRAY** outColumnHeaders) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outColumnHeaders)
        *outColumnHeaders = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outColumnHeaders)
    {
        return E_POINTER;
    }

    *outColumnHeaders                                           = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->isGrid)
    {
        return UIA_E_NOTSUPPORTED;
    }

    std::vector<wil::com_ptr_nothrow<IRawElementProviderSimple>> headerProviders;
    headerProviders.reserve(record->Grid().gridHeaders.size());
    for (const AccessibilityGridHeaderSnapshotRecord& header : record->Grid().gridHeaders)
    {
        const size_t columnIndex = header.columnIndex;
        wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
        fragment.attach(CreateGridHeaderProvider(record->path, columnIndex, CaptureControlIdentity(*record)));
        wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
        if (! fragment || FAILED(fragment.query_to(simple.put())))
        {
            return E_OUTOFMEMORY;
        }

        headerProviders.push_back(std::move(simple));
    }

    std::vector<IRawElementProviderSimple*> rawProviders;
    rawProviders.reserve(headerProviders.size());
    for (const auto& provider : headerProviders)
    {
        rawProviders.push_back(provider.get());
    }

    return SetProviderArray(outColumnHeaders, rawProviders);
}

HRESULT AccessibilityProvider::get_RowOrColumnMajor(RowOrColumnMajor* outRowOrColumnMajor) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRowOrColumnMajor)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
    if (! record || ! record->isGrid)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outRowOrColumnMajor = RowOrColumnMajor_Indeterminate;
    return S_OK;
}

HRESULT AccessibilityProvider::Select() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::Select;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteSelectOnWindowThread(); });
}

HRESULT AccessibilityProvider::AddToSelection() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::AddToSelection;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteAddToSelectionOnWindowThread(); });
}

HRESULT AccessibilityProvider::RemoveFromSelection() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::RemoveFromSelection;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteRemoveFromSelectionOnWindowThread(); });
}

HRESULT AccessibilityProvider::get_IsSelected(BOOL* outSelected) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outSelected)
        *outSelected = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outSelected)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        if (! record || ! SnapshotContainsTreeItem(*record, _treeItemId))
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        *outSelected = SnapshotTreeItemIsSelected(*record, _treeItemId) ? TRUE : FALSE;
        return S_OK;
    }

    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        if (! record || ! SnapshotSupportsGridSelectionItem(*record, _gridRowId))
        {
            return UIA_E_NOTSUPPORTED;
        }

        *outSelected = SnapshotGridRowIsSelected(*record, _gridRowId) ? TRUE : FALSE;
        return S_OK;
    }

    if (_kind == AccessibilityFragmentKind::TabItem)
    {
        if (! record || ! FindSnapshotTabItemRecord(*record, _gridRowId))
            return UIA_E_ELEMENTNOTAVAILABLE;
        *outSelected = record->Tabs().selectedTabId == _gridRowId ? TRUE : FALSE;
        return S_OK;
    }

    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
    {
        const AccessibilityControlNavigationSnapshot* const control =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
        if (! control || ! control->controlSupportsSelectionItem)
            return UIA_E_NOTSUPPORTED;
        *outSelected = control->controlSelectionItemSelected ? TRUE : FALSE;
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

HRESULT AccessibilityProvider::get_SelectionContainer(IRawElementProviderSimple** outContainer) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outContainer)
        *outContainer = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outContainer)
    {
        return E_POINTER;
    }

    *outContainer                                               = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
    {
        const AccessibilityControlNavigationSnapshot* const control =
            (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path) : nullptr;
        if (! control || ! control->controlSupportsSelectionItem)
            return UIA_E_NOTSUPPORTED;
        if (control->path.depth == 0u)
            return S_OK;
        auto parentPath = control->path;
        --parentPath.depth;
        const auto* group = FindControlNavigationRecord(*snapshot, parentPath);
        if (! group || ! static_cast<bool>(group->radioGroup))
            return S_OK;
        auto container = CreateControlElement(_target, _hwnd, group->path, CaptureControlIdentity(*group));
        if (! container)
            return E_OUTOFMEMORY;
        *outContainer = container.detach();
        return S_OK;
    }
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindControlNavigationRecord(*snapshot, _path) : nullptr;
    const bool treeItemSupported = _kind == AccessibilityFragmentKind::TreeItem && record && SnapshotContainsTreeItem(*record, _treeItemId);
    const bool tabItemSupported  = _kind == AccessibilityFragmentKind::TabItem && record && FindSnapshotTabItemRecord(*record, _gridRowId);
    const bool gridRowSupported  = _kind == AccessibilityFragmentKind::GridRow && record && SnapshotSupportsGridSelectionItem(*record, _gridRowId);
    if (! treeItemSupported && ! gridRowSupported && ! tabItemSupported)
    {
        if (_kind == AccessibilityFragmentKind::TreeItem || _kind == AccessibilityFragmentKind::TabItem)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        return UIA_E_NOTSUPPORTED;
    }

    // The tree's, grid's or tab control's own element: the window's root element when that is the one control it stands for.
    wil::com_ptr_nothrow<IRawElementProviderSimple> container = CreateControlElement(_target, _hwnd, _path, CaptureControlIdentity(*record));
    if (! container)
    {
        return E_OUTOFMEMORY;
    }

    *outContainer = container.detach();
    return S_OK;
}

HRESULT AccessibilityProvider::Expand() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::Expand;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteExpandOnWindowThread(true); });
}

HRESULT AccessibilityProvider::Collapse() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::Collapse;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteExpandOnWindowThread(false); });
}

HRESULT AccessibilityProvider::get_ExpandCollapseState(ExpandCollapseState* outState) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outState)
        *outState = ExpandCollapseState_LeafNode;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outState)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const AccessibilityControlNavigationSnapshot* record =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot)
            ? ((_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root) ? ResolveSnapshotControlRecord(*snapshot, _kind, _path)
                                                                                                         : FindControlNavigationRecord(*snapshot, _path))
            : nullptr;
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
    {
        if (! record)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (! record->controlDisclosureExpanded.has_value())
        {
            return UIA_E_NOTSUPPORTED;
        }
        *outState = record->controlDisclosureExpanded.value() ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
        return S_OK;
    }
    const auto item = record ? FindSnapshotTreeItemRecord(*record, _treeItemId) : std::nullopt;
    if (! item)
    {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (! item->hasChildren)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outState = item->expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
    return S_OK;
}

HRESULT AccessibilityProvider::get_Row(int* outRow) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRow)
        *outRow = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRow)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell || cell->rowIndex > static_cast<size_t>((std::numeric_limits<int>::max)()))
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outRow = static_cast<int>(cell->rowIndex);
    return S_OK;
}

HRESULT AccessibilityProvider::get_Column(int* outColumn) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outColumn)
        *outColumn = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outColumn)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    // The column a reader sees it in: its display position, which a reorder changes.
    const std::optional<size_t> displayIndex = cell ? GridDisplayIndexOfColumn(*cell->controlRecord, cell->columnIndex) : std::nullopt;
    if (! displayIndex || displayIndex.value() > static_cast<size_t>((std::numeric_limits<int>::max)()))
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outColumn = static_cast<int>(displayIndex.value());
    return S_OK;
}

HRESULT AccessibilityProvider::get_RowSpan(int* outRowSpan) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRowSpan)
        *outRowSpan = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRowSpan)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outRowSpan = 1;
    return S_OK;
}

HRESULT AccessibilityProvider::get_ColumnSpan(int* outColumnSpan) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outColumnSpan)
        *outColumnSpan = {};

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outColumnSpan)
    {
        return E_POINTER;
    }

    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell)
    {
        return UIA_E_NOTSUPPORTED;
    }

    *outColumnSpan = 1;
    return S_OK;
}

HRESULT AccessibilityProvider::get_ContainingGrid(IRawElementProviderSimple** outContainingGrid) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outContainingGrid)
        *outContainingGrid = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outContainingGrid)
    {
        return E_POINTER;
    }

    *outContainingGrid                                          = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell)
    {
        return UIA_E_NOTSUPPORTED;
    }

    // The grid's own element: the window's root element when that is the one control it stands for.
    wil::com_ptr_nothrow<IRawElementProviderSimple> grid = CreateControlElement(_target, _hwnd, _path, CaptureControlIdentity(*cell->controlRecord));
    if (! grid)
    {
        return E_OUTOFMEMORY;
    }

    *outContainingGrid = grid.detach();
    return S_OK;
}

HRESULT AccessibilityProvider::GetRowHeaderItems(SAFEARRAY** outRowHeaderItems) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outRowHeaderItems)
        *outRowHeaderItems = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outRowHeaderItems)
    {
        return E_POINTER;
    }

    *outRowHeaderItems                                          = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell || cell->controlRecord->Grid().gridHeaders.empty())
    {
        return UIA_E_NOTSUPPORTED;
    }

    return SetProviderArray(outRowHeaderItems, {});
}

HRESULT AccessibilityProvider::GetColumnHeaderItems(SAFEARRAY** outColumnHeaderItems) noexcept
{
    const Failure::Scope outerFailureScope;
    if (outColumnHeaderItems)
        *outColumnHeaderItems = nullptr;

    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! outColumnHeaderItems)
    {
        return E_POINTER;
    }

    *outColumnHeaderItems                                       = nullptr;
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = CaptureSnapshot();
    const std::optional<AccessibilityGridCellSnapshotRecord> cell =
        (snapshot && snapshot->alive && snapshot->hasRetainedRoot) ? FindSnapshotGridCellRecord(*snapshot, _path, _gridRowId, _gridColumnIndex) : std::nullopt;
    if (! cell || cell->controlRecord->Grid().gridHeaders.empty())
    {
        return UIA_E_NOTSUPPORTED;
    }

    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    fragment.attach(CreateGridHeaderProvider(_path, cell->columnIndex, CaptureControlIdentity(*cell->controlRecord)));
    wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
    if (! fragment || FAILED(fragment.query_to(simple.put())))
    {
        return E_OUTOFMEMORY;
    }

    IRawElementProviderSimple* provider = simple.get();
    return SetProviderArray(outColumnHeaderItems, std::span<IRawElementProviderSimple* const>(&provider, 1u));
}

HRESULT AccessibilityProvider::ScrollIntoView() noexcept
{
    const Failure::Scope outerFailureScope;
    const auto site      = _target && _target->embedded && IsCurrentThreadWindowThread() ? _target->site : nullptr;
    const auto completed = wil::scope_exit([&]
    {
        if (site)
            site->ActionCompleted();
    });
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! IsCurrentThreadWindowThread())
    {
        AccessibilityUiActionRequest request{};
        request.provider = this;
        request.kind     = AccessibilityUiActionKind::ScrollIntoView;
        return DispatchActionToWindowThread(request);
    }

    return RunUiThreadAction([&] { return ExecuteScrollIntoViewOnWindowThread(); });
}

HRESULT AccessibilityProvider::RevealGridItemOnWindowThread(bool includeColumn)
{
    const Failure::Scope outerFailureScope;
    Grid* const grid = ResolveMutableGridControl();
    size_t rowIndex  = 0u;
    if (! grid || ! ResolveGridRowIndex(rowIndex))
        return UIA_E_ELEMENTNOTAVAILABLE;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*grid);
    // A row inside a collapsed group has no place to scroll to.
    if (! grid->FindVisibleRowOrdinal(rowIndex))
        return lifetime.expired() || ResolveMutableGridControl() != grid ? static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE)
                                                                         : static_cast<HRESULT>(UIA_E_INVALIDOPERATION);
    if (lifetime.expired() || ResolveMutableGridControl() != grid)
        return UIA_E_ELEMENTNOTAVAILABLE;
    ControlModelQueryAccess::RevealGridItem(*grid, rowIndex, includeColumn ? std::optional<size_t>{_gridColumnIndex} : std::nullopt);
    return lifetime.expired() || ResolveMutableGridControl() != grid ? static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE) : S_OK;
}

HRESULT AccessibilityProvider::ExecuteScrollIntoViewOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (_kind != AccessibilityFragmentKind::GridRow && _kind != AccessibilityFragmentKind::GridCell)
        return UIA_E_NOTSUPPORTED;
    if (const HRESULT revealed = RevealGridItemOnWindowThread(_kind == AccessibilityFragmentKind::GridCell); FAILED(revealed))
        return revealed;
    // The viewport moved: bounds, offscreen states and point hits change with it.
    if (ControlHost* const host = ResolveHost())
        RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    return S_OK;
}

ControlHost* AccessibilityProvider::ResolveHost() const noexcept
{
    if (! CaptureSnapshot())
        return nullptr;
    return _target ? _target->ResolveHost() : nullptr;
}

const Control* AccessibilityProvider::ResolveRootControl() const noexcept
{
    ControlHost* host = ResolveHost();
    return host ? host->GetRoot() : nullptr;
}

bool AccessibilityProvider::ResolveControlPath(ControlPath& outPath) const noexcept
{
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton ||
        _kind == AccessibilityFragmentKind::TabItem)
    {
        outPath = _path;
        return true;
    }

    if (_kind == AccessibilityFragmentKind::Root)
    {
        return TryResolveSingleSemanticRootControlPath(ResolveRootControl(), outPath);
    }

    return false;
}

const Control* AccessibilityProvider::ResolveControl() const noexcept
{
    ControlPath path{};
    if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    if (! host || ! IsControlPathVisible(host->GetRoot(), path))
        return nullptr;
    return ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity);
}

Control* AccessibilityProvider::ResolveMutableControl() const noexcept
{
    ControlPath path{};
    if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    if (! host || ! IsControlPathVisible(host->GetRoot(), path))
        return nullptr;
    return ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity);
}

const Tree* AccessibilityProvider::ResolveTreeControl() const noexcept
{
    ControlPath path{};
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        path = _path;
    }
    else if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    return host ? AccessibilityAs<Tree>(ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity)) : nullptr;
}

Tree* AccessibilityProvider::ResolveMutableTreeControl() const noexcept
{
    ControlPath path{};
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        path = _path;
    }
    else if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    return host ? AccessibilityAs<Tree>(ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity)) : nullptr;
}

const Grid* AccessibilityProvider::ResolveGridControl() const noexcept
{
    ControlPath path{};
    if (_kind == AccessibilityFragmentKind::GridHeader || _kind == AccessibilityFragmentKind::GridRow || _kind == AccessibilityFragmentKind::GridCell)
    {
        path = _path;
    }
    else if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    return host ? AccessibilityAs<Grid>(ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity)) : nullptr;
}

Grid* AccessibilityProvider::ResolveMutableGridControl() const noexcept
{
    ControlPath path{};
    if (_kind == AccessibilityFragmentKind::GridHeader || _kind == AccessibilityFragmentKind::GridRow || _kind == AccessibilityFragmentKind::GridCell)
    {
        path = _path;
    }
    else if (! ResolveControlPath(path))
    {
        return nullptr;
    }

    ControlHost* host = ResolveHost();
    return host ? AccessibilityAs<Grid>(ResolveIdentifiedControlAtPath(host->GetRoot(), path, _identity)) : nullptr;
}

bool AccessibilityProvider::ResolveTreeVisibleIndex(size_t& outVisibleIndex) const noexcept
{
    const Tree* tree  = ResolveTreeControl();
    const auto* model = tree ? tree->GetModel() : nullptr;
    if (! tree || ! model)
    {
        return false;
    }

    const auto lifetime = GetControlLifetimeToken(*tree);
    const BorrowedControlModelGuard<Tree, ITreeModel> modelGuard(*tree, lifetime, model);
    const std::optional<size_t> visibleIndex = model->FindVisibleItemById(_treeItemId);
    if (! visibleIndex || ! modelGuard.IsCurrent() || ResolveTreeControl() != tree)
    {
        return false;
    }

    outVisibleIndex = visibleIndex.value();
    return true;
}

bool AccessibilityProvider::ResolveTreeItemData(TreeItemData& outItem) const noexcept
{
    const Tree* tree    = ResolveTreeControl();
    const auto* model   = tree ? tree->GetModel() : nullptr;
    size_t visibleIndex = 0u;
    if (! model)
        return false;
    const auto lifetime = GetControlLifetimeToken(*tree);
    const BorrowedControlModelGuard<Tree, ITreeModel> modelGuard(*tree, lifetime, model);
    const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && ResolveTreeControl() == tree; };
    if (! ResolveTreeVisibleIndex(visibleIndex) || ! isCurrent())
    {
        return false;
    }

    // W10.3: a row the model has not got answers with its identity and structure, and the Tree's text for its state.
    ModelRowState state = ModelRowState::Ready;
    if (const ITreeRowAvailability* const availability = EmbeddedAccessibilityAccess::TreeRowAvailability(*tree))
    {
        state = availability->GetRowRun(visibleIndex, 1u).state;
        if (! isCurrent())
            return false;
    }
    if (! TryControlCallback([&] { model->GetVisibleItem(visibleIndex, outItem); }))
        return false;
    if (state != ModelRowState::Ready)
    {
        const std::wstring_view stateText = EmbeddedAccessibilityAccess::TreeRowStateText(*tree, state);
        if (! TryControlCallback([&]
        {
            outItem.text.assign(stateText);
            outItem.badgeText.assign(stateText);
        }))
            return false;
        outItem.iconText.clear();
        outItem.tooltipText.clear();
        outItem.badgeIsDot = false;
    }
    return isCurrent();
}

bool AccessibilityProvider::ResolveGridRowIndex(size_t& outRowIndex) const noexcept
{
    const Grid* grid  = ResolveGridControl();
    const auto* model = grid ? grid->GetModel() : nullptr;
    if (! grid || ! model)
    {
        return false;
    }

    const auto lifetime = GetControlLifetimeToken(*grid);
    const BorrowedControlModelGuard<Grid, IGridModel> modelGuard(*grid, lifetime, model);
    const std::optional<size_t> rowIndex = model->FindRowByStableId(_gridRowId);
    if (! rowIndex || ! modelGuard.IsCurrent() || ResolveGridControl() != grid)
    {
        return false;
    }

    outRowIndex = rowIndex.value();
    return true;
}

bool AccessibilityProvider::ResolveGridCellData(size_t& outRowIndex, size_t& outColumnIndex, GridCellData& outCellData) const noexcept
try
{
    const Grid* grid  = ResolveGridControl();
    const auto* model = grid ? grid->GetModel() : nullptr;
    if (! grid || ! model)
        return false;
    const auto lifetime = GetControlLifetimeToken(*grid);
    const BorrowedControlModelGuard<Grid, IGridModel> modelGuard(*grid, lifetime, model);
    const auto isCurrent = [&]() noexcept { return modelGuard.IsCurrent() && ResolveGridControl() == grid; };
    if (! ResolveGridRowIndex(outRowIndex) || ! isCurrent())
        return false;
    const auto rowOrdinal = grid->FindVisibleRowOrdinal(outRowIndex);
    if (! isCurrent() || ! rowOrdinal)
        return false;
    const auto columnOrdinal = grid->FindVisibleColumnOrdinal(_gridColumnIndex);
    if (! isCurrent() || ! columnOrdinal)
    {
        return false;
    }

    outColumnIndex = _gridColumnIndex;
    outCellData    = {};
    if (const IGridRowAvailability* const availability = EmbeddedAccessibilityAccess::GridRowAvailability(*grid))
    {
        // W10.3: a cell of a pending or failed row is not read. It answers as the snapshot does: empty, so no Toggle.
        if (availability->GetRowRun(outRowIndex, 1u).state != ModelRowState::Ready)
            return isCurrent();
    }
    model->GetCellData(outRowIndex, outColumnIndex, outCellData);
    return isCurrent();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

WindowHostAccessibilityTarget* AccessibilityProvider::AddRefTarget() const noexcept
{
    if (_target)
    {
        static_cast<void>(_target->AddRef());
    }

    return _target;
}

bool AccessibilityProvider::IsCurrentThreadWindowThread() const noexcept
{
    return _target &&
           (_target->embedded ? _target->threadId == GetCurrentThreadId() : _hwnd && GetWindowThreadProcessId(_hwnd, nullptr) == GetCurrentThreadId());
}

HRESULT AccessibilityProvider::DispatchActionToWindowThread(AccessibilityUiActionRequest& request) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (_target && _target->embedded)
        return RPC_E_WRONG_THREAD;
    return DispatchAccessibilityUiActionToWindowThread(_hwnd, request);
}

HRESULT AccessibilityProvider::ExecuteGetGridItemOnWindowThread(AccessibilityUiActionRequest& request)
{
    const Failure::Scope outerFailureScope;
    try
    {
        const auto snapshot = CaptureSnapshot();
        if (! snapshot || request.gridRowIndex < 0 || request.gridColumnIndex < 0 || ! request.gridModelIdentity || request.gridModelAssignmentGeneration == 0u)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        const AccessibilityControlNavigationSnapshot* const record = FindControlNavigationRecord(*snapshot, request.gridControlPath);
        if (! record || ! record->isGrid || record->controlIdentity != request.gridControlIdentity ||
            record->Grid().gridModelIdentity != request.gridModelIdentity ||
            record->Grid().gridModelAssignmentGeneration != request.gridModelAssignmentGeneration ||
            static_cast<size_t>(request.gridRowIndex) >= record->Grid().gridRowCount ||
            static_cast<size_t>(request.gridColumnIndex) >= record->Grid().gridColumnCount)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        ControlHost* const host = ResolveHost();
        if (! host || ! _target)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        if (_target->embedded)
        {
            const Control* const liveRoot = host->GetRoot();
            if (_target->threadId != GetCurrentThreadId() || ! liveRoot || ! SameControlLifetime(_target->rootLifetime, GetControlLifetimeToken(*liveRoot)) ||
                snapshot->placement.viewport.left != _target->placement.viewport.left || snapshot->placement.viewport.top != _target->placement.viewport.top ||
                snapshot->placement.viewport.width != _target->placement.viewport.width ||
                snapshot->placement.viewport.height != _target->placement.viewport.height ||
                snapshot->placement.hasKeyboardFocus != _target->placement.hasKeyboardFocus)
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
            if (! _target->embeddedOwner || ! EmbeddedAccessibilityAccess::Coherent(*_target->embeddedOwner))
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const AccessibilityControlIdentity identity{record->controlLifetime, record->controlIdentity};
        std::optional<BorrowedControlModelGuard<Grid, IGridModel>> modelGuard;
        const auto resolveLiveGrid = [&]() noexcept -> Grid*
        {
            if (_target->ResolveHost() != host || (modelGuard && ! modelGuard->IsCurrent()))
            {
                return nullptr;
            }
            Control* const root = const_cast<Control*>(host->GetRoot());
            Grid* const grid    = root ? AccessibilityAs<Grid>(ResolveIdentifiedControlAtPath(root, request.gridControlPath, identity)) : nullptr;
            return grid && grid->GetModel() == request.gridModelIdentity && grid->GetModelAssignmentGeneration() == request.gridModelAssignmentGeneration
                       ? grid
                       : nullptr;
        };

        Grid* grid = resolveLiveGrid();
        if (! grid)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const IGridModel* const model = request.gridModelIdentity;
        modelGuard.emplace(*grid, record->controlLifetime, model);
        const size_t rowCount = model->GetRowCount();
        grid                  = resolveLiveGrid();
        if (! grid || static_cast<size_t>(request.gridRowIndex) >= rowCount)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const size_t columnCount = model->GetColumnCount();
        grid                     = resolveLiveGrid();
        if (! grid || static_cast<size_t>(request.gridColumnIndex) >= columnCount || columnCount != record->Grid().gridColumnCount)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const uint64_t rowId = model->GetStableRowId(static_cast<size_t>(request.gridRowIndex));
        grid                 = resolveLiveGrid();
        if (! grid)
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }
        const std::optional<size_t> resolvedRow = model->FindRowByStableId(rowId);
        grid                                    = resolveLiveGrid();
        if (! grid || ! resolvedRow || resolvedRow.value() != static_cast<size_t>(request.gridRowIndex))
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (_target->embedded && (! _target->embeddedOwner || ! EmbeddedAccessibilityAccess::Coherent(*_target->embeddedOwner)))
            return UIA_E_ELEMENTNOTAVAILABLE;
        RememberRequestedGridRow(*_target, request.gridControlPath, request.gridControlIdentity, model, request.gridModelAssignmentGeneration, rowId);
        request.gridRowId = rowId;
        if (_target->embedded)
        {
            // Embedded providers already require owner-thread access for uncached materialization. Publish the requested
            // row into the same bounded immutable snapshot without changing focus or selection. An update still recorded
            // here could not be built at its placement (the request that reached this call tried): building now would pair
            // the current tree with the old placement, so the row waits for the next update.
            if (_target->embeddedPublicationDeferred)
                return UIA_E_ELEMENTNOTAVAILABLE;
            static_cast<void>(PublishWindowHostAccessibilitySnapshot(*_target, *host));
        }
        else
        {
            RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
            const HRESULT publishResult = FlushNativeAccessibilitySnapshot(*_target);
            if (FAILED(publishResult))
            {
                return publishResult;
            }
        }

        // Embedded providers retain their creation snapshot as an identity guard, but a successful request must adopt the
        // current target publication that now contains the requested row. Validate its root/control/placement below before
        // returning a cell tied to that publication.
        const auto published = _target->embedded ? CaptureAccessibilitySnapshot(_target, _hwnd) : CaptureSnapshot();
        const AccessibilityControlNavigationSnapshot* const publishedRecord =
            published ? FindControlNavigationRecord(*published, request.gridControlPath) : nullptr;
        if (_target->embedded && published)
        {
            const Control* const currentRoot = host->GetRoot();
            if (! currentRoot || ! SameControlLifetime(_target->rootLifetime, GetControlLifetimeToken(*currentRoot)) ||
                published->placement.viewport.left != snapshot->placement.viewport.left ||
                published->placement.viewport.top != snapshot->placement.viewport.top ||
                published->placement.viewport.width != snapshot->placement.viewport.width ||
                published->placement.viewport.height != snapshot->placement.viewport.height ||
                published->placement.hasKeyboardFocus != snapshot->placement.hasKeyboardFocus ||
                _target->placement.viewport.left != snapshot->placement.viewport.left || _target->placement.viewport.top != snapshot->placement.viewport.top ||
                _target->placement.viewport.width != snapshot->placement.viewport.width ||
                _target->placement.viewport.height != snapshot->placement.viewport.height ||
                _target->placement.hasKeyboardFocus != snapshot->placement.hasKeyboardFocus)
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
        }
        const auto cell =
            published ? FindSnapshotGridCellRecord(*published, request.gridControlPath, rowId, static_cast<size_t>(request.gridColumnIndex)) : std::nullopt;
        if (! publishedRecord || ! publishedRecord->isGrid || publishedRecord->controlIdentity != request.gridControlIdentity ||
            ! SameControlLifetime(record->controlLifetime, publishedRecord->controlLifetime) || publishedRecord->Grid().gridModelIdentity != model ||
            publishedRecord->Grid().gridModelAssignmentGeneration != request.gridModelAssignmentGeneration || ! cell ||
            cell->rowIndex != static_cast<size_t>(request.gridRowIndex))
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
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

HRESULT AccessibilityProvider::ExecuteUiThreadAction(AccessibilityUiActionRequest& request)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    switch (request.kind)
    {
        case AccessibilityUiActionKind::SetFocus: return ExecuteSetFocusOnWindowThread();
        case AccessibilityUiActionKind::Invoke: return ExecuteInvokeOnWindowThread();
        case AccessibilityUiActionKind::Toggle: return ExecuteToggleOnWindowThread();
        case AccessibilityUiActionKind::SetStringValue: return ExecuteSetStringValueOnWindowThread(request.stringValue.c_str());
        case AccessibilityUiActionKind::SetRangeValue: return ExecuteSetRangeValueOnWindowThread(request.numberValue);
        case AccessibilityUiActionKind::ResolveTextRangeFromPoint:
            return ExecuteResolveTextRangeFromPointOnWindowThread(request.textRangePoint, request.textRangeResultStart, request.textRangeTextLength);
        case AccessibilityUiActionKind::GetGridItem: return ExecuteGetGridItemOnWindowThread(request);
        case AccessibilityUiActionKind::ScrollIntoView: return ExecuteScrollIntoViewOnWindowThread();
        case AccessibilityUiActionKind::Select: return ExecuteSelectOnWindowThread();
        case AccessibilityUiActionKind::AddToSelection: return ExecuteAddToSelectionOnWindowThread();
        case AccessibilityUiActionKind::RemoveFromSelection: return ExecuteRemoveFromSelectionOnWindowThread();
        case AccessibilityUiActionKind::Expand: return ExecuteExpandOnWindowThread(true);
        case AccessibilityUiActionKind::Collapse: return ExecuteExpandOnWindowThread(false);
        case AccessibilityUiActionKind::ExpandTextRangeToVisualLine: return UIA_E_NOTSUPPORTED;
        case AccessibilityUiActionKind::MoveTextRangeByVisualLine: return UIA_E_NOTSUPPORTED;
        case AccessibilityUiActionKind::MoveTextRangeEndpointByVisualLine: return UIA_E_NOTSUPPORTED;
        case AccessibilityUiActionKind::ResolveTextRangeBounds: return UIA_E_NOTSUPPORTED;
        case AccessibilityUiActionKind::ScrollTextRangeIntoView: return UIA_E_NOTSUPPORTED;
    }

    return UIA_E_NOTSUPPORTED;
}

template <typename ResolveCurrentTarget>
[[nodiscard]] bool RevalidateAccessibilityActionTarget(const std::weak_ptr<int>& lifetime, ResolveCurrentTarget&& resolveCurrentTarget) noexcept
{
    // Check the independently captured owner token before the provider resolves its path again. The provider identity may be
    // zero, and a callback may have replaced the control at the same path with a new object.
    if (lifetime.expired())
        return false;
    return resolveCurrentTarget();
}

HRESULT AccessibilityProvider::ValidateActionEnabled() const noexcept
{
    const Failure::Scope outerFailureScope;
    ControlHost* const host = ResolveHost();
    Control* const control =
        _kind == AccessibilityFragmentKind::TreeItem
            ? static_cast<Control*>(ResolveMutableTreeControl())
            : (_kind == AccessibilityFragmentKind::GridHeader || _kind == AccessibilityFragmentKind::GridRow || _kind == AccessibilityFragmentKind::GridCell
                   ? static_cast<Control*>(ResolveMutableGridControl())
                   : ResolveMutableControl());
    // A concrete element no longer reachable at its retained identity is unavailable, even when an embedded view's
    // last immutable read snapshot still contains it. Window-only roots retain their existing executor result.
    if (_kind != AccessibilityFragmentKind::Root && (! host || ! control))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (host && control && ! IsControlEffectivelyInteractive(host->GetRoot(), control))
        return UIA_E_ELEMENTNOTENABLED;
    return S_OK;
}

HRESULT AccessibilityProvider::ExecuteSetFocusOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    // A cell's action works where the user sees it: a cell a client reached through GetItem, or one in a scrolled-out
    // column, is scrolled into view first, as ScrollItem does.
    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        if (const HRESULT revealed = RevealGridItemOnWindowThread(true); FAILED(revealed))
            return revealed;
        if (! CaptureSnapshot())
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    // A tab control's focus is its selected tab: focusing a tab item chooses its tab, then focuses the tab control below.
    if (_kind == AccessibilityFragmentKind::TabItem)
    {
        if (const HRESULT selected = ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind::Select); FAILED(selected))
            return selected;
        if (! CaptureSnapshot())
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    // The mutex guards resolving the host only. Moving focus runs the application's callbacks (the embedded site's
    // RequestFocus, the host's focus-changed callback) and raises UI Automation events, none of which run under it.
    ControlHost* host = nullptr;
    std::shared_ptr<EmbeddedAccessibilitySite> site;
    Control* owner  = nullptr;
    Tree* ownerTree = nullptr;
    Grid* ownerGrid = nullptr;
    std::weak_ptr<int> lifetime;
    TreeItemData treeItem{};
    size_t itemIndex            = 0u;
    size_t requestedColumnIndex = 0u;
    {
        host = ResolveHost();
        if (! host)
        {
            return S_OK;
        }
        if (_target->embedded)
        {
            site = _target->site;
            if (! site)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }

        if (_kind == AccessibilityFragmentKind::TreeItem)
        {
            ownerTree = ResolveMutableTreeControl();
            if (! ownerTree || ! ResolveTreeItemData(treeItem) || ! ResolveTreeVisibleIndex(itemIndex))
                return UIA_E_ELEMENTNOTAVAILABLE;
            owner = ownerTree;
        }
        else if (_kind == AccessibilityFragmentKind::GridHeader || _kind == AccessibilityFragmentKind::GridRow || _kind == AccessibilityFragmentKind::GridCell)
        {
            ownerGrid = ResolveMutableGridControl();
            owner     = ownerGrid;
            if (ownerGrid && _kind == AccessibilityFragmentKind::GridRow && ! ResolveGridRowIndex(itemIndex))
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (ownerGrid && _kind == AccessibilityFragmentKind::GridCell)
            {
                GridCellData cellData{};
                if (! ResolveGridCellData(itemIndex, requestedColumnIndex, cellData))
                    return UIA_E_ELEMENTNOTAVAILABLE;
            }
        }
        else
            owner = ResolveMutableControl();

        if (owner)
            lifetime = GetControlLifetimeToken(*owner);
    }

    const auto survived = [&]() noexcept
    {
        if (! owner)
        {
            return ResolveHost() == host && (_kind != AccessibilityFragmentKind::Root || ResolveMutableControl() == nullptr);
        }
        return RevalidateAccessibilityActionTarget(lifetime,
                                                   [&]() noexcept
        {
            if (ResolveHost() != host)
                return false;
            if (owner)
            {
                Control* current = ownerTree ? static_cast<Control*>(ResolveMutableTreeControl())
                                             : (ownerGrid ? static_cast<Control*>(ResolveMutableGridControl()) : ResolveMutableControl());
                if (current != owner)
                    return false;
                if (ownerTree)
                {
                    size_t currentIndex = 0u;
                    TreeItemData currentItem{};
                    return ResolveTreeVisibleIndex(currentIndex) && ResolveTreeItemData(currentItem) && currentItem.id == treeItem.id;
                }
                if (ownerGrid && _kind == AccessibilityFragmentKind::GridRow)
                {
                    size_t currentIndex = 0u;
                    return ResolveGridRowIndex(currentIndex);
                }
                if (ownerGrid && _kind == AccessibilityFragmentKind::GridCell)
                {
                    size_t currentRow = 0u, currentColumn = 0u;
                    GridCellData currentCell{};
                    return ResolveGridCellData(currentRow, currentColumn, currentCell) && currentColumn == requestedColumnIndex;
                }
            }
            return true;
        });
    };

    if (site)
    {
        const HRESULT hr = site->RequestFocus();
        if (FAILED(hr))
            return hr;
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    // Moving focus runs application code (native focus, the host's focus-changed callback) that can rebuild the controls:
    // an element whose control did not survive it reports itself gone instead of success, and moves no further focus.
    if (_kind == AccessibilityFragmentKind::Root)
    {
        // A native menu popup keeps its session's Win32 focus target: activating a submenu popup would dismiss the
        // whole menu, as for its rows below.
        if (! _target->embedded && ! IsNativeMenuPopupWindow(_hwnd))
            ::SetFocus(_hwnd);
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        TreeItemData item{};
        Tree* tree = ResolveMutableTreeControl();
        if (! tree || ! ResolveTreeItemData(item))
        {
            return UIA_E_ELEMENTNOTAVAILABLE;
        }

        // A tree that selects one item selects what it focuses; with multi-select only the focus moves. The selection's
        // delegate may rebuild the controls: a tree it destroyed is not focused.
        if (! tree->RequestFocusVisibleItem(itemIndex))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->SetFocusControl(tree);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! _target->embedded)
            ::SetFocus(_hwnd);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->Invalidate();
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::GridHeader)
    {
        Grid* grid = ResolveMutableGridControl();
        if (grid)
        {
            host->SetFocusControl(grid);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! _target->embedded)
                ::SetFocus(_hwnd);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->Invalidate();
        }
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        size_t rowIndex = 0u;
        Grid* grid      = ResolveMutableGridControl();
        if (grid && ResolveGridRowIndex(rowIndex) && grid->RequestFocusRow(rowIndex))
        {
            // The selection's delegate may rebuild the controls: a grid it destroyed is not focused.
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->SetFocusControl(grid);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! _target->embedded)
                ::SetFocus(_hwnd);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->Invalidate();
        }
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        size_t rowIndex    = 0u;
        size_t columnIndex = 0u;
        GridCellData cellData{};
        Grid* grid = ResolveMutableGridControl();
        if (grid && ResolveGridCellData(rowIndex, columnIndex, cellData) && grid->RequestFocusCell(rowIndex, columnIndex))
        {
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->SetFocusControl(grid);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! _target->embedded)
                ::SetFocus(_hwnd);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->Invalidate();
        }
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
    {
        auto* textField = AccessibilityAs<TextField>(ResolveMutableControl());
        if (textField && textField->IsPasswordRevealButtonVisibleForAccessibility())
        {
            host->SetFocusControl(textField);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! _target->embedded)
                ::SetFocus(_hwnd);
            if (! survived())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->Invalidate();
        }
        return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
    }

    Control* control = ResolveMutableControl();
    if (control && control->IsFocusable())
    {
        // Native menu popups track logical row focus while the menu session keeps its Win32
        // focus target: the root popup, which modal and asynchronous tracking both activate.
        // Submenus never activate. This follows the popup host, so every focusable row qualifies,
        // including sliders, and ordinary controls that use the MenuItem role keep native focus transfer.
        const bool nativeMenuRow = ! _target->embedded && IsNativeMenuPopupWindow(_hwnd);
        host->SetFocusControl(control, ! nativeMenuRow);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! _target->embedded && ! nativeMenuRow)
            ::SetFocus(_hwnd);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    return survived() ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
}

HRESULT AccessibilityProvider::ExecuteInvokeOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    ControlHost* host          = nullptr;
    TextField* revealTextField = nullptr;
    Button* button             = nullptr;
    Control* accessibleControl = nullptr;
    Control* owner             = nullptr;
    std::weak_ptr<int> lifetime;

    {
        host = ResolveHost();
        if (! host)
        {
            return UIA_E_NOTSUPPORTED;
        }

        // Invoke callbacks can rebuild or destroy parts of the DxUi tree and may
        // raise accessibility events. Validate the target while locked, then run
        // the application callback after releasing the accessibility mutex.
        if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
        {
            revealTextField = AccessibilityAs<TextField>(ResolveMutableControl());
            if (! revealTextField || ! revealTextField->IsPasswordRevealButtonVisibleForAccessibility())
            {
                return UIA_E_NOTSUPPORTED;
            }
            owner = revealTextField;
        }
        else
        {
            accessibleControl = ResolveMutableControl();
            if (! accessibleControl || ! SupportsInvokePattern(accessibleControl))
            {
                return UIA_E_NOTSUPPORTED;
            }
            button = AccessibilityAs<Button>(accessibleControl);
            owner  = accessibleControl;
        }
        lifetime = GetControlLifetimeToken(*owner);
    }

    const auto survived = [&]() noexcept
    {
        return RevalidateAccessibilityActionTarget(lifetime,
                                                   [&]() noexcept
        {
            if (ResolveHost() != host)
                return false;
            return _kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton ? ResolveMutableControl() == revealTextField
                                                                                     : ResolveMutableControl() == accessibleControl;
        });
    };

    if (_kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton)
    {
        const bool invoked = revealTextField->InvokePasswordRevealButton(*host);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        return invoked ? S_OK : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
    }

    if (accessibleControl && accessibleControl->SupportsAccessibleInvoke())
    {
        const HRESULT result = accessibleControl->InvokeAccessibleResult(*host);
        if (! survived())
            return UIA_E_ELEMENTNOTAVAILABLE;
        return result;
    }

    // The button focuses itself first, and a focus callback that rebuilds the controls ends the invocation (Button::Invoke):
    // the element then reports its control gone.
    const bool invoked = button->Invoke(*host, true);
    if (! survived())
        return UIA_E_ELEMENTNOTAVAILABLE;
    return invoked ? S_OK : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
}

HRESULT AccessibilityProvider::ExecuteToggleOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    // A cell's action works where the user sees it: a cell a client reached through GetItem, or one in a scrolled-out
    // column, is scrolled into view first, as ScrollItem does.
    if (_kind == AccessibilityFragmentKind::GridCell)
    {
        if (const HRESULT revealed = RevealGridItemOnWindowThread(true); FAILED(revealed))
            return revealed;
        if (! CaptureSnapshot())
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    ControlHost* host = nullptr;
    Control* owner    = nullptr;
    std::weak_ptr<int> ownerLifetime;
    size_t rowIndex    = 0u;
    size_t columnIndex = 0u;
    GridCellData cellData{};
    DxUi::Toggle* toggle = nullptr;
    DxUi::Button* button = nullptr;
    Grid* grid           = nullptr;
    {
        host = ResolveHost();
        if (! host)
            return UIA_E_NOTSUPPORTED;

        if (_kind == AccessibilityFragmentKind::GridCell)
        {
            grid = ResolveMutableGridControl();
            if (! grid || ! ResolveGridCellData(rowIndex, columnIndex, cellData) || ! GridCellSupportsTogglePattern(cellData))
                return UIA_E_NOTSUPPORTED;
            if (! grid->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            owner = grid;
        }
        else
        {
            Control* const control = ResolveMutableControl();
            toggle                 = AccessibilityAs<DxUi::Toggle>(control);
            button                 = toggle ? nullptr : AccessibilityAs<DxUi::Button>(control);
            if (! toggle && (! button || ! button->GetToggleState().has_value()))
                return UIA_E_NOTSUPPORTED;
            if (toggle && ! toggle->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            if (button && ! button->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            owner = toggle ? static_cast<Control*>(toggle) : static_cast<Control*>(button);
        }
        ownerLifetime = GetControlLifetimeToken(*owner);
    }

    // Application delegates are allowed to query UI Automation or replace the retained tree.
    const bool changed =
        grid ? grid->RequestToggleCheckboxCell(*host, rowIndex, columnIndex) : (toggle ? toggle->OnMnemonic(*host) : button->Invoke(*host, false));
    if (ownerLifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        if (ResolveHost() != host || (_kind == AccessibilityFragmentKind::GridCell
                                          ? ResolveMutableGridControl() != grid
                                          : ResolveMutableControl() != (toggle ? static_cast<Control*>(toggle) : static_cast<Control*>(button))))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (_kind == AccessibilityFragmentKind::GridCell)
        {
            size_t currentRow = 0u, currentColumn = 0u;
            GridCellData current{};
            if (! ResolveGridCellData(currentRow, currentColumn, current) || currentRow != rowIndex || currentColumn != columnIndex)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
    }
    if (! changed)
    {
        return UIA_E_NOTSUPPORTED;
    }
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (ownerLifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        if (ResolveHost() != host ||
            (grid ? ResolveMutableGridControl() != grid : ResolveMutableControl() != (toggle ? static_cast<Control*>(toggle) : static_cast<Control*>(button))))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (grid)
        {
            size_t currentRow = 0u, currentColumn = 0u;
            GridCellData current{};
            if (! ResolveGridCellData(currentRow, currentColumn, current) || currentRow != rowIndex || currentColumn != columnIndex)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
    }
    return S_OK;
}

HRESULT AccessibilityProvider::ExecuteSetStringValueOnWindowThread(LPCWSTR value)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    ControlHost* host = nullptr;
    Control* control  = nullptr;
    std::weak_ptr<int> lifetime;
    {
        host    = ResolveHost();
        control = ResolveMutableControl();
        if (! host || ! control || ! control->IsEnabled() || ! SupportsValuePattern(control) || IsValueReadOnly(control))
            return UIA_E_NOTSUPPORTED;
        lifetime = GetControlLifetimeToken(*control);
    }
    const size_t length = value ? wcsnlen(value, 65537) : 0;
    if (length > 65536)
        return E_INVALIDARG;
    for (size_t i = 0; i < length; ++i)
    {
        if (IsUtf16LeadSurrogate(value[i]))
        {
            if (++i == length || ! IsUtf16TrailSurrogate(value[i]))
                return E_INVALIDARG;
        }
        else if (IsUtf16TrailSurrogate(value[i]))
            return E_INVALIDARG;
    }
    try
    {
        if (auto* field = AccessibilityAs<TextField>(control))
            field->SetTextAndNotify(value ? value : L"");
        else if (auto* combo = AccessibilityAs<ComboBox>(control))
            combo->SetTextAndNotify(value ? value : L"");
        else
            return UIA_E_NOTSUPPORTED;
        if (lifetime.expired())
            return UIA_E_ELEMENTNOTAVAILABLE;
        {
            if (ResolveHost() != host || ResolveMutableControl() != control)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
        host->SyncTextInput(control);
        RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
        if (lifetime.expired())
            return UIA_E_ELEMENTNOTAVAILABLE;
        {
            if (ResolveHost() != host || ResolveMutableControl() != control)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
        host->Invalidate();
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

HRESULT AccessibilityProvider::ExecuteSetRangeValueOnWindowThread(double value)
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    ControlHost* host        = nullptr;
    Control* control         = nullptr;
    Slider* slider           = nullptr;
    Splitter* splitter       = nullptr;
    PageIndicator* indicator = nullptr;
    std::weak_ptr<int> lifetime;
    {
        host    = ResolveHost();
        control = ResolveMutableControl();
        if (! host || ! control || ! control->IsEnabled() || ! SupportsRangeValuePattern(control) || IsValueReadOnly(control))
            return UIA_E_NOTSUPPORTED;
        slider    = AccessibilityAs<Slider>(control);
        splitter  = AccessibilityAs<Splitter>(control);
        indicator = AccessibilityAs<PageIndicator>(control);
        if (! slider && ! splitter && ! indicator)
            return UIA_E_NOTSUPPORTED;
        lifetime = GetControlLifetimeToken(*control);
    }

    bool accepted = false;
    if (slider)
        accepted = slider->RequestValue(*host, value);
    else if (indicator)
    {
        // A whole page between the first and the last, chosen as an arrow key chooses it.
        const double page = std::isfinite(value) ? std::round(value) : 0.0;
        accepted          = page >= 1.0 && page <= static_cast<double>(indicator->GetPageCount());
        if (accepted)
            ControlModelQueryAccess::SelectPage(*indicator, *host, static_cast<uint32_t>(page) - 1u);
    }
    else
        // One committed change, like the keyboard; refused mid-drag. The consumer re-lays out its panes.
        accepted = std::isfinite(value) && splitter->RequestPosition(*host, static_cast<float>(value));

    if (lifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        if (ResolveHost() != host || ResolveMutableControl() != control)
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (! accepted)
        return E_INVALIDARG;
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (lifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        if (ResolveHost() != host || ResolveMutableControl() != control)
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    host->Invalidate();
    return S_OK;
}

HRESULT AccessibilityProvider::ExecuteSelectOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
        return ExecuteRadioSelectionOnWindowThread(AccessibilityUiActionKind::Select);
    if (_kind == AccessibilityFragmentKind::TabItem)
        return ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind::Select);
    ControlHost* host = nullptr;
    Tree* tree        = nullptr;
    Grid* grid        = nullptr;
    Control* owner    = nullptr;
    std::weak_ptr<int> lifetime;
    size_t index = 0u;
    {
        host = ResolveHost();
        if (! host)
            return UIA_E_NOTSUPPORTED;
        if (_kind == AccessibilityFragmentKind::TreeItem)
        {
            tree = ResolveMutableTreeControl();
            if (! tree || ! tree->IsEnabled() || ! ResolveTreeVisibleIndex(index))
                return tree && ! tree->IsEnabled() ? static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
            owner = tree;
        }
        else if (_kind == AccessibilityFragmentKind::GridRow)
        {
            grid = ResolveMutableGridControl();
            if (! grid || ! grid->IsEnabled() || ! ResolveGridRowIndex(index))
                return grid && ! grid->IsEnabled() ? static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED) : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
            owner = grid;
        }
        else
            return UIA_E_NOTSUPPORTED;
        lifetime = GetControlLifetimeToken(*owner);
    }

    const uint64_t gridModelGeneration = grid ? grid->GetModelAssignmentGeneration() : 0u;
    const auto survives                = [&]() noexcept
    {
        if (lifetime.expired())
            return false;
        if (ResolveHost() != host || (tree ? ResolveMutableTreeControl() != tree : ResolveMutableGridControl() != grid))
            return false;
        // Snapshot publication may be deferred by a callback; the live model binding must still match.
        if (lifetime.expired() || (grid && grid->GetModelAssignmentGeneration() != gridModelGeneration))
            return false;
        size_t currentIndex = 0u;
        return _kind == AccessibilityFragmentKind::TreeItem ? ResolveTreeVisibleIndex(currentIndex) : ResolveGridRowIndex(currentIndex);
    };

    const bool accepted = tree ? tree->RequestSelectVisibleItem(index) : grid->RequestSelectRow(index, 0u);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! accepted)
        return tree ? static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE) : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    host->Invalidate();
    return S_OK;
}

HRESULT AccessibilityProvider::ExecuteAddToSelectionOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
        return ExecuteRadioSelectionOnWindowThread(AccessibilityUiActionKind::AddToSelection);
    if (_kind == AccessibilityFragmentKind::TabItem)
        return ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind::AddToSelection);
    ControlHost* host = nullptr;
    Tree* tree        = nullptr;
    Grid* grid        = nullptr;
    Control* owner    = nullptr;
    std::weak_ptr<int> lifetime;
    size_t index         = 0u;
    bool alreadySelected = false;
    bool singleSelect    = false;
    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        {
            host = ResolveHost();
            tree = ResolveMutableTreeControl();
            if (! host || ! tree)
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! tree->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            if (! ResolveTreeVisibleIndex(index))
                return UIA_E_ELEMENTNOTAVAILABLE;
            singleSelect = ! tree->MultiSelectEnabled();
            TreeItemData item{};
            if (! ResolveTreeItemData(item))
                return UIA_E_ELEMENTNOTAVAILABLE;
            alreadySelected = tree->IsItemSelected(item.id);
            if (singleSelect && ! alreadySelected && tree->GetSelectedItemId().has_value())
                return UIA_E_INVALIDOPERATION;
            owner    = tree;
            lifetime = GetControlLifetimeToken(*tree);
        }
        if (singleSelect)
        {
            return alreadySelected ? S_OK : ExecuteSelectOnWindowThread();
        }
    }
    else if (_kind == AccessibilityFragmentKind::GridRow)
    {
        host = ResolveHost();
        grid = ResolveMutableGridControl();
        if (! host || ! grid || ! ResolveGridRowIndex(index))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! grid->IsEnabled())
            return UIA_E_ELEMENTNOTENABLED;
        alreadySelected = grid->IsRowSelected(index);
        singleSelect    = grid->GetSelectionMode() == GridSelectionMode::Single;
        if (singleSelect && ! alreadySelected && grid->GetSelectionModel().GetCount() != 0u)
            return UIA_E_INVALIDOPERATION;
        owner    = grid;
        lifetime = GetControlLifetimeToken(*grid);
    }
    else
        return UIA_E_NOTSUPPORTED;

    const uint64_t gridModelGeneration = grid ? grid->GetModelAssignmentGeneration() : 0u;
    const auto survives                = [&]() noexcept
    {
        if (lifetime.expired())
            return false;
        if (ResolveHost() != host || (tree ? ResolveMutableTreeControl() != tree : ResolveMutableGridControl() != grid))
            return false;
        // Snapshot publication may be deferred by a callback; the live model binding must still match.
        if (lifetime.expired() || (grid && grid->GetModelAssignmentGeneration() != gridModelGeneration))
            return false;
        size_t currentIndex = 0u;
        return tree ? ResolveTreeVisibleIndex(currentIndex) : ResolveGridRowIndex(currentIndex);
    };
    bool accepted = true;
    if (tree)
        accepted = tree->RequestAddVisibleItemToSelection(index);
    else if (! alreadySelected)
        accepted = grid->RequestAddRowSelection(index);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! accepted)
        return UIA_E_NOTSUPPORTED;
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    host->Invalidate();
    return S_OK;
}

HRESULT AccessibilityProvider::ExecuteRemoveFromSelectionOnWindowThread()
{
    const Failure::Scope outerFailureScope;
    if (! CaptureSnapshot())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
        return ExecuteRadioSelectionOnWindowThread(AccessibilityUiActionKind::RemoveFromSelection);
    if (_kind == AccessibilityFragmentKind::TabItem)
        return ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind::RemoveFromSelection);
    ControlHost* host = nullptr;
    Tree* tree        = nullptr;
    Grid* grid        = nullptr;
    Control* owner    = nullptr;
    std::weak_ptr<int> lifetime;
    size_t index = 0u;
    TreeItemData item{};
    bool wasSelected = false;
    {
        host = ResolveHost();
        if (! host)
            return UIA_E_NOTSUPPORTED;
        if (_kind == AccessibilityFragmentKind::TreeItem)
        {
            tree = ResolveMutableTreeControl();
            if (! tree || ! ResolveTreeItemData(item) || ! ResolveTreeVisibleIndex(index))
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! tree->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            owner       = tree;
            wasSelected = tree->IsItemSelected(item.id);
            lifetime    = GetControlLifetimeToken(*tree);
        }
        else if (_kind == AccessibilityFragmentKind::GridRow)
        {
            grid = ResolveMutableGridControl();
            if (! grid || ! ResolveGridRowIndex(index))
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! grid->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            owner       = grid;
            wasSelected = grid->IsRowSelected(index);
            lifetime    = GetControlLifetimeToken(*grid);
        }
        else
            return UIA_E_NOTSUPPORTED;
    }

    const uint64_t gridModelGeneration = grid ? grid->GetModelAssignmentGeneration() : 0u;
    const auto survives                = [&]() noexcept
    {
        if (lifetime.expired())
            return false;
        if (ResolveHost() != host || (tree ? ResolveMutableTreeControl() != tree : ResolveMutableGridControl() != grid))
            return false;
        // Snapshot publication may be deferred by a callback; the live model binding must still match.
        if (lifetime.expired() || (grid && grid->GetModelAssignmentGeneration() != gridModelGeneration))
            return false;
        size_t currentIndex = 0u;
        return tree ? ResolveTreeVisibleIndex(currentIndex) : ResolveGridRowIndex(currentIndex);
    };

    if (_kind == AccessibilityFragmentKind::TreeItem)
    {
        if (tree->MultiSelectEnabled() || wasSelected)
        {
            // Only this item leaves the selection; the others stay and so does the focus.
            const bool accepted = tree->RequestRemoveVisibleItemFromSelection(index);
            if (! survives())
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! accepted)
                return UIA_E_ELEMENTNOTAVAILABLE;

            RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
            if (! survives())
                return UIA_E_ELEMENTNOTAVAILABLE;
            host->Invalidate();
            return S_OK;
        }

        return S_OK;
    }

    if (_kind == AccessibilityFragmentKind::GridRow)
    {
        const bool accepted = ! wasSelected || grid->RequestRemoveRowSelection(index);
        if (! survives())
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (wasSelected && ! accepted)
            return UIA_E_NOTSUPPORTED;

        RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
        if (! survives())
            return UIA_E_ELEMENTNOTAVAILABLE;
        host->Invalidate();
        return S_OK;
    }

    return UIA_E_NOTSUPPORTED;
}

// A tab item's SelectionItem. Selecting it is choosing its tab, as a click does without taking the focus; the tab control
// always holds one selected tab, so the selected one is never removed from its selection and no other joins it.
HRESULT AccessibilityProvider::ExecuteTabSelectionOnWindowThread(AccessibilityUiActionKind kind)
{
    const Failure::Scope outerFailureScope;
    ControlHost* const host = ResolveHost();
    auto* const tabs        = AccessibilityAs<TabControl>(ResolveMutableControl());
    if (! host || ! tabs)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! tabs->IsEnabled())
        return UIA_E_ELEMENTNOTENABLED;
    const auto items = ControlModelQueryAccess::Tabs(*tabs);
    const auto tab   = std::ranges::find(items, _gridRowId, &TabControl::TabItem::id);
    if (tab == items.end() || ! tab->visible)
        return UIA_E_ELEMENTNOTAVAILABLE;
    const size_t index  = static_cast<size_t>(tab - items.begin());
    const bool selected = tabs->GetSelectedIndex() == index;
    if (kind == AccessibilityUiActionKind::RemoveFromSelection)
        return selected ? static_cast<HRESULT>(UIA_E_INVALIDOPERATION) : S_OK;
    if (selected)
        return S_OK;
    if (kind == AccessibilityUiActionKind::AddToSelection)
        return UIA_E_INVALIDOPERATION;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*tabs);
    const auto survives               = [&]() noexcept { return ! lifetime.expired() && ResolveHost() == host && ResolveMutableControl() == tabs; };
    // The selection callback is application code: it may close tabs or replace the tree, and one that fails is contained.
    const bool alive = ControlModelQueryAccess::SelectTab(*tabs, *host, index, false);
    if (! alive || ! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    host->Invalidate();
    return S_OK;
}

// A radio button's SelectionItem. Selecting it is choosing it, as its mnemonic does (it also takes the focus, as for a
// toggle); its group holds one choice, so a chosen radio button is never removed from it, and adding one to a group that
// already holds another choice would make two.
HRESULT AccessibilityProvider::ExecuteRadioSelectionOnWindowThread(AccessibilityUiActionKind kind)
{
    const Failure::Scope outerFailureScope;
    ControlHost* const host = ResolveHost();
    auto* const radio       = AccessibilityAs<RadioButton>(ResolveMutableControl());
    if (! host || ! radio)
        return UIA_E_NOTSUPPORTED;
    if (! radio->IsEnabled())
        return UIA_E_ELEMENTNOTENABLED;
    if (radio->IsChecked())
        return kind == AccessibilityUiActionKind::RemoveFromSelection ? static_cast<HRESULT>(UIA_E_INVALIDOPERATION) : S_OK;
    if (kind == AccessibilityUiActionKind::RemoveFromSelection)
        return S_OK;
    if (kind == AccessibilityUiActionKind::AddToSelection)
    {
        if (const auto* const group = AccessibilityAs<RadioButtons>(ControlModelQueryAccess::LogicalParent(*radio)))
        {
            for (size_t index = 0u; index < group->GetLogicalChildCount(); ++index)
            {
                const auto* const sibling = AccessibilityAs<RadioButton>(group->GetLogicalChild(index));
                if (sibling && sibling != radio && sibling->IsChecked())
                    return UIA_E_INVALIDOPERATION;
            }
        }
    }
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*radio);
    const auto survives               = [&]() noexcept { return ! lifetime.expired() && ResolveHost() == host && ResolveMutableControl() == radio; };
    // Selection callbacks are application code: they may retire the radio button or replace the tree, and one that fails
    // ends at RunUiThreadAction.
    const bool accepted = radio->OnMnemonic(*host);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (! accepted)
        return UIA_E_ELEMENTNOTENABLED;
    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (! survives())
        return UIA_E_ELEMENTNOTAVAILABLE;
    host->Invalidate();
    return S_OK;
}

void RaiseTreeItemExpansionChange(
    WindowHostAccessibilityTarget& target, const AccessibilityControlNavigationSnapshot& record, uint64_t itemId, bool wasExpanded, bool expanded) noexcept;

HRESULT AccessibilityProvider::ExecuteExpandOnWindowThread(bool expanded)
{
    const Failure::Scope outerFailureScope;
    const auto beforeSnapshot = CaptureSnapshot();
    if (! beforeSnapshot)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (const HRESULT result = ValidateActionEnabled(); FAILED(result))
        return result;
    if (_kind == AccessibilityFragmentKind::Control || _kind == AccessibilityFragmentKind::Root)
    {
        if (Expander* const expander = AccessibilityAs<Expander>(ResolveMutableControl()))
        {
            ControlHost* const host = ResolveHost();
            if (! host)
                return UIA_E_ELEMENTNOTAVAILABLE;
            if (! expander->IsEnabled())
                return UIA_E_ELEMENTNOTENABLED;
            if (expander->IsExpanded() == expanded)
                return S_OK;
            // As Invoke: the snapshot lock is released; the request may run the application's callback, which may destroy the tree.
            const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*expander);
            const bool accepted               = expander->RequestExpanded(*host, expanded);
            if (lifetime.expired() || ResolveHost() != host || ResolveMutableControl() != expander)
                return UIA_E_ELEMENTNOTAVAILABLE;
            return accepted ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTENABLED);
        }
        ControlHost* host = nullptr;
        Button* button    = nullptr;
        std::weak_ptr<int> lifetime;
        {
            host   = ResolveHost();
            button = AccessibilityAs<Button>(ResolveMutableControl());
            if (! host || ! button)
            {
                return UIA_E_ELEMENTNOTAVAILABLE;
            }
            const auto acknowledged = button->GetDisclosureExpanded();
            if (! acknowledged.has_value())
            {
                return UIA_E_NOTSUPPORTED;
            }
            if (! button->IsEnabled())
            {
                return UIA_E_ELEMENTNOTENABLED;
            }
            if (acknowledged.value() == expanded)
            {
                return S_OK;
            }
            lifetime = GetControlLifetimeToken(*button);
        }
        // Like Invoke, release the snapshot lock before a callback which may destroy the tree.
        // The application acknowledges state and owns content visibility; do not retain/touch button afterward.
        const bool invoked = button->Invoke(*host, true);
        if (lifetime.expired())
            return UIA_E_ELEMENTNOTAVAILABLE;
        {
            if (ResolveHost() != host || ResolveMutableControl() != button)
                return UIA_E_ELEMENTNOTAVAILABLE;
        }
        return invoked ? S_OK : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
    }
    ControlHost* host = nullptr;
    Tree* tree        = nullptr;
    std::weak_ptr<int> lifetime;
    TreeItemData item;
    size_t visibleIndex = 0u;
    {
        host = ResolveHost();
        tree = ResolveMutableTreeControl();
        if (! host || ! tree)
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (! tree->IsEnabled())
            return UIA_E_ELEMENTNOTENABLED;
        if (! ResolveTreeItemData(item) || ! ResolveTreeVisibleIndex(visibleIndex))
            return UIA_E_ELEMENTNOTAVAILABLE;
        lifetime = GetControlLifetimeToken(*tree);
    }
    if (! item.hasChildren)
    {
        return UIA_E_NOTSUPPORTED;
    }
    const bool stateChanged = item.expanded != expanded;
    const auto* treeRecord  = FindControlNavigationRecord(*beforeSnapshot, _path);
    if (! treeRecord || treeRecord->Tree().treeBindingRevision != ControlModelQueryAccess::BindingRevision(*tree))
        return UIA_E_ELEMENTNOTAVAILABLE;
    uint64_t insertedHint = 0u;
    if (_target && _target->embedded)
    {
        const auto* record = treeRecord;
        if (record && record->Tree().preparedTreeRows)
        {
            size_t index = 0u;
            while (index < _target->pendingTreeExpansionCount && (_target->pendingTreeExpansions[index].identity != record->controlIdentity ||
                                                                  _target->pendingTreeExpansions[index].binding != record->Tree().treeBindingRevision ||
                                                                  _target->pendingTreeExpansions[index].itemId != _treeItemId))
                ++index;
            // A no-op cannot cancel an earlier accepted asynchronous request.
            if (stateChanged && index < _target->pendingTreeExpansionCount)
            {
                if (_target->pendingTreeExpansions[index].expanded != expanded)
                    return HRESULT_FROM_WIN32(ERROR_BUSY);
            }
            else if (stateChanged)
            {
                if (_target->pendingTreeExpansionCount == _target->pendingTreeExpansions.size())
                    return HRESULT_FROM_WIN32(ERROR_BUSY);
                if (++_target->pendingTreeExpansionSerial == 0u)
                    ++_target->pendingTreeExpansionSerial;
                insertedHint                                                         = _target->pendingTreeExpansionSerial;
                _target->pendingTreeExpansions[_target->pendingTreeExpansionCount++] = {
                    record->controlIdentity, record->Tree().treeBindingRevision, _treeItemId, insertedHint, expanded};
            }
        }
    }
    const bool accepted = tree->RequestExpandedState(visibleIndex, expanded);
    if (! accepted && insertedHint && _target)
        for (size_t index = 0u; index < _target->pendingTreeExpansionCount; ++index)
            if (_target->pendingTreeExpansions[index].serial == insertedHint)
            {
                _target->pendingTreeExpansions[index] = _target->pendingTreeExpansions[--_target->pendingTreeExpansionCount];
                break;
            }
    if (lifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        size_t currentIndex = 0u;
        if (ResolveHost() != host || ResolveMutableTreeControl() != tree || ! ResolveTreeVisibleIndex(currentIndex))
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (! accepted)
        return UIA_E_NOTSUPPORTED;

    RefreshWindowHostAccessibilitySnapshot(_hwnd, host);
    if (lifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        size_t currentIndex = 0u;
        if (ResolveHost() != host || ResolveMutableTreeControl() != tree || ! ResolveTreeVisibleIndex(currentIndex))
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    // Prepared sources are never enumerated. The requested item ID is known,
    // so report an unfocused action directly; the snapshot-diff path already
    // reports it when either published focus points at this item.
    if (stateChanged && _target && ! _target->embedded)
    {
        const auto afterSnapshot = CaptureSnapshot();
        const auto* before       = FindControlNavigationRecord(*beforeSnapshot, _path);
        const auto* after        = afterSnapshot ? FindControlNavigationRecord(*afterSnapshot, _path) : nullptr;
        if (before && after && before->Tree().treeBindingRevision == after->Tree().treeBindingRevision && before->Tree().preparedTreeRows &&
            after->Tree().preparedTreeRows && before->Tree().preparedTreeRows != after->Tree().preparedTreeRows)
        {
            const auto oldItem = FindSnapshotTreeItemRecord(*before, _treeItemId);
            const auto newItem = FindSnapshotTreeItemRecord(*after, _treeItemId);
            const auto focused = [](const AccessibilityControlNavigationSnapshot& record, uint64_t id)
            {
                const auto item = record.Tree().focusedTreeVisibleIndex
                                      ? FindSnapshotTreeItemRecordByVisibleIndex(record, *record.Tree().focusedTreeVisibleIndex)
                                      : std::nullopt;
                return item && item->itemId == id;
            };
            if (oldItem && newItem && oldItem->hasChildren && newItem->hasChildren && oldItem->expanded != newItem->expanded &&
                ! focused(*before, _treeItemId) && ! focused(*after, _treeItemId))
            {
                RaiseTreeItemExpansionChange(*_target, *after, _treeItemId, oldItem->expanded, newItem->expanded);
                if (lifetime.expired() || ResolveHost() != host || ResolveMutableTreeControl() != tree)
                    return UIA_E_ELEMENTNOTAVAILABLE;
            }
        }
    }
    // The expansion animates in the Tree that changed: it asks for its own ticks.
    if (stateChanged && Detail::ThemeMotionPolicy(host->GetTheme()).Allows(MotionClass::Spatial) && ! lifetime.expired())
    {
        MotionScheduleAccess::RequestTree(*host, *tree);
    }
    if (lifetime.expired())
        return UIA_E_ELEMENTNOTAVAILABLE;
    {
        if (ResolveHost() != host || ResolveMutableTreeControl() != tree)
            return UIA_E_ELEMENTNOTAVAILABLE;
    }
    host->Invalidate();
    return S_OK;
}

IRawElementProviderFragmentRoot* AccessibilityProvider::CreateRootProvider(const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    HoldAccessibilityPeerCreationForTest(_hwnd);
    auto retainedRoot = AcquireCanonicalRootProvider(_target);
    if (retainedRoot && ! static_cast<AccessibilityProvider*>(retainedRoot.get())->HasControlIdentity(expectedIdentity))
        return nullptr;
    return retainedRoot.detach();
}

IRawElementProviderFragment* AccessibilityProvider::CreateRootFragmentProvider(const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    HoldAccessibilityPeerCreationForTest(_hwnd);
    const auto retainedRoot = AcquireCanonicalRootProvider(_target);
    if (retainedRoot && ! static_cast<AccessibilityProvider*>(retainedRoot.get())->HasControlIdentity(expectedIdentity))
        return nullptr;
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    if (retainedRoot)
    {
        (void)retainedRoot.query_to(&fragment);
    }
    return fragment.detach();
}

// The element of the control at `path`, which is the window's root element when a collapsed semantic root stands for it.
IRawElementProviderFragment* AccessibilityProvider::CreateControlProvider(const ControlPath& path,
                                                                          const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    HoldAccessibilityPeerCreationForTest(_hwnd);
    const wil::com_ptr_nothrow<IRawElementProviderSimple> element = CreateControlElement(_target, _hwnd, path, expectedIdentity);
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    if (element)
    {
        static_cast<void>(element.query_to(fragment.put()));
    }
    if (fragment && ! static_cast<AccessibilityProvider*>(fragment.get())->HasControlIdentity(expectedIdentity))
        fragment.reset();
    return fragment.detach();
}

IRawElementProviderFragment* AccessibilityProvider::CreateTextFieldPasswordRevealButtonProvider(const ControlPath& path,
                                                                                                const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(
        expectedIdentity, _hwnd, path, AccessibilityFragmentKind::TextFieldPasswordRevealButton);
}

IRawElementProviderFragment* AccessibilityProvider::CreateTreeItemProvider(const ControlPath& path,
                                                                           uint64_t itemId,
                                                                           const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(
        expectedIdentity, _hwnd, path, itemId, AccessibilityProvider::TreeItemTag{});
}

IRawElementProviderFragment* AccessibilityProvider::CreateTabItemProvider(const ControlPath& path,
                                                                          uint64_t tabId,
                                                                          const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(
        expectedIdentity, _hwnd, path, tabId, AccessibilityFragmentKind::TabItem, uint64_t{0u});
}

IRawElementProviderFragment* AccessibilityProvider::CreateGridHeaderProvider(const ControlPath& path,
                                                                             size_t columnIndex,
                                                                             const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(
        expectedIdentity, _hwnd, path, columnIndex, AccessibilityProvider::GridHeaderTag{});
}

IRawElementProviderFragment* AccessibilityProvider::CreateGridRowProvider(const AccessibilitySnapshot& sourceSnapshot,
                                                                          const ControlPath& path,
                                                                          uint64_t rowId,
                                                                          const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    const auto* record = FindControlNavigationRecord(sourceSnapshot, path);
    if (! record || ! record->isGrid || ! record->Grid().gridModelIdentity || record->Grid().gridModelAssignmentGeneration == 0u)
    {
        return nullptr;
    }
    // The row id and assignment must come from the same query snapshot, even if the owner publishes a replacement
    // before the peer is constructed. A peer for the retired assignment then disconnects instead of aliasing it.
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(
        expectedIdentity, _hwnd, path, rowId, AccessibilityFragmentKind::GridRow, record->Grid().gridModelAssignmentGeneration);
}

IRawElementProviderFragment* AccessibilityProvider::CreateGridCellProvider(const AccessibilitySnapshot& sourceSnapshot,
                                                                           const ControlPath& path,
                                                                           uint64_t rowId,
                                                                           size_t columnIndex,
                                                                           const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    const auto cell = FindSnapshotGridCellRecord(sourceSnapshot, path, rowId, columnIndex);
    if (! cell || ! cell->controlRecord->Grid().gridModelIdentity || cell->controlRecord->Grid().gridModelAssignmentGeneration == 0u)
    {
        return nullptr;
    }
    return MakeIdentifiedProvider<IRawElementProviderFragment, AccessibilityProvider>(expectedIdentity,
                                                                                      _hwnd,
                                                                                      path,
                                                                                      rowId,
                                                                                      columnIndex,
                                                                                      cell->controlRecord->Grid().gridModelIdentity,
                                                                                      cell->controlRecord->Grid().gridModelAssignmentGeneration);
}

IRawElementProviderFragment* AccessibilityProvider::CreateProviderFromNavigationTarget(const AccessibilitySnapshot& sourceSnapshot,
                                                                                       const AccessibilityNavigationTarget& navigationTarget,
                                                                                       const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    switch (navigationTarget.kind)
    {
        case AccessibilityFragmentKind::Root:
        {
            return CreateRootFragmentProvider(expectedIdentity);
        }
        // A control's element, which is the window's root element when a collapsed semantic root stands for the control: the
        // parent of the control's fragments (its tree items, grid headers and rows, reveal button) is a Control target.
        case AccessibilityFragmentKind::Control: return CreateControlProvider(navigationTarget.path, expectedIdentity);
        case AccessibilityFragmentKind::TextFieldPasswordRevealButton:
            return CreateTextFieldPasswordRevealButtonProvider(navigationTarget.path, expectedIdentity);
        case AccessibilityFragmentKind::TreeItem: return CreateTreeItemProvider(navigationTarget.path, navigationTarget.treeItemId, expectedIdentity);
        case AccessibilityFragmentKind::TabItem: return CreateTabItemProvider(navigationTarget.path, navigationTarget.gridRowId, expectedIdentity);
        case AccessibilityFragmentKind::GridHeader: return CreateGridHeaderProvider(navigationTarget.path, navigationTarget.gridColumnIndex, expectedIdentity);
        case AccessibilityFragmentKind::GridRow:
            return CreateGridRowProvider(sourceSnapshot, navigationTarget.path, navigationTarget.gridRowId, expectedIdentity);
        case AccessibilityFragmentKind::GridCell:
            return CreateGridCellProvider(
                sourceSnapshot, navigationTarget.path, navigationTarget.gridRowId, navigationTarget.gridColumnIndex, expectedIdentity);
        default: return nullptr;
    }
}

ITextRangeProvider* AccessibilityProvider::CreateTextRangeProvider(const ControlPath& path,
                                                                   size_t start,
                                                                   size_t end,
                                                                   const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<ITextRangeProvider, AccessibilityTextRangeProvider>(expectedIdentity, _hwnd, path, start, end);
}

ITextRangeProvider* AccessibilityProvider::CreateTextRangeProvider(const ControlPath& path,
                                                                   size_t start,
                                                                   size_t end,
                                                                   std::vector<D2D1_RECT_F> boundsOverrideDip,
                                                                   const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<ITextRangeProvider, AccessibilityTextRangeProvider>(expectedIdentity, _hwnd, path, start, end, std::move(boundsOverrideDip));
}

ITextRangeProvider* AccessibilityProvider::CreateTextRangeProvider(
    const ControlPath& path, size_t start, size_t end, PinnedRangeText textOverride, const AccessibilityControlIdentity& expectedIdentity) noexcept
{
    return MakeIdentifiedProvider<ITextRangeProvider, AccessibilityTextRangeProvider>(expectedIdentity, _hwnd, path, start, end, std::move(textOverride));
}

ITextRangeProvider* AccessibilityProvider::CreateTextDocumentRangeProvider(const AccessibilityControlNavigationSnapshot& record) noexcept
{
    if (! record.controlSupportsText)
    {
        return nullptr;
    }

    return CreateTextRangeProvider(record.path, 0u, record.Text().controlAccessibleText.size(), CaptureControlIdentity(record));
}

[[nodiscard]] bool SearchAccessibilityPathForTarget(
    const Control* current, const ControlPath& basePath, const Control* target, ControlPath& outPath, size_t& visited) noexcept
{
    if (! current)
    {
        return false;
    }

    ++visited;
    if (! current->IsVisible())
    {
        return false;
    }

    if (current == target && IsSemanticAccessibilityControl(current))
    {
        outPath = basePath;
        return true;
    }

    for (size_t index = 0u; index < current->GetLogicalChildCount(); ++index)
    {
        const Control* child = current->GetLogicalChild(index);
        if (! child)
        {
            continue;
        }

        ControlPath childPath{};
        if (! TryAppendPathIndex(basePath, index, childPath))
        {
            continue;
        }

        if (SearchAccessibilityPathForTarget(child, childPath, target, outPath, visited))
        {
            return true;
        }
    }

    return false;
}

[[nodiscard]] bool FindAccessibilityPathForTarget(const Control* current, const ControlPath& basePath, const Control* target, ControlPath& outPath) noexcept
{
    size_t visited   = 0u;
    const bool found = SearchAccessibilityPathForTarget(current, basePath, target, outPath, visited);
    CountAccessibilityResolutionVisits(visited);
    return found;
}

// The path of `control` in a window host's live tree, which is what a search of that tree finds. While the published
// snapshot still describes the tree, its table names the path and a walk down it confirms the control is there; a
// control the snapshot does not hold (added since it was published, or hidden, or no element) is searched for.
[[nodiscard]] bool FindWindowHostControlPath(const AccessibilitySnapshot* snapshot, Control* root, const Control* control, ControlPath& outPath) noexcept
{
    if (snapshot)
    {
        if (const std::optional<uint32_t> ordinal = FindControlRecordOrdinalByAddress(*snapshot, control))
        {
            const ControlPath& published = snapshot->controlNavigationRecords[ordinal.value()].path;
            if (ResolveControlAtPath(root, published) == control && IsControlPathVisible(root, published) && IsSemanticAccessibilityControl(control))
            {
                outPath = published;
                return true;
            }
        }
    }

    return FindAccessibilityPathForTarget(root, ControlPath{}, control, outPath);
}

} // namespace

TextUnit NormalizeAccessibilityTextUnit(TextUnit unit) noexcept
{
    switch (unit)
    {
        case TextUnit_Character: return TextUnit_Character;
        case TextUnit_Format:
        case TextUnit_Word: return TextUnit_Word;
        case TextUnit_Line: return TextUnit_Line;
        case TextUnit_Paragraph:
        case TextUnit_Page:
        case TextUnit_Document:
        default: return TextUnit_Document;
    }
}

TextRangeUnitMoveResult MoveAccessibilityTextPositionByUnit(std::wstring_view text, size_t position, TextUnit unit, int count) noexcept
{
    const TextUnit supportedUnit = NormalizeAccessibilityTextUnit(unit);
    if (supportedUnit == TextUnit_Character || supportedUnit == TextUnit_Word)
    {
        return MoveTextRangePositionByUnit(text, position, supportedUnit, count);
    }
    if (supportedUnit == TextUnit_Line)
    {
        return MoveTextRangePositionByLine(text, position, count);
    }

    const size_t clamped = std::min(position, text.size());
    if (count > 0 && clamped < text.size())
    {
        return TextRangeUnitMoveResult{text.size(), 1};
    }
    if (count < 0 && clamped > 0u)
    {
        return TextRangeUnitMoveResult{0u, -1};
    }
    return TextRangeUnitMoveResult{clamped, 0};
}

AccessibilityTextUnitSpan GetEnclosingAccessibilityTextUnitSpan(std::wstring_view text, size_t position, TextUnit unit) noexcept
{
    const TextUnit supportedUnit = NormalizeAccessibilityTextUnit(unit);
    TextRangeSpan span{};
    if (supportedUnit == TextUnit_Character)
    {
        span = GetEnclosingTextRangeCharacterSpan(text, position);
    }
    else if (supportedUnit == TextUnit_Word)
    {
        span = GetEnclosingTextRangeWordSpan(text, position);
    }
    else if (supportedUnit == TextUnit_Line)
    {
        span = GetTextRangeLineSpanAtPosition(text, position);
    }
    else
    {
        span = TextRangeSpan{0u, text.size()};
    }
    return AccessibilityTextUnitSpan{span.start, span.end};
}

// A provider for an event about `control` in a window host, or null when no client could observe it. A collapsed
// semantic root is reported through the canonical root provider, as clients see it. A path provider adopts the
// retained target and pins no snapshot, so UIA's retention of event providers stays O(1) per event.
[[nodiscard]] wil::com_ptr_nothrow<IRawElementProviderSimple> CreateWindowHostEventProvider(HWND hwnd, const Control* control) noexcept
{
    if (! hwnd || ! control || ! InvokeNativeUia(UiaClientsAreListening))
        return {};
    // This internal intrusive target is not IUnknown (its Release result is nodiscard).
    // Give WIL an explicit close policy instead of imposing COM pointer semantics on it.
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(AcquireWindowHostAccessibilityTarget(hwnd));
    if (! target)
        return {};
    ControlHost* const host = target.get()->ResolveHost();
    ControlPath path{};
    const auto snapshot = target.get()->snapshot.load(std::memory_order_acquire);
    if (! host || ! FindWindowHostControlPath(snapshot.get(), host->GetRoot(), control, path))
        return {};
    // The provider retains the target and survives UIA reentrancy without borrowing the control.
    return CreateControlElement(target.get(), hwnd, path);
}

namespace
{
// The UIA focus-changed event for the element a window host's snapshot has focused, as GetFocus reports it: a tree
// item, a grid row, a control, or the window itself when no control has focus. Only while that window holds the
// foreground's keyboard focus (a window that just lost the foreground must not take a screen reader's attention back)
// and a client listens. Native menu popups raise theirs once a keyboard transition completes. Returns whether it
// raised the event.
bool AnnounceWindowHostFocus(HWND hwnd) noexcept
{
    const Failure::Scope failureScope;
    if (! hwnd || IsNativeMenuPopupWindow(hwnd) || ! InvokeNativeUia(UiaClientsAreListening))
        return false;
    GUITHREADINFO focus{};
    focus.cbSize = sizeof(focus);
    if (GetGUIThreadInfo(0u, &focus) == FALSE || focus.hwndFocus != hwnd)
        return false;
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(AcquireWindowHostAccessibilityTarget(hwnd));
    if (! target)
        return false;
    const auto snapshot = target.get()->snapshot.load(std::memory_order_acquire);
    if (! snapshot || ! snapshot->alive || ! snapshot->hasRetainedRoot)
        return false;
    wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
    const std::optional<AccessibilityFocusedFragmentSnapshot>& fragment = snapshot->focusedFragment;
    if (! fragment.has_value() || (fragment->kind == AccessibilityFragmentKind::Control && SnapshotPathIsCollapsedSemanticRoot(*snapshot, fragment->path)))
    {
        const auto root = AcquireCanonicalRootProvider(target.get());
        if (! root || FAILED(root.query_to(provider.put())))
            return false;
    }
    else
    {
        AccessibilityProvider* raw = nullptr;
        switch (fragment->kind)
        {
            case AccessibilityFragmentKind::TreeItem:
                raw = new (std::nothrow) AccessibilityProvider(target.get(), hwnd, fragment->path, fragment->treeItemId, AccessibilityProvider::TreeItemTag{});
                break;
            case AccessibilityFragmentKind::GridRow:
            {
                const auto* record = FindControlNavigationRecord(*snapshot, fragment->path);
                if (! record || ! record->isGrid || record->Grid().gridModelAssignmentGeneration == 0u)
                    return false;
                raw = new (std::nothrow) AccessibilityProvider(
                    target.get(), hwnd, fragment->path, fragment->gridRowId, AccessibilityFragmentKind::GridRow, record->Grid().gridModelAssignmentGeneration);
                break;
            }
            case AccessibilityFragmentKind::TabItem:
                raw = new (std::nothrow)
                    AccessibilityProvider(target.get(), hwnd, fragment->path, fragment->gridRowId, AccessibilityFragmentKind::TabItem, uint64_t{0u});
                break;
            case ::DxUi::AccessibilityFragmentKind::Control:
            case ::DxUi::AccessibilityFragmentKind::GridCell:
            case ::DxUi::AccessibilityFragmentKind::GridHeader:
            case ::DxUi::AccessibilityFragmentKind::Root:
            case ::DxUi::AccessibilityFragmentKind::TextFieldPasswordRevealButton:
            default: raw = new (std::nothrow) AccessibilityProvider(target.get(), hwnd, fragment->path); break;
        }
        if (! raw)
            return false;
        // The provider adopts the retained target.
        static_cast<void>(target.release());
        provider.attach(raw);
    }
    return SUCCEEDED(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_AutomationFocusChangedEventId));
}

// The UI Automation selection events for the selection changes a publish found in trees and grids (see SelectionChange): per
// changed item or row, from that item's own element, the IsSelected property change and the pattern's selected, added or
// removed event; for a change too large to name, the invalidated event of the tree's or grid's element (the window's when a
// collapsed semantic root stands for it). Every provider holds a reference of `target`, which the caller keeps; `hwnd` is null
// for an embedded target. Something else may run while they are raised (an outgoing call of UI Automation's in a single-threaded
// apartment dispatches messages): the raising ends once the host is disconnected or an embedded view's root is gone, and the
// raising of a control's change ends once that control is no longer the one published at its path (hidden, removed or replaced,
// which republishes). The providers never touch a control; the events left are dropped, not raised on elements that are gone.
void RaiseSelectionEvents(WindowHostAccessibilityTarget& target, HWND hwnd, const std::vector<SelectionChange>& changes) noexcept
{
    const Failure::Scope failureScope;
    const auto expectedSnapshot = target.snapshot.load(std::memory_order_acquire);
    const auto connected        = [&]() noexcept
    {
        return target.host.load(std::memory_order_acquire) != nullptr &&
               (target.embedded ? ! target.rootLifetime.expired() : target.publishedRevision == target.dirtyRevision) &&
               target.snapshot.load(std::memory_order_acquire) == expectedSnapshot;
    };
    const auto published = [&](const SelectionChange& change) noexcept
    {
        const std::shared_ptr<const AccessibilitySnapshot> snapshot = target.snapshot.load(std::memory_order_acquire);
        const AccessibilityControlNavigationSnapshot* const record  = snapshot ? FindControlNavigationRecord(*snapshot, change.path) : nullptr;
        return record && record->controlVisible && ! record->controlLifetime.expired() && record->controlIdentity == change.controlIdentity;
    };
    const auto live             = [&](const SelectionChange& change) noexcept { return connected() && published(change); };
    const auto makeItemProvider = [&](const SelectionChange& change, uint64_t id) noexcept -> wil::com_ptr_nothrow<IRawElementProviderSimple>
    {
        const auto* record = expectedSnapshot ? FindControlNavigationRecord(*expectedSnapshot, change.path) : nullptr;
        if (change.itemKind == AccessibilityFragmentKind::GridRow && (! record || ! record->isGrid || record->Grid().gridModelAssignmentGeneration == 0u))
            return {};
        static_cast<void>(target.AddRef());
        AccessibilityProvider* const raw =
            change.itemKind == AccessibilityFragmentKind::TabItem
                ? new (std::nothrow) AccessibilityProvider(&target, hwnd, change.path, id, AccessibilityFragmentKind::TabItem, uint64_t{0u})
            : change.itemKind == AccessibilityFragmentKind::GridRow
                ? new (std::nothrow)
                      AccessibilityProvider(&target, hwnd, change.path, id, AccessibilityFragmentKind::GridRow, record->Grid().gridModelAssignmentGeneration)
            : record
                ? new (std::nothrow) AccessibilityProvider(
                      &target, hwnd, change.path, id, CaptureControlIdentity(*record), AccessibilityProvider::TreeItemTag{}, AccessibilityProvider::EventTag{})
                : nullptr;
        if (! raw)
        {
            static_cast<void>(target.Release());
            return {};
        }
        wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
        provider.attach(static_cast<IRawElementProviderSimple*>(raw));
        return provider;
    };
    // An item's events; false once the raising of its change has ended.
    const auto raiseItem = [&](const SelectionChange& change, uint64_t id, bool selected, EVENTID eventId) noexcept
    {
        if (! live(change))
            return false;
        if (const wil::com_ptr_nothrow<IRawElementProviderSimple> item = makeItemProvider(change, id))
        {
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent,
                                              item.get(),
                                              UIA_SelectionItemIsSelectedPropertyId,
                                              VariantFromBool(! selected),
                                              VariantFromBool(selected)));
            NotifySelectionEventRaisedForTest();
            if (eventId != 0 && live(change))
            {
                static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, item.get(), eventId));
                NotifySelectionEventRaisedForTest();
            }
        }
        return true;
    };

    for (const SelectionChange& change : changes)
    {
        if (! connected())
            return;
        if (! published(change))
            continue;
        if (change.invalidated)
        {
            // The tree or grid itself: its own element, or the window's when a collapsed semantic root stands for it, as clients see it.
            if (const wil::com_ptr_nothrow<IRawElementProviderSimple> container = CreateControlElement(&target, hwnd, change.path))
            {
                static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, container.get(), UIA_Selection_InvalidatedEventId));
                NotifySelectionEventRaisedForTest();
            }
            continue;
        }
        // A selection that became one new item says so with that item's event, which says the others left it.
        bool raising = true;
        for (size_t index = 0u; raising && index < change.removed.size(); ++index)
            raising = raiseItem(change, change.removed[index], false, change.replaced ? 0 : UIA_SelectionItem_ElementRemovedFromSelectionEventId);
        for (size_t index = 0u; raising && index < change.added.size(); ++index)
            raising = raiseItem(change,
                                change.added[index],
                                true,
                                change.replaced ? UIA_SelectionItem_ElementSelectedEventId : UIA_SelectionItem_ElementAddedToSelectionEventId);
    }
}

void QueueEmbeddedPropertyChange(WindowHostAccessibilityTarget& target,
                                 const AccessibilityControlNavigationSnapshot& record,
                                 IRawElementProviderSimple* provider,
                                 PROPERTYID id,
                                 const VARIANT& previous,
                                 const VARIANT& current,
                                 std::optional<uint64_t> treeItemId                               = std::nullopt,
                                 std::optional<AccessibilitySemanticPropertyIdentity> semanticKey = std::nullopt,
                                 AccessibilityFragmentKind fragmentKind                           = AccessibilityFragmentKind::Control) noexcept;

// One tree item's ExpandCollapse state change, raised from the item's own element.
void RaiseTreeItemExpansionChange(
    WindowHostAccessibilityTarget& target, const AccessibilityControlNavigationSnapshot& record, uint64_t itemId, bool wasExpanded, bool expanded) noexcept
{
    const Failure::Scope failureScope;
    const auto state = [](bool value) noexcept { return VariantFromInt(value ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed); };
    static_cast<void>(target.AddRef());
    auto* const raw = new (std::nothrow) AccessibilityProvider(
        &target, target.hwnd, record.path, itemId, CaptureControlIdentity(record), AccessibilityProvider::TreeItemTag{}, AccessibilityProvider::EventTag{});
    if (! raw)
    {
        static_cast<void>(target.Release());
        return;
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
    provider.attach(static_cast<IRawElementProviderSimple*>(raw));
    const auto previous = state(wasExpanded);
    const auto current  = state(expanded);
    if (target.embedded)
        QueueEmbeddedPropertyChange(target, record, provider.get(), UIA_ExpandCollapseExpandCollapseStatePropertyId, previous, current, itemId);
    else
        static_cast<void>(
            InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), UIA_ExpandCollapseExpandCollapseStatePropertyId, previous, current));
    NotifyPropertyEventRaisedForTest(UIA_ExpandCollapseExpandCollapseStatePropertyId);
}

// The ExpandCollapse state changes of a tree's items between two publishes, each from the item's own element. An expansion
// or a collapse inserts or removes one block of rows, so an item is matched at its own index or at the index the block
// shifted it to; an item matched at neither raises nothing (the structure change the new rows raise covers it). False once
// the raising has ended: the host disconnected or the publish was superseded while a client was called.
template <typename Connected>
[[nodiscard]] bool RaiseTreeExpansionChanges(WindowHostAccessibilityTarget& target,
                                             const AccessibilityControlNavigationSnapshot& before,
                                             const AccessibilityControlNavigationSnapshot& record,
                                             const Connected& connected) noexcept
{
    const auto& previousItems = before.Tree().treeItems;
    const auto& currentItems  = record.Tree().treeItems;
    const auto findPrevious   = [&](size_t index) noexcept -> const AccessibilityTreeItemSnapshotRecord*
    {
        const uint64_t itemId = currentItems[index].itemId;
        if (index < previousItems.size() && previousItems[index].itemId == itemId)
            return &previousItems[index];
        // The block's rows sit before the shifted ones, so a shifted index lies past the block on both sides.
        const size_t shifted = index + previousItems.size() - currentItems.size();
        return shifted < previousItems.size() && previousItems[shifted].itemId == itemId ? &previousItems[shifted] : nullptr;
    };
    for (size_t index = 0u; index < currentItems.size(); ++index)
    {
        const AccessibilityTreeItemSnapshotRecord& item = currentItems[index];
        const AccessibilityTreeItemSnapshotRecord* was  = item.hasChildren ? findPrevious(index) : nullptr;
        if (! was || ! was->hasChildren || was->expanded == item.expanded)
            continue;
        if (! connected())
            return false;
        if (record.controlLifetime.expired())
            return true;
        RaiseTreeItemExpansionChange(target, record, item.itemId, was->expanded, item.expanded);
    }
    return true;
}

// A legacy Tree row's badge text is an item status, not part of its identity or name. Publish a property event only when
// the ordered item identities are unchanged; structural changes already invalidate the child list and are handled above.
template <typename Connected>
[[nodiscard]] bool RaiseTreeItemStatusChanges(WindowHostAccessibilityTarget& target,
                                              const AccessibilityControlNavigationSnapshot& before,
                                              const AccessibilityControlNavigationSnapshot& record,
                                              bool& structureChanged,
                                              const Connected& connected) noexcept
{
    const Failure::Scope failureScope;
    if (before.Tree().treeItems.size() != record.Tree().treeItems.size() ||
        ! std::ranges::equal(
            before.Tree().treeItems, record.Tree().treeItems, {}, &AccessibilityTreeItemSnapshotRecord::itemId, &AccessibilityTreeItemSnapshotRecord::itemId))
        return true;

    // W10.3: a row whose content arrived, failed, or is asked again (not Ready in at least one of the two publications) says so
    // only when it is the focused row of a focused tree, as the Grid's rows: the others raise nothing and count for nothing.
    const auto silentStateChange = [&](size_t index) noexcept
    {
        const bool stateChange = before.Tree().treeItems[index].notReady || record.Tree().treeItems[index].notReady;
        return stateChange && ! (record.controlHasFocus && record.Tree().focusedTreeVisibleIndex == index);
    };
    constexpr size_t maximumItemEvents = 20u;
    size_t changed{};
    for (size_t index = 0u; index < record.Tree().treeItems.size(); ++index)
    {
        if (silentStateChange(index))
            continue;
        changed += before.Tree().treeItems[index].badgeText != record.Tree().treeItems[index].badgeText ? 1u : 0u;
        changed += before.Tree().treeItems[index].text != record.Tree().treeItems[index].text ? 1u : 0u;
        if (changed > maximumItemEvents)
        {
            structureChanged = true;
            return true;
        }
    }

    for (size_t index = 0u; index < record.Tree().treeItems.size(); ++index)
    {
        const auto& previousItem = before.Tree().treeItems[index];
        const auto& currentItem  = record.Tree().treeItems[index];
        if ((previousItem.badgeText == currentItem.badgeText && previousItem.text == currentItem.text) || silentStateChange(index))
            continue;
        if (! connected())
            return false;
        if (record.controlLifetime.expired())
            return true;

        static_cast<void>(target.AddRef());
        AccessibilityProvider* const raw = new (std::nothrow) AccessibilityProvider(&target,
                                                                                    target.hwnd,
                                                                                    record.path,
                                                                                    currentItem.itemId,
                                                                                    CaptureControlIdentity(record),
                                                                                    AccessibilityProvider::TreeItemTag{},
                                                                                    AccessibilityProvider::EventTag{});
        if (! raw)
        {
            static_cast<void>(target.Release());
            continue;
        }
        wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
        provider.attach(static_cast<IRawElementProviderSimple*>(raw));
        const auto raise = [&](PROPERTYID id, const std::wstring& previous, const std::wstring& current)
        {
            if (previous == current || ! connected() || record.controlLifetime.expired())
                return;
            wil::unique_bstr previousText(SysAllocStringLen(previous.data(), static_cast<UINT>(previous.size())));
            wil::unique_bstr currentText(SysAllocStringLen(current.data(), static_cast<UINT>(current.size())));
            if ((! previousText && ! previous.empty()) || (! currentText && ! current.empty()))
                return;
            VARIANT oldValue{}, newValue{};
            oldValue.vt = newValue.vt = VT_BSTR;
            oldValue.bstrVal          = previousText.get();
            newValue.bstrVal          = currentText.get();
            if (connected() && ! record.controlLifetime.expired())
            {
                if (target.embedded)
                    QueueEmbeddedPropertyChange(target, record, provider.get(), id, oldValue, newValue, currentItem.itemId);
                else
                    static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), id, oldValue, newValue));
                NotifyPropertyEventRaisedForTest(id);
                RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Property, id, &record.path, record.controlIdentity, &oldValue, &newValue);
            }
        };
        raise(UIA_NamePropertyId, previousItem.text, currentItem.text);
        // W10.3: a change of state says so by the Name change alone, as the Grid's focused row, so a screen reader speaks once;
        // the row's ItemStatus (the state text) keeps its value for a client that reads it.
        if (! previousItem.notReady && ! currentItem.notReady)
            raise(UIA_ItemStatusPropertyId, previousItem.badgeText, currentItem.badgeText);
    }
    return connected();
}

// W10.3: rows whose content arrived, failed, or is asked again after a failure changed their names and their cells. Only the
// focused row says so, by its Name, when its name changed between two publications and it was not ready in at least one of
// them, so a screen reader hears the row it is on and nothing for the others: no structure change (the rows existed), no
// focus or selection change. Any other change of a Grid's rows and cells raises nothing here.
template <typename Connected>
[[nodiscard]] bool RaiseGridFocusedRowArrival(WindowHostAccessibilityTarget& target,
                                              const AccessibilitySnapshot& current,
                                              const AccessibilityControlNavigationSnapshot& before,
                                              const AccessibilityControlNavigationSnapshot& record,
                                              const Connected& connected) noexcept
{
    const Failure::Scope failureScope;
    if (! record.controlHasFocus || ! current.focusedFragment || current.focusedFragment->kind != AccessibilityFragmentKind::GridRow ||
        ! AreControlPathsEqual(current.focusedFragment->path, record.path) ||
        before.Grid().gridModelAssignmentGeneration != record.Grid().gridModelAssignmentGeneration || record.Grid().gridModelAssignmentGeneration == 0u)
        return true;
    const uint64_t rowId                                     = current.focusedFragment->gridRowId;
    const AccessibilityGridRowSnapshotRecord* const previous = FindSnapshotGridRowRecord(before, rowId);
    const AccessibilityGridRowSnapshotRecord* const arrived  = FindSnapshotGridRowRecord(record, rowId);
    if (! previous || ! arrived || (! previous->gridRowPending && ! arrived->gridRowPending) ||
        previous->gridRowAccessibleName == arrived->gridRowAccessibleName)
        return true;
    if (! connected())
        return false;
    if (record.controlLifetime.expired())
        return true;
    static_cast<void>(target.AddRef());
    AccessibilityProvider* const raw = new (std::nothrow)
        AccessibilityProvider(&target, target.hwnd, record.path, rowId, AccessibilityFragmentKind::GridRow, record.Grid().gridModelAssignmentGeneration);
    if (! raw)
    {
        static_cast<void>(target.Release());
        return true;
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
    provider.attach(static_cast<IRawElementProviderSimple*>(raw));
    const std::wstring& oldName = previous->gridRowAccessibleName;
    const std::wstring& newName = arrived->gridRowAccessibleName;
    wil::unique_bstr oldText(SysAllocStringLen(oldName.data(), static_cast<UINT>(oldName.size())));
    wil::unique_bstr newText(SysAllocStringLen(newName.data(), static_cast<UINT>(newName.size())));
    if ((! oldText && ! oldName.empty()) || (! newText && ! newName.empty()))
        return true;
    VARIANT oldValue{}, newValue{};
    oldValue.vt = newValue.vt = VT_BSTR;
    oldValue.bstrVal          = oldText.get();
    newValue.bstrVal          = newText.get();
    if (connected() && ! record.controlLifetime.expired())
    {
        if (target.embedded)
            QueueEmbeddedPropertyChange(
                target, record, provider.get(), UIA_NamePropertyId, oldValue, newValue, std::nullopt, std::nullopt, AccessibilityFragmentKind::GridRow);
        else
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), UIA_NamePropertyId, oldValue, newValue));
        NotifyPropertyEventRaisedForTest(UIA_NamePropertyId);
        RecordAccessibilityEventForTest(
            AccessibilityRaisedEventKindForTest::Property, UIA_NamePropertyId, &record.path, record.controlIdentity, &oldValue, &newValue);
    }
    return connected();
}

// The same changes for a tree whose rows come from a prepared source, which is never traversed: the items an expansion
// acts on, the focused one before and after the change (a key, a click on its expander and the focused row's
// ExpandCollapse act on it), say whether they expanded or collapsed, read through the sources' bounded FindItem. A
// change elsewhere raises the structure change alone.
template <typename Connected>
[[nodiscard]] bool RaisePreparedTreeExpansionChanges(WindowHostAccessibilityTarget& target,
                                                     const AccessibilityControlNavigationSnapshot& before,
                                                     const AccessibilityControlNavigationSnapshot& record,
                                                     const Connected& connected) noexcept
{
    if (before.Tree().treeBindingRevision != record.Tree().treeBindingRevision)
        return true; // Rows from a replaced model do not carry the old model's expansion events.
    std::array<uint64_t, 2> candidates{};
    size_t count = 0u;
    for (const AccessibilityControlNavigationSnapshot* snapshot : {&before, &record})
    {
        const auto focused = snapshot->Tree().focusedTreeVisibleIndex
                                 ? FindSnapshotTreeItemRecordByVisibleIndex(*snapshot, *snapshot->Tree().focusedTreeVisibleIndex)
                                 : std::nullopt;
        if (focused && (count == 0u || candidates[0] != focused->itemId))
            candidates[count++] = focused->itemId;
    }
    for (size_t index = 0u; index < count; ++index)
    {
        const auto was = FindSnapshotTreeItemRecord(before, candidates[index]);
        const auto now = FindSnapshotTreeItemRecord(record, candidates[index]);
        if (! was || ! now || ! was->hasChildren || ! now->hasChildren || was->expanded == now->expanded)
            continue;
        if (! connected())
            return false;
        if (record.controlLifetime.expired())
            return true;
        RaiseTreeItemExpansionChange(target, record, candidates[index], was->expanded, now->expanded);
    }
    if (target.embedded)
    {
        size_t index = 0u;
        while (index < target.pendingTreeExpansionCount)
        {
            const auto hint = target.pendingTreeExpansions[index];
            if (hint.identity != record.controlIdentity || hint.binding != record.Tree().treeBindingRevision)
            {
                ++index;
                continue;
            }
            const auto was = FindSnapshotTreeItemRecord(before, hint.itemId);
            const auto now = FindSnapshotTreeItemRecord(record, hint.itemId);
            if (now && now->hasChildren && now->expanded != hint.expanded)
            {
                ++index; // The application has not published the requested state yet.
                continue;
            }
            target.pendingTreeExpansions[index] = target.pendingTreeExpansions[--target.pendingTreeExpansionCount];
            const bool focused                  = std::find(candidates.begin(), candidates.begin() + static_cast<ptrdiff_t>(count), hint.itemId) !=
                                                  candidates.begin() + static_cast<ptrdiff_t>(count);
            if (! was || ! now || ! was->hasChildren || ! now->hasChildren || was->expanded == now->expanded || focused)
                continue;
            if (! connected())
                return false;
            if (record.controlLifetime.expired())
                return true;
            RaiseTreeItemExpansionChange(target, record, hint.itemId, was->expanded, now->expanded);
        }
    }
    return true;
}

struct RangePropertyChange
{
    PROPERTYID id;
    double previous;
    double current;
};

[[nodiscard]] std::array<RangePropertyChange, 5> GetRangePropertyChanges(const AccessibilityControlNavigationSnapshot& previous,
                                                                         const AccessibilityControlNavigationSnapshot& current) noexcept
{
    return {{{UIA_RangeValueValuePropertyId, previous.Range().controlRangeValue, current.Range().controlRangeValue},
             {UIA_RangeValueMinimumPropertyId, previous.Range().controlRangeMinimum, current.Range().controlRangeMinimum},
             {UIA_RangeValueMaximumPropertyId, previous.Range().controlRangeMaximum, current.Range().controlRangeMaximum},
             {UIA_RangeValueSmallChangePropertyId, previous.Range().controlRangeSmallChange, current.Range().controlRangeSmallChange},
             {UIA_RangeValueLargeChangePropertyId, previous.Range().controlRangeLargeChange, current.Range().controlRangeLargeChange}}};
}

} // namespace

void RaiseWindowHostFocusChanged(HWND hwnd, const Control* control) noexcept
{
    if (const auto provider = CreateWindowHostEventProvider(hwnd, control))
        static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_AutomationFocusChangedEventId));
}

void RaiseWindowHostDisclosureChanged(HWND hwnd, const Control* control, bool expanded) noexcept
{
    static_cast<void>(expanded);
    if (! control)
        return;
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(AcquireWindowHostAccessibilityTarget(hwnd));
    if (target)
        RefreshWindowHostAccessibilitySnapshot(hwnd, target.get()->ResolveHost());
}

bool RaiseWindowHostTextInputAutomationEvent(HWND hwnd, const Control* control, TextInputAutomationEventKind kind) noexcept
{
    if (! hwnd || ! control)
        return false;
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(AcquireWindowHostAccessibilityTarget(hwnd));
    auto* target            = retained.get();
    ControlHost* const host = target ? target->ResolveHost() : nullptr;
    if (! host)
        return false;
    ControlPath path{};
    const bool queued =
        kind == TextInputAutomationEventKind::ActiveTextPositionChanged || kind == TextInputAutomationEventKind::TextEditConversionTargetChanged;
    const auto snapshot = queued ? std::shared_ptr<const AccessibilitySnapshot>{} : target->snapshot.load(std::memory_order_acquire);
    // Ordinary notifications only need to validate the current control. Use
    // the published address index and validate its path; a stale/missing record
    // retains the original live-tree search and refusal semantics.
    if (queued ? ! FindAccessibilityPathForTarget(host->GetRoot(), ControlPath{}, control, path)
               : ! FindWindowHostControlPath(snapshot.get(), host->GetRoot(), control, path))
        return false;
    // Ordinary text/selection/composition events are derived from the final snapshot difference.
    // Caret and conversion events also retain the final requested state in a bounded, reusable queue.
    if (queued)
    {
        const auto lifetime = GetControlLifetimeToken(*control);
        size_t index        = 0u;
        while (index < target->pendingTextEventCount && ! SameControlLifetime(target->pendingTextEvents[index].lifetime, lifetime))
            ++index;
        if (index == target->pendingTextEventCount)
        {
            if (index == target->pendingTextEvents.size())
            {
                OutputDebugStringW(L"DxUi: accessibility text-event queue exhausted.\n");
                return false;
            }
            ++target->pendingTextEventCount;
        }
        auto& pending    = target->pendingTextEvents[index];
        pending.path     = path;
        pending.lifetime = lifetime;
        pending.kinds |= 1u << static_cast<unsigned>(kind);
        // The caret alone: copying the text-input state to read it copied the whole document at every caret move.
        if (kind == TextInputAutomationEventKind::ActiveTextPositionChanged)
        {
            if (const std::optional<size_t> caret = EmbeddedAccessibilityAccess::NativeTextInputCaret(*host, control))
                pending.caret = *caret;
        }
    }
    RefreshWindowHostAccessibilitySnapshot(hwnd, host);
    return true;
}

void ResetAccessibilityTargetPendingPublication(WindowHostAccessibilityTarget& target) noexcept
{
    target.flushPosted = false;
    target.geometryDeferredForQuery.store(false, std::memory_order_release);
    target.queryFlushPosted.store(false, std::memory_order_relaxed);
    target.pendingFocusReporter.reset();
    target.pendingTextEventCount = 0u;
    for (auto& pending : target.pendingTextEvents)
        pending = {};
    target.heardChanges   = false;
    target.unheardChanges = false;
}

void RegisterWindowHostAccessibilityTarget(HWND hwnd, ControlHost* host) noexcept
{
    const Failure::Scope failureScope;
    if (host)
        ResetAccessibilityRecordMarks(*host); // a new attachment: no mark or flush of an earlier one rides on it (W8.2)
    if (hwnd && host)
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        static std::atomic<uintptr_t> nextCookie{1u};
        if (auto* target = FindRegisteredAccessibilityTarget(hwnd))
        {
            ResetAccessibilityTargetPendingPublication(*target);
            target->host.store(host, std::memory_order_release);
            target->attachmentCookie = nextCookie.fetch_add(1u, std::memory_order_relaxed);
            ++target->dirtyRevision;
            return;
        }

        auto* target = new (std::nothrow) WindowHostAccessibilityTarget(hwnd, host);
        if (! target)
        {
            SetLastError(ERROR_NOT_ENOUGH_MEMORY);
            return;
        }
        try
        {
            target->emptySnapshot = MakeEmptyAccessibilitySnapshot(hwnd);
            GetRegisteredAccessibilityTargets().insert(target);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }

        if (SetPropW(hwnd, kWindowHostPropName, target) == 0)
        {
            const DWORD error = GetLastError();
            GetRegisteredAccessibilityTargets().erase(target);
            static_cast<void>(target->Release());
            SetLastError(error);
            return;
        }

        target->attachmentCookie = nextCookie.fetch_add(1u, std::memory_order_relaxed);
    }
}

void UnregisterWindowHostAccessibilityTarget(HWND hwnd, ControlHost* host) noexcept
{
    if (! hwnd)
    {
        return;
    }

    wil::com_ptr_nothrow<IRawElementProviderSimple> providerToDisconnect;
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        auto* target = FindRegisteredAccessibilityTarget(hwnd);
        if (! target)
        {
            return;
        }

        const ControlHost* current = target->host.load(std::memory_order_acquire);
        if (host && current != host)
        {
            return;
        }

        target->diffBaseline.reset();
        target->eventBaseline.reset();
        ResetAccessibilityTargetPendingPublication(*target);
        PublishEmptyAccessibilitySnapshot(*target);
        // A flush posted for this attachment carries its cookie and is ignored after it: no later mark may wait on it (W8.2).
        if (current)
            ResetAccessibilityRecordMarks(*current);
        target->host.store(nullptr, std::memory_order_release);
        {
            const std::scoped_lock cacheLock(target->providerMutex);
            providerToDisconnect.attach(target->rootProvider.detach());
        }
        // The registration owns one reference, which the window property names while the window lives; a destroyed
        // window's property is already gone, and the reference is released all the same.
        GetRegisteredAccessibilityTargets().erase(target);
        if (GetPropW(hwnd, kWindowHostPropName) == target)
            static_cast<void>(RemovePropW(hwnd, kWindowHostPropName));
        static_cast<void>(target->Release());
    }

    // Disconnect the exact provider identity returned for this host before retiring the HWND map.
    // UI Automation may otherwise retain that provider when Win32 recycles the HWND for a later host.
    if (providerToDisconnect)
    {
        static_cast<void>(InvokeNativeUia(UiaDisconnectProvider, providerToDisconnect.get()));
    }
    static_cast<void>(InvokeNativeUia(UiaReturnRawElementProvider, hwnd, WPARAM{}, LPARAM{}, nullptr));
}

void NotifyWindowHostAccessibilityDestroyed(HWND hwnd) noexcept
{
    if (hwnd)
    {
        // UI Automation requires the provider map to be retired while handling window destruction.
        // Unregister repeats this as a fallback for owners that detach before WM_DESTROY.
        static_cast<void>(InvokeNativeUia(UiaReturnRawElementProvider, hwnd, WPARAM{}, LPARAM{}, nullptr));
    }
}

namespace
{
// The innermost AttestedInvalidation alive on this thread; each links to the one alive before it.
thread_local constinit AttestedInvalidation* g_innermostAttestation = nullptr;
} // namespace

void Detail::AccessibilityRecordMarksDeleter::operator()(AccessibilityRecordMarks* marks) const noexcept
{
    // An attestation outlives its host when application code its invalidation ran (a preparation request, a control
    // callback) destroyed the host: it must not write to the deleted marks when it ends.
    AttestedInvalidation::ForgetMarks(marks);
    delete marks;
}

AccessibilityRevisions ReadAccessibilityRevisions(const ControlHost& host) noexcept
{
    return EmbeddedAccessibilityAccess::Revisions(host);
}

AttestedInvalidation::AttestedInvalidation(const ControlHost* host, bool attest) noexcept : _outer(g_innermostAttestation)
{
    g_innermostAttestation = this;
    if (attest && host)
        if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*host))
        {
            marks->attestNextInvalidate = true;
            _marks                      = marks;
        }
}

AttestedInvalidation::~AttestedInvalidation()
{
    if (_marks)
        _marks->attestNextInvalidate = false; // Unconsumed: it never declares a later, unrelated invalidation.
    g_innermostAttestation = _outer;
}

void ControlModelQueryAccess::DeclaredGeometryInvalidate(const Control& owner) noexcept
{
    const AttestedInvalidation declared(ControlModelQueryAccess::Host(owner)); // the geometry move is marked
    owner.RequestInvalidate();
}

void AttestedInvalidation::ForgetMarks(const Detail::AccessibilityRecordMarks* marks) noexcept
{
    for (AttestedInvalidation* attestation = g_innermostAttestation; attestation; attestation = attestation->_outer)
        if (attestation->_marks == marks)
            attestation->_marks = nullptr;
}

bool ReportsOwnAccessibilityChanges(const Control& control) noexcept
{
    // Exact types: a derived class may change what its overrides publish without marking it.
    const std::type_info& type = typeid(control);
    return type == typeid(Slider) || type == typeid(Splitter) || type == typeid(ProgressBar);
}

namespace
{
// Adds `aspect` to `control`'s mark, merging with a mark it already has. Owner thread.
void AddAccessibilityRecordMark(Detail::AccessibilityRecordMarks& marks, const Control& control, AccessibilityRecordAspect aspect) noexcept
{
    ++marks.epoch;
    ++Detail::Work().accessibility.recordsMarked;
    for (size_t index = 0u; index < marks.count; ++index)
        if (marks.marks[index].control == &control && ! marks.marks[index].lifetime.expired())
        {
            marks.marks[index].aspects = static_cast<uint8_t>(marks.marks[index].aspects | static_cast<uint8_t>(aspect));
            return;
        }
    // A scroll collapses as geometry does (W8.3): the common ancestor's geometry mark covers it. Its Scroll bit
    // survives so the publication gate still knows not to defer client-visible scroll movement.
    constexpr auto moved = static_cast<uint8_t>(AccessibilityRecordAspect::Geometry) | static_cast<uint8_t>(AccessibilityRecordAspect::Scroll);
    if (marks.count == marks.marks.size() && (static_cast<uint8_t>(aspect) & moved) != 0u)
    {
        // A layout that moves many controls: their geometry marks become one on their nearest common ancestor, whose subtree
        // they all lie in (a geometry mark already covers its subtree), so a pane laid out again stays one incremental
        // publication instead of overflowing into a whole build.
        constexpr size_t kDepth = 64u;
        std::array<const Control*, kDepth> chain{};
        size_t chainLength = 0u;
        for (const Control* ancestor = &control; ancestor && chainLength < kDepth; ancestor = ControlModelQueryAccess::LogicalParent(*ancestor))
            chain[chainLength++] = ancestor;
        size_t common                          = 0u; // chain[common] is the deepest ancestor every geometry mark lies under
        const unsigned int initialMovedAspects = static_cast<unsigned int>(aspect) & static_cast<unsigned int>(moved);
        uint8_t collapsedAspects               = static_cast<uint8_t>(initialMovedAspects);
        for (size_t index = 0u; index < marks.count && common < chainLength; ++index)
        {
            const Detail::AccessibilityRecordMark& mark = marks.marks[index];
            if ((mark.aspects & moved) == 0u)
                continue;
            const unsigned int markMovedAspects = static_cast<unsigned int>(mark.aspects) & static_cast<unsigned int>(moved);
            collapsedAspects                    = static_cast<uint8_t>(static_cast<unsigned int>(collapsedAspects) | markMovedAspects);
            if (mark.lifetime.expired())
            {
                common = chainLength; // a removed control: the structure changed, and the publication is whole anyway
                break;
            }
            size_t found = chainLength;
            for (const Control* ancestor = mark.control; ancestor && found == chainLength; ancestor = ControlModelQueryAccess::LogicalParent(*ancestor))
                for (size_t level = common; level < chainLength; ++level)
                    if (chain[level] == ancestor)
                    {
                        found = level;
                        break;
                    }
            common = found;
        }
        if (common < chainLength)
        {
            size_t kept = 0u;
            for (size_t index = 0u; index < marks.count; ++index)
            {
                Detail::AccessibilityRecordMark mark = std::move(marks.marks[index]);
                mark.aspects                         = static_cast<uint8_t>(mark.aspects & ~moved);
                if (mark.aspects != 0u)
                    marks.marks[kept++] = std::move(mark);
            }
            for (size_t index = kept; index < marks.count; ++index)
                marks.marks[index] = {};
            marks.count = kept;
            // Only marks that moved free a slot: when none did, nothing collapsed and the marks overflow below.
            if (marks.count < marks.marks.size())
            {
                ++Detail::Work().accessibility.geometryMarksCollapsed;
                const Control& ancestor = *chain[common];
                const unsigned int commonMovedAspects =
                    static_cast<unsigned int>(AccessibilityRecordAspect::Geometry) |
                    (static_cast<unsigned int>(collapsedAspects) & static_cast<unsigned int>(AccessibilityRecordAspect::Scroll));
                const uint8_t commonAspects = static_cast<uint8_t>(commonMovedAspects);
                // The common ancestor may keep a mark of its own (a name, a value): its geometry joins that slot.
                for (size_t index = 0u; index < marks.count; ++index)
                    if (marks.marks[index].control == &ancestor && ! marks.marks[index].lifetime.expired())
                    {
                        marks.marks[index].aspects = static_cast<uint8_t>(marks.marks[index].aspects | commonAspects);
                        return;
                    }
                marks.marks[marks.count++] = Detail::AccessibilityRecordMark{&ancestor, GetControlLifetimeToken(ancestor), commonAspects};
                return;
            }
        }
    }
    if (marks.count == marks.marks.size())
    {
        marks.overflow = true;
        return;
    }
    marks.marks[marks.count++] = Detail::AccessibilityRecordMark{&control, GetControlLifetimeToken(control), static_cast<uint8_t>(aspect)};
}
} // namespace

void ResetAccessibilityRecordMarks(const ControlHost& host) noexcept
{
    Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(host);
    if (! marks)
        return;
    for (size_t index = 0u; index < marks->count; ++index)
        marks->marks[index] = {};
    marks->count                     = 0u;
    marks->overflow                  = false;
    marks->wholeOwed                 = true;
    marks->flushRequested            = false;
    marks->dormant                   = false;
    marks->baseGeneration            = 0u;
    marks->geometryPublished         = false;
    marks->geometryDeferred          = false;
    marks->geometryDue               = false;
    marks->geometryMarks             = 0u;
    marks->geometryMarksAtDeferral   = 0u;
    marks->geometryDeferredAtMs      = 0u;
    marks->geometryWakeMs            = 0u;
    marks->geometryDeferralUndated   = false;
    marks->lastGeometryPublicationMs = 0u;
    ++marks->epoch;
}

std::optional<uint64_t> AccessibilityGeometryWakeDueTickMs(const ControlHost& host) noexcept
{
    const Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(host);
    if (! marks || ! marks->geometryDeferred)
        return std::nullopt;
    if (host.IsEmbedded())
        return 0u;
    using Marks = Detail::AccessibilityRecordMarks;
    return (std::min)(marks->geometryDeferredAtMs + Marks::kGeometrySettleMs, marks->lastGeometryPublicationMs + Marks::kGeometryPublicationIntervalMs);
}

void SettleAccessibilityGeometry(ControlHost& host, uint64_t nowTickMs, bool now) noexcept
{
    Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(host);
    HWND const hwnd                               = host.GetHwnd();
    if (! marks || host.IsEmbedded() || ! hwnd)
        return;
    if (! now)
    {
        // A deferral that read a held clock happened after that reading, at most at this wake: it is dated here, so the settle
        // counts from a time no earlier than the deferral's (between periodic ticks, a deferral read at the earlier tick
        // settled at the next tick 32 ms later while the layout still moved every few milliseconds).
        if (marks->geometryDeferred && marks->geometryDeferralUndated && nowTickMs > marks->geometryDeferredAtMs)
        {
            marks->geometryDeferredAtMs    = nowTickMs;
            marks->geometryDeferralUndated = false;
        }
        marks->geometryWakeMs = (std::max)(marks->geometryWakeMs, nowTickMs);
    }
    if (! marks->geometryDeferred)
        return;
    const std::optional<uint64_t> due = AccessibilityGeometryWakeDueTickMs(host);
    if (! now && (! due || nowTickMs < *due))
        return; // Still moving: the schedule wakes again at the due time.
    marks->geometryDeferred = false;
    marks->geometryDue      = true;
    marks->flushRequested   = false;
    RefreshWindowHostAccessibilitySnapshot(hwnd, &host, AccessibilityMutationKind::Marked);
}

void NoteAccessibilityRecordChange(const Control& control, AccessibilityRecordAspect aspect) noexcept
{
    ControlHost* const host = const_cast<ControlHost*>(ControlModelQueryAccess::Host(control));
    if (! host)
        return;
    Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*host);
    if (! marks)
    {
        // Nothing published yet: the first publication builds the whole window. A name or value still dirties a native
        // window's snapshot as it did before W8.2; a geometry never did, and a host that never published pays nothing for it.
        if (aspect == AccessibilityRecordAspect::Name || aspect == AccessibilityRecordAspect::Value)
            RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host, AccessibilityMutationKind::ContentOnly);
        return;
    }
    AddAccessibilityRecordMark(*marks, control, aspect);
    if (aspect == AccessibilityRecordAspect::Geometry || aspect == AccessibilityRecordAspect::Scroll)
        ++marks->geometryMarks;
    // A focus move raises its own mutation once both records are marked (ControlHost::SetFocusControl).
    if (aspect == AccessibilityRecordAspect::Focus)
        return;
    // A native window is dirtied once per publication: later marks ride on the flush already requested, and a layout pass that
    // moves a thousand controls takes the window's target once, not once per control.
    // A native build can already have read the mutated record. While it runs, a mark must advance the revision so the
    // build rejects that stale read and the flush retries against the latest state.
    if (! g_buildingNativeAccessibilitySnapshot && marks->flushRequested && ! host->IsEmbedded())
        return;
    // A native window already dirtied for an earlier mark that no client was interested in needs no second refresh (the
    // window's target, its registry lock and a dirty revision) for every SetBounds of a layout. Whether a client now listens
    // is asked again each time, so one that starts listening gets the next mark's flush; one that only queries latches the
    // window and publishes on its query, which builds from these marks or whole.
    if (! g_buildingNativeAccessibilitySnapshot && marks->dormant && ! host->IsEmbedded() && ! SystemClientsAreListening())
    {
        ++Detail::Work().accessibility.marksWhileDormant;
        return;
    }
    RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host, AccessibilityMutationKind::Marked);
}

void NoteAccessibilityGeometryMove(const Control& control, uint64_t interactionBefore, uint64_t hitBefore) noexcept
{
    const ControlHost* const host                 = ControlModelQueryAccess::Host(control);
    Detail::AccessibilityRecordMarks* const marks = host ? EmbeddedAccessibilityAccess::Marks(*host) : nullptr;
    if (! marks)
        return;
    // The move is accounted for only when the revisions were where the marks expected them: an unmarked move before it
    // keeps the chain broken, and the next publication is whole.
    const AccessibilityRevisions now = EmbeddedAccessibilityAccess::Revisions(*host);
    if (marks->interactionRevision == interactionBefore && marks->hitRevision == hitBefore)
    {
        marks->interactionRevision = now.interaction;
        marks->hitRevision         = now.hit;
    }
    NoteAccessibilityRecordChange(control, AccessibilityRecordAspect::Geometry);
}

void NoteAccessibilityScrollMove(const Control& control, uint64_t interactionBefore, uint64_t hitBefore) noexcept
{
    const ControlHost* const host                 = ControlModelQueryAccess::Host(control);
    Detail::AccessibilityRecordMarks* const marks = host ? EmbeddedAccessibilityAccess::Marks(*host) : nullptr;
    if (! marks)
        return;
    // Accounted for as a geometry move is (NoteAccessibilityGeometryMove).
    const AccessibilityRevisions now = EmbeddedAccessibilityAccess::Revisions(*host);
    if (marks->interactionRevision == interactionBefore && marks->hitRevision == hitBefore)
    {
        marks->interactionRevision = now.interaction;
        marks->hitRevision         = now.hit;
    }
    // A scroll of a control that is no scroll scope (not a ScrollPanel) is published as a geometry change of that control.
    NoteAccessibilityRecordChange(control, AccessibilityRecordAspect::Scroll);
}

void NoteAccessibilityWholeChange(const ControlHost& host) noexcept
{
    RefreshWindowHostAccessibilitySnapshot(host.GetHwnd(), const_cast<ControlHost*>(&host), AccessibilityMutationKind::General);
}

void RefreshWindowHostAccessibilitySnapshot(HWND hwnd, ControlHost* host, AccessibilityMutationKind mutation) noexcept
{
    if (! host)
        return;
    ++Detail::Work().accessibility.mutations;
    const bool marked                             = mutation == AccessibilityMutationKind::Marked || mutation == AccessibilityMutationKind::MarkedFocus;
    Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*host);
    if (marks)
    {
        // A mutation that marked nothing can change anything: the next publication builds the whole window (W8.2).
        if (! marked)
            marks->wholeOwed = true;
        ++marks->epoch;
    }
    if (! hwnd)
        return; // EmbeddedHost::UpdateAccessibility publishes after coherent preparation.

    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(AcquireWindowHostAccessibilityTarget(hwnd));
    auto* target = retained.get();
    if (! target || target->ResolveHost() != host)
        return;
    ++target->dirtyRevision;
    // The already-posted flush will publish content changes, and was posted for a listener. Focus-capable mutations keep the
    // general path below.
    if ((mutation == AccessibilityMutationKind::ContentOnly || mutation == AccessibilityMutationKind::Marked) && target->flushPosted)
    {
        target->heardChanges = true;
        if (marks)
            marks->flushRequested = true;
        return;
    }
    bool interested = target->providerRequested.load(std::memory_order_acquire) || SystemClientsAreListening();
#if DXUI_ENABLE_DIAGNOSTICS
    // Tests override only this attachment's owner-thread mutation decision, never global UIA interest.
    const auto& interestOverride = g_accessibilityMutationInterestOverride;
    if (interestOverride.hwnd == hwnd && interestOverride.attachmentCookie == target->attachmentCookie && target->threadId == GetCurrentThreadId() &&
        interestOverride.interested.has_value())
        interested = interestOverride.interested.value();
#endif
    // Whether anyone could hear this change: a publication that only unheard changes led to becomes the event baseline
    // silently, since nobody is owed their events (PublishWindowHostAccessibilitySnapshot).
    if (interested)
        target->heardChanges = true;
    else
        target->unheardChanges = true;
    if (! interested)
    {
        // The window is dirty and nobody listens: further marks can wait for an interested mutation or a query.
        if (marks && mutation == AccessibilityMutationKind::Marked)
            marks->dormant = true;
        return;
    }
    const auto before = target->snapshot.load(std::memory_order_acquire);
    // Windows' first focus event calls GetFocus on a worker. Only actual focus transitions publish synchronously.
    Control* focused = host->GetFocusControl();
    ControlPath path{};
    if (focused && ! FindWindowHostControlPath(before.get(), host->GetRoot(), focused, path))
        focused = nullptr;
    bool focusChanged = focused != nullptr;
    if (before && before->alive)
    {
        const auto* old = before->focusedFragment ? FindControlNavigationRecord(*before, before->focusedFragment->path) : nullptr;
        focusChanged =
            focused ? (! old || ! SameControlLifetime(old->controlLifetime, GetControlLifetimeToken(*focused)) || old->controlHasFocus != focused->HasFocus())
                    : before->focusedFragment.has_value();
        if (focused && ! focusChanged)
        {
            if (const auto* tree = AccessibilityAs<Tree>(focused))
                focusChanged = before->focusedFragment->treeItemId != tree->GetFocusedItemId().value_or(0u);
            else if (const auto* grid = AccessibilityAs<Grid>(focused))
                focusChanged = before->focusedFragment->gridRowId != grid->GetFocusedRowId().value_or(0u);
            else if (const auto* tabs = AccessibilityAs<TabControl>(focused))
            {
                const auto items                     = ControlModelQueryAccess::Tabs(*tabs);
                const std::optional<size_t> selected = tabs->GetSelectedIndex();
                focusChanged                         = before->focusedFragment->gridRowId != (selected && *selected < items.size() ? items[*selected].id : 0u);
            }
        }
    }
    // A content mark never publishes on the stack of its change: the change may still be under way (a SetBounds before it
    // stores the bounds, a hit-test site before it moves its popup), and the publication would spend the mark on the old state.
    if (focusChanged && ! target->publishing && mutation != AccessibilityMutationKind::Marked)
    {
        FlushNativeAccessibilitySnapshot(*target);
        const auto current = target->snapshot.load(std::memory_order_acquire);
        if (target->ResolveHost() != host)
            return;
        if (current && target->publishedRevision == target->dirtyRevision)
        {
            const auto reporter          = EmbeddedAccessibilityAccess::ReporterOfFocusMove(*host, target->focusResolutions.load(std::memory_order_seq_cst));
            target->pendingFocusReporter = reporter;
            if (reporter == EmbeddedAccessibilityAccess::FocusMoveReporter::SystemUnanswered && (! before || ! SameFocusedElement(*before, *current)))
                EmbeddedAccessibilityAccess::CountFocusMoveLeftToSystem(*host);
        }
    }
    if (! target->flushPosted)
    {
        const auto message = WndMsg::AccessibilityFlush();
        if (message && PostMessageW(hwnd, message.value, static_cast<WPARAM>(target->attachmentCookie), 0) != FALSE)
            target->flushPosted = true;
        else
            OutputDebugStringW(L"DxUi: accessibility publication remains dirty after failed post.\n");
    }
    // Later marks ride on this flush (NoteAccessibilityRecordChange) while it still has a revision to publish: not after the
    // focus path above published synchronously, since that flush would then find nothing to publish and drop the marks.
    if (target->flushPosted && target->publishedRevision != target->dirtyRevision && target->ResolveHost() == host)
        if (Detail::AccessibilityRecordMarks* const current = EmbeddedAccessibilityAccess::Marks(*host))
            current->flushRequested = true;
}

void BeginWindowHostFocusGain(HWND hwnd, ControlHost* host) noexcept
{
    if (! hwnd || ! host)
        return;

    uint64_t focusResolutions = 0u;
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        const auto* target = FindRegisteredAccessibilityTarget(hwnd);
        // Read as the gain begins, before it publishes anything. UI Automation asks a window for its focus only for the
        // first focus event it answers, so a call counted here answered an earlier event and this gain will be answered
        // without asking, while a call this gain's event brings comes later and reads what the gain published.
        if (target && target->host.load(std::memory_order_acquire) == host)
            focusResolutions = target->focusResolutions.load(std::memory_order_seq_cst);
    }
    EmbeddedAccessibilityAccess::BeginFocusGain(*host, focusResolutions);
}

void EndWindowHostFocusGainTurn(HWND hwnd, ControlHost* host) noexcept
{
    if (! hwnd || ! host || ! EmbeddedAccessibilityAccess::FocusGainIsUnreported(*host) || ! InvokeNativeUia(UiaClientsAreListening))
        return;

    {
        constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
        wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(AcquireWindowHostAccessibilityTarget(hwnd));
        auto* target = retained.get();
        if (! target || target->ResolveHost() != host)
            return;
        FlushNativeAccessibilitySnapshot(*target);
        const auto snapshot = target->snapshot.load(std::memory_order_seq_cst);
        // UI Automation reports the root element itself when the root says it has the keyboard focus.
        if (! snapshot || ! snapshot->alive || ! snapshot->hasRetainedRoot || RootElementHasKeyboardFocus(*snapshot))
            return;
    }
    EmbeddedAccessibilityAccess::CountReactivationAnnouncement(*host);
    // Raised outside the publish lock, like the host's other focus changes: clients may call back into these providers.
    if (AnnounceWindowHostFocus(hwnd))
    {
        constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
        wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(AcquireWindowHostAccessibilityTarget(hwnd));
        if (retained && retained.get()->ResolveHost() == host)
            EmbeddedAccessibilityAccess::CountFocusAnnouncement(*host);
    }
}

void PublishEmptyWindowHostAccessibilitySnapshot(HWND hwnd, ControlHost* host) noexcept
{
    if (! hwnd)
    {
        return;
    }

    const std::scoped_lock lock(GetAccessibilityTargetMutex());
    auto* target = FindRegisteredAccessibilityTarget(hwnd);
    if (! target)
    {
        return;
    }

    const ControlHost* current = target->host.load(std::memory_order_acquire);
    if (host && current != host)
    {
        return;
    }

    if (auto live = target->snapshot.load(std::memory_order_acquire); live && live->alive)
        target->diffBaseline = std::move(live);
    PublishEmptyAccessibilitySnapshot(*target);
}
void DropRetainedAccessibilitySnapshot(ControlHost& host) noexcept
{
    ResetAccessibilityRecordMarks(host); // the next publication builds the tree again (W8.2)
    if (HWND const hwnd = host.GetHwnd())
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        auto* const target = FindRegisteredAccessibilityTarget(hwnd);
        if (! target || target->host.load(std::memory_order_acquire) != &host)
            return;
        // Nothing stands in for the dropped snapshot; the next provider query flushes the dirty publication from the tree.
        PublishEmptyAccessibilitySnapshot(*target);
        ++target->dirtyRevision;
        return;
    }
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    // UpdateAccessibility builds a snapshot again whenever none is published.
    if (target && target->threadId == GetCurrentThreadId())
        PublishAccessibilitySnapshot(*target, nullptr);
}

size_t CountRetainedAccessibilitySnapshotRecords(const ControlHost& host) noexcept
{
    std::shared_ptr<const AccessibilitySnapshot> snapshot;
    if (HWND const hwnd = host.GetHwnd())
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        if (auto* const target = FindRegisteredAccessibilityTarget(hwnd); target && target->host.load(std::memory_order_acquire) == &host)
            snapshot = target->snapshot.load(std::memory_order_acquire);
    }
    else if (auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(const_cast<ControlHost&>(host))))
        snapshot = target->snapshot.load(std::memory_order_acquire);
    return snapshot ? snapshot->controlNavigationRecords.size() + snapshot->pointHitRecords.size() : 0u;
}

uint64_t RetainedAccessibilitySnapshotBytes(const ControlHost& host) noexcept
{
    std::shared_ptr<const AccessibilitySnapshot> snapshot;
    if (HWND const hwnd = host.GetHwnd())
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        if (auto* const target = FindRegisteredAccessibilityTarget(hwnd); target && target->host.load(std::memory_order_acquire) == &host)
            snapshot = target->snapshot.load(std::memory_order_acquire);
    }
    else if (auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(const_cast<ControlHost&>(host))))
        snapshot = target->snapshot.load(std::memory_order_acquire);
    if (! snapshot)
        return 0u;
    return AccessibilitySnapshotHeapBytes(*snapshot);
}

LRESULT ReturnWindowHostAccessibilityProvider(HWND hwnd, WPARAM wp, LPARAM lp) noexcept
{
    WindowHostAccessibilityTarget* target = AcquireWindowHostAccessibilityTarget(hwnd);
    if (! target || target->ResolveHost() == nullptr)
    {
        if (target)
        {
            static_cast<void>(target->Release());
        }
        return 0;
    }

    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> rootProvider = AcquireCanonicalRootProvider(target);
    static_cast<void>(target->Release());
    // Out of memory leaves no root; the window then answers as a plain HWND until a later request succeeds.
    wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
    if (! rootProvider || FAILED(rootProvider.query_to(provider.put())) || ! provider)
        return 0;

    return InvokeNativeUia(UiaReturnRawElementProvider, hwnd, wp, lp, provider.get());
}

bool TryHandleWindowHostAccessibilityMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT& outResult) noexcept
{
    outResult = 0;
    if (WndMsg::AccessibilityFlush().Matches(msg))
    {
        constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
        bool queried                 = false;
        const auto takeFlush         = [&]() noexcept -> WindowHostAccessibilityTarget*
        {
            const std::scoped_lock lock(GetAccessibilityTargetMutex());
            auto* const current = FindRegisteredAccessibilityTarget(hwnd);
            if (! current || current->attachmentCookie != static_cast<uintptr_t>(wp))
                return nullptr;
            queried = current->queryFlushPosted.exchange(false, std::memory_order_relaxed);
            static_cast<void>(current->AddRef());
            return current;
        };
        wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(takeFlush());
        if (target)
        {
            target.get()->flushPosted = false;
            // No mark rides on a flush that is no longer posted (W8.2).
            ControlHost* const owner = target.get()->ResolveHost();
            // A client's query asked for this flush while a geometry-only publication waited: it publishes now (W8.2).
            if (owner)
                if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*owner))
                {
                    marks->flushRequested = false;
                    if (queried && marks->geometryDeferred)
                        marks->geometryDue = true;
                }
            // A geometry-only publication within the interval waits for the host's next frame (W8.2 coalescing).
            const uint64_t publishedBefore = target.get()->publishedRevision;
            if (owner && target.get()->threadId == GetCurrentThreadId() && DeferGeometryOnlyPublication(*target.get(), *owner))
                return true;
            DrainNativeAccessibilityPublication(*target.get());
            // A publication a client's query from another thread asked the owner for is counted like the other requests.
            if (queried && target.get()->publishedRevision != publishedBefore)
                ++Detail::Work().accessibility.queryPublications;
        }
        return true;
    }
    if (msg == WM_GETOBJECT)
    {
        // The object id is the low DWORD of lParam: on 64-bit Windows its sign extension depends on the sender.
        if (static_cast<DWORD>(lp) != static_cast<DWORD>(UiaRootObjectId))
        {
            return false;
        }

        const LRESULT providerResult = ReturnWindowHostAccessibilityProvider(hwnd, wp, lp);
        if (providerResult == 0)
        {
            return false;
        }

        outResult = providerResult;
        return true;
    }

    if (WndMsg::AccessibilityCreateProvider().Matches(msg))
    {
        auto payload = TakeMessagePayload<AccessibilityProviderCreationPayload>(hwnd, msg, lp);
        if (payload && payload->result)
            payload->result->provider.attach(CreateWindowHostAccessibilityProvider(hwnd));
        return true;
    }

    if (! WndMsg::AccessibilityUiThreadAction().Matches(msg))
    {
        return false;
    }

    auto payload = TakeMessagePayload<AccessibilityUiActionPayload>(hwnd, msg, lp);
    if (! payload || ! payload->dispatch)
    {
        return true;
    }

    std::shared_ptr<AccessibilityUiActionDispatch> dispatch = payload->dispatch;

#if DXUI_ENABLE_DIAGNOSTICS
    MaybeStallAccessibilityUiActionHandlerForTest();
#endif

    AccessibilityUiActionDispatch::State expected = AccessibilityUiActionDispatch::State::Pending;
    if (! dispatch->state.compare_exchange_strong(expected, AccessibilityUiActionDispatch::State::Taken, std::memory_order_acq_rel, std::memory_order_acquire))
    {
        return true;
    }

#if DXUI_ENABLE_DIAGNOSTICS
    MaybeStallTakenAccessibilityUiActionHandlerForTest();
    g_accessibilityUiActionExecutionCount.fetch_add(1u, std::memory_order_relaxed);
#endif

    auto& request = dispatch->request;

    if (request.semanticProvider)
    {
        request.result = request.kind == AccessibilityUiActionKind::Toggle     ? request.semanticProvider->Toggle()
                         : request.kind == AccessibilityUiActionKind::Invoke   ? request.semanticProvider->Invoke()
                         : request.kind == AccessibilityUiActionKind::Expand   ? request.semanticProvider->Expand()
                         : request.kind == AccessibilityUiActionKind::Collapse ? request.semanticProvider->Collapse()
                                                                               : static_cast<HRESULT>(UIA_E_NOTSUPPORTED);
        return true;
    }
    if (request.provider)
    {
        request.result = request.provider->RunUiThreadAction(request);
        return true;
    }
    if (request.textRangeProvider)
    {
        request.result = request.textRangeProvider->RunUiThreadAction(request);
        return true;
    }

    request.result = UIA_E_NOTSUPPORTED;
    return true;
}

namespace
{
void CALLBACK DeliverAccessibilityNotifications(PTP_CALLBACK_INSTANCE instance, void* context, PTP_WORK) noexcept
{
    auto* target                      = static_cast<WindowHostAccessibilityTarget*>(context);
    ControlHost* const diagnosticHost = target->host.load(std::memory_order_acquire);
    // Test-only epilogue seam: a module consumer can prove the DLL stays mapped
    // after all admission pins drain, through the actual callback return.
    const auto returning = wil::scope_exit([diagnosticHost]() noexcept { HoldAccessibilityPropertyDeliveryForTest(diagnosticHost, true); });
    const Failure::Scope outerFailureScope;
    // The target keeps admission open until entry, but its final release and
    // Scope teardown precede the callback epilogue. In a DLL the thread pool
    // must release the physical module pin only after returning to Windows.
    if (wil::GetModuleInstanceHandle() != GetModuleHandleW(nullptr))
    {
        wil::unique_hmodule module;
        if (! GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&DeliverAccessibilityNotifications), module.put()))
            Failure::FailContract(HRESULT_FROM_WIN32(GetLastError()));
        FreeLibraryWhenCallbackReturns(instance, module.release());
    }
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(target);
    static_cast<void>(CallbackMayRunLong(instance));
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const auto uninitialize   = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr_nothrow<IRawElementProviderSimple> root;
    std::shared_ptr<AccessibilityPropertyRegistration> structureRegistration;
    std::shared_ptr<const AccessibilitySnapshot> snapshot;
    std::vector<AccessibilityPendingProperty> properties;
    bool invalidateStructure = false;
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        target->structureNotificationPending = false;
        root                                 = std::move(target->structureNotificationProvider);
        snapshot                             = std::move(target->structureNotificationSnapshot);
        structureRegistration                = target->structureNotificationRegistration;
        properties                           = std::move(target->pendingProperties);
        invalidateStructure                  = std::exchange(target->structureInvalidationPending, false);
    }
    if (SUCCEEDED(initialized))
    {
        if (target->embedded && ! properties.empty())
            HoldAccessibilityPropertyDeliveryForTest(target->host.load(std::memory_order_acquire));
        if (structureRegistration && target->host.load(std::memory_order_acquire))
            static_cast<void>(structureRegistration->git->GetInterfaceFromGlobal(structureRegistration->cookie, IID_PPV_ARGS(root.put())));
        bool alive = false;
        {
            const auto current = target->snapshot.load(std::memory_order_acquire);
            alive              = current && current->alive;
        }
        // An embedded invalidation carries no historical property values. Its canonical root resolves the
        // current epoch on each provider call; a held client callback must not pin intermediate row graphs.
        if (invalidateStructure && root && (target->embedded || snapshot) && target->host.load(std::memory_order_acquire) && alive &&
            InvokeNativeUia(UiaClientsAreListening))
            static_cast<void>(InvokeNativeUia(UiaRaiseStructureChangedEvent, root.get(), StructureChangeType_ChildrenInvalidated, nullptr, 0));
        for (const auto& property : properties)
        {
            if (! target->host.load(std::memory_order_acquire))
                break;
            wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
            const HRESULT senderResult = property.registration->git->GetInterfaceFromGlobal(property.registration->cookie, IID_PPV_ARGS(provider.put()));
            if (SUCCEEDED(senderResult))
            {
                wil::unique_variant previous, current;
                const HRESULT oldResult = ResolveAccessibilityPropertyValue(property.previousInterface, previous);
                const HRESULT newResult = ResolveAccessibilityPropertyValue(property.currentInterface, current);
                if (FAILED(oldResult) || FAILED(newResult))
                {
                    Debug::Error(L"DxUi: embedded property notification value resolution failed ({:08X}, {:08X})", oldResult, newResult);
                    continue; // No raw-interface or synchronous fallback after failed marshalling.
                }
                // Shallow VARIANT values borrow this batch's scalar/BSTR storage for the synchronous call.
                const VARIANT previousValue =
                    property.previousInterface ? static_cast<const VARIANT&>(previous) : static_cast<const VARIANT&>(property.previous);
                const VARIANT currentValue = property.currentInterface ? static_cast<const VARIANT&>(current) : static_cast<const VARIANT&>(property.current);
                const HRESULT deliveryResult =
                    InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), property.propertyId, previousValue, currentValue);
                if (FAILED(deliveryResult))
                    Debug::Error(L"DxUi: embedded property notification delivery failed (property {}, {:08X})", property.propertyId, deliveryResult);
            }
            else
                Debug::Error(L"DxUi: embedded property notification sender resolution failed (property {}, {:08X})", property.propertyId, senderResult);
        }
    }
    else
    {
        Debug::Error(L"DxUi: structure notification COM initialization failed ({:08X})", initialized);
    }
    // Release proxies before their registrations, while the delivery apartment is initialized.
    root.reset();
    structureRegistration.reset();
    properties.clear();
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        if (target->pendingProperties.empty())
            target->pendingProperties.swap(properties); // Reuse the completed batch's capacity on the owner.
        if (target->structureNotificationPending)
        {
            // One successor at most, handed off after delivery. Each callback retains its own target; the
            // predecessor can release its reference even if the successor finishes immediately.
            static_cast<void>(target->AddRef());
            SubmitThreadpoolWork(target->structureNotificationWork.get());
        }
        else
        {
            target->structureNotificationScheduled = false;
        }
    }
}

void QueueStructureInvalidation(WindowHostAccessibilityTarget& target) noexcept
{
    const Failure::Scope failureScope;
    // Registration can reenter and disconnect. Keep the canonical root alive
    // across COM calls, then validate the attachment under the slot lock.
    std::shared_ptr<AccessibilityPropertyRegistration> registration;
    if (target.embedded)
    {
        {
            const std::scoped_lock lock(target.structureNotificationMutex);
            registration = target.structureNotificationRegistration;
        }
        if (! registration)
        {
            const auto root = AcquireCanonicalRootProvider(&target);
            wil::com_ptr_nothrow<IRawElementProviderSimple> strongRoot;
            if (! root || FAILED(root.query_to(strongRoot.put())))
                return;
            registration   = std::make_shared<AccessibilityPropertyRegistration>();
            HRESULT result = CoCreateInstance(CLSID_StdGlobalInterfaceTable, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(registration->git.put()));
            if (SUCCEEDED(result))
                result = registration->git->RegisterInterfaceInGlobal(strongRoot.get(), __uuidof(IRawElementProviderSimple), &registration->cookie);
            if (FAILED(result))
            {
                Debug::Error(L"DxUi: embedded structure notification marshalling failed ({:08X})", result);
                return;
            }
        }
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> nativeRoot;
    if (! target.embedded)
    {
        const auto root = AcquireCanonicalRootProvider(&target);
        if (! root || FAILED(root.query_to(nativeRoot.put())))
            return;
    }
    const std::scoped_lock lock(target.structureNotificationMutex);
    const auto current = target.snapshot.load(std::memory_order_acquire);
    if (! target.host.load(std::memory_order_acquire) || ! current || ! current->alive || (target.embedded && target.rootLifetime.expired()))
        return;
    if (! target.structureNotificationWork)
    {
        target.structureNotificationWork.reset(CreateThreadpoolWork(DeliverAccessibilityNotifications, &target, nullptr));
        if (! target.structureNotificationWork)
        {
            Debug::Error(L"DxUi: embedded structure notification work creation failed ({:08X})", HRESULT_FROM_WIN32(GetLastError()));
            return;
        }
    }
    if (target.embedded && ! target.structureNotificationRegistration)
        target.structureNotificationRegistration = registration;
    if (! target.embedded)
        target.structureNotificationProvider = std::move(nativeRoot);
    target.structureNotificationSnapshot = target.embedded ? nullptr : current;
    target.structureInvalidationPending  = true;
    target.structureNotificationPending  = true;
    if (! target.structureNotificationScheduled)
    {
        target.structureNotificationScheduled = true;
        static_cast<void>(target.AddRef());
        if (SubmitsAccessibilityNotificationWork())
            SubmitThreadpoolWork(target.structureNotificationWork.get());
    }
}
void QueueEmbeddedPropertyChange(WindowHostAccessibilityTarget& target,
                                 const AccessibilityControlNavigationSnapshot& record,
                                 IRawElementProviderSimple* provider,
                                 PROPERTYID id,
                                 const VARIANT& previous,
                                 const VARIANT& current,
                                 std::optional<uint64_t> treeItemId,
                                 std::optional<AccessibilitySemanticPropertyIdentity> semanticKey,
                                 AccessibilityFragmentKind fragmentKind) noexcept
{
    const Failure::Scope failureScope;
    try
    {
        ControlHost* const owner = target.host.load(std::memory_order_acquire);
        // Every COM capture/registration may reenter the owner. A replacement at
        // the same path must never admit the predecessor's event after pruning.
        const auto connected = [&]() noexcept
        {
            const auto snapshot = target.snapshot.load(std::memory_order_acquire);
            if (! owner || target.host.load(std::memory_order_acquire) != owner || ! snapshot || ! snapshot->alive || target.rootLifetime.expired() ||
                record.controlLifetime.expired())
                return false;
            const auto* live = FindControlNavigationRecord(*snapshot, record.path);
            return live && live->controlIdentity == record.controlIdentity && ! live->controlLifetime.expired() &&
                   (! semanticKey || (live->HasCurrentRichSemantic() && live->RichSemantic()->Identity() == semanticKey->publication &&
                                      live->RichSemantic()->Syntax()->Revision() == semanticKey->sourceRevision)) &&
                   (! treeItemId || (live->isTree && FindSnapshotTreeItemRecord(*live, treeItemId.value())));
        };
        if (! connected())
            return;
        AccessibilityPendingProperty property;
        property.path            = record.path;
        property.controlIdentity = record.controlIdentity;
        property.fragmentKind    = fragmentKind;
        property.treeItemId      = treeItemId;
        property.semanticKey     = semanticKey;
        property.propertyId      = id;
        if (FAILED(CaptureAccessibilityPropertyValue(previous, property.previous, property.previousInterface)))
        {
            Debug::Error(L"DxUi: embedded property notification value capture failed");
            return;
        }
        NotifyAccessibilityPropertyRegistrationForTest(owner, 1u);
        if (! connected())
            return;
        if (FAILED(CaptureAccessibilityPropertyValue(current, property.current, property.currentInterface)))
        {
            Debug::Error(L"DxUi: embedded property notification value capture failed");
            return;
        }
        NotifyAccessibilityPropertyRegistrationForTest(owner, 2u);
        {
            const std::scoped_lock lock(target.structureNotificationMutex);
            if (! connected())
                return;
            for (auto& pending : target.pendingProperties)
            {
                if (pending.controlIdentity == property.controlIdentity && pending.fragmentKind == property.fragmentKind &&
                    pending.treeItemId == property.treeItemId && pending.semanticKey == property.semanticKey && pending.propertyId == id &&
                    AreControlPathsEqual(pending.path, property.path))
                {
                    // Preserve the oldest undelivered value and replace only the latest. The retired value
                    // and GIT registration move into the local property, released after this lock unwinds.
                    std::swap(pending.current, property.current);
                    pending.currentInterface.swap(property.currentInterface);
                    return;
                }
            }
        }
        auto registration = std::make_shared<AccessibilityPropertyRegistration>();
        HRESULT result    = CoCreateInstance(CLSID_StdGlobalInterfaceTable, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(registration->git.put()));
        if (SUCCEEDED(result))
            result = registration->git->RegisterInterfaceInGlobal(provider, __uuidof(IRawElementProviderSimple), &registration->cookie);
        if (FAILED(result))
        {
            Debug::Error(L"DxUi: embedded property notification marshalling failed ({:08X})", result);
            return;
        }
        property.registration = std::move(registration);
        NotifyAccessibilityPropertyRegistrationForTest(owner, 3u);
        bool overflow{};
        {
            const std::scoped_lock lock(target.structureNotificationMutex);
            if (! connected())
                return;
            // Registration can reenter the owner. Recheck the key after it returns so a newer publication cannot
            // leave duplicate pending entries. The discarded COM registration is released after the lock.
            for (auto& pending : target.pendingProperties)
                if (pending.controlIdentity == property.controlIdentity && pending.fragmentKind == property.fragmentKind &&
                    pending.treeItemId == property.treeItemId && pending.semanticKey == property.semanticKey && pending.propertyId == id &&
                    AreControlPathsEqual(pending.path, property.path))
                {
                    // The reentrant entry is newer and owns the latest value; retain this publication's older baseline.
                    std::swap(pending.previous, property.previous);
                    pending.previousInterface.swap(property.previousInterface);
                    return;
                }
            if (treeItemId)
            {
                size_t queued{};
                for (const auto& pending : target.pendingProperties)
                    if (pending.treeItemId && pending.controlIdentity == property.controlIdentity && pending.propertyId == id &&
                        AreControlPathsEqual(pending.path, property.path))
                        ++queued;
                overflow = queued >= 20u;
            }
            else if (semanticKey)
            {
                size_t queued{};
                for (const auto& pending : target.pendingProperties)
                    if (pending.semanticKey && pending.controlIdentity == property.controlIdentity && pending.propertyId == id &&
                        AreControlPathsEqual(pending.path, property.path))
                        ++queued;
                overflow = queued >= 20u;
            }
            if (! overflow)
            {
                if (! target.structureNotificationWork)
                {
                    target.structureNotificationWork.reset(CreateThreadpoolWork(DeliverAccessibilityNotifications, &target, nullptr));
                    if (! target.structureNotificationWork)
                    {
                        Debug::Error(L"DxUi: embedded property notification work creation failed ({:08X})", HRESULT_FROM_WIN32(GetLastError()));
                        return;
                    }
                }
                target.pendingProperties.push_back(std::move(property));
                target.structureNotificationPending = true;
                if (! target.structureNotificationScheduled)
                {
                    target.structureNotificationScheduled = true;
                    static_cast<void>(target.AddRef());
                    if (SubmitsAccessibilityNotificationWork())
                        SubmitThreadpoolWork(target.structureNotificationWork.get());
                }
            }
        }
        if (overflow)
            QueueStructureInvalidation(target);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void ErasePendingRichSemanticState(WindowHostAccessibilityTarget& target, size_t index) noexcept
{
    for (size_t next = index + 1u; next < target.pendingSemanticStateCount; ++next)
        target.pendingSemanticStates[next - 1u] = std::move(target.pendingSemanticStates[next]);
    target.pendingSemanticStates[--target.pendingSemanticStateCount] = {};
}

[[nodiscard]] std::optional<uint64_t> BeginRichSemanticStateChange(WindowHostAccessibilityTarget& target,
                                                                   const AccessibilityControlNavigationSnapshot& record,
                                                                   size_t element,
                                                                   uint64_t sourceRevision,
                                                                   PROPERTYID property,
                                                                   LONG previous,
                                                                   LONG current) noexcept
{
    // Called on the UI owner after normal provider admission, before mutation and before any new callback.
    // Reserve first: a successful action must not lose its notification because a bounded queue filled.
    if (previous == current)
        return 0u;
    for (size_t index = 0u; index < target.pendingSemanticStateCount;)
        if (target.pendingSemanticStates[index].lifetime.expired())
            ErasePendingRichSemanticState(target, index);
        else
            ++index;
    if (target.pendingSemanticStateCount == target.pendingSemanticStates.size())
        return std::nullopt;
    const auto& semantic = record.RichSemantic()->Elements()[element];
    auto& hint           = target.pendingSemanticStates[target.pendingSemanticStateCount++];
    hint.lifetime        = record.controlLifetime;
    hint.identity        = record.controlIdentity;
    hint.serial          = ++target.pendingSemanticStateSerial;
    if (! hint.serial)
        hint.serial = ++target.pendingSemanticStateSerial;
    hint.sourceRevision  = sourceRevision;
    hint.blockIdentity   = semantic.blockIdentity;
    hint.bindingRevision = record.Text().controlRichText->bindingRevision;
    hint.source          = semantic.source;
    hint.role            = semantic.role;
    hint.property        = property;
    hint.previous        = previous;
    hint.current         = current;
    hint.committed       = false;
    return hint.serial;
}

void FlushRichSemanticStateChanges(WindowHostAccessibilityTarget& target) noexcept
{
    const Failure::Scope failureScope;
    if (! target.pendingSemanticStateCount)
        return;
    const auto snapshot      = target.snapshot.load(std::memory_order_acquire);
    ControlHost* const owner = target.host.load(std::memory_order_acquire);
    if (! owner || ! snapshot || ! snapshot->alive || ! InvokeNativeUia(UiaClientsAreListening))
    {
        while (target.pendingSemanticStateCount)
            ErasePendingRichSemanticState(target, target.pendingSemanticStateCount - 1u);
        return;
    }
    const auto connected = [&]() noexcept
    {
        return target.host.load(std::memory_order_acquire) == owner && target.snapshot.load(std::memory_order_acquire) == snapshot &&
               (target.embedded ? ! target.rootLifetime.expired() : target.publishedRevision == target.dirtyRevision);
    };
    for (size_t index = 0u; index < target.pendingSemanticStateCount && connected();)
    {
        const auto hint = target.pendingSemanticStates[index];
        if (! hint.committed)
        {
            ++index;
            continue;
        }
        const auto record = std::ranges::find_if(snapshot->controlNavigationRecords, [&](const auto& item) noexcept {
            return item.controlIdentity == hint.identity && SameControlLifetime(item.controlLifetime, hint.lifetime);
        });
        if (record == snapshot->controlNavigationRecords.end() || hint.lifetime.expired() || ! record->controlVisible)
        {
            ErasePendingRichSemanticState(target, index);
            continue;
        }
        if (! record->HasCurrentRichSemantic() || record->RichSemantic()->Syntax()->Revision() < hint.sourceRevision)
        {
            ++index; // Bounded preparation has not published the admitted revision yet.
            continue;
        }
        ErasePendingRichSemanticState(target, index); // Consume before any UIA callback can reenter.
        const auto& document = record->RichSemantic();
        if (document->Syntax()->Revision() != hint.sourceRevision || record->Text().controlRichText->bindingRevision != hint.bindingRevision)
            continue; // A later source edit supersedes the action; never match an unrelated spelling.
        const auto elements = document->Elements();
        const auto found    = std::ranges::find_if(elements,
                                                   [&](const auto& item) noexcept
        {
            return item.role == hint.role && item.source == hint.source &&
                   (hint.role != RichText::SemanticRole::Disclosure || (hint.blockIdentity && item.blockIdentity == hint.blockIdentity));
        });
        if (found == elements.end())
            continue;
        const auto element = static_cast<size_t>(found - elements.begin());
        const LONG state =
            hint.role == RichText::SemanticRole::Task
                ? static_cast<LONG>(found->task == RichText::MarkdownTask::Checked ? ToggleState_On : ToggleState_Off)
                : static_cast<LONG>((hint.role == RichText::SemanticRole::Disclosure ? found->disclosureExpanded : document->IsSourceEditingElement(element))
                                        ? ExpandCollapseState_Expanded
                                        : ExpandCollapseState_Collapsed);
        if (state != hint.current)
            continue;
        // The acted peer has retired. Raise from the exact current successor, with no old graph in the queue.
        const auto provider = RichSemanticElementProvider::Create(&target, target.hwnd, *record, element);
        if (! provider || ! connected())
            continue;
        const auto previous = VariantFromInt(hint.previous), current = VariantFromInt(hint.current);
        if (target.embedded)
            QueueEmbeddedPropertyChange(target,
                                        *record,
                                        provider.get(),
                                        hint.property,
                                        previous,
                                        current,
                                        std::nullopt,
                                        AccessibilitySemanticPropertyIdentity{hint.sourceRevision, document->Identity(), hint.source, hint.role});
        else
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), hint.property, previous, current));
        NotifyPropertyEventRaisedForTest(hint.property);
    }
}

void CompleteRichSemanticStateChange(WindowHostAccessibilityTarget& target, uint64_t serial, bool applied) noexcept
{
    if (! serial)
        return;
    for (size_t index = 0u; index < target.pendingSemanticStateCount; ++index)
        if (target.pendingSemanticStates[index].serial == serial)
        {
            if (! applied)
                ErasePendingRichSemanticState(target, index);
            else
                target.pendingSemanticStates[index].committed = true;
            break;
        }
    FlushRichSemanticStateChanges(target);
}

void PruneEmbeddedPropertyChanges(WindowHostAccessibilityTarget& target, const AccessibilitySnapshot& current)
{
    // Move retired registrations out under the lock and release them after it: COM release can reenter.
    std::vector<AccessibilityPendingProperty> retired;
    {
        const std::scoped_lock lock(target.structureNotificationMutex);
        for (size_t index = target.pendingProperties.size(); index > 0; --index)
        {
            const auto& pending = target.pendingProperties[index - 1u];
            const auto* record  = FindControlNavigationRecord(current, pending.path);
            if (! record || record->controlIdentity != pending.controlIdentity ||
                (pending.semanticKey && (! record->HasCurrentRichSemantic() || record->RichSemantic()->Identity() != pending.semanticKey->publication ||
                                         record->RichSemantic()->Syntax()->Revision() != pending.semanticKey->sourceRevision)) ||
                (pending.treeItemId && (! record->isTree || ! FindSnapshotTreeItemRecord(*record, pending.treeItemId.value()))))
            {
                retired.push_back(std::move(target.pendingProperties[index - 1u]));
                target.pendingProperties.erase(target.pendingProperties.begin() + static_cast<ptrdiff_t>(index - 1u));
            }
        }
    }
}

// The composition string a record publishes while its control composes.
[[nodiscard]] std::optional<std::wstring_view> CompositionText(const AccessibilityControlNavigationSnapshot& record) noexcept
{
    if (! record.Text().controlTextCompositionStart || ! record.Text().controlTextCompositionEnd)
        return std::nullopt;
    const std::wstring_view text = record.Text().controlAccessibleText;
    const size_t start           = (std::min)(record.Text().controlTextCompositionStart.value(), text.size());
    const size_t end             = std::clamp(record.Text().controlTextCompositionEnd.value(), start, text.size());
    return text.substr(start, end - start);
}

// What a composition committed: the text that stands where the composition stood, the commit leaving the rest unchanged.
[[nodiscard]] std::wstring_view CommittedCompositionText(const AccessibilityControlNavigationSnapshot& composing,
                                                         const AccessibilityControlNavigationSnapshot& committed) noexcept
{
    const std::wstring_view before = composing.Text().controlAccessibleText;
    const std::wstring_view after  = committed.Text().controlAccessibleText;
    const size_t start             = (std::min)(composing.Text().controlTextCompositionStart.value_or(0u), before.size());
    const size_t end               = std::clamp(composing.Text().controlTextCompositionEnd.value_or(start), start, before.size());
    const size_t outside           = before.size() - (end - start);
    if (after.size() < outside || start > after.size())
        return {};
    return after.substr(start, after.size() - outside);
}

// `selections` is the selection diff of the publish. The caller makes it, where running out of memory is reported,
// because this function raises events and never throws.
void RaiseAccessibilitySnapshotChanges(WindowHostAccessibilityTarget& target,
                                       const std::shared_ptr<const AccessibilitySnapshot>& previous,
                                       const WindowHostSnapshotChanges& changes) noexcept
{
    const auto current = target.snapshot.load(std::memory_order_acquire);
    if (! previous || ! current || ! InvokeNativeUia(UiaClientsAreListening))
        return;
    // Keep target/provider alive through UIA callbacks; disconnect during a callback stops later notifications.
    static_cast<void>(target.AddRef());
    const auto release = wil::scope_exit([&] { static_cast<void>(target.Release()); });
    wil::com_ptr_nothrow<IRawElementProviderSimple> root;
    if (! target.embedded)
    {
        if (const auto fragmentRoot = AcquireCanonicalRootProvider(&target))
            static_cast<void>(fragmentRoot.query_to(root.put()));
    }
    else
    {
        const std::scoped_lock cacheLock(target.providerMutex);
        root = target.rootProvider;
    }
    if (! root)
        return;
    ControlHost* const notificationHost = target.ResolveHost();
    if (! notificationHost)
        return;
    const uint64_t interactionRevision = notificationHost->GetInteractionRevision();
    if (target.embedded)
    {
        for (size_t index = 0u; index < target.pendingTreeExpansionCount;)
        {
            const auto hint     = target.pendingTreeExpansions[index];
            const bool retained = std::ranges::any_of(current->controlNavigationRecords, [&](const AccessibilityControlNavigationSnapshot& record) {
                return record.controlIdentity == hint.identity && record.Tree().treeBindingRevision == hint.binding && record.isTree &&
                       record.Tree().preparedTreeRows;
            });
            if (! retained)
                target.pendingTreeExpansions[index] = target.pendingTreeExpansions[--target.pendingTreeExpansionCount];
            else
                ++index;
        }
        try
        {
            PruneEmbeddedPropertyChanges(target, *current);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    const auto connected = [&]
    {
        return target.host.load(std::memory_order_acquire) == notificationHost && target.snapshot.load(std::memory_order_acquire) == current &&
               (target.embedded ? ! target.rootLifetime.expired() && notificationHost->GetInteractionRevision() == interactionRevision
                                : target.publishedRevision == target.dirtyRevision);
    };
    bool structureChanged = previous->controlNavigationRecords.size() != current->controlNavigationRecords.size();
    FlushRichSemanticStateChanges(target);
    if (! connected())
        return;
    // Generations that share their structure are compared by record (W8.2): a record both hold raises nothing, exactly as the
    // equal record a whole build would make, and the others are compared in the same order as before.
    const bool sharedStructure     = SharesAccessibilityStructure(*previous, *current);
    const auto resolveFragmentRect = [](const AccessibilitySnapshot& snapshot, const AccessibilityPointHitSnapshot* hit) noexcept -> std::optional<UiaRect>
    {
        if (! hit)
            return std::nullopt;
        const std::optional<D2D1_RECT_F> boundsDip = ResolveAccessibilityHitRect(snapshot, *hit);
        if (! boundsDip)
            return std::nullopt;
        if (snapshot.embedded)
        {
            const UiaRect rect = EmbeddedScreenBounds(snapshot, *boundsDip);
            return (rect.width > 0.0 && rect.height > 0.0) ? std::optional<UiaRect>(rect) : std::nullopt;
        }
        if (! snapshot.hasRetainedRoot || ! snapshot.hwnd || snapshot.pixelsToDipScale <= 0.0f)
            return std::nullopt;
        const float dipToPixelsScale = 1.0f / snapshot.pixelsToDipScale;
        POINT topLeft{static_cast<LONG>(std::lround(boundsDip->left * dipToPixelsScale)), static_cast<LONG>(std::lround(boundsDip->top * dipToPixelsScale))};
        POINT bottomRight{static_cast<LONG>(std::lround(boundsDip->right * dipToPixelsScale)),
                          static_cast<LONG>(std::lround(boundsDip->bottom * dipToPixelsScale))};
        if (ClientToScreen(snapshot.hwnd, &topLeft) == FALSE || ClientToScreen(snapshot.hwnd, &bottomRight) == FALSE)
            return std::nullopt;
        const UiaRect rect{static_cast<double>(topLeft.x),
                           static_cast<double>(topLeft.y),
                           static_cast<double>(bottomRight.x - topLeft.x),
                           static_cast<double>(bottomRight.y - topLeft.y)};
        return (rect.width > 0.0 && rect.height > 0.0) ? std::optional<UiaRect>(rect) : std::nullopt;
    };
    const auto sameUiaRect = [](const std::optional<UiaRect>& a, const std::optional<UiaRect>& b) noexcept
    {
        if (a.has_value() != b.has_value())
            return false;
        if (! a)
            return true;
        return a->left == b->left && a->top == b->top && a->width == b->width && a->height == b->height;
    };
    const auto makeBoundingRectVariant = [](const std::optional<UiaRect>& rect, wil::unique_variant& out) noexcept
    {
        SAFEARRAY* const array = SafeArrayCreateVector(VT_R8, 0, 4);
        if (! array)
            return false;
        double* data = nullptr;
        if (FAILED(SafeArrayAccessData(array, reinterpret_cast<void**>(&data))) || ! data)
        {
            static_cast<void>(SafeArrayDestroy(array));
            return false;
        }
        data[0] = rect ? rect->left : 0.0;
        data[1] = rect ? rect->top : 0.0;
        data[2] = rect ? rect->width : 0.0;
        data[3] = rect ? rect->height : 0.0;
        static_cast<void>(SafeArrayUnaccessData(array));
        out.vt     = VT_ARRAY | VT_R8;
        out.parray = array;
        return true;
    };
    const auto emitGeometryDiffForFragment = [&](const AccessibilityControlNavigationSnapshot& before,
                                                 const AccessibilityControlNavigationSnapshot& record,
                                                 AccessibilityFragmentKind kind,
                                                 const AccessibilityPointHitSnapshot* prevHit,
                                                 const AccessibilityPointHitSnapshot* currHit,
                                                 bool allowScopedBounds)
    {
        const bool scoped = (prevHit && prevHit->scope > 0u) || (currHit && currHit->scope > 0u);
        if (kind == AccessibilityFragmentKind::Control && (! allowScopedBounds || ! scoped))
            return;
        const bool prevPresent = kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton ? (before.controlVisible && before.hasPasswordRevealButton)
                                                                                                  : before.controlVisible;
        const bool currPresent = kind == AccessibilityFragmentKind::TextFieldPasswordRevealButton ? (record.controlVisible && record.hasPasswordRevealButton)
                                                                                                  : record.controlVisible;
        const std::optional<UiaRect> prevRect = prevPresent ? resolveFragmentRect(*previous, prevHit) : std::nullopt;
        const std::optional<UiaRect> currRect = currPresent ? resolveFragmentRect(*current, currHit) : std::nullopt;
        const bool prevOffscreen              = ! prevPresent || ! prevRect.has_value();
        const bool currOffscreen              = ! currPresent || ! currRect.has_value();
        const bool offscreenChanged           = prevOffscreen != currOffscreen;
        const bool boundsChanged              = ! sameUiaRect(prevRect, currRect);
        if (! offscreenChanged && ! boundsChanged)
            return;
        const auto fragmentProvider = CreateFragmentEventElement(target, record, kind);
        if (! fragmentProvider)
            return;
        const auto emit = [&](PROPERTYID id, const VARIANT& oldValue, const VARIANT& newValue)
        {
            if (connected() && ! record.controlLifetime.expired())
            {
                if (target.embedded)
                    QueueEmbeddedPropertyChange(target, record, fragmentProvider.get(), id, oldValue, newValue, std::nullopt, std::nullopt, kind);
                else
                    static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, fragmentProvider.get(), id, oldValue, newValue));
                NotifyPropertyEventRaisedForTest(id);
                RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Property, id, &record.path, record.controlIdentity, &oldValue, &newValue);
            }
        };
        if (offscreenChanged)
            emit(UIA_IsOffscreenPropertyId, VariantFromBool(prevOffscreen), VariantFromBool(currOffscreen));
        if (boundsChanged)
        {
            wil::unique_variant oldBounds, newBounds;
            if (makeBoundingRectVariant(prevRect, oldBounds) && makeBoundingRectVariant(currRect, newBounds))
                emit(UIA_BoundingRectanglePropertyId, *oldBounds.addressof(), *newBounds.addressof());
        }
    };
    const auto sameScrollScope = [](const AccessibilityScrollScope& a, const AccessibilityScrollScope& b) noexcept
    {
        if (a.parent != b.parent || a.shown != b.shown || a.overlay != b.overlay || a.effects != b.effects || ! AreControlPathsEqual(a.path, b.path))
            return false;
        if (! SameAccessibilityTransform(a.context.transformDip, b.context.transformDip))
            return false;
        if (a.context.clipRectDip.has_value() != b.context.clipRectDip.has_value())
            return false;
        if (a.context.clipRectDip && ! SameAccessibilityRect(*a.context.clipRectDip, *b.context.clipRectDip))
            return false;
        return true;
    };
    bool anyScopeChanged = false;
    std::vector<uint8_t> changedScopes;
    if (current->scrollScopes.size() > 1u || previous->scrollScopes.size() > 1u)
    {
        changedScopes.assign(current->scrollScopes.size(), 0u);
        for (size_t scopeIndex = 1u; scopeIndex < current->scrollScopes.size(); ++scopeIndex)
        {
            const AccessibilityScrollScope& scope = current->scrollScopes[scopeIndex];
            const bool parentChanged              = scope.parent < changedScopes.size() && changedScopes[scope.parent] != 0u;
            const bool selfChanged =
                ! sharedStructure || scopeIndex >= previous->scrollScopes.size() || ! sameScrollScope(previous->scrollScopes[scopeIndex], scope);
            if (parentChanged || selfChanged)
            {
                changedScopes[scopeIndex] = 1u;
                anyScopeChanged           = true;
            }
        }
    }
    for (size_t ordinal = 0u; ordinal < current->controlNavigationRecords.size(); ++ordinal)
    {
        if (SkipsSharedAccessibilityRecord(*previous, *current, sharedStructure, ordinal))
            continue;
        const auto& record = current->controlNavigationRecords[ordinal];
        if (! connected())
            return;
        if (record.controlLifetime.expired())
            continue;
        const auto* before = FindControlNavigationRecord(*previous, record.path);
        if (! before || before->controlIdentity != record.controlIdentity)
        {
            structureChanged = true;
            continue;
        }
        if ((before->Tree().preparedTreeRows || record.Tree().preparedTreeRows) && before->Tree().preparedTreeRows != record.Tree().preparedTreeRows)
        {
            structureChanged = true;
            if (record.isTree && before->isTree && before->Tree().preparedTreeRows && record.Tree().preparedTreeRows &&
                ! RaisePreparedTreeExpansionChanges(target, *before, record, connected))
                return;
        }
        // A tab added, closed, hidden, moved or renamed: the tab control's children changed for clients that hold them.
        if (record.isTabControl && before->isTabControl &&
            ! std::ranges::equal(
                before->Tabs().tabItems, record.Tabs().tabItems, [](const AccessibilityTabItemSnapshotRecord& a, const AccessibilityTabItemSnapshotRecord& b) {
            return a.tabId == b.tabId && a.title == b.title;
        }))
            structureChanged = true;
        if (record.isTree && before->isTree && ! record.Tree().preparedTreeRows && ! before->Tree().preparedTreeRows)
        {
            // An expansion or a collapse shows or hides rows: the tree's children changed for clients that hold them,
            // and each item that expanded or collapsed says so from its own element.
            if (! std::ranges::equal(before->Tree().treeItems,
                                     record.Tree().treeItems,
                                     {},
                                     &AccessibilityTreeItemSnapshotRecord::itemId,
                                     &AccessibilityTreeItemSnapshotRecord::itemId))
                structureChanged = true;
            if (! RaiseTreeExpansionChanges(target, *before, record, connected))
                return;
            if (! RaiseTreeItemStatusChanges(target, *before, record, structureChanged, connected))
                return;
        }
        if (record.isGrid && before->isGrid && ! RaiseGridFocusedRowArrival(target, *current, *before, record, connected))
            return;
        if (before->RichSemantic() != record.RichSemantic() || before->RichSemanticRevision() != record.RichSemanticRevision())
            structureChanged = true;
        const AccessibilityPointHitSnapshot* const prevControlHit =
            FindSnapshotPointHitRecord(*previous, AccessibilityFragmentKind::Control, before->path, 0u, 0u, 0u);
        const AccessibilityPointHitSnapshot* const currControlHit =
            FindSnapshotPointHitRecord(*current, AccessibilityFragmentKind::Control, record.path, 0u, 0u, 0u);
        emitGeometryDiffForFragment(*before, record, AccessibilityFragmentKind::Control, prevControlHit, currControlHit, true);
        if (! connected())
            return;
        if (before->hasPasswordRevealButton || record.hasPasswordRevealButton)
        {
            const AccessibilityPointHitSnapshot* const prevRevealHit =
                FindSnapshotPointHitRecord(*previous, AccessibilityFragmentKind::TextFieldPasswordRevealButton, before->path, 0u, 0u, 0u);
            const AccessibilityPointHitSnapshot* const currRevealHit =
                FindSnapshotPointHitRecord(*current, AccessibilityFragmentKind::TextFieldPasswordRevealButton, record.path, 0u, 0u, 0u);
            emitGeometryDiffForFragment(*before, record, AccessibilityFragmentKind::TextFieldPasswordRevealButton, prevRevealHit, currRevealHit, true);
            if (! connected())
                return;
        }
        const bool nameChanged      = before->controlAccessibleName != record.controlAccessibleName;
        const bool helpChanged      = before->controlAccessibleHelpText != record.controlAccessibleHelpText;
        const auto* beforeLabel     = FindSnapshotFormLabel(*previous, before->controlLabelIdentity);
        const auto* currentLabel    = FindSnapshotFormLabel(*current, record.controlLabelIdentity);
        const bool labelChanged     = (beforeLabel ? beforeLabel->controlIdentity : 0u) != (currentLabel ? currentLabel->controlIdentity : 0u);
        const bool formChanged      = before->controlAccessibleItemStatus != record.controlAccessibleItemStatus ||
                                      before->controlRequiredForForm != record.controlRequiredForForm ||
                                      before->controlDataValidForForm != record.controlDataValidForForm || labelChanged;
        const bool textChanged      = before->Text().controlAccessibleText != record.Text().controlAccessibleText;
        const bool valueChanged     = before->controlAccessibleValue != record.controlAccessibleValue;
        const bool selectionChanged = before->Text().controlTextSelectionStart != record.Text().controlTextSelectionStart ||
                                      before->Text().controlTextSelectionEnd != record.Text().controlTextSelectionEnd;
        // A conversion can replace the composition string in place, leaving its offsets unchanged.
        const bool compositionChanged = before->Text().controlTextCompositionStart != record.Text().controlTextCompositionStart ||
                                        before->Text().controlTextCompositionEnd != record.Text().controlTextCompositionEnd ||
                                        CompositionText(*before) != CompositionText(record);
        const auto rangeProperties    = GetRangePropertyChanges(*before, record);
        const bool rangeChanged = record.controlSupportsRangeValue && std::ranges::any_of(rangeProperties, [](const RangePropertyChange& property) noexcept {
            return property.previous != property.current;
        });
        if (! nameChanged && ! helpChanged && ! formChanged && ! textChanged && ! valueChanged && ! selectionChanged && ! compositionChanged &&
            before->controlEnabled == record.controlEnabled && before->controlToggleState == record.controlToggleState &&
            before->controlSelectionItemSelected == record.controlSelectionItemSelected &&
            before->controlDisclosureExpanded == record.controlDisclosureExpanded && ! rangeChanged && before->controlHasFocus == record.controlHasFocus)
            continue;
        const auto provider = CreateControlEventElement(target, record);
        if (! provider)
            return;
        const auto property = [&](PROPERTYID id, VARIANT oldValue, VARIANT newValue)
        {
            if (connected() && ! record.controlLifetime.expired())
            {
                if (target.embedded)
                    QueueEmbeddedPropertyChange(target, record, provider.get(), id, oldValue, newValue);
                else
                    static_cast<void>(InvokeNativeUia(UiaRaiseAutomationPropertyChangedEvent, provider.get(), id, oldValue, newValue));
                // Test retirement stays on the owner. Embedded delivery occurs later on the work item's MTA;
                // this hook denotes queue-time publication there, never a foreign-thread control callback.
                NotifyPropertyEventRaisedForTest(id);
                RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Property, id, &record.path, record.controlIdentity, &oldValue, &newValue);
            }
        };
        const auto stringProperty = [&](PROPERTYID id, std::wstring_view oldText, std::wstring_view newText)
        {
            wil::unique_bstr oldValue(SysAllocStringLen(oldText.data(), static_cast<UINT>(oldText.size())));
            wil::unique_bstr newValue(SysAllocStringLen(newText.data(), static_cast<UINT>(newText.size())));
            if ((! oldValue && ! oldText.empty()) || (! newValue && ! newText.empty()))
                return;
            VARIANT a{}, b{};
            a.vt = b.vt = VT_BSTR;
            a.bstrVal   = oldValue.get();
            b.bstrVal   = newValue.get();
            property(id, a, b);
        };
        if (nameChanged)
            stringProperty(UIA_NamePropertyId, before->controlAccessibleName, record.controlAccessibleName);
        if (helpChanged)
            stringProperty(UIA_HelpTextPropertyId, before->controlAccessibleHelpText, record.controlAccessibleHelpText);
        if (before->controlAccessibleItemStatus != record.controlAccessibleItemStatus)
            stringProperty(UIA_ItemStatusPropertyId, before->controlAccessibleItemStatus, record.controlAccessibleItemStatus);
        if (before->controlRequiredForForm != record.controlRequiredForForm)
            property(UIA_IsRequiredForFormPropertyId, VariantFromBool(before->controlRequiredForForm), VariantFromBool(record.controlRequiredForForm));
        if (before->controlDataValidForForm != record.controlDataValidForForm)
            property(UIA_IsDataValidForFormPropertyId, VariantFromBool(before->controlDataValidForForm), VariantFromBool(record.controlDataValidForForm));
        if (labelChanged)
        {
            const auto labelValue = [&](const AccessibilityControlNavigationSnapshot* label, wil::com_ptr_nothrow<IRawElementProviderSimple>& retained)
            {
                VARIANT value = {};
                if (label)
                {
                    retained = CreateControlEventElement(target, *label);
                    if (retained)
                    {
                        value.vt      = VT_UNKNOWN;
                        value.punkVal = retained.get();
                    }
                }
                return value;
            };
            wil::com_ptr_nothrow<IRawElementProviderSimple> oldLabel, newLabel;
            const auto oldValue = labelValue(beforeLabel, oldLabel);
            const auto newValue = labelValue(currentLabel, newLabel);
            // Native historical labels can legitimately be unavailable in the current tree. Embedded event
            // providers do not resolve history at creation; failure there, or for a current label, is not a clear.
            if ((currentLabel && ! newLabel) || (target.embedded && beforeLabel && ! oldLabel))
                Debug::Error(L"DxUi: relationship notification provider creation failed");
            else
                property(UIA_LabeledByPropertyId, oldValue, newValue);
        }
        if (valueChanged)
            stringProperty(UIA_ValueValuePropertyId, before->controlAccessibleValue, record.controlAccessibleValue);
        if (before->controlEnabled != record.controlEnabled)
            property(UIA_IsEnabledPropertyId, VariantFromBool(before->controlEnabled), VariantFromBool(record.controlEnabled));
        if (record.controlSupportsToggle && before->controlToggleState != record.controlToggleState)
            property(UIA_ToggleToggleStatePropertyId, VariantFromInt(before->controlToggleState), VariantFromInt(record.controlToggleState));
        if (record.controlSupportsSelectionItem && before->controlSupportsSelectionItem &&
            before->controlSelectionItemSelected != record.controlSelectionItemSelected)
        {
            // A radio button chosen says so, which tells a client that its group's previous choice left; the one that left
            // reports its own IsSelected change.
            property(UIA_SelectionItemIsSelectedPropertyId,
                     VariantFromBool(before->controlSelectionItemSelected),
                     VariantFromBool(record.controlSelectionItemSelected));
            if (record.controlSelectionItemSelected && connected() && ! record.controlLifetime.expired())
            {
                static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_SelectionItem_ElementSelectedEventId));
                RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Automation,
                                                UIA_SelectionItem_ElementSelectedEventId,
                                                &record.path,
                                                record.controlIdentity,
                                                nullptr,
                                                nullptr);
            }
        }
        if (record.controlDisclosureExpanded.has_value() && before->controlDisclosureExpanded.has_value() &&
            record.controlDisclosureExpanded != before->controlDisclosureExpanded)
            property(UIA_ExpandCollapseExpandCollapseStatePropertyId,
                     VariantFromInt(before->controlDisclosureExpanded.value() ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed),
                     VariantFromInt(record.controlDisclosureExpanded.value() ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed));
        if (rangeChanged)
            for (const RangePropertyChange& change : rangeProperties)
                if (change.previous != change.current)
                    property(change.id, VariantFromDouble(change.previous), VariantFromDouble(change.current));
        if (before->controlHasFocus != record.controlHasFocus)
        {
            property(UIA_HasKeyboardFocusPropertyId, VariantFromBool(before->controlHasFocus), VariantFromBool(record.controlHasFocus));
        }
        if (connected() && ! record.controlLifetime.expired() && record.controlSupportsText && textChanged)
        {
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_Text_TextChangedEventId));
            RecordAccessibilityEventForTest(
                AccessibilityRaisedEventKindForTest::Automation, UIA_Text_TextChangedEventId, &record.path, record.controlIdentity, nullptr, nullptr);
        }
        if (connected() && ! record.controlLifetime.expired() && record.controlSupportsText && selectionChanged)
        {
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_Text_TextSelectionChangedEventId));
            RecordAccessibilityEventForTest(
                AccessibilityRaisedEventKindForTest::Automation, UIA_Text_TextSelectionChangedEventId, &record.path, record.controlIdentity, nullptr, nullptr);
        }
        if (connected() && ! record.controlLifetime.expired() && record.controlSupportsText && compositionChanged)
        {
            // UiaRaiseTextEditTextChangedEvent: Composition carries the part of the composition string that changed,
            // CompositionFinalized the committed string (empty for a cancelled composition).
            TextEditChangeType change = TextEditChangeType_None;
            std::wstring_view changedText;
            if (const auto now = CompositionText(record))
            {
                const std::wstring_view was = CompositionText(*before).value_or(std::wstring_view{});
                size_t prefix               = 0u;
                while (prefix < now->size() && prefix < was.size() && (*now)[prefix] == was[prefix])
                    ++prefix;
                size_t suffix = 0u;
                while (suffix < now->size() - prefix && suffix < was.size() - prefix && (*now)[now->size() - 1u - suffix] == was[was.size() - 1u - suffix])
                    ++suffix;
                if (*now != was)
                {
                    change      = TextEditChangeType_Composition;
                    changedText = now->substr(prefix, now->size() - prefix - suffix);
                }
            }
            else if (CompositionText(*before))
            {
                change      = TextEditChangeType_CompositionFinalized;
                changedText = CommittedCompositionText(*before, record);
            }
            if (record.controlIsPassword)
                changedText = {};
            if (change != TextEditChangeType_None)
            {
                unique_safearray changed(SafeArrayCreateVector(VT_BSTR, 0, 1));
                wil::unique_bstr text(SysAllocStringLen(changedText.data(), static_cast<UINT>(changedText.size())));
                LONG index = 0;
                if (changed && text && SUCCEEDED(SafeArrayPutElement(changed.get(), &index, text.get())))
                {
                    static_cast<void>(InvokeNativeUia(UiaRaiseTextEditTextChangedEvent, provider.get(), change, changed.get()));
                    VARIANT changedValue{};
                    changedValue.vt      = VT_BSTR;
                    changedValue.bstrVal = text.get();
                    RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Automation,
                                                    UIA_TextEdit_TextChangedEventId,
                                                    &record.path,
                                                    record.controlIdentity,
                                                    nullptr,
                                                    &changedValue);
                }
            }
        }
    }
    if (anyScopeChanged && connected())
    {
        for (const AccessibilityPointHitSnapshot& hit : current->pointHitRecords)
        {
            if (! connected())
                return;
            if (hit.scope == 0u || (hit.kind != AccessibilityFragmentKind::Control && hit.kind != AccessibilityFragmentKind::TextFieldPasswordRevealButton))
                continue;
            if (hit.scope < changedScopes.size() && changedScopes[hit.scope] == 0u)
                continue;
            const std::optional<uint32_t> ordinal = FindControlRecordOrdinal(*current, hit.path);
            if (! ordinal)
                continue;
            const auto& record = current->controlNavigationRecords[ordinal.value()];
            if (record.controlLifetime.expired())
                continue;
            // Unshared records were already diffed in the navigation loop above.
            if (! sharedStructure || ! current->controlNavigationRecords.SameRecord(previous->controlNavigationRecords, ordinal.value()))
                continue;
            const auto* before = FindControlNavigationRecord(*previous, record.path);
            if (! before || before->controlIdentity != record.controlIdentity)
                continue;
            const AccessibilityPointHitSnapshot* const prevHit = FindSnapshotPointHitRecord(*previous, hit.kind, hit.path, 0u, 0u, 0u);
            emitGeometryDiffForFragment(*before, record, hit.kind, prevHit, &hit, true);
        }
    }
    if (connected() && structureChanged)
    {
        QueueStructureInvalidation(target);
        RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Structure, StructureChangeType_ChildrenInvalidated, nullptr, 0u, nullptr, nullptr);
    }
    if (target.embedded && connected() && changes.focusMoved && target.snapshot.load(std::memory_order_acquire) == current && current->focusedFragment)
    {
        const auto fragmentRoot = AcquireCanonicalRootProvider(&target);
        wil::com_ptr_nothrow<IRawElementProviderFragment> focused;
        wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
        if (fragmentRoot && SUCCEEDED(fragmentRoot->GetFocus(focused.put())) && focused && SUCCEEDED(focused.query_to(provider.put())) && connected())
        {
            static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_AutomationFocusChangedEventId));
            const AccessibilityFocusedFragmentSnapshot& fragment              = current->focusedFragment.value();
            const AccessibilityControlNavigationSnapshot* const focusedRecord = FindControlNavigationRecord(*current, fragment.path);
            RecordAccessibilityEventForTest(AccessibilityRaisedEventKindForTest::Focus,
                                            UIA_AutomationFocusChangedEventId,
                                            &fragment.path,
                                            focusedRecord ? focusedRecord->controlIdentity : 0u,
                                            nullptr,
                                            nullptr);
        }
    }
    if (connected())
        RaiseSelectionEvents(target, target.hwnd, changes.selections);
}

HRESULT FlushNativeAccessibilitySnapshot(WindowHostAccessibilityTarget& target) noexcept
{
    if (target.embedded || target.threadId != GetCurrentThreadId() || target.publishing || target.publishedRevision == target.dirtyRevision)
        return S_FALSE;
    target.publishing     = true;
    const bool outerBuild = std::exchange(g_buildingNativeAccessibilitySnapshot, true);
    const auto finish     = wil::scope_exit([&]
    {
        g_buildingNativeAccessibilitySnapshot = outerBuild;
        target.publishing                     = false;
    });
    try
    {
        // A caption callback can replace the root. Retry once; never publish its predecessor.
        for (size_t attempt = 0; attempt != 2u && target.publishedRevision != target.dirtyRevision; ++attempt)
            if (ControlHost* const host = target.ResolveHost())
            {
                const auto changes = PublishWindowHostAccessibilitySnapshot(target, *host);
                if (FAILED(changes.result))
                    return changes.result;
            }
            else
                break;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return target.publishedRevision == target.dirtyRevision ? S_OK : static_cast<HRESULT>(UIA_E_ELEMENTNOTAVAILABLE);
}

void DrainNativeAccessibilityPublication(WindowHostAccessibilityTarget& target) noexcept
{
    const Failure::Scope failureScope;
    auto previous = target.eventBaseline;
    FlushNativeAccessibilitySnapshot(target);
    if (! previous)
        previous = target.eventBaseline; // The first snapshot establishes the diff baseline; explicit queued text events still drain.
    const auto current      = target.snapshot.load(std::memory_order_acquire);
    ControlHost* const host = target.ResolveHost();
    if (! host || ! current || ! current->alive || ! previous || (current == previous && target.pendingTextEventCount == 0u))
        return;
    try
    {
        WindowHostSnapshotChanges changes{};
        changes.previous         = previous;
        changes.current          = current;
        changes.focusMoved       = ! SameFocusedElement(*previous, *current);
        changes.structureChanged = ! SameSemanticControls(*previous, *current);
        if (InvokeNativeUia(UiaClientsAreListening))
            changes.selections = CollectSelectionChanges(*previous, *current);
        // Fresh owner queries do not consume the event baseline.
        target.eventBaseline               = current;
        const auto capturedReporter        = std::exchange(target.pendingFocusReporter, std::nullopt);
        const auto pendingTextEvents       = target.pendingTextEvents;
        const size_t pendingTextEventCount = std::exchange(target.pendingTextEventCount, 0u);
        for (auto& pending : target.pendingTextEvents)
            pending = {};
        if (changes.focusMoved)
        {
            const auto reporter =
                capturedReporter.value_or(EmbeddedAccessibilityAccess::ReporterOfFocusMove(*host, target.focusResolutions.load(std::memory_order_seq_cst)));
            if (reporter == EmbeddedAccessibilityAccess::FocusMoveReporter::Host)
            {
                EmbeddedAccessibilityAccess::NoteFocusMoveAnnounced(*host);
                const bool announced = AnnounceWindowHostFocus(target.hwnd);
                if (announced && target.ResolveHost() == host)
                    EmbeddedAccessibilityAccess::CountFocusAnnouncement(*host);
            }
            else if (reporter == EmbeddedAccessibilityAccess::FocusMoveReporter::SystemUnanswered && ! capturedReporter)
                EmbeddedAccessibilityAccess::CountFocusMoveLeftToSystem(*host);
        }
        if (target.ResolveHost() == host && target.snapshot.load(std::memory_order_acquire) == current && target.publishedRevision == target.dirtyRevision)
            RaiseAccessibilitySnapshotChanges(target, previous, changes);
        for (size_t index = 0u; index < pendingTextEventCount; ++index)
        {
            if (target.ResolveHost() != host || target.snapshot.load(std::memory_order_acquire) != current || target.publishedRevision != target.dirtyRevision)
                break;
            const auto& pending = pendingTextEvents[index];
            const auto* record  = FindControlNavigationRecord(*current, pending.path);
            if (! record || ! record->controlVisible || pending.lifetime.expired() || ! SameControlLifetime(pending.lifetime, record->controlLifetime))
                continue;
            auto provider = CreateControlElement(&target, target.hwnd, pending.path);
            if (! provider)
                continue;
            if ((pending.kinds & (1u << static_cast<unsigned>(TextInputAutomationEventKind::ActiveTextPositionChanged))) != 0u)
            {
                static_cast<void>(target.AddRef());
                wil::com_ptr_nothrow<ITextRangeProvider> range;
                auto* raw = new (std::nothrow) AccessibilityTextRangeProvider(&target, target.hwnd, pending.path, pending.caret, pending.caret);
                if (raw)
                    range.attach(raw);
                else
                    static_cast<void>(target.Release());
                if (range)
                    static_cast<void>(InvokeNativeUia(UiaRaiseActiveTextPositionChangedEvent, provider.get(), range.get()));
            }
            if (target.ResolveHost() == host && target.snapshot.load(std::memory_order_acquire) == current &&
                target.publishedRevision == target.dirtyRevision &&
                (pending.kinds & (1u << static_cast<unsigned>(TextInputAutomationEventKind::TextEditConversionTargetChanged))) != 0u)
                static_cast<void>(InvokeNativeUia(UiaRaiseAutomationEvent, provider.get(), UIA_TextEdit_ConversionTargetChangedEventId));
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
} // namespace

HRESULT EmbeddedHost::AttachAccessibility(std::shared_ptr<EmbeddedAccessibilitySite> site,
                                          uint64_t runtimeId,
                                          const EmbeddedAccessibilityPlacement& placement) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! site || runtimeId == 0)
        return E_INVALIDARG;
    if (EmbeddedAccessibilityAccess::Target(_host))
        return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
    if (! InputIsCoherent(false) || ! _host.GetRoot())
        return S_FALSE;
    APTTYPE apartment{};
    APTTYPEQUALIFIER qualifier{};
    const HRESULT apartmentHr = CoGetApartmentType(&apartment, &qualifier);
    if (FAILED(apartmentHr))
        return apartmentHr;
    if (apartment != APTTYPE_STA && apartment != APTTYPE_MAINSTA)
        return RPC_E_WRONG_THREAD;
    auto* target = new (std::nothrow) WindowHostAccessibilityTarget(nullptr, &_host);
    if (! target)
        return E_OUTOFMEMORY;
    target->embedded = true;
    ResetAccessibilityRecordMarks(_host);
    target->embeddedOwner                      = this;
    target->runtimeId                          = runtimeId;
    target->rootLifetime                       = GetControlLifetimeToken(*_host.GetRoot());
    target->site                               = std::move(site);
    EmbeddedAccessibilityAccess::Target(_host) = target;
    // A model callback during the first update may disconnect this attachment and attach another, which then stays: only the
    // target this call registered is disconnected. The reference held here keeps its address from being reused meanwhile.
    static_cast<void>(target->AddRef());
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    const wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(target);
    ControlHost* const host = &_host;
    const HRESULT hr        = UpdateAccessibility(placement);
    if (hr != S_OK && target->host.load(std::memory_order_acquire) == host && EmbeddedAccessibilityAccess::Target(*host) == target)
        DisconnectAccessibility();
    return hr;
}
HRESULT EmbeddedHost::UpdateAccessibility(const EmbeddedAccessibilityPlacement& placement) noexcept
{
    const Failure::Scope outerFailureScope;
    auto* target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(_host));
    if (! target)
        return S_FALSE;
    if (target->threadId != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    if (target->publishing)
        return S_FALSE; // A provider or model callback cannot publish recursively on the same target.
    // A model callback during the publication may disconnect the attachment, whose release would free a target no provider
    // holds: the update keeps its own reference until it returns.
    static_cast<void>(target->AddRef());
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    const wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(target);
    ControlHost* const host  = &_host;
    const auto stillAttached = [target, host]() noexcept
    { return target->host.load(std::memory_order_acquire) == host && EmbeddedAccessibilityAccess::Target(*host) == target; };
    // A deferred geometry-only publication keeps the view's animation request due only while this update deferred it again
    // (W8.2): an update that published it, or that returns for any other reason (nobody listens or asked, input not coherent,
    // a failure, a detach from a callback), leaves no request due with nothing to publish. Its marks stay for the next one.
    bool deferredAgain       = false;
    auto endDeferral         = wil::scope_exit([host, &stillAttached, &deferredAgain]() noexcept
    {
        if (! deferredAgain && stillAttached())
            if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*host))
                marks->geometryDeferred = false;
    });
    const bool geometryWaits = AccessibilityGeometryWakeDueTickMs(*host).has_value();
    const auto& box          = placement.viewport;
    if (! std::isfinite(box.left) || ! std::isfinite(box.top) || ! std::isfinite(box.width) || ! std::isfinite(box.height) || box.width <= 0 ||
        box.height <= 0 || box.left < LONG_MIN || box.top < LONG_MIN || box.left + box.width > LONG_MAX || box.top + box.height > LONG_MAX)
        return E_INVALIDARG;
    if (! InputIsCoherent(false) || ! target->ResolveHost())
        return S_FALSE;
    if (std::abs(box.width - host->_widthPx) > 0.01 || std::abs(box.height - host->_heightPx) > 0.01)
        return E_INVALIDARG;
    const auto preparation = PreparationCount(); // Not GetStatistics(): it walks the whole tree.
    // The update retains the target if a client disconnects it while an event is delivered.
    const auto raise = [&stillAttached](WindowHostAccessibilityTarget& raised,
                                        const std::shared_ptr<const AccessibilitySnapshot>& previous,
                                        const WindowHostSnapshotChanges& changes) noexcept
    {
        const bool alreadyRaising = std::exchange(raised.embeddedRaising, true);
        RaiseAccessibilitySnapshotChanges(raised, previous, changes);
        raised.embeddedRaising = alreadyRaising;
        return stillAttached();
    };
    try
    {
        // A first request built a recorded update while a client listened and raised nothing on its provider call's stack:
        // the events it owes, from the event baseline to the snapshot it published, are raised here, before anything else.
        bool raisedOwed = false;
        ReleaseUnheardEmbeddedBaseline(*target); // Nobody listens any more: nothing is owed, and the baseline is the published generation.
        if (! stillAttached())
            return S_FALSE;
        if (std::exchange(target->embeddedRaisePending, false))
        {
            const auto published = target->snapshot.load(std::memory_order_acquire);
            const auto baseline  = target->eventBaseline;
            if (published && published->alive && baseline && baseline->alive && published != baseline)
            {
                WindowHostSnapshotChanges owed{};
                if (baseline->hasRetainedRoot && InvokeNativeUia(UiaClientsAreListening))
                {
                    owed.focusMoved = ! SameFocusedElement(*baseline, *published);
                    owed.selections = CollectSelectionChanges(*baseline, *published);
                }
                target->eventBaseline = published;
                raisedOwed            = true;
                if (! raise(*target, baseline, owed) || target->snapshot.load(std::memory_order_acquire) != published)
                {
                    endDeferral.release(); // A replacement or a nested publication owns its own geometry now.
                    return S_OK;
                }
            }
        }
        const auto& latest      = target->embeddedPublicationDeferred ? target->deferredPlacement : target->placement;
        const auto& previousBox = latest.viewport;
        if (target->snapshot.load(std::memory_order_acquire) && target->preparation == preparation && previousBox.left == box.left &&
            previousBox.top == box.top && previousBox.width == box.width && previousBox.height == box.height &&
            latest.hasKeyboardFocus == placement.hasKeyboardFocus && ! geometryWaits)
            return raisedOwed ? S_OK : S_FALSE;
        // Until a client requests a provider of this view, and while no client of the desktop listens, a changed update only
        // records its preparation and placement: no snapshot is built. The first update (attachment) builds, and so does an
        // update after a dropped snapshot, so a query never meets an empty tree.
        if (target->snapshot.load(std::memory_order_acquire) && ! target->embeddedRequested && ! SystemClientsAreListening())
        {
            target->deferredPlacement           = placement;
            target->preparation                 = preparation;
            target->embeddedPublicationDeferred = true;
            return S_OK;
        }
        // A geometry-only publication within the interval waits for a later update (W8.2 coalescing): the view's animation
        // request asks the application back on its next frame. The preparation stays unrecorded, so that update publishes.
        target->publishing        = true;
        auto finish               = wil::scope_exit([target]() noexcept { target->publishing = false; });
        const auto before         = target->snapshot.load(std::memory_order_acquire);
        const auto publishedPlace = target->placement; // The placement of the snapshot published now.
        const bool deferredBefore = target->embeddedPublicationDeferred;
        target->placement         = placement;
        const bool defer          = DeferGeometryOnlyPublication(*target, *host);
        if (! stillAttached())
            return S_FALSE;
        if (defer)
        {
            target->deferredPlacement           = placement;
            target->embeddedPublicationDeferred = true;
            target->placement                   = publishedPlace;
            deferredAgain                       = true;
            return S_OK;
        }
        target->embeddedPublicationDeferred = false;
        // The events raised here cover everything since the last update, including what a publication between the two
        // (an uncached GetItem row) already showed: it diffs against the event baseline, not the latest snapshot.
        const auto previous = target->eventBaseline ? target->eventBaseline : target->snapshot.load(std::memory_order_acquire);
        // The publish diffs the selections against `previous` while clients listen.
        const WindowHostSnapshotChanges changes = PublishWindowHostAccessibilitySnapshot(*target, *host);
        target->publishing                      = false;
        finish.release();
        // A model callback during the build disconnected this attachment (and may have attached another): neither is written.
        if (! stillAttached())
            return FAILED(changes.result) ? changes.result : S_FALSE;
        // Nothing published (a failure, or a build a model callback superseded): the snapshot that stays published keeps its
        // placement, the preparation stays unrecorded so the next update builds again, and no event is owed.
        if (FAILED(changes.result) || target->snapshot.load(std::memory_order_acquire) == before)
        {
            target->placement                   = publishedPlace;
            target->embeddedPublicationDeferred = deferredBefore;
            return FAILED(changes.result) ? changes.result : S_FALSE;
        }
        target->preparation = preparation;
        // Before raising: a client callback during the raise may disconnect and destroy the target.
        target->eventBaseline = target->snapshot.load(std::memory_order_acquire);
        endDeferral.release(); // Publication cleared its marks. Event callbacks can now publish or defer newer work.
        static_cast<void>(raise(*target, previous, changes));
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
HRESULT EmbeddedHost::GetAccessibilityProvider(IRawElementProviderFragmentRoot** result) noexcept
{
    const Failure::Scope outerFailureScope;
    if (! result)
        return E_POINTER;
    *result      = nullptr;
    auto* target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(_host));
    if (! target)
        return S_FALSE;
    if (target->threadId != GetCurrentThreadId())
        return RPC_E_WRONG_THREAD;
    // A pure check: handing out the root never cancels a gesture, and a paint-only change does not withhold it.
    if (! target->ResolveHost() || ! PreparedGeometryIsCurrent())
        return S_FALSE;
    auto root = AcquireCanonicalRootProvider(target);
    if (! root)
        return E_OUTOFMEMORY;
    *result = root.detach();
    return S_OK;
}
void EmbeddedHost::DisconnectAccessibility() noexcept
{
    auto* target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(_host));
    if (! target || target->threadId != GetCurrentThreadId())
        return;
    const Failure::Scope failureScope;
    EmbeddedAccessibilityAccess::Target(_host) = nullptr;
    ResetAccessibilityRecordMarks(_host); // W8.2: no mark outlives the attachment
    target->embeddedOwner = nullptr;
    target->host.store(nullptr, std::memory_order_release);
    target->snapshot.store(nullptr, std::memory_order_release);
    target->eventBaseline.reset();
    target->diffBaseline.reset();
    ResetAccessibilityTargetPendingPublication(*target);
    target->site.reset();
    std::shared_ptr<AccessibilityPropertyRegistration> structureRegistration;
    std::vector<AccessibilityPendingProperty> properties;
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        target->structureNotificationPending = false;
        target->structureInvalidationPending = false;
        properties                           = std::move(target->pendingProperties);
        target->structureNotificationSnapshot.reset();
        structureRegistration = std::move(target->structureNotificationRegistration);
    }
    structureRegistration.reset(); // In-flight delivery retains its own registration lease.
    wil::com_ptr_nothrow<IRawElementProviderSimple> provider;
    {
        const std::scoped_lock cacheLock(target->providerMutex);
        provider = std::move(target->rootProvider);
    }
    if (provider)
        static_cast<void>(InvokeNativeUia(UiaDisconnectProvider, provider.get()));
    static_cast<void>(target->Release());
}

IRawElementProviderFragmentRoot* CreateWindowHostAccessibilityProvider(HWND hwnd) noexcept
{
    if (! hwnd || IsWindow(hwnd) == FALSE)
    {
        return nullptr;
    }

    DWORD windowProcessId      = 0u;
    const DWORD windowThreadId = GetWindowThreadProcessId(hwnd, &windowProcessId);
    if (windowThreadId == 0u || windowProcessId != GetCurrentProcessId())
    {
        return nullptr;
    }
    if (windowThreadId != GetCurrentThreadId())
    {
        // Resolve on the owner with bounded transport. A late reply owns its result independently of the
        // caller's frame; registered-message parameters are tokens, never writable caller addresses.
        const WndMsg::RegisteredMessage createMessage = WndMsg::AccessibilityCreateProvider();
        if (! createMessage)
            return nullptr;
        try
        {
            auto result     = std::make_shared<AccessibilityProviderCreationResult>();
            auto payload    = std::make_unique<AccessibilityProviderCreationPayload>();
            payload->result = result;
            if (! SendMessagePayload(hwnd, createMessage.value, 0, std::move(payload), AccessibilityUiActionDispatchTimeoutMs()))
                return nullptr;
            return result->provider.detach();
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }

    WindowHostAccessibilityTarget* target = AcquireWindowHostAccessibilityTarget(hwnd);
    if (! target || target->ResolveHost() == nullptr)
    {
        if (target)
        {
            static_cast<void>(target->Release());
        }
        return nullptr;
    }

    auto provider = AcquireCanonicalRootProvider(target);
    static_cast<void>(target->Release());
    return provider.detach();
}

bool RaiseWindowHostAccessibilityNotification(HWND hwnd, std::wstring_view notification, std::wstring_view activityId) noexcept
{
    if (notification.empty())
    {
        return false;
    }

    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
    provider.attach(CreateWindowHostAccessibilityProvider(hwnd));
    if (! provider)
    {
        return false;
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> simpleProvider;
    if (FAILED(provider.query_to(simpleProvider.put())) || ! simpleProvider)
    {
        return false;
    }

    wil::unique_bstr notificationText(SysAllocStringLen(notification.data(), static_cast<UINT>(notification.size())));
    wil::unique_bstr activityText(SysAllocStringLen(activityId.data(), static_cast<UINT>(activityId.size())));
    if (! notificationText || (! activityId.empty() && ! activityText))
    {
        return false;
    }

    return SUCCEEDED(InvokeNativeUia(UiaRaiseNotificationEvent,
                                     simpleProvider.get(),
                                     NotificationKind_ActionCompleted,
                                     NotificationProcessing_MostRecent,
                                     notificationText.get(),
                                     activityText.get()));
}

#if DXUI_ENABLE_DIAGNOSTICS

void DebugSetRichAccessibilityFontFailureForTest(HRESULT failure) noexcept
{
    g_richAccessibilityFontFailure      = failure;
    g_richAccessibilityFontFailureCount = 0u;
}
size_t DebugGetRichAccessibilityFontFailureCountForTest() noexcept
{
    return g_richAccessibilityFontFailureCount;
}
void DebugSetAccessibilityUiActionHandlerStallForTest(HANDLE enteredEvent, HANDLE releaseEvent) noexcept
{
    g_accessibilityUiActionHandlerEnteredEvent.store(enteredEvent, std::memory_order_release);
    g_accessibilityUiActionHandlerReleaseEvent.store(releaseEvent, std::memory_order_release);
}

void DebugSetAccessibilityUiActionHandlerTakenStallForTest(HANDLE enteredEvent, HANDLE releaseEvent) noexcept
{
    g_accessibilityUiActionHandlerTakenEnteredEvent.store(enteredEvent, std::memory_order_release);
    g_accessibilityUiActionHandlerTakenReleaseEvent.store(releaseEvent, std::memory_order_release);
}

void DebugSetAccessibilityUiActionPostedEventForTest(HANDLE postedEvent) noexcept
{
    g_accessibilityUiActionPostedEvent.store(postedEvent, std::memory_order_release);
}

void DebugSetAccessibilityUiActionDispatchTimeoutForTest(DWORD timeoutMs) noexcept
{
    g_accessibilityUiActionDispatchTimeoutOverrideMs.store(timeoutMs, std::memory_order_release);
}

void DebugResetAccessibilityUiActionExecutionCountForTest() noexcept
{
    g_accessibilityUiActionExecutionCount.store(0u, std::memory_order_release);
}

bool DebugSetAccessibilityMutationInterestForTest(HWND hwnd, std::optional<bool> interested) noexcept
{
    if (! hwnd)
    {
        if (interested.has_value())
            return false;
        g_accessibilityMutationInterestOverride = {};
        return true;
    }
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* target) noexcept { static_cast<void>(target->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> retained(AcquireWindowHostAccessibilityTarget(hwnd));
    if (! retained || retained.get()->embedded || retained.get()->threadId != GetCurrentThreadId() || ! retained.get()->ResolveHost())
        return false;
    // The interest decision changes: marks no longer wait on a decision made under the old one (W8.2).
    if (Detail::AccessibilityRecordMarks* const marks = EmbeddedAccessibilityAccess::Marks(*retained.get()->ResolveHost()))
        marks->dormant = false;
    auto& interestOverride = g_accessibilityMutationInterestOverride;
    if (! interested.has_value())
    {
        if (interestOverride.hwnd == hwnd && interestOverride.attachmentCookie == retained.get()->attachmentCookie)
            interestOverride = {};
        return true;
    }
    if (interestOverride.hwnd && (interestOverride.hwnd != hwnd || interestOverride.attachmentCookie != retained.get()->attachmentCookie))
        return false;
    interestOverride = {hwnd, retained.get()->attachmentCookie, interested};
    return true;
}

void DebugSetAccessibilitySystemListenersForTest(std::optional<bool> listening) noexcept
{
    g_accessibilitySystemListenersOverride.store(listening ? (*listening ? 1 : 0) : -1, std::memory_order_release);
}

std::optional<bool> DebugGetAccessibilitySystemListenersForTest() noexcept
{
    const int value = g_accessibilitySystemListenersOverride.load(std::memory_order_acquire);
    return value < 0 ? std::nullopt : std::optional<bool>(value != 0);
}

uint64_t DebugGetAccessibilitySnapshotBuildCountForTest() noexcept
{
    return g_accessibilitySnapshotBuildCount.load(std::memory_order_relaxed);
}

uint64_t DebugGetAccessibilityPublicationCountForTest() noexcept
{
    return g_accessibilityPublicationCount.load(std::memory_order_relaxed);
}

void DebugSetAccessibilityEventRecorderForTest(AccessibilityEventRecorderForTest recorder, void* context) noexcept
{
    if (! recorder)
    {
        g_accessibilityEventRecorder.store(nullptr, std::memory_order_release);
        g_accessibilityEventRecorderContext.store(nullptr, std::memory_order_release);
        return;
    }
    g_accessibilityEventRecorderContext.store(context, std::memory_order_release);
    g_accessibilityEventRecorder.store(recorder, std::memory_order_release);
}

void DebugSetAccessibilityWholePublicationForTest(bool whole) noexcept
{
    g_accessibilityWholePublicationForTest.store(whole, std::memory_order_release);
}

void DebugSetAccessibilityLegacyRecordReadsForTest(bool legacy) noexcept
{
    g_accessibilityLegacyRecordReadsForTest.store(legacy, std::memory_order_relaxed);
}

AccessibilityRecordBytesForTest DebugGetAccessibilityRecordBytesForTest() noexcept
{
    return {sizeof(AccessibilityControlNavigationSnapshot),
            sizeof(AccessibilityTextRecord),
            sizeof(AccessibilityRangeRecord),
            sizeof(AccessibilityGridRecord),
            sizeof(AccessibilityTreeRecord),
            sizeof(AccessibilityTabRecord)};
}

void DebugSetAccessibilityIncrementalVerificationForTest(bool verify) noexcept
{
    g_accessibilityIncrementalVerificationForTest.store(verify, std::memory_order_release);
}

bool DebugGetAccessibilityIncrementalVerificationForTest() noexcept
{
    return g_accessibilityIncrementalVerificationForTest.load(std::memory_order_acquire);
}

void DebugGetAccessibilityIncrementalVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept
{
    verified   = g_accessibilityIncrementalVerificationTotal.load(std::memory_order_relaxed);
    mismatches = g_accessibilityIncrementalMismatchTotal.load(std::memory_order_relaxed);
}

uint64_t DebugGetAccessibilityIncrementalVerificationCountForTest() noexcept
{
    return g_accessibilityIncrementalVerificationCount.load(std::memory_order_relaxed);
}

uint64_t DebugGetAccessibilityIncrementalMismatchCountForTest() noexcept
{
    return g_accessibilityIncrementalMismatchCount.load(std::memory_order_relaxed);
}

std::wstring DebugGetAccessibilityFirstIncrementalMismatchForTest()
{
    return g_accessibilityFirstIncrementalMismatch;
}

std::wstring DebugGetAccessibilityFirstProgramMismatchForTest()
{
    return g_accessibilityFirstProgramMismatch;
}

void DebugResetAccessibilityIncrementalVerificationForTest() noexcept
{
    g_accessibilityIncrementalMismatchCount.store(0u, std::memory_order_relaxed);
    g_accessibilityIncrementalVerificationCount.store(0u, std::memory_order_relaxed);
    g_accessibilityFirstIncrementalMismatch.clear();
}

std::shared_ptr<const void> DebugHoldAccessibilitySnapshotForTest(ControlHost& host) noexcept
{
    if (HWND const hwnd = host.GetHwnd())
    {
        const std::scoped_lock lock(GetAccessibilityTargetMutex());
        if (auto* const target = FindRegisteredAccessibilityTarget(hwnd); target && target->host.load(std::memory_order_acquire) == &host)
            return target->snapshot.load(std::memory_order_acquire);
        return nullptr;
    }
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    return target ? std::shared_ptr<const void>(target->snapshot.load(std::memory_order_acquire)) : nullptr;
}

AccessibilityHeldGenerationsForTest DebugGetAccessibilityHeldGenerationsForTest(ControlHost& host)
{
    AccessibilityHeldGenerationsForTest held;
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    if (! target)
        return held;
    held.current       = target->snapshot.load(std::memory_order_acquire);
    held.eventBaseline = target->eventBaseline;
    held.diffBaseline  = target->diffBaseline;
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        held.structureNotification = target->structureNotificationSnapshot;
    }
    return held;
}

uint64_t DebugGetAccessibilityGenerationBytesForTest(const std::shared_ptr<const void>& held) noexcept
{
    const auto* const snapshot = static_cast<const AccessibilitySnapshot*>(held.get());
    return snapshot ? AccessibilitySnapshotHeapBytes(*snapshot) : 0u;
}

AccessibilityGenerationBreakdownForTest DebugGetAccessibilityGenerationBreakdownForTest(const std::shared_ptr<const void>& held) noexcept
{
    AccessibilityGenerationBreakdownForTest parts;
    const auto* const snapshot = static_cast<const AccessibilitySnapshot*>(held.get());
    if (! snapshot)
        return parts;
    parts.total             = AccessibilitySnapshotHeapBytes(*snapshot);
    parts.rectangles        = snapshot->pointHitRecords.HeapBytes() + snapshot->scrollScopes.HeapBytes();
    parts.paths             = snapshot->controlRecordsByPath.HeapBytes();
    parts.addressAndOrdinal = snapshot->controlsByAddress.HeapBytes() + snapshot->pointHitsByFragment.HeapBytes() + snapshot->semanticControlOrder.HeapBytes();
    parts.labelIndex        = snapshot->labelLinks.HeapBytes();
    for (const AccessibilityControlNavigationSnapshot& record : snapshot->controlNavigationRecords)
        parts.strings += AccessibilityStringBytes(record.controlAccessibleName) + AccessibilityStringBytes(record.controlAccessibleHelpText) +
                         AccessibilityStringBytes(record.controlAccessibleItemStatus) + AccessibilityStringBytes(record.controlAutomationId);
    const uint64_t others = parts.rectangles + parts.paths + parts.addressAndOrdinal + parts.labelIndex + parts.strings;
    parts.records         = parts.total > others ? parts.total - others : 0u; // the records, their parts, spine and chunks, the snapshot object
    return parts;
}

void DebugDescribeAccessibilitySnapshotForTest(const std::shared_ptr<const void>& held, std::vector<std::wstring>& lines)
{
    lines.clear();
    const auto* const snapshot = static_cast<const AccessibilitySnapshot*>(held.get());
    if (! snapshot)
        return;
    for (const AccessibilityControlNavigationSnapshot& record : snapshot->controlNavigationRecords)
        lines.push_back(std::format(
            L"{}|{}|{}|{}", record.controlAccessibleName, record.controlAccessibleValue.View(), record.Range().controlRangeValue, record.controlHasFocus));
    // The window rectangles clients read (W8.3: resolved through the scroll scopes); one scrolled or clipped out of view is none.
    for (const AccessibilityPointHitSnapshot& hit : snapshot->pointHitRecords)
        if (const std::optional<D2D1_RECT_F> rect = ResolveAccessibilityHitRect(*snapshot, hit))
            lines.push_back(std::format(L"hit {:.2f},{:.2f},{:.2f},{:.2f}", rect->left, rect->top, rect->right, rect->bottom));
}

std::shared_ptr<const void> DebugBuildUnpublishedAccessibilitySnapshotForTest(ControlHost& host, uint64_t& reportedBytes)
{
    reportedBytes      = 0u;
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    if (! target)
        return nullptr;
    HRESULT failure = S_OK;
    auto snapshot   = BuildWholeAccessibilitySnapshot(*target, host, target->dirtyRevision, {}, false, failure);
    if (! snapshot)
        return nullptr;
    snapshot->controlNavigationRecords.Seal();
    reportedBytes = AccessibilitySnapshotHeapBytes(*snapshot);
    return snapshot;
}
std::shared_ptr<const void> DebugMakeEmptyAccessibilityRecordForTest()
{
    return std::make_shared<const AccessibilityControlNavigationSnapshot>();
}

size_t DebugReadAccessibilityRecordPartsForTest(const std::shared_ptr<const void>& record) noexcept
{
    const auto* const held = static_cast<const AccessibilityControlNavigationSnapshot*>(record.get());
    if (! held)
        return 0u;
    return held->Text().controlTextSelectionBoundsDip.size() + held->Grid().gridRows.size() + held->Tree().treeItems.size() + held->Tabs().tabItems.size() +
           (held->Range().controlRangeMaximum != 0.0 ? 1u : 0u);
}

size_t DebugCountSharedAccessibilityRecordsForTest(const std::shared_ptr<const void>& first, const std::shared_ptr<const void>& second) noexcept
{
    const auto* const a = static_cast<const AccessibilitySnapshot*>(first.get());
    const auto* const b = static_cast<const AccessibilitySnapshot*>(second.get());
    if (! a || ! b || a->controlNavigationRecords.size() != b->controlNavigationRecords.size())
        return 0u;
    size_t shared = 0u;
    for (size_t ordinal = 0u; ordinal < a->controlNavigationRecords.size(); ++ordinal)
        if (a->controlNavigationRecords.SameRecord(b->controlNavigationRecords, ordinal))
            ++shared;
    return shared;
}

uint32_t DebugGetAccessibilityUiActionExecutionCountForTest() noexcept
{
    return g_accessibilityUiActionExecutionCount.load(std::memory_order_acquire);
}

void DebugSetAccessibilityOffscreenSelectedRowMaterializationLimitForTest(size_t limit) noexcept
{
    g_accessibilityOffscreenSelectedRowMaterializationLimitOverride.store(limit, std::memory_order_release);
}

uint64_t DebugGetAccessibilityFocusResolutionCountForTest(HWND hwnd) noexcept
{
    if (! hwnd)
        return (std::numeric_limits<uint64_t>::max)();
    const std::scoped_lock lock(GetAccessibilityTargetMutex());
    const auto* target = FindRegisteredAccessibilityTarget(hwnd);
    return target ? target->focusResolutions.load(std::memory_order_seq_cst) : (std::numeric_limits<uint64_t>::max)();
}

size_t DebugGetLiveAccessibilityTargetCountForTest() noexcept
{
    return WindowHostAccessibilityTarget::liveCount.load(std::memory_order_relaxed);
}

void DebugSetAccessibilityFocusResolutionGateForTest(HWND hwnd, HANDLE enteredEvent, HANDLE releaseEvent, bool afterSnapshot) noexcept
{
    if (hwnd && (enteredEvent || releaseEvent))
    {
        g_accessibilityFocusResolutionGateAfterSnapshot.store(afterSnapshot, std::memory_order_release);
        g_accessibilityFocusResolutionGateEnteredEvent.store(enteredEvent, std::memory_order_release);
        g_accessibilityFocusResolutionGateReleaseEvent.store(releaseEvent, std::memory_order_release);
        g_accessibilityFocusResolutionGateWindow.store(hwnd, std::memory_order_seq_cst);
        return;
    }

    // Clearing: no call meets the gate from here on, and the ones that met it leave (each waits at most five seconds for
    // its release event) before the test gets to close its events.
    g_accessibilityFocusResolutionGateWindow.store(nullptr, std::memory_order_seq_cst);
    for (uint32_t holders = g_accessibilityFocusResolutionGateHolders.load(std::memory_order_seq_cst); holders != 0u;
         holders          = g_accessibilityFocusResolutionGateHolders.load(std::memory_order_seq_cst))
    {
        g_accessibilityFocusResolutionGateHolders.wait(holders);
    }
    g_accessibilityFocusResolutionGateEnteredEvent.store(nullptr, std::memory_order_release);
    g_accessibilityFocusResolutionGateReleaseEvent.store(nullptr, std::memory_order_release);
}

void DebugSetAccessibilityPeerCreationGateForTest(HWND hwnd, HANDLE enteredEvent, HANDLE releaseEvent) noexcept
{
    if (hwnd && enteredEvent && releaseEvent)
    {
        g_accessibilityPeerCreationGateEnteredEvent.store(enteredEvent, std::memory_order_release);
        g_accessibilityPeerCreationGateReleaseEvent.store(releaseEvent, std::memory_order_release);
        g_accessibilityPeerCreationGateArmed.store(true, std::memory_order_release);
        g_accessibilityPeerCreationGateWindow.store(hwnd, std::memory_order_seq_cst);
        return;
    }
    g_accessibilityPeerCreationGateWindow.store(nullptr, std::memory_order_seq_cst);
    g_accessibilityPeerCreationGateArmed.store(false, std::memory_order_seq_cst);
    for (uint32_t holders = g_accessibilityPeerCreationGateHolders.load(std::memory_order_seq_cst); holders != 0u;
         holders          = g_accessibilityPeerCreationGateHolders.load(std::memory_order_seq_cst))
        g_accessibilityPeerCreationGateHolders.wait(holders);
    g_accessibilityPeerCreationGateEnteredEvent.store(nullptr, std::memory_order_release);
    g_accessibilityPeerCreationGateReleaseEvent.store(nullptr, std::memory_order_release);
}

void DebugSetAccessibilityPropertyDeliveryGateForTest(ControlHost* host, HANDLE enteredEvent, HANDLE releaseEvent, bool afterScope) noexcept
{
    if (host && enteredEvent && releaseEvent)
    {
        g_accessibilityPropertyDeliveryGateAfterScope.store(afterScope, std::memory_order_release);
        g_accessibilityPropertyDeliveryGateEnteredEvent.store(enteredEvent, std::memory_order_release);
        g_accessibilityPropertyDeliveryGateReleaseEvent.store(releaseEvent, std::memory_order_release);
        g_accessibilityPropertyDeliveryGateArmed.store(true, std::memory_order_release);
        g_accessibilityPropertyDeliveryGateHost.store(host, std::memory_order_seq_cst);
        return;
    }
    g_accessibilityPropertyDeliveryGateHost.store(nullptr, std::memory_order_seq_cst);
    g_accessibilityPropertyDeliveryGateArmed.store(false, std::memory_order_seq_cst);
    for (uint32_t holders = g_accessibilityPropertyDeliveryGateHolders.load(std::memory_order_seq_cst); holders != 0u;
         holders          = g_accessibilityPropertyDeliveryGateHolders.load(std::memory_order_seq_cst))
        g_accessibilityPropertyDeliveryGateHolders.wait(holders);
    g_accessibilityPropertyDeliveryGateEnteredEvent.store(nullptr, std::memory_order_release);
    g_accessibilityPropertyDeliveryGateReleaseEvent.store(nullptr, std::memory_order_release);
}

void DebugSetAccessibilityPropertyRegistrationHookForTest(ControlHost* host,
                                                          unsigned stage,
                                                          AccessibilityPropertyRegistrationHookForTest hook,
                                                          void* context) noexcept
{
    g_accessibilityPropertyRegistrationHook = {host, stage, hook, context};
}

void DebugSetAccessibilityNotificationDeliveryManualForTest(bool manual) noexcept
{
    g_accessibilityNotificationDeliveryManualForTest.store(manual, std::memory_order_release);
}

void DebugCompletePendingAccessibilityNotificationsForTest(ControlHost& host) noexcept
{
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    if (! target)
        return;
    // What DeliverAccessibilityNotifications takes and gives back, without raising anything: the batch leaves the queue,
    // its registrations and proxies are released, and its capacity returns to an empty queue.
    wil::com_ptr_nothrow<IRawElementProviderSimple> root;
    std::shared_ptr<const AccessibilitySnapshot> snapshot;
    std::vector<AccessibilityPendingProperty> properties;
    bool scheduled = false;
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        target->structureNotificationPending = false;
        root                                 = std::move(target->structureNotificationProvider);
        snapshot                             = std::move(target->structureNotificationSnapshot);
        properties                           = std::move(target->pendingProperties);
        target->structureInvalidationPending = false;
        scheduled                            = std::exchange(target->structureNotificationScheduled, false);
    }
    root.reset();
    snapshot.reset();
    properties.clear();
    {
        const std::scoped_lock lock(target->structureNotificationMutex);
        if (target->pendingProperties.empty())
            target->pendingProperties.swap(properties);
    }
    if (scheduled)
        static_cast<void>(target->Release()); // The reference the unsubmitted work item would have released.
}

size_t DebugCountPendingTreeItemPropertiesForTest(ControlHost& host, int property) noexcept
{
    auto* const target = static_cast<WindowHostAccessibilityTarget*>(EmbeddedAccessibilityAccess::Target(host));
    if (! target)
        return 0u;
    const std::scoped_lock lock(target->structureNotificationMutex);
    return static_cast<size_t>(std::ranges::count_if(target->pendingProperties, [property](const AccessibilityPendingProperty& pending) {
        return pending.treeItemId.has_value() && pending.propertyId == property;
    }));
}

void DebugSetAccessibilitySelectionEventHookForTest(AccessibilitySelectionEventHookForTest hook, void* context) noexcept
{
    if (! hook)
    {
        g_accessibilitySelectionEventHook.store(nullptr, std::memory_order_release);
        g_accessibilitySelectionEventHookContext.store(nullptr, std::memory_order_release);
        return;
    }
    g_accessibilitySelectionEventHookContext.store(context, std::memory_order_release);
    g_accessibilitySelectionEventHook.store(hook, std::memory_order_release);
}

void DebugSetAccessibilityPropertyEventHookForTest(AccessibilityPropertyEventHookForTest hook, void* context) noexcept
{
    if (! hook)
    {
        g_accessibilityPropertyEventHook.store(nullptr, std::memory_order_release);
        g_accessibilityPropertyEventHookContext.store(nullptr, std::memory_order_release);
        return;
    }
    g_accessibilityPropertyEventHookContext.store(context, std::memory_order_release);
    g_accessibilityPropertyEventHook.store(hook, std::memory_order_release);
}

void DebugSetAccessibilityResolutionCountingForTest(bool enabled) noexcept
{
    g_accessibilityResolutionVisitCount = 0u;
    g_accessibilityResolutionCounting   = enabled;
}

void DebugResetAccessibilityResolutionVisitCountForTest() noexcept
{
    g_accessibilityResolutionVisitCount = 0u;
}

uint64_t DebugGetAccessibilityResolutionVisitCountForTest() noexcept
{
    return g_accessibilityResolutionVisitCount;
}

bool DebugResolveWindowHostEventPathForTest(HWND hwnd, const Control* control, std::span<uint16_t> indices, uint32_t& depth) noexcept
{
    depth                        = 0u;
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(AcquireWindowHostAccessibilityTarget(hwnd));
    if (! target)
        return false;
    ControlHost* const host = target.get()->ResolveHost();
    ControlPath path{};
    const auto snapshot = target.get()->snapshot.load(std::memory_order_acquire);
    if (! host || ! FindWindowHostControlPath(snapshot.get(), host->GetRoot(), control, path))
        return false;
    depth = path.depth;
    for (uint32_t index = 0u; index < path.depth && index < indices.size(); ++index)
        indices[index] = path.indices[index];
    return true;
}

size_t DebugCountAccessibilityIndexMismatchesForTest(HWND hwnd) noexcept
{
    constexpr auto releaseTarget = [](WindowHostAccessibilityTarget* value) noexcept { static_cast<void>(value->Release()); };
    wil::unique_any<WindowHostAccessibilityTarget*, decltype(releaseTarget), releaseTarget> target(AcquireWindowHostAccessibilityTarget(hwnd));
    const std::shared_ptr<const AccessibilitySnapshot> snapshot = target ? target.get()->snapshot.load(std::memory_order_acquire) : nullptr;
    if (! snapshot)
        return (std::numeric_limits<size_t>::max)();

    // The checks are not resolutions to count.
    const bool counting        = std::exchange(g_accessibilityResolutionCounting, false);
    const auto restoreCounting = wil::scope_exit([&]() noexcept { g_accessibilityResolutionCounting = counting; });
    ControlHost* const host    = target.get()->ResolveHost();
    const auto& records        = snapshot->controlNavigationRecords;
    const auto& hits           = snapshot->pointHitRecords;
    size_t mismatches          = snapshot->semanticControlOrder.size() == records.size() ? 0u : 1u;

    const auto scanRecord = [&](const ControlPath& path) noexcept -> const AccessibilityControlNavigationSnapshot*
    {
        for (const AccessibilityControlNavigationSnapshot& record : records)
        {
            if (AreControlPathsEqual(record.path, path))
                return &record;
        }
        return nullptr;
    };
    const auto checkRecord = [&](const ControlPath& path) noexcept
    {
        if (FindControlNavigationRecord(*snapshot, path) != scanRecord(path))
            ++mismatches;
    };
    for (size_t ordinal = 0u; ordinal < records.size(); ++ordinal)
    {
        const ControlPath& path = records[ordinal].path;
        if (FindControlNavigationRecord(*snapshot, path) != &records[ordinal] || FindSemanticControlOrderIndex(*snapshot, path) != ordinal)
            ++mismatches;
        // Paths beside this one, which may or may not hold a record: the parent, the next sibling and the first child.
        if (path.depth != 0u)
        {
            ControlPath parent = path;
            --parent.depth;
            checkRecord(parent);
            ControlPath sibling = path;
            ++sibling.indices[sibling.depth - 1u];
            checkRecord(sibling);
        }
        if (path.depth < kAccessibilityMaxDepth)
        {
            ControlPath child            = path;
            child.indices[child.depth++] = 0u;
            checkRecord(child);
        }
        // The published control at this path, found by its address (the tree is expected to match its snapshot).
        if (const Control* const live = host ? ResolveControlAtPath(host->GetRoot(), path) : nullptr;
            live && FindControlRecordOrdinalByAddress(*snapshot, live) != ordinal)
            ++mismatches;
    }

    const auto scanBounds = [&](const AccessibilityPointHitSnapshot& key, size_t treeVisibleIndex, uint64_t gridRowId, size_t gridColumnIndex) noexcept
    {
        std::optional<D2D1_RECT_F> expected;
        for (const AccessibilityPointHitSnapshot& hit : hits)
        {
            if (SnapshotPointHitMatchesFragment(hit, key.kind, key.path, treeVisibleIndex, gridRowId, gridColumnIndex))
            {
                expected = ResolveAccessibilityHitRect(*snapshot, hit);
                break;
            }
        }
        const std::optional<D2D1_RECT_F> found = FindSnapshotFragmentBounds(*snapshot, key.kind, key.path, treeVisibleIndex, gridRowId, gridColumnIndex);
        if (found.has_value() != expected.has_value() || (found && ! SameAccessibilityRect(found.value(), expected.value())))
            ++mismatches;
    };
    for (const AccessibilityPointHitSnapshot& hit : hits)
    {
        scanBounds(hit, hit.treeVisibleIndex, hit.gridRowId, hit.gridColumnIndex);
        // The same fragment one item along, which may or may not exist.
        scanBounds(hit, hit.treeVisibleIndex + 1u, hit.gridRowId + 1u, hit.gridColumnIndex + 1u);
    }
    return mismatches;
}
#endif
} // namespace DxUi
