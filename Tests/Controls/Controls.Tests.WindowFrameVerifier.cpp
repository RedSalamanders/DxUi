// What the frame verifiers may do to the run they check (plan item W4.9): see Controls.Tests.WindowFrameVerifier.h.
#include "Controls.Tests.WindowFrameVerifier.h"

// Controls and scenes here are owned by their host or test and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Controls.Tests.RegionFrameProbe.h"
#include "Controls/DxUi.Internal.h"
#include "Embedded.Tests.PerformanceGridModels.h"
#include "GraphicsFixture.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <array>
#include <format>
#include <random>
#include <string>
#include <vector>

namespace
{
using namespace RegionFrameProbe;

constexpr std::array<DxUi::WindowHost::PresentationMode, 2u> kModes{DxUi::WindowHost::PresentationMode::HwndSwapChain,
                                                                    DxUi::WindowHost::PresentationMode::CompositionSwapChain};

[[nodiscard]] const char* ModeName(DxUi::WindowHost::PresentationMode mode) noexcept
{
    return mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain ? "composition" : "hwnd";
}

void FillAliased(DxUi::ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color)
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    const D2D1_ANTIALIAS_MODE previous = dc->GetAntialiasMode();
    dc->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);
    if (auto* brush = host.GetSolidBrush(color))
        dc->FillRectangle(rect, brush);
    dc->SetAntialiasMode(previous);
}

void ReportFailures(const std::vector<std::string>& failures, const char* what)
{
    for (const std::string& failure : failures)
        std::cerr << "    [W4.9] FAIL " << failure << '\n';
    Require(failures.empty(), what);
}

// Its paint shows the value it had at its previous paint, then takes the current one (a paint with a side effect on its own
// state): a value set, and invalidated, shows only at the paint after the one it asked for.
class OneFrameLate final : public DxUi::Control
{
public:
    OneFrameLate() noexcept
    {
        DeclarePaintOverhang();
    }
    ~OneFrameLate() override                     = default;
    OneFrameLate(const OneFrameLate&)            = delete;
    OneFrameLate& operator=(const OneFrameLate&) = delete;
    OneFrameLate(OneFrameLate&&)                 = delete;
    OneFrameLate& operator=(OneFrameLate&&)      = delete;
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), shown);
        shown = value;
    }
    void Set(DxUi::ControlHost& host, D2D1_COLOR_F next)
    {
        value = next;
        Invalidate(host);
    }
    D2D1_COLOR_F value         = D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f);
    mutable D2D1_COLOR_F shown = D2D1::ColorF(0.2f, 0.4f, 0.8f, 1.0f);
};

// The first value's colour at a pixel, premultiplied BGRA (0.2, 0.4, 0.8 opaque).
[[nodiscard]] bool ShowsFirstValue(const std::vector<uint8_t>& bgra, UINT widthPx, UINT x, UINT y) noexcept
{
    const size_t offset = (static_cast<size_t>(y) * widthPx + x) * 4u;
    return offset + 4u <= bgra.size() && bgra[offset] == 0xCCu && bgra[offset + 1u] == 0x66u && bgra[offset + 2u] == 0x33u;
}

// Armed, its paint number `fireAt` since arming delivers a show to its host, as a nested message pump would during a paint.
class ShowOnPaint final : public DxUi::Control
{
public:
    ShowOnPaint() noexcept
    {
        DeclarePaintOverhang();
    }
    ~ShowOnPaint() override                    = default;
    ShowOnPaint(const ShowOnPaint&)            = delete;
    ShowOnPaint& operator=(const ShowOnPaint&) = delete;
    ShowOnPaint(ShowOnPaint&&)                 = delete;
    ShowOnPaint& operator=(ShowOnPaint&&)      = delete;
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), D2D1::ColorF(0.5f, 0.75f, 0.25f, 1.0f));
        if (fireAt == 0 || ! hwnd || ++paints != fireAt)
            return;
        fireAt       = 0;
        bool handled = false;
        static_cast<void>(host.HandleMessage(hwnd, WM_SHOWWINDOW, TRUE, 0, handled));
        ++delivered;
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
    HWND hwnd             = nullptr;
    mutable int fireAt    = 0;
    mutable int paints    = 0;
    mutable int delivered = 0;
};

