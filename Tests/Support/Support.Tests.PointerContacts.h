#pragma once
// Touch and pen contacts (plan W5.8; Specs/UI/UI_InputAndAccessibility.md, "Touch and pen contacts"), shared by the native
// and embedded tests: a control that records the pointer each callback reads, and the pointer seam's test reader, which
// answers a native host's GetPointerInfo for synthetic pointer ids so that a test can send WM_POINTER* messages to a host
// without injecting any input into the desktop.
#include "Controls/DxUi.PointerContacts.h"

#include <DxUi/DxUi.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace PointerContactsTest
{
// What a ContactProbe saw.
struct ContactLog
{
    size_t down        = 0u;
    size_t rightDown   = 0u;
    size_t move        = 0u;
    size_t up          = 0u;
    size_t rightUp     = 0u;
    size_t captureLost = 0u;
    size_t hoverEnter  = 0u;
    size_t hoverLeave  = 0u;
    size_t middleDown  = 0u;
    size_t middleUp    = 0u;
    size_t doubleClick = 0u;
    DxUi::PointerDetails downDetails{}; // the pointer as the latest press read it
    DxUi::PointerDetails lastDetails{}; // the pointer as the latest callback read it
    D2D1_POINT_2F lastPoint{};
    UINT downModifiers = 0u; // the keys the latest press read
    UINT moveModifiers = 0u; // and the latest move
    // Runs inside the press's callback, after it is recorded (a nested message loop, a cancel, a removal).
    std::function<void(DxUi::ControlHost& host)> onDown;
    // The same for a middle press.
    std::function<void(DxUi::ControlHost& host)> onMiddleDown;
};

// Existing identity traits delete these implicit operations. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
// A control that takes every press and records each callback with the pointer the host reports while calling it.
class ContactProbe final : public DxUi::Control
{
public:
    explicit ContactProbe(ContactLog& log) : _log(&log)
    {
    }

    void Paint(DxUi::ControlHost& /*host*/) const override
    {
    }

    bool OnMouseDown(DxUi::ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override
    {
        ++(rightButton ? _log->rightDown : _log->down);
        Note(host, point);
        _log->downDetails   = _log->lastDetails;
        _log->downModifiers = modifiers;
        // A handler may clear or replace itself (several tests do): the call runs on a copy, so its closure outlives it.
        if (const auto handler = _log->onDown)
            handler(host);
        return true;
    }

    bool OnMouseMove(DxUi::ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override
    {
        ++_log->move;
        _log->moveModifiers = modifiers;
        Note(host, point);
        return true;
    }

    bool OnMouseUp(DxUi::ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/) override
    {
        ++(rightButton ? _log->rightUp : _log->up);
        Note(host, point);
        return true;
    }

    bool OnMouseDoubleClick(DxUi::ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override
    {
        ++_log->doubleClick;
        return OnMouseDown(host, point, rightButton, modifiers);
    }

    bool OnMouseMiddleDown(DxUi::ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/) override
    {
        ++_log->middleDown;
        Note(host, point);
        if (const auto handler = _log->onMiddleDown)
            handler(host);
        return true;
    }

    bool OnMouseMiddleUp(DxUi::ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/) override
    {
        ++_log->middleUp;
        Note(host, point);
        return true;
    }

    void OnCaptureLost(DxUi::ControlHost& host) override
    {
        ++_log->captureLost;
        Control::OnCaptureLost(host);
    }

protected:
    void OnHoverChanged(DxUi::ControlHost& host, bool hovered) override
    {
        ++(hovered ? _log->hoverEnter : _log->hoverLeave);
        Control::OnHoverChanged(host, hovered);
    }

private:
    void Note(const DxUi::ControlHost& host, D2D1_POINT_2F point) noexcept
    {
        _log->lastDetails = host.GetPointerDetails();
        _log->lastPoint   = point;
    }

    ContactLog* _log = nullptr;
};
#pragma warning(pop)

// Pointer flags of the messages Windows sends for one contact.
inline constexpr POINTER_FLAGS kTouchDown = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_DOWN | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE;
inline constexpr POINTER_FLAGS kTouchMove =
    POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_UPDATE | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE;
inline constexpr POINTER_FLAGS kTouchUp  = POINTER_FLAG_UP | POINTER_FLAG_PRIMARY | POINTER_FLAG_CONFIDENCE;
inline constexpr POINTER_FLAGS kPenHover = POINTER_FLAG_INRANGE | POINTER_FLAG_UPDATE | POINTER_FLAG_PRIMARY;
inline constexpr POINTER_FLAGS kPenDown  = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_DOWN | POINTER_FLAG_PRIMARY;
inline constexpr POINTER_FLAGS kPenMove  = POINTER_FLAG_INRANGE | POINTER_FLAG_INCONTACT | POINTER_FLAG_UPDATE | POINTER_FLAG_PRIMARY;
inline constexpr POINTER_FLAGS kPenUp    = POINTER_FLAG_INRANGE | POINTER_FLAG_UP | POINTER_FLAG_PRIMARY;
inline constexpr POINTER_FLAGS kPenLeave = POINTER_FLAG_PRIMARY;

// The pointer seam's reader for this thread while it lives: GetPointerType and GetPointerInfo (or GetPointerPenInfo) of a
// pointer id answer what the test last set for it; an id the test never set, or forgot, is unknown to "Windows".
class FakePointers final
{
public:
    static constexpr UINT32 kIds = 16u;

    FakePointers() noexcept
    {
        DxUi::Detail::SetPointerSampleReaderForTest(&FakePointers::Read, this);
    }
    ~FakePointers()
    {
        DxUi::Detail::SetPointerSampleReaderForTest(nullptr, nullptr);
    }
    FakePointers(const FakePointers&)            = delete;
    FakePointers& operator=(const FakePointers&) = delete;
    FakePointers(FakePointers&&)                 = delete;
    FakePointers& operator=(FakePointers&&)      = delete;

    // `pointPx` is in screen pixels, as Windows reports it (a host without a window treats it as its client point).
    void Touch(UINT32 id, POINT pointPx, POINTER_FLAGS flags, DWORD keyStates = 0u) noexcept
    {
        static_cast<void>(Set(id, PT_TOUCH, pointPx, flags, keyStates));
    }
    // A pen with pressure 0..1024 and tilt in degrees; `penFlags` carries PEN_FLAG_BARREL, PEN_FLAG_INVERTED or PEN_FLAG_ERASER.
    void Pen(UINT32 id, POINT pointPx, POINTER_FLAGS flags, UINT32 pressure = 0u, INT32 tiltX = 0, INT32 tiltY = 0, PEN_FLAGS penFlags = PEN_FLAG_NONE) noexcept
    {
        DxUi::Detail::PointerSample& sample = Set(id, PT_PEN, pointPx, flags, 0u);
        sample.pen.pointerInfo              = sample.info;
        sample.pen.penFlags                 = penFlags;
        sample.pen.penMask                  = PEN_MASK_PRESSURE | PEN_MASK_TILT_X | PEN_MASK_TILT_Y;
        sample.pen.pressure                 = pressure;
        sample.pen.tiltX                    = tiltX;
        sample.pen.tiltY                    = tiltY;
    }
    // A pointer of another type (the mouse in pointer messages), which a host leaves to Windows.
    void Other(UINT32 id, POINTER_INPUT_TYPE type, POINT pointPx, POINTER_FLAGS flags) noexcept
    {
        static_cast<void>(Set(id, type, pointPx, flags, 0u));
    }
    void Forget(UINT32 id) noexcept
    {
        if (id < kIds)
            _known[id] = false;
    }
    [[nodiscard]] size_t Reads() const noexcept
    {
        return _reads;
    }
    // The time stamp (POINTER_INFO::dwTime, milliseconds) of the samples set from now on: the long press reads it, so a test
    // sets the time a contact is held instead of waiting.
    void SetTimeMs(DWORD timeMs) noexcept
    {
        _timeMs = timeMs;
    }

private:
    DxUi::Detail::PointerSample& Set(UINT32 id, POINTER_INPUT_TYPE type, POINT pointPx, POINTER_FLAGS flags, DWORD keyStates) noexcept
    {
        const UINT32 slot                   = id % kIds;
        DxUi::Detail::PointerSample& sample = _samples[slot];
        sample                              = DxUi::Detail::PointerSample{};
        sample.type                         = type;
        sample.info.pointerType             = type;
        sample.info.pointerId               = id;
        sample.info.pointerFlags            = flags;
        sample.info.ptPixelLocation         = pointPx;
        sample.info.dwKeyStates             = keyStates;
        sample.info.dwTime                  = _timeMs;
        _known[slot]                        = id < kIds;
        return sample;
    }
    static bool Read(void* context, UINT32 pointerId, DxUi::Detail::PointerSample& sample) noexcept
    {
        auto* const self = static_cast<FakePointers*>(context);
        ++self->_reads;
        if (pointerId >= kIds || ! self->_known[pointerId])
            return false;
        sample = self->_samples[pointerId];
        return true;
    }

    std::array<DxUi::Detail::PointerSample, kIds> _samples{};
    std::array<bool, kIds> _known{};
    size_t _reads = 0u;
    DWORD _timeMs = 0u;
};
} // namespace PointerContactsTest
