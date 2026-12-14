#pragma once
// W5.8 pointer input: touch and pen contacts (Specs/UI/UI_InputAndAccessibility.md, "Touch and pen contacts"). Private: the
// seam through which a native host reads a pointer's details, which tests replace so that they can send WM_POINTER*
// messages with synthetic pointer identities to a host without a window or to a non-activating test window. Nothing here
// injects input.
#include <DxUi/DxUi.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>

namespace DxUi::Detail
{
// What a native host reads about one pointer while it handles one of its WM_POINTER* messages.
struct PointerSample
{
    POINTER_INPUT_TYPE type = PT_POINTER;
    POINTER_INFO info{};
    POINTER_PEN_INFO pen{}; // type == PT_PEN only
};

// GetPointerType, then GetPointerPenInfo for a pen or GetPointerInfo for anything else. False when Windows does not know
// the pointer (the message then stays Windows'). A test reader installed on this thread answers instead.
[[nodiscard]] bool ReadPointerSample(UINT32 pointerId, PointerSample& sample) noexcept;
using PointerSampleReader = bool (*)(void* context, UINT32 pointerId, PointerSample& sample) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
// Tests only: answers ReadPointerSample on this thread until reset with nullptr.
void SetPointerSampleReaderForTest(PointerSampleReader reader, void* context) noexcept;
#endif

// The contact's details as a control reads them (pressure 0..1024 divided by 1024 is exact in float).
[[nodiscard]] PointerDetails PointerDetailsFromSample(const PointerSample& sample) noexcept;

// A native long press (UI_InputAndAccessibility.md, "Long press"): a primary touch contact that stayed within
// kPointerHoldSlopDip of its press point and lifts at least kPointerHoldMs after its press (times from its pointer samples),
// with no other press meanwhile and its capture kept, ends as a secondary-button click at its press point. Windows documents
// neither its own press-and-hold time nor its tolerance, so these are DxUi's.
inline constexpr DWORD kPointerHoldMs       = 800u;
inline constexpr float kPointerHoldSlopDip  = 8.0f;
inline constexpr size_t kMaxPointerContacts = 10u;

// The keys a control reads with a contact's event, the same for a primary and a secondary contact in both hosts: the
// caller's modifier keys without any mouse button, and the contact's button (decided at its press) while it is held.
inline constexpr UINT kMouseButtonKeys = MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2;
[[nodiscard]] constexpr UINT ContactKeys(UINT keys, bool buttonHeld, bool secondButton) noexcept
{
    return (keys & ~kMouseButtonKeys) | (buttonHeld ? (secondButton ? static_cast<UINT>(MK_RBUTTON) : static_cast<UINT>(MK_LBUTTON)) : 0u);
}
} // namespace DxUi::Detail

namespace DxUi
{
// The contacts one host tracks: a fixed table, allocated at a host's first contact, so tracking never allocates per event.
struct ControlHost::PointerContacts
{
    struct Contact
    {
        // How far the contact has got (Pattern A of ExplicitStateMachines_2026-11-10.md: one phase, no parallel booleans).
        enum class Phase : uint8_t
        {
            InRange, // a pen hovering: no press
            Pressed, // in contact within the long-press slop of its press point
            Moved,   // in contact, moved beyond the slop: no long press
        };
        uint32_t id          = 0u;
        uint32_t generation  = 0u; // a new entry for each tracking start: a reused pointer id is never the old contact
        PointerDevice device = PointerDevice::Touch;
        ContactRole role     = ContactRole::Primary; // decided at its latest press
        Phase phase          = Phase::InRange;
        bool secondButton    = false; // decided at its press (a pen's barrel button) and kept to its release
        // Secondary only (the primary contact's capture is the host's own): its capture slot, compared and revalidated
        // through its lifetime token before any use.
        Control* captured = nullptr;
        std::weak_ptr<int> capturedLifetime;
        D2D1_RECT_F capturedBounds{};
        PointerDetails details{};
        // Primary only, for the long press: the press point, its time (POINTER_INFO::dwTime), the host's press count at it,
        // and the capture its press took.
        D2D1_POINT_2F pressDip{};
        LPARAM pressLp        = 0;
        DWORD pressTimeMs     = 0u;
        uint64_t pressSerial  = 0u;
        Control* pressCapture = nullptr;
        std::weak_ptr<int> pressCaptureLifetime;