// Paints a cell in its colour; SetSilently changes the colour without an invalidation (a missed invalidation, on purpose).
class SilentCell final : public DxUi::Control
{
public:
    SilentCell() noexcept
    {
        DeclarePaintOverhang();
    }
    ~SilentCell() override                   = default;
    SilentCell(const SilentCell&)            = delete;
    SilentCell& operator=(const SilentCell&) = delete;
    SilentCell(SilentCell&&)                 = delete;
    SilentCell& operator=(SilentCell&&)      = delete;
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), color);
    }
    D2D1_COLOR_F color = D2D1::ColorF(0.1f, 0.6f, 0.3f, 1.0f);
};

// A popup material surface with its shadow: a drawing whose pixels depend on the paint clip.
class ShadowedSurface final : public DxUi::Control
{
public:
    ShadowedSurface() noexcept
    {
        DeclarePaintOverhang();
    }
    ~ShadowedSurface() override                        = default;
    ShadowedSurface(const ShadowedSurface&)            = delete;
    ShadowedSurface& operator=(const ShadowedSurface&) = delete;
    ShadowedSurface(ShadowedSurface&&)                 = delete;
    ShadowedSurface& operator=(ShadowedSurface&&)      = delete;
    DxUi::PopupMaterialStyle material{};
    mutable DxUi::PopupSurfaceCache cache;
    void Paint(DxUi::ControlHost& host) const override
    {
        DxUi::PaintPopupMaterialSurface(
            host, cache, nullptr, GetBounds(), DxUi::kPopupRoundSmallCornerRadiusDip, material, DxUi::PopupShadowTarget::OverContent);
    }
};

[[nodiscard]] bool IsStale(const std::string& report)
{
    return report.find("outside the region are stale") != std::string::npos;
}

