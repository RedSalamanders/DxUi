#pragma once

// What a window host presents after a change and then an unrelated region frame (plan item W4.9; Rendering_Win32Host.md,
// "Partial present", the duty to invalidate). Under partial present a change made without an invalidation is not repaired by
// the next frame: only the frame's rectangles are repainted, and outside them the window goes on showing the earlier pixels.
// These helpers run a scene on a non-activating, off-screen window, make one change, let the frames it asked for paint, then
// repaint one small marker far from it (a region frame elsewhere) and compare the presented image with a whole draw of the
// current state (a capture, which presents nothing).
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <climits>
#include <cstring>
#include <exception>
#include <format>
#include <string>
#include <thread>

namespace RegionFrameProbe
{
using DxUi::TestSupport::PresentedCaptureStatus;
using DxUi::TestSupport::PresentedWindowImage;

inline constexpr COLORREF kBackdrop{RGB(0xF0, 0x80, 0x00)};

// A declared control that paints nothing: invalidated, the next frame's region is its extent alone.
class Marker final : public DxUi::Control
{
public:
    Marker() noexcept
    {
        DeclarePaintOverhang();
    }
    ~Marker() override               = default;
    Marker(const Marker&)            = delete;
    Marker& operator=(const Marker&) = delete;
    Marker(Marker&&)                 = delete;
    Marker& operator=(Marker&&)      = delete;
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
};

[[nodiscard]] inline size_t Differences(const PresentedWindowImage& a, const PresentedWindowImage& b) noexcept
{
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return SIZE_MAX;
    size_t count = 0u;
    for (size_t offset = 0u; offset + 4u <= a.bgraPixels.size(); offset += 4u)
        if (std::memcmp(&a.bgraPixels[offset], &b.bgraPixels[offset], 4u) != 0)
            ++count;
    return count;
}

// The count, bounding box and first pixel of what differs, or "" when nothing does.
[[nodiscard]] inline std::string DescribeDifferences(const PresentedWindowImage& shown, const PresentedWindowImage& expected)
{
    if (shown.widthPx != expected.widthPx || shown.heightPx != expected.heightPx || shown.bgraPixels.size() != expected.bgraPixels.size())
        return std::format("size {}x{} against {}x{}", shown.widthPx, shown.heightPx, expected.widthPx, expected.heightPx);
    LONG left = LONG_MAX, top = LONG_MAX, right = 0, bottom = 0;
    size_t count = 0u, first = SIZE_MAX;
    for (UINT y = 0u; y < shown.heightPx; ++y)
        for (UINT x = 0u; x < shown.widthPx; ++x)
        {
            const size_t offset = (static_cast<size_t>(y) * shown.widthPx + x) * 4u;
            if (std::memcmp(&shown.bgraPixels[offset], &expected.bgraPixels[offset], 4u) == 0)
                continue;
            if (count++ == 0u)
                first = offset;
            left   = (std::min)(left, LONG(x));
            top    = (std::min)(top, LONG(y));
            right  = (std::max)(right, LONG(x) + 1);
            bottom = (std::max)(bottom, LONG(y) + 1);
        }
    if (count == 0u)
        return {};
    return std::format("{} pixels differ in [{},{},{},{}), first ({},{}) shown {:02X}{:02X}{:02X} expected {:02X}{:02X}{:02X}",
                       count,
                       left,
                       top,
                       right,
                       bottom,
                       (first / 4u) % shown.widthPx,
                       (first / 4u) / shown.widthPx,
                       shown.bgraPixels[first + 2u],
                       shown.bgraPixels[first + 1u],
                       shown.bgraPixels[first],
                       expected.bgraPixels[first + 2u],
                       expected.bgraPixels[first + 1u],
                       expected.bgraPixels[first]);
}

// Runs `body` on a fresh thread that cannot activate or focus desktop windows; false when there is no interactive desktop
// (the presented-image capture needs its compositor). A body whose UI Automation SetFocus calls ask for the focus (and are
// refused) passes `focusRequestsExpected`: the refused requests are then printed instead of failing the test.
template <typename Body> [[nodiscard]] bool RunOnProbeThread(const Body& body, bool focusRequestsExpected = false)
{
    bool ran = true;
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the region-frame probe cannot activate or focus desktop windows");
            if (! DxUi::TestSupport::HasInteractiveWindowStation())
            {
                ran = false;
                return;
            }
            body();
            if (focusRequestsExpected)
                std::cout << std::format(
                    "    [W4.9] refused requests of the probe: {} activation(s), {} focus\n", blocker.BlockedActivationCount(), blocker.BlockedFocusCount());
            else
                Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u, "the region-frame probe never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
    return ran;
}

// Paints until nothing is pending (an update region or a paint the pacer deferred), each frame with a credit taken first.
inline void PumpFrames(AttachedHostWindow& window)
{
    for (int round = 0; round < 32 && (GetUpdateRect(window.Hwnd(), nullptr, FALSE) != FALSE || window.Host().DebugGetFramePacerStateForTest().deferred);
         ++round)
    {
        Require(AwaitFrameCreditForTest(window.Host()), "a credit for the probe frame");
        static_cast<void>(UpdateWindow(window.Hwnd()));
        window.PumpMessages();
    }
}

// Shows the window off-screen at `clientPx`, at 96 DPI whatever the monitor says, without activation.
inline void PlaceAt96Dpi(AttachedHostWindow& window, SIZE clientPx)
{
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the probe window shows off-screen without activation");
    RECT outer{};
    GetWindowRect(window.Hwnd(), &outer);
    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(96, 96), reinterpret_cast<LPARAM>(&outer), handled));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), clientPx), "the probe window keeps its size");
    Require(window.Host().GetDpi() == 96.0f, "the probe window paints at 96 DPI");
}

