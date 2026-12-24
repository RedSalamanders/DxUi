#pragma once

#include "DxUi.TextElements.h"
#include "DxUi.h"
#include "Support/CountedCreation.h"
#include <DxUi/Failure.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <exception>
#include <new>
#include <oleauto.h>
#include <span>
#include <typeinfo>
#include <utility>

namespace DxUi
{
// The animation clock's milliseconds from a stamp to a tick; zero when the tick is not after the stamp.
[[nodiscard]] constexpr uint64_t ElapsedTickMs(uint64_t startTickMs, uint64_t nowTickMs) noexcept
{
    return nowTickMs > startTickMs ? nowTickMs - startTickMs : 0u;
}

// The animation-clock time of a blinking caret's next phase flip after nowTickMs: phases are counted from the anchor, so
// a late wake never shifts the ones after it. Saturates at the top of the clock.
[[nodiscard]] constexpr uint64_t NextCaretBlinkFlipTickMs(uint64_t anchorTickMs, uint64_t nowTickMs, uint64_t periodMs) noexcept
{
    const uint64_t phases   = ElapsedTickMs(anchorTickMs, nowTickMs) / periodMs + 1u;
    const uint64_t offsetMs = phases > UINT64_MAX / periodMs ? UINT64_MAX : phases * periodMs;
    return offsetMs > UINT64_MAX - anchorTickMs ? UINT64_MAX : anchorTickMs + offsetMs;
}

// The caret owners' view of their host's caret clock (Specs/Rendering/Rendering_Win32Host.md, "Caret clock"). A focused
// TextField, editable ComboBox or RichTextEditor tells it "focus gained or input happened" (Restart), "focus lost" (Stop),
// forwards its scheduled Tick, and asks at paint whether the caret is shown. `editable` false is a steady caret.
struct CaretClockAccess final
{
    static void Restart(ControlHost& host, const Control& owner, bool editable) noexcept
    {
        host.RestartCaret(owner, editable);
    }
    static void Stop(ControlHost& host, const Control& owner) noexcept
    {
        host.StopCaret(owner);
    }
    [[nodiscard]] static bool Tick(ControlHost& host, const Control& owner, uint64_t nowTickMs) noexcept
    {
        return host.TickCaret(owner, nowTickMs);
    }
    [[nodiscard]] static bool Shown(const ControlHost& host, const Control& control) noexcept
    {
        return host.IsCaretShown(control);
    }
};

inline constexpr float kToggleTrackWidthDip           = 34.0f;
inline constexpr float kToggleTrackHeightDip          = 20.0f;
inline constexpr float kToggleKnobDiameterDip         = 16.0f;
inline constexpr float kToggleKnobInsetDip            = 2.0f;
inline constexpr float kToggleRowPaddingXDip          = 6.0f;
inline constexpr float kToggleTextTrackGapDip         = 8.0f;
inline constexpr float kToggleTrackTrailingPaddingDip = 4.0f;

[[nodiscard]] std::weak_ptr<int> GetControlLifetimeToken(const Control& control) noexcept;

// Win32 key-transition policy shared by both editors. Pure Unicode/grapheme
// services stay in TextElements; packet and bare modifier keys do not replace
// an unfinished UTF-16 scalar. Editing/navigation keys still cancel it.
[[nodiscard]] constexpr bool KeyKeepsPendingSurrogate(UINT key) noexcept
{
    switch (key)
    {
        case VK_PACKET:
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN: return true;
        default: return false;
    }
}

struct ControlCaptureAccess
{
    [[nodiscard]] static Control* GestureOwner(const ControlHost& host) noexcept
    {
        return GestureOwnerOf(host.GetCapturedControl());
    }
    // The control whose gesture a capture of `owner` carries, through nested ScrollPanel forwarding.
    [[nodiscard]] static Control* GestureOwnerOf(Control* owner) noexcept
    {
        while (const auto* panel = dynamic_cast<const ScrollPanel*>(owner))
        {
            Control* const child = panel->LiveInnerCaptured();
            if (! child || child == owner)
                break;
            owner = child;
        }
        return owner;
    }
    // W5.8 (UI_InputAndAccessibility.md, "Touch and pen contacts"): a control can hold the host's capture (the mouse, the
    // primary contact) or a secondary contact's capture slot. GetCapturedControl answers the slot only while the host calls that
    // contact's control; code that runs outside such a call (a key, a timer, a hover change, a tree change) asks these instead.
    [[nodiscard]] static bool HoldsAnyCapture(const ControlHost& host, const Control& control) noexcept
    {
        return host.HoldsAnyPointerCapture(&control);
    }
    // Whether any capture may carry `control`'s gesture: one held by the control or by a control that contains it (a
    // ScrollPanel holds the capture of the child whose press it forwards).
    // (Defined after ControlModelQueryAccess, whose LogicalParent it walks.)
    [[nodiscard]] static bool CaptureCarriesGestureOf(const ControlHost& host, const Control& control) noexcept;
    // Ends the capture that carries `control`'s gesture without telling it (as ReleaseMouseCapture): a contact's slot when one
    // carries it, else the host's capture when that is `control` itself.
    static void ReleaseCaptureOf(ControlHost& host, const Control& control) noexcept
    {
        if (host.ReleaseContactCapturesOf(&control) || host._capturedControl != &control)
            return;
        const ControlHost::ContactCaptureKey scope = std::exchange(host._contactCaptureScope, ControlHost::ContactCaptureKey{});
        host.ReleaseMouseCapture();
        host._contactCaptureScope = scope;
    }
    // Ends a contact capture slot that carries `control`'s gesture, if one does (true); the host's capture is left alone.
    static bool ReleaseContactGestureOf(ControlHost& host, const Control& control) noexcept
    {
        return host.ReleaseContactCapturesOf(&control);
    }
    // Cancels (OnCaptureLost) every contact capture slot whose control is inside `subtree`, which is leaving the tree.
    static void CancelContactCapturesIn(ControlHost& host, const Control& subtree) noexcept
    {
        host.CancelContactCapturesInSubtree(&subtree);
    }
};

// W5.8 (UI_InputAndAccessibility.md, "Touch and pen contacts", long press): whether `control`'s current press is itself a
// held gesture that a still finger legitimately keeps (a value set at the press, a drag, a reveal held down), so that a touch
// held still and lifted is that gesture's ordinary release, never a long press. Answers through a ScrollPanel's forwarding to
// the child it carries. A touch or pen pan of a ScrollPanel, Grid or Tree that passed its slop is one (W5.7); a pan still
// within its slop is not. Library controls only: an application's control keeps the long press.
struct HeldPressAccess
{
    [[nodiscard]] static bool PressIsHeldGesture(const Control* control) noexcept;
    // Defined with RichTextEditor's private state.
    [[nodiscard]] static bool RichTextEditorPressIsHeldGesture(const RichTextEditor& editor) noexcept;
};

// A cancellation callback can replace the tree or capture another control. Release only the cancelling control's
// unchanged gesture, including nested ScrollPanel forwarding. Weak tokens reject address reuse after destruction. A gesture a
// touch or pen contact's capture slot carries (W5.8) is released from that slot.
[[nodiscard]] inline auto ReleaseUnchangedCaptureOnExit(ControlHost& host, Control& cancelling) noexcept
{
    Control* const gesture     = &cancelling;
    Control* const captured    = ControlCaptureAccess::GestureOwner(host) == gesture ? host.GetCapturedControl() : nullptr;
    const auto lifetime        = captured ? GetControlLifetimeToken(*captured) : std::weak_ptr<int>{};
    const auto gestureLifetime = GetControlLifetimeToken(cancelling);
    return wil::scope_exit([&host, captured, gesture, lifetime, gestureLifetime]() noexcept
    {
        if (gestureLifetime.expired())
            return;
        if (captured && ! lifetime.expired() && host.GetCapturedControl() == captured && ControlCaptureAccess::GestureOwner(host) == gesture)
            host.ReleaseMouseCapture();
        else
            static_cast<void>(ControlCaptureAccess::ReleaseContactGestureOf(host, *gesture));
    });
}

// Declared again, with its contract, under Incremental publication below.
void NoteAccessibilityGeometryMove(const Control& control, uint64_t interactionBefore, uint64_t hitBefore) noexcept;
struct ControlModelQueryAccess
{
    [[nodiscard]] static std::wstring_view RadioGroupHeader(const RadioButtons& group) noexcept
    {
        return group._header;
    }
    // The library control class `control` is or derives from (W8.3), as its constructor recorded it.
    [[nodiscard]] static Detail::AccessibilityControlKind AccessibilityKind(const Control& control) noexcept
    {
        return static_cast<Detail::AccessibilityControlKind>(control._accessibilityKind);
    }
    // Whether the host is resetting its interaction state (detach, a root replaced, ResetInteractionState): a model owner told of
    // it there asks its model nothing, since the caller's model may already be gone at a detach and the other two repaint all.
    [[nodiscard]] static bool IsResettingInteractionState(const ControlHost& host) noexcept
    {
        return host._resettingInteractionState;
    }
    // Called by a library control class's constructor, after its bases': the most derived library class wins.
    static void SetAccessibilityKind(Control& control, Detail::AccessibilityControlKind kind) noexcept
    {
        control._accessibilityKind = static_cast<uint8_t>(kind);
    }
    // The hooks a panel's walk calls on a child, for a container that reaches a child outside that walk (the Expander's
    // collapsed content, W5.15).
    static void ChildPropagateHost(Control& child, ControlHost* host) noexcept
    {
        child.PropagateHost(host);
    }
    // The library's own part of leaving the host, for a control whose override keeps the call from it (ReleaseHostChanges).
    static void LeaveHostPastOverrides(Control& control) noexcept
    {
        control.Control::PropagateHost(nullptr);
    }
    static void ChildOnFlowDirectionChanged(Control& child) noexcept
    {
        child.OnFlowDirectionChanged();
    }
    static void ChildOnDensityChanged(Control& child) noexcept
    {
        child.OnDensityChanged();
    }
    static void ChildOnHidden(Control& child) noexcept
    {
        child.OnHidden();
    }
    static void ChildOnHostDpiChanged(Control& child, ControlHost& host) noexcept
    {
        child.OnHostDpiChanged(host);
    }

    // Control::InvalidateHitTest for a scroll offset that moved (HitRevisionSite::ScrollOffset): the hit revision moves, and UI
    // Automation is told of a scroll (NoteAccessibilityScrollMove) rather than of a geometry change.
    static void InvalidateHitTestForScroll(Control& control) noexcept;
    // The repaint of a model owner's geometry change, declared to UI Automation as the marked geometry move it is (W8.2).
    static void DeclaredGeometryInvalidate(const Control& owner) noexcept;
    template <typename Owner> [[nodiscard]] static auto InvalidateGeometry(Owner& owner) noexcept
    {
        // A model owner's rows or geometry changing under a pending or shown tooltip (a Grid cell's or Tree row's) mark it for
        // re-resolution at the resting pointer; the dispatcher learns it when the change is complete.
        bool tooltipTargetStale = false;
        auto* const host        = owner.GetHost();
        if (host)
        {
            const uint64_t interactionBefore = host->_interactionRevision;
            ++host->_interactionRevision;
            // UI Automation republishes the owner's record (its rows and cells follow this geometry) and every rectangle:
            // a marked move, which does not by itself build the whole window (W8.2).
            NoteAccessibilityGeometryMove(owner, interactionBefore, host->_hitRevision);
            tooltipTargetStale = host->MarkTooltipTargetStale();
            // During an intrinsic arrangement, geometry the arranged branch changes about itself (a Grid clamping its scroll
            // to the bounds it was just given) is accepted like the branch's own bounds; anything outside it is foreign. Without
            // this an owner aborted after such a child and left every later sibling unarranged until an unrelated change.
            if (host->_intrinsicArrangeBranch)
            {
                const Control* ancestor = &owner;
                while (ancestor && ancestor != host->_intrinsicArrangeBranch)
                    ancestor = ancestor->_parent;
                if (ancestor)
                    ++host->_intrinsicArrangeBoundsRevision;
                else
                    ++host->_intrinsicArrangeForeignRevision;
            }
        }
        const auto lifetime = owner.GetLifetimeToken();
        // Every exit, including a failed getter, leaves a surviving model owner scheduled for fresh preparation.
        return wil::scope_exit([&owner, lifetime, host, tooltipTargetStale]() noexcept
        {
            if (lifetime.expired())
                return;
            DeclaredGeometryInvalidate(owner);
            if (tooltipTargetStale && ! lifetime.expired() && owner.GetHost() == host)
                host->OnTooltipScheduleChanged();
        });
    }
    // Control::Measure for a container that counts its children's actual measurements: `executed` reports whether
    // MeasureOverride ran (false on a measure-cache hit or on input refused before it).
    [[nodiscard]] static HRESULT MeasureCounted(
        const Control& control, const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result, bool& executed) noexcept
    {
        return control.MeasureCounted(context, constraints, result, &executed);
    }
    // Releases a control's measure cache (a hidden container's children; tests comparing with an uncached measure).
    static void DropMeasureCache(const Control& control) noexcept
    {
        control.DropMeasureCache();
    }
    [[nodiscard]] static size_t MeasureCacheEntries(const Control& control) noexcept
    {
        return control.GetMeasureCacheEntries();
    }
    [[nodiscard]] static size_t MeasureCacheBytes(const Control& control) noexcept
    {
        return control.GetMeasureCacheBytes();
    }
    // The logical parent, a PageHost or TabControl included, which GetParent (Panels only, and protected) is not.
    [[nodiscard]] static const Control* LogicalParent(const Control& control) noexcept
    {
        return control._parent;
    }
    // Every intrinsic layout of a subtree runs again at the next preparation, as after a DPI change: what it measured
    // through a replaced text factory counts no longer (its records key on the typography revision).
    static void RequestIntrinsicLayoutOfTree(Control& control) noexcept;
    // A TabControl's tabs for UI Automation: each tab's title and identity, the part of its header the strip shows, and the
    // gesture that selects one (with its callback, as a click does).
    [[nodiscard]] static std::span<const TabControl::TabItem> Tabs(const TabControl& tabs) noexcept
    {
        return tabs._tabs;
    }
    // Clipped to the strip's scrolled viewport between the overflow buttons; empty for a header scrolled out of it.
    [[nodiscard]] static D2D1_RECT_F TabHeaderVisibleRect(const TabControl& tabs, size_t index) noexcept
    {
        D2D1_RECT_F rect = tabs.GetTabRect(index);
        rect.left        = (std::max)(rect.left, tabs.GetHeaderViewportLeft());
        rect.right       = (std::min)(rect.right, tabs.GetHeaderViewportRight());
        return rect.right > rect.left && rect.bottom > rect.top ? rect : D2D1::RectF();
    }
    [[nodiscard]] static bool SelectTab(TabControl& tabs, ControlHost& host, size_t index, bool focusSelf) noexcept
    {
        return tabs.SelectTab(host, index, focusSelf);
    }
    // A page indicator's page chosen as a click or an arrow key chooses it, with its selection callback.
    static void SelectPage(PageIndicator& indicator, ControlHost& host, uint32_t index)
    {
        indicator.SelectIndex(host, index);
    }
    // The model column at each display position, every column included; empty without a model. Reads the model.
    [[nodiscard]] static std::vector<size_t> GridColumnDisplayOrder(const Grid& grid)
    {
        grid.EnsureColumnWidths();
        return grid._columnDisplayOrder;
    }
    // Scrolls the grid until the row, and the column when given, is in its viewport. Runs the model's getters.
    static void RevealGridItem(Grid& grid, size_t rowIndex, std::optional<size_t> columnIndex);
    // W10.1 test seam: the Grid's vertical arithmetic on its current groups, as paint, hit testing and scrolling read it (the
    // parity tests compare it with a reference that keeps one extent per visible item). Reads the model.
    struct GridVerticalProbe
    {
        struct Item
        {
            bool header       = false;
            size_t rowIndex   = 0u;
            size_t groupIndex = 0u;
            float topDip      = 0.0f;
            float bottomDip   = 0.0f;
        };
        double rowTopDip        = 0.0;  // GetRowTopDip of the row asked for
        double bodyHeightDip    = 0.0;  // GetBodyContentHeight
        float viewportTopDip    = 0.0f; // the body rectangle the rows scroll in (GetContentRect)
        double viewportDip      = 0.0;
        double rawExtentDip     = 0.0; // GetRawVerticalScrollableExtent
        double alignedExtentDip = 0.0; // GetVerticalScrollableExtent
        double restingOffsetDip = 0.0; // NormalizeVerticalScrollOffset of the offset asked for
        std::vector<Item> items;       // BuildVisibleBodyItems at the current offset
        size_t rowExtentsBytes  = 0u;  // the cached row extents: the object, its exceptions (one per header at most)
        size_t groupLayoutBytes = 0u;  // the cached groups and their collapsed-row prefix, by capacity
    };
    [[nodiscard]] static GridVerticalProbe ProbeGridVertical(const Grid& grid, size_t rowIndex, double offsetDip);
    [[nodiscard]] static uint64_t Revision(const Tree& owner) noexcept
    {
        return owner._modelRevision;
    }
    [[nodiscard]] static uint64_t Revision(const Grid& owner) noexcept
    {
        return owner._modelRevision;
    }
    [[nodiscard]] static uint64_t BindingRevision(const Tree& owner) noexcept
    {
        return owner._modelBindingRevision;
    }
    [[nodiscard]] static uint64_t BindingRevision(const Grid& owner) noexcept
    {
        return owner._modelBindingRevision;
    }
    [[nodiscard]] static uint64_t GeometryRevision(const Control& owner) noexcept
    {
        const auto* host = owner.GetHost();
        return host ? host->_interactionRevision : 0u;
    }
    [[nodiscard]] static const ControlHost* Host(const Control& owner) noexcept
    {
        return owner.GetHost();
    }
};

inline bool ControlCaptureAccess::CaptureCarriesGestureOf(const ControlHost& host, const Control& control) noexcept
{
    for (const Control* walk = &control; walk; walk = ControlModelQueryAccess::LogicalParent(*walk))
    {
        if (host.HoldsAnyPointerCapture(walk))
            return true;
    }
    return false;
}

// Shared by model reads and delegate dispatch. The revision also rejects replacing a model and restoring its pointer.
template <typename Owner, typename Model> class BorrowedControlModelGuard final
{
public:
    BorrowedControlModelGuard(const Owner& owner, std::weak_ptr<int> lifetime, const Model* model) noexcept
        : _owner(&owner),
          _lifetime(std::move(lifetime)),
          _model(model),
          _revision(ControlModelQueryAccess::Revision(owner)),
          _bindingRevision(ControlModelQueryAccess::BindingRevision(owner)),
          _host(ControlModelQueryAccess::Host(owner)),
          _geometryRevision(ControlModelQueryAccess::GeometryRevision(owner))
    {
    }

    [[nodiscard]] bool IsCurrent() const noexcept
    {
        return IsBindingCurrent() && ControlModelQueryAccess::Revision(*_owner) == _revision && ControlModelQueryAccess::Host(*_owner) == _host &&
               ControlModelQueryAccess::GeometryRevision(*_owner) == _geometryRevision;
    }

    [[nodiscard]] bool IsBindingCurrent() const noexcept
    {
        return ! _lifetime.expired() && _owner->GetModel() == _model && ControlModelQueryAccess::BindingRevision(*_owner) == _bindingRevision;
    }

    // After a delegate callback, which is application code: the operation goes on while the control lives in the same
    // host with the same model and delegate. A data refresh or a layout change the callback made (its own or any other
    // control's) becomes the new baseline. The caller re-resolves rows by stable id and recomputes geometry before
    // using them again. Strict IsCurrent() stays the rule after model getters and for values derived before a callback.
    [[nodiscard]] bool ResumeAfterCallback() noexcept
    {
        if (! IsBindingCurrent() || ControlModelQueryAccess::Host(*_owner) != _host)
            return false;
        _revision         = ControlModelQueryAccess::Revision(*_owner);
        _geometryRevision = ControlModelQueryAccess::GeometryRevision(*_owner);
        return true;
    }

private:
    const Owner* _owner;
    std::weak_ptr<int> _lifetime;
    const Model* _model;
    uint64_t _revision;
    uint64_t _bindingRevision;
    const ControlHost* _host;
    uint64_t _geometryRevision;
};

// Callback refusal is an explicit result owned by the callback contract. Any C++
// exception is unexpected; observe it before unwinding, including unknown types.
// Callers still revalidate borrowed lifetimes after a normally returning callback.
template <typename Callback> [[nodiscard]] bool TryControlCallback(Callback&& callback) noexcept
{
    const Failure::Scope failureScope;
    std::forward<Callback>(callback)();
    return true;
}

// Registration owns the callable; dispatch retains this storage without cloning mutable state or allocating.
template <typename Signature>
void ReplaceControlCallback(std::shared_ptr<const std::function<Signature>>& destination, std::function<Signature> callback) noexcept
{
    const Failure::Scope failureScope;
    auto replacement = callback ? std::make_shared<const std::function<Signature>>(std::move(callback)) : nullptr;
    destination      = std::move(replacement);
}

// Retained text layouts (the Grid's multiline cells and their omitted tails) live in set-associative tables: a mixed
// 64-bit key hash selects a set of kTextLayoutWays entries and the caller confirms a hit by comparing the whole key. A
// table doubles, up to its bound, when the values of the current and the previous paint overflow a set, so no visible
// value evicts another (scrolling back meets the values the last paint drew); the entries a paint did not use release
// their layouts afterwards. Entries have text, keyHash, lastUse and layout members.
inline constexpr size_t kTextLayoutWays = 32u;

// FNV-1a over the UTF-16 units folds in the layout box and the caller's other key values, then MurmurHash3's fmix64
// spreads every bit into the high bits that select the set: FNV-1a's low bits depend only on the low bits of each unit,
// so similar values (the same words with another number) would otherwise crowd a few sets. The hash is the library's
// own and no address enters it, so placement, and with it every allocation count, repeats from run to run and build to
// build.
[[nodiscard]] inline uint64_t HashTextLayoutKey(std::wstring_view text, float width, float height, uint64_t extra) noexcept
{
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const wchar_t unit : text)
    {
        hash ^= static_cast<uint16_t>(unit);
        hash *= 0x100000001B3ull;
    }
    hash ^= (static_cast<uint64_t>(std::bit_cast<uint32_t>(width)) << 32u) | std::bit_cast<uint32_t>(height);
    hash += extra * 0x9E3779B97F4A7C15ull;
    hash ^= hash >> 33u;
    hash *= 0xFF51AFD7ED558CCDull;
    hash ^= hash >> 33u;
    hash *= 0xC4CEB9FE1A85EC53ull;
    hash ^= hash >> 33u;
    return hash;
}

[[nodiscard]] inline size_t FindTextLayoutSetStart(uint64_t keyHash, size_t entryCount) noexcept
{
    const size_t sets = entryCount / kTextLayoutWays; // A power of two.
    return (sets > 1u ? static_cast<size_t>(keyHash >> (64u - static_cast<unsigned>(std::countr_zero(sets)))) : 0u) * kTextLayoutWays;
}

// Grows a reused key or display string to the next power of two, so an entry settles after one allocation and the
// similar values that later reuse it (the same column, another row) copy in place.
inline void ReserveTextStorage(std::wstring& text, size_t size)
{
    if (text.capacity() < size)
        text.reserve(std::bit_ceil(size));
}

// Whether a key string owns heap storage beyond the inline small-string buffer.
[[nodiscard]] inline bool HoldsTextStorage(const std::wstring& text) noexcept
{
    return text.capacity() > std::wstring().capacity();
}

// Whether an entry draws its value: it holds a layout, or (a Grid cell entry, W9.4) the glyph runs captured from one.
template <typename Entry> [[nodiscard]] bool IsTextLayoutEntryLive(const Entry& entry) noexcept
{
    if constexpr (requires { entry.IsLive(); })
        return entry.IsLive();
    else
        return entry.layout != nullptr;
}

// Moves the entries into a table of entryCount entries: layouts the current paint uses first, so a smaller table only
// drops older ones, then other layouts, then the string storage of released entries, which later keys reuse without
// allocating.
template <typename Entry> void ResizeTextLayoutTable(std::vector<Entry>& table, size_t entryCount, uint64_t generation)
{
    std::vector<Entry> resized(entryCount);
    const auto place = [&resized, entryCount](Entry& entry)
    {
        const auto ways = std::span(resized).subspan(FindTextLayoutSetStart(entry.keyHash, entryCount), kTextLayoutWays);
        const auto free = std::ranges::find_if(ways, [](const Entry& way) { return ! IsTextLayoutEntryLive(way) && ! HoldsTextStorage(way.text); });
        if (free != ways.end())
            *free = std::move(entry);
    };
    for (auto& entry : table)
        if (IsTextLayoutEntryLive(entry) && entry.lastUse == generation)
            place(entry);
    for (auto& entry : table)
        if (IsTextLayoutEntryLive(entry))
            place(entry);
    for (auto& entry : table)
        if (! IsTextLayoutEntryLive(entry) && HoldsTextStorage(entry.text))
            place(entry);
    table.swap(resized);
}

// The entry holding the key (hit), or the one to rebuild for it: the free way with the most string storage (reusing it
// allocates nothing), else the least recently used layout neither the current nor the previous paint drew, else one
// found after growing the table (at the bound, the least recently used way). Keeping the previous paint's layouts
// matters when a paint meets new values first: scrolling up draws the entering row before the rows still in view, and
// would otherwise evict their layouts just before drawing them.
template <typename Entry, typename Matches>
[[nodiscard]] Entry& FindTextLayoutEntry(
    std::vector<Entry>& table, uint64_t keyHash, uint64_t generation, size_t initialEntries, size_t maxEntries, const Matches& matches, bool& hit)
{
    if (table.empty())
        table.resize(initialEntries);
    for (;;)
    {
        const auto ways = std::span(table).subspan(FindTextLayoutSetStart(keyHash, table.size()), kTextLayoutWays);
        Entry* victim   = nullptr;
        for (auto& entry : ways)
        {
            if (! IsTextLayoutEntryLive(entry))
            {
                if (! victim || IsTextLayoutEntryLive(*victim) || entry.text.capacity() > victim->text.capacity())
                    victim = &entry;
                continue;
            }
            if (entry.keyHash == keyHash && matches(entry))
            {
                hit = true;
                return entry;
            }
            if (entry.lastUse + 1u < generation && (! victim || (IsTextLayoutEntryLive(*victim) && entry.lastUse < victim->lastUse)))
                victim = &entry;
        }
        hit = false;
        if (victim)
            return *victim;
        if (table.size() >= maxEntries)
            return *std::ranges::min_element(ways, {}, &Entry::lastUse);
        ResizeTextLayoutTable(table, table.size() * 2u, generation);
    }
}

// After a paint: entries it did not use release their layouts (their string storage serves later keys), and a table
// used below an eighth of its size halves, returning the excess entries and strings.
template <typename Entry, typename Release>
void EndTextLayoutPaint(std::vector<Entry>& table, uint64_t generation, size_t initialEntries, const Release& release) noexcept
{
    size_t used = 0u;
    for (auto& entry : table)
    {
        if (IsTextLayoutEntryLive(entry) && entry.lastUse == generation)
        {
            ++used;
            continue;
        }
        release(entry);
    }
    if (table.size() > initialEntries && used * 8u < table.size())
    {
        const Failure::Scope failureScope;
        ResizeTextLayoutTable(table, table.size() / 2u, generation);
    }
}