void RunScatteredClipDependentDrawings(DxUi::WindowHost::PresentationMode mode)
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        const bool composition = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
        // Black preserves the premultiplied shadow colors. The frame verifier also compares raw alpha.
        constexpr COLORREF kShadowBackdrop{RGB(0, 0, 0)};
        for (const size_t surfaces : {17u, 24u, 48u, 100u, 200u})
        {
            std::mt19937 random(0x57A1u + static_cast<uint32_t>(surfaces));
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host   = window.Host();
            DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
            theme.reducedMotion      = true;
            theme.overlayMaterial    = DxUi::OverlayMaterial::Solid;
            host.SetTheme(theme);
            PlaceAt96Dpi(window, SIZE{800, 480});
            auto root = std::make_unique<DxUi::Panel>();
            std::vector<ShadowedSurface*> placed;
            std::uniform_real_distribution<float> px(0.0f, 760.0f), py(0.0f, 450.0f), size(8.0f, 40.0f);
            for (size_t index = 0u; index < surfaces; ++index)
            {
                auto* surface     = root->AddChild<ShadowedSurface>();
                surface->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
                const float x = px(random), y = py(random);
                surface->SetBounds(D2D1::RectF(x, y, x + size(random), y + size(random) * 0.6f));
                placed.push_back(surface);
            }
            std::vector<Marker*> markers;
            for (size_t index = 0u; index < 12u; ++index)
            {
                auto* marker  = root->AddChild<Marker>();
                const float x = px(random), y = py(random);
                marker->SetBounds(D2D1::RectF(x, y, x + 6.0f, y + 6.0f));
                markers.push_back(marker);
            }
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 800.0f, 480.0f));
            const FrameVerifier::Collecting verifier;
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            host.Invalidate(); // a whole frame the verifier reads: it knows the presented image from here on
            PumpFrames(window);
            uint64_t presents = 0u, partial = 0u, wholeClip = 0u, wholeRegion = 0u, merges = 0u;
            constexpr int kSteps = 40;
            for (int step = 0; step < kSteps; ++step)
            {
                const uint32_t kind = random() % 4u;
                const DxUi::Detail::WorkCounterScope scope;
                if (kind == 0u)
                {
                    // A surface moves a little: its old and new shadow repaint.
                    ShadowedSurface* surface = placed[random() % placed.size()];
                    const D2D1_RECT_F b      = surface->GetBounds();
                    const float dx = static_cast<float>(static_cast<int>(random() % 21u) - 10), dy = static_cast<float>(static_cast<int>(random() % 21u) - 10);
                    surface->SetBounds(D2D1::RectF(b.left + dx, b.top + dy, b.right + dx, b.bottom + dy));
                }
                else
                {
                    for (uint32_t count = 0u; count <= kind; ++count)
                        markers[random() % markers.size()]->Repaint(host);
                }
                PumpFrames(window);
                const auto work = scope.Delta();
                presents += work.frame.presents;
                partial += work.frame.presentsPartial;
                wholeClip += work.frame.wholeFramesClipDependent;
                wholeRegion += work.frame.wholeFramesRegion;
                merges += work.frame.clipDependentMerges;
                if (step % 8 == 7)
                {
                    const std::string presented = PresentedAgainstWholeDraw(window, composition, kShadowBackdrop);
                    if (! presented.empty())
                        failures.push_back(std::format("{} {} drawings step {}: presented image: {}", ModeName(mode), surfaces, step, presented));
                    PumpFrames(window); // what the whole draw may have asked for
                }
            }
            const auto& reports = FrameVerifier::Collecting::Reports();
            const auto& gone    = FrameVerifier::Collecting::Transients();
            std::cout << std::format("    [W4.9] {} {} scattered clip-dependent drawings: {} steps, {} presents, {} region frames, {} whole ({} a "
                                     "clip-dependent drawing cut, {} a region over half the view), {} merges; verifier {} report(s), {} gone after a "
                                     "repaint\n",
                                     ModeName(mode),
                                     surfaces,
                                     kSteps,
                                     presents,
                                     partial,
                                     presents - partial,
                                     wholeClip,
                                     wholeRegion,
                                     merges,
                                     reports.size(),
                                     gone.size());
            for (const std::string& report : reports)
                failures.push_back(std::format("{} {} drawings: verifier: {}", ModeName(mode), surfaces, report));
            for (const std::string& report : gone)
                failures.push_back(std::format("{} {} drawings: verifier: {}", ModeName(mode), surfaces, report));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: with many scattered clip-dependent drawings every frame equals the whole frame");
}
} // namespace

