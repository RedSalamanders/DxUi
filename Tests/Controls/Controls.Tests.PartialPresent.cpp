// Native partial present (plan item W4.9): see Controls.Tests.PartialPresent.h.
#include "Controls.Tests.PartialPresent.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.MenuPopupReadiness.h"
#include "Controls.Tests.PresentedFrame.h"
#include "Controls/DxUi.Internal.h"
#include "Embedded.Tests.PerformanceFixtureFx1.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support.Tests.PresentedWindowCapture.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include <d2d1_3.h>
#include <dxgi1_6.h>

#include <array>
#include <atomic>
#include <chrono>
#include <exception>
#include <format>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Painters are owned by their host and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
namespace
{
using DxUi::TestSupport::PresentedCaptureStatus;
using DxUi::TestSupport::PresentedWindowImage;

constexpr LONG kWidthPx  = 192;
constexpr LONG kHeightPx = 128;
constexpr COLORREF kBackdrop{RGB(0xF0, 0x80, 0x00)};
// The FX1 fixture contains fractional alpha. Black preserves its premultiplied color without an extra rounding step.
constexpr COLORREF kFx1Backdrop{RGB(0, 0, 0)};
// Four disjoint rectangles; everything else is the background.
constexpr std::array<RECT, 4u> kRects{{{8, 8, 48, 40}, {56, 8, 96, 40}, {104, 8, 144, 40}, {8, 56, 48, 88}}};
constexpr uint32_t kBackground = 0x204060u; // 0xRRGGBB

// Every rectangle and generation has its own color, so a pixel names the frame that painted it.
[[nodiscard]] constexpr uint32_t ColorOf(size_t rect, uint8_t generation) noexcept
{
    constexpr std::array<std::array<uint32_t, 3u>, 4u> colors{
        {{0xC01010u, 0x10C010u, 0xC0C010u}, {0x1010C0u, 0xC010C0u, 0x10C0C0u}, {0xE08020u, 0x20E080u, 0x8020E0u}, {0x606060u, 0xA0A0A0u, 0xE0E0E0u}}};
    return colors[rect][generation];
}

[[nodiscard]] D2D1_COLOR_F ToColor(uint32_t rgb) noexcept
{
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16u) & 0xFFu) / 255.0f, static_cast<float>((rgb >> 8u) & 0xFFu) / 255.0f, static_cast<float>(rgb & 0xFFu) / 255.0f, 1.0f);
}

// Aliased, pixel-aligned fills at any DPI: the expected image is exact.
class GenerationPainter final : public DxUi::Control
{
public:
    explicit GenerationPainter(const std::array<uint8_t, 4u>& generations) noexcept : _generations(&generations)
    {
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const float dipPerPx = 96.0f / host.GetDpi();
        const auto toDip     = [dipPerPx](const RECT& r) noexcept
        {
            return D2D1::RectF(static_cast<float>(r.left) * dipPerPx,
                               static_cast<float>(r.top) * dipPerPx,
                               static_cast<float>(r.right) * dipPerPx,
                               static_cast<float>(r.bottom) * dipPerPx);
        };
        const D2D1_ANTIALIAS_MODE previous = dc->GetAntialiasMode();
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        if (auto* brush = host.GetSolidBrush(ToColor(kBackground)))
            dc->FillRectangle(toDip(RECT{0, 0, kWidthPx, kHeightPx}), brush);
        for (size_t index = 0u; index < kRects.size(); ++index)
            if (auto* brush = host.GetSolidBrush(ToColor(ColorOf(index, (*_generations)[index]))))
                dc->FillRectangle(toDip(kRects[index]), brush);
        dc->SetAntialiasMode(previous);
    }

private:
    const std::array<uint8_t, 4u>* _generations;
};

[[nodiscard]] uint32_t RgbAt(const std::vector<uint8_t>& bgra, LONG x, LONG y) noexcept
{
    const size_t index = (static_cast<size_t>(y) * kWidthPx + static_cast<size_t>(x)) * 4u;
    return (uint32_t(bgra[index + 2u]) << 16u) | (uint32_t(bgra[index + 1u]) << 8u) | uint32_t(bgra[index]);
}

// The generation a rectangle shows (its center pixel), or -1 for a color that is no generation of it.
[[nodiscard]] int GenerationShown(const std::vector<uint8_t>& bgra, size_t rect) noexcept
{
    const RECT& r       = kRects[rect];
    const uint32_t seen = RgbAt(bgra, (r.left + r.right) / 2, (r.top + r.bottom) / 2);
    for (uint8_t generation = 0u; generation < 3u; ++generation)
        if (seen == ColorOf(rect, generation))
            return generation;
    return -1;
}

[[nodiscard]] PresentedWindowImage ExpectedImage(const std::array<uint8_t, 4u>& generations)
{
    PresentedWindowImage image;
    image.widthPx  = kWidthPx;
    image.heightPx = kHeightPx;
    image.bgraPixels.resize(static_cast<size_t>(kWidthPx) * kHeightPx * 4u);
    for (LONG y = 0; y < kHeightPx; ++y)
        for (LONG x = 0; x < kWidthPx; ++x)
        {
            uint32_t rgb = kBackground;
            for (size_t index = 0u; index < kRects.size(); ++index)
                if (x >= kRects[index].left && x < kRects[index].right && y >= kRects[index].top && y < kRects[index].bottom)
                    rgb = ColorOf(index, generations[index]);
            const size_t offset           = (static_cast<size_t>(y) * kWidthPx + static_cast<size_t>(x)) * 4u;
            image.bgraPixels[offset + 0u] = static_cast<uint8_t>(rgb & 0xFFu);
            image.bgraPixels[offset + 1u] = static_cast<uint8_t>((rgb >> 8u) & 0xFFu);
            image.bgraPixels[offset + 2u] = static_cast<uint8_t>((rgb >> 16u) & 0xFFu);
            image.bgraPixels[offset + 3u] = 255u;
        }
    return image;
}

[[nodiscard]] size_t CountDifferences(const PresentedWindowImage& a, const PresentedWindowImage& b) noexcept
{
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return SIZE_MAX;
    size_t differing = 0u;
    for (size_t offset = 0u; offset + 4u <= a.bgraPixels.size(); offset += 4u)
        if (std::memcmp(&a.bgraPixels[offset], &b.bgraPixels[offset], 4u) != 0)
            ++differing;
    return differing;
}

// The presented image once two reads in a row agree: the compositor may show a presented frame one compositor frame late, so
// a single read can be the frame before (within the capture's frame budget).
[[nodiscard]] PresentedCaptureStatus ReadSettledImage(HWND hwnd, PresentedWindowImage& out, COLORREF backdrop = kBackdrop)
{
    PresentedWindowImage last;
    bool haveLast = false;
    return DxUi::TestSupport::WaitForPresentedFrame(hwnd,
                                                    [&](const PresentedWindowImage& shown)
    {
        const bool same = haveLast && CountDifferences(shown, last) == 0u;
        last            = shown;
        haveLast        = true;
        return same;
    },
                                                    out,
                                                    backdrop);
}

// The window frame verifier is these tests' instrument (its reference is what the presented image is compared with), so it is on
// for their scope whatever DXUI_FRAME_VERIFY says, and a difference fails the test.
class ForcedFrameVerifier final
{
public:
    ForcedFrameVerifier() noexcept : _previous(DxUi::Detail::GetPaintRegionVerificationForTest())
    {
        DxUi::Detail::SetPaintRegionMismatchObserverForTest(&FrameVerifier::OnMismatchFail);
        DxUi::Detail::SetPaintRegionTransientObserverForTest(&FrameVerifier::OnTransientFail);
        DxUi::Detail::SetPaintRegionVerificationForTest(true);
    }
    ~ForcedFrameVerifier()
    {
        DxUi::Detail::SetPaintRegionVerificationForTest(_previous);
    }
    ForcedFrameVerifier(const ForcedFrameVerifier&)            = delete;
    ForcedFrameVerifier& operator=(const ForcedFrameVerifier&) = delete;
    ForcedFrameVerifier(ForcedFrameVerifier&&)                 = delete;
    ForcedFrameVerifier& operator=(ForcedFrameVerifier&&)      = delete;

private:
    bool _previous = false;
};

enum class Outcome : uint8_t
{
    Passed,
    NoHardwareAdapter,
    NoInteractiveDesktop,
};

[[nodiscard]] bool IsSoftwareAdapter(DxUi::ControlHost& host)
{
    const auto adapter = PresentedFrameTests::ReadAdapterIdentity(host);
    std::cerr << std::format("    [W4.9] adapter \"{}\" vendor 0x{:04X}\n", adapter.description, adapter.vendorId);
    return adapter.software;
}

// Runs `body` on a fresh thread that blocks activation (the thread's native device pool starts empty, so a WARP request is
// never inherited or refused), and relays a failure.
template <typename Body> Outcome RunOnFixtureThread(const Body& body)
{
    Outcome outcome = Outcome::Passed;
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the partial-present fixture cannot activate or focus desktop windows");
            outcome = body();
            Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u,
                    "the partial-present fixture never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
    return outcome;
}

