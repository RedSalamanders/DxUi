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

// A native long press: a primary touch or pen contact held this long within kPointerHoldSlopDip of its press point
// becomes a secondary-button click at that point.
inline constexpr UINT kPointerHoldMs        = 800u;
inline constexpr float kPointerHoldSlopDip  = 8.0f;
inline constexpr size_t kMaxPointerContacts = 10u;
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
            Pressed, // in contact within the hold slop of its press point
            Moved,   // in contact, moved beyond the slop: no long press
            Held,    // its long press became a secondary-button click; the rest of the contact is consumed
        };
        uint32_t id          = 0u;
        PointerDevice device = PointerDevice::Touch;
        ContactRole role     = ContactRole::Primary;
        Phase phase          = Phase::InRange;
        // Secondary only (the primary contact's capture is the host's own): its captured control, compared and revalidated
        // through its lifetime token before any use.
        Control* captured = nullptr;
        std::weak_ptr<int> capturedLifetime;
        D2D1_RECT_F capturedBounds{};
        D2D1_POINT_2F pressDip{};
        PointerDetails details{};
        bool secondButton = false; // the primary contact's press went to the right button (pen barrel)
    };
    std::array<Contact, Detail::kMaxPointerContacts> contacts{};
    size_t count = 0u;
    // The primary contact whose long press is pending (native hosts only; its timer is ControlHost::_pointerHoldTimerId,
    // none on a host without a window, where only a test fires it).
    std::optional<uint32_t> holdContactId;

    [[nodiscard]] Contact* Find(uint32_t id) noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].id == id)
                return &contacts[index];
        return nullptr;
    }
    [[nodiscard]] Contact* FindRole(ContactRole role) noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].role == role)
                return &contacts[index];
        return nullptr;
    }
    [[nodiscard]] bool PenInRange() const noexcept
    {
        for (size_t index = 0u; index < count; ++index)
            if (contacts[index].device == PointerDevice::Pen)
                return true;
        return false;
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
    // The captured control of secondary contact `id`, or the host's capture for its primary contact.
    [[nodiscard]] static Control* ContactCapture(const ControlHost& host, uint32_t id) noexcept
    {
        if (! host._pointerContacts)
            return nullptr;
        for (size_t index = 0u; index < host._pointerContacts->count; ++index)
        {
            const auto& contact = host._pointerContacts->contacts[index];
            if (contact.id == id)
                return contact.role == ControlHost::ContactRole::Primary ? host._capturedControl
                       : contact.capturedLifetime.expired()              ? nullptr
                                                                         : contact.captured;
        }
        return nullptr;
    }
    // Whether the native long-press timer is armed, and its firing, without waiting for it.
    [[nodiscard]] static bool PointerHoldArmed(const ControlHost& host) noexcept
    {
        return host._pointerContacts && host._pointerContacts->holdContactId.has_value();
    }
    static void FirePointerHold(ControlHost& host) noexcept
    {
        host.OnPointerHoldDue();
    }
    [[nodiscard]] static bool DispatchingContact(const ControlHost& host) noexcept
    {
        return host.IsDispatchingPointerContact();
    }
};
} // namespace DxUi