void TestPartialPresentVerifierLeavesThePresentedImageAsWithoutIt()
{
    std::vector<std::string> failures;
    // The window host: the presented image after the frame the change asked for, read without a capture (a capture paints).
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            std::array<bool, 2u> firstValueShown{};
            for (const bool verify : {true, false})
            {
                AttachedHostWindow window(mode, true);
                DxUi::WindowHost& host = window.Host();
                PlaceAt96Dpi(window, SIZE{240, 160});
                auto root   = std::make_unique<DxUi::Panel>();
                auto* late  = root->AddChild<OneFrameLate>();
                auto* other = root->AddChild<Marker>();
                root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
                late->SetBounds(D2D1::RectF(20.0f, 20.0f, 80.0f, 80.0f));
                other->SetBounds(D2D1::RectF(200.0f, 140.0f, 210.0f, 150.0f));
                const FrameVerifier::Collecting verifier;
                DxUi::Detail::SetPaintRegionVerificationForTest(verify);
                host.SetRoot(std::move(root));
                window.PumpMessages();
                PumpFrames(window);
                host.Invalidate();
                PumpFrames(window);
                const uint64_t before = DxUi::Detail::GetPaintRegionTransientsForTest();
                const DxUi::Detail::WorkCounterScope scope;
                late->Set(host, D2D1::ColorF(0.9f, 0.2f, 0.1f, 1.0f));
                PumpFrames(window);
                const uint64_t partial = scope.Delta().frame.presentsPartial;
                const uint64_t gone    = DxUi::Detail::GetPaintRegionTransientsForTest() - before;
                PresentedWindowImage shown;
                const auto status                 = DxUi::TestSupport::WaitForPresentedFrame(window.Hwnd(), [](const PresentedWindowImage& image) {
                    return ShowsFirstValue(image.bgraPixels, image.widthPx, 50u, 50u);
                }, shown, kBackdrop);
                firstValueShown[verify ? 0u : 1u] = status == PresentedCaptureStatus::Captured;
                std::cout << std::format("    [W4.9] one frame late, window {}, verifier {}: {} region frame(s), {} difference(s) gone after one repaint; "
                                         "the presented image shows the {} value\n",
                                         ModeName(mode),
                                         verify ? "on" : "off",
                                         partial,
                                         gone,
                                         firstValueShown[verify ? 0u : 1u] ? "first (the paint is one frame late)" : "new");
                if (verify && (gone != 1u || FrameVerifier::Collecting::Transients().size() != 1u))
                    failures.push_back(std::format("window {} verifier on: {} differences gone after one repaint; expected 1", ModeName(mode), gone));
                DxUi::Detail::SetPaintRegionVerificationForTest(true);
            }
            if (firstValueShown[0] != firstValueShown[1])
                failures.push_back(std::format("window {}: the verifier changed what the frame presents", ModeName(mode)));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    // The embedded host: the view's surface after the preparation.
    std::array<bool, 2u> firstValueShown{};
    for (const bool verify : {true, false})
    {
        GraphicsFixture gpu;
        gpu.width  = 240u;
        gpu.height = 160u;
        RequireSucceeded(gpu.Create(), "a WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        RequireSucceeded(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "a graphics device");
        DxUi::EmbeddedHost view;
        RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "the view attaches");
        auto root   = std::make_unique<DxUi::Panel>();
        auto* late  = root->AddChild<OneFrameLate>();
        auto* other = root->AddChild<Marker>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
        late->SetBounds(D2D1::RectF(20.0f, 20.0f, 80.0f, 80.0f));
        other->SetBounds(D2D1::RectF(200.0f, 140.0f, 210.0f, 150.0f));
        view.Controls().SetRoot(std::move(root));
        const FrameVerifier::Collecting verifier;
        DxUi::Detail::SetPaintRegionVerificationForTest(verify);
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "the first preparation");
        const uint64_t before = DxUi::Detail::GetPaintRegionTransientsForTest();
        late->Set(view.Controls(), D2D1::ColorF(0.9f, 0.2f, 0.1f, 1.0f));
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "the preparation of the change");
        const uint64_t gone = DxUi::Detail::GetPaintRegionTransientsForTest() - before;
        DxUi::WindowHostBitmapCapture surface;
        RequireSucceeded(view.DebugReadSurfaceForTest(surface), "the view's surface reads");
        firstValueShown[verify ? 0u : 1u] = ShowsFirstValue(surface.bgraPixels, surface.widthPx, 50u, 50u);
        std::cout << std::format("    [W4.9] one frame late, embedded, verifier {}: {} difference(s) gone after one repaint; the surface shows the {} value\n",
                                 verify ? "on" : "off",
                                 gone,
                                 firstValueShown[verify ? 0u : 1u] ? "first" : "new");
        if (verify && gone != 1u)
            failures.push_back(std::format("embedded verifier on: {} differences gone after one repaint; expected 1", gone));
        DxUi::Detail::SetPaintRegionVerificationForTest(true);
        view.Detach();
    }
    if (firstValueShown[0] != firstValueShown[1])
        failures.push_back("embedded: the verifier changed what the view presents");
    ReportFailures(failures, "W4.9: a verifier never changes what a frame presents");
}