// The host's retained layouts of the plain text its controls draw (ControlHost::_textLayoutCache, plan item W2.1), in the
// table above, 32 entries growing to kTextLayoutCacheMaxEntries. A string is keyed by its whole text (compared on a hit,
// which allocates nothing), its format (held) and the exact width and height of its box; a layout of that size drawn at
// the box's origin with the caller's options draws what DrawText draws. A string longer than kMaxRetainedTextLayoutUnits,
// an empty, negative or non-finite box, a draw outside a host paint, and a string meeting a full set at the bound (whose
// ways this paint uses: none is evicted for it) are drawn through DrawText instead, and counted. Each whole host paint is one
// generation: the entries it did not draw release their layouts when it ends, so the table holds the strings of the last
// paint. A paint of a region only (W4.10, W4.9) starts no generation, so it evicts nothing its view still shows, and ends one
// for the strings inside the region (W9.5): every entry records where its ink is on screen, and an entry that two region
// paints in a row painted over without drawing it is released. A hidden, detached or device-replaced host and a new
// typography revision keep none. An entry whose layout draws only plain glyph runs on one line keeps those runs in place of the
// layout (W6.5, RetainedTextInk; about 0.2 KB against about 18 KB), so the layout bytes below are a ceiling that only refused
// strings (colour fonts, several lines, trimming signs, strings first drawn rotated or mirrored) still reach.
inline constexpr size_t kTextLayoutCacheInitialEntries = 32u;
// The bound balances memory against layout work (W2.1 receipt, "Bound"). DirectWrite keeps about 18 KB of live heap per
// retained short string (about 27 KB of private bytes with the heap's own retention), which the registry's byte count (the
// table and its key strings) does not see, so 2,048 entries hold about 37 MB of heap (about 55 MB private) at most per
// host, within the developer's envelope of about 50 MB at 2,048; the Grid's ceiling of 16,384 would allow about 290 MB. A table
// takes power-of-two sizes and a set holds 32 ways, so 1,024 entries keep only about 950 of FX12's 1,014 distinct strings
// and lay 67 out again every frame; 2,048 keep all of them, the densest real 1080p and 4K screen measured. Strings beyond
// the bound are drawn through DrawText.
inline constexpr size_t kTextLayoutCacheMaxEntries  = 2048u;
inline constexpr size_t kMaxRetainedTextLayoutUnits = 4096u;
// W6.5: the cleared glyph-run storage of released entries the table keeps for its next captures, as the Grid keeps its own
// (kCellGlyphRunSpareLimit): a scroll frame releases about as many strings as it lays out, so a few dozen let it capture without
// allocating; more would only hold memory (about 0.2 KB each).
inline constexpr size_t kTextGlyphRunSpareLimit = 64u;
struct TextLayoutCacheAccess final
{
    // DrawHostText: the retained layout of `text` in `format` at `rect`'s size, created on a miss, or DrawText.
    static void Draw(ControlHost& host,
                     ID2D1RenderTarget* target,
                     std::wstring_view text,
                     IDWriteTextFormat* format,
                     const D2D1_RECT_F& rect,
                     ID2D1Brush* brush,
                     D2D1_DRAW_TEXT_OPTIONS options) noexcept;
    // The same at a box given as its origin and its size: the size is the key's and the layout's as given, never derived from
    // two positions (a row sliding over fractional positions keeps its resting size).
    static void Draw(ControlHost& host,
                     ID2D1RenderTarget* target,
                     std::wstring_view text,
                     IDWriteTextFormat* format,
                     D2D1_POINT_2F origin,
                     D2D1_SIZE_F size,
                     ID2D1Brush* brush,
                     D2D1_DRAW_TEXT_OPTIONS options) noexcept;

private:
    // Both: `rect` is the box DrawText and the ink use, `width` and `height` the box size the key and the layout use.
    static void DrawBox(ControlHost& host,
                        ID2D1RenderTarget* target,
                        std::wstring_view text,
                        IDWriteTextFormat* format,
                        const D2D1_RECT_F& rect,
                        float width,
                        float height,
                        ID2D1Brush* brush,
                        D2D1_DRAW_TEXT_OPTIONS options) noexcept;
    // The absences of a completed region paint (BeginPaint, below): each place it painted over without drawing the string there.
    static void CountRegionAbsences(ControlHost& host) noexcept;
    // W6.5: empties an entry's ink; captured runs are cleared and kept as a spare for the next capture (ControlHost::
    // _textGlyphRunSpares, at most kTextGlyphRunSpareLimit), or freed beyond that bound.
    static void ReleaseInk(ControlHost& host, ControlHost::RetainedTextLayout& entry) noexcept;
    static void KeepSpare(ControlHost& host, std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter> runs) noexcept;

public:
    // A host paint: nested paints share the outer one's paint and generation. A whole paint starts a generation; a paint of a
    // region only (W4.10), the rectangles `region` in device pixels of the view, starts none. Each outermost paint is a new
    // paint serial, which tells the entries a paint drew from those it did not.
    //
    // Where an entry is (W9.5): each draw records the device pixels of its ink (its box and overhang through the target's
    // transform, snapped outward, clamped to the view) cut to ControlHost::_paintTextBoundPx, where a region paint makes the
    // drawing control paint (PaintExtentAccess::NarrowTextBound), or the whole view with drawnTwice when the target is not the
    // host's own context (a command list, an effect input: its pixels are not known). An entry keeps up to two places. The
    // first draw in a paint renews its places (one place, the draw's) when the paint is whole or every place is gone; otherwise,
    // and for later draws of the same paint, a draw at one of its places is drawn there, a draw elsewhere takes the second place
    // when it has none, and a third place joins the place it enlarges least, which becomes a union (drawnTwice, or a flag for
    // the second place). A place is gone for a region when one of its rectangles encloses it, or when it is not a union and a
    // rectangle meets it: the region was cleared there, and a string still shown there would have been drawn again by the
    // control that paints it. A draw whose ink the bound cuts off entirely (a row in an overscan beyond a viewport, a label
    // leaving a viewport by less than a pixel) shows nothing, so it never moves a place: (a) it keeps the places where the
    // entry's ink was last on screen and only restarts their absences; (b) an entry that has no place takes the visible part of
    // the control drawing it, rounded outward (PaintExtentAccess::PaintingControlPixels): a region that meets it paints that
    // control, which then draws the string or leaves it absent; (c) when that control has no visible part or cannot be mapped
    // (a PageHost in a transition, an undeclared control), the place stays empty: the entry is nowhere, and every completed
    // region paint that does not draw it is an absence. A draw later in the same paint that shows ink places the entry as the
    // first draw would (placeFlags). The cost of (c): an entry in it that is drawn in some frames only can be laid out again.
    //
    // A region paint that painted all its rectangles and whose drawing ended well (RegionCompleted, called after EndDraw; on a
    // window host, RegionPresented, once its present returned S_OK) counts an absence at every place of an entry that is gone and where it did not draw the
    // entry, drops a place at its second absence in a row (the other place, if any, stays), and releases an entry that has no place left
    // (text.textLayoutCacheRegionReleases): a string missing from one frame only keeps its layout, and a string drawn at two
    // places leaves each by region paints of that place, without a whole paint. A draw at a place resets that place's count;
    // a region paint that does not paint over a place neither counts nor resets it (it says nothing about that string there);
    // a whole paint releases what it does not draw, as ever. One that painted nothing (no rectangle) counts nothing, as does
    // one that ended early, whose EndDraw failed or, on a window host, that was not presented. A region paint that turns whole (PaintWhole: ink escape, a cut
    // clip-dependent drawing) starts its generation and a new paint serial there and ends as a whole paint. What still waits
    // for a whole paint: a union of places (a string drawn at three places or more since its places were renewed, or by a
    // target the host does not know) that no single rectangle encloses; that costs a miss later, never a pixel (a miss at the
    // very place a region released it from is counted, text.textLayoutCacheRegionRemisses). The frame verifier's reference
    // paint works on a table of its own (PaintExtentAccess::VerificationScope) and changes none of this.
    static void BeginPaint(ControlHost& host, bool partial = false, std::span<const RECT> region = {}) noexcept;
    static void RegionCompleted(ControlHost& host) noexcept;
    static void PaintWhole(ControlHost& host) noexcept;
    static void EndPaint(ControlHost& host) noexcept;
    // A window host: the region frame that just ended painted every rectangle, its drawing ended well and its present returned
    // S_OK. Its absences are counted now (a region frame not presented counts nothing); the embedded host counts at EndPaint.
    static void RegionPresented(ControlHost& host) noexcept;
    // Returns every layout, string and the table itself.
    static void Release(ControlHost& host) noexcept;
    [[nodiscard]] static size_t Entries(const ControlHost& host) noexcept;
    // Of the live entries, those held as captured glyph runs, their layout released (W6.5).
    [[nodiscard]] static size_t GlyphRunEntries(const ControlHost& host) noexcept;
    // The table's own storage: its entries, their heap strings, their captured glyph runs and the spare run storage
    // (DirectWrite keeps the layouts' storage).
    [[nodiscard]] static uint64_t ResidentBytes(const ControlHost& host) noexcept;
};
// Brackets one host paint of the tree (native render, embedded preparation).
class TextLayoutPaintScope final
{
public:
    explicit TextLayoutPaintScope(ControlHost& host, bool partial = false, std::span<const RECT> region = {}) noexcept : _host(host)
    {
        TextLayoutCacheAccess::BeginPaint(_host, partial, region);
    }
    ~TextLayoutPaintScope()
    {
        TextLayoutCacheAccess::EndPaint(_host);
    }
    // The region paint painted every rectangle of its region.
    void RegionCompleted() noexcept
    {
        TextLayoutCacheAccess::RegionCompleted(_host);
    }
    // The paint repaints the whole view after all.
    void PaintWhole() noexcept
    {
        TextLayoutCacheAccess::PaintWhole(_host);
    }
    TextLayoutPaintScope(const TextLayoutPaintScope&)            = delete;
    TextLayoutPaintScope& operator=(const TextLayoutPaintScope&) = delete;
    TextLayoutPaintScope(TextLayoutPaintScope&&)                 = delete;
    TextLayoutPaintScope& operator=(TextLayoutPaintScope&&)      = delete;

private:
    ControlHost& _host;
};

// Layout invalidation scopes (W6.3; UI_ControlsAndLayout.md, "Layout invalidation scopes"). A host preparation pass enters only
// the controls marked kSubtreePending: the control or one below it holds preparation work (intrinsic layout, a PageHost's page
// bounds, content or visual preparation). Every site that sets such work marks the control and its ancestors; the pass
// clears a control's mark when it enters it and sets it again after the visit while work remains below it.
// A property assignment that affects layout (Affects::Layout) defers its ancestors: the control's own revision moves at
// once, and the control waits in its host's queue. Before the next preparation pass and before any measurement is read, the
// queue is resolved: a control below a FlexPanel whose re-measured result equals, under every constraint the current layout
// consumed from it (its live slots), what its ancestors were given stops there (its ancestors keep their arrangement and their
// live measurements, and lose every other slot); otherwise its parent is invalidated and checked the same way, level by level.
// A queue entry acts only on a control still attached to its own host: once the control moved, its new host's entry (or the
// eager invalidation of the move) owns the deferral.
struct LayoutScopeAccess final
{
    static constexpr uint8_t kSubtreePending  = 1u; // Control::_layoutFlags
    static constexpr uint8_t kMeasureDeferred = 2u; // the control waits in its host's queue
    // The control's latest arrangement did not succeed (it failed or was aborted): a FlexPanel's ApplyLayout sets it before it
    // erases its children's arrangement records and clears it only on success, and a host's preparation sets it for any
    // intrinsic owner whose PrepareIntrinsicLayout failed. While it is set nothing below the control is a cutoff point: the
    // records there come from a pass whose geometry was not applied, and the eager invalidation lays the owner out again
    // on any change below it (Resolve).
    static constexpr uint8_t kArrangementIncomplete = 4u;
    static void SetArrangementIncomplete(const Control& control, bool incomplete) noexcept
    {
        control._layoutFlags =
            static_cast<uint8_t>(incomplete ? control._layoutFlags | kArrangementIncomplete : control._layoutFlags & ~kArrangementIncomplete);
    }
    [[nodiscard]] static bool IsArrangementIncomplete(const Control& control) noexcept
    {
        return (control._layoutFlags & kArrangementIncomplete) != 0u;
    }
    // Detail::InvalidateMeasureForTest.
    static void InvalidateMeasureForTest(Control& control) noexcept
    {
        control.InvalidateMeasure();
    }
    // Queued controls per host; an assignment beyond them invalidates its ancestors at once, as before.
    static constexpr size_t kDeferredMeasureCapacity = 64u;
    // W10.2: a borrowed scheduler's work item of `control` completed. Requests its content (or, `visual`, its visual) preparation
    // and asks for a turn the way a cooperative continuation does: an embedded view gets its preparation request (no paint
    // region, invalidation count or UI Automation mark: what the turn changes marks itself); a window host invalidates for a
    // continuation, as its own frame does when content preparation continues.
    static void ResumeAfterWorkItem(const Control& control, bool visual) noexcept;
    // Marks the control and its ancestors up to the first one already marked.
    static void MarkPending(const Control& control) noexcept
    {
        for (const Control* current = &control; current; current = current->_parent)
        {
            if ((current->_layoutFlags & kSubtreePending) != 0u)
                return;
            current->_layoutFlags = static_cast<uint8_t>(current->_layoutFlags | kSubtreePending);
        }
    }
    [[nodiscard]] static bool IsPending(const Control& control) noexcept
    {
        return (control._layoutFlags & kSubtreePending) != 0u;
    }
    static void ClearPending(const Control& control) noexcept
    {
        control._layoutFlags = static_cast<uint8_t>(control._layoutFlags & ~kSubtreePending);
    }
    // The measure invalidation of an assignment: deferred when the control is attached below an intrinsic owner, eager
    // (Control::InvalidateMeasure) otherwise.
    static void InvalidateMeasureOfAssignment(Control& control) noexcept;
    // Marks a control and its ancestors without calling the host's preparation callback. Returns whether a layout owner is pending.
    [[nodiscard]] static bool MarkMeasureAncestorsPending(Control& first) noexcept;
    // Leaves the queue: the control moved to another host or none, which invalidates its measure eagerly.
    static void Forget(Control& control) noexcept
    {
        control._layoutFlags = static_cast<uint8_t>(control._layoutFlags & ~kMeasureDeferred);
    }
    // Resolves every queued invalidation of `host` (no-op while resolving or when the queue is empty). The cutoff checks run
    // MeasureOverride, which is application code that may change the tree or destroy any control: a caller holds no pointer or
    // reference to a control across it and checks a lifetime first afterwards. Returns whether application code may have run.
    static bool Resolve(ControlHost& host) noexcept;
    // Resolves the queued invalidations of `control` and the controls below it without any check (no cutoff besides a
    // declared size, as the eager invalidation): it runs no application code, so a measure revision read (GetMeasureRevision)
    // stays a plain read. The other entries stay queued.
    static void ResolveBelowWithoutChecks(ControlHost& host, const Control& control) noexcept;
    // Whether `host`'s queue holds `control` or a control below it.
    [[nodiscard]] static bool HasQueuedAtOrBelow(const ControlHost& host, const Control& control) noexcept;
    // One entry taken out of the queue (DxUi.cpp); `check` runs the cutoff check. Returns whether application code may have run.
    static bool PropagateEntry(ControlHost& host, Control& entry, bool check) noexcept;
    // The topmost ancestor of `control` whose latest arrangement did not succeed, or nullptr.
    [[nodiscard]] static const Control* TopmostIncompleteAncestor(const Control& control) noexcept;
    [[nodiscard]] static bool HasQueued(const ControlHost& host) noexcept
    {
        return ! host._deferredMeasures.empty() && ! host._resolvingDeferredMeasures;
    }
    // Whether the cache of `control` holds results for its current revision and context with no slot displaced since it was
    // last emptied; if so, marks it as the snapshot a cutoff check compares with (DxUi.Layout.cpp).
    static bool TakeMeasureSnapshot(const Control& control) noexcept;
    // The cutoff check (DxUi.Layout.cpp). True only when the parent is a tracked consumer, the snapshot is a complete record
    // (no slot displaced, no slot answering a maximum it does not store while the control now depends on the maximum), and
    // every live snapshot slot re-measures to the same result; the ancestors' slots that are not live are then dropped.
    // `measured`: a re-measurement ran (application code may have run; the caller checks lifetimes before it reads anything).
    [[nodiscard]] static bool MeasureUnchanged(Control& control, ControlHost& host, bool& measured) noexcept;
    // A measure-cache slot's consumers byte (Control::MeasureCache::Slot): bits 0-3 name the parent slot whose MeasureOverride
    // read the result; this bit, the parent's latest arrangement.
    static constexpr uint8_t kArrangedConsumer = 0x80u;
    // Whether the parent never reads the control's measure: a child an exact FlexPanel arranges at its explicitSizeDip.
    [[nodiscard]] static bool IsArrangedAtDeclaredSize(const Control& control) noexcept;
    // Whether `parent` reads its children only through Control::Measure within computations that record their reads: exactly
    // FlexPanel. Below any other parent a control is never a cutoff point (W6.3 audit, class 3).
    [[nodiscard]] static bool IsTrackedConsumer(const Control& parent) noexcept;
    // Forgets `bit` in the consumers of every logical child's slots: the computation it names is about to run again.
    static void ForgetConsumer(const Control& consumer, uint8_t bit) noexcept;
    // The ids of the valid slots of `control` that the current layout consumed: all of them when no reader records itself (no
    // parent, or a parent that is not a tracked consumer); otherwise those the parent's latest arrangement read or a live
    // parent slot's MeasureOverride read. `asSnapshot`: the control under check, whose revision already moved past its cache.
    // `prune` drops every valid slot of `control` and its tracked ancestors that is not live: nothing the current layout
    // reads depends on it, and it may hold a result computed from a slot that was not checked.
    static uint8_t LiveSlots(Control& control, bool asSnapshot, bool prune) noexcept;
    // The measure count a FlexPanel or FormField reports through DebugGetMeasureCount, or nullptr: the Debug verification
    // restores it, so its whole layout stays invisible to the tests that count (DxUi.Layout.cpp).
    [[nodiscard]] static uint64_t* DebugMeasureCount(Control& control) noexcept;
    // What an owner derived from its last layout besides its children's bounds, which the Debug verification sets aside
    // before its fresh pass (FormPanel's column memo, keyed by revision, would otherwise survive it), compares with that
    // pass's (a FlexPanel's content size and overflow) and restores.
    struct DebugDerivedLayout final
    {
        bool flex = false;
        D2D1_SIZE_F content{};
        bool overflow                 = false;
        bool form                     = false;
        uint64_t columnRevision       = 0u;
        uint64_t columnTypography     = 0u;
        const ControlHost* columnHost = nullptr;
        float columnContextWidth      = -1.0f;
        float columnOriginLeft        = 0.0f;
        float measuredColumnWidth     = 0.0f;
    };
    static void DebugSetDerivedLayoutAside(Control& control, DebugDerivedLayout& saved) noexcept;
    // Restores it; returns whether the fresh pass derived a different FlexPanel content size or overflow.
    [[nodiscard]] static bool DebugRestoreDerivedLayout(Control& control, const DebugDerivedLayout& saved) noexcept;
    // The slots of `saved` (the control's cache after the pruned pass) that are servable now, at the control's current
    // revision and context, and differ from a measurement at their constraints with the fresh caches in place. A slot whose fresh
    // measurement fails is not compared and sets `unverified`; `warn` reports each difference through the diagnostics sink.
    [[nodiscard]] static uint64_t DebugStaleSlots(
        Control& control, const Control::MeasureCache* saved, ControlHost& host, bool warn, bool& unverified) noexcept;
};
// Unseen motion (W3.4; Specs/Rendering/Rendering_Win32Host.md, "Unseen motion"). A library control asks for the ticks of its
// pure visual motion here instead of RequestAnimation: a transition names when it settles, a loop kMotionLoop. Motion that
// cannot be seen (its control or an ancestor hidden, or its painted extent outside every viewport clip above it and the
// view) costs no frame: a transition is ticked once at its settle time, a loop not at all, and both are ticked before the
// frame that shows them again. Only a Tick that changes pixels and runs no application code may take the tag; a class
// outside the library (a derived control may override Tick) is asked plain ticks.
inline constexpr uint64_t kMotionLoop = UINT64_MAX;
struct MotionScheduleAccess final
{
    static void Request(ControlHost& host, const Control& control, uint64_t settleTickMs) noexcept;
    // Request's frames for motion that may loop and settle at once (W5.2: a looping field beside a finite one): held while
    // unseen, a held control wakes once at settleTickMs (0: none, a loop alone wakes nothing), loop or not, as the host keeps
    // a loop together with a settle time.
    static void RequestMotion(ControlHost& host, const Control& control, bool loop, uint64_t settleTickMs) noexcept;
    // One tick at dueTickMs for motion that waits between frames (W5.2: a steps curve between its jumps), tagged as Request's
    // frames are: held while unseen (a held control wakes once at settleTickMs, none when it is 0). A class that does not
    // state its motion is asked a plain deadline (RequestAnimationAt). Either way the control's earlier deadline, if it has
    // one, is kept: a wake that comes early is harmless (the Tick computes the next one from all its fields), a late one
    // paints a jump late.
    static void RequestAt(ControlHost& host, const Control& control, uint64_t dueTickMs, bool loop, uint64_t settleTickMs) noexcept;
    // One tick on the next frame for a motion block whose fields all rest (W5.4 review A, M-A1: a block is freed only in its
    // control's Tick, so a change that lands it outside Tick asks for that tick). A control that already has a motion request
    // keeps its tags and gains the tick (W5.4 fixes 2, L3); anything else asks one plain tick. A hidden control's request is
    // held and served once the control is shown.
    static void RequestOnce(ControlHost& host, const Control& control) noexcept;
    // What a control's motion is now, as the control itself states it (W3.4): whether it loops, and when the transition
    // in flight settles (0: none). Only the exact tagged library classes state it (ProgressBar, Slider, ThroughputGraph,
    // PageIndicator, TabControl, the Button family, Tree, Grid); false for anything else, a derived class included, whose requests stay plain, except the one
    // class a test registers with Detail::SetMotionStateForTest (diagnostics builds). The frame
    // schedule asks it when a Tick asks for more (a wake's put-back, the compatibility whole-tree walk), so a held request
    // stays held and a later transition gets its own settle time.
    struct Facts final
    {
        bool loop             = false;
        uint64_t settleTickMs = 0u;
    };
    [[nodiscard]] static bool State(const ControlHost& host, const Control& control, Facts& facts) noexcept;
    // A Tree's motion (chevrons, expansion slide, scrollbar), landing when the last of them settles.
    static void RequestTree(ControlHost& host, const Tree& tree) noexcept;
    // Whether the control's own painted extent, mapped through its ancestors, meets the view. Unknown means seen: an
    // undeclared control or ancestor, an unbounded reach, a page in transition, an unresolved control or a view of no size.
    // Independent of the paint-region switch, which changes painting only. Always true in the oracle's fresh scene
    // (IsFreshPreparationForTest), which so ticks motion all along.
    [[nodiscard]] static bool IsSeen(const ControlHost& host, const Control& control) noexcept;
    [[nodiscard]] static bool IsTickableAndSeen(const ControlHost& host, const Control& control) noexcept
    {
        return host.IsControlTickable(control) && IsSeen(host, control);
    }
    // Before a frame paints, after its layout: ticks the motion shown again since the last test (ControlHost::
    // CatchUpShownMotion) and lays out once more, never twice, if a catch-up Tick left layout pending.
    enum class CatchUpResult : uint8_t
    {
        Ready,         // paint
        LayoutPending, // the repeated layout did not complete: handled as the frame's own layout would be
        HostGone,      // the host was destroyed or detached by a Tick: touch nothing
    };
    [[nodiscard]] static CatchUpResult CatchUp(ControlHost& host, bool* ticked = nullptr) noexcept;
};
namespace Detail
{
// Test seam (the oracle's negative control): while set, frames do not catch up motion shown again, which then shows one frame
// late. Thread-local; declared here only, set by tests alone.
void SetMotionCatchUpDisabledForTest(bool disabled) noexcept;
[[nodiscard]] bool IsMotionCatchUpDisabledForTest() noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Test seam (W5.4, the oracle's negative control): the one class outside the library that states its motion, exactly that
// type, so a test control whose picture only its own Tick advances is held while unseen and caught up like a library class.
// Consulted only when no library class matched. Thread-local; a null type clears it; set by tests alone.
using MotionStateForTestFn = void (*)(const ControlHost& host, const Control& control, bool& loop, uint64_t& settleTickMs) noexcept;
void SetMotionStateForTest(const std::type_info* type, MotionStateForTestFn state) noexcept;
// Test seam (W5.15, the gallery capture): `expander` paints its reveal at `progress` (clamped to [0, 1]: the content clipped
// to that share of its height and faded by it, the chevron turned by it) whatever its motion, which reduced motion lands at
// once. Only paint reads it; the state, layout, hit test and ticks are unchanged. Thread-local; the pointer is compared, never
// read; nullopt clears it. Set by the gallery alone, cleared by a scope exit there.
void SetExpanderRevealFrozenForTest(const Expander* expander, std::optional<float> progress) noexcept;
#endif
// W10.2: a library control's PrepareContent returns this success code while a work item of the host's borrowed scheduler holds
// its preparation. The host records the control as waiting (Control::ContentPreparationState::Waiting): the pass is not
// prepared and asks for no turn; the item's completion requests the control's next preparation. Never public.
inline constexpr HRESULT kContentPreparationWaiting = MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x0210);
} // namespace Detail

// Painted extent, paint region and culling (W4.10; Core_PerformanceAndResources.md, "Paint region"; UI_ControlsAndLayout.md,
// "Painted extent"). A control's painted extent is its bounds plus its reach (Control::GetPaintOverhang); a panel's also covers
// its visible descendants, except a ScrollPanel's, whose Paint clips its content to its own bounds. The extent is trusted only
// for a declared control (a library class exactly, or a class that called DeclarePaintOverhang); anything undeclared, an
// unbounded reach, a page transition, or text whose ink escaped its control makes the extent unbounded, and an invalidation of
// an unbounded extent repaints the whole view.
enum class PaintKind : uint8_t
{
    Unresolved = 0u, // not attached
    Plain,           // derives from no library class: reach 0 by default
    Library,         // any other library control: the focus ring's reach
    Panel,
    ScrollPanel,
    PopupLayer,
    PageHost,
    ComboBox,
};
// The reach of every library control: PaintFocusRing strokes a 2 DIP ring 2 DIP outside the control, 3 DIP in all.
inline constexpr float kLibraryPaintReachDip = 3.0f;
inline void ControlModelQueryAccess::RequestIntrinsicLayoutOfTree(Control& control) noexcept
{
    ControlHost* const host = control._host;
    const auto lifetime     = control.GetLifetimeToken();
    const auto current      = [&]() noexcept { return ! lifetime.expired() && control._host == host; };
    if (control._intrinsicLayoutEnabled)
    {
        // The enclosing resource operation already owns the repaint. Mark layout without a synchronous wake for each control.
        control._intrinsicAllocationRetryUsed = false;
        control._intrinsicLayoutPending       = true;
        LayoutScopeAccess::MarkPending(control);
        if (host)
            host->_pendingStages.intrinsic = true;
    }
    const size_t budget = control.GetLogicalChildCount();
    for (size_t index = 0u; index < budget && current(); ++index)
    {
        const size_t count = control.GetLogicalChildCount();
        if (! current() || index >= count)
            return;
        Control* const child = control.GetLogicalChild(index);
        if (! current())
            return;
        if (child)
            RequestIntrinsicLayoutOfTree(*child);
    }
}