Outcome RunBufferHistoryCase(bool forceWarp, DxUi::WindowHost::PresentationMode mode)
{
    const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the partial-present window is per-monitor DPI aware");
    std::array<uint8_t, 4u> generations{};
    auto window            = std::make_unique<AttachedHostWindow>(mode, forceWarp);
    DxUi::WindowHost& host = window->Host();
    auto theme             = host.GetTheme();
    theme.reducedMotion    = true;
    host.SetTheme(theme);
    host.SetRoot(std::make_unique<GenerationPainter>(generations));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{kWidthPx, kHeightPx}),
            "the partial-present window shows off-screen without activation");
    window->PumpMessages();
    const bool software = IsSoftwareAdapter(host);
    if (forceWarp)
        Require(software, "the WARP case renders on a software adapter");
    else if (software)
        return Outcome::NoHardwareAdapter;
    const char* const caseName = forceWarp ? (composition ? "warp composition" : "warp hwnd") : (composition ? "hardware composition" : "hardware hwnd");

    // Where the update region of this off-screen window lies after InvalidateRect with a rectangle (what WM_PAINT can read).
    {
        RECT invalid = kRects[1];
        static_cast<void>(InvalidateRect(window->Hwnd(), &invalid, FALSE));
        const wil::unique_hrgn region(CreateRectRgn(0, 0, 0, 0));
        const int type = GetUpdateRgn(window->Hwnd(), region.get(), FALSE);
        RECT box{};
        static_cast<void>(GetRgnBox(region.get(), &box));
        RECT updateRect{};
        const BOOL hasUpdate = GetUpdateRect(window->Hwnd(), &updateRect, FALSE);
        std::cerr << std::format(
            "    [W4.9] {}: InvalidateRect({},{},{},{}) off-screen: GetUpdateRgn type {} box ({},{},{},{}); GetUpdateRect {} ({},{},{},{})\n",
            caseName,
            invalid.left,
            invalid.top,
            invalid.right,
            invalid.bottom,
            type,
            box.left,
            box.top,
            box.right,
            box.bottom,
            hasUpdate,
            updateRect.left,
            updateRect.top,
            updateRect.right,
            updateRect.bottom);
        static_cast<void>(ValidateRect(window->Hwnd(), nullptr));
    }
    window->PumpMessages();
    Require(GetUpdateRect(window->Hwnd(), nullptr, FALSE) == FALSE, "no paint is pending before the sequence");

    const auto composed = [&](const DxUi::WindowHostBitmapCapture& buffer)
    { return DxUi::TestSupport::ComposeOverBackdrop(buffer.widthPx, buffer.heightPx, buffer.bgraPixels, composition, kBackdrop); };
    const auto capturePresented = [&](size_t rect, uint8_t generation)
    {
        // Read again until the image equals the model (the compositor may show a frame one compositor frame late), within the
        // capture's frame budget; the last read is kept, so a real difference is still counted below.
        PresentedWindowImage image;
        const PresentedWindowImage expected = ExpectedImage(generations);
        const PresentedCaptureStatus status = DxUi::TestSupport::WaitForPresentedFrame(
            window->Hwnd(), [&](const PresentedWindowImage& shown) { return CountDifferences(shown, expected) == 0u; }, image, kBackdrop);
        Require(status == PresentedCaptureStatus::Captured || status == PresentedCaptureStatus::FrameNotShown, "the partial frame is read");
        Require(GenerationShown(image.bgraPixels, rect) == generation, "the partial frame reaches the compositor");
        return image;
    };
    // The full frame the show presented (generation 0 everywhere).
    {
        PresentedWindowImage shown;
        Require(ReadSettledImage(window->Hwnd(), shown) == PresentedCaptureStatus::Captured, "the full frame is read");
        Require(CountDifferences(shown, ExpectedImage(generations)) == 0u, "the presented full frame equals the model (capture calibration)");
    }
    // Frames 1 to 4 each repaint one rectangle; the back buffer is read just before each Present.
    std::array<std::array<int, 4u>, 4u> before{};
    for (size_t frame = 0u; frame < kRects.size(); ++frame)
    {
        generations[frame] = 1u;
        DxUi::WindowHostBitmapCapture prePresent;
        const uint64_t partialBefore = host.DebugGetPartialPresentAttemptCount();
        Require(host.DebugRenderDirtyRectForTest(kRects[frame], prePresent), "the partial frame renders with a pre-present back-buffer read");
        Require(host.DebugGetPartialPresentAttemptCount() == partialBefore + 1u && host.DebugGetLastPresentResult() == S_OK,
                "the frame is one successful Present1");
        const PresentedWindowImage composedBefore = composed(prePresent);
        for (size_t rect = 0u; rect < kRects.size(); ++rect)
            before[frame][rect] = GenerationShown(composedBefore.bgraPixels, rect);
        const PresentedWindowImage presented = capturePresented(frame, 1u);
        const size_t differences             = CountDifferences(presented, ExpectedImage(generations));
        std::cerr << std::format(
            "    [W4.9] {}: frame {} (rectangle {}): back buffer before Present shows generations {} {} {} {}; presented image: {} differences\n",
            caseName,
            frame + 1u,
            frame,
            before[frame][0],
            before[frame][1],
            before[frame][2],
            before[frame][3],
            differences);
        Require(differences == 0u, "the presented image after a partial present equals the model everywhere");
    }
    // From the second partial frame on, the buffer drawn into holds the frame before last, complete: every rectangle shows its
    // current generation except the one the previous frame repainted, which shows its generation of two frames ago.
    for (size_t frame = 1u; frame < kRects.size(); ++frame)
        for (size_t rect = 0u; rect < kRects.size(); ++rect)
        {
            const int current  = rect <= frame ? 1 : 0;
            const int expected = rect == frame - 1u ? 0 : current;
            Require(before[frame][rect] == expected,
                    "the back buffer before Present is the frame before last, stale exactly in the previous frame's rectangle");
        }
    return Outcome::Passed;
}

void RunBufferHistoryCases(bool forceWarp)
{
    for (const auto mode : {DxUi::WindowHost::PresentationMode::HwndSwapChain, DxUi::WindowHost::PresentationMode::CompositionSwapChain})
    {
        const Outcome outcome = RunOnFixtureThread([&] { return RunBufferHistoryCase(forceWarp, mode); });
        if (outcome == Outcome::NoInteractiveDesktop)
        {
            SkipDxUiTest("the partial-present capture needs an interactive desktop compositor");
            return;
        }
        if (outcome == Outcome::NoHardwareAdapter)
        {
            SkipDxUiTest("the partial-present hardware case needs a hardware Direct3D adapter");
            return;
        }
    }
}
// ------------------------------------------------------------------------------------------------------------------
// The presented image after a partial present (the verifier's second check, W0.6's capture)
// ------------------------------------------------------------------------------------------------------------------

// The bounding box of the pixels that differ between two images of one size.
struct Box final
{
    LONG left   = LONG_MAX;
    LONG top    = LONG_MAX;
    LONG right  = 0;
    LONG bottom = 0;
    [[nodiscard]] bool Empty() const noexcept
    {
        return right <= left || bottom <= top;
    }
    [[nodiscard]] uint64_t Width() const noexcept
    {
        return Empty() ? 0u : uint64_t(right - left);
    }
    [[nodiscard]] uint64_t Height() const noexcept
    {
        return Empty() ? 0u : uint64_t(bottom - top);
    }
};
[[nodiscard]] Box DifferenceBox(const PresentedWindowImage& a, const PresentedWindowImage& b) noexcept
{
    Box box;
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return box;
    for (UINT y = 0u; y < a.heightPx; ++y)
        for (UINT x = 0u; x < a.widthPx; ++x)
        {
            const size_t offset = (size_t(y) * a.widthPx + x) * 4u;
            if (std::memcmp(&a.bgraPixels[offset], &b.bgraPixels[offset], 4u) == 0)
                continue;
            box.left   = (std::min)(box.left, LONG(x));
            box.top    = (std::min)(box.top, LONG(y));
            box.right  = (std::max)(box.right, LONG(x) + 1);
            box.bottom = (std::max)(box.bottom, LONG(y) + 1);
        }
    return box;
}

// After a partial present, the presented image equals the whole frame the window verifier painted for that frame (composed
// over the capture's backdrop in composition mode). Returns the presented image.
[[nodiscard]] PresentedWindowImage RequirePresentedEqualsReference(HWND hwnd, bool composition, const char* what, COLORREF backdrop = kBackdrop)
{
    DxUi::WindowHostBitmapCapture reference;
    Require(DxUi::Detail::GetLastWindowFrameReferenceForTest(hwnd, reference), "the window verifier checked the partial frame (its reference exists)");
    const PresentedWindowImage expected =
        DxUi::TestSupport::ComposeOverBackdrop(reference.widthPx, reference.heightPx, reference.bgraPixels, composition, backdrop);
    PresentedWindowImage image;
    const PresentedCaptureStatus status = DxUi::TestSupport::WaitForPresentedFrame(
        hwnd, [&](const PresentedWindowImage& shown) { return CountDifferences(shown, expected) == 0u; }, image, backdrop);
    if (status != PresentedCaptureStatus::Captured)
        std::cerr << std::format("    [W4.9] {}: {}: {} differences against the whole frame (status: {})\n",
                                 what,
                                 DxUi::TestSupport::DescribePresentedCaptureStatus(status),
                                 CountDifferences(image, expected),
                                 static_cast<int>(status));
    Require(status == PresentedCaptureStatus::Captured, "W4.9 gate: the presented image after a partial present equals the whole frame (0 differences)");
    return image;
}

// ------------------------------------------------------------------------------------------------------------------
// FX1 on the window host
// ------------------------------------------------------------------------------------------------------------------

// FX1 on a window: its caret blinks on the host's own clock (the dispatcher's deadlines, in real time); the port moves nothing.
class IdlePort final : public PerformanceFixtures::HostPort
{
public:
    bool Pointer(const DxUi::PointerEvent&) override
    {
        return false;
    }
    bool Key(UINT, bool, UINT) override
    {
        return false;
    }
    bool Character(wchar_t, UINT) override
    {
        return false;
    }
    void AdvanceTime(uint64_t) override
    {
    }
    void Resize(UINT, UINT, float) override
    {
    }
    [[nodiscard]] uint64_t NowMs() const noexcept override
    {
        return 0u;
    }
};

struct Fx1Totals final
{
    uint64_t flips          = 0u;
    uint64_t presented      = 0u;
    uint64_t allowed        = 0u;
    uint64_t partialChecked = 0u;
};

// Flips measured per focused field: the caret blinks for 5 s after focus (FX1 pins Windows' 530 ms and 5 s timeout).
constexpr size_t kFlipsPerField = 6u;