// The presented image against a whole draw of the current state: "" when they agree within the capture's frame budget.
// Channel endpoints make the backdrop contribution exactly zero or 255 - alpha, independent of compositor rounding.
[[nodiscard]] inline std::string PresentedAgainstWholeDraw(AttachedHostWindow& window, bool composition, COLORREF backdrop = RGB(0xFF, 0x00, 0xFF))
{
    DxUi::WindowHostBitmapCapture whole;
    Require(window.Host().DebugCaptureBitmap(whole), "the whole draw of the current state renders");
    const PresentedWindowImage expected = DxUi::TestSupport::ComposeOverBackdrop(whole.widthPx, whole.heightPx, whole.bgraPixels, composition, backdrop);
    PresentedWindowImage shown;
    const PresentedCaptureStatus status = DxUi::TestSupport::WaitForPresentedFrame(
        window.Hwnd(), [&](const PresentedWindowImage& image) { return Differences(image, expected) == 0u; }, shown, backdrop);
    if (status == PresentedCaptureStatus::Captured)
        return {};
    std::string described = DescribeDifferences(shown, expected);
    return described.empty() ? std::format("capture status {}", static_cast<int>(status)) : described;
}

struct StepResult final
{
    uint64_t changePresents        = 0u; // presents the change's own frames made
    uint64_t changePixels          = 0u; // pixels they presented
    uint64_t changePresentsPartial = 0u; // of which partial
    uint64_t markerPresentsPartial = 0u; // partial presents of the marker's region frame
    std::string mismatch;                // "" when the presented image equals a whole draw after the marker's frame
};

// `change`, the frames it asked for, then the marker's region frame; the presented image is then compared with a whole draw.
template <typename Change>
[[nodiscard]] StepResult ChangeThenRegionFrameElsewhere(AttachedHostWindow& window, const Marker& marker, bool composition, const Change& change)
{
    StepResult result;
    {
        const DxUi::Detail::WorkCounterScope scope;
        change();
        PumpFrames(window);
        const auto work              = scope.Delta();
        result.changePresents        = work.frame.presents;
        result.changePixels          = work.frame.presentPixels;
        result.changePresentsPartial = work.frame.presentsPartial;
    }
    {
        const DxUi::Detail::WorkCounterScope scope;
        marker.Repaint(window.Host());
        PumpFrames(window);
        result.markerPresentsPartial = scope.Delta().frame.presentsPartial;
    }
    result.mismatch = PresentedAgainstWholeDraw(window, composition);
    return result;
}
} // namespace RegionFrameProbe