        [[nodiscard]] Control* LiveCaptured() const noexcept
        {
            return captured && ! capturedLifetime.expired() ? captured : nullptr;
        }
    };
    std::array<Contact, Detail::kMaxPointerContacts> contacts{};
    size_t count            = 0u;
    uint32_t nextGeneration = 0u;
    // Every press the host saw (a contact's or the mouse's): a long press needs none after its own.
    uint64_t pressSerial = 0u;
    // The contact whose messages gave the host's current hover (0: the mouse's, or none): only its leave ends that hover.
    uint32_t hoverOwnerId = 0u;
    // The contact whose event the host is dispatching to a control now (none: the mouse, or no pointer event): a press handler
    // asks whether that contact is still pressed before its control takes the capture (PressStillOwnsPointer).
    ContactCaptureKey dispatched{};
    // The mouse's press was consumed (W5.8, one pointer per control): the rest of that press (its moves, other buttons and
    // releases) is consumed until all its buttons are up.
    bool mouseConsumed = false;
    // The pointer whose press the host's pending double click remembers (0: the mouse): a consumed press of another pointer
    // leaves it alone.
    uint32_t doubleClickOwnerId = 0u;

    [[nodiscard]] Contact* Find(uint32_t id) noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].id == id)
                return &contacts[index];
        return nullptr;
    }
    [[nodiscard]] Contact* Find(ContactCaptureKey key) noexcept
    {
        Contact* const contact = key.id != 0u ? Find(key.id) : nullptr;
        return contact && contact->generation == key.generation ? contact : nullptr;
    }
    // The contact holding the primary role in contact (a hovering pen holds no press).
    [[nodiscard]] Contact* PressedPrimary(uint32_t except = 0u) noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].id != except && contacts[index].role == ContactRole::Primary && contacts[index].phase != Contact::Phase::InRange)
                return &contacts[index];
        return nullptr;
    }
    void Remove(uint32_t id) noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].id == id)
            {
                contacts[index]      = std::move(contacts[count - 1u]);
                contacts[count - 1u] = Contact{};
                --count;
                return;
            }
    }
};

// Library-internal access to a host's contact state, for the private seam's tests: never API.
struct PointerContactAccess
{
    [[nodiscard]] static size_t TrackedContacts(const ControlHost& host) noexcept
    {
        return host._pointerContacts ? host._pointerContacts->count : 0u;
    }
    // Whether the host allocated its contact table (only a touch or pen contact allocates it).
    [[nodiscard]] static bool HasContactTable(const ControlHost& host) noexcept
    {
        return host._pointerContacts != nullptr;
    }
    // The captured control of secondary contact `id`, or the host's capture for its primary contact; none for a hovering pen.
    [[nodiscard]] static Control* ContactCapture(const ControlHost& host, uint32_t id) noexcept
    {
        if (! host._pointerContacts)
            return nullptr;
        for (size_t index = 0u; index < host._pointerContacts->count; ++index)
        {
            const auto& contact = host._pointerContacts->contacts[index];
            if (contact.id == id && contact.phase == ControlHost::PointerContacts::Contact::Phase::InRange)
                return nullptr;
            if (contact.id == id)
                return contact.role == ControlHost::ContactRole::Primary ? host._capturedControl : contact.LiveCaptured();
        }
        return nullptr;
    }
    // The host's own capture, whatever capture scope is open.
    [[nodiscard]] static Control* HostCapture(const ControlHost& host) noexcept
    {
        return host._capturedControl;
    }
    // While the host dispatches a contact's event: whether that contact is still tracked and pressed (it may have lifted in a
    // nested message loop the handler ran). Empty when no contact's event is being dispatched.
    [[nodiscard]] static std::optional<bool> DispatchedContactPressed(const ControlHost& host) noexcept
    {
        const auto* const table = host._pointerContacts.get();
        if (! table || table->dispatched.id == 0u)
            return std::nullopt;
        for (size_t index = 0u; index < table->count; ++index)
        {
            const auto& contact = table->contacts[index];
            if (contact.id == table->dispatched.id)
                return contact.generation == table->dispatched.generation && contact.phase != ControlHost::PointerContacts::Contact::Phase::InRange;
        }
        return false;
    }

    // The contact whose event the host is dispatching now (0: none, or the mouse's).
    [[nodiscard]] static uint32_t DispatchedContactId(const ControlHost& host) noexcept
    {
        return host._pointerContacts ? host._pointerContacts->dispatched.id : 0u;
    }