Outcome RunFx1Case(bool forceWarp, DxUi::WindowHost::PresentationMode mode, Fx1Totals& totals)
{
    using namespace PerformanceFixtures;
    const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the FX1 window is per-monitor DPI aware");
    const Variant& variant = Fx1::kVariants[0];
    auto window            = std::make_unique<AttachedHostWindow>(mode, forceWarp);
    DxUi::WindowHost& host = window->Host();
    // The test advances one caret phase per capture. Keep real dispatcher wakes beyond the test interval.
    uint64_t nowTickMs = GetTickCount64() + 600'000u;
    host.DebugSetAnimationClockForTest(nowTickMs);
    host.DebugSetAnimationClockOwnsWakesForTest(true);
    const auto restoreClock = wil::scope_exit([&host]() noexcept
    {
        host.DebugSetAnimationClockOwnsWakesForTest(false);
        host.DebugSetAnimationClockForTest(std::nullopt);
    });
    window->AllowOuterSizeBeyondDesktop(SIZE{4096, 4096});
    auto theme          = host.GetTheme();
    theme.reducedMotion = Fx1::kDefinition.reducedMotion;
    host.SetTheme(theme);
    IdlePort port;
    Context context{Host::Window, variant, host, port};
    const std::unique_ptr<Scenario> scene = Fx1::kDefinition.create();
    RequireSucceeded(scene->Build(context), "FX1 builds on the window host");
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{LONG(variant.width), LONG(variant.height)}),
            "the FX1 window shows off-screen without activation");
    ShowWindow(window->Hwnd(), SW_SHOWNOACTIVATE);
    window->PumpMessages();
    const bool software = IsSoftwareAdapter(host);
    if (forceWarp)
        Require(software, "the WARP case renders on a software adapter");
    else if (software)
        return Outcome::NoHardwareAdapter;
    const char* const caseName = forceWarp ? (composition ? "warp composition" : "warp hwnd") : (composition ? "hardware composition" : "hardware hwnd");
    // Pumps the window's messages until `done` (the caret's own state, a present, nothing pending): the test judges pixels and
    // counts, never time. The two-minute bound only catches a hang (a flip is due every 530 ms).
    const auto pumpUntil = [&](const auto& done)
    {
        const uint64_t startedMs = GetTickCount64();
        for (;;)
        {
            window->PumpMessages();
            if (done())
                return;
            Require(GetTickCount64() - startedMs < 120'000u, "the FX1 window reaches the awaited state (a hang, not a slow machine, fails this)");
            static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 20u, QS_ALLINPUT));
        }
    };
    // Nothing waits to be painted: no update region and no paint the pacer deferred.
    const auto settled = [&]() { return GetUpdateRect(window->Hwnd(), nullptr, FALSE) == FALSE && ! host.DebugGetFramePacerStateForTest().deferred; };
    for (const size_t phase : {Fx1::kWarm, Fx1::kMultilineFocus})
    {
        scene->Step(context, phase, 0u); // focuses the editable (warm) or the multiline field
        pumpUntil(settled);
        // The fields' focus looks move under spring.micro (W5.4): they land on 16 ms frames of the test's clock, until the
        // caret's deadline is all that is scheduled, so each flip below presents the caret alone.
        for (int frame = 0; frame < 64 && host.DebugGetFrameScheduleWakeForTest().kind != 2u; ++frame)
        {
            nowTickMs += 16u;
            host.DebugSetAnimationClockForTest(nowTickMs);
            static_cast<void>(host.DebugAnimationTickForTest(nowTickMs));
            pumpUntil(settled);
        }
        Require(host.DebugGetFrameScheduleWakeForTest().kind == 2u, "the focus looks land and leave the caret's deadline alone scheduled");
        PresentedWindowImage previous;
        Require(ReadSettledImage(window->Hwnd(), previous, kFx1Backdrop) == PresentedCaptureStatus::Captured, "the focused FX1 field is read");
        for (size_t flip = 0u; flip < kFlipsPerField; ++flip)
        {
            const bool shown = host.DebugIsCaretClockVisibleForTest();
            const DxUi::Detail::WorkCounterScope scope;
            nowTickMs += Fx1::kCaretSettings.blinkTimeMs;
            host.DebugSetAnimationClockForTest(nowTickMs);
            static_cast<void>(host.DebugAnimationTickForTest(nowTickMs));
            pumpUntil([&]() { return host.DebugIsCaretClockVisibleForTest() != shown && scope.Delta().frame.presents != 0u && settled(); });
            const DxUi::Detail::WorkCounters work = scope.Delta();
            PresentedWindowImage presented;
            if (work.frame.presentsPartial != 0u)
            {
                Require(host.DebugGetLastPresentResult() == S_OK, "the FX1 region was presented successfully");
                presented = RequirePresentedEqualsReference(window->Hwnd(), composition, caseName, kFx1Backdrop);
                ++totals.partialChecked;
            }
            else
                Require(ReadSettledImage(window->Hwnd(), presented, kFx1Backdrop) == PresentedCaptureStatus::Captured, "the FX1 frame is read");
            const Box ink        = DifferenceBox(previous, presented);
            const uint64_t bound = (ink.Width() + 2u) * (ink.Height() + 2u);
            ++totals.flips;
            totals.presented += work.frame.presentPixels;
            totals.allowed += bound;
            std::cout << std::format(
                "    [W4.9] {} FX1 {} flip {}: caret {}, {} present(s), {} partial, {} rectangle(s), {} pixels presented, ink {}x{} px at ({},{}), "
                "bound {} px\n",
                caseName,
                phase == Fx1::kWarm ? "editable" : "multiline",
                flip,
                shown ? "hidden" : "shown",
                work.frame.presents,
                work.frame.presentsPartial,
                work.frame.presentDirtyRects,
                work.frame.presentPixels,
                ink.Width(),
                ink.Height(),
                ink.left,
                ink.top,
                bound);
            Require(! ink.Empty(), "an FX1 caret flip changes presented pixels");
            Require(work.frame.presents == 1u && work.frame.presentsPartial == 1u, "an FX1 caret flip is one partial present");
            Require(work.frame.presentPixels <= bound, "W4.9 gate: dirty-rectangle area per FX1 caret flip <= the caret's ink + 2 px");
            previous = std::move(presented);
        }
    }
    return Outcome::Passed;
}

void RunFx1Cases(bool forceWarp)
{
    for (const auto mode : {DxUi::WindowHost::PresentationMode::HwndSwapChain, DxUi::WindowHost::PresentationMode::CompositionSwapChain})
    {
        Fx1Totals totals;
        const Outcome outcome = RunOnFixtureThread([&]
        {
            const ForcedFrameVerifier verifier;
            return RunFx1Case(forceWarp, mode, totals);
        });
        if (outcome == Outcome::NoInteractiveDesktop)
        {
            SkipDxUiTest("the FX1 window case needs an interactive desktop compositor");
            return;
        }
        if (outcome == Outcome::NoHardwareAdapter)
        {
            SkipDxUiTest("the FX1 hardware case needs a hardware Direct3D adapter");
            return;
        }
        std::cout << std::format(
            "  W4.9 FX1 {} {}: {} caret flips, all partial presents; {} pixels presented against a bound of {}; {} partial presents read back, 0 "
            "differences\n",
            forceWarp ? "WARP" : "hardware",
            mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain ? "composition" : "hwnd",
            totals.flips,
            totals.presented,
            totals.allowed,
            totals.partialChecked);
        Require(totals.flips == 2u * kFlipsPerField && totals.partialChecked == totals.flips, "FX1 flips its carets on the window host");
    }
}

// ------------------------------------------------------------------------------------------------------------------
// The clip at fractional scales
// ------------------------------------------------------------------------------------------------------------------

// Antialiased shapes over the whole client area, whose colors change with a generation: every region rectangle cuts them.
class ShapesPainter final : public DxUi::Control
{
public:
    explicit ShapesPainter(const uint32_t& generation) noexcept : _generation(&generation)
    {
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const float g = static_cast<float>(*_generation % 7u) / 7.0f;
        if (auto* brush = host.GetSolidBrush(D2D1::ColorF(0.1f + 0.5f * g, 0.3f, 0.6f - 0.4f * g, 1.0f)))
            dc->FillRectangle(D2D1::RectF(0.0f, 0.0f, 400.0f, 300.0f), brush);
        for (int index = 0; index < 24; ++index)
        {
            const float x = 7.3f + static_cast<float>(index % 6) * 21.7f + g * 3.1f;
            const float y = 5.9f + static_cast<float>(index / 6) * 19.3f;
            if (auto* brush = host.GetSolidBrush(D2D1::ColorF(0.9f - 0.03f * static_cast<float>(index), 0.2f + 0.6f * g, 0.4f, 0.85f)))
                dc->FillEllipse(D2D1::Ellipse(D2D1::Point2F(x, y), 9.7f, 6.1f), brush);
        }
    }

private:
    const uint32_t* _generation;
};

Outcome RunClipCase(DxUi::WindowHost::PresentationMode mode, UINT dpi)
{
    const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the clip window is per-monitor DPI aware");
    uint32_t generation    = 0u;
    auto window            = std::make_unique<AttachedHostWindow>(mode, true);
    DxUi::WindowHost& host = window->Host();
    auto theme             = host.GetTheme();
    theme.reducedMotion    = true;
    host.SetTheme(theme);
    host.SetRoot(std::make_unique<ShapesPainter>(generation));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{kWidthPx * 2, kHeightPx * 2}),
            "the clip window shows off-screen without activation");
    // The DPI delivered as Windows would deliver it; the client size stays.
    {
        RECT outer{};
        GetWindowRect(window->Hwnd(), &outer);
        bool handled = false;
        static_cast<void>(host.HandleMessage(window->Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&outer), handled));
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{kWidthPx * 2, kHeightPx * 2}), "the clip window keeps its size");
    }
    window->PumpMessages();
    Require(host.GetDpi() == static_cast<float>(dpi), "the clip window paints at the requested DPI");
    // Rectangles at odd pixels, overlapping and apart, each through the shapes.
    constexpr std::array<RECT, 5u> kRegions{{{3, 3, 17, 29}, {41, 7, 42, 8}, {101, 33, 177, 61}, {150, 50, 211, 99}, {5, 140, 380, 141}}};
    uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
    // The scene changes everywhere at each step but only the region rectangle is repainted (on purpose, so that a pixel drawn
    // outside it would show): the presented image must be the previous one outside the rectangle and the whole frame inside it.
    // That is a missed invalidation by design, so the verifier's check of the duty to invalidate is off here.
    DxUi::Detail::SetMissedInvalidationCheckForTest(false);
    const auto restoreCheck = wil::scope_exit([]() noexcept { DxUi::Detail::SetMissedInvalidationCheckForTest(true); });
    PresentedWindowImage shown;
    Require(ReadSettledImage(window->Hwnd(), shown) == PresentedCaptureStatus::Captured, "the clip window is read");
    for (const RECT& region : kRegions)
    {
        ++generation;
        Require(AwaitFrameCreditForTest(host), "a credit for the region frame");
        const DxUi::Detail::WorkCounterScope scope;
        host.DebugRenderDirtyRectForTest(region);
        Require(scope.Delta().frame.presentsPartial == 1u && host.DebugGetLastPresentResult() == S_OK, "the region frame is one partial present");
        DxUi::WindowHostBitmapCapture reference;
        Require(DxUi::Detail::GetLastWindowFrameReferenceForTest(window->Hwnd(), reference), "the window verifier checked the region frame");
        const PresentedWindowImage whole =
            DxUi::TestSupport::ComposeOverBackdrop(reference.widthPx, reference.heightPx, reference.bgraPixels, composition, kBackdrop);
        PresentedWindowImage expected = shown;
        Require(expected.widthPx == whole.widthPx && expected.heightPx == whole.heightPx, "the presented image has the back buffer's size");
        for (LONG y = region.top; y < region.bottom; ++y)
            std::memcpy(&expected.bgraPixels[(size_t(y) * expected.widthPx + size_t(region.left)) * 4u],
                        &whole.bgraPixels[(size_t(y) * whole.widthPx + size_t(region.left)) * 4u],
                        size_t(region.right - region.left) * 4u);
        const PresentedCaptureStatus status = DxUi::TestSupport::WaitForPresentedFrame(
            window->Hwnd(), [&](const PresentedWindowImage& image) { return CountDifferences(image, expected) == 0u; }, shown, kBackdrop);
        if (status != PresentedCaptureStatus::Captured)
            std::cerr << std::format("    [W4.9] clip at {} DPI: {} differences against the previous image with the rectangle's whole frame\n",
                                     dpi,
                                     CountDifferences(shown, expected));
        Require(status == PresentedCaptureStatus::Captured,
                "W4.9: the presented image is the previous one outside the region rectangle and the whole frame inside it (0 differences)");
    }
    uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
    std::cout << std::format("    [W4.9] clip at {} DPI ({}): {} region frames verified, {} differ\n",
                             dpi,
                             composition ? "composition" : "hwnd",
                             verifiedAfter - verifiedBefore,
                             mismatchesAfter - mismatchesBefore);
    Require(verifiedAfter - verifiedBefore == kRegions.size() && mismatchesAfter == mismatchesBefore,
            "W4.9: at a fractional scale the aliased clip covers each region rectangle exactly (inside equals the whole frame, nothing outside changes)");
    return Outcome::Passed;
}
// ------------------------------------------------------------------------------------------------------------------
// A clip-dependent drawing: a Solid popup's shadow passes over content
// ------------------------------------------------------------------------------------------------------------------

// The popup surface over striped content at (40,32)-(280,232) DIP, as W2.4's evidence draws it (Embedded.Tests.PopupSurfaces.h).
class SolidPopupProbe final : public DxUi::Control
{
public:
    SolidPopupProbe() noexcept
    {
        DeclarePaintOverhang();
    }
    DxUi::PopupMaterialStyle material{};
    mutable DxUi::PopupSurfaceCache cache;
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        for (int stripe = 0; stripe < 20; ++stripe)
        {
            const float s = static_cast<float>(stripe);
            const float t = s / 20.0f;
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(0.1f + 0.8f * t, 0.9f - 0.7f * t, static_cast<float>(stripe % 3) * 0.4f, 1.0f)))
                dc->FillRectangle(D2D1::RectF(16.0f * s, 0.0f, 16.0f * s + 16.0f, 260.0f), brush);
        }
        DxUi::PaintPopupMaterialSurface(host,
                                        cache,
                                        nullptr,
                                        D2D1::RectF(40.0f, 32.0f, 280.0f, 232.0f),
                                        DxUi::kPopupRoundSmallCornerRadiusDip,
                                        material,
                                        DxUi::PopupShadowTarget::OverContent);
    }
};
// A declared control painting nothing: invalidated alone, the next frame's region is its extent.
class RegionMarker final : public DxUi::Control
{
public:
    RegionMarker() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
};