void TestPartialPresentWholeFrameRequirementRaisedDuringAReferencePaintIsDropped()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            for (const bool verify : {true, false})
            {
                AttachedHostWindow window(mode, true);
                DxUi::WindowHost& host = window.Host();
                auto theme             = host.GetTheme();
                theme.reducedMotion    = true;
                host.SetTheme(theme);
                PlaceAt96Dpi(window, SIZE{240, 160});
                auto root    = std::make_unique<DxUi::Panel>();
                auto* shows  = root->AddChild<ShowOnPaint>();
                auto* marker = root->AddChild<Marker>();
                shows->SetBounds(D2D1::RectF(10.0f, 10.0f, 40.0f, 40.0f));
                marker->SetBounds(D2D1::RectF(200.0f, 140.0f, 210.0f, 150.0f));
                shows->hwnd = window.Hwnd();
                root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
                const FrameVerifier::Collecting verifier;
                DxUi::Detail::SetPaintRegionVerificationForTest(verify);
                host.SetRoot(std::move(root));
                window.PumpMessages();
                PumpFrames(window);
                const uint64_t droppedBefore = DxUi::Detail::GetReferencePaintDroppedWholeFramesForTest();
                // Frame 1 is a region frame of the control; its second paint since arming delivers the show: the verifier's
                // reference paint when the verifier is on. With it off no other paint of the control follows (the marker's
                // frames cull it), so nothing is delivered.
                shows->paints = 0;
                shows->fireAt = 2;
                std::array<DxUi::Detail::WorkCounters, 3u> work{};
                for (size_t frame = 0u; frame < work.size(); ++frame)
                {
                    const DxUi::Detail::WorkCounterScope scope;
                    if (frame == 0u)
                        shows->Repaint(host);
                    else
                        marker->Repaint(host);
                    Require(AwaitFrameCreditForTest(host), "a credit for the frame");
                    static_cast<void>(UpdateWindow(window.Hwnd()));
                    work[frame] = scope.Delta();
                }
                const uint64_t dropped = DxUi::Detail::GetReferencePaintDroppedWholeFramesForTest() - droppedBefore;
                std::string line       = std::format("    [W4.9] {} verifier {}: show delivered {};", ModeName(mode), verify ? "on" : "off", shows->delivered);
                for (size_t frame = 0u; frame < work.size(); ++frame)
                {
                    line += std::format(" frame {} {} present(s), {} partial;", frame + 1u, work[frame].frame.presents, work[frame].frame.presentsPartial);
                    if (work[frame].frame.presents != 1u || work[frame].frame.presentsPartial != 1u)
                        failures.push_back(std::format("{} verifier {}: frame {} was not one region frame", ModeName(mode), verify ? "on" : "off", frame + 1u));
                }
                std::cout << line << std::format(" whole-frame requirements dropped by reference paints {}\n", dropped);
                if (shows->delivered != (verify ? 1 : 0) || dropped != (verify ? 1u : 0u))
                    failures.push_back(std::format("{} verifier {}: {} show(s) delivered and {} requirement(s) dropped; expected {} and {}",
                                                   ModeName(mode),
                                                   verify ? "on" : "off",
                                                   shows->delivered,
                                                   dropped,
                                                   verify ? 1 : 0,
                                                   verify ? 1 : 0));
                DxUi::Detail::SetPaintRegionVerificationForTest(true);
            }
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a whole-frame requirement raised by a reference paint is dropped");
}