// Render effects (W5.3; UI_ControlsAndLayout.md, "Render effects"): a control's transform, opacity and clip, kept in its side
// state (Control::RenderEffects, DxUi.RenderEffects.h) only once it set one. Every query here starts with Has, a null test,
// so a control without effects pays that alone. The effects are read at the host's animation clock: the paint, the paint
// region, the cull, hit testing and UI Automation all see the same values in one frame.
struct RenderEffectsAccess final
{
    [[nodiscard]] static bool Has(const Control& control) noexcept
    {
        return control._sideState && control._sideState->effects;
    }
    // The effects at one instant, in the coordinates the control's parent draws it in: `matrix` (about the centre of its
    // bounds), its opacity and its clip (in the same coordinates, the control's bounds origin added).
    struct Sample final
    {
        D2D1_MATRIX_3X2_F matrix = D2D1::Matrix3x2F::Identity();
        bool transformed         = false; // matrix is not the identity
        bool invertible          = true;  // a non-invertible transform paints and hits nothing
        float opacity            = 1.0f;
        bool clip                = false;
        D2D1_ROUNDED_RECT clipRect{};
    };
    // At the clock of the control's host (its targets when it has none, where every effect is at rest).
    [[nodiscard]] static Sample Current(const Control& control) noexcept;
    [[nodiscard]] static Sample SampleAt(const Control& control, uint64_t nowUs) noexcept;
    // `rect` from the control's own coordinates (its bounds' space, as its Paint draws) to its parent's, under `sample`: cut
    // by the clip, then the box of the transformed rectangle; empty at opacity 0 or under a non-invertible transform. The
    // overlay pass (`overlay`) follows the transform alone. No-op without effects.
    static void Apply(const Sample& sample, bool overlay, D2D1_RECT_F& rect) noexcept;
    static void Apply(const Control& control, bool overlay, D2D1_RECT_F& rect) noexcept
    {
        if (Has(control))
            Apply(Current(control), overlay, rect);
    }
    // As Apply, by the transform and the clip alone: what the unseen-motion schedule tests (MotionScheduleAccess::IsSeen). An
    // opacity never holds motion: a fade routes no hit change, so a subtree fading in from 0 would stay held while it shows.
    // Nor does a non-invertible transform that is moving (a scale from 0), whose own frames would be held with it.
    static void ApplyGeometry(const Control& control, bool overlay, D2D1_RECT_F& rect) noexcept;
    // Hit testing through the effects: the point is mapped by the inverse transform, then tested against the clip (the overlay
    // pass: the transform alone); a miss is nullptr. Without effects, the control's own HitTest unchanged.
    [[nodiscard]] static Control* HitTest(Control& control, D2D1_POINT_2F point);
    [[nodiscard]] static Control* HitTestOverlay(Control& control, D2D1_POINT_2F point);
    // True while any control of the process holds render effects: without any, nothing below walks or maps.
    [[nodiscard]] static bool AnyAlive() noexcept;
    // A pointer position for `target` (W5.3): `point` in the coordinates of `above`'s content (nullptr: the host's), mapped
    // through the inverse transforms of every control from below `above` down to and including `target`, outermost first,
    // into the target's own untransformed coordinates. Clips are not tested (a captured control gets positions outside it).
    // False when a transform on the way is singular: deliver nothing. No walk while no control has effects.
    [[nodiscard]] static bool MapPointInto(const Control& target, D2D1_POINT_2F& point, const Control* above = nullptr) noexcept;
    [[nodiscard]] static bool MapPointDown(const Control& control, const Control* above, D2D1_POINT_2F& point) noexcept;
    // The dispatch sites' form of MapPointInto: the position for `target` (the point itself without a target), or none.
    [[nodiscard]] static std::optional<D2D1_POINT_2F> PointFor(const Control* target, D2D1_POINT_2F point, const Control* above = nullptr) noexcept
    {
        if (target && ! MapPointInto(*target, point, above))
            return std::nullopt;
        return point;
    }
    // The anchors' mapping (caret, composition, text extents, tooltip, popup, context menu): from the control's own coordinates
    // (its bounds' space, where its positions are delivered) to the host's as shown. Outermost last: the control's transform,
    // then for each ancestor the scroll offset a ScrollPanel applies to its content and the ancestor's transform, as its paint
    // draws them (clips and opacities ignored). Without effects, the scroll offsets alone. A PageHost transition is not mapped.
    [[nodiscard]] static D2D1_MATRIX_3X2_F ToHost(const Control& control) noexcept;
    [[nodiscard]] static D2D1_POINT_2F MapPointOut(const Control& control, D2D1_POINT_2F point) noexcept;
    // The box of `rect` under ToHost.
    [[nodiscard]] static D2D1_RECT_F MapRectOut(const Control& control, const D2D1_RECT_F& rect) noexcept;
    // The inverse: a point or a rectangle (its box) of the host in the control's own coordinates; unchanged when the mapping
    // is singular (nothing of the control is shown).
    [[nodiscard]] static D2D1_POINT_2F MapPointIn(const Control& control, D2D1_POINT_2F point) noexcept;
    [[nodiscard]] static D2D1_RECT_F MapRectIn(const Control& control, const D2D1_RECT_F& rect) noexcept;
    // The exact inverse of MapPointOut: none when the mapping is singular (nothing of the control is shown, no point of it).
    [[nodiscard]] static std::optional<D2D1_POINT_2F> TryMapPointIn(const Control& control, D2D1_POINT_2F point) noexcept;
    // The box of `rect` under `transform`: exact while `transform` is a translation (an inverted rectangle stays inverted),
    // else the box of its four transformed corners. The one rectangle mapping of the anchors and of UI Automation's scopes.
    [[nodiscard]] static D2D1_RECT_F BoxOf(const D2D1_RECT_F& rect, const D2D1_MATRIX_3X2_F& transform) noexcept;
    // What one paint of the control pushed on the device context (PaintExtentAccess::PaintingScope, OverlayScope).
    struct Pushed final
    {
        D2D1_MATRIX_3X2_F outerTransform{};
        D2D1_RECT_F outerClip{};
        // W5.13: the host's device-scale state before this push entered it (restored by Pop; ControlHost::_deviceScaleContext;
        // the DPI Pop puts back is the state's own).
        const ID2D1DeviceContext* outerDeviceScaleContext = nullptr;
        float outerDeviceScaleDpi                         = 0.0f;
        float outerDeviceScale                            = 0.0f;
        const ControlHost* outerDeviceScaleHost           = nullptr; // the thread's host in the state before (round 4a)
        bool outerClipBounded                             = false;
        bool transform                                    = false; // the world transform was set
        bool dpi                                          = false; // entered the device-scale state: DPI 96, the pixel scale in the world transform (W5.13)
        bool axisClip                                     = false; // PushAxisAlignedClip
        bool layer                                        = false; // PushLayer (opacity, a rounded or rotated clip)
        bool clipNarrowed                                 = false; // the cull clip was narrowed to the clip
        bool skip                                         = false; // opacity 0 or a non-invertible transform: nothing of the subtree is painted
    };
    // Pushes the control's effects before its Paint (`overlay`: its PaintOverlay, the transform alone): the world transform,
    // then a rectangular clip (PushAxisAlignedClip) or, for a rounded clip or one the world transform rotates, the clip's
    // geometry as the mask of the layer, and the opacity as that layer's (PushLayer with no layer object: no CreateLayer). A
    // skipped paint pushes an empty clip, so a caller that paints anyway draws nothing.
    static void Push(ControlHost& host, const Control& control, bool overlay, Pushed& pushed) noexcept;
    // Push of a given sample (W5.5: the control's effects composed with its panel's layout glide); a control without effects
    // may be pushed so. Push is PushSample of Current(control).
    static void PushSample(ControlHost& host, const Control& control, const Sample& sample, bool overlay, Pushed& pushed) noexcept;
    // `effects` (the control's own sample, or none) followed by `glide`: the matrices composed, the opacities multiplied, the clip
    // of `effects` kept.
    [[nodiscard]] static Sample Compose(const Sample& effects, const Sample& glide) noexcept;
    static void Pop(ControlHost& host, const Pushed& pushed) noexcept;
    // The host's frame schedule ticks a control through this: its Tick, then its effects' frame (AdvanceAnimatedRouting).
    // Without effects, exactly control.Tick.
    static bool Tick(Control& control, ControlHost& host, uint64_t nowTickMs);
    // Folds the effects' motion into what the control states to the unseen-motion schedule (MotionScheduleAccess::State).
    static void StateMotion(const Control& control, bool& loop, uint64_t& settleTickMs) noexcept;
    // DxUi.RenderEffects.cpp: the storage, allocated in the side state on first use; the step every change starts with (the
    // subtree's extent under the effects of the frame on screen joins the region, the parent's cached extent is stale); and
    // one assignment.
    [[nodiscard]] static Control::RenderEffects& Ensure(Control& control) noexcept;
    static void NoteShownExtent(Control& control, Control::RenderEffects& effects) noexcept;
    template <typename Field, typename Target>
    static void Assign(Control& control,
                       Control::RenderEffects& effects,
                       Field& field,
                       const Target& target,
                       PropertyMotion motion,
                       MotionClass moved,
                       Control::Affects affects) noexcept;
};