Outcome RunSolidShadowCase(DxUi::WindowHost::PresentationMode mode, UINT dpi, D2D1_RECT_F markerDip)
{
    const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the shadow window is per-monitor DPI aware");
    auto window              = std::make_unique<AttachedHostWindow>(mode, true);
    DxUi::WindowHost& host   = window->Host();
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
    theme.reducedMotion      = true;
    theme.overlayMaterial    = DxUi::OverlayMaterial::Solid;
    host.SetTheme(theme);
    auto root       = std::make_unique<DxUi::Panel>();
    auto* probe     = root->AddChild<SolidPopupProbe>();
    probe->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
    probe->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 520.0f)); // twice the popup test view: the grown region stays below half
    auto* marker = root->AddChild<RegionMarker>();
    marker->SetBounds(markerDip);
    host.SetRoot(std::move(root));
    const SIZE client{MulDiv(640, static_cast<int>(dpi), 96), MulDiv(520, static_cast<int>(dpi), 96)};
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), client), "the shadow window shows off-screen without activation");
    // The DPI delivered as Windows would deliver it, always: the window's own monitor may have another scale.
    {
        RECT outer{};
        GetWindowRect(window->Hwnd(), &outer);
        bool handled = false;
        static_cast<void>(host.HandleMessage(window->Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&outer), handled));
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), client), "the shadow window keeps its size");
    }
    // Two whole frames: the second draws from what the first kept, as a steady popup does.
    for (int frame = 0; frame < 2; ++frame)
    {
        host.Invalidate();
        Require(AwaitFrameCreditForTest(host), "a credit for the whole frame");
        static_cast<void>(UpdateWindow(window->Hwnd()));
        window->PumpMessages();
    }
    // Whatever the whole frames left to paint (a visual preparation that asks for one more frame) paints first, so the marker's
    // frame starts from an empty region.
    for (int round = 0; round < 64 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred); ++round)
    {
        Require(AwaitFrameCreditForTest(host), "a credit for a pending frame");
        static_cast<void>(UpdateWindow(window->Hwnd()));
        window->PumpMessages();
    }
    uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
    Require(AwaitFrameCreditForTest(host), "a credit for the region frame");
    static uint64_t s_fullRegions = 0u;
    DxUi::Detail::SetFullRegionObserverForTest([]() noexcept { ++s_fullRegions; });
    const auto clearObserver  = wil::scope_exit([]() noexcept { DxUi::Detail::SetFullRegionObserverForTest(nullptr); });
    const uint64_t fullBefore = s_fullRegions;
    const DxUi::Detail::WorkCounterScope scope;
    marker->Repaint(host);
    const uint64_t fullAfterRepaint = s_fullRegions;
    static_cast<void>(UpdateWindow(window->Hwnd()));
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << std::format("    [W4.9] Solid shadow: the region became the whole view {} time(s) at the invalidation, {} in the frame\n",
                             fullAfterRepaint - fullBefore,
                             s_fullRegions - fullAfterRepaint);
    uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
    const float scale     = static_cast<float>(dpi) / 96.0f;
    const uint64_t marked = static_cast<uint64_t>(std::ceil((markerDip.right - markerDip.left) * scale) + 1.0f) *
                            static_cast<uint64_t>(std::ceil((markerDip.bottom - markerDip.top) * scale) + 1.0f);
    std::cout << std::format("    [W4.9] Solid shadow, {} at {} DPI, region ({},{})-({},{}) DIP: {} partial present(s), {} pixels presented (marker about {}), "
                             "verified {}, differ {}; whole frames: region {}, clip-dependent {}, ink escape {}, reset {}, shown {}, target read {}, "
                             "unpresented {}, present failed {}\n",
                             composition ? "composition" : "hwnd",
                             dpi,
                             markerDip.left,
                             markerDip.top,
                             markerDip.right,
                             markerDip.bottom,
                             work.frame.presentsPartial,
                             work.frame.presentPixels,
                             marked,
                             verifiedAfter - verifiedBefore,
                             mismatchesAfter - mismatchesBefore,
                             work.frame.wholeFramesRegion,
                             work.frame.wholeFramesClipDependent,
                             work.frame.wholeFramesInkEscape,
                             work.frame.wholeFramesBufferReset,
                             work.frame.wholeFramesShown,
                             work.frame.wholeFramesTargetRead,
                             work.frame.wholeFramesUnpresented,
                             work.frame.wholeFramesPresentFailed);
    Require(work.frame.presentsPartial == 1u, "the marker's frame is a region frame");
    Require(work.frame.presentPixels > marked, "the region rectangle met the shadow and grew to it");
    Require(verifiedAfter == verifiedBefore + 1u && mismatchesAfter == mismatchesBefore,
            "the region frame over a Solid popup's shadow equals the whole frame (window frame verifier)");
    static_cast<void>(RequirePresentedEqualsReference(window->Hwnd(), composition, "Solid shadow"));
    return Outcome::Passed;
}
// ------------------------------------------------------------------------------------------------------------------
// A disclosure chevron mid-rotation (W4.10's reach, found by the window verifier)
// ------------------------------------------------------------------------------------------------------------------

// The chevron of the unseen-motion Button at the failing frame (Rendering suite, TestNativeIncrementalParityUnseenMotion): bounds
// (20,232)-(200,264) DIP, rotated 82.5361023 degrees. It declares no reach beyond its bounds, so a region frame that misses them
// culls it. Drawn as before the fix (the glyph clipped to the whole box under the rotation), 5 of 38 region frames of this test
// differed from the whole frame; the comparison of that draw is kept in NewControls (TestDisclosureChevronDrawsNothingOutsideItsReach).
class FrozenChevron final : public DxUi::Control
{
public:
    FrozenChevron() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        constexpr float kProgress = 82.5361023f / 90.0f;
        const D2D1_RECT_F rect    = GetBounds();
        const D2D1_COLOR_F color  = D2D1::ColorF(0x1A1A1Au);
        DrawDisclosureChevron(host, rect, kProgress, color, DxUi::ChevronDirection::Right);
    }
};

// The unseen-motion scene's geometry at 96 DPI on WARP: a ThroughputGraph above the frozen chevron. Each step the graph's samples
// change, so its region frame culls the chevron, and the window verifier compares that frame with the whole frame, in which the
// chevron paints. Returns the verified region frames and the mismatches among them.
Outcome RunDisclosureChevronCase(uint64_t& verified, uint64_t& mismatches)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the chevron window is per-monitor DPI aware");
    auto window              = std::make_unique<AttachedHostWindow>(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
    DxUi::WindowHost& host   = window->Host();
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = false;
    host.SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* graph = root->AddChild<DxUi::ThroughputGraph>();
    graph->SetBounds(D2D1::RectF(20, 120, 290, 220));
    auto* chevron = root->AddChild<FrozenChevron>();
    chevron->SetBounds(D2D1::RectF(20, 232, 200, 264));
    host.SetRoot(std::move(root));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{320, 300}), "the chevron window shows off-screen without activation");
    {
        RECT outer{};
        GetWindowRect(window->Hwnd(), &outer);
        bool handled = false;
        static_cast<void>(host.HandleMessage(window->Hwnd(), WM_DPICHANGED, MAKEWPARAM(96, 96), reinterpret_cast<LPARAM>(&outer), handled));
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{320, 300}), "the chevron window keeps its size");
    }
    Require(host.GetDpi() == 96u, "the chevron window is at 96 DPI, as the failing frame was");
    const auto frame = [&]()
    {
        for (int round = 0; round < 8 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred); ++round)
        {
            Require(AwaitFrameCreditForTest(host), "a credit for the frame");
            static_cast<void>(UpdateWindow(window->Hwnd()));
            window->PumpMessages();
        }
    };
    window->PumpMessages();
    frame();
    uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
    uint64_t partialFrames = 0u;
    for (uint64_t step = 0u; step < 24u; ++step)
    {
        // Two samples, as the failing frame's graph held: a fill below a line from the first to the second.
        const std::array<DxUi::ThroughputGraphSample, 2u> samples{DxUi::ThroughputGraphSample{.value = 1.0},
                                                                  DxUi::ThroughputGraphSample{.value = 8.0 + static_cast<double>(step % 6u)}};
        graph->SetSamples(samples);
        const DxUi::Detail::WorkCounterScope scope;
        frame();
        partialFrames += scope.Delta().frame.presentsPartial;
    }
    uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
    DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
    verified   = verifiedAfter - verifiedBefore;
    mismatches = mismatchesAfter - mismatchesBefore;
    std::cout << std::format(
        "    [W4.9] chevron at 82.5361023 degrees: {} partial presents, {} region frames verified, {} differ\n", partialFrames, verified, mismatches);
    Require(partialFrames > 0u && verified > 0u, "the graph's steps paint region frames");
    return Outcome::Passed;
}
// ------------------------------------------------------------------------------------------------------------------
// A menu popup's row highlight reaches its presented image (composition swap chain, no Menu suite)
// ------------------------------------------------------------------------------------------------------------------

// The gallery's split-button menu, opened with ContextMenu::Show from a non-activated owner. The checks run on the menu's own
// thread, from the modal loop's peek hook: the presented-image capture must answer the popup's WM_PAINT itself, so it runs on
// the thread that owns the popup. A request is made in three phases so that the popup paints between them: phase 1 renders the
// whole frame into the back buffer (DebugCaptureContextMenuPopupBitmap, which presents nothing), which shows that the state
// changed the popup's frame; phase 2 lets the popup paint (UpdateWindow) its frame as it presents it (a region frame where W4.9
// allows) and reads the presented image until it is steady; phase 3 makes the popup present the same state as one whole frame
// (paint regions off, the whole window invalidated) and reads it the same way.
// W5.12: the popup window takes DWM's transient backdrop, which the presented image holds under the popup's translucent surface
// and which no offscreen frame of the library holds. So the presented image after the frame W4.9 presents is compared with the
// presented image of the same state presented whole, both read the same way: PRESENTED against PRESENTED.
struct PopupPresentedCheck
{
    HWND popup = nullptr;
    std::atomic<int> phase{0};
    wil::unique_event done{wil::EventOptions::ManualReset};
    PresentedWindowImage expected;     // the whole frame, offscreen (phase 1)
    PresentedWindowImage presented;    // the presented image after the frame the popup presented itself (phase 2)
    PresentedWindowImage presentedAll; // the presented image of the same state presented whole (phase 3)
    PresentedCaptureStatus status = PresentedCaptureStatus::Captured;
    size_t differences            = SIZE_MAX;
    uint64_t presents = 0u, presentsPartial = 0u, renders = 0u;
    uint64_t wholePresents                      = 0u; // the presents of phase 3's whole frame (review N9: at least one before its image is read)
    const DxUi::Detail::WorkCounterScope* scope = nullptr;
};