    enum class MouseInput : uint8_t
    {
        Move,
        Down,
        Up,
    };
    // Whether a mouse event (never a contact's own) is consumed before it reaches any control: while a contact is pressed as
    // primary the gesture is that contact's (the mouse's moves, presses and releases are consumed; the wheel is not asked),
    // and the rest of a mouse press that was consumed stays consumed until all its buttons are up (`buttonsHeld` carries
    // the MK_ buttons still down after the event). A move or release with no button held ends a held mouse press (the host
    // marks a press held only once a control handled it, MarkMouseHeld) without allocating the contact table.
    [[nodiscard]] static bool ConsumeMouseInput(ControlHost& host, MouseInput input, UINT buttonsHeld) noexcept
    {
        if (input != MouseInput::Down && (buttonsHeld & Detail::kMouseButtonKeys) == 0u)
            host._mouseHeld = false;
        auto* const table = host._pointerContacts.get();
        if (! table)
            return false;
        if (table->mouseConsumed)
        {
            if (input == MouseInput::Down || (buttonsHeld & Detail::kMouseButtonKeys) != 0u)
                return true;
            table->mouseConsumed = false;
            if (input == MouseInput::Up)
                return true; // the consumed press's own release
            // A move with no button held: its release was lost, the mouse is free again, and this move is judged as any other.
        }
        if (! table->PressedPrimary())
            return false;
        if (input == MouseInput::Down)
            table->mouseConsumed = true;
        return true;
    }
    // A window host's ConsumeMouseInput: before the mouse is consumed because a contact is pressed as primary, Windows is asked
    // whether that contact still exists, and one whose end never reached the host is ended as a capture loss first (one
    // query per consumed mouse message, only while a primary contact is pressed). Defined in DxUi.WindowHost.cpp.
    [[nodiscard]] static bool ConsumeNativeMouseInput(ControlHost& host, MouseInput input, UINT buttonsHeld) noexcept;
    // A mouse press a control handled (W5.8 review 5): until its buttons are up, or the host forgets it (a reset, a
    // deactivation, its own loss of capture, the mouse's leave without a capture), a contact pressed meanwhile is secondary, as
    // when the mouse holds the capture, so the mouse's release still reaches its control (a middle press takes no capture). A
    // press on empty space, a refused press and a consumed press hold nothing.
    // The press is marked before its control's handler runs (W5.8 review 6), so a clear inside the handler (a deactivation, the
    // end of a menu loop it ran) sticks; the value it had is returned for RestoreMouseHeld.
    [[nodiscard]] static bool MarkMouseHeld(ControlHost& host) noexcept
    {
        const bool before = host._mouseHeld;
        host._mouseHeld   = true;
        return before;
    }
    // A press marked held that holds nothing after all (not handled, its control gone, or it no longer owns the pointer) puts
    // back the value `before` it had, so an earlier held button stays held; a clear inside the handler wins.
    static void RestoreMouseHeld(ControlHost& host, bool before) noexcept
    {
        if (host._mouseHeld)
            host._mouseHeld = before;
    }
    // A DxUi menu's modal loop that ends forgets a held mouse press: the popup's capture took its release (W5.8 review 6).
    static void ForgetMouseHeld(ControlHost& host) noexcept
    {
        host._mouseHeld = false;
    }
    // Whether an embedded host's mouse Cancel (no contact named) is consumed: while a contact is pressed as primary the host's
    // capture is that contact's gesture, which the mouse never ends. Either way the Cancel ends a mouse press that was
    // consumed (its release may never come), so the mouse is free again.
    [[nodiscard]] static bool ConsumeMouseCancel(ControlHost& host) noexcept
    {
        host._mouseHeld   = false;
        auto* const table = host._pointerContacts.get();
        if (! table)
            return false;
        table->mouseConsumed = false;
        return table->PressedPrimary() != nullptr;
    }
    // A press refused because another pointer holds its control: a contact (`contactId`) is routed as rejected until it ends,
    // the mouse (0) is consumed until its buttons are up. Only that pointer's own pending double click is forgotten.
    static void ConsumePress(ControlHost& host, uint32_t contactId) noexcept
    {
        auto* const table = host._pointerContacts.get();
        if (! table)
            return;
        if (contactId == 0u)
            table->mouseConsumed = true;
        else if (auto* const contact = table->Find(contactId))
            contact->role = ControlHost::ContactRole::Rejected;
        if (table->doubleClickOwnerId == contactId)
            host.ClearPendingPointerDoubleClick();
    }
    // Whether pressed contact `id` presses the secondary button (decided at its press); nothing when it is not pressed here.
    [[nodiscard]] static std::optional<bool> PressedContactSecondButton(ControlHost& host, uint32_t id) noexcept
    {
        const auto* const contact = host._pointerContacts ? host._pointerContacts->Find(id) : nullptr;
        if (! contact || contact->phase == ControlHost::PointerContacts::Contact::Phase::InRange)
            return std::nullopt;
        return contact->secondButton;
    }
    // A DxUi menu's modal loop took this contact's lift on its owner (no control behind the menu sees it): the table learns
    // it silently, so a press handler that ran the loop takes no capture for it afterwards. A contact that already held a
    // gesture (a slot, or the host's capture its press took) ends it as a capture loss instead.
    static void ContactLiftedElsewhere(ControlHost& host, uint32_t id) noexcept
    {
        using Contact          = ControlHost::PointerContacts::Contact;
        auto* const table      = host._pointerContacts.get();
        Contact* const contact = table ? table->Find(id) : nullptr;
        if (! contact || contact->phase == Contact::Phase::InRange)
            return;
        if (contact->LiveCaptured() || (contact->pressCapture && host._capturedControl == contact->pressCapture))
        {
            host.EndPointerContact(id);
            return;
        }
        if (table->hoverOwnerId == id)
            table->hoverOwnerId = 0u;
        if (contact->device != PointerDevice::Pen)
        {
            table->Remove(id);
            return;
        }
        contact->role     = ControlHost::ContactRole::Primary; // a pen that lifts hovers on, refused no longer
        contact->phase    = Contact::Phase::InRange;
        contact->captured = nullptr;
        contact->capturedLifetime.reset();
    }
};
} // namespace DxUi