void TestPartialPresentVerifierSkipsContentAnimatingFromTheClock()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            LargeGridModel model(64u, 4u, 72.0f);
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            auto theme             = host.GetTheme();
            theme.reducedMotion    = false;
            host.SetTheme(theme);
            PlaceAt96Dpi(window, SIZE{480, 240});
            auto root      = std::make_unique<DxUi::Panel>();
            auto* grid     = root->AddChild<DxUi::Grid>();
            auto* progress = root->AddChild<DxUi::ProgressBar>();
            auto* slider   = root->AddChild<DxUi::Slider>();
            auto* cell     = root->AddChild<SilentCell>();
            auto* marker   = root->AddChild<Marker>();
            grid->SetModel(&model);
            progress->SetIndeterminate(true);
            slider->SetMinimum(0.0);
            slider->SetMaximum(100.0);
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 480.0f, 240.0f));
            grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 160.0f));
            progress->SetBounds(D2D1::RectF(310.0f, 10.0f, 470.0f, 30.0f));
            slider->SetBounds(D2D1::RectF(310.0f, 50.0f, 470.0f, 80.0f));
            cell->SetBounds(D2D1::RectF(10.0f, 190.0f, 50.0f, 230.0f));
            marker->SetBounds(D2D1::RectF(440.0f, 220.0f, 450.0f, 230.0f));
            const FrameVerifier::Collecting verifier;
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            host.Invalidate(); // a whole frame the verifier reads: it knows the presented image from here on
            PumpFrames(window);
            grid->SetHeaderBusy(true); // a spinner in the header, painted from the host's clock at every tick
            PumpFrames(window);
            const DxUi::Detail::WindowFrameCheckTotals before = DxUi::Detail::GetWindowFrameCheckTotalsForTest();
            auto& reports                                     = FrameVerifier::Collecting::Reports();
            reports.clear();
            uint64_t partial      = 0u;
            constexpr int kFrames = 24;
            for (int frame = 0; frame < kFrames; ++frame)
            {
                // A value animation starts now and then; real time passes, and the animations' next ticks are queued, not run:
                // a region frame of the marker alone presents between them.
                if (frame % 6 == 0)
                    slider->SetValue(frame % 12 == 0 ? 90.0 : 10.0);
                Sleep(37u);
                const DxUi::Detail::WorkCounterScope scope;
                marker->Repaint(host);
                Require(AwaitFrameCreditForTest(host), "a credit for the marker frame");
                static_cast<void>(UpdateWindow(window.Hwnd()));
                partial += scope.Delta().frame.presentsPartial;
            }
            const DxUi::Detail::WindowFrameCheckTotals after = DxUi::Detail::GetWindowFrameCheckTotalsForTest();
            std::cout << std::format("    [W4.9] animating content, {}: {} marker frames, {} region frames, the outside check active in {}; {} report(s); "
                                     "skipped as time-dependent in {} frames, {} pixels\n",
                                     ModeName(mode),
                                     kFrames,
                                     partial,
                                     after.outsideChecked - before.outsideChecked,
                                     reports.size(),
                                     after.timeDependentFrames - before.timeDependentFrames,
                                     after.timeDependentPixels - before.timeDependentPixels);
            for (const std::string& report : reports)
                failures.push_back(std::format("{}: content animating between its own frames was reported: {}", ModeName(mode), report));
            if (after.outsideChecked - before.outsideChecked == 0u)
                failures.push_back(std::format("{}: the outside check never ran", ModeName(mode)));
            // A missed invalidation outside those extents, in a frame where the animations run: still reported.
            reports.clear();
            Sleep(37u);
            cell->color = D2D1::ColorF(0.9f, 0.1f, 0.6f, 1.0f); // no invalidation, on purpose
            marker->Repaint(host);
            Require(AwaitFrameCreditForTest(host), "a credit for the marker frame");
            static_cast<void>(UpdateWindow(window.Hwnd()));
            size_t stale = 0u;
            for (const std::string& report : reports)
                stale += IsStale(report) && report.find("SilentCell") != std::string::npos ? 1u : 0u;
            std::cout << std::format("    [W4.9] animating content, {}: a cell changed without an invalidation: {} report(s), {} stale at the cell\n",
                                     ModeName(mode),
                                     reports.size(),
                                     stale);
            if (stale != 1u || reports.size() != 1u)
                failures.push_back(std::format("{}: the missed invalidation outside the animating extents gave {} report(s), {} stale at the cell; expected 1",
                                               ModeName(mode),
                                               reports.size(),
                                               stale));
            host.Invalidate(); // repairs the cell
            grid->SetHeaderBusy(false);
            progress->SetIndeterminate(false);
            window.PumpMessages();
            PumpFrames(window);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: content animating from the clock is not stale between its own frames, and a missed invalidation elsewhere still is");
}

void TestPartialPresentScatteredClipDependentDrawingsMatchWholeFramesInHwndMode()
{
    RunScatteredClipDependentDrawings(DxUi::WindowHost::PresentationMode::HwndSwapChain);
}

void TestPartialPresentScatteredClipDependentDrawingsMatchWholeFramesInCompositionMode()
{
    RunScatteredClipDependentDrawings(DxUi::WindowHost::PresentationMode::CompositionSwapChain);
}
#pragma warning(pop)