// Reads the popup's presented image until two reads in a row are equal (one compositor frame each): the frame it presented has
// been taken by the compositor.
[[nodiscard]] PresentedCaptureStatus ReadSteadyPresentedImage(HWND popupHwnd, PresentedWindowImage& out)
{
    PresentedWindowImage last;
    const PresentedCaptureStatus first = DxUi::TestSupport::CapturePresentedClient(popupHwnd, last);
    if (first != PresentedCaptureStatus::Captured)
        return first;
    return DxUi::TestSupport::WaitForPresentedFrame(popupHwnd,
                                                    [&](const PresentedWindowImage& shown)
    {
        const bool steady = CountDifferences(shown, last) == 0u;
        if (! steady)
            last = shown;
        return steady;
    },
                                                    out);
}

void PopupPresentedCheckHook(void* context, HWND popupHwnd, UINT) noexcept
{
    auto& check = *static_cast<PopupPresentedCheck*>(context);
    if (popupHwnd != check.popup)
        return;
    const int phase = check.phase.exchange(0);
    if (phase == 1)
    {
        DxUi::WindowHostBitmapCapture whole;
        check.expected = {};
        if (DxUi::DebugCaptureContextMenuPopupBitmap(popupHwnd, whole))
            check.expected = DxUi::TestSupport::ComposeOverBackdrop(whole.widthPx, whole.heightPx, whole.bgraPixels, true, RGB(0, 0, 0));
        check.done.SetEvent();
    }
    else if (phase == 2)
    {
        static_cast<void>(UpdateWindow(popupHwnd));
        check.status = ReadSteadyPresentedImage(popupHwnd, check.presented);
        if (check.scope)
        {
            const auto delta      = check.scope->Delta();
            check.presents        = delta.frame.presents;
            check.presentsPartial = delta.frame.presentsPartial;
            check.renders         = delta.frame.renders;
        }
        check.done.SetEvent();
    }
    else if (phase == 3)
    {
        // The same state, presented as one whole frame. Review N9: the whole frame must have been presented (the presents counter
        // advanced) and the image read must be steady after it, so the comparison never takes the image phase 2 left on screen.
        const bool regions          = DxUi::Detail::PaintRegionsEnabled();
        const uint64_t presentsWere = DxUi::Detail::Work().frame.presents;
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        static_cast<void>(InvalidateRect(popupHwnd, nullptr, FALSE));
        static_cast<void>(UpdateWindow(popupHwnd));
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        check.wholePresents = DxUi::Detail::Work().frame.presents - presentsWere;
        PresentedWindowImage image;
        check.status       = check.status != PresentedCaptureStatus::Captured ? check.status : ReadSteadyPresentedImage(popupHwnd, image);
        check.presentedAll = image;
        check.differences  = CountDifferences(image, check.presented);
        check.done.SetEvent();
    }
}

// The foreground window and its owner at one point of the popup case, read at that moment.
struct ForegroundSample
{
    const char* label = "";
    HWND window       = nullptr;
    DWORD processId   = 0u;
};

void SampleForeground(std::vector<ForegroundSample>& samples, const char* label)
{
    ForegroundSample sample{.label = label, .window = GetForegroundWindow()};
    if (sample.window)
        static_cast<void>(GetWindowThreadProcessId(sample.window, &sample.processId));
    samples.push_back(sample);
}

Outcome RunPopupRowHighlightCase(bool forceWarp, std::vector<ForegroundSample>& foreground)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the popup test is per-monitor DPI aware");
    // The popup is a real window on the desktop, so the real pointer could hover a row. The test opens it in the quarter of the
    // primary work area away from the pointer and drives the highlight with posted keyboard messages only; it
    // must not depend on where the pointer is. The pointer's position is printed at the start and the end.
    POINT pointerAtStart{};
    static_cast<void>(GetCursorPos(&pointerAtStart));
    RECT work{};
    static_cast<void>(SystemParametersInfoW(SPI_GETWORKAREA, 0u, &work, 0u));
    const POINT showAt{pointerAtStart.x < (work.left + work.right) / 2 ? work.right - 420 : work.left + 40,
                       pointerAtStart.y < (work.top + work.bottom) / 2 ? work.bottom - 300 : work.top + 40};

    AttachedHostWindow owner(DxUi::WindowHost::PresentationMode::HwndSwapChain, forceWarp);
    ShowWindow(owner.Hwnd(), SW_SHOWNOACTIVATE);
    owner.PumpMessages();
    DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion      = true;
    const std::vector<DxUi::MenuFlyoutItem> items{
        DxUi::MenuFlyoutItem{.text = L"Run normally", .acceleratorText = L"Ctrl+R", .iconGlyph = L"\xE768", .commandId = 4201},
        DxUi::MenuFlyoutItem{.text = L"Run as administrator", .iconGlyph = L"\xE83D", .commandId = 4202},
        DxUi::MenuFlyoutItem{.kind = DxUi::MenuItemKind::Toggle, .text = L"Remember choice", .checked = true, .commandId = 4203},
    };

    PopupPresentedCheck check;
    const DxUi::Detail::WorkCounterScope scope;
    check.scope = &scope;
    DxUi::DebugSetContextMenuModalLoopPeekHookForTest(&PopupPresentedCheckHook, &check);
    const auto clearHook = wil::scope_exit([]() noexcept { DxUi::DebugSetContextMenuModalLoopPeekHookForTest(nullptr, nullptr); });

    std::string failure;
    std::vector<std::string> lines;
    std::thread driver([&]
    {
        const HWND popup   = WaitForOwnedContextMenuPopupWindow(owner.Hwnd());
        const auto dismiss = wil::scope_exit([&]() noexcept
        {
            if (popup)
                PostMessageW(popup, WM_KEYDOWN, VK_ESCAPE, 0);
        });
        if (! popup)
        {
            failure = "the menu popup appears";
            return;
        }
        const auto waitState = [&](const auto& predicate, DxUi::ContextMenuPopupDebugState& state)
        {
            for (int attempt = 0; attempt < 500; ++attempt)
            {
                if (DxUi::DebugGetContextMenuPopupState(popup, state) && predicate(state))
                    return true;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return false;
        };
        DxUi::ContextMenuPopupDebugState state{};
        if (! waitState([](const DxUi::ContextMenuPopupDebugState& s) { return s.visibleWidthDip > 0.0f && s.visibleHeightDip > 0.0f; }, state))
        {
            failure = "the menu popup shows";
            return;
        }
        // W5.12: the popup window is its surface's tight bounds. A pixel of window around the surface shows DWM's backdrop bare.
        // Both rectangles are the popup's own, in physical pixels: this thread is not per-monitor DPI aware, so it does not ask the
        // system for the window's rectangle.
        if (EqualRect(&state.windowRectPx, &state.surfaceRectPx) == FALSE)
        {
            failure = std::format("W5.12: the menu popup window is its surface's tight bounds (window {},{} to {},{}, surface {},{} to {},{}, {} dpi)",
                                  state.windowRectPx.left,
                                  state.windowRectPx.top,
                                  state.windowRectPx.right,
                                  state.windowRectPx.bottom,
                                  state.surfaceRectPx.left,
                                  state.surfaceRectPx.top,
                                  state.surfaceRectPx.right,
                                  state.surfaceRectPx.bottom,
                                  state.dpi);
            return;
        }
        check.popup         = popup;
        const auto runPhase = [&](int phase)
        {
            check.done.ResetEvent();
            check.phase.store(phase);
            DxUi::ContextMenuPopupDebugState ignored{};
            for (int attempt = 0; attempt < 200 && ! check.done.is_signaled(); ++attempt)
            {
                static_cast<void>(DxUi::DebugGetContextMenuPopupState(popup, ignored)); // the modal loop turns and runs the hook
                static_cast<void>(check.done.wait(50u));
            }
            return check.done.is_signaled();
        };
        PresentedWindowImage previousExpected, previousPresented;
        const auto checkState = [&](const char* what)
        {
            DxUi::ContextMenuPopupDebugState now{};
            static_cast<void>(DxUi::DebugGetContextMenuPopupState(popup, now));
            if (! runPhase(1) || check.expected.bgraPixels.empty() || ! runPhase(2) || ! runPhase(3))
            {
                failure = std::string("the popup check runs: ") + what;
                return false;
            }
            const size_t changedFromPrevious = previousExpected.bgraPixels.empty() ? SIZE_MAX : CountDifferences(previousExpected, check.expected);
            lines.push_back(std::format(
                "{}: hovered {} keyboard {}; presented image {} ({} differences from the same state presented whole); whole "
                "frame differs from the previous state's at {} pixels; since the open {} renders, {} presents, {} partial; {} present(s) of the whole frame",
                what,
                now.hoveredIndex ? static_cast<int>(*now.hoveredIndex) : -1,
                now.keyboardIndex ? static_cast<int>(*now.keyboardIndex) : -1,
                DxUi::TestSupport::DescribePresentedCaptureStatus(check.status),
                check.differences,
                changedFromPrevious == SIZE_MAX ? std::string("(first)") : std::to_string(changedFromPrevious),
                check.renders,
                check.presents,
                check.presentsPartial,
                check.wholePresents));
            if (check.status != PresentedCaptureStatus::Captured || check.wholePresents == 0u || check.differences != 0u)
            {
                failure = std::string("the presented popup equals the same state presented whole: ") + what;
                return false;
            }
            if (changedFromPrevious == 0u)
            {
                failure = std::string("the highlight changed the popup's whole frame: ") + what;
                return false;
            }
            // The change reached the presented image too (the popup did not keep presenting the previous state).
            if (! previousPresented.bgraPixels.empty() && CountDifferences(previousPresented, check.presented) == 0u)
            {
                failure = std::string("the highlight reached the presented image: ") + what;
                return false;
            }
            previousExpected  = check.expected;
            previousPresented = check.presented;
            return true;
        };
        if (! checkState("opened"))
            return;
        SampleForeground(foreground, "after the open");
        // The highlight is moved with the keyboard (a posted VK_DOWN, as the gallery's submenu capture does). A posted or sent
        // WM_MOUSEMOVE with the row's client coordinates did not set the popup's hovered row here, so the pointer-hover path
        // stays covered only by the Menu suites.
        for (const size_t row : {size_t{0u}, size_t{1u}, size_t{2u}})
        {
            PostMessageW(popup, WM_KEYDOWN, VK_DOWN, 0);
            if (! waitState([row](const DxUi::ContextMenuPopupDebugState& s) { return s.keyboardIndex == row; }, state) ||
                ! checkState(std::format("keyboard on row {}", row).c_str()))
            {
                if (failure.empty())
                    failure = std::format("the keyboard highlights row {} (keyboard {}, hovered {})",
                                          row,
                                          state.keyboardIndex ? static_cast<int>(*state.keyboardIndex) : -1,
                                          state.hoveredIndex ? static_cast<int>(*state.hoveredIndex) : -1);
                return;
            }
            constexpr std::array<const char*, 3u> kAfterRow{
                "after the highlight on row 0 was presented", "after the highlight on row 1 was presented", "after the highlight on row 2 was presented"};
            SampleForeground(foreground, kAfterRow[row]);
        }
    });

    const std::optional<int> result = DxUi::ContextMenu::Show(owner.Hwnd(), showAt, items, theme);
    driver.join();
    SampleForeground(foreground, "after the close");
    POINT pointerAtEnd{};
    static_cast<void>(GetCursorPos(&pointerAtEnd));
    std::cout << std::format("    [W4.9] menu popup on {} (owner's device; popups share the thread's device), shown at ({},{}); pointer at ({},{}) at the "
                             "start and ({},{}) at the end\n",
                             forceWarp ? "WARP" : "the default adapter",
                             showAt.x,
                             showAt.y,
                             pointerAtStart.x,
                             pointerAtStart.y,
                             pointerAtEnd.x,
                             pointerAtEnd.y);
    for (const std::string& line : lines)
        std::cout << "    [W4.9] popup " << line << '\n';
    Require(failure.empty(), failure.c_str());
    Require(! result.has_value(), "the menu closes without a command");
    return Outcome::Passed;
}