struct PaintExtentAccess final
{
    static constexpr uint8_t kDeclared   = 1u; // Control::_paintFlags: the extent is trusted
    static constexpr uint8_t kInkEscaped = 2u; // the last paint drew text beyond bounds plus reach
    // A library control whose Paint draws all its text under an axis-aligned clip inside its bounds (Tree, Grid, TextField,
    // ComboBox, RichTextEditor, TabControl's headers): its text cannot escape, so its ink is not checked.
    static constexpr uint8_t kClipsText = 4u;
    // A library control whose Paint draws the hover of a control inside it (TagPicker draws its field's frame from its inner
    // ComboBox's hover): a hover change below it adds its own extent too (AddHoverChange).
    static constexpr uint8_t kPaintsInnerHover = 8u;
    // The control has painted since it joined its host (W5.4): set by a PaintingScope outside the frame verifier's reference
    // paint, cleared when its host changes. A state set before it lands at once (AssignAnimated, Button::MoveMotion).
    static constexpr uint8_t kPainted = 16u;
#if defined(_DEBUG)
    // Debug builds only: a paint drew a shape beyond bounds plus reach, and the developer was told (NoteShape). It stays through
    // paints inside the same bounds (a control outside only while hovered) and goes at a paint inside other ones.
    static constexpr uint8_t kShapesOutside = 32u;
    // Debug builds only: the bounds changed since the developer was told.
    static constexpr uint8_t kBoundsChanged = 64u;
#endif
    [[nodiscard]] static bool HasPainted(const Control& control) noexcept
    {
        return (control._paintFlags & kPainted) != 0u;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    // Tests only: a control on a host that paints nothing (a windowless WindowHost) counts as painted, so its state changes move.
    static void MarkPaintedForTest(const Control& control) noexcept
    {
        control._paintFlags = static_cast<uint8_t>(control._paintFlags | kPainted);
    }
    // Tests only: the region the host's next frame repaints, in device pixels of the view: the box around its rectangles and
    // the sum of their areas; `full` when the frame repaints the whole view.
    struct PendingRegion final
    {
        RECT box{};
        uint64_t pixels = 0u;
        bool full       = false;
    };
    [[nodiscard]] static PendingRegion PendingRegionForTest(const ControlHost& host) noexcept
    {
        PendingRegion region{};
        region.full = host._paintRegion.full;
        for (size_t index = 0u; index < host._paintRegion.count; ++index)
        {
            const RECT& rect = host._paintRegion.rects[index];
            region.pixels += static_cast<uint64_t>(rect.right - rect.left) * static_cast<uint64_t>(rect.bottom - rect.top);
            region.box = index == 0u ? rect
                                     : RECT{(std::min)(region.box.left, rect.left),
                                            (std::min)(region.box.top, rect.top),
                                            (std::max)(region.box.right, rect.right),
                                            (std::max)(region.box.bottom, rect.bottom)};
        }
        return region;
    }
#endif
    // Resolves kind and declaration when a control joins a host (PropagateHost).
    static void Resolve(Control& control) noexcept;
    [[nodiscard]] static bool IsDeclared(const Control& control) noexcept
    {
        return (control._paintFlags & kDeclared) != 0u;
    }
    [[nodiscard]] static PaintKind Kind(const Control& control) noexcept
    {
        return static_cast<PaintKind>(control._paintKind);
    }
    // The control's own extent (bounds plus reach) in its coordinates; false when unbounded or undeclared.
    [[nodiscard]] static bool OwnExtent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept;
    // What the control, painted after a connected element, covers of it (W5.6): its bounds, grown only by an overhang its
    // class declared itself (DeclarePaintOverhang); for a panel (Panel and its kinds, ScrollPanel, PopupLayer, PageHost at
    // rest) also what its visible descendants cover, a ScrollPanel's cut to its viewport. False when a reach is unbounded.
    [[nodiscard]] static bool CoverOverSibling(const ControlHost& host, const Control& control, D2D1_RECT_F& cover) noexcept;
    // CoverOverSibling's walk: adds what `control` and its subtree cover, moved up by `shift` and cut to `clip` (none when
    // null), to `cover` (`any`: whether it holds anything yet).
    [[nodiscard]] static bool AddSubtreeCover(
        const ControlHost& host, const Control& control, float shift, const D2D1_RECT_F* clip, D2D1_RECT_F& cover, bool& any) noexcept;
    // The extent of the control and what it paints below it, in the coordinates its parent draws it in: its local extent under
    // its render effects (W5.3); false when unbounded.
    [[nodiscard]] static bool Extent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept;
    // The same before the control's own render effects, in its own coordinates (a panel's cached subtree extent).
    [[nodiscard]] static bool LocalExtent(const ControlHost& host, const Control& control, D2D1_RECT_F& extent) noexcept;
    // W5.3: a PopupLayer, or a panel whose subtree holds one (read after LocalExtent): its subtree extent is mapped as overlay
    // content, which no clip or opacity of the effects above it cuts.
    [[nodiscard]] static bool HoldsOverlay(const Control& control) noexcept;
    // W5.3: a point outside the panel's bounds may still hit a descendant its render effects (its own or a descendant's) draw
    // there: true when the subtree holds effects and the point lies in its subtree extent (or that extent is unbounded).
    // False at once while no control of the process has effects.
    [[nodiscard]] static bool ChildrenMayHitOutside(const Panel& panel, D2D1_POINT_2F point) noexcept;
    // W5.3: the control's subtree extent under its render effects sampled at `nowUs` (the instant of the frame on screen),
    // mapped to the view and added to the region (or the region marked full). Requests no frame.
    static void AddEffectExtentAt(ControlHost& host, const Control& control, uint64_t nowUs) noexcept;
    // The extent mapped through its ancestors to DIPs of the view and clipped to it; false when the whole view must repaint.
    // An empty result (scrolled out, off the view) adds nothing.
    [[nodiscard]] static bool ViewExtent(const ControlHost& host, const Control& control, bool subtree, D2D1_RECT_F& extent) noexcept;
    // Maps `rect` from the coordinates `ancestor`'s children are drawn in to DIPs of the view, through `ancestor` and every
    // control above it (scroll offsets, viewports unless `overlay`), clipped to the view; false when the whole view must repaint.
    // `geometryOnly`: the ancestors' render effects by their transform and clip alone (RenderEffectsAccess::ApplyGeometry).
    [[nodiscard]] static bool MapToView(const ControlHost& host, const Control* ancestor, bool overlay, D2D1_RECT_F& rect, bool geometryOnly = false) noexcept;
    // The control's painted extent may have changed (bounds, visibility, reach, ink escape): its ancestors' cached extents are
    // stale. Walks up to the first one already stale.
    static void ExtentChanged(const Control& control) noexcept;
    // Adds the control's view extent to its host's region, or marks the region full. Requests no frame.
    static void AddToRegion(ControlHost& host, const Control& control, bool subtree) noexcept;
    // The attributed invalidation: AddToRegion, then a frame request.
    static void Invalidate(ControlHost& host, const Control& control) noexcept;
    // A blink flip of an editor's caret (W4.7): adds only `inkDip` (the caret's ink in `control`'s coordinates) to the region and
    // requests a frame. Falls back to Invalidate where the ink cannot be trusted: a control that is not a library editor whose
    // text cannot escape (`kClipsText`), an unbounded or undeclared extent (an open ComboBox popup), regions switched off.
    static void InvalidateInk(ControlHost& host, const Control& control, const D2D1_RECT_F& inkDip) noexcept;
    // InvalidateInk for a library control whose Paint keeps everything a change draws inside `inkDip` itself, whatever its
    // class's text flag: the Expander's header (DxUi.Expander.cpp, where it is defined). The same fallbacks otherwise.
    static void InvalidateOwnInk(ControlHost& host, const Control& control, const D2D1_RECT_F& inkDip) noexcept;
    // Hover moved onto or off `control` (it and what it paints below it), and every ancestor that paints the hover of a
    // control inside it (kPaintsInnerHover). Requests no frame.
    static void AddHoverChange(ControlHost& host, const Control& control) noexcept;
    // Requests the region frame that paints a hover change added with AddHoverChange, for a hover a control tracks below the
    // host's own hovered control (a ScrollPanel's inner hover, W5.12): the host's hover did not change, so it asks for none.
    // Hover is drawn, never published: the invalidation is attested.
    static void RequestHoverFrame(ControlHost& host) noexcept;
    // A ScrollPanel's offset moved from `previousOffset`: the overlay content below it (drawn through no viewport) moved with
    // it, so its extent at the old and the new offset joins the region, and the panels above extend again.
    static void ScrollMoved(const ScrollPanel& panel, float previousOffset) noexcept;
    // The scale from DIPs to device pixels of the paint region and the cull: the embedded host's own float DPI (not the integer
    // GetDpi() rounds it to), the window host's DPI otherwise.
    [[nodiscard]] static float PixelScale(const ControlHost& host) noexcept;
    // W5.13 round 4a: PixelScale of the host whose context `target` is while that context is painted at device scale (the host
    // whose RenderEffectsAccess::Push entered the state last on this thread, its state not suspended); 0 for any other target,
    // whose DPI is then the surface's. For a drawing helper handed a context and no host (DrawButtonChrome).
    [[nodiscard]] static float TargetPixelScale(const ID2D1RenderTarget& target) noexcept;
    // A world transform read from the host's device context, as a map to the view's DIPs. Under a translated subtree painted at
    // 96 DPI with the pixel scale in the world transform (RenderEffectsAccess::Push, W5.13), the world maps to device pixels:
    // this takes the kept scale back out (ControlHost::_deviceScaleContext, the host's current context only). Unchanged
    // everywhere else. Every function here that takes a world transform applies it.
    [[nodiscard]] static D2D1_MATRIX_3X2_F DipWorld(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform) noexcept;
    // For its lifetime, a subtree painted at device scale (DipWorld) is painted at exactly the DPI the context had before, with
    // its world in DIPs again and the state suspended, as without it: the popup material and transient surfaces and a
    // PageHost's transition, whose bitmaps, blurs, shadow masks and snapping read the context's DPI and an identity or
    // translation world. Nothing anywhere else.
    class HostScaleScope final
    {
    public:
        explicit HostScaleScope(ControlHost& host) noexcept;
        ~HostScaleScope();
        HostScaleScope(const HostScaleScope&)            = delete;
        HostScaleScope& operator=(const HostScaleScope&) = delete;
        HostScaleScope(HostScaleScope&&)                 = delete;
        HostScaleScope& operator=(HostScaleScope&&)      = delete;
        // The scale the state it suspended kept (device pixels per DIP), 0 when it suspended nothing (W5.13 round 4a).
        [[nodiscard]] float SuspendedScale() const noexcept
        {
            return _host ? _scale : 0.0f;
        }

    private:
        ControlHost* _host      = nullptr; // set while the scope suspended the state
        ID2D1DeviceContext* _dc = nullptr;
        D2D1_MATRIX_3X2_F _world{};
        float _dpi   = 0.0f;
        float _scale = 0.0f;
    };
    // `rect` (world space under `transform`, which must not rotate or skew) grown to the device pixels it touches, in world
    // space again: an aliased axis-aligned clip to it keeps exactly those pixels.
    [[nodiscard]] static D2D1_RECT_F SnapOutward(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept;
    // Adds a rectangle in DIPs of the view.
    static void AddDip(ControlHost& host, const D2D1_RECT_F& rectDip) noexcept;
    // Adds a rectangle in device pixels of the view, clamped to it (a window's update region, W4.9).
    static void AddPx(const ControlHost& host, const RECT& rectPx) noexcept;
    // The device pixels of the view that `inkDip` (world space under `transform`) touches, clamped to the view: where a retained
    // string's ink is (W9.5, TextLayoutCacheAccess). Empty when it lies outside the view.
    [[nodiscard]] static RECT InkPixels(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& inkDip) noexcept;
    // W4.9, clip-dependent drawings (ControlHost::_clipDependentExtents): a library drawing whose pixels depend on the paint clip
    // (an effect drawn for each paint) declares it as it draws, with its output bounds in the current world space under
    // `transform`. Each region rectangle that meets a recorded drawing grows to it before the frame takes its region; a frame
    // paints its region rectangles inside SetPaintArea (nullptr: a whole frame, which records them afresh).
    static void NoteClipDependentDraw(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& boundsDip) noexcept;
    static void GrowRegionForClipDependentDraws(const ControlHost& host) noexcept;
    static void SetPaintArea(ControlHost& host, const RECT* areaPx) noexcept;
    static void MarkFull(const ControlHost& host) noexcept;
    // Culling: whether `extent` (in the current world space of `dc`) misses the paint clip.
    [[nodiscard]] static bool MissesClip(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& extent) noexcept;
    // W10.1 slice E: whether this paint leaves out part of what can be seen of `control`, whose bounds are `rect` (world space under
    // `transform`): a paint of one rectangle of a region frame that does not cover the control's visible part, the part its
    // ancestors' clips (ScrollPanel viewports, render-effect clips) and the view leave of it, mapped and snapped to device
    // pixels as the control's own invalidation is. A paint whose clip holds all of `rect`, or whose region rectangle encloses
    // that visible part, paints all of it that can be seen. False for a whole frame, with regions off and in a verifier's
    // reference paint; true when the visible part cannot be mapped (an ancestor that did not declare its extent).
    [[nodiscard]] static bool PaintsPartOf(const ControlHost& host,
                                           const Control& control,
                                           const D2D1_MATRIX_3X2_F& transform,
                                           const D2D1_RECT_F& rect) noexcept;
    // Whether every device pixel of the clip lies wholly inside `rect` (world space): an inner clip to it changes nothing.
    [[nodiscard]] static bool ClipEnclosedBy(const ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept;
    // Narrows the paint clip to `rect` (world space); the caller restores the previous clip.
    static void IntersectClip(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept;
    // Ink escape: text drawn while `control` paints, at `inkDip` in its coordinates.
    static void NoteTextInk(ControlHost& host, const D2D1_RECT_F& inkDip) noexcept;
    static void NoteTextInk(ControlHost& host, IDWriteTextLayout* layout, D2D1_POINT_2F origin) noexcept;
    // Text whose ink the host cannot know (DrawText without a layout) counts as escaping.
    static void NoteUnknownTextInk(ControlHost& host) noexcept;
#if defined(_DEBUG)
    // Debug builds only: a shape drawn while a control paints, its box `boxDip` (a stroke's half width included) under the
    // context's transform now. Where a control with a bounded limit drew outside it, the end of its PaintingScope tells the
    // developer once (DeliverPaintOutsideReport, DxUi.cpp). It changes nothing a paint, a region or the ink escape reads.
    static void NoteShape(ControlHost& host, D2D1_RECT_F boxDip) noexcept;
    [[nodiscard]] static const Control* ParentOf(const Control& control) noexcept
    {
        return control._parent;
    }
    struct PaintingScope;
    // Where a mark goes, in DIPs of the view: `rect` (the control's coordinates) under its effects and its ancestors', cut to
    // their viewports and the view; through `world` where an ancestor declared no extent (null: not known). False when the control
    // is not shown, and below a PageHost in transition. A child that glides to its place in a panel is placed where it ends.
    [[nodiscard]] static bool PaintMarkPlace(const ControlHost& host, const Control& control, const D2D1_MATRIX_3X2_F* world, D2D1_RECT_F& rect) noexcept;
    // The marks over the controls reported (ControlHost::_paintMarks). At a frame's start, after layout and before it takes its
    // region: drops the marks whose control is gone, places the others again and marks the region full when one changed.
    static void RefreshPaintMarks(ControlHost& host) noexcept;
    // Draws them, last in the frame, from what the host keeps: it reads no control. The frame verifier's reference paint draws
    // them too, unchanged, as the frame it is compared with did.
    static void DrawPaintMarks(ControlHost& host) noexcept;
    // Whether the paint under way changed what the marks show: a region frame then repaints the view whole.
    [[nodiscard]] static bool PaintMarksChanged(const ControlHost& host) noexcept;
    // A frame that is shown was painted whole: its marks are the ones on screen.
    static void PaintMarksShown(ControlHost& host) noexcept;
    // Tests: how many marks the last frame drew, and the line of text of a control's mark (empty: it has none).
    [[nodiscard]] static size_t PaintMarkCount(const ControlHost& host) noexcept;
    [[nodiscard]] static std::wstring_view PaintMarkLabel(const ControlHost& host, const Control& control) noexcept;
    // A paint of `control` ended: it is outside its bounds (`drawn`: the box of its shapes; `world`: the transform it painted
    // under, null for a paint on another context than the frame's) or inside them (null). `told`: with a message, whose numbers the label takes.
    static void NotePaintMark(ControlHost& host, const Control& control, const D2D1_RECT_F* drawn, const D2D1_MATRIX_3X2_F* world, bool told) noexcept;
    // For its lifetime the shapes noted are cut to `rectDip`: a control draws them under a clip of its own.
    class ShapeClipScope final
    {
    public:
        ShapeClipScope(const ControlHost& host, const D2D1_RECT_F& rectDip) noexcept;
        ~ShapeClipScope();
        ShapeClipScope(const ShapeClipScope&)            = delete;
        ShapeClipScope& operator=(const ShapeClipScope&) = delete;
        ShapeClipScope(ShapeClipScope&&)                 = delete;
        ShapeClipScope& operator=(ShapeClipScope&&)      = delete;

    private:
        const PaintingScope* _painting = nullptr;
        D2D1_RECT_F _outer{};
    };
#endif
    // The registry row of Panel::_paintExtent (DxUi.RetainedCaches.cpp).
    [[nodiscard]] static size_t CachedExtents(const Control& control) noexcept;
    static void DropCachedExtent(Control& control) noexcept;
    // Restores the paint clip when it ends.
    struct ClipScope final
    {
        explicit ClipScope(ControlHost& host) noexcept;
        ~ClipScope();
        ClipScope(const ClipScope&)            = delete;
        ClipScope& operator=(const ClipScope&) = delete;
        ControlHost& host;
        D2D1_RECT_F clip{};
        RECT textBound{};
        bool bounded = false;
    };
    // Narrows ControlHost::_paintTextBoundPx to `rect` (world space under `transform`): a ScrollPanel's viewport, a clipping
    // control's own extent. The caller's ClipScope or PaintingScope restores it.
    static void NarrowTextBound(ControlHost& host, const D2D1_MATRIX_3X2_F& transform, const D2D1_RECT_F& rect) noexcept;
    // The place of a string drawn now with none of its ink inside ControlHost::_paintTextBoundPx, for an entry that has no place
    // yet (W9.5): the device pixels of the view where a region makes the control painting now paint again, that is the box the
    // paint walk culls it by (its Extent mapped through its ancestors and their viewports as ViewExtent maps it), each edge
    // rounded outward when the box covers more than 1/64 of that pixel, clamped to the view. Empty when there is no painting
    // control, when the mapping refuses (an undeclared control or ancestor, a PageHost in a transition) or when the control
    // covers no pixel by more than that. Called only for such draws: it walks up from the painting control.
    [[nodiscard]] static RECT PaintingControlPixels(const ControlHost& host) noexcept;
    // Sets the paint clip of one frame (a region rectangle, the system's damage or the whole view, in DIPs of the target);
    // ClipScope restores the unbounded clip after it.
    static void SetClip(ControlHost& host, const D2D1_RECT_F& clipDip) noexcept;
    // Brackets one control's own Paint for ink escape; restores the outer control's state.
    // Brackets one control's own Paint for ink escape; restores the outer control's state. An undeclared control's Paint may
    // draw its children anywhere (into a command list, an effect input, another target), so nothing below it is culled:
    // the scope makes the paint clip unbounded for it and restores it after.
    struct PaintingScope final
    {
        PaintingScope(ControlHost& host, const Control& control) noexcept;
        ~PaintingScope();
        PaintingScope(const PaintingScope&)            = delete;
        PaintingScope& operator=(const PaintingScope&) = delete;
        ControlHost& host;
        std::weak_ptr<int> lifetime; // a Paint that retires the control (application code) leaves it untouched
        const Control* outerControl = nullptr;
        D2D1_RECT_F outerLimit{};
        RECT outerTextBound{};
        bool outerBounded     = false;
        bool outerEscaped     = false;
        bool clipSuspended    = false; // the control is undeclared: the clip below is unbounded
        bool outerClipBounded = false;
        // W5.3: the control's render effects, pushed before everything above reads the world transform and popped last.
        RenderEffectsAccess::Pushed effects{};
#if defined(_DEBUG)
        // Debug builds only: the shapes the control drew itself (NoteShape), in its coordinates.
        struct Shapes final
        {
            const PaintingScope* outer        = nullptr; // the scope this one is inside, on this thread
            const ID2D1DeviceContext* context = nullptr; // null: nothing is noted
            const ID2D1Image* target          = nullptr; // identity only
            D2D1_MATRIX_3X2_F world{};                   // the transform the control paints under, to the view's DIPs
            D2D1_RECT_F clip{};                          // the clips of its own effects and of its own Paint
            D2D1_RECT_F drawn{};
            bool any = false;
        };
        mutable Shapes shapes{};
#endif
        // Opacity 0 or a non-invertible transform: the caller does not call Paint (a caller that does draws into an empty clip).
        [[nodiscard]] bool SkipsPaint() const noexcept
        {
            return effects.skip;
        }
        // W5.5: a child of a panel's layout glide: `glide` (the glide's sample, null: none) is composed after the control's own
        // effects (its matrix, then the glide's; their opacities multiplied; its clip moving with it) and pushed as they are.
        PaintingScope(ControlHost& host, const Control& control, const RenderEffectsAccess::Sample* glide) noexcept;
    };
#if DXUI_ENABLE_DIAGNOSTICS
    // W4.9, the window verifier's outside check: the control painting now (`host._paintingControl`) read the animation clock in
    // a reference paint. Content that draws from the clock is not stale between its own frames, so while the control holds a
    // request on its host's frame schedule its own extent (device pixels of the view) is recorded as time-dependent for the
    // frame being checked (src/Controls/DxUi.WindowHost.cpp).
    static void NoteTimeDependentPaint(const ControlHost& host) noexcept;
    // The frame verifier's reference paint (test programs only; RetainedCaches.Tests.Hooks.h). While it lives, culling and ink
    // escape are off, and the host's retained caches (brushes, formats, text layouts, transition brushes), its paint region, its
    // new-escape note, the paint observer and the work counters are set aside; its end puts each back exactly as the frame left
    // it, so the reference paint changes nothing a test reads (what it created is released with it).
    class VerificationScope final
    {
    public:
        explicit VerificationScope(ControlHost& host) noexcept;
        ~VerificationScope();
        VerificationScope(const VerificationScope&)            = delete;
        VerificationScope& operator=(const VerificationScope&) = delete;
        VerificationScope(VerificationScope&&)                 = delete;
        VerificationScope& operator=(VerificationScope&&)      = delete;

    private:
        ControlHost& _host;
        Detail::WorkCounters _work;
        void* _observerContext                            = nullptr;
        void (*_observer)(const Control&, void*) noexcept = nullptr;
        ControlHost::PaintRegion _region;
        bool _inkEscapedNew = false;
        // Brushes and formats are shared, not set aside: a brush key draws the exact color it was first asked for, and controls
        // keep layouts made from a format by its identity, so caches of the reference paint's own would paint or lay out
        // differently. Their ages are put back, and the brush keys the reference paint added are removed (nothing holds a
        // keyed brush across frames); a format it added stays, as a whole frame's would.
        std::vector<std::pair<uint32_t, uint64_t>> _brushAges;
        std::vector<std::pair<uint64_t, uint64_t>> _formatAges;
        std::vector<ControlHost::RetainedTextLayout> _layouts;
        std::vector<wil::com_ptr<ID2D1SolidColorBrush>> _transitionBrushes;
        size_t _transitionBrushesUsed = 0u;
        // W5.12 (reviews N4 and N5): the frame's overlay backdrop cache, set aside; the reference paint makes a cache of its own,
        // released at the end.
        std::unique_ptr<SurfaceBackdropCache, Detail::SurfaceBackdropCacheDeleter> _surfaceBackdrop;
    };
#endif
    // Brackets one control's PaintOverlay: the overlay pass follows the culling rule of the paint pass, so below an undeclared
    // control (which may draw its overlay content anywhere) the paint clip is unbounded.
    struct OverlayScope final
    {
        OverlayScope(ControlHost& host, const Control& control) noexcept;
        ~OverlayScope();
        OverlayScope(const OverlayScope&)            = delete;
        OverlayScope& operator=(const OverlayScope&) = delete;
        ControlHost& host;
        bool clipSuspended = false;
        RenderEffectsAccess::Pushed effects{}; // W5.3: the control's transform, for its overlay content too
        // W5.5: the same under a panel's layout glide (`glide`: the glide's sample, composed after the control's effects).
        OverlayScope(ControlHost& host, const Control& control, const RenderEffectsAccess::Sample* glide) noexcept;
    };

    // ---- Layout transitions of a panel's children (W5.5; DxUi.PanelLayoutGlide.h and .cpp) ---------------------------------
    using LayoutGlide = Control::SideState::LayoutGlide;
    // An adopter (StackPanel::ApplyLayout) brackets its layout pass: BeginLayoutGlide before it sets any child's bounds, then
    // CommitLayoutGlide after (`completed`: the pass laid out every child; a pass that stopped lands). Begin returns false and
    // releases the block when the glide is off (`enabled`), or the panel is hidden or in no host; else it allocates the block on
    // first use, lands what moves unless this pass glides (not the first pass; the panel's size, the pixel scale, the flow
    // direction and the density those of the last pass; motion not removed), and records the visible children's places
    // before. Commit records them after and starts the motions, adds where they are drawn to the paint region and asks the
    // panel's frames.
    static bool BeginLayoutGlide(Panel& panel, bool enabled) noexcept;
    static void CommitLayoutGlide(Panel& panel, bool completed) noexcept;
    // The glide in flight lands at once (the region gets the drawn places, the extents above are stale); `release` frees the
    // block (hidden, another host, the glide turned off). It asks for a frame only with `askFrame` (the setter turned off), last: every
    // other cause repaints itself after it, and the request can run the application's code, which may destroy the panel.
    static void LandLayoutGlide(Panel& panel, bool release, bool askFrame = false) noexcept;
    // Lands the glide when the panel's size is not the last pass's (its own bounds changed).
    static void LandLayoutGlideIfResized(Panel& panel) noexcept;
    // Panel::Tick: the frame on screen's drawn places and the new ones join the region; returns whether it still moves.
    static bool TickLayoutGlide(Panel& panel, ControlHost& host, uint64_t nowTickMs) noexcept;
    // The glide Panel paints from now: null at rest, under MotionMode::Remove, or without a block.
    [[nodiscard]] static const LayoutGlide* PaintedLayoutGlide(const ControlHost& host, const Panel& panel) noexcept;
    // Tests: the bytes the block holds (its size and its buffers' capacity), 0 without one; and the drawn sample of a child.
    [[nodiscard]] static size_t LayoutGlideBytes(const Panel& panel) noexcept;
    // Whether the glide draws `child` now: still the panel's, visible, on the panel's host.
    [[nodiscard]] static bool LayoutGlideShows(const Panel& panel, const Control& child) noexcept;
    [[nodiscard]] static bool LayoutGlideSample(const Control& child, RenderEffectsAccess::Sample& sample) noexcept;
    // Tests: the child's glide at the instant on screen before snapping (its translation and velocity, DIPs and DIPs per second).
    [[nodiscard]] static bool LayoutGlideMotion(const Control& child, float& dy, float& velocityY) noexcept;
    // Tests: the pixel bytes of the pictures of removed children the panel holds (0 without one).
    [[nodiscard]] static uint64_t LayoutGlidePictureBytes(const Panel& panel) noexcept;
    // Panel::TakeChild, while `child` is still the panel's and attached: with the glide on, movements allowed (full motion)
    // and the panel laid out and painted, renders the child as it is drawn now into a picture the next pass fades out where it was
    // drawn. Paints the child (application code): the caller checks the panel's and the child's lifetimes after it.
    static void CaptureRemovedChild(Panel& panel, const Control& child) noexcept;
    // Panel::Paint, before its children: notes the world the children are drawn under and draws the removed children's pictures.
    static void PaintLayoutGlidePictures(ControlHost& host, const Panel& panel) noexcept;
};
namespace Detail
{
// Whether paint regions and culling are on (default). Off, every invalidation repaints the whole view and nothing is
// culled: the same-binary comparison of W4.10 (test seam, RetainedCaches.Tests.Hooks.h).
[[nodiscard]] bool PaintRegionsEnabled() noexcept;
// Set only while the frame verifier of a test program (RetainedCaches.Tests.Hooks.h) paints its whole reference frame: that
// paint keeps no ink escape (PaintingScope) and changes no state a frame leaves behind. Only a diagnostics build has the
// verifier (src/Rendering/Embedded.cpp); without diagnostics the name is a compile-time false, so every reader compiles
// unchanged and its branch folds away.
#if DXUI_ENABLE_DIAGNOSTICS
inline thread_local bool g_paintVerificationActive = false;
// W4.9: a verifier's reference paint changes nothing of the run it verifies. The schedule requests and invalidations a Paint
// makes while it runs are dropped at the host's entry points and counted here (process totals, RetainedCaches.Tests.Hooks.h).
inline std::atomic<uint64_t> g_referencePaintDroppedRequests{0u};
inline std::atomic<uint64_t> g_referencePaintDroppedInvalidations{0u};
// And the whole-frame requirements (ControlHost::RequireWholeFrame): a Debug program presents the region frame Release does.
inline std::atomic<uint64_t> g_referencePaintDroppedWholeFrames{0u};
// Set while a verifier paints a differing frame again (its rectangles, regions and culling on, so g_paintVerificationActive is
// off) into a scratch target: that paint, too, asks nothing of the run.
inline thread_local bool g_verifierRepaintActive = false;
// Whether the host's entry points drop what a Paint asks for now (a verifier's reference paint or repaint).
[[nodiscard]] inline bool VerifierPaintDropsRequests() noexcept
{
    return g_paintVerificationActive || g_verifierRepaintActive;
}
// The frame verifiers' hint at what drew a differing pixel: the path of class names from `control` to the deepest visible
// control whose bounds hold `point` (DIPs of `control`'s parent space), through scroll offsets (src/Rendering/Embedded.cpp).
void DescribeControlAt(const Control& control, D2D1_POINT_2F point, std::string& path);
// The report of a difference gone after the verifier painted the frame again (both verifiers): `firstDifference` and the two
// known causes (src/Rendering/Embedded.cpp).
[[nodiscard]] std::string DescribeDifferenceGoneAfterRepaint(const std::string& firstDifference);
#else
inline constexpr bool g_paintVerificationActive = false;
[[nodiscard]] constexpr bool VerifierPaintDropsRequests() noexcept
{
    return false;
}
#endif
} // namespace Detail
struct safearray_deleter
{
    void operator()(SAFEARRAY* sa) const noexcept
    {
        if (sa)
        {
            SafeArrayDestroy(sa);
        }
    }
};
using unique_safearray = std::unique_ptr<SAFEARRAY, safearray_deleter>;

[[nodiscard]] bool PointInRect(const D2D1_RECT_F& rect, const D2D1_POINT_2F& point) noexcept;
// A result that means the Direct3D or Direct2D device is lost (DxUi.WindowHost.cpp; the compositor layers report one, W5.9).
[[nodiscard]] bool IsDeviceLossHResult(HRESULT hr) noexcept;
[[nodiscard]] D2D1_RECT_F InflateRect(const D2D1_RECT_F& rect, float amountX, float amountY) noexcept;
[[nodiscard]] float SnapDipToPixel(const ControlHost& host, float dip) noexcept;
[[nodiscard]] D2D1_RECT_F SnapRectToPixel(const ControlHost& host, const D2D1_RECT_F& rect) noexcept;
// Hairlines (W5.13; UI_ControlsAndLayout.md, "Hairlines"): 1 DIP rounded to whole device pixels, at least one, drawn on pixel
// centres. A hairline border's outer edge is the snapped rectangle; its stroke's centre line is inset by half the width, so the
// stroke covers whole device pixels, and the centre line's corner radius shrinks by the same half width (never below 0).
struct HairlineBorder final
{
    D2D1_RECT_F outer{};        // the snapped rectangle: the border's outer edge
    D2D1_ROUNDED_RECT stroke{}; // the stroke's centre line
    float widthDip = 1.0f;      // the stroke's width
    // The snapped rectangle is thinner or lower than two widths: a stroke would spill outside it, so it is drawn as a fill of
    // `outer` in the border's colour (DrawRoundedRect does).
    bool solid = false;
};
[[nodiscard]] float HairlineWidthDip(const ControlHost& host) noexcept;
[[nodiscard]] HairlineBorder ResolveHairlineBorder(const ControlHost& host, const D2D1_RECT_F& rect, float radiusDip) noexcept;
// The general form (W5.13): a border of `borderDip` DIP is max(1, round(borderDip x scale)) whole device pixels, with the
// hairline's geometry (ResolveHairlineBorder is borderDip = 1).
[[nodiscard]] HairlineBorder ResolveBorder(const ControlHost& host, const D2D1_RECT_F& rect, float radiusDip, float borderDip) noexcept;
// The centre line of a hairline whose outer edge is `edgeDip` (snapped) and which lies on its increasing side when `inward` is
// +1 (a top or left edge), on its decreasing side when -1 (a bottom or right edge).
[[nodiscard]] float HairlineEdgeCenterDip(const ControlHost& host, float edgeDip, float inward) noexcept;
// The centre line of a hairline drawn as close as whole device pixels allow to `centerDip` (a separator).
[[nodiscard]] float HairlineCenterDip(const ControlHost& host, float centerDip) noexcept;
[[nodiscard]] std::optional<size_t> FindMnemonicTextIndex(std::wstring_view text, wchar_t mnemonic) noexcept;
// Gives `control` the host's focus, first the window's native focus when asked, and says whether the control outlived it.
// The control that loses focus, the focused control's own handler and the host's focus-changed callback run inside, and
// any of them may rebuild the controls: a control that focuses itself touches nothing of its own once this is false.
[[nodiscard]] bool FocusControlAndSurvive(ControlHost& host, Control& control, bool takeNativeFocus = false) noexcept;

[[nodiscard]] D2D1_COLOR_F CompositeOverBackground(const D2D1_COLOR_F& overlay, const D2D1_COLOR_F& background) noexcept;
[[nodiscard]] uint32_t PackColor(const D2D1_COLOR_F& color) noexcept;
[[nodiscard]] D2D1_COLOR_F RainbowTint(std::wstring_view seed, bool dark) noexcept;
[[nodiscard]] D2D1_COLOR_F RainbowMenuSelectionTint(std::wstring_view seed, bool dark) noexcept;
[[nodiscard]] D2D1_COLOR_F RainbowFolderViewSelectionTint(uint32_t stableHash32, bool dark) noexcept;
[[nodiscard]] D2D1_COLOR_F ChooseContrastingTextColor(const D2D1_COLOR_F& background) noexcept;
[[nodiscard]] D2D1_COLOR_F ResolveInactiveSelectionTextColor(const ThemePalette& theme,
                                                             const D2D1_COLOR_F& preferredText,
                                                             const D2D1_COLOR_F& paintedGround) noexcept;
// A list row's focus ring (Tree, Grid). The current row owns it, selected or not: shown while keyboard focus is visible, and
// always in high contrast while the control has focus, in a color that contrasts with the row's painted fill.
struct RowFocusVisuals final
{
    D2D1_COLOR_F color{};
    bool shown = false;
};
[[nodiscard]] RowFocusVisuals ResolveRowFocusVisuals(
    const ThemePalette& theme, const D2D1_COLOR_F& fill, bool selected, bool current, bool focused, bool keyboardFocused) noexcept;
[[nodiscard]] std::wstring_view GetCheckboxCheckGlyph(const ControlHost& host) noexcept;
[[nodiscard]] FontRole GetCheckboxCheckFontRole(const ControlHost& host) noexcept;
[[nodiscard]] DWRITE_READING_DIRECTION ResolveReadingDirection(FlowDirection flowDirection) noexcept;
void ResolveAdornmentColors(const ThemePalette& theme, AdornmentTone tone, D2D1_COLOR_F& fill, D2D1_COLOR_F& text) noexcept;
[[nodiscard]] bool RaiseWindowHostTextInputAutomationEvent(HWND hwnd, const Control* control, TextInputAutomationEventKind kind) noexcept;
void RaiseWindowHostDisclosureChanged(HWND hwnd, const Control* control, bool expanded) noexcept;
// A native menu popup's row focus, raised once its keyboard transition completes (ordinary window hosts announce
// focus from their snapshot changes instead).
void RaiseWindowHostFocusChanged(HWND hwnd, const Control* control) noexcept;
// Immutable shared document text of text input (Specs/UI/UI_InputAndAccessibility.md, "Shared input text"). One buffer is
// held at once by a TextField or editable ComboBox, its undo history, the host's native text-input cache and the TSF store:
// reading, staging, comparing and bounds checks share it, and only an edit makes a new buffer. Invariants relied on wherever
// a buffer is read or written:
// - Every buffer is created by MakeSharedText as a non-const std::wstring. Pointers to const keep sharers from writing;
//   MutableSharedText writes in place only through a buffer MakeSharedText made (std::get_deleter proves it) whose only owner
//   is the caller's pointer, so no other holder can observe the write.
// - A std::wstring_view or raw pointer into a buffer is valid only while a SharedText pinning that buffer is alive. Code that
//   can re-enter a user callback, TSF or SetText while it reads keeps its own SharedText copy for as long as it reads; it never
//   reads through a member that the re-entered code may replace.
// - No weak_ptr to a buffer is ever made, and other threads (UI Automation workers) only receive SharedText copies made on the
//   owner thread. use_count() == 1 therefore means no other thread holds or can gain a reference.
// - Release wipes: when the last owner releases a buffer MakeSharedText made, its deleter zeroes the whole allocation
//   (every unit up to capacity(), not only the current size) before freeing it. An edit never lets std::wstring reallocate a
//   shared buffer in place: MutableSharedText is told the edit's final size and copies to a large enough buffer first, so the
//   old block also leaves through the deleter. Text that shrinks in place keeps stale units beyond its size only until the
//   buffer's release. What is not covered: copies callers make into their own std::wstring (TextInputState, the layout
//   caches, the public snapshots) follow their existing wiping rules.
// - TextField and ComboBox hold a buffer at all times, the shared empty one (EmptySharedText) when they have no text.
// - The shared path (SharedTextInputAccess) reaches a control's text directly only when the control keeps the default
//   ExportTextInputState/ImportTextInputState (KeepsDefaultTextInputState); any override is always called.
// - A RichTextEditor keeps its document in its piece tree, not in a buffer. It holds at most one buffer, a contiguous copy of
//   one source revision for text input (made on demand, or adopted from a TSF import), and only while it has focus: it
//   releases the copy on focus loss and destruction, and a read or import while unfocused (a store restoring a composition
//   after focus left) gets a one-off copy that the editor does not keep. The copy is keyed by that revision's identity, so a
//   stale copy is never mistaken for the current text. Like the shared buffers, the copy is wiped when released; rich-document
//   storage itself (piece-tree buffers) and transient slices read out of it are not.
using SharedText = std::shared_ptr<const std::wstring>;
// May throw std::bad_alloc, like the std::wstring it replaces; callers keep their existing allocation-failure handling.
[[nodiscard]] SharedText MakeSharedText(std::wstring text);
// One process-wide empty buffer, made on first use. It always has another owner, so MutableSharedText never writes to it.
[[nodiscard]] const SharedText& EmptySharedText() noexcept;
// Writable access to `text` for one edit after which the text is at most `requiredUnits` long: the buffer itself when `text`
// is its only owner and its capacity already holds requiredUnits, else a copy with room to grow that `text` then owns alone
// (the old buffer is released through its deleter). The reference is valid until `text` is next reassigned or shared, and an
// edit through it must not grow the text beyond requiredUnits.
[[nodiscard]] std::wstring& MutableSharedText(SharedText& text, size_t requiredUnits);
namespace Detail
{
// Test-only observation of the release wipe: called with the zeroed storage, its capacity in units and the size the text had
// when released, before the storage is freed. Null outside tests.
inline thread_local constinit void (*sharedTextReleaseObserver)(const wchar_t* storage, size_t capacityUnits, size_t sizeUnits) noexcept = nullptr;
} // namespace Detail
[[nodiscard]] inline std::wstring_view SharedTextView(const SharedText& text) noexcept
{
    return text ? std::wstring_view(*text) : std::wstring_view();
}
// Equal content; the same buffer compares without reading it.
[[nodiscard]] inline bool SharedTextEquals(const SharedText& text, std::wstring_view other) noexcept
{
    const std::wstring_view view = SharedTextView(text);
    return (view.data() == other.data() && view.size() == other.size()) || view == other;
}
[[nodiscard]] inline bool SharedTextEquals(const SharedText& left, const SharedText& right) noexcept
{
    return left == right || SharedTextEquals(left, SharedTextView(right));
}

// TextInputState with its document as shared text: what the native host cache and the TSF store pass between them.
//
// A RichTextEditor's state may instead carry its document as `source`, the immutable source revision it shows (W7.4,
// "Rich text-input snapshots" in Specs/UI/UI_InputAndAccessibility.md). Invariants relied on wherever such a state is read:
// - `source`, when set, is authoritative; `text`, when also set, has exactly its content. Code that makes new text for a
//   state (a TSF edit) resets `source` in the same step, so a stale revision never travels with newer text.
// - `text` may be null while `source` is set (not yet materialized). View() is then empty, so code that reads the document
//   contiguously materializes first (SharedTextInputAccess::Materialize, the store's ReadBackingState); comparisons and
//   lengths use SameTextInputContent, TextInputContentEquals and Length, which never copy.
// - A SourceSnapshot is immutable and pins its own piece tree, so a state, the host cache, undo history and the store's
//   observed state each keep their revision readable for as long as they hold it, across re-entrant callbacks, SetText,
//   mode switches, document reset and history expiry. Nothing ever writes to a revision.
struct SharedTextInputState
{
    SharedText text;
    std::optional<size_t> selectionAnchorIndex;
    size_t caretIndex       = 0u;
    size_t firstVisibleLine = 0u;
    bool readOnly           = false;
    bool masked             = false;
    bool multiline          = false;
    std::optional<RichText::SourceSnapshot> source;

    [[nodiscard]] std::wstring_view View() const noexcept
    {
        return SharedTextView(text);
    }
    [[nodiscard]] size_t Length() const noexcept
    {
        return text ? text->size() : source ? source->Length() : 0u;
    }
    [[nodiscard]] bool HasDocument() const noexcept
    {
        return text || source;
    }
};
// Equal documents. The same buffer or the same revision compares without reading; otherwise the text is compared in place
// (two revisions of one document only across their changed range). Never copies.
[[nodiscard]] bool SameTextInputContent(const SharedText& leftText,
                                        const std::optional<RichText::SourceSnapshot>& leftSource,
                                        const SharedText& rightText,
                                        const std::optional<RichText::SourceSnapshot>& rightSource) noexcept;
[[nodiscard]] inline bool SameTextInputContent(const SharedTextInputState& left, const SharedTextInputState& right) noexcept
{
    return SameTextInputContent(left.text, left.source, right.text, right.source);
}
[[nodiscard]] bool TextInputContentEquals(const SharedTextInputState& state, std::wstring_view text) noexcept;
// One contiguous copy of a revision, in one allocation at its exact size. May throw std::bad_alloc.
[[nodiscard]] SharedText MaterializeSharedText(const RichText::SourceSnapshot& source);
// Counts a whole-document copy of a rich editor's text made outside the document itself (a public text-input state).
inline void NoteRichDocumentCopy(size_t units) noexcept
{
    auto& work = Detail::Work().rich;
    work.documentBytesCopied += units * sizeof(wchar_t);
    if (units)
        ++work.documentFlattens;
}

// Moves a control's text-input state in and out without copying the document where the control keeps shared text and its
// default ExportTextInputState/ImportTextInputState (TextField, ComboBox, RichTextEditor: KeepsDefaultTextInputState).
// Every other control, including a derived class that overrides either virtual, goes through the virtuals with one copy, as
// every host path does.
struct SharedTextInputAccess
{
    // Whether Export and Import reach this control's document directly (no virtual call, no copy).
    [[nodiscard]] static bool Shares(const Control& control) noexcept;
    // May throw std::bad_alloc. A RichTextEditor exports its source revision and, when it already holds a contiguous copy of
    // that revision, the copy; otherwise `text` stays null until a reader materializes it.
    [[nodiscard]] static bool Export(const Control& control, SharedTextInputState& state);
    // Fills a null `text` from `source`: through the RichTextEditor's retained copy when `control` is one that still shows that
    // revision (an edit's changed range only, when nothing else holds the copy), else as one new copy. May throw std::bad_alloc.
    static void Materialize(const Control* control, SharedTextInputState& state);
    // Whether the live control shows exactly `text`. Compares in place; a control holding that buffer answers without reading.
    [[nodiscard]] static bool ShowsText(const Control& control, const SharedText& text) noexcept;
    // The control's own buffer, what its GetText reads (an editable ComboBox's), shared without a copy: a UI Automation record
    // borrows it (W8.3). Never null.
    [[nodiscard]] static const SharedText& Text(const TextField& field) noexcept;
    [[nodiscard]] static const SharedText& Text(const ComboBox& comboBox) noexcept;
    // Test observation: the RichTextEditor's retained text-input copy (null when it holds none) and the revision it copies.
    [[nodiscard]] static SharedText RetainedRichTextInputCopy(const Control& control, std::optional<RichText::SourceSnapshot>* source = nullptr) noexcept;
    // May throw what the control's import and its notifications throw.
    [[nodiscard]] static bool Import(Control& control, ControlHost& host, const SharedTextInputState& state, bool notifyChange);
    // A composition ended without restoring its preview (teardown, focus loss): an editable ComboBox takes the text it shows
    // as committed again, re-filtering its popup and selection. No other control keeps preview state; no callbacks run.
    static void SettlePreview(Control& control, ControlHost& host) noexcept;
};

[[nodiscard]] ITextStoreACP* CreateNativeTextInputTextStore(ControlHost& host, Control& control, bool hostDeferredWorkEligible = false) noexcept;
void DetachNativeTextInputTextStore(IUnknown* store) noexcept;
void DisconnectNativeTextInputTextStore(IUnknown* textStore) noexcept;
// Per native HWND, preserves the borrowed application IMM association while a masked view owns logical focus.
void SetNativeWindowImeSuppressed(ControlHost* host, bool suppressed) noexcept;
[[nodiscard]] bool IsRenderStageActiveForDebug() noexcept;
[[nodiscard]] bool IsRenderStageActive() noexcept;
void EmitRenderMutationBlockedForDebug() noexcept;

inline constexpr float kMenuItemHeightDip                  = MenuBar::kDefaultHeightDip;
inline constexpr float kMenuCompactItemHeightDip           = 24.0f;
inline constexpr float kMenuHeaderHeightDip                = 24.0f;
inline constexpr float kMenuCompactHeaderHeightDip         = 20.0f;
inline constexpr float kMenuBarHeightDip                   = kMenuItemHeightDip;
inline constexpr float kMenuBarCompactHeightDip            = kMenuCompactItemHeightDip;
inline constexpr float kMenuBarInsetDip                    = 2.0f;
inline constexpr float kMenuBarCompactInsetDip             = 0.0f;
inline constexpr float kMenuBarItemPaddingXDip             = 10.0f;
inline constexpr float kMenuBarCompactItemPaddingXDip      = 6.0f;
inline constexpr float kMenuBarItemGapDip                  = 2.0f;
inline constexpr float kMenuBarCompactItemGapDip           = 0.0f;
inline constexpr float kMenuBarItemMeasureHeightDip        = 24.0f;
inline constexpr float kMenuBarCompactItemMeasureHeightDip = 24.0f;
inline constexpr float kMinimumInteractiveTextRowHeightDip = 20.0f;
// Menu flyouts and ComboBox dropdowns emulate the Windows 11 small-corner popup silhouette
// in-app. This is a shared visual token, not a literal DWM window-corner preference.
inline constexpr float kPopupRoundSmallCornerRadiusDip = 4.0f;
inline constexpr float kOverlayMicaBackdropBlurDip     = 28.0f;
inline constexpr float kOverlayMicaAltBackdropBlurDip  = 34.0f;
inline constexpr float kOverlayAcrylicBackdropBlurDip  = 40.0f;

[[nodiscard]] inline float ResolveMenuItemHeightDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuCompactItemHeightDip : kMenuItemHeightDip;
}

[[nodiscard]] inline float ResolveMenuHeaderHeightDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuCompactHeaderHeightDip : kMenuHeaderHeightDip;
}

[[nodiscard]] inline float ResolveMenuBarHeightDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuBarCompactHeightDip : kMenuBarHeightDip;
}

[[nodiscard]] inline float ResolveMenuBarInsetDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuBarCompactInsetDip : kMenuBarInsetDip;
}