namespace DxUi::Detail
{
// What a host of this thread is delivering now, published for the duration of each delivery (a native host's message, an
// embedded host's input call, a secondary contact's dispatch): the host, and the touch or pen contact whose event it is (0:
// none, so a mouse or keyboard message a host delivers inside a contact's handler never counts as that contact), and
// whether the event is that contact's own end. A DxUi menu's modal loop names its opening contact from it
// (MenuLoopOpeningContact), whichever window owns the menu. Limit (W5.8 review 6): only a delivery a host makes publishes a
// record, so code that runs inside a contact's handler without one (a timer procedure, a COM or UI Automation call, a
// message to a window no host serves) still counts as that contact: a menu opened there names it as its opening contact.
// A thread-local stack of scope guards on the owner thread's stack: no allocation, no lock; a host's destructor withdraws
// its records (Abandon).
class ContactDelivery final
{
public:
    ContactDelivery(ControlHost& host, uint32_t id, bool ending) noexcept : _host(&host), _id(id), _ending(ending), _previous(_active)
    {
        _active = this;
    }
    ContactDelivery(const ContactDelivery&)            = delete;
    ContactDelivery(ContactDelivery&&)                 = delete;
    ContactDelivery& operator=(const ContactDelivery&) = delete;
    ContactDelivery& operator=(ContactDelivery&&)      = delete;
    ~ContactDelivery()
    {
        _active = _previous;
    }

    // The same delivery turns out to be a contact's event (a native message routed as a primary contact's).
    void Retarget(uint32_t id, bool ending) noexcept
    {
        _id     = id;
        _ending = ending;
    }
    [[nodiscard]] ControlHost* Host() const noexcept
    {
        return _host;
    }
    [[nodiscard]] uint32_t Id() const noexcept
    {
        return _id;
    }
    [[nodiscard]] bool Ending() const noexcept
    {
        return _ending;
    }
    // The innermost delivery on this thread, or nullptr when no host delivers anything.
    [[nodiscard]] static const ContactDelivery* Current() noexcept
    {
        return _active;
    }
    static void Abandon(const ControlHost& host) noexcept
    {
        for (auto* delivery = _active; delivery; delivery = delivery->_previous)
            if (delivery->_host == &host)
                delivery->_host = nullptr;
    }

private:
    static inline thread_local ContactDelivery* _active = nullptr;
    ControlHost* _host;
    uint32_t _id;
    bool _ending;
    ContactDelivery* const _previous;
};
} // namespace DxUi::Detail