// ------------------------------------------------------------------------------------------------------------------
// A chain released while unseen (W9.2) comes back with one whole frame, then region frames again
// ------------------------------------------------------------------------------------------------------------------

// A small declared control whose change invalidates only its own extent: its frame is a region frame.
class PokedMarker final : public DxUi::Control
{
public:
    PokedMarker() noexcept
    {
        DeclarePaintOverhang();
    }
    void Poke(DxUi::ControlHost& host)
    {
        _on = ! _on;
        Invalidate(host);
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const D2D1_ANTIALIAS_MODE previous = dc->GetAntialiasMode();
        dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
        if (auto* brush = host.GetSolidBrush(ToColor(_on ? 0xC01010u : 0x10C010u)))
            dc->FillRectangle(GetBounds(), brush);
        dc->SetAntialiasMode(previous);
    }

private:
    bool _on = false;
};

Outcome RunUnseenReleaseCase(DxUi::WindowHost::PresentationMode mode, bool unseenByMinimize)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
        return Outcome::NoInteractiveDesktop;
    const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
    Require(awareness.Applied(), "the unseen-release window is per-monitor DPI aware");
    auto window            = std::make_unique<AttachedHostWindow>(mode, true);
    DxUi::WindowHost& host = window->Host();
    auto theme             = host.GetTheme();
    theme.reducedMotion    = true;
    host.SetTheme(theme);
    auto root    = std::make_unique<DxUi::Panel>();
    auto* marker = root->AddChild<PokedMarker>();
    marker->SetBounds(D2D1::RectF(20.0f, 20.0f, 60.0f, 50.0f));
    host.SetRoot(std::move(root));
    Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window->Hwnd(), SIZE{kWidthPx, kHeightPx}), "the window shows off-screen without activation");
    const auto frame = [&]()
    {
        for (int round = 0; round < 8 && (GetUpdateRect(window->Hwnd(), nullptr, FALSE) != FALSE || host.DebugGetFramePacerStateForTest().deferred); ++round)
        {
            Require(AwaitFrameCreditForTest(host), "a credit for the frame");
            static_cast<void>(UpdateWindow(window->Hwnd()));
            window->PumpMessages();
        }
    };
    window->PumpMessages();
    frame();
    const auto pokeFrame = [&](const char* what)
    {
        const DxUi::Detail::WorkCounterScope scope;
        marker->Poke(host);
        frame();
        const auto work = scope.Delta();
        Require(work.frame.presentsPartial == 1u && work.frame.presents == 1u, what);
    };
    pokeFrame("before the release, a change of the marker is one region frame");
    const char* const modeName = mode == DxUi::WindowHost::PresentationMode::HwndSwapChain ? "hwnd" : "composition";
    const char* const how      = unseenByMinimize ? "minimize and restore" : "hide and show";
    DxUi::Detail::WorkCounters back{};
    {
        const DxUi::Detail::WorkCounterScope scope;
        ShowWindow(window->Hwnd(), unseenByMinimize ? SW_SHOWMINNOACTIVE : SW_HIDE);
        window->PumpMessages();
        ShowWindow(window->Hwnd(), SW_SHOWNOACTIVATE);
        window->PumpMessages();
        frame();
        back = scope.Delta();
    }
    const uint64_t whole = back.frame.wholeFramesBufferReset + back.frame.wholeFramesShown + back.frame.wholeFramesRegion + back.frame.wholeFramesUnpresented +
                           back.frame.wholeFramesPresentFailed + back.frame.wholeFramesDpi + back.frame.wholeFramesTextRendering;
    std::cout << std::format("    [W4.9] {} {}: chains released {}, created {}; presents {} (partial {}); whole frames: reset {}, shown {}, region {}, "
                             "unpresented {}, present failed {}\n",
                             modeName,
                             how,
                             back.memory.swapChainsReleasedUnseen,
                             back.frame.swapChains,
                             back.frame.presents,
                             back.frame.presentsPartial,
                             back.frame.wholeFramesBufferReset,
                             back.frame.wholeFramesShown,
                             back.frame.wholeFramesRegion,
                             back.frame.wholeFramesUnpresented,
                             back.frame.wholeFramesPresentFailed);
    Require(back.memory.swapChainsReleasedUnseen == 1u && back.frame.swapChains == 1u, "the unseen window's chain is released and made again (W9.2)");
    Require(back.frame.presentsPartial == 0u && back.frame.presents == 1u && whole == 1u,
            "the first frame on the new chain is whole, one frame, counted under one reason");
    // The show asks for the whole frame first (RequireWholeFrame(kShown)); the new chain's buffer reset asks for the same frame, and a
    // frame is counted under its first reason (WindowHost.cpp, WholeFrame).
    Require(back.frame.wholeFramesShown == 1u && back.frame.wholeFramesBufferReset == 0u, "the whole frame is counted under the show, its first reason");
    pokeFrame("after the new chain's whole frame, a change of the marker is one region frame again");
    return Outcome::Passed;
}

class NativeClipCutFallbackControl final : public DxUi::Control
{
public:
    NativeClipCutFallbackControl() noexcept
    {
        DeclarePaintOverhang();
    }

    void Paint(DxUi::ControlHost& host) const override
    {
        auto* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const auto bounds = GetBounds();
        if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(_expanded ? 0x2088CCu : 0x446688u)))
        {
            dc->FillRectangle(bounds, brush);
            if (_expanded)
            {
                const D2D1_RECT_F overflow = D2D1::RectF(bounds.left, bounds.top, bounds.right + 48.0f, bounds.bottom + 24.0f);
                D2D1_MATRIX_3X2_F transform{};
                dc->GetTransform(&transform);
                DxUi::PaintExtentAccess::NoteClipDependentDraw(host, transform, overflow);
                dc->FillRectangle(overflow, brush);
            }
        }
    }

    void SetExpanded(DxUi::ControlHost& host, bool expanded) noexcept
    {
        if (_expanded != expanded)
        {
            _expanded = expanded;
            Invalidate(host);
        }
    }

private:
    bool _expanded = false;
};

class NativeCountedColorPatch final : public DxUi::Control
{
public:
    explicit NativeCountedColorPatch(D2D1_COLOR_F first, D2D1_COLOR_F second) noexcept : _first(first), _second(second)
    {
        DeclarePaintOverhang();
    }

    void Paint(DxUi::ControlHost& host) const override
    {
        ++paintCalls;
        auto* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        if (auto* const brush = host.GetSolidBrush(_toggled ? _second : _first))
            dc->FillRectangle(GetBounds(), brush);
    }

    void Toggle(DxUi::ControlHost& host) noexcept
    {
        _toggled = ! _toggled;
        Invalidate(host);
    }

    mutable size_t paintCalls = 0u;

private:
    D2D1_COLOR_F _first{};
    D2D1_COLOR_F _second{};
    bool _toggled = false;
};

class RedrawBlockParentWindow final
{
public:
    RedrawBlockParentWindow()
    {
        const ATOM atom = EnsureClass();
        Require(atom != 0, "parent redraw window class registered");
        const DWORD exStyle = DxUiTestWindowsCanActivateFlag() ? 0u : WS_EX_NOACTIVATE;
        _hwnd.reset(CreateWindowExW(
            exStyle, kClassName, L"DxUiRedrawParent", WS_OVERLAPPED, -32000, -32000, 320, 200, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr));
        Require(static_cast<bool>(_hwnd), "parent redraw window created");
        ShowWindow(_hwnd.get(), SW_SHOWNOACTIVATE);
    }

    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _hwnd.get();
    }

private:
    static constexpr PCWSTR kClassName = L"DxUiTests.RedrawBlockParent";

    static ATOM EnsureClass() noexcept
    {
        static const ATOM atom = []() noexcept
        {
            WNDCLASSW wc{};
            wc.lpfnWndProc   = &DefWindowProcW;
            wc.hInstance     = GetModuleHandleW(nullptr);
            wc.lpszClassName = kClassName;
            return RegisterClassW(&wc);
        }();
        return atom;
    }

    wil::unique_hwnd _hwnd;
};

class RedrawBlockChildHost final
{
public:
    explicit RedrawBlockChildHost(HWND parentHwnd)
    {
        const ATOM atom = EnsureClass();
        Require(atom != 0, "child redraw host class registered");
        _hwnd.reset(
            CreateWindowExW(0u, kClassName, L"DxUiRedrawChild", WS_CHILD | WS_VISIBLE, 0, 0, 280, 160, parentHwnd, nullptr, GetModuleHandleW(nullptr), this));
        Require(static_cast<bool>(_hwnd), "child redraw host created");
        Require(_host.Attach(_hwnd.get(),
                             DxUi::WindowHost::AttachOptions{
                                 .presentationMode = DxUi::WindowHost::PresentationMode::HwndSwapChain,
                                 .forceWarp        = true,
                             }),
                "child redraw WindowHost attached");
    }

    ~RedrawBlockChildHost()
    {
        _host.Detach();
        _hwnd.reset();
    }

    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _host;
    }

    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _hwnd.get();
    }

    void PumpMessages() const
    {
        MSG msg{};
        for (size_t count = 0u; count < 2048u && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) != FALSE; ++count)
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

private:
    static constexpr PCWSTR kClassName = L"DxUiTests.RedrawBlockChild";

    static ATOM EnsureClass() noexcept
    {
        static const ATOM atom = []() noexcept
        {
            WNDCLASSW wc{};
            wc.lpfnWndProc   = &RedrawBlockChildHost::WndProc;
            wc.hInstance     = GetModuleHandleW(nullptr);
            wc.lpszClassName = kClassName;
            return RegisterClassW(&wc);
        }();
        return atom;
    }

    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept
    {
        if (msg == WM_NCCREATE)
        {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto* self = reinterpret_cast<RedrawBlockChildHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self)
        {
            bool handled      = false;
            const LRESULT res = self->_host.HandleMessage(hwnd, msg, wp, lp, handled);
            if (msg == WM_NCDESTROY)
            {
                self->_host.Detach();
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            if (handled)
                return res;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    DxUi::WindowHost _host;
    wil::unique_hwnd _hwnd;
};

} // namespace
#pragma warning(pop)

void TestPartialPresentDisclosureChevronStaysInItsReach()
{
    uint64_t verified = 0u, mismatches = 0u;
    const Outcome outcome = RunOnFixtureThread([&]
    {
        // Mismatches are counted, not fatal, so the test reports them itself.
        const bool previous = DxUi::Detail::GetPaintRegionVerificationForTest();
        DxUi::Detail::SetPaintRegionMismatchObserverForTest(&FrameVerifier::OnMismatchReport);
        DxUi::Detail::SetPaintRegionVerificationForTest(true);
        const auto restore = wil::scope_exit([previous]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previous); });
        return RunDisclosureChevronCase(verified, mismatches);
    });
    if (outcome == Outcome::NoInteractiveDesktop)
    {
        SkipDxUiTest("the chevron case needs an interactive desktop");
        return;
    }
    Require(mismatches == 0u, "a region frame beside a culled turning disclosure chevron equals the whole frame (the chevron stays in its reach)");
}