[[nodiscard]] inline float ResolveMenuBarItemPaddingXDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuBarCompactItemPaddingXDip : kMenuBarItemPaddingXDip;
}

[[nodiscard]] inline float ResolveMenuBarItemGapDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuBarCompactItemGapDip : kMenuBarItemGapDip;
}

[[nodiscard]] inline float ResolveMenuBarItemMeasureHeightDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? kMenuBarCompactItemMeasureHeightDip : kMenuBarItemMeasureHeightDip;
}

[[nodiscard]] inline FontRole ResolveMenuBarFontRole(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? FontRole::Small : FontRole::Body;
}

[[nodiscard]] inline float ResolveOverlayBackdropOpacity(const ThemePalette& theme) noexcept
{
    switch (theme.overlayMaterial)
    {
        case OverlayMaterial::Mica: return theme.dark ? 0.76f : 0.68f;
        case OverlayMaterial::MicaAlt: return theme.dark ? 0.86f : 0.78f;
        case OverlayMaterial::Acrylic: return theme.dark ? 0.98f : 0.94f;
        case OverlayMaterial::Solid:
        default: return 0.0f;
    }
}

[[nodiscard]] inline float ResolveOverlayBackdropBlurDip(const ThemePalette& theme) noexcept
{
    switch (theme.overlayMaterial)
    {
        case OverlayMaterial::Mica: return kOverlayMicaBackdropBlurDip;
        case OverlayMaterial::MicaAlt: return kOverlayMicaAltBackdropBlurDip;
        case OverlayMaterial::Acrylic: return kOverlayAcrylicBackdropBlurDip;
        case OverlayMaterial::Solid:
        default: return 0.0f;
    }
}

void DrawRoundedRect(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& stroke, float radiusDip = 4.0f);

// WinUI double-stroke focus ring: outer stroke (2 DIP) + inner stroke (1 DIP) outside control bounds. `opacity` (W5.4: the
// ring appears and disappears with its control's focus progress) scales both strokes' alpha; 0 draws nothing. A ring between
// 0 and 1 is drawn inside the control's TransitionBrushScope.
void PaintFocusRing(ControlHost& host, const D2D1_RECT_F& controlBounds, float controlCornerRadiusDip, float opacity = 1.0f) noexcept;

// Popup/menu drop shadow. Uses the D2D shadow effect when available and falls back
// to a coarse rounded-rect approximation only if effect creation fails.
void DrawDropShadow(ControlHost& host,
                    const D2D1_RECT_F& targetRect,
                    float cornerRadiusDip,
                    float yOffsetDip   = 4.0f,
                    float spreadDip    = 4.0f,
                    float outerOpacity = 0.24f,
                    float innerOpacity = 0.12f) noexcept;
// W4.9: an effect about to be drawn into the frame's target at `offset` (local DIPs) whose pixels depend on the paint clip (a
// shadow or blur drawn for each paint) declares its output bounds (PaintExtentAccess::NoteClipDependentDraw).
void NoteClipDependentEffectDraw(ControlHost& host, ID2D1DeviceContext& dc, ID2D1Effect& effect, D2D1_POINT_2F offset) noexcept;

// W5.12: a native popup window (a menu popup) takes the DWM transient backdrop behind its whole window, small rounded corners
// and the frame extended over its client area, so DWM draws its material, border and shadow; DWM's light or dark mode
// (DWMWA_USE_IMMERSIVE_DARK_MODE, which its backdrop tint and border follow) is the theme's `dark`. False when the backdrop was
// refused: the popup's material is then Solid (ResolveMenuPopupWindowMaterialForTest).
[[nodiscard]] bool ApplyPopupWindowSystemBackdrop(HWND hwnd, bool dark) noexcept;

// W2.4: the thread's shared native device stack (DxUi.WindowHost.cpp; Rendering_Win32Host.md, "Shared device stack") is kept
// past its last native host or popup while an EmbeddedHost is attached on the thread. EmbeddedHost::Attach and Detach report
// themselves; nothing is created here.
void NoteEmbeddedHostAttachedToThread(DWORD threadId) noexcept;
void NoteEmbeddedHostDetachedFromThread(DWORD threadId) noexcept;
// 1 when the thread holds a stack no native host uses (the retained resource), else 0.
[[nodiscard]] size_t RetainedSharedDeviceStacks(DWORD threadId) noexcept;
// Releases that stack when no native host is attached on the thread; the next native host or popup creates one again.
void DropRetainedSharedDeviceStack(DWORD threadId) noexcept;
[[nodiscard]] bool HasSharedDeviceStackForTest(DWORD threadId) noexcept;
// The trim a minimized or hidden host makes once no native host of the thread holds a swap chain (ClearState and Flush,
// IDXGIDevice3::Trim; no Direct2D ClearResources, which left video memory behind at every call on the AMD Radeon measured).
// The product calls it only from that unseen path; tests call it to measure the idle trim, whatever the hosts hold.
void TrimNativeDeviceStack() noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Tests only (W9.2): false makes a minimized or hidden native host on the calling thread keep what it kept before W9.2 (the
// paired baseline of a restore's and a show's cost); true, the default, is the product behaviour.
void SetUnseenVideoMemoryReleaseForTest(bool enabled) noexcept;
// Tests only (W9.2): false makes a hide on the calling thread release inside the hide, as before the release moved to the
// message the hide posts (the negative control of TestFramePacingDestroyWindowReleasesWithoutShrink); true is the product.
void SetHiddenReleaseAtNextMessageForTest(bool atNextMessage) noexcept;
// Tests only: the trim in parts (Direct2D ClearResources; ClearState and Flush; IDXGIDevice3::Trim), to read each part's return.
void TrimNativeDeviceStackSteps(bool clearResources, bool flush, bool trim) noexcept;
// Tests only, W9.2 diagnosis of what the native device stack's Direct2D device retains.
enum class NativeDeviceStackDiagnosis : uint8_t
{
    PurgeDirect2DWithOneByteTextureCap, // purges Direct2D's caches with a 1-byte texture cap, then restores the cap
    DropDirect2DDevice,                 // drops the stack's Direct2D device (no host may hold it)
};
void DiagnoseNativeDeviceStackForTest(NativeDeviceStackDiagnosis diagnosis) noexcept;
// Tests only (W9.2): the next DirectComposition content commit of a native host on the calling thread (the visual's SetContent
// and Commit once its first frame is presented) reports `failure` instead of running; S_OK clears it.
void SetNextCompositionContentResultForTest(HRESULT failure) noexcept;
#endif
[[nodiscard]] bool HasSharedDeviceBucketForTest(DWORD threadId) noexcept;
// The next native attachment finds the retained stack's device removed (as a real device loss while idle would).
void MarkRetainedSharedDeviceStackLostForTest(DWORD threadId) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Tests only: the idle release of the kept stack (DxUi.WindowHost.cpp, kSharedDeviceStackIdleReleaseMs), on the calling
// thread. Arms: deadlines armed; cancels: armed deadlines cancelled; fires: deadline callbacks run; releases: stacks they
// released.
struct SharedDeviceStackIdleReleaseCounts
{
    uint64_t arms     = 0u;
    uint64_t cancels  = 0u;
    uint64_t fires    = 0u;
    uint64_t releases = 0u;
};
[[nodiscard]] SharedDeviceStackIdleReleaseCounts GetSharedDeviceStackIdleReleaseCountsForTest() noexcept;
[[nodiscard]] bool IsSharedDeviceStackIdleReleaseArmedForTest() noexcept;
// The idle time of deadlines armed after the call on the calling thread; 0 restores the product's 30 seconds.
void SetSharedDeviceStackIdleTimeForTest(uint64_t idleMs) noexcept;
// Called by the deadline on the calling thread when it fires, before it decides whether to release (null: none).
void SetSharedDeviceStackIdleReleaseHookForTest(void (*hook)(void*), void* context) noexcept;
#endif

// W2.4: a window invalidated with InvalidateRect directly (a menu popup's rows), not through its host, no longer shows the
// frame its host presented for the show.
struct PresentedFrameAccess
{
    static void NoteWindowInvalidated(const ControlHost& host) noexcept
    {
        ++host._frameInvalidationEpoch;
    }
    // Tests only (W9.5, the "device stack" sample of a native host before its show): what EnsureSizeDependentResources makes
    // before the swap chain, nothing more. The thread's shared stack (Direct3D 11 device and immediate context, Direct2D
    // factory and device, DirectWrite factory) and the host's own Direct2D device context and brush cache; no swap chain, no
    // target bitmap, no frame. False when they cannot be created.
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] static bool EnsureDeviceStackForTest(ControlHost& host) noexcept
    {
        return host.EnsureDeviceIndependentResources() && host.EnsureDeviceResources();
    }
#endif
};

// W2.4 (Specs/Core/Core_PerformanceAndResources.md, "Popup surfaces"): the material surface of a ComboBox list and of a menu
// popup (drop shadow, blurred backdrop, base fill, glaze and shade gradients, rim and borders), with the objects it draws
// with retained per popup instead of created per paint.
struct PopupMaterialStyle
{
    D2D1_COLOR_F baseFill;
    D2D1_COLOR_F glazeTop;
    D2D1_COLOR_F glazeMid;
    D2D1_COLOR_F bottomShade;
    D2D1_COLOR_F outerBorder;
    D2D1_COLOR_F innerBorder;
    D2D1_COLOR_F topRim;
    float shadowInsetDip        = 3.0f;
    float shadowYOffsetDip      = 3.0f;
    float shadowSpreadDip       = 9.0f;
    float shadowOuterOpacity    = 0.18f;
    float shadowInnerOpacity    = 0.10f;
    float backdropOpacity       = 0.0f;
    float backdropBlurDip       = 0.0f;
    float backdropDetailOpacity = 0.0f;
    // W5.12: false on a popup window with the DWM transient backdrop, whose shadow DWM draws around the tight window.
    bool drawShadow = true;
};

// Selects the shadow strategy. Solid popups over content draw both retained effect passes to preserve their blend.
// Cleared surfaces and blurred popups use a retained shadow bitmap so region and whole-frame paints use the same pixels.
enum class PopupShadowTarget : uint8_t
{
    OverContent,
    OverClearedSurface,
};

// One shadow pass's retained mask and effect, valid for the shape and transform they were recorded with.
struct PopupShadowPass
{
    wil::com_ptr<ID2D1CommandList> mask;
    wil::com_ptr<ID2D1Effect> effect;
    D2D1_ROUNDED_RECT shape{};
    D2D1_MATRIX_3X2_F transform{};
    float blurDip = 0.0f;
    float opacity = 0.0f;
};

// A vertical three-stop gradient: its stop collection for the colors, its brush moved to the rectangle.
struct PopupGradient
{
    wil::com_ptr<ID2D1GradientStopCollection> stops;
    wil::com_ptr<ID2D1LinearGradientBrush> brush;
    D2D1_COLOR_F colors[3]{};
    float top    = 0.0f;
    float bottom = 0.0f;
    float left   = 0.0f;
};

// Everything one popup's surface retains. Each object is keyed by every input it was made from (device, DPI, shape,
// transform, colors, blur, source capture), so a changed input replaces it at the next paint; Release drops all of it
// (registry: src/Controls/DxUi.RetainedCaches.cpp). Bounded per popup: two passes, at most two bitmaps (the shadow bitmap, no
// larger than its target, and the blurred backdrop, of the capture's size), two gradients and one geometry.
// The backdrop: the clip of its layer and the blurred capture.
struct PopupBackdropState
{
    wil::com_ptr<ID2D1RoundedRectangleGeometry> clipGeometry;
    D2D1_ROUNDED_RECT clipShape{};
    // The capture blurred once, from blurSource with blurDip (EnsurePopupBlurredBackdrop).
    wil::com_ptr<ID2D1Bitmap1> blurredBitmap;
    wil::com_ptr<ID2D1Bitmap1> blurSource;
    float blurDip = 0.0f;
};

struct PopupSurfaceCache
{
    wil::com_ptr<ID2D1Device> device;            // the device every object below was made on
    const ID2D1DeviceContext* context = nullptr; // and the context (identity only)
    float dpiX                        = 0.0f;
    float dpiY                        = 0.0f;
    PopupShadowPass passes[2];
    // OverClearedSurface: both passes rendered once, from device pixel (0,0) on the target's pixel grid.
    wil::com_ptr<ID2D1Bitmap1> shadowBitmap;
    D2D1_SIZE_U shadowTargetSizePx{};
    float shadowYOffsetDip = 0.0f;
    PopupBackdropState backdrop;
    PopupGradient glaze;
    PopupGradient shade;

    void Release() noexcept;
    [[nodiscard]] size_t Entries() const noexcept;
    [[nodiscard]] uint64_t ResidentBytes() const noexcept;
};

// Paints the popup surface into `rect` with the host's device context. `backdrop` is a bitmap of the pixels behind the popup
// (a test's installed picture; or null: no blur). The pixels are those of creating every object for this paint, as before W2.4.
// `blurViewSurface` (W5.12, an in-window or embedded overlay, `backdrop` null): the backdrop is the view's own surface behind
// the popup in this paint pass (SurfaceBackdropAccess). When that blur cannot be made in this paint (the pane is not ready:
// over the bound, the copy failed, the target is not readable, a layer is open), the popup paints `solidMaterial` (the Solid
// material of its theme) instead, or, when it is null, `material` with an opaque base fill and no backdrop.
void PaintPopupMaterialSurface(ControlHost& host,
                               PopupSurfaceCache& cache,
                               ID2D1Bitmap1* backdrop,
                               const D2D1_RECT_F& rect,
                               float cornerRadiusDip,
                               const PopupMaterialStyle& material,
                               PopupShadowTarget shadowTarget,
                               bool blurViewSurface                    = false,
                               const PopupMaterialStyle* solidMaterial = nullptr) noexcept;
// The surface cache of the menu popup whose content control this is, or null (DxUi.Menu.cpp; the retained-cache registry).
[[nodiscard]] PopupSurfaceCache* FindMenuPopupSurfaceCache(const Control& control) noexcept;
// Tests: the material a menu popup resolves for `theme` (its surface is drawn with kPopupRoundSmallCornerRadiusDip corners),
// with its shadow drawn (drawShadow true), as the shared surface draws it over content; the popup window itself draws none.
[[nodiscard]] PopupMaterialStyle ResolveMenuPopupMaterialForTest(const ThemePalette& theme) noexcept;
// The material a menu popup window paints (MenuContentControl::Paint): with DWM's backdrop (`systemBackdrop`) the theme's, without
// it the Solid material (review M6), unless a test installed a backdrop capture (`appBackdropBlur`).
[[nodiscard]] PopupMaterialStyle ResolveMenuPopupWindowMaterialForTest(const ThemePalette& theme, bool systemBackdrop, bool appBackdropBlur) noexcept;
// The resources this thread has created so far (every counted kind a popup surface makes): a frame that made any draws the
// per-paint way (DxUi.cpp, PaintPopupMaterialSurface).
[[nodiscard]] uint64_t PopupResourceCreations() noexcept;
// The backdrop layer's rounded clip, kept while its shape stays the same.
[[nodiscard]] bool EnsurePopupClipGeometry(ID2D1DeviceContext& dc, PopupBackdropState& state, const D2D1_ROUNDED_RECT& shape) noexcept;
// The capture blurred once into a bitmap (made before the surface draws; never in a verifier's reference paint).
void EnsurePopupBlurredBackdrop(ID2D1DeviceContext& dc, PopupBackdropState& state, ID2D1Bitmap1* source, float blurDip) noexcept;
// The blurred backdrop in its rounded layer, alone (PaintTransientSurface; PaintPopupMaterialSurface uses it too).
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
                             bool createLayer) noexcept;

// W5.12 (Specs/Core/Core_PerformanceAndResources.md, "Overlay backdrops"): an in-window or embedded overlay blurs the view's own
// surface, as it is in the paint pass that draws the overlay, never a picture kept from its open. Each pane, at its own paint,
// copies its own read extent of the surface and downsamples it (the pyramid), blurs the smallest level, cropped to the extent,
// into a scratch bitmap and draws that scaled up inside its rounded clip. No pane reuses a copy made for another pane (review N1:
// controls draw on the device context directly, so what was drawn between two panes is not known), so the work of a frame is
// bounded by the panes' own areas. Everything is made on a context of the cache's own, so the paint clip, layers and transform
// of the frame touch none of it, and a pane draws only in a pass whose area encloses its read extent, so a region frame draws
// what a whole frame draws (the extent is recorded as a clip-dependent drawing: a region rectangle that meets it grows to it,
// W4.9). The scratch bitmaps are retained and shared: one pane uses them at a time.
struct SurfaceBackdropCache
{
    // Bound of a pane's copy (ControlHost::_surfaceBackdropCache): a pane whose read extent exceeds it draws no blur. Every
    // scratch bitmap has its own bound, enforced where it is made
    // (EnsureBackdropScratch refuses a larger one and never grows past it): the copy kMaxCopyBytes, level k (half, quarter,
    // eighth) kMaxCopyBytes / 4^(k+1) (together under a third), the blur's input and its result kMaxPaneBytes each, and the
    // padding run kMaxPaddingBytes. So the row's resident bytes stay under kMaxResidentBytes, 7/3 of kMaxCopyBytes and the
    // padding run (review M3).
    static constexpr uint32_t kMaxLevels        = 3u; // a factor of at most 8
    static constexpr uint64_t kMaxCopyBytes     = 16u * 1024u * 1024u;
    static constexpr uint64_t kMaxPaneBytes     = kMaxCopyBytes / 2u;
    static constexpr uint64_t kMaxPaddingBytes  = (uint64_t{1u} << kMaxLevels) * 4u; // one row of at most factor - 1 pixels
    static constexpr uint64_t kMaxResidentBytes = kMaxCopyBytes * 7u / 3u + kMaxPaddingBytes;

    wil::com_ptr<ID2D1Device> device;                 // every object below was made on it
    const ID2D1DeviceContext* frameContext = nullptr; // the frame's context the copy was read for (identity only)
    wil::com_ptr<ID2D1DeviceContext> context;         // the cache's own context, drawing only into the scratch bitmaps
    wil::com_ptr<ID2D1Bitmap1> copy;                  // the view's pixels of one pane's read extent, at the target's format
    // One run of the copy's padding (review N8): the corner pixel repeated along one padding row, at the copy's format. The
    // corner block of a copy padded at both edges is copied from it row by row (a bitmap is never copied onto itself).
    wil::com_ptr<ID2D1Bitmap1> padding;
    std::array<wil::com_ptr<ID2D1Bitmap1>, kMaxLevels> levels;
    wil::com_ptr<ID2D1Bitmap1> input;   // the pane's extent at the smallest level, copied to its origin: the blur's input
    wil::com_ptr<ID2D1Bitmap1> blurred; // one pane's blur at the smallest level, reused pane after pane
    wil::com_ptr<ID2D1Effect> crop;
    wil::com_ptr<ID2D1Effect> blur;
    // Reviews N6 and N7: the read extents of the panes that asked for the scratch and whose pixels no pass has painted over
    // since (a pane culled by region frames elsewhere still shows its blur). A pass whose area encloses an extent removes it
    // (the pane, if still there, asks again in that pass); at the end of a frame with none left the cache is released. Over
    // kMaxShownExtents, the last one is the union of the rest.
    static constexpr size_t kMaxShownExtents = 4u;
    std::array<RECT, kMaxShownExtents> shownPx{};
    size_t shownCount = 0u;

    [[nodiscard]] size_t Entries() const noexcept;
    [[nodiscard]] uint64_t ResidentBytes() const noexcept;
};

// What SurfaceBackdropAccess::Prepare made of a pane in this paint pass.
enum class SurfaceBackdropPaneState : uint8_t
{
    Unavailable, // the blur cannot be made in this paint (or the pane asks for none): the pane is the Solid surface (rule 4)
    Ready,       // the pane's blur is in the cache's blurred scratch
    // The pass does not reach the pane's read extent (a region rectangle elsewhere): its pixels are not repainted in this pass,
    // so the pane keeps its requested material and draws no blur, and nothing of it is remade (review N3).
    OutsidePass,
};

// One pane's place in the view, worked out by SurfaceBackdropAccess::Prepare.
struct SurfaceBackdropPane
{
    RECT panePx{};   // the pane's box in device pixels of the view
    RECT extentPx{}; // what its blur reads: the box and the blur's reach, on the factor's grid, clamped to the view
    uint32_t factor                = 1u;
    SurfaceBackdropPaneState state = SurfaceBackdropPaneState::Unavailable;

    [[nodiscard]] bool Ready() const noexcept
    {
        return state == SurfaceBackdropPaneState::Ready;
    }
    // The blur cannot be made: the pane draws the Solid surface for this paint.
    [[nodiscard]] bool Unavailable() const noexcept
    {
        return state == SurfaceBackdropPaneState::Unavailable;
    }
};

struct SurfaceBackdropAccess final
{
    // Works out `pane` for `rect` (world space under the current transform) blurred with `blurDip`, records its read extent as a
    // clip-dependent drawing and, when the pass may read it, copies that extent, builds its pyramid and blurs the pane. Called
    // before the pane draws anything (its shadow included).
    static void Prepare(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_RECT_F& rect, float blurDip, SurfaceBackdropPane& pane) noexcept;
    // Draws a prepared pane's blur inside the rounded `rect` at `opacity`; nothing when it is not ready.
    static void Draw(ControlHost& host,
                     ID2D1DeviceContext& dc,
                     PopupBackdropState& clip,
                     const SurfaceBackdropPane& pane,
                     const D2D1_RECT_F& rect,
                     float cornerRadiusDip,
                     float opacity) noexcept;
    // A frame's passes are painted, whole or regional (before the verifier's reference paint): when no pane that asked for the
    // backdrop is left unpainted-over, the cache is released (reviews L1, N6 and N7).
    static void EndFrame(ControlHost& host) noexcept;
    // A paint pass starts (PaintExtentAccess::SetClip, the verifier's reference paints included): the device context's target
    // now is the surface this pass paints; a pane on any other target (a page snapshot, an off-screen bitmap) is the Solid
    // surface (review N2). Outside the verifier, the shown extents the pass's area encloses are removed.
    static void BeginPass(ControlHost& host) noexcept;
    // Every layer the library pushes while controls paint goes through these (review N2), so a pane inside one is the Solid
    // surface: the layer's content reaches the target only when it closes. A layer pushed by application code is not seen.
    // PopLayer pops what one PushLayer pushed; CountedPaintLayer pairs them on every path.
    static void PushLayer(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_LAYER_PARAMETERS1& parameters, ID2D1Layer* layer) noexcept;
    static void PushLayer(ControlHost& host, ID2D1RenderTarget& target, const D2D1_LAYER_PARAMETERS& parameters, ID2D1Layer* layer) noexcept;
    static void PopLayer(ControlHost& host, ID2D1RenderTarget& target) noexcept;
    // The count alone, for a caller that pops the layer itself (RenderEffectsAccess::Pop, whose context may be gone).
    static void NoteLayerPopped(ControlHost& host) noexcept;
    static void Release(ControlHost& host) noexcept;
    [[nodiscard]] static size_t Entries(const ControlHost& host) noexcept;
    [[nodiscard]] static uint64_t ResidentBytes(const ControlHost& host) noexcept;
};