void TestPartialPresentSolidShadowRegionEqualsWholeFrame()
{
    for (const auto mode : {DxUi::WindowHost::PresentationMode::HwndSwapChain, DxUi::WindowHost::PresentationMode::CompositionSwapChain})
        for (const UINT dpi : {96u, 144u})
            for (const D2D1_RECT_F marker : {D2D1::RectF(260.0f, 210.0f, 300.0f, 250.0f), D2D1::RectF(230.0f, 20.0f, 270.0f, 60.0f)})
            {
                const Outcome outcome = RunOnFixtureThread([&]
                {
                    const ForcedFrameVerifier verifier;
                    return RunSolidShadowCase(mode, dpi, marker);
                });
                if (outcome == Outcome::NoInteractiveDesktop)
                {
                    SkipDxUiTest("the shadow case needs an interactive desktop compositor");
                    return;
                }
            }
}

void TestPartialPresentFx1CaretFlipOnWarp()
{
    RunFx1Cases(true);
}

void TestPartialPresentFx1CaretFlipOnHardware()
{
    RunFx1Cases(false);
}

void TestPartialPresentClipIsExactAtFractionalScales()
{
    for (const auto mode : {DxUi::WindowHost::PresentationMode::HwndSwapChain, DxUi::WindowHost::PresentationMode::CompositionSwapChain})
        for (const UINT dpi : {120u, 144u, 168u})
        {
            const Outcome outcome = RunOnFixtureThread([&]
            {
                const ForcedFrameVerifier verifier;
                return RunClipCase(mode, dpi);
            });
            if (outcome == Outcome::NoInteractiveDesktop)
            {
                SkipDxUiTest("the clip case needs an interactive desktop compositor");
                return;
            }
        }
}

void TestPartialPresentBufferHistoryOnWarp()
{
    RunBufferHistoryCases(true);
}

void TestPartialPresentBufferHistoryOnHardware()
{
    RunBufferHistoryCases(false);
}

void TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage()
{
    for (const bool forceWarp : {true, false})
    {
        // ContextMenu::Show asks to activate and focus its popup; the fixture's blocker refuses every such request and outlives the
        // popup on every path (the case closes the menu before it returns or throws). The requests are counted and checked below.
        Outcome outcome = Outcome::Passed;
        std::exception_ptr failure;
        std::jthread fixture([&]
        {
            try
            {
                const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
                DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
                Require(blocker.Start(), "the popup fixture cannot activate or focus desktop windows");
                std::vector<ForegroundSample> samples;
                SampleForeground(samples, "before the case");
                {
                    const ForcedFrameVerifier verifier;
                    outcome = RunPopupRowHighlightCase(forceWarp, samples);
                }
                std::cout << std::format("    [W4.9] popup fixture: {} activation and {} focus requests refused by the blocker (it grants none)\n",
                                         blocker.BlockedActivationCount(),
                                         blocker.BlockedFocusCount());
                // Measured on 29 November 2026 (WARP and an RTX 5080, 3 runs each): the menu asks twice to activate and once to
                // focus, and the blocker refuses all three. Any other count is a change in what the menu asks of the desktop.
                Require(blocker.BlockedActivationCount() == 2u && blocker.BlockedFocusCount() == 1u,
                        "the menu asks exactly twice to activate and once to focus, and the blocker refuses each request");
                // The rule: a window of this process in front at any sample after the case started fails; a foreground change to
                // another process's window is printed, not failed (a person at the desk can switch windows, or click a test window
                // before the case, which is why the first sample is only printed).
                bool allEqual = true, oursInFront = false;
                for (size_t index = 0u; index < samples.size(); ++index)
                {
                    allEqual    = allEqual && samples[index].window == samples.front().window;
                    oursInFront = oursInFront || (index > 0u && samples[index].processId == GetCurrentProcessId());
                }
                if (! allEqual || oursInFront)
                    for (const ForegroundSample& sample : samples)
                        std::cout << std::format("    [W4.9] popup fixture: foreground {}: window {:#x} of process {}{}\n",
                                                 sample.label,
                                                 reinterpret_cast<uintptr_t>(sample.window),
                                                 sample.processId,
                                                 sample.processId == GetCurrentProcessId() ? " (this process)" : "");
                Require(! oursInFront, "no window of this process is in front while the popup is up or after it closes");
            }
            catch (const std::exception&)
            {
                failure = std::current_exception(); // Test-only cross-thread result.
            }
        });
        fixture.join();
        if (failure)
            std::rethrow_exception(failure);
        if (outcome == Outcome::NoInteractiveDesktop)
        {
            SkipDxUiTest("the popup case needs an interactive desktop compositor");
            return;
        }
    }
}

void TestPartialPresentWholeFrameAfterAnUnseenRelease()
{
    for (const auto mode : {DxUi::WindowHost::PresentationMode::HwndSwapChain, DxUi::WindowHost::PresentationMode::CompositionSwapChain})
        for (const bool minimize : {true, false})
        {
            const Outcome outcome = RunOnFixtureThread([&] { return RunUnseenReleaseCase(mode, minimize); });
            if (outcome == Outcome::NoInteractiveDesktop)
            {
                SkipDxUiTest("the unseen-release case needs an interactive desktop compositor");
                return;
            }
        }
}

void TestPartialPresentDisjointDirtyRectFallbackSkipsSecondRect()
{
    using namespace DxUi;
    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto root      = std::make_unique<Panel>();
    auto* escaping = root->AddChild<Label>(L"Fits");
    escaping->SetMultiline(true);
    escaping->SetBounds(D2D1::RectF(16.0f, 16.0f, 76.0f, 40.0f));
    auto* clipCut = root->AddChild<NativeClipCutFallbackControl>();
    clipCut->SetBounds(D2D1::RectF(16.0f, 56.0f, 76.0f, 86.0f));
    auto* tail = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0xD04020u), D2D1::ColorF(0x30A040u));
    tail->SetBounds(D2D1::RectF(200.0f, 120.0f, 300.0f, 170.0f));
    window.Host().SetRoot(std::move(root));

    const auto presentNow = [&]
    {
        Require(AwaitFrameCreditForTest(window.Host()), "acquire frame credit");
        Require(UpdateWindow(window.Hwnd()) != FALSE, "UpdateWindow presents");
        window.PumpMessages();
    };
    presentNow();

    const uint64_t fullWindowPx        = static_cast<uint64_t>(window.Host().DebugGetWidthPx()) * static_cast<uint64_t>(window.Host().DebugGetHeightPx());
    const auto verifyMatchesCleanWhole = [&](const char* what)
    {
        WindowHostBitmapCapture actual{};
        Require(window.Host().DebugCaptureBitmap(actual), "capture rendered fallback frame");
        window.Host().Invalidate();
        WindowHostBitmapCapture expected{};
        Require(window.Host().DebugCaptureBitmap(expected), "capture clean whole reference frame");
        Require(actual.widthPx == expected.widthPx && actual.heightPx == expected.heightPx && actual.bgraPixels == expected.bgraPixels, what);
    };

    // Subcase A: rect 0 triggers _paintInkEscapedNew -> stops before disjoint rect 1 (tail) and falls back to whole frame.
    tail->paintCalls = 0u;
    {
        const Detail::WorkCounterScope scope;
        escaping->SetText(L"A caption far wider than its narrow box, escaping it");
        tail->Toggle(window.Host());
        presentNow();
        const auto work = scope.Delta().frame;
        Require(work.inkEscapes == 1u && work.wholeFramesInkEscape == 1u && work.presentsPartial == 0u && work.renders == 1u && work.presents == 1u,
                "native disjoint ink-escape falls back to whole frame immediately after rect 0");
        Require(tail->paintCalls == 1u, "disjoint rect 1 is skipped before whole fallback");
        Require(work.pixelsPainted > fullWindowPx && work.pixelsPainted < fullWindowPx * 2u,
                "pixelsPainted includes rect 0 before fallback plus whole fallback frame");
    }
    verifyMatchesCleanWhole("native disjoint ink-escape fallback matches clean whole frame");

    // Reset escaping text and settle one clean frame.
    escaping->SetText(L"Fits");
    presentNow();

    // Subcase B: rect 0 triggers _paintClipDependentCut -> stops before disjoint rect 1 (tail) and falls back to whole frame.
    tail->paintCalls = 0u;
    {
        const Detail::WorkCounterScope scope;
        clipCut->SetExpanded(window.Host(), true);
        tail->Toggle(window.Host());
        presentNow();
        const auto work = scope.Delta().frame;
        Require(work.wholeFramesClipDependent == 1u && work.presentsPartial == 0u && work.renders == 1u && work.presents == 1u,
                "native disjoint clip-dependent cut falls back to whole frame immediately after rect 0");
        Require(tail->paintCalls == 1u, "disjoint rect 1 is skipped before clip-dependent whole fallback");
        Require(work.pixelsPainted > fullWindowPx && work.pixelsPainted < fullWindowPx * 2u,
                "clip-dependent pixelsPainted includes rect 0 before fallback plus whole fallback frame");
    }
    verifyMatchesCleanWhole("native disjoint clip-dependent cut fallback matches clean whole frame");
}

void TestPartialPresentMarkOfAControlOutsideItsBounds()
{
    using namespace DxUi;
#if defined(_DEBUG)
    constexpr bool kMarks = true;
#else
    constexpr bool kMarks = false;
#endif
    const bool previous    = Diagnostics::paintBoundsMark.exchange(true);
    const auto restoreMark = wil::scope_exit([previous]() noexcept { Diagnostics::paintBoundsMark.store(previous); });
    AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto root         = std::make_unique<Panel>();
    auto* const box   = root->AddChild<Checkbox>(L""); // no text: text outside its bounds would make the frames whole by itself
    auto* const patch = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0xD04020u), D2D1::ColorF(0x30A040u));
    box->SetBounds(D2D1::RectF(100.0f, 60.0f, 100.0f, 60.0f));
    patch->SetBounds(D2D1::RectF(200.0f, 120.0f, 300.0f, 170.0f));
    window.Host().SetRoot(std::move(root));
    const auto presentNow = [&]
    {
        const Detail::WorkCounterScope scope;
        Require(AwaitFrameCreditForTest(window.Host()), "a frame credit");
        Require(UpdateWindow(window.Hwnd()) != FALSE, "UpdateWindow presents");
        window.PumpMessages();
        return scope.Delta().frame;
    };
    const auto markPixels = [&]
    {
        WindowHostBitmapCapture actual{};
        Require(window.Host().DebugCaptureBitmap(actual), "capture the window's picture");
        size_t count = 0u;
        for (size_t at = 0u; at + 4u <= actual.bgraPixels.size(); at += 4u)
            count += actual.bgraPixels[at] == 0xFFu && actual.bgraPixels[at + 1u] == 0x00u && actual.bgraPixels[at + 2u] == 0xFFu ? 1u : 0u;
        return count;
    };
    static_cast<void>(presentNow());
    const size_t marked = markPixels();
    Require((marked != 0u) == kMarks, "a Checkbox at 0 x 0 is marked in a Debug build's window only");

    patch->Toggle(window.Host());
    const auto still = presentNow();
    Require(still.presentsPartial == 1u && still.presents == 1u, "a mark that does not change costs no whole frame");
    Require(markPixels() == marked, "and its pixels stay");

    box->SetBounds(D2D1::RectF(140.0f, 90.0f, 140.0f, 90.0f));
    const auto moved = presentNow();
    Require(moved.presents == 1u && (moved.presentsPartial == 0u) == kMarks, "a mark that moves presents a whole frame");
    Require((markPixels() != 0u) == kMarks, "the mark follows");

    box->SetBounds(D2D1::RectF(100.0f, 60.0f, 180.0f, 92.0f));
    const auto gone = presentNow();
    Require(gone.presents == 1u && (gone.presentsPartial == 0u) == kMarks, "a mark that goes presents a whole frame");
    Require(markPixels() == 0u, "no pixel of it is left");

    // A capture paints the change first and shows nothing: the window still gets its whole frame.
    box->SetBounds(D2D1::RectF(100.0f, 60.0f, 100.0f, 60.0f));
    Require((markPixels() != 0u) == kMarks, "a capture shows the new mark");
    const auto shown = presentNow();
    Require(shown.presents == 1u && (shown.presentsPartial == 0u) == kMarks, "the frame after the capture presents the new mark whole");
}