// A layer pushed through SurfaceBackdropAccess::PushLayer and popped when the object goes, on every path (review N2).
class CountedPaintLayer final
{
public:
    CountedPaintLayer(ControlHost& host, ID2D1RenderTarget& target, const D2D1_LAYER_PARAMETERS& parameters, ID2D1Layer* layer) noexcept
        : _host(host),
          _target(target)
    {
        SurfaceBackdropAccess::PushLayer(host, target, parameters, layer);
    }
    CountedPaintLayer(ControlHost& host, ID2D1DeviceContext& dc, const D2D1_LAYER_PARAMETERS1& parameters, ID2D1Layer* layer) noexcept
        : _host(host),
          _target(dc)
    {
        SurfaceBackdropAccess::PushLayer(host, dc, parameters, layer);
    }
    ~CountedPaintLayer()
    {
        SurfaceBackdropAccess::PopLayer(_host, _target);
    }
    CountedPaintLayer(const CountedPaintLayer&)            = delete;
    CountedPaintLayer& operator=(const CountedPaintLayer&) = delete;
    CountedPaintLayer(CountedPaintLayer&&)                 = delete;
    CountedPaintLayer& operator=(CountedPaintLayer&&)      = delete;

private:
    ControlHost& _host;
    ID2D1RenderTarget& _target;
};

inline constexpr auto kTextDrawOptions = static_cast<D2D1_DRAW_TEXT_OPTIONS>(D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);

// W2.8 (Specs/Core/Core_PerformanceAndResources.md, "Format and brush caches"). While an active scope lives, a color drawn
// through the host's keyed brushes that the keyed map does not hold is drawn through the host's transition brushes instead
// of becoming a keyed entry: each such request of a frame takes a brush no earlier request of that frame took and sets its
// color, and the next frame reuses the same brushes. The pool grows to the frame's need, at most
// ControlHost::kTransitionBrushPoolLimit; past it a request is served by the one shared fallback brush and counted
// (frame.transitionBrushFallbacks), never by a keyed entry (W5.4). Library paint code opens a scope only while a color
// transition is in progress and never keeps such a brush beyond the call that drew with it.
// - A plain scope (a Tree row's fade) sends every color the keyed map does not hold to the transition brushes; within one
//   frame, its requests for one exact color take one brush (W5.5).
// - A noted-colors scope (W5.4: the controls' motion) sends only the colors noted in between while it is the thread's
//   innermost scope (Note: MixMotionColor, a fading focus ring, a hover or focus blend in flight); any other color (both
//   ends equal, a progress at 0 or 1, a constant) is keyed as outside a scope, so a scope that never closes (a looping
//   control) still keys its constant colors. Past kNotedColorLimit distinct notes the scope sends every uncached color to
//   the transition brushes, as a plain scope does, and counts each lost note (frame.transitionBrushFallbacks).
class TransitionBrushScope final
{
public:
    TransitionBrushScope(const ControlHost& host, bool active) noexcept : TransitionBrushScope(host, active, false)
    {
    }
    struct NotedColors final
    {
    };
    TransitionBrushScope(const ControlHost& host, bool active, NotedColors) noexcept : TransitionBrushScope(host, active, true)
    {
    }
    ~TransitionBrushScope()
    {
        if (_host)
        {
            --_host->_transitionBrushScopes;
            t_innermost = _outer;
        }
    }
    TransitionBrushScope(const TransitionBrushScope&)            = delete;
    TransitionBrushScope& operator=(const TransitionBrushScope&) = delete;
    TransitionBrushScope(TransitionBrushScope&&)                 = delete;
    TransitionBrushScope& operator=(TransitionBrushScope&&)      = delete;

    static constexpr size_t kNotedColorLimit = 32u;

    // A brush set to `color` that no keyed entry owns, for code that sets its own colors before each draw
    // (DrawButtonChrome): a keyed brush must keep its color.
    [[nodiscard]] static ID2D1SolidColorBrush* ScratchBrush(const ControlHost& host, const D2D1_COLOR_F& color)
    {
        return host.GetTransitionBrush(color, true);
    }
    // Notes `color` as in between for the thread's innermost noted-colors scope; nothing without one. Allocates nothing.
    static void Note(const D2D1_COLOR_F& color) noexcept
    {
        TransitionBrushScope* const scope = t_innermost;
        if (! scope || ! scope->_noted)
            return;
        const uint32_t key = PackColor(color);
        if (IsNoted(*scope->_host, key, color))
            return;
        // Each note past the limit is lost and counted, also after the first (the scope then serves every uncached color).
        if (! scope->_overflowed && scope->_count < kNotedColorLimit)
        {
            scope->_keys[scope->_count]     = key;
            scope->_colors[scope->_count++] = color;
            return;
        }
        scope->_overflowed = true;
        ++Detail::Work().frame.transitionBrushFallbacks;
    }
    // Whether exactly `color` (under `key`) was noted in between in the thread's innermost scope, a noted-colors scope open on
    // `host`: such a color takes a transition brush even when a keyed brush holds its key, so a motion's need of transition
    // brushes is the same on every frame of it (no in-between color that rounds to a keyed one on one frame and not on the
    // next); a constant color that happens to share the key of a noted one is not noted.
    [[nodiscard]] static bool IsNoted(const ControlHost& host, uint32_t key, const D2D1_COLOR_F& color) noexcept
    {
        const TransitionBrushScope* const scope = t_innermost;
        if (! scope || scope->_host != &host || ! scope->_noted)
            return false;
        for (size_t index = 0u; index < scope->_count; ++index)
            if (scope->_keys[index] == key && scope->_colors[index].r == color.r && scope->_colors[index].g == color.g && scope->_colors[index].b == color.b &&
                scope->_colors[index].a == color.a)
                return true;
        return false;
    }
    // Whether a request on `host` for a color that the keyed map does not hold takes a transition brush, while a scope is open
    // on that host: always in a plain scope (and in a noted-colors scope past its limit), else only a noted color.
    [[nodiscard]] static bool TakesTransitionBrush(const ControlHost& host, uint32_t key, const D2D1_COLOR_F& color) noexcept
    {
        const TransitionBrushScope* const scope = t_innermost;
        if (! scope || scope->_host != &host || ! scope->_noted || scope->_overflowed)
            return true;
        return IsNoted(host, key, color);
    }
    // Whether the thread's innermost scope is a plain scope open on `host` (a Tree row's fade, W5.5): its requests share a
    // transition brush per color within a frame (ControlHost::_sharedTransitionColors).
    [[nodiscard]] static bool SharesColors(const ControlHost& host) noexcept
    {
        const TransitionBrushScope* const scope = t_innermost;
        return scope && scope->_host == &host && ! scope->_noted;
    }

private:
    TransitionBrushScope(const ControlHost& host, bool active, bool noted) noexcept : _host(active ? &host : nullptr), _noted(noted)
    {
        if (_host)
        {
            ++_host->_transitionBrushScopes;
            _outer      = t_innermost;
            t_innermost = this;
        }
    }

    static inline thread_local TransitionBrushScope* t_innermost = nullptr;
    const ControlHost* _host                                     = nullptr;
    TransitionBrushScope* _outer                                 = nullptr;
    // Left uninitialised (W5.4 review A, L-A5): a scope opens on every paint of a control that may move, and only the first
    // _count entries are ever read.
    std::array<uint32_t, kNotedColorLimit> _keys;
    std::array<D2D1_COLOR_F, kNotedColorLimit> _colors;
    uint8_t _count   = 0u;
    bool _noted      = false;
    bool _overflowed = false;
};

// Whether a hover or focus progress is between its two states: the colors blended from it are a transition's.
[[nodiscard]] constexpr bool IsColorTransitionProgress(float progress) noexcept
{
    return progress > 0.0f && progress < 1.0f;
}

// Draws `text` in `format` into `rect` as DrawText would, with the host's retained layout of it when the host serves one
// (TextLayoutCacheAccess): the layout drawn at the box's origin with the same options. An empty string draws nothing.
void DrawHostText(ControlHost& host,
                  ID2D1RenderTarget* target,
                  std::wstring_view text,
                  IDWriteTextFormat* format,
                  const D2D1_RECT_F& rect,
                  ID2D1Brush* brush,
                  D2D1_DRAW_TEXT_OPTIONS options) noexcept;
// The same box given as its origin and its size. A control whose box moves over fractional positions passes its nominal size
// here, so the box is not bottom - top of two moved positions (which lands on neighbouring floats from frame to frame and
// would be a new key of the host's layout table each time).
void DrawHostText(ControlHost& host,
                  ID2D1RenderTarget* target,
                  std::wstring_view text,
                  IDWriteTextFormat* format,
                  D2D1_POINT_2F origin,
                  D2D1_SIZE_F size,
                  ID2D1Brush* brush,
                  D2D1_DRAW_TEXT_OPTIONS options) noexcept;
// DrawCenteredText's format and brush, drawn at `origin` with the box size `size` (see the DrawHostText above).
void DrawCenteredTextBox(ControlHost& host,
                         std::wstring_view text,
                         D2D1_POINT_2F origin,
                         D2D1_SIZE_F size,
                         FontRole fontRole,
                         const D2D1_COLOR_F& color,
                         DWRITE_TEXT_ALIGNMENT alignment,
                         DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                         bool wrap,
                         FlowDirection flowDirection) noexcept;
// DrawDisclosureChevron whose glyph box has the size `glyphBox` (the rotation and the checks still use `rect`).
void DrawDisclosureChevron(ControlHost& host,
                           const D2D1_RECT_F& rect,
                           D2D1_SIZE_F glyphBox,
                           float expandedProgress,
                           const D2D1_COLOR_F& color,
                           ChevronDirection collapsedDirection) noexcept;

void DrawCenteredText(ControlHost& host,
                      std::wstring_view text,
                      const D2D1_RECT_F& rect,
                      FontRole fontRole,
                      const D2D1_COLOR_F& color,
                      DWRITE_TEXT_ALIGNMENT alignment               = DWRITE_TEXT_ALIGNMENT_CENTER,
                      DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                      bool wrap                                     = false,
                      FlowDirection flowDirection                   = FlowDirection::LeftToRight,
                      IDWriteTextFormat* configuredFormat           = nullptr);
#if DXUI_ENABLE_DIAGNOSTICS
extern thread_local uint64_t testMnemonicLayoutCreations;
#endif
void DrawTextWithMnemonic(ControlHost& host,
                          std::wstring_view text,
                          const D2D1_RECT_F& rect,
                          FontRole fontRole,
                          const D2D1_COLOR_F& color,
                          wchar_t mnemonic,
                          DWRITE_TEXT_ALIGNMENT alignment               = DWRITE_TEXT_ALIGNMENT_CENTER,
                          DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment = DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                          bool wrap                                     = false,
                          FlowDirection flowDirection                   = FlowDirection::LeftToRight);

[[nodiscard]] ButtonVisualStyle ResolveButtonVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool primary, bool toggled) noexcept;
[[nodiscard]] ButtonVisualStyle ResolveButtonVisualStyle(const ThemePalette& theme,
                                                         bool enabled,
                                                         bool hovered,
                                                         bool pressed,
                                                         bool focused,
                                                         bool keyboardFocused,
                                                         bool primary,
                                                         float hoverStrength,
                                                         float focusStrength,
                                                         bool toggled) noexcept;
// The text offset, on both axes, of every enabled pressed look of the resolver above; every other look has none.
inline constexpr float kButtonPressedTextOffsetDip = 1.0f;
// The inner dot of a selected RadioButton: rest 8 DIP, pressed 6 DIP, hover 10 DIP (spec 3.3), continuous with the hover amount
// (W5.4: the hover progress grows the dot as the Toggle's grows its knob, with no jump half way).
[[nodiscard]] constexpr float RadioButtonDotDiameterDip(bool pressed, float hoverAmount) noexcept
{
    return pressed ? 6.0f : 8.0f + 2.0f * hoverAmount;
}
[[nodiscard]] D2D1_COLOR_F ResolveHighContrastInk(const ThemePalette& theme) noexcept;
// A mark the other themes draw in a selection colour. In a high-contrast theme it keeps that colour when it reads
// on the window (4.5 to 1) and otherwise takes the high-contrast ink; outside high contrast it is returned as given.
[[nodiscard]] D2D1_COLOR_F ResolveHighContrastMark(const ThemePalette& theme, const D2D1_COLOR_F& preferred) noexcept;
[[nodiscard]] D2D1_COLOR_F ResolveHyperlinkInk(const ThemePalette& theme, bool enabled) noexcept;
[[nodiscard]] ToggleVisualStyle ResolveToggleVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool checked) noexcept;
[[nodiscard]] ToggleVisualStyle ResolveToggleVisualStyle(const ThemePalette& theme,
                                                         bool enabled,
                                                         bool hovered,
                                                         bool pressed,
                                                         bool focused,
                                                         bool keyboardFocused,
                                                         bool checked,
                                                         float hoverStrength,
                                                         float focusStrength) noexcept;
[[nodiscard]] CheckboxVisualStyle ResolveCheckboxVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool checked) noexcept;
[[nodiscard]] CheckboxVisualStyle ResolveCheckboxVisualStyle(const ThemePalette& theme,
                                                             bool enabled,
                                                             bool hovered,
                                                             bool pressed,
                                                             bool focused,
                                                             bool keyboardFocused,
                                                             bool checked,
                                                             float hoverStrength,
                                                             float focusStrength) noexcept;
[[nodiscard]] ComboBoxVisualStyle ResolveComboBoxVisualStyle(
    const ThemePalette& theme, ComboBoxVariant variant, bool enabled, bool hovered, bool popupOpen, bool focused, bool keyboardFocused) noexcept;
// What a frame drawn around a ComboBox from its states (the TagPicker's, W5.4) reads of the box's motion: the box's focus
// progress as its own field shows it at the host's clock (its target at rest and in High Contrast, where focus does not fade),
// and the field while it moves (null at rest), whose frames the frame's control asks for. The frame's focus runs no motion of
// its own. (The Edit variant the TagPicker draws has no open look, and the frame's hover is the picker's own.)
namespace Detail
{
class AnimatedFloat;
}
struct ComboBoxMotionAccess
{
    struct ShownFocus final
    {
        float progress                      = 0.0f;
        float rest                          = 0.0f;
        const Detail::AnimatedFloat* moving = nullptr;
    };
    [[nodiscard]] static ShownFocus Focus(const ComboBox& comboBox, const ControlHost& host) noexcept;
};
// A TagPicker's inner box telling the picker around it that its hover changed: the host tells a hover change to the hovered
// control alone. A change that lands at once is the picker's at once, as its own is (TagPicker::OnHoverChanged), and asks no
// tick; one that moves still reaches the picker at its paint.
struct TagPickerHoverAccess
{
    // Last in the box's OnHoverChanged: the repaint it asks can run the application's code, which may destroy the picker.
    static void InnerHoverChanged(Control* parent, const ComboBox& box, ControlHost& host) noexcept;
};
// W10.3: the placeholder of a cell whose row the model has not got (Pending) or could not get (Failed), derived from the
// row's opaque fill and its text: a tint in ordinary contrast (the text over the fill at 10 %, 12 % in dark, 25 % on a
// selected row; errorText at 20 % for a failed row), a 1 DIP outline and no fill in High Contrast (GrayText, the selection
// text on a selected row, errorText for a failed row).
struct GridPlaceholderVisualStyle final
{
    D2D1_COLOR_F fill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F outline = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};
[[nodiscard]] GridPlaceholderVisualStyle ResolveGridPlaceholderVisualStyle(
    const ThemePalette& theme, const D2D1_COLOR_F& opaqueRowFill, const D2D1_COLOR_F& rowText, bool selected, bool failed) noexcept;
// W10.3: the colour of a failed row's text, shared by the Grid and the Tree: errorText (in High Contrast too, the role of the
// failed outline), the row's own text on a selected row (the selection's text), and the row's own text wherever errorText would
// not reach 4.5:1 over the row's opaque fill.
[[nodiscard]] D2D1_COLOR_F ResolveFailedRowTextColor(const ThemePalette& theme,
                                                     const D2D1_COLOR_F& opaqueRowFill,
                                                     const D2D1_COLOR_F& rowText,
                                                     bool selected) noexcept;
// The text a failed row shows when the application set none (the UI Automation name keeps its own copy, in Accessibility.cpp).
inline constexpr std::wstring_view kDefaultFailedStateText = L"Unavailable";
namespace Detail
{
// W10.3: a failed row's text as its Grid or Tree lays it out: one layout, made once and reused while the text, the format (held,
// so its address is never another format's), the DPI and the box's height are the same and the box's width fits the text as the
// layout does; a box too narrow for the whole text sets the layout's width (its ellipsis then ends the line there).
struct FailedRowText final
{
    wil::com_ptr<IDWriteTextLayout> layout;
    wil::com_ptr<IDWriteTextFormat> format;
    wil::com_ptr<IDWriteInlineObject> ellipsis;
    std::wstring text;
    float dpi             = 0.0f;
    float widthDip        = 0.0f; // the layout's maximum width
    float heightDip       = 0.0f;
    float naturalWidthDip = 0.0f; // the whole text on one line
};
} // namespace Detail
// Draws `text` in `box` in the font of `role`, from the leading edge of `flowDirection`, vertically centred, on one line ended by an
// ellipsis at the box's trailing edge, through the layout `slot` keeps. No allocation and no layout while the slot's key holds.
void DrawFailedRowText(ControlHost& host,
                       std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter>& slot,
                       std::wstring_view text,
                       FontRole role,
                       const D2D1_RECT_F& box,
                       const D2D1_COLOR_F& color,
                       FlowDirection flowDirection) noexcept;
// W10.3, shared by the Grid and the Tree: pending placeholders draw nothing until the pending episode is kPlaceholderGraceMs
// old. Slice 1b: a pending row's placeholders then pulse over the curve.loop period: their opacity dips by
// kPlaceholderPulseDepth at mid-period (full, half, full: 1 - depth * (1 - cos(2 pi phase)) / 2), in steps of
// kPlaceholderPulseStepMs from the instant the episode was shown. A step changes a bar by about a dozen 8-bit levels a
// second, so one repaint of the bars' rows per step, not per frame.
inline constexpr uint64_t kPlaceholderGraceMs     = 150u;
inline constexpr float kPlaceholderPulseDepth     = 0.5f;
inline constexpr uint64_t kPlaceholderPulseStepMs = 50u;
// The pulse step `nowMs` falls in, counted from the origin (0 at or before it).
[[nodiscard]] constexpr uint64_t PlaceholderPulseStep(uint64_t originMs, uint64_t nowMs) noexcept
{
    return nowMs > originMs ? (nowMs - originMs) / kPlaceholderPulseStepMs : 0u;
}
// The opacity of a pulsing placeholder at `nowMs` in an episode shown at `originMs` (the caller handles failed rows, episodes
// not shown and reduced motion, which stay at full opacity).
[[nodiscard]] float PlaceholderPulseOpacity(uint64_t originMs, uint64_t nowMs) noexcept;

// Resolve `target` by walking the live tree under `root`; `target` is never dereferenced unless it is found there,
// so a removed (possibly destroyed) control is a safe argument. Interactive also requires every ancestor to be
// visible and enabled.
[[nodiscard]] bool IsControlInTree(const Control* root, const Control* target) noexcept;
// Nesting depth of ControlHost::PreparePendingPageLayout on this thread: the work counter preparationMembershipSearches
// counts the IsControlInTree searches that start while it is nonzero.
inline thread_local constinit uint32_t g_hostPreparationDepth = 0u;
// Every place the library moves the pointer hit revision (UI_InputAndAccessibility.md, "Pointer hit result"), named so that a
// test can suppress exactly one and show that a scenario then hits a stale control (mutation coverage of the W2.9
// differential). `Key` suppresses the hit-revision comparison of the cached result instead.
enum class HitRevisionSite : uint8_t
{
    None,
    Assign, // Control::Assign and RouteAffects with Affects::Hit
    ComboBoxRebuild,
    ComboBoxOpen,
    ComboBoxClose,
    ComboBoxLayout,
    ScrollOffset,
    PageTransitionStart,
    PageTransitionEnd,
    PageIndicatorCount,
    SliderOrientation,
    SplitterGeometry,
    SplitterPosition,
    OverlayDismissal,
    HostSize,
    HostDpi,
    HostTheme,
    DeviceLoss,
    RootReset,
    SurfaceLoss,
    Key,
};
inline thread_local constinit HitRevisionSite g_suppressedHitRevisionSiteForTest = HitRevisionSite::None;
[[nodiscard]] inline bool HitRevisionSiteLive(HitRevisionSite site) noexcept
{
    return site != g_suppressedHitRevisionSiteForTest;
}
// A library control's hit-testing state changed (Control::InvalidateHitTest), at a named site.

inline void NoteHitTestChange(Control& control, HitRevisionSite site) noexcept

{
    if (! HitRevisionSiteLive(site))
        return;
    // A scroll offset moves content under its viewport and nothing in it (W8.3): UI Automation moves that scroll scope alone.
    if (site == HitRevisionSite::ScrollOffset)
        ControlModelQueryAccess::InvalidateHitTestForScroll(control);
    else
        control.InvalidateHitTest();
} // Control::Assign's equality (AssignEquality::Same) for the public value types the library's setters store that have no
// operator==: every member, so that an unchanged value routes nothing and a changed one is stored. One inline definition
// here, found by argument-dependent lookup wherever the library instantiates Same for these types.
[[nodiscard]] inline bool SameAssignedValue(const ThroughputGraphHueWeight& a, const ThroughputGraphHueWeight& b) noexcept
{
    return AssignEquality::Same(a.hueDegrees, b.hueDegrees) && AssignEquality::Same(a.weight, b.weight) && a.colorSlot == b.colorSlot;
}
[[nodiscard]] inline bool SameAssignedValue(const ThroughputGraphSample& a, const ThroughputGraphSample& b) noexcept
{
    return AssignEquality::Same(a.value, b.value) && AssignEquality::Same(a.hueDegrees, b.hueDegrees) && a.colorSlot == b.colorSlot &&
           a.hueWeightCount == b.hueWeightCount && AssignEquality::Same(a.hueWeights, b.hueWeights);
}
[[nodiscard]] inline bool SameAssignedValue(const MenuBarItem& a, const MenuBarItem& b) noexcept
{
    return a.text == b.text && a.mnemonic == b.mnemonic && a.enabled == b.enabled && a.rightJustified == b.rightJustified && a.sourceIndex == b.sourceIndex;
}
[[nodiscard]] inline bool SameAssignedValue(const StatusStrip::Section& a, const StatusStrip::Section& b) noexcept
{
    return a.text == b.text && AssignEquality::Same(a.widthDip, b.widthDip) && a.alignment == b.alignment && a.leadingEllipsis == b.leadingEllipsis;
}
[[nodiscard]] inline bool SameAssignedValue(const ComboBox::Item& a, const ComboBox::Item& b) noexcept
{
    return a.value == b.value && a.display == b.display;
}
[[nodiscard]] inline bool SameAssignedValue(const GridSortSpec& a, const GridSortSpec& b) noexcept
{
    return a.columnIndex == b.columnIndex && a.direction == b.direction;
}
[[nodiscard]] inline bool SameAssignedValue(const FlexChildOptions& a, const FlexChildOptions& b) noexcept
{
    return AssignEquality::Same(a.constraints.minimumDip, b.constraints.minimumDip) &&
           AssignEquality::Same(a.constraints.maximumWidthDip, b.constraints.maximumWidthDip) &&
           AssignEquality::Same(a.constraints.maximumHeightDip, b.constraints.maximumHeightDip) && AssignEquality::Same(a.explicitSizeDip, b.explicitSizeDip) &&
           AssignEquality::Same(a.grow, b.grow) && a.alignment == b.alignment;
}
[[nodiscard]] inline bool SameAssignedValue(const HsvColor& a, const HsvColor& b) noexcept
{
    return AssignEquality::Same(a.hue, b.hue) && AssignEquality::Same(a.saturation, b.saturation) && AssignEquality::Same(a.value, b.value);
} // Control::Assign for a library setter whose hit-test change keeps its own named site, so that the hit revision's mutation
// coverage can still suppress that site alone: Affects::Hit moves the revision at site instead of HitRevisionSite::Assign.
struct AssignAccess
{
    template <typename Field, typename Value, typename OnStored>
    static bool Assign(Control& control, HitRevisionSite site, Field&& field, Value&& value, Control::Affects affects, OnStored&& onStored)
    {
        if (AssignEquality::Same(field, value))
            return false;
        AssignEquality::Detail::Store(field, std::forward<Value>(value));
        const std::weak_ptr<int> lifetime = control._lifetimeToken;
        std::forward<OnStored>(onStored)();
        if (! lifetime.expired())
            control.RouteAffectsAt(affects, static_cast<uint8_t>(site));
        return true;
    }
    // Animated assignment (W5.2, DxUi.AnimatedAssignment.h): the control's host, its lifetime and its routing.
    [[nodiscard]] static ControlHost* Host(const Control& control) noexcept
    {
        return control.GetHost();
    }
    [[nodiscard]] static std::weak_ptr<int> Lifetime(const Control& control) noexcept
    {
        return control._lifetimeToken;
    }
    static void Route(Control& control, Control::Affects affects) noexcept
    {
        control.RouteAffects(affects);
    }
    // An animated frame: attested paint invalidation only, no accessibility geometry mark.
    static void InvalidateFrame(Control& control) noexcept
    {
        control.RequestInvalidate();
    }
    // An animated frame of a field that moves geometry (W5.3: a render transform or clip), before its repaint: the hit
    // revision and UI Automation's geometry mark (Control::InvalidateHitTest), so the repaint that follows is the attested
    // part of that geometry move.
    static void InvalidateFrameGeometry(Control& control) noexcept
    {
        control.InvalidateHitTest();
    }
};
namespace Detail
{
// A host change that is running, on the owner thread's stack, innermost first (as NativeHostCall): application code run by it may
// destroy the host that is left or the one that is joined. A host finds only its own tree when it goes; a control that is taken out,
// or not yet in, is in no tree, so ~ControlHost takes what these records name off it (ReleaseHostChanges).
struct HostChange;
// The walks of the containers (Panel, PageHost, Expander) over their children: some may still be on the host that is left, some on the
// host that is joined already.
inline thread_local HostChange* g_hostWalks = nullptr;
// The changes Control::PropagateHost makes: the control's own, without its children.
inline thread_local HostChange* g_hostMoves = nullptr;
struct HostChange final
{
    // `controlLifetime` outlives the record.
    HostChange(HostChange*& records, Control& changing, const std::weak_ptr<int>& controlLifetime, const ControlHost* leaves, ControlHost* joins) noexcept
        : control(&changing),
          lifetime(controlLifetime),
          left(leaves),
          joined(joins),
          outer(records),
          chain(records)
    {
        records = this;
    }
    ~HostChange()
    {
        chain = outer;
    }
    HostChange(const HostChange&)            = delete;
    HostChange& operator=(const HostChange&) = delete;
    HostChange(HostChange&&)                 = delete;
    HostChange& operator=(HostChange&&)      = delete;

    Control* control; // read only while `lifetime` says that it exists
    const std::weak_ptr<int>& lifetime;
    const ControlHost* left;
    ControlHost* joined;
    // Of a move: `control` stands on the host it joins; and the move is over, its control having been told of another host since, or
    // the host it joins being destroyed, or the one it leaves before it has arrived.
    bool arrived    = false;
    bool superseded = false;
    // Of a walk: the children it holds itself while they leave (Panel::ClearChildren), in no tree and no longer the container's.
    std::vector<std::unique_ptr<Control>>* held = nullptr;
    // The one of them whose detach is running, which may destroy it: its slot is read only while the lifetime says that it exists.
    const Control* leaving                    = nullptr;
    const std::weak_ptr<int>* leavingLifetime = nullptr;
    HostChange* outer;
    HostChange*& chain;
};
// `host` is being destroyed: every control a running host change left on it, or put on it, leaves it.
void ReleaseHostChanges(ControlHost& host) noexcept;
} // namespace Detail
// Item icon text (Grid cells, Tree rows): private-use glyphs need the icon font; letters, digits and symbols keep the
// small UI font, which the icon font would draw as missing-glyph boxes.
[[nodiscard]] bool IconTextUsesIconFont(std::wstring_view iconText) noexcept;
[[nodiscard]] FontRole ResolveIconTextFontRole(std::wstring_view iconText) noexcept;
[[nodiscard]] bool IsControlEffectivelyInteractive(const Control* root, const Control* target) noexcept;
// After a press handler returned: whether its gesture still owns the pointer. False when the handler's own nested work
// already ended a secondary press (a blocking menu loop consumed the release) or gave the pointer to another window (a
// popup that took capture): capturing then would strand a gesture with no button down, or close the popup. Window-less
// and embedded hosts, whose input the application delivers, keep capturing.
[[nodiscard]] bool PressStillOwnsPointer(const ControlHost& host, bool rightButton) noexcept;
// W5.8: a DxUi menu's modal loop routed the lift of touch or pen contact `pointerId` on window `hwnd` itself. The window's
// host on this thread learns it silently (no control sees it). Returns whether the contact pressed the secondary button, or
// nothing when that host does not track it as pressed (its press went to the menu too).
std::optional<bool> TakeMenuLoopContactLift(HWND hwnd, uint32_t pointerId) noexcept;
// Whether `hwnd` is the window of a DxUi window host on this thread.
[[nodiscard]] bool IsThreadWindowHost(HWND hwnd) noexcept;
// The touch or pen contact whose press handler opens a DxUi menu on `ownerHwnd`, or 0 (the mouse, the keyboard, a contact's
// own end, or no host of this thread). W5.8 review 5 M-a: the contact a host of this thread (native or embedded, whatever its
// window) is delivering now and that is still pressed; only when no host delivers anything, the one the owner window's host
// is dispatching. `secondButton`, when given, receives whether that contact presses the secondary button.
[[nodiscard]] uint32_t MenuLoopOpeningContact(HWND ownerHwnd, bool* secondButton = nullptr) noexcept;
// The opening contact's lift, which the menu loop routed as the initial release: its host (the one delivering it, else the
// owner window's) learns it silently (no control sees it). Returns whether it pressed the secondary button, or nothing when
// that host no longer tracks it as pressed.
std::optional<bool> TakeMenuLoopOpeningContactLift(HWND ownerHwnd, uint32_t pointerId) noexcept;
// W5.8 review 6: a DxUi menu's modal loop ended; the popup's capture took the release of a mouse press held when it began.
// The host delivering now (the one whose handler ran the loop, whatever it delivers), else the owner window's host on this
// thread, forgets its held mouse press.
void EndMenuLoopMouseHold(HWND ownerHwnd) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Tests only (W5.8): queues `message` and posts the replay message (WndMsg::MenuLoopDebugReplay) to `message.hwnd`. A DxUi
// menu's modal loop that retrieves a replay message handles the oldest queued message instead, as if it had retrieved it:
// Windows refuses to post a WM_POINTER* message, so this is how a test shows what the loop does with one it retrieves.
// Any thread. False when the queue (8 messages) is full or the post fails. A message time of 0 takes the replay's time.
// Diagnostics are always compiled in (DXUI_ENABLE_DIAGNOSTICS is 1), so this seam ships in every build; a replay message
// posted from outside it while the queue is empty is dropped.
[[nodiscard]] bool DebugPostMenuLoopMessageForTest(const MSG& message) noexcept;
// Forgets the queued messages that no loop took.
void DebugClearMenuLoopMessagesForTest() noexcept;
#endif
namespace Detail
{
// Tests only (W10.1): the menu popup's own row arithmetic with no window, device or focus (DxUi.Menu.cpp). It builds a popup
// over `items` with `theme` at `dpi` as a popup's creation does, with no shadow margin, so a point in popup coordinates is a
// point on its surface. When `lateRowHeightsDip` is not empty (one entry per item) the rows are then measured late, as
// PrepareMenuDescriptionLayouts does for described rows: an entry above 0 is that row's height, the rows are built again
// and the content height is taken from them. Otherwise the content height is the sum the rows give, as ComputeMenuSize's is.
// The viewport is `menuWidthDip` by `menuHeightDip`. Every query runs the popup's own function.
class MenuPopupRowsForTest final
{
public:
    MenuPopupRowsForTest(std::span<const MenuFlyoutItem> items,
                         const ThemePalette& theme,
                         std::span<const float> lateRowHeightsDip,
                         float menuWidthDip,
                         float menuHeightDip,
                         UINT dpi);
    ~MenuPopupRowsForTest();
    MenuPopupRowsForTest(const MenuPopupRowsForTest&)            = delete;
    MenuPopupRowsForTest& operator=(const MenuPopupRowsForTest&) = delete;

    [[nodiscard]] float ContentHeightDip() const noexcept;
    [[nodiscard]] bool NeedsScrollbar() const noexcept;
    [[nodiscard]] float ScrollExtentDip() const noexcept; // GetScrollExtent
    [[nodiscard]] float ScrollOffsetDip() const noexcept;
    // The offset set as it is (as the wheel, the track and the thumb set it), then ClampScrollOffset; returns the result.
    float SetScrollOffsetDip(float offsetDip) noexcept;
    [[nodiscard]] D2D1_RECT_F ItemRectDip(size_t index) const noexcept;                 // GetItemRect at the content width
    [[nodiscard]] D2D1_RECT_F VisibleItemRectDip(size_t index) const noexcept;          // GetVisibleItemRect at the current offset
    [[nodiscard]] std::optional<size_t> HitTest(D2D1_POINT_2F pointDip) const noexcept; // HitTestMenuItem
    [[nodiscard]] size_t FirstPaintedItem() const noexcept;                             // the paint's first row at the current offset
    // EnsureItemVisible from the current offset; returns the new offset.
    float RevealItem(size_t index) noexcept;

private:
    struct Popup;
    std::unique_ptr<Popup> _popup;
};

#if DXUI_ENABLE_DIAGNOSTICS
// Tests only (W5.4): a menu popup's slider item with no window, device or focus (DxUi.Menu.cpp), beside MenuPopupRowsForTest.
// It builds a popup over `items` with `theme` at 96 DPI and a `menuWidthDip` wide viewport, and the popup's content control on
// its windowless host, counted as painted (a popup is on screen before a pointer reaches it), so the thumb moves as it does on
// screen. The host's animation clock is the test's. Press, Move and Release drive the slider as the popup's pointer handlers
// do (BeginSliderInteraction, UpdateSliderInteractionAtPoint, the drag's end without a command). Frame sets the clock and runs
// one wake of the content control as the host's schedule runs a due request: the request is taken, the Tick runs, and a Tick
// that asks for more is put back; it returns whether a tick is still asked. Positions are in stops, as
// ContextMenuPopupDebugState reads them (TryGetMenuPopupState).
class MenuPopupSliderForTest final
{
public:
    MenuPopupSliderForTest(std::span<const MenuFlyoutItem> items, const ThemePalette& theme, float menuWidthDip);
    ~MenuPopupSliderForTest();
    MenuPopupSliderForTest(const MenuPopupSliderForTest&)            = delete;
    MenuPopupSliderForTest& operator=(const MenuPopupSliderForTest&) = delete;

    [[nodiscard]] const Control* Content() const noexcept;
    void SetClockMs(uint64_t nowTickMs) noexcept;
    void SetReducedMotion(bool reducedMotion) noexcept;
    void Press(size_t itemIndex, D2D1_POINT_2F pointDip) noexcept;
    void Move(D2D1_POINT_2F pointDip) noexcept;
    void Release() noexcept;
    bool Frame(uint64_t nowTickMs) noexcept;
    [[nodiscard]] bool TickAsked() const noexcept;
    [[nodiscard]] uint32_t Value(size_t itemIndex) const;
    [[nodiscard]] float ShownPosition(size_t itemIndex) const;  // sliderAnimatedPositions
    [[nodiscard]] float TargetPosition(size_t itemIndex) const; // sliderTargetPositions
    // The thumb's position as its motion has it at the host's clock, before the paint holds it inside the track.
    [[nodiscard]] float MotionPosition() const noexcept;
    [[nodiscard]] D2D1_POINT_2F StopPointDip(size_t itemIndex, uint32_t stopIndex) const noexcept; // a stop's centre on the track
    [[nodiscard]] D2D1_RECT_F TrackRectDip(size_t itemIndex) const noexcept;
    [[nodiscard]] D2D1_RECT_F ThumbRectDip(size_t itemIndex) const noexcept; // the thumb as the popup's paint draws it now

private:
    struct Popup;
    std::unique_ptr<Popup> _popup;
};

// Tests only (W5.4): a menu popup's row highlight with no window or focus (DxUi.Menu.cpp). AddMenuPopupContentForTest adds to
// `parent` a popup's content control over `items` with `theme`, `menuWidthDip` wide and as tall as its rows, with no shadow
// margin, its own popup and a closed menu session; it paints the popup at its bounds' origin. SetMenuPopupHighlightForTest sets
// the pointer's and the keys' rows as the popup's handlers set them, then runs the change as InvalidatePopup does (the fade's
// start). SetMenuPopupScrollForTest scrolls as the wheel does; RebuildMenuPopupRowsForTest builds the rows again as a DPI
// relayout does. A scroll given to SetMenuPopupHighlightForTest is set before the change, as the key handler reveals its row.
struct MenuPopupHighlightStateForTest final
{
    bool blockHeld     = false; // the highlight's motion block
    size_t movingSlots = 0u;
    size_t blockBytes  = 0u; // sizeof the block
    size_t popupBytes  = 0u; // sizeof the popup
    std::optional<size_t> hoveredIndex;
    std::optional<size_t> keyboardIndex;
};
[[nodiscard]] Control* AddMenuPopupContentForTest(Panel& parent, std::span<const MenuFlyoutItem> items, const ThemePalette& theme, float menuWidthDip);
void SetMenuPopupHighlightForTest(Control& content,
                                  std::optional<size_t> hoveredIndex,
                                  std::optional<size_t> keyboardIndex,
                                  std::optional<float> scrollOffsetDip = std::nullopt) noexcept;
void SetMenuPopupScrollForTest(Control& content, float offsetDip) noexcept;
void SetMenuPopupHeightForTest(Control& content, float menuHeightDip) noexcept;
void RebuildMenuPopupRowsForTest(Control& content) noexcept;
[[nodiscard]] MenuPopupHighlightStateForTest GetMenuPopupHighlightStateForTest(const Control& content) noexcept;
// The row as the popup's paint draws it, in the view's coordinates (at the content's bounds' origin once painted).
[[nodiscard]] D2D1_RECT_F MenuPopupRowRectForTest(const Control& content, size_t itemIndex) noexcept;
// Tests only: while on, no menu popup reads the pointer for its initial hover, and a pointer message to a popup or to the
// menu's capture changes nothing, so a picture does not depend on where the person's pointer rests. Keys work as ever.
void SetMenuPopupsIgnorePointerForTest(bool ignore) noexcept;
#endif
} // namespace Detail

inline constexpr PCWSTR kNativeAccessibilityTargetProperty = L"DxUi.ControlHost";
// Exact attached HWND lookup for library-owned modal loops; never routes child/foreign window input.
[[nodiscard]] bool DispatchAttachedWindowHostKeyboardMessage(const MSG& message) noexcept;
void RegisterWindowHostAccessibilityTarget(HWND hwnd, ControlHost* host) noexcept;
void UnregisterWindowHostAccessibilityTarget(HWND hwnd, ControlHost* host) noexcept;
void NotifyWindowHostAccessibilityDestroyed(HWND hwnd) noexcept;
// Marks a window host's snapshot stale and posts one coalesced flush, which republishes it and raises what changed for
// clients: StructureChanged when semantic controls were added, removed or replaced, and the focus change when another
// element took focus inside a window that holds the foreground's keyboard focus. Without a client it only marks the
// snapshot; with one, a focus change republishes at once. While the window itself gains focus, the system's focus event
// reports it; a move later in the turn of the gain is left to that event only in a window whose fragment-root GetFocus
// no call has ever begun on, because the first such call reports the moved-to element (see ReporterOfFocusMove).
enum class AccessibilityMutationKind : unsigned
{
    General,
    // Only content changes that cannot alter focus, visibility, enabled state or logical structure.
    ContentOnly,
    // The caller marked the records it changed (NoteAccessibilityRecordChange): the next publication need not be whole (W8.2).
    // Marked is content (a name, a value, a geometry); MarkedFocus a focus move, which keeps the focus path below.
    Marked,
    MarkedFocus,
};
void RefreshWindowHostAccessibilitySnapshot(HWND hwnd, ControlHost* host, AccessibilityMutationKind mutation = AccessibilityMutationKind::General) noexcept;
// An event a host raised or queued for UI Automation, as a test compares two runs (W8.2, DebugSetAccessibilityEventRecorderForTest).
enum class AccessibilityRaisedEventKindForTest : uint8_t
{
    Property,
    Automation,
    Structure,
    Focus,
};
struct AccessibilityRaisedEventForTest final
{
    AccessibilityRaisedEventKindForTest kind = AccessibilityRaisedEventKindForTest::Property;
    long id                                  = 0;
    std::wstring sender;   // The sender's control path ("/0/2"), empty for the window's element.
    uint64_t identity = 0; // The sender's control identity, 0 for the window's element.
    std::wstring oldValue, newValue;
};
using AccessibilityEventRecorderForTest = void (*)(const AccessibilityRaisedEventForTest& event, void* context) noexcept;
// Incremental publication (W8.2; UI_InputAndAccessibility.md, "Incremental publication"). What a precise change asks of the
// next publication of its control's record: its name or value (the record alone, and a label's mnemonic target), its keyboard
// focus (the record and the focused element), or its geometry (the records of its subtree and every bounding rectangle). A
// scroll (W8.3) is a control's content moving under its viewport: for a ScrollPanel nothing in its content changed, so the
// publication moves that scroll scope and shares every record and rectangle; for a Grid or Tree it counts as geometry of that
// control. A scroll is published at once, never coalesced with geometry.
enum class AccessibilityRecordAspect : uint8_t
{
    Name     = 1u,
    Value    = 2u,
    Focus    = 4u,
    Geometry = 8u,
    Scroll   = 16u,
};
namespace Detail
{
// A host's marks since its last publication, kept on its owner thread while a snapshot is published (ControlHost owns them).
// The next publication shares every record no mark names when the host can show that nothing else changed: no whole-window
// mutation was raised, every move of the interaction and hit revisions was a marked one, and every invalidation came from a
// path that declared what it changed. Otherwise, or when the marks overflow, it builds the whole window.
struct AccessibilityRecordMark final
{
    const Control* control = nullptr; // Compared and resolved through the published tree, never dereferenced unchecked.
    std::weak_ptr<int> lifetime;
    uint8_t aspects = 0u;
};
struct AccessibilityRecordMarks final
{
    static constexpr size_t kCapacity = 32u;
    std::array<AccessibilityRecordMark, kCapacity> marks{};
    size_t count                 = 0u;
    bool overflow                = false;
    bool wholeOwed               = true;  // A whole-window mutation, or nothing published yet: the next publication builds.
    bool unattested              = false; // An invalidation that declared nothing since the last publication.
    bool attestNextInvalidate    = false; // One-shot: the next ControlHost::Invalidate is a declared one (AttestedInvalidation).
    bool flushRequested          = false; // Native: a flush was posted for these marks.
    bool dormant                 = false; // Native: already dirty while no client was interested; later marks need no refresh.
    uint64_t epoch               = 0u;    // Moves on every note; a build that saw it move publishes and owes a whole build.
    uint64_t baseGeneration      = 0u;    // The published snapshot these marks apply to.
    uint64_t interactionRevision = 0u;    // The host revisions the published snapshot accounts for, advanced by marked moves.
    uint64_t hitRevision         = 0u;
    // Coalescing of geometry-only publications (W8.2): at most one per kGeometryPublicationIntervalMs on the host's clock,
    // plus one when the layout settles: an embedded view's next update with no geometry mark since the deferral, a window
    // host's schedule wake kGeometrySettleMs after the last deferral (its flushes follow every frame of marks). A deferral
    // made while the clock holds at a wake's time (between the dispatcher's periodic ticks, every reading is the last tick's)
    // is dated at the host's next wake with a later clock: the deferral happened at an unknown time after that reading.
    static constexpr uint64_t kGeometryPublicationIntervalMs = 100u;
    static constexpr uint64_t kGeometrySettleMs              = 32u;
    uint64_t geometryMarks                                   = 0u;    // Moves on every geometry mark.
    uint64_t geometryMarksAtDeferral                         = 0u;    // geometryMarks when the last geometry-only publication was deferred.
    uint64_t geometryDeferredAtMs                            = 0u;    // The host's clock at that deferral.
    uint64_t geometryWakeMs                                  = 0u;    // The latest clock a wake of the host's schedule ran at.
    bool geometryDeferralUndated                             = false; // That deferral read a held clock: the next later wake dates it.
    uint64_t lastGeometryPublicationMs = 0u; // The host's clock at the last publication that carried a geometry mark, one made for a client's request included.
    bool geometryPublished             = false; // lastGeometryPublicationMs is set.
    bool geometryDeferred = false; // A geometry-only publication waits for the interval or the settle; a client's request that published it spends it.
    bool geometryDue      = false; // The next publication carries the deferred geometry, whatever the interval.
};
} // namespace Detail
// Marks `control`'s record for the next publication of its host (owner thread). A whole-window publication covers any mark.
void NoteAccessibilityRecordChange(const Control& control, AccessibilityRecordAspect aspect) noexcept;
// The host's interaction or hit revision just moved from `before` for `control`'s geometry (SetBounds, a named hit site):
// marked as a geometry change, so the move is accounted for and does not force a whole build.
void NoteAccessibilityGeometryMove(const Control& control, uint64_t interactionBefore, uint64_t hitBefore) noexcept;
// As NoteAccessibilityGeometryMove, for a ScrollPanel whose scroll offset alone moved (AccessibilityRecordAspect::Scroll).
void NoteAccessibilityScrollMove(const Control& control, uint64_t interactionBefore, uint64_t hitBefore) noexcept;
struct AccessibilityRevisions final
{
    uint64_t interaction = 0u;
    uint64_t hit         = 0u;
};
[[nodiscard]] AccessibilityRevisions ReadAccessibilityRevisions(const ControlHost& host) noexcept;
// A change the next publication must build whole for (a mnemonic target, a structure the marks cannot follow).
void NoteAccessibilityWholeChange(const ControlHost& host) noexcept;
// The host's accessibility attachment ends or begins (a window detaches or attaches, an embedded view connects or
// disconnects): its marks are dropped, no flush rides on an old attachment, and the next publication builds whole.
void ResetAccessibilityRecordMarks(const ControlHost& host) noexcept;
// When `host`'s schedule must wake for a deferred geometry-only publication (W8.2 coalescing): a window host at its settle or
// interval, whichever is first; an embedded view at once, which brings the application back for its next update. None when
// nothing is deferred.
[[nodiscard]] std::optional<uint64_t> AccessibilityGeometryWakeDueTickMs(const ControlHost& host) noexcept;
// A host that presents no frame, for any reason its frame schedule knows. A window host: no window, presentation turned off,
// hidden or minimized, hidden through an ancestor, no dispatcher; its schedule is held, so it never holds a geometry deferral.
// An embedded view: hidden or of no size; before its first Prepare it counts as shown.
[[nodiscard]] bool HostPresentsNoFrame(const ControlHost& host) noexcept;
// Whether the thread's animation clock reads `tickMs` because it holds at its last periodic tick (W8.2): while the periodic
// timer runs, every reading between two ticks is the earlier tick's time, however much real time has passed since.
[[nodiscard]] bool AnimationClockHoldsAtTick(uint64_t tickMs) noexcept;
// A wake of a window host's schedule at `nowTickMs`: a deferred geometry-only publication whose layout settled (no deferral
// for kGeometrySettleMs) or whose interval passed becomes due, and the host posts its flush; with `now`, whatever the time
// (a wake that finds the host hidden, which then holds no wake for it). An embedded view decides at its next update.
void SettleAccessibilityGeometry(ControlHost& host, uint64_t nowTickMs, bool now = false) noexcept;
// The invalidation of a caret blink flip (W4.7), the same on both hosts: `inkDip`, when the editor knows the ink its last Paint drew
// for the caret (in its own coordinates), is all the paint region takes; null repaints the control's extent as Invalidate does.
void InvalidateCaretFlip(ControlHost& host, const Control& control, const D2D1_RECT_F* inkDip) noexcept;
// Exact library types that report every change of their own record through marks and declare their own invalidations: a
// handled input event on one of them needs no whole-window republish, and its invalidations are declared ones.
[[nodiscard]] bool ReportsOwnAccessibilityChanges(const Control& control) noexcept;
// While alive, the next ControlHost::Invalidate on `host` declares what it repaints (a marked change, a geometry move, a
// focus-visual or a self-reporting control's paint): it does not by itself make the next publication whole.
class AttestedInvalidation final
{
public:
    explicit AttestedInvalidation(const ControlHost* host, bool attest = true) noexcept;
    ~AttestedInvalidation();
    AttestedInvalidation(const AttestedInvalidation&)            = delete;
    AttestedInvalidation& operator=(const AttestedInvalidation&) = delete;
    AttestedInvalidation(AttestedInvalidation&&)                 = delete;
    AttestedInvalidation& operator=(AttestedInvalidation&&)      = delete;