void TestPartialPresentDeferredDamagePreservedAcrossRedrawSuppression()
{
    using namespace DxUi;
    // 1. Parent WM_SETREDRAW(FALSE) with deferred region + restore without WM_SHOWWINDOW(TRUE) + small targeted invalidation.
    {
        RedrawBlockParentWindow parent;
        RedrawBlockChildHost child(parent.Hwnd());
        auto root   = std::make_unique<Panel>();
        auto* left  = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0xC02020u), D2D1::ColorF(0x20C020u));
        auto* right = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0x2020C0u), D2D1::ColorF(0xC0C020u));
        left->SetBounds(D2D1::RectF(12.0f, 12.0f, 92.0f, 92.0f));
        right->SetBounds(D2D1::RectF(150.0f, 12.0f, 230.0f, 92.0f));
        child.Host().SetRoot(std::move(root));

        Require(AwaitFrameCreditForTest(child.Host()), "acquire credit for child initial paint");
        Require(UpdateWindow(child.Hwnd()) != FALSE, "child renders initial frame");
        child.PumpMessages();

        // Defer a partial update on `left` using a zero-count pacer waitable.
        wil::unique_handle units(CreateSemaphoreW(nullptr, 0, 8, nullptr));
        child.Host().DebugSetFramePacerWaitableForTest(units.get(), 5'000u);
        const auto clearWaitable = wil::scope_exit([&] { child.Host().DebugSetFramePacerWaitableForTest(nullptr); });
        left->Toggle(child.Host());
        static_cast<void>(UpdateWindow(child.Hwnd()));
        Require(child.Host().DebugGetFramePacerStateForTest().deferred, "child UpdateWindow without credit creates a deferred region");

        // Parent WM_SETREDRAW(FALSE) hides child and drops deferred damage while hidden.
        SendMessageW(parent.Hwnd(), WM_SETREDRAW, FALSE, 0);
        right->Toggle(child.Host());
        Require(ReleaseSemaphore(units.get(), 1, nullptr) != FALSE, "signal pacer while parent redraw is suppressed");
        const ULONGLONG parentWakeDeadline = GetTickCount64() + 1000u;
        while (child.Host().DebugGetFramePacerStateForTest().deferred && GetTickCount64() < parentWakeDeadline)
        {
            child.PumpMessages();
            Sleep(1u);
        }
        Require(! child.Host().DebugGetFramePacerStateForTest().deferred, "hidden paced wake drops deferred damage");

        // Restore parent WITHOUT sending WM_SHOWWINDOW(TRUE) to child, then issue only a tiny 8x8 invalidation.
        child.Host().DebugSetFramePacerWaitableForTest(nullptr);
        SendMessageW(parent.Hwnd(), WM_SETREDRAW, TRUE, 0);
        const RECT tinyRect{2, 2, 10, 10};
        InvalidateRect(child.Hwnd(), &tinyRect, FALSE);
        const Detail::WorkCounterScope scope;
        Require(AwaitFrameCreditForTest(child.Host()), "acquire credit after parent redraw restore");
        Require(UpdateWindow(child.Hwnd()) != FALSE, "child repaints on tiny targeted invalidation");
        child.PumpMessages();
        const auto work = scope.Delta().frame;
        Require(work.wholeFramesShown >= 1u && work.presentsPartial == 0u,
                "dropping deferred damage under parent WM_SETREDRAW(FALSE) forces a whole frame on restore without WM_SHOWWINDOW(TRUE)");

        WindowHostBitmapCapture actual{};
        Require(child.Host().DebugCaptureBitmap(actual), "capture child after parent redraw restore");
        child.Host().Invalidate();
        WindowHostBitmapCapture expected{};
        Require(child.Host().DebugCaptureBitmap(expected), "capture child whole reference frame");
        Require(actual.bgraPixels == expected.bgraPixels, "both deferred regions updated accurately after parent redraw restore");
    }

    // 2. Direct WM_SETREDRAW(FALSE/TRUE) with dropped deferred damage AND preserved deferred damage, plus ordinary hide/show.
    {
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        auto root   = std::make_unique<Panel>();
        auto* left  = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0xC02020u), D2D1::ColorF(0x20C020u));
        auto* right = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0x2020C0u), D2D1::ColorF(0xC0C020u));
        left->SetBounds(D2D1::RectF(12.0f, 12.0f, 92.0f, 92.0f));
        right->SetBounds(D2D1::RectF(160.0f, 12.0f, 240.0f, 92.0f));
        window.Host().SetRoot(std::move(root));

        Require(AwaitFrameCreditForTest(window.Host()), "acquire initial credit");
        Require(UpdateWindow(window.Hwnd()) != FALSE, "initial direct WM_SETREDRAW frame");
        window.PumpMessages();

        // 2a: Direct WM_SETREDRAW(FALSE) while deferred damage drops on paced wake.
        wil::unique_handle units(CreateSemaphoreW(nullptr, 0, 8, nullptr));
        window.Host().DebugSetFramePacerWaitableForTest(units.get(), 5'000u);
        const auto clearWaitable = wil::scope_exit([&] { window.Host().DebugSetFramePacerWaitableForTest(nullptr); });
        left->Toggle(window.Host());
        static_cast<void>(UpdateWindow(window.Hwnd()));
        Require(window.Host().DebugGetFramePacerStateForTest().deferred, "direct host has deferred damage before WM_SETREDRAW(FALSE)");

        SendMessageW(window.Hwnd(), WM_SETREDRAW, FALSE, 0);
        right->Toggle(window.Host());
        Require(ReleaseSemaphore(units.get(), 1, nullptr) != FALSE, "signal pacer during direct WM_SETREDRAW(FALSE)");
        const ULONGLONG wakeDeadline = GetTickCount64() + 1000u;
        while (window.Host().DebugGetFramePacerStateForTest().deferred && GetTickCount64() < wakeDeadline)
        {
            window.PumpMessages(10u);
            Sleep(1u);
        }
        Require(! window.Host().DebugGetFramePacerStateForTest().deferred, "paced wake drops deferred damage while redraw suppressed");

        window.Host().DebugSetFramePacerWaitableForTest(nullptr);
        SendMessageW(window.Hwnd(), WM_SETREDRAW, TRUE, 0);
        const RECT tinyRect{2, 2, 10, 10};
        InvalidateRect(window.Hwnd(), &tinyRect, FALSE);
        const Detail::WorkCounterScope directScope;
        Require(AwaitFrameCreditForTest(window.Host()), "acquire credit after direct WM_SETREDRAW(TRUE)");
        Require(UpdateWindow(window.Hwnd()) != FALSE, "paint after direct WM_SETREDRAW(TRUE)");
        window.PumpMessages();
        Require(directScope.Delta().frame.wholeFramesShown >= 1u && directScope.Delta().frame.presentsPartial == 0u,
                "direct WM_SETREDRAW(TRUE) after dropped deferred damage paints whole");

        WindowHostBitmapCapture actualDirect{};
        Require(window.Host().DebugCaptureBitmap(actualDirect), "capture after direct WM_SETREDRAW");
        window.Host().Invalidate();
        WindowHostBitmapCapture expectedDirect{};
        Require(window.Host().DebugCaptureBitmap(expectedDirect), "capture whole reference after direct WM_SETREDRAW");
        Require(actualDirect.bgraPixels == expectedDirect.bgraPixels, "direct WM_SETREDRAW restore pixels match whole reference");

        // 2b: Ordinary hide / show with deferred damage.
        window.Host().DebugSetFramePacerWaitableForTest(units.get(), 5'000u);
        left->Toggle(window.Host());
        static_cast<void>(UpdateWindow(window.Hwnd()));
        ShowWindow(window.Hwnd(), SW_HIDE);
        window.PumpMessages();
        Require(! window.Host().DebugGetFramePacerStateForTest().deferred, "ordinary hide drops deferred damage");
        window.Host().DebugSetFramePacerWaitableForTest(nullptr);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        Require(AwaitFrameCreditForTest(window.Host()), "acquire credit on ordinary show");
        Require(UpdateWindow(window.Hwnd()) != FALSE, "paint on ordinary show");
        window.PumpMessages();
        WindowHostBitmapCapture actualShow{};
        Require(window.Host().DebugCaptureBitmap(actualShow), "capture after ordinary hide/show");
        window.Host().Invalidate();
        WindowHostBitmapCapture expectedShow{};
        Require(window.Host().DebugCaptureBitmap(expectedShow), "capture whole reference after ordinary hide/show");
        Require(actualShow.bgraPixels == expectedShow.bgraPixels, "ordinary hide/show pixels match whole reference");
    }

    // 3. ScopedWindowRedrawBlock pattern on parent (WM_SETREDRAW FALSE -> updates -> WM_SETREDRAW TRUE + RedrawWindow).
    {
        RedrawBlockParentWindow parent;
        RedrawBlockChildHost child(parent.Hwnd());
        auto root  = std::make_unique<Panel>();
        auto* left = root->AddChild<NativeCountedColorPatch>(D2D1::ColorF(0xC02020u), D2D1::ColorF(0x20C020u));
        left->SetBounds(D2D1::RectF(12.0f, 12.0f, 92.0f, 92.0f));
        child.Host().SetRoot(std::move(root));
        Require(AwaitFrameCreditForTest(child.Host()), "acquire initial credit for redraw-block pattern");
        Require(UpdateWindow(child.Hwnd()) != FALSE, "initial render for redraw-block pattern");
        child.PumpMessages();

        SendMessageW(parent.Hwnd(), WM_SETREDRAW, FALSE, 0);
        left->Toggle(child.Host());
        SendMessageW(parent.Hwnd(), WM_SETREDRAW, TRUE, 0);
        Require(AwaitFrameCreditForTest(child.Host()), "acquire credit for RedrawWindow");
        Require(RedrawWindow(parent.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW) != FALSE,
                "RedrawWindow after WM_SETREDRAW(TRUE) completes");
        child.PumpMessages();
        WindowHostBitmapCapture actual{};
        Require(child.Host().DebugCaptureBitmap(actual), "capture after ScopedWindowRedrawBlock pattern");
        child.Host().Invalidate();
        WindowHostBitmapCapture expected{};
        Require(child.Host().DebugCaptureBitmap(expected), "capture whole reference after ScopedWindowRedrawBlock pattern");
        Require(actual.bgraPixels == expected.bgraPixels, "ScopedWindowRedrawBlock pattern preserves pending damage");
    }
}