    // The host owning `marks` is being destroyed (from code its invalidation ran): every live attestation of this thread
    // that refers to them forgets them, so none writes to them after the host is gone.
    static void ForgetMarks(const Detail::AccessibilityRecordMarks* marks) noexcept;

private:
    Detail::AccessibilityRecordMarks* _marks = nullptr;
    AttestedInvalidation* _outer             = nullptr; // The attestation alive on this thread before this one.
};
// A window host begins to gain focus, before it publishes anything: records how many fragment-root GetFocus calls had
// begun, which says whether UI Automation will ask for what the gain focuses or restores (none had) or answer without
// asking (see EndWindowHostFocusGainTurn), and starts the gain with no announcement made.
void BeginWindowHostFocusGain(HWND hwnd, ControlHost* host) noexcept;
// The turn of a window host's gain ended with the window still focused. UI Automation answers the gain of a window it has
// asked for its focus before from the root element's keyboard-focus property, which reports nothing unless the root stands
// for the focused control, so the host announces the focused element then, unless it announced a move of the turn itself.
void EndWindowHostFocusGainTurn(HWND hwnd, ControlHost* host) noexcept;
void PublishEmptyWindowHostAccessibilitySnapshot(HWND hwnd, ControlHost* host) noexcept;
// True for a native menu popup window. Explicit UIA focus of a row in such a popup tracks
// logical row focus only; the menu session keeps its own Win32 focus target.
[[nodiscard]] bool IsNativeMenuPopupWindow(HWND hwnd) noexcept;
// Closes current-thread async menus before the process-exit window-host sweep.
void DismissAsyncMenusForProcessExit() noexcept;
[[nodiscard]] LRESULT ReturnWindowHostAccessibilityProvider(HWND hwnd, WPARAM wp, LPARAM lp) noexcept;
[[nodiscard]] bool TryHandleWindowHostAccessibilityMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, LRESULT& outResult) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
void DebugFailNextWindowHostAccessibilityRegistrationForTest() noexcept;
void DebugSetAccessibilityUiActionHandlerStallForTest(HANDLE enteredEvent, HANDLE releaseEvent) noexcept;
void DebugSetAccessibilityUiActionHandlerTakenStallForTest(HANDLE enteredEvent, HANDLE releaseEvent) noexcept;
void DebugSetAccessibilityUiActionPostedEventForTest(HANDLE postedEvent) noexcept;
void DebugSetAccessibilityUiActionDispatchTimeoutForTest(DWORD timeoutMs) noexcept;
void DebugResetAccessibilityUiActionExecutionCountForTest() noexcept;
[[nodiscard]] uint32_t DebugGetAccessibilityUiActionExecutionCountForTest() noexcept;
void DebugSetAccessibilityOffscreenSelectedRowMaterializationLimitForTest(size_t limit) noexcept;
// How many calls of `hwnd`'s fragment-root GetFocus have begun: each counts itself before it reads the snapshot. The
// largest uint64_t when the window has no registered host.
[[nodiscard]] uint64_t DebugGetAccessibilityFocusResolutionCountForTest(HWND hwnd) noexcept;
// Window-host and embedded accessibility targets alive in this process.
[[nodiscard]] size_t DebugGetLiveAccessibilityTargetCountForTest() noexcept;
[[nodiscard]] uint64_t DebugGetAccessibilitySnapshotBuildCountForTest() noexcept;
// Every publication of a snapshot, whole build or successor (W8.2): what "one publication" means for a host's flushes.
[[nodiscard]] uint64_t DebugGetAccessibilityPublicationCountForTest() noexcept;
// W8.2, process-wide: `recorder` receives every event a host raises or queues (null clears it), on the raising thread.
void DebugSetAccessibilityEventRecorderForTest(AccessibilityEventRecorderForTest recorder, void* context) noexcept;
// W8.2, process-wide. Whole: every publication builds the whole window, the reference an incremental publication is held to.
// Verification: after every incremental publication the owner also builds the whole window, unpublished and uncounted, and
// compares it field by field; the mismatches are counted and the first is described (on the publishing thread).
void DebugSetAccessibilityWholePublicationForTest(bool whole) noexcept;
// W8.3, process-wide: the record reads before W8.3 (a dynamic_cast per type test, a tree walk per label lookup, a copy of each
// text control's document), counted in the same work counters, so a test shows its gate failing on the old path; and the
// upward path search a successor made per control it resolved (accessibility.pathChildReads). Only those reads: everything else,
// the count pass and its label index among it, is the current code's.
void DebugSetAccessibilityLegacyRecordReadsForTest(bool legacy) noexcept;
// W8.3: the bytes of a record's hot core and of each part a record may hold (text, range, grid, tree, tab control).
struct AccessibilityRecordBytesForTest final
{
    size_t core = 0u, text = 0u, range = 0u, grid = 0u, tree = 0u, tabs = 0u;
};
[[nodiscard]] AccessibilityRecordBytesForTest DebugGetAccessibilityRecordBytesForTest() noexcept;
void DebugSetAccessibilityIncrementalVerificationForTest(bool verify) noexcept;
[[nodiscard]] bool DebugGetAccessibilityIncrementalVerificationForTest() noexcept;
// Since the program started, never reset: verified incremental publications and those that differed from a whole build.
void DebugGetAccessibilityIncrementalVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept;
[[nodiscard]] uint64_t DebugGetAccessibilityIncrementalVerificationCountForTest() noexcept;
[[nodiscard]] uint64_t DebugGetAccessibilityIncrementalMismatchCountForTest() noexcept;
[[nodiscard]] std::wstring DebugGetAccessibilityFirstIncrementalMismatchForTest();
// The first difference on the calling thread since the program started, never reset.
[[nodiscard]] std::wstring DebugGetAccessibilityFirstProgramMismatchForTest();
void DebugResetAccessibilityIncrementalVerificationForTest() noexcept;
// W8.2: the snapshot `host` publishes now, held as an opaque owner (null when none). Any thread may describe a held snapshot,
// one line per record (name, value, range value, focus), and count the records two held snapshots share.
[[nodiscard]] std::shared_ptr<const void> DebugHoldAccessibilitySnapshotForTest(ControlHost& host) noexcept;
void DebugDescribeAccessibilitySnapshotForTest(const std::shared_ptr<const void>& held, std::vector<std::wstring>& lines);
// W9.7: every generation an embedded view's accessibility target holds (the published one, the event baseline, a root-swap
// stand-in, a queued structure notification's), each null when not held, and the bytes AccessibilitySnapshotHeapBytes reports
// for one.
struct AccessibilityHeldGenerationsForTest final
{
    std::shared_ptr<const void> current, eventBaseline, diffBaseline, structureNotification;
};
[[nodiscard]] AccessibilityHeldGenerationsForTest DebugGetAccessibilityHeldGenerationsForTest(ControlHost& host);
[[nodiscard]] uint64_t DebugGetAccessibilityGenerationBytesForTest(const std::shared_ptr<const void>& held) noexcept;
// Where a generation's bytes go: the records (cores, parts, spine and chunks), the strings they own (names, help text, item
// status, automation ids), the bounding rectangles and scroll scopes, the path index, the address, ordinal and fragment tables,
// and the label index.
struct AccessibilityGenerationBreakdownForTest final
{
    uint64_t total = 0u, records = 0u, strings = 0u, rectangles = 0u, paths = 0u, addressAndOrdinal = 0u, labelIndex = 0u;
};
[[nodiscard]] AccessibilityGenerationBreakdownForTest DebugGetAccessibilityGenerationBreakdownForTest(const std::shared_ptr<const void>& held) noexcept;
// W8.3: a record without parts, and a read of each of its five parts as a UI Automation read makes one (Part(), noexcept),
// returning how many items they hold. Reading a part a record does not have allocates nothing, from the program's start.
// W8.3: a whole build of an embedded view's tree that is never published, held, and the bytes AccessibilitySnapshotHeapBytes
// reports for it (what RetainedAccessibilitySnapshotBytes and accessibility.snapshotBytes count for a generation).
[[nodiscard]] std::shared_ptr<const void> DebugBuildUnpublishedAccessibilitySnapshotForTest(ControlHost& host, uint64_t& reportedBytes);
[[nodiscard]] std::shared_ptr<const void> DebugMakeEmptyAccessibilityRecordForTest();
[[nodiscard]] size_t DebugReadAccessibilityRecordPartsForTest(const std::shared_ptr<const void>& record) noexcept;
[[nodiscard]] size_t DebugCountSharedAccessibilityRecordsForTest(const std::shared_ptr<const void>& first, const std::shared_ptr<const void>& second) noexcept;
// Owner-thread-only deterministic failure at the rich snapshot font query.
void DebugSetRichAccessibilityFontFailureForTest(HRESULT failure) noexcept;
[[nodiscard]] size_t DebugGetRichAccessibilityFontFailureCountForTest() noexcept;
// Owner-thread-only mutation-interest override for this exact HWND attachment. Nullopt restores automatic interest;
// null HWND with nullopt clears the calling thread's override. Other hosts, queries and UIA listeners are unchanged.
[[nodiscard]] bool DebugSetAccessibilityMutationInterestForTest(HWND hwnd, std::optional<bool> interested) noexcept;
// Process-wide: what the build gate (SystemClientsAreListening) takes UiaClientsAreListening to answer, since another process
// on a developer's desktop may listen; nullopt asks it again. A provider request still latches a host, and raising events
// still asks UiaClientsAreListening itself.
void DebugSetAccessibilitySystemListenersForTest(std::optional<bool> listening) noexcept;
[[nodiscard]] std::optional<bool> DebugGetAccessibilitySystemListenersForTest() noexcept;
namespace Detail
{
// Called on the calling thread each time a text range resolves its text, with the owner that pins the characters and the
// view the call is about to read (PinnedRangeText in DxUi.Accessibility.cpp). Lets a lifetime test replace and drop the
// published snapshot after resolution and before the read. Null outside tests; compiled into every configuration, where it
// costs one thread-local read per resolution. It is called while the range holds its target's snapshotMutex, so an observer
// must never wait for another thread that takes that mutex (any text-range call on the same window).
inline thread_local constinit void (*textRangeResolvedObserver)(const std::shared_ptr<const void>& owner, std::wstring_view text) noexcept = nullptr;
// Called with true before and false after the whole build that verifies an incremental publication (W8.2,
// DebugSetAccessibilityIncrementalVerificationForTest), so a test program can leave that build out of its allocation counts.
// Process-wide and called on the publishing thread; a program sets it once, before any test runs.
inline constinit void (*verificationScopeObserver)(bool entering) noexcept = nullptr;
} // namespace Detail
// Holds every call of `hwnd`'s fragment-root GetFocus before it counts itself or reads the snapshot, so a test decides
// when the system's focus event is answered: each call sets `enteredEvent` on arrival and waits, for at most five seconds
// and never indefinitely, for `releaseEvent`. Null events clear the gate and return once the calls it held have left it.
void DebugSetAccessibilityFocusResolutionGateForTest(HWND hwnd, HANDLE enteredEvent, HANDLE releaseEvent, bool afterSnapshot = false) noexcept;
void DebugSetAccessibilityPeerCreationGateForTest(HWND hwnd, HANDLE enteredEvent, HANDLE releaseEvent) noexcept;
// Holds one embedded property batch after extraction, outside the slot mutex and before UIA delivery, for at most
// twenty seconds. Clearing waits for its holder to leave before the test closes the events.
// afterScope holds the actual worker after its target/failure admission releases, before returning to Windows.
// In that mode enteredEvent is reset on exit, so it proves the worker remains parked when the consumer checks it.
void DebugSetAccessibilityPropertyDeliveryGateForTest(ControlHost* host, HANDLE enteredEvent, HANDLE releaseEvent, bool afterScope = false) noexcept;
[[nodiscard]] size_t DebugCountPendingTreeItemPropertiesForTest(ControlHost& host, int property) noexcept;
// Process-wide, set before attaching and cleared after completing: queued UI Automation notifications (property changes,
// structure invalidations) are queued on the owner exactly as before but not handed to the thread-pool delivery work item,
// so nothing is raised to UI Automation and the owner's queue state never depends on when that work item runs.
void DebugSetAccessibilityNotificationDeliveryManualForTest(bool manual) noexcept;
// Owner thread: empties an embedded view's queue as one delivery would (registrations released, capacity kept), without
// raising anything. Called at a fixed point, it gives the owner the queue state of a delivery that always finished first.
void DebugCompletePendingAccessibilityNotificationsForTest(ControlHost& host) noexcept;
// One owner-thread callback after the selected value capture (1/2) or sender registration (3), before queue admission.
// Simulates COM reentry; consumed before invocation so a nested publication cannot invoke it again.
using AccessibilityPropertyRegistrationHookForTest = void (*)(void* context) noexcept;
void DebugSetAccessibilityPropertyRegistrationHookForTest(ControlHost* host,
                                                          unsigned stage,
                                                          AccessibilityPropertyRegistrationHookForTest hook,
                                                          void* context) noexcept;
// Runs `hook` with `context` on the raising thread after each UI Automation selection event a host raises (an item's IsSelected
// change or selection event, or the invalidation of a tree's or grid's selection), since something else can run while they are
// raised (an outgoing call of UI Automation's in a single-threaded apartment dispatches messages): a test hides, removes or
// disconnects the control from it. A null hook clears it.
using AccessibilitySelectionEventHookForTest = void (*)(void* context) noexcept;
void DebugSetAccessibilitySelectionEventHookForTest(AccessibilitySelectionEventHookForTest hook, void* context) noexcept;
// Runs after a property notification, with its PROPERTYID. A test can retire the source during synchronous publication.
using AccessibilityPropertyEventHookForTest = void (*)(long propertyId, void* context) noexcept;
void DebugSetAccessibilityPropertyEventHookForTest(AccessibilityPropertyEventHookForTest hook, void* context) noexcept;
// Counting starts at zero when enabled and covers every record, table slot and tree node a provider call or event
// examines to resolve a control on the calling thread; it is off (and free) otherwise.
void DebugSetAccessibilityResolutionCountingForTest(bool enabled) noexcept;
void DebugResetAccessibilityResolutionVisitCountForTest() noexcept;
[[nodiscard]] uint64_t DebugGetAccessibilityResolutionVisitCountForTest() noexcept;
// The path a window host's UI Automation events use for `control`: its child indices from the root in indices, and
// their number in depth. False when the control has no element in the window. Never dereferences a control that is
// not in the tree.
[[nodiscard]] bool DebugResolveWindowHostEventPathForTest(HWND hwnd, const Control* control, std::span<uint16_t> indices, uint32_t& depth) noexcept;
// How many lookups in the published snapshot's tables disagree with a scan of its records: zero once the snapshot
// matches the tree (after RefreshAccessibilitySnapshot). The largest size_t when the window has no snapshot.
[[nodiscard]] size_t DebugCountAccessibilityIndexMismatchesForTest(HWND hwnd) noexcept;
#endif

// Scrollbar shared helpers (shared by Grid and Tree)
constexpr float kScrollbarThicknessDip         = 12.0f;
constexpr float kScrollbarMinThumbDip          = 20.0f;
constexpr float kScrollbarThumbCornerRadiusDip = 4.0f;
constexpr float kScrollbarThumbInsetDip        = 2.0f;

enum class ScrollbarOrientation : uint8_t
{
    Vertical,
    Horizontal
};

struct ResolvedScrollbarVisuals
{
    D2D1_COLOR_F track = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F thumb = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct ScrollbarAnimationTargets
{
    float track = 0.0f;
    float thumb = 0.0f;
};

namespace Detail
{
class AnimatedFloat;
}

[[nodiscard]] ResolvedScrollbarVisuals ResolveScrollbarVisuals(const ThemePalette& theme, bool trackHovered, bool thumbHovered, bool thumbDragging) noexcept;
[[nodiscard]] ResolvedScrollbarVisuals ResolveScrollbarVisuals(const ThemePalette& theme,
                                                               ScrollbarAnimationTargets targets,
                                                               float trackHotStrength,
                                                               float thumbHotStrength) noexcept;
[[nodiscard]] ScrollbarAnimationTargets ResolveScrollbarAnimationTargets(bool trackHovered, bool thumbHovered, bool thumbDragging) noexcept;
[[nodiscard]] constexpr bool SameScrollbarTargets(ScrollbarAnimationTargets a, ScrollbarAnimationTargets b) noexcept
{
    return a.track == b.track && a.thumb == b.thumb;
}
// The hot colour of a Grid or Tree scrollbar (W5.4): its track's and its thumb's hot strengths, each an animated scalar under
// spring.micro in the owning control's motion block (DxUi.Scrollbar.cpp). The owner keeps the targets the last change left
// (`rest`), which a field at rest, or no block, shows.
// - MoveScrollbarHot moves one scrollbar's two fields from `from` (a field at rest starts there) to `to`, each a start under
//   spring.micro, or, when `land`, a landing; it routes nothing (the caller repaints the scrollbar). Returns false when the
//   application code a start can run destroyed the owner: nothing of it may be read then.
// - NoteScrollbarHotLandings notes one landing per field whose target changed, for a change that lands with no block.
// - ShownScrollbarHot is the strength Paint draws: the field on the host's clock while it moves, else `target`.
[[nodiscard]] bool MoveScrollbarHot(Control& owner,
                                    Detail::AnimatedFloat& track,
                                    Detail::AnimatedFloat& thumb,
                                    ScrollbarAnimationTargets from,
                                    ScrollbarAnimationTargets to,
                                    bool land) noexcept;
void NoteScrollbarHotLandings(const Control& owner, ScrollbarAnimationTargets from, ScrollbarAnimationTargets to) noexcept;
[[nodiscard]] float ShownScrollbarHot(const ControlHost* host, const Detail::AnimatedFloat* field, float target) noexcept;

[[nodiscard]] float ComputeScrollbarPageStepDip(const D2D1_RECT_F& trackRect,
                                                ScrollbarOrientation orientation,
                                                float viewportDip,
                                                float totalContentDip) noexcept;
[[nodiscard]] D2D1_RECT_F ComputeScrollbarThumbRect(const D2D1_RECT_F& trackRect,
                                                    ScrollbarOrientation orientation,
                                                    float viewportDip,
                                                    float totalContentDip,
                                                    float scrollOffsetDip,
                                                    float scrollExtentDip) noexcept;
[[nodiscard]] D2D1_RECT_F ComputeScrollbarThumbHitRect(const D2D1_RECT_F& trackRect,
                                                       ScrollbarOrientation orientation,
                                                       float viewportDip,
                                                       float totalContentDip,
                                                       float scrollOffsetDip,
                                                       float scrollExtentDip) noexcept;

void PaintScrollbar(ControlHost& host, const D2D1_RECT_F& trackRect, const D2D1_RECT_F& thumbRect, const ResolvedScrollbarVisuals& visuals) noexcept;
// A Grid or Tree scrollbar whose hot colour may be in flight (W5.4): `visuals` drawn from the shown strengths, `rest` from their
// targets. A colour that differs from its rest is in between: drawn through one of the paint's transition brushes, never a
// keyed brush per frame (TransitionBrushScope).
void PaintScrollbar(ControlHost& host,
                    const D2D1_RECT_F& trackRect,
                    const D2D1_RECT_F& thumbRect,
                    const ResolvedScrollbarVisuals& visuals,
                    const ResolvedScrollbarVisuals& rest) noexcept;

// Lines one wheel notch scrolls in Grid, Tree and TextField: the user's SPI_GETWHEELSCROLLLINES setting (3 when it cannot
// be read), read at first use, again whenever a window host receives WM_SETTINGCHANGE and before each wheel event an
// embedded host dispatches (it receives no window messages). WHEEL_PAGESCROLL scrolls
// `pageLineCount` lines (at least one); a setting of 0 scrolls nothing.
[[nodiscard]] size_t ResolveWheelScrollLineCount(size_t pageLineCount) noexcept;
void RefreshWheelScrollLines() noexcept;

// The user's font smoothing: SPI_GETFONTSMOOTHING off is Off, otherwise SPI_GETFONTSMOOTHINGTYPE selects Standard or
// ClearType (ClearType when it cannot be read). Read at first use and again whenever a window host receives
// WM_SETTINGCHANGE; RefreshFontSmoothing returns whether the value changed. Theme and typography contract, "Text
// antialiasing and rendering parameters".
enum class FontSmoothing : uint8_t
{
    Off,
    Standard,
    ClearType,
};
[[nodiscard]] FontSmoothing ResolveFontSmoothing() noexcept;
bool RefreshFontSmoothing() noexcept;
// Whether Direct2D draws text with these rendering parameters under this antialias mode. Measured on WARP: an ALIASED
// rendering mode fails (E_INVALIDARG at EndDraw) under CLEARTYPE and GRAYSCALE, OUTLINE fails under CLEARTYPE, and the
// ALIASED antialias mode accepts only DEFAULT, ALIASED and OUTLINE. DEFAULT accepts every rendering mode.
[[nodiscard]] bool TextAntialiasModeAcceptsRenderingMode(D2D1_TEXT_ANTIALIAS_MODE antialias, DWRITE_RENDERING_MODE renderingMode) noexcept;
// Parameters that keep the source's gamma, contrast, ClearType level and pixel geometry and that `antialias` accepts:
// the source itself when it is accepted, otherwise a copy with DWRITE_RENDERING_MODE_DEFAULT.
[[nodiscard]] HRESULT MakeTextRenderingParamsFor(IDWriteFactory* factory,
                                                 IDWriteRenderingParams* source,
                                                 D2D1_TEXT_ANTIALIAS_MODE antialias,
                                                 IDWriteRenderingParams** result) noexcept;

// Typeahead / case-insensitive search helpers (shared by Tree and ComboBox)
constexpr uint64_t kTypeaheadResetMs = 1000u;

[[nodiscard]] bool StartsWithInsensitive(std::wstring_view text, std::wstring_view prefix) noexcept;

// Single-line text editing helpers (shared by TextField and ComboBox)
[[nodiscard]] size_t StepToPreviousTextElement(std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] size_t StepToNextTextElement(std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] size_t CountTextElements(std::wstring_view text) noexcept;
[[nodiscard]] size_t SnapCaretIndexToTextElementBoundary(std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] bool IsWordCharacter(wchar_t ch) noexcept;
// Complete-scalar admission for navigation/UIA and semantic prose. BMP keeps
// the legacy Windows classification; supplementary letters/digits use Unicode 17.
[[nodiscard]] bool IsWordCharacter(std::uint32_t scalar) noexcept;
[[nodiscard]] bool IsPathSeparator(wchar_t ch) noexcept;
[[nodiscard]] size_t FindPreviousWordBoundary(std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] size_t FindNextWordBoundary(std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] bool ShouldEmitSingleLineBiDiTextMetric(std::wstring_view text, DWRITE_READING_DIRECTION readingDirection) noexcept;

void ClearSingleLineTextLayoutCache(SingleLineTextLayoutCache& cache, bool secureText = false) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
extern thread_local uint64_t testSingleLineMeasureLayoutCreations;
// Test seam (W2.2): true makes every ComboBox popup placement measure each filtered item again and never reuse the last
// placement, as before the retained widths, so a test can compare both. Thread-local; a test restores false.
extern thread_local bool testComboBoxMeasurePopupItemsEveryLayout;
#endif

[[nodiscard]] float MeasureSingleLineTextWidthDip(const ControlHost* host,
                                                  std::wstring_view text,
                                                  FontRole role,
                                                  float heightDip                           = 24.0f,
                                                  DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
                                                  IDWriteTextFormat* configuredFormat       = nullptr) noexcept;
[[nodiscard]] wil::com_ptr<IDWriteTextLayout> CreateSingleLineTextLayout(
    const ControlHost* host,
    std::wstring_view text,
    FontRole role,
    float widthDip,
    float heightDip,
    DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) noexcept;
[[nodiscard]] wil::com_ptr<IDWriteTextLayout> GetOrCreateSingleLineTextLayout(
    const ControlHost* host,
    SingleLineTextLayoutCache* cache,
    std::wstring_view text,
    FontRole role,
    float minimumWidthDip,
    float heightDip,
    DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
    bool secureCacheText                      = false) noexcept;
[[nodiscard]] float MeasureCaretOffsetDip(const ControlHost* host,
                                          std::wstring_view text,
                                          FontRole role,
                                          size_t caretIndex,
                                          float heightDip,
                                          DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
                                          float layoutWidthDip                      = 0.0f) noexcept;
[[nodiscard]] float MeasureCaretOffsetDip(IDWriteTextLayout* layout, std::wstring_view text, size_t caretIndex) noexcept;
[[nodiscard]] size_t HitTestCaretIndexDip(const ControlHost* host,
                                          std::wstring_view text,
                                          FontRole role,
                                          const D2D1_RECT_F& textRect,
                                          float scrollDip,
                                          D2D1_POINT_2F point,
                                          DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) noexcept;

void DrawSingleLineTextClipped(ControlHost& host,
                               std::wstring_view text,
                               const D2D1_RECT_F& rect,
                               FontRole role,
                               const D2D1_COLOR_F& color,
                               float scrollDip,
                               DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) noexcept;
void DrawSingleLineTextClippedWithLayout(ControlHost& host,
                                         std::wstring_view text,
                                         const D2D1_RECT_F& rect,
                                         FontRole role,
                                         const D2D1_COLOR_F& color,
                                         float scrollDip,
                                         DWRITE_READING_DIRECTION readingDirection,
                                         IDWriteTextLayout* layout) noexcept;

[[nodiscard]] std::optional<std::pair<size_t, size_t>> GetSingleLineSelectionRange(std::optional<size_t> anchorIndex, size_t caretIndex) noexcept;
void SetSingleLineCaretIndex(size_t& caretIndex, std::optional<size_t>& anchorIndex, size_t nextCaretIndex, bool extendSelection) noexcept;
[[nodiscard]] bool DeleteSingleLineSelection(std::wstring& text, size_t& caretIndex, std::optional<size_t>& anchorIndex) noexcept;
void SelectAllSingleLineText(size_t textLength, size_t& caretIndex, std::optional<size_t>& anchorIndex) noexcept;

void ResetSingleLineSelectionClickSequence(SingleLineSelectionClickSequence& sequence) noexcept;
void ArmSingleLineSelectionClickSequence(SingleLineSelectionClickSequence& sequence, D2D1_POINT_2F pointDip) noexcept;
[[nodiscard]] bool ShouldPromoteSingleLineClickToSelectAll(const ControlHost& host,
                                                           const SingleLineSelectionClickSequence& sequence,
                                                           D2D1_POINT_2F pointDip) noexcept;

[[nodiscard]] bool IsSelectionWhitespace(wchar_t value) noexcept;
[[nodiscard]] int GetWordSelectionClass(std::wstring_view text, size_t index) noexcept;
void SelectSingleLineWordAt(std::wstring_view text, size_t hitIndex, size_t& caretIndex, std::optional<size_t>& anchorIndex) noexcept;

[[nodiscard]] std::optional<D2D1_RECT_F> ComputeSingleLineSelectionPaintRect(
    const ControlHost& host,
    std::wstring_view text,
    const D2D1_RECT_F& rect,
    FontRole role,
    float scrollDip,
    std::optional<std::pair<size_t, size_t>> selectionRange,
    DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) noexcept;
void DrawSingleLineSelection(ControlHost& host,
                             std::wstring_view text,
                             const D2D1_RECT_F& rect,
                             FontRole role,
                             const D2D1_COLOR_F& textColor,
                             const D2D1_COLOR_F& selectionFill,
                             const D2D1_COLOR_F& selectionText,
                             float scrollDip,
                             std::optional<std::pair<size_t, size_t>> selectionRange,
                             DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) noexcept;
void DrawSingleLineSelectionWithLayout(ControlHost& host,
                                       std::wstring_view text,
                                       const D2D1_RECT_F& rect,
                                       FontRole role,
                                       const D2D1_COLOR_F& textColor,
                                       const D2D1_COLOR_F& selectionFill,
                                       const D2D1_COLOR_F& selectionText,
                                       float scrollDip,
                                       std::optional<std::pair<size_t, size_t>> selectionRange,
                                       DWRITE_READING_DIRECTION readingDirection,
                                       IDWriteTextLayout* layout) noexcept;

[[nodiscard]] std::optional<std::pair<size_t, size_t>> ResolveNativeTextInputOptionalRange(const NativeTextInputState& state,
                                                                                           std::optional<size_t> startIndex,
                                                                                           std::optional<size_t> endIndex) noexcept;
[[nodiscard]] std::vector<D2D1_RECT_F> BuildTextInputUnderlineRects(
    const ControlHost& host, const Control& control, std::pair<size_t, size_t> range, float bottomInsetDip, float thicknessDip);
[[nodiscard]] std::vector<D2D1_RECT_F> BuildNativeCompositionUnderlineRects(const ControlHost& host, const Control& control, bool conversionTarget);
void DrawTextInputUnderlineRects(ControlHost& host, const std::vector<D2D1_RECT_F>& underlineRects, const D2D1_COLOR_F& color) noexcept;

struct WindowHostFactoryAccess final
{
    [[nodiscard]] static IDXGISwapChain1* SwapChain(const ControlHost& host) noexcept;
    [[nodiscard]] static IDXGIFactory2* TopLevelFactoryForCurrentThread(HWND topLevelHwnd) noexcept;
    [[nodiscard]] static HWND TopLevelFactoryHwnd(const ControlHost& host) noexcept;
    [[nodiscard]] static size_t TopLevelFactoryCountForCurrentThread() noexcept;
    [[nodiscard]] static uint32_t TopLevelFactoryRefCountForCurrentThread(HWND topLevelHwnd) noexcept;
    [[nodiscard]] static uint32_t TopLevelFactoryAssociationAttemptsForCurrentThread(HWND topLevelHwnd) noexcept;
    [[nodiscard]] static bool TopLevelFactoryAssociatedForCurrentThread(HWND topLevelHwnd) noexcept;
};

struct PaintTreeAccess final
{
    struct Scope final
    {
        ControlHost* host                                = nullptr;
        ControlHost::ActivePaintTreeFrame* previousFrame = nullptr;
        ControlHost::ActivePaintTreeFrame frame{};

        explicit Scope(ControlHost& targetHost) noexcept : host(&targetHost)
        {
            frame.root                  = targetHost._root.get();
            frame.attachmentRevision    = targetHost._paintAttachmentEpoch;
            frame.interactionRevision   = targetHost._interactionRevision;
            frame.previous              = targetHost._activePaintTree;
            previousFrame               = targetHost._activePaintTree;
            targetHost._activePaintTree = &frame;
        }

        ~Scope() noexcept
        {
            if (host && host->_activePaintTree == &frame)
            {
                host->_activePaintTree = previousFrame;
            }
        }

        Scope(const Scope&)            = delete;
        Scope& operator=(const Scope&) = delete;
    };

    [[nodiscard]] static bool IsCurrent(const ControlHost& host) noexcept
    {
        const auto* const frame = host._activePaintTree;
        return ! frame || (host._root.get() == frame->root && host._paintAttachmentEpoch == frame->attachmentRevision &&
                           host._interactionRevision == frame->interactionRevision);
    }

    static void AdvanceAttachmentEpoch(ControlHost& host) noexcept
    {
        ++host._paintAttachmentEpoch;
    }
};
} // namespace DxUi
