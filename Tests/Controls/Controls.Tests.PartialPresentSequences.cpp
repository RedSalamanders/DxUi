// Native partial present over sequences of frames (plan item W4.9): see Controls.Tests.PartialPresentSequences.h.
#include "Controls.Tests.PartialPresentSequences.h"

// Controls and scenes here are owned by their host or test and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Controls.Tests.RegionFrameProbe.h"
#include "Controls/DxUi.Internal.h"
#include "Embedded.Tests.PerformanceFixtureFx12.h"
#include "Embedded.Tests.PerformanceFixtureFx5.h"
#include "GraphicsFixture.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
using namespace RegionFrameProbe;

constexpr LONG kViewW          = 240;
constexpr LONG kViewH          = 160;
constexpr size_t kColumns      = 8u;
constexpr size_t kRows         = 5u;
constexpr size_t kCells        = kColumns * kRows;
constexpr uint32_t kBackground = 0x204060u;
constexpr std::array<DxUi::WindowHost::PresentationMode, 2u> kModes{DxUi::WindowHost::PresentationMode::HwndSwapChain,
                                                                    DxUi::WindowHost::PresentationMode::CompositionSwapChain};

[[nodiscard]] RECT CellRect(size_t index) noexcept
{
    const LONG col = static_cast<LONG>(index % kColumns);
    const LONG row = static_cast<LONG>(index / kColumns);
    return RECT{4 + col * 29, 4 + row * 31, 4 + col * 29 + 24, 4 + row * 31 + 24};
}

[[nodiscard]] uint32_t CellColor(size_t index, uint32_t generation) noexcept
{
    const uint32_t r = (static_cast<uint32_t>(index) * 37u + generation * 101u + 17u) & 0xFFu;
    const uint32_t g = (static_cast<uint32_t>(index) * 91u + generation * 53u + 71u) & 0xFFu;
    const uint32_t b = (static_cast<uint32_t>(index) * 13u + generation * 197u + 151u) & 0xFFu;
    return (r << 16u) | (g << 8u) | b;
}

[[nodiscard]] D2D1_COLOR_F ToColor(uint32_t rgb, float alpha = 1.0f) noexcept
{
    return D2D1::ColorF(
        static_cast<float>((rgb >> 16u) & 0xFFu) / 255.0f, static_cast<float>((rgb >> 8u) & 0xFFu) / 255.0f, static_cast<float>(rgb & 0xFFu) / 255.0f, alpha);
}

[[nodiscard]] D2D1_RECT_F ToDip(const DxUi::ControlHost& host, const RECT& r) noexcept
{
    const float dipPerPx = 96.0f / host.GetDpi();
    return D2D1::RectF(static_cast<float>(r.left) * dipPerPx,
                       static_cast<float>(r.top) * dipPerPx,
                       static_cast<float>(r.right) * dipPerPx,
                       static_cast<float>(r.bottom) * dipPerPx);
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

class Backdrop final : public DxUi::Control
{
public:
    Backdrop() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), ToColor(kBackground));
    }
};

class Cell final : public DxUi::Control
{
public:
    explicit Cell(size_t index) noexcept : _index(index)
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), ToColor(CellColor(_index, generation)));
    }
    // A change reported to DxUi.
    void Bump(DxUi::ControlHost& host)
    {
        ++generation;
        Invalidate(host);
    }
    // The negative control: a visible change no one reports.
    void ChangeSilently() noexcept
    {
        ++generation;
    }
    uint32_t generation = 0u;

private:
    size_t _index = 0u;
};

// The inside check's negative control: a control that declares the extent of its 2x2 pixel bounds in the gap left of cell 9
// and paints a 6x6 pixel square inside cell 9, so a region frame of that cell culls it while the whole frame paints it.
constexpr RECT kOverreachBounds{29, 36, 31, 38};
constexpr RECT kOverreachInk{40, 40, 46, 46};
constexpr size_t kOverreachCell = 9u;
class Overreach final : public DxUi::Control
{
public:
    Overreach() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, ToDip(host, kOverreachInk), ToColor(0xFF00FFu));
    }
};

[[nodiscard]] PresentedWindowImage Model(const std::array<Cell*, kCells>& cells)
{
    PresentedWindowImage image;
    image.widthPx  = kViewW;
    image.heightPx = kViewH;
    image.bgraPixels.resize(static_cast<size_t>(kViewW) * kViewH * 4u);
    const auto put = [&](LONG x, LONG y, uint32_t rgb)
    {
        const size_t o           = (static_cast<size_t>(y) * kViewW + static_cast<size_t>(x)) * 4u;
        image.bgraPixels[o + 0u] = static_cast<uint8_t>(rgb & 0xFFu);
        image.bgraPixels[o + 1u] = static_cast<uint8_t>((rgb >> 8u) & 0xFFu);
        image.bgraPixels[o + 2u] = static_cast<uint8_t>((rgb >> 16u) & 0xFFu);
        image.bgraPixels[o + 3u] = 255u;
    };
    for (LONG y = 0; y < kViewH; ++y)
        for (LONG x = 0; x < kViewW; ++x)
            put(x, y, kBackground);
    for (size_t index = 0u; index < kCells; ++index)
    {
        const RECT r = CellRect(index);
        for (LONG y = r.top; y < r.bottom; ++y)
            for (LONG x = r.left; x < r.right; ++x)
                put(x, y, CellColor(index, cells[index]->generation));
    }
    return image;
}

// The verifier on for a scope, failing the test at the first difference, whatever DXUI_FRAME_VERIFY says.
class FailingVerifier final
{
public:
    FailingVerifier() noexcept : _previous(DxUi::Detail::GetPaintRegionVerificationForTest())
    {
        DxUi::Detail::SetPaintRegionMismatchObserverForTest(&FrameVerifier::OnMismatchFail);
        DxUi::Detail::SetPaintRegionTransientObserverForTest(&FrameVerifier::OnTransientFail);
        DxUi::Detail::SetPaintRegionVerificationForTest(true);
    }
    ~FailingVerifier()
    {
        const bool report = FrameVerifier::SelectedMode() == FrameVerifier::Mode::Report;
        DxUi::Detail::SetPaintRegionMismatchObserverForTest(report ? &FrameVerifier::OnMismatchReport : &FrameVerifier::OnMismatchFail);
        DxUi::Detail::SetPaintRegionTransientObserverForTest(report ? &FrameVerifier::OnTransientReport : &FrameVerifier::OnTransientFail);
        DxUi::Detail::SetPaintRegionVerificationForTest(_previous);
    }
    FailingVerifier(const FailingVerifier&)            = delete;
    FailingVerifier& operator=(const FailingVerifier&) = delete;
    FailingVerifier(FailingVerifier&&)                 = delete;
    FailingVerifier& operator=(FailingVerifier&&)      = delete;

private:
    bool _previous = false;
};

// One window host of cells at 96 DPI, off-screen and non-activating.
struct CellWindow final
{
    std::unique_ptr<AttachedHostWindow> window;
    std::array<Cell*, kCells> cells{};
    bool composition = false;

    explicit CellWindow(DxUi::WindowHost::PresentationMode mode, bool overreach = false)
    {
        composition            = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain;
        window                 = std::make_unique<AttachedHostWindow>(mode, true);
        DxUi::WindowHost& host = window->Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        host.SetTheme(theme);
        PlaceAt96Dpi(*window, SIZE{kViewW, kViewH});
        auto root      = std::make_unique<DxUi::Panel>();
        auto* backdrop = root->AddChild<Backdrop>();
        backdrop->SetBounds(ToDip(host, RECT{0, 0, kViewW, kViewH}));
        for (size_t index = 0u; index < kCells; ++index)
        {
            cells[index] = root->AddChild<Cell>(index);
            cells[index]->SetBounds(ToDip(host, CellRect(index)));
        }
        if (overreach)
            root->AddChild<Overreach>()->SetBounds(ToDip(host, kOverreachBounds));
        root->SetBounds(ToDip(host, RECT{0, 0, kViewW, kViewH}));
        host.SetRoot(std::move(root));
        window->PumpMessages();
        Frame();
    }
    DxUi::WindowHost& Host() const
    {
        return window->Host();
    }
    HWND Hwnd() const
    {
        return window->Hwnd();
    }
    void Frame() const
    {
        PumpFrames(*window);
        Require(GetUpdateRect(Hwnd(), nullptr, FALSE) == FALSE && ! Host().DebugGetFramePacerStateForTest().deferred, "the frame ran");
    }
    // "" when the presented image equals the model within the capture's frame budget.
    [[nodiscard]] std::string CheckPresented() const
    {
        const PresentedWindowImage expected = Model(cells);
        PresentedWindowImage shown;
        const PresentedCaptureStatus status = DxUi::TestSupport::WaitForPresentedFrame(
            Hwnd(), [&](const PresentedWindowImage& image) { return Differences(image, expected) == 0u; }, shown, kBackdrop);
        if (status == PresentedCaptureStatus::Captured)
            return {};
        const std::string described = DescribeDifferences(shown, expected);
        return described.empty() ? std::format("capture status {}", static_cast<int>(status)) : described;
    }
};

uint32_t g_seed = 0x2468ACE1u;
[[nodiscard]] uint32_t Next() noexcept
{
    g_seed = g_seed * 1664525u + 1013904223u;
    return g_seed >> 8u;
}

// One random step: DxUi's own invalidation, the application's InvalidateRect, or a 2x2 block whose cell changes next frame.
std::string RandomStep(CellWindow& w, int& nestedPending)
{
    DxUi::WindowHost& host = w.Host();
    if (nestedPending >= 0)
    {
        w.cells[static_cast<size_t>(nestedPending)]->Bump(host);
        std::string name = std::format("nested cell {}", nestedPending);
        nestedPending    = -1;
        return name;
    }
    constexpr std::array<size_t, 9u> kCounts{1u, 1u, 2u, 3u, 5u, 9u, 12u, 17u, 20u};
    const uint32_t kind = Next() % 7u;
    const size_t count  = kCounts[Next() % kCounts.size()];
    if (kind == 6u)
    {
        const size_t col  = Next() % (kColumns - 1u);
        const size_t row  = Next() % (kRows - 1u);
        const size_t base = row * kColumns + col;
        for (const size_t index : {base, base + 1u, base + kColumns, base + kColumns + 1u})
            w.cells[index]->Bump(host);
        nestedPending = static_cast<int>(base + kColumns + 1u - (Next() % 2u));
        return std::format("2x2 block at {}", base);
    }
    const bool application = kind >= 4u;
    std::string selected;
    for (size_t pick = 0u; pick < count; ++pick)
    {
        const size_t index = Next() % kCells;
        if (application)
        {
            w.cells[index]->ChangeSilently(); // DxUi is not told: the application invalidates the window's rectangle
            const RECT r = CellRect(index);
            static_cast<void>(InvalidateRect(w.Hwnd(), &r, FALSE));
        }
        else
            w.cells[index]->Bump(host);
        selected += std::format(" {}", index);
    }
    return std::format("{} {} cell(s):{}", application ? "InvalidateRect" : "DxUi", count, selected);
}

[[nodiscard]] uint64_t IdlePresents(const CellWindow& w, DWORD ms)
{
    const DxUi::Detail::WorkCounterScope scope;
    const uint64_t started = GetTickCount64();
    while (GetTickCount64() - started < ms)
    {
        w.window->PumpMessages(10u);
        static_cast<void>(MsgWaitForMultipleObjects(0u, nullptr, FALSE, 10u, QS_ALLINPUT));
    }
    return scope.Delta().frame.presents;
}

void ReportFailures(const std::vector<std::string>& failures, const char* what)
{
    for (const std::string& failure : failures)
        std::cerr << "    [W4.9] FAIL " << failure << '\n';
    Require(failures.empty(), what);
}

[[nodiscard]] size_t CountStaleReports(const std::vector<std::string>& reports, size_t pixels)
{
    size_t count               = 0u;
    const std::string expected = std::format("{} pixels outside the region are stale", pixels);
    for (const std::string& report : reports)
        if (report.find(expected) != std::string::npos)
            ++count;
    return count;
}

// A small Solid popup surface: its shadow passes are clip-dependent drawings.
class ShadowedSurface final : public DxUi::Control
{
public:
    ShadowedSurface() noexcept
    {
        DeclarePaintOverhang();
    }
    DxUi::PopupMaterialStyle material{};
    mutable DxUi::PopupSurfaceCache cache;
    void Paint(DxUi::ControlHost& host) const override
    {
        DxUi::PaintPopupMaterialSurface(
            host, cache, nullptr, GetBounds(), DxUi::kPopupRoundSmallCornerRadiusDip, material, DxUi::PopupShadowTarget::OverContent);
    }
};

// While armed, its next Paint delivers a show to its host, as a nested message pump would during a paint.
class ShowDuringPaint final : public DxUi::Control
{
public:
    ShowDuringPaint() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, GetBounds(), ToColor(0x80C040u));
        if (! std::exchange(armed, false) || ! hwnd)
            return;
        bool handled = false;
        static_cast<void>(host.HandleMessage(hwnd, WM_SHOWWINDOW, TRUE, 0, handled));
        ++delivered;
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
    HWND hwnd             = nullptr;
    mutable bool armed    = false;
    mutable int delivered = 0;
};

// Translucent and transparent content at 96 DPI: an opaque band, a half-transparent band and a band of nothing, with three
// translucent patches whose colors change, each inside the rectangle the test repaints for it.
constexpr std::array<RECT, 3u> kPatchRects{{{30, 20, 130, 150}, {0, 100, 240, 160}, {100, 55, 140, 65}}};
constexpr std::array<RECT, 3u> kPatchInk{{{40, 30, 120, 140}, {10, 112, 230, 156}, {104, 57, 136, 63}}};
class TranslucentScene final : public DxUi::Control
{
public:
    TranslucentScene() noexcept
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        FillAliased(host, D2D1::RectF(0.0f, 0.0f, 240.0f, 60.0f), ToColor(0x3060C0u, 1.0f));
        FillAliased(host, D2D1::RectF(0.0f, 60.0f, 240.0f, 110.0f), ToColor(0xC03060u, 0.5f));
        // 110..160: nothing (transparent in composition mode).
        for (size_t index = 0u; index < kPatchInk.size(); ++index)
        {
            const RECT& r = kPatchInk[index];
            FillAliased(host, D2D1::RectF(float(r.left), float(r.top), float(r.right), float(r.bottom)), ToColor(CellColor(index, generations[index]), 0.35f));
        }
    }
    std::array<uint32_t, 3u> generations{};
};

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

struct FrameCost final
{
    uint64_t paintExecutions = 0u;
    uint64_t treeVisits      = 0u;
    uint64_t drawCalls       = 0u;
    uint64_t presentsPartial = 0u;
    uint64_t rects           = 0u;
};
[[nodiscard]] FrameCost CostOf(const DxUi::Detail::WorkCounters& work) noexcept
{
    return FrameCost{work.frame.paintExecutions, work.frame.treeVisitsPaint, work.frame.drawCalls, work.frame.presentsPartial, work.frame.presentDirtyRects};
}
} // namespace
#pragma warning(pop)

void TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            CellWindow w(mode);
            const char* const modeName = w.composition ? "composition" : "hwnd";
            DxUi::WindowHost& host     = w.Host();
            const FrameVerifier::Collecting verifier;
            auto& reports            = FrameVerifier::Collecting::Reports();
            const size_t kCellPixels = 24u * 24u;
            const auto regionFrame   = [&](size_t cell)
            {
                reports.clear();
                const DxUi::Detail::WorkCounterScope scope;
                w.cells[cell]->Bump(host);
                w.Frame();
                if (scope.Delta().frame.presentsPartial != 1u)
                    failures.push_back(std::format("{}: the change of cell {} is not one region frame", modeName, cell));
            };
            const auto expect = [&](const char* what, size_t staleReports, size_t otherReports, bool presentedCurrent)
            {
                const size_t stale = CountStaleReports(reports, kCellPixels);
                for (const std::string& report : reports)
                    std::cout << std::format("    [W4.9] {} {}: verifier: {}\n", modeName, what, report);
                if (stale != staleReports || reports.size() != staleReports + otherReports)
                    failures.push_back(std::format("{} {}: {} reports, {} of one cell's stale pixels; expected {} stale and {} other",
                                                   modeName,
                                                   what,
                                                   reports.size(),
                                                   stale,
                                                   staleReports,
                                                   otherReports));
                const std::string presented = w.CheckPresented();
                if (presentedCurrent != presented.empty())
                    failures.push_back(std::format("{} {}: the presented image is {} ({})", modeName, what, presentedCurrent ? "stale" : "current", presented));
            };
            // A whole frame read while the verifier is on (with DXUI_FRAME_VERIFY=0 the window's first frames were not): it knows
            // the presented image from here on.
            host.Invalidate();
            w.Frame();
            regionFrame(39u);
            expect("a reported change", 0u, 0u, true);

            // A silent change: no frame comes; the first region frame elsewhere reports the cell, and so does the next.
            w.cells[0]->ChangeSilently();
            w.window->PumpMessages();
            Require(GetUpdateRect(w.Hwnd(), nullptr, FALSE) == FALSE, "a silent change asks for no frame");
            regionFrame(20u);
            expect("first region frame after a silent change", 1u, 0u, false);
            regionFrame(21u);
            expect("second region frame after a silent change", 1u, 0u, false);
            // Reported now: repaired, nothing stale.
            w.cells[0]->Bump(host);
            w.Frame();
            reports.clear();
            regionFrame(22u);
            expect("after the cell was invalidated", 0u, 0u, true);

            // A silent change of the previous frame's own rectangle: Present1 copies that rectangle from the previous image.
            regionFrame(5u);
            w.cells[5]->ChangeSilently();
            regionFrame(30u);
            expect("silent change in the previous frame's rectangle", 1u, 0u, false);
            w.cells[5]->Bump(host);
            w.Frame();

            // A capture between frames draws the whole scene into the back buffer and presents nothing: the next region frame
            // presents that buffer, so the silent change reaches the screen and nothing is stale.
            regionFrame(31u);
            w.cells[10]->ChangeSilently();
            {
                DxUi::WindowHostBitmapCapture capture;
                Require(host.DebugCaptureBitmap(capture), "the capture renders");
            }
            regionFrame(32u);
            expect("silent change then a capture", 0u, 0u, true);

            // A whole frame repaints everything: nothing is reported after it.
            w.cells[12]->ChangeSilently();
            host.Invalidate();
            w.Frame();
            regionFrame(33u);
            expect("silent change then a whole frame", 0u, 0u, true);

            // The inside check: a region frame that misses a drawing inside its own rectangle (a control culled although it
            // paints there, past the extent it declares) differs from the whole frame inside the rectangle, and is reported.
            CellWindow o(mode, true);
            reports.clear();
            {
                const DxUi::Detail::WorkCounterScope scope;
                o.cells[kOverreachCell]->Bump(o.Host());
                o.Frame();
                if (scope.Delta().frame.presentsPartial != 1u)
                    failures.push_back(
                        std::format("{}: the change of cell {} beside the overreaching control is not one region frame", modeName, kOverreachCell));
            }
            const size_t inkPixels =
                static_cast<size_t>(kOverreachInk.right - kOverreachInk.left) * static_cast<size_t>(kOverreachInk.bottom - kOverreachInk.top);
            const std::string insideReport = std::format("{} pixels inside the region differ from the whole frame and 0 outside it changed", inkPixels);
            size_t inside                  = 0u;
            for (const std::string& report : reports)
            {
                std::cout << std::format("    [W4.9] {} region frame that misses a drawing inside its rectangle: verifier: {}\n", modeName, report);
                inside += report.find(insideReport) != std::string::npos ? 1u : 0u;
            }
            if (inside != 1u || reports.size() != 1u)
                failures.push_back(
                    std::format("{}: a region frame that misses a drawing inside its rectangle gave {} reports, {} of \"{}\"; expected exactly that one",
                                modeName,
                                reports.size(),
                                inside,
                                insideReport));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures,
                   "W4.9: the window frame verifier reports a visible change without an invalidation in the first region frame after it, and only then");
}

void TestPartialPresentRandomCellSequencesMatchAModel()
{
    for (const auto mode : kModes)
    {
        std::vector<std::string> failures;
        uint64_t partials = 0u, frames = 0u;
        const bool ran = RunOnProbeThread([&]
        {
            const FailingVerifier verifier;
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            Require(awareness.Applied(), "per-monitor DPI aware");
            CellWindow w(mode);
            const char* const modeName = w.composition ? "composition" : "hwnd";
            if (std::string bad = w.CheckPresented(); ! bad.empty())
                failures.push_back(std::format("{} initial: {}", modeName, bad));
            int nestedPending = -1;
            for (int step = 0; step < 60; ++step)
            {
                const std::string what = RandomStep(w, nestedPending);
                if (step % 5 == 4)
                {
                    DxUi::WindowHostBitmapCapture capture;
                    Require(w.Host().DebugCaptureBitmap(capture), "the capture renders");
                }
                const DxUi::Detail::WorkCounterScope scope;
                w.Frame();
                partials += scope.Delta().frame.presentsPartial;
                ++frames;
                std::string second;
                if (step % 7 == 6)
                {
                    second = RandomStep(w, nestedPending);
                    const DxUi::Detail::WorkCounterScope again;
                    w.Frame();
                    partials += again.Delta().frame.presentsPartial;
                    ++frames;
                }
                if (std::string bad = w.CheckPresented(); ! bad.empty())
                    failures.push_back(std::format("{} step {} ({}{}{}): {}", modeName, step, what, second.empty() ? "" : " then ", second, bad));
            }
        });
        if (! ran)
        {
            SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
            return;
        }
        std::cout << std::format("    [W4.9] random cells: {} frames, {} partial presents\n", frames, partials);
        Require(partials > frames / 2u, "the random sequence is mostly region frames");
        ReportFailures(failures, "W4.9: after every frame of a random cell sequence the presented image equals the model");
    }
}

void TestPartialPresentTwoHostsOnOneThreadKeepTheirOwnImages()
{
    std::vector<std::string> failures;
    uint64_t partials = 0u;
    const bool ran    = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        CellWindow a(DxUi::WindowHost::PresentationMode::HwndSwapChain);
        CellWindow b(DxUi::WindowHost::PresentationMode::CompositionSwapChain);
        int nestedA = -1, nestedB = -1;
        for (int step = 0; step < 40; ++step)
        {
            const bool first       = (Next() % 2u) == 0u;
            CellWindow& w          = first ? a : b;
            const std::string what = RandomStep(w, first ? nestedA : nestedB);
            const DxUi::Detail::WorkCounterScope scope;
            w.Frame();
            partials += scope.Delta().frame.presentsPartial;
            for (const CellWindow* each : {&a, &b})
                if (std::string bad = each->CheckPresented(); ! bad.empty())
                    failures.push_back(std::format("step {} on {} ({}): window {}: {}", step, first ? "A" : "B", what, each == &a ? "A" : "B", bad));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    Require(partials > 0u, "the hosts made region frames");
    ReportFailures(failures, "W4.9: two hosts on one thread each present their own model");
}

void TestPartialPresentWholeFrameReasonsCountOnce()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        CellWindow w(DxUi::WindowHost::PresentationMode::HwndSwapChain);
        DxUi::WindowHost& host = w.Host();
        size_t next            = 0u;
        const auto counters    = [](const DxUi::Detail::WorkCounters& c)
        {
            return std::format("presents {} partial {} | whole: reset {} dpi {} text {} shown {} failed {} unpresented {} target {} region {} ink {} clip {}",
                               c.frame.presents,
                               c.frame.presentsPartial,
                               c.frame.wholeFramesBufferReset,
                               c.frame.wholeFramesDpi,
                               c.frame.wholeFramesTextRendering,
                               c.frame.wholeFramesShown,
                               c.frame.wholeFramesPresentFailed,
                               c.frame.wholeFramesUnpresented,
                               c.frame.wholeFramesTargetRead,
                               c.frame.wholeFramesRegion,
                               c.frame.wholeFramesInkEscape,
                               c.frame.wholeFramesClipDependent);
        };
        const auto wholeSum = [](const DxUi::Detail::WorkCounters& c)
        {
            return c.frame.wholeFramesBufferReset + c.frame.wholeFramesDpi + c.frame.wholeFramesTextRendering + c.frame.wholeFramesShown +
                   c.frame.wholeFramesPresentFailed + c.frame.wholeFramesUnpresented + c.frame.wholeFramesTargetRead + c.frame.wholeFramesRegion +
                   c.frame.wholeFramesInkEscape + c.frame.wholeFramesClipDependent;
        };
        const auto expectPartial = [&](const char* after)
        {
            const DxUi::Detail::WorkCounterScope scope;
            w.cells[next++ % kCells]->Bump(host);
            w.Frame();
            const auto c = scope.Delta();
            std::cout << std::format("    [W4.9] counters, change after {}: {}\n", after, counters(c));
            if (c.frame.presents != 1u || c.frame.presentsPartial != 1u || wholeSum(c) != 0u)
                failures.push_back(std::format("after {}: a one-cell change is not one partial present ({})", after, counters(c)));
            if (std::string bad = w.CheckPresented(); ! bad.empty())
                failures.push_back(std::format("after {}: presented image: {}", after, bad));
        };
        const auto expectWhole = [&](const char* name, const auto& trigger, uint64_t DxUi::Detail::FrameWork::* reason)
        {
            const DxUi::Detail::WorkCounterScope scope;
            trigger();
            w.cells[next++ % kCells]->Bump(host);
            w.Frame();
            const auto c = scope.Delta();
            std::cout << std::format("    [W4.9] counters, {}: {}\n", name, counters(c));
            // One whole present (a trigger that pumps messages may present it before the change, which is then partial).
            if (c.frame.presents - c.frame.presentsPartial != 1u || c.frame.presents > 2u || c.frame.*reason != 1u || wholeSum(c) != 1u)
                failures.push_back(std::format("{}: not one whole present counted once under its reason ({})", name, counters(c)));
            if (std::string bad = w.CheckPresented(); ! bad.empty())
                failures.push_back(std::format("{}: presented image: {}", name, bad));
            if (const uint64_t idle = IdlePresents(w, 300u); idle != 0u)
                failures.push_back(std::format("{}: {} presents while idle (a frame loop)", name, idle));
            expectPartial(name);
        };
        expectPartial("the first frames");
        // A success status other than S_OK (injected: a flip-model chain is not expected to return one), on a region frame.
        {
            DxUi::Detail::SetNextPresentResultForTest(DXGI_STATUS_OCCLUDED);
            w.cells[next++ % kCells]->Bump(host);
            w.Frame();
            if (const uint64_t idle = IdlePresents(w, 300u); idle != 0u)
                failures.push_back(std::format("a success status: {} presents while idle (a frame loop)", idle));
        }
        expectWhole("after a success status other than S_OK", [] {}, &DxUi::Detail::FrameWork::wholeFramesPresentFailed);
        // A failure that is not a device loss on a region frame (injected): the whole frame is asked for at once.
        {
            const DxUi::Detail::WorkCounterScope scope;
            DxUi::Detail::SetNextPresentResultForTest(E_FAIL);
            w.cells[next++ % kCells]->Bump(host);
            w.Frame();
            const auto c = scope.Delta();
            std::cout << std::format("    [W4.9] counters, partial present reported E_FAIL: {}\n", counters(c));
            if (c.frame.presents != 2u || c.frame.wholeFramesPresentFailed != 1u)
                failures.push_back(std::format("E_FAIL: not one failed partial then one whole present ({})", counters(c)));
            if (std::string bad = w.CheckPresented(); ! bad.empty())
                failures.push_back(std::format("E_FAIL: presented image: {}", bad));
            expectPartial("E_FAIL");
        }
        expectWhole("text rendering made stale",
                    [&]
        {
            bool handled = false;
            static_cast<void>(host.HandleMessage(w.Hwnd(), WM_SETTINGCHANGE, SPI_SETFONTSMOOTHINGCONTRAST, 0, handled));
        },
                    &DxUi::Detail::FrameWork::wholeFramesTextRendering);
        {
            const DxUi::Detail::WorkCounterScope scope;
            DxUi::WindowHostBitmapCapture capture;
            Require(host.DebugCaptureBitmap(capture), "the capture renders");
            const auto c = scope.Delta();
            if (c.frame.presents != 0u || c.frame.wholeFramesTargetRead != 1u || wholeSum(c) != 1u)
                failures.push_back(std::format("capture: not one target read without a present ({})", counters(c)));
            expectPartial("a capture");
        }
        expectWhole("an unattributed Invalidate", [&] { host.Invalidate(); }, &DxUi::Detail::FrameWork::wholeFramesRegion);
        expectWhole("SetNativePresentationVisible false then true",
                    [&]
        {
            static_cast<void>(host.SetNativePresentationVisible(false));
            w.window->PumpMessages();
            static_cast<void>(host.SetNativePresentationVisible(true));
        },
                    &DxUi::Detail::FrameWork::wholeFramesShown);
        // Hidden and shown with SetWindowPos: the hide releases the chain (W9.2) and no WM_SHOWWINDOW comes with the show, so the
        // new chain's buffer reset is the first reason recorded.
        expectWhole("SetWindowPos hide then show",
                    [&]
        {
            static_cast<void>(SetWindowPos(w.Hwnd(), nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
            w.window->PumpMessages();
            static_cast<void>(SetWindowPos(w.Hwnd(), nullptr, 0, 0, 0, 0, SWP_SHOWWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE));
            w.window->PumpMessages();
        },
                    &DxUi::Detail::FrameWork::wholeFramesBufferReset);
        for (const UINT dpi : {120u, 96u})
        {
            const DxUi::Detail::WorkCounterScope scope;
            RECT outer{};
            GetWindowRect(w.Hwnd(), &outer);
            bool handled = false;
            static_cast<void>(host.HandleMessage(w.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), reinterpret_cast<LPARAM>(&outer), handled));
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(w.Hwnd(), SIZE{kViewW, kViewH}), "the window keeps its size");
            w.window->PumpMessages();
            w.Frame();
            const auto c = scope.Delta();
            std::cout << std::format("    [W4.9] counters, DPI {}: {}\n", dpi, counters(c));
            if (c.frame.presentsPartial != 0u || c.frame.wholeFramesDpi != 1u || wholeSum(c) != 1u)
                failures.push_back(std::format("DPI {}: not one whole frame counted once under the DPI ({})", dpi, counters(c)));
        }
        if (std::string bad = w.CheckPresented(); ! bad.empty())
            failures.push_back(std::format("after the DPI round trip: presented image: {}", bad));
        expectPartial("the DPI round trip");
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: each whole-frame reason counts once, the next change is partial, and nothing loops");
}

void TestPartialPresentManyClipDependentDrawingsKeepRegionFrames()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const size_t surfaces : {5u, 6u, 16u, 64u})
        {
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
            DxUi::WindowHost& host   = window.Host();
            DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(true);
            theme.reducedMotion      = true;
            theme.overlayMaterial    = DxUi::OverlayMaterial::Solid;
            host.SetTheme(theme);
            PlaceAt96Dpi(window, SIZE{800, 480});
            auto root = std::make_unique<DxUi::Panel>();
            std::vector<ShadowedSurface*> placed;
            for (size_t index = 0u; index < surfaces; ++index)
            {
                auto* surface     = root->AddChild<ShadowedSurface>();
                surface->material = DxUi::ResolveMenuPopupMaterialForTest(theme);
                const float x     = 16.0f + static_cast<float>(index % 8u) * 46.0f;
                const float y     = 16.0f + static_cast<float>(index / 8u) * 46.0f;
                surface->SetBounds(D2D1::RectF(x, y, x + 24.0f, y + 16.0f));
                placed.push_back(surface);
            }
            auto* farMarker = root->AddChild<Marker>();
            farMarker->SetBounds(D2D1::RectF(740.0f, 420.0f, 760.0f, 440.0f));
            auto* nearMarker = root->AddChild<Marker>();
            nearMarker->SetBounds(D2D1::RectF(12.0f, 12.0f, 20.0f, 20.0f)); // on the first surface's shadow
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 800.0f, 480.0f));
            host.SetRoot(std::move(root));
            window.PumpMessages();
            for (int frame = 0; frame < 2; ++frame)
            {
                host.Invalidate();
                PumpFrames(window);
            }
            PumpFrames(window);
            uint64_t partial = 0u, presents = 0u, merges = 0u;
            for (int change = 0; change < 3; ++change)
            {
                const DxUi::Detail::WorkCounterScope scope;
                farMarker->Repaint(host);
                PumpFrames(window);
                const auto work = scope.Delta();
                partial += work.frame.presentsPartial;
                presents += work.frame.presents;
            }
            {
                const DxUi::Detail::WorkCounterScope scope;
                host.Invalidate();
                PumpFrames(window);
                merges = scope.Delta().frame.clipDependentMerges;
            }
            uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
            DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
            DxUi::Detail::WorkCounters nearWork{};
            {
                const DxUi::Detail::WorkCounterScope scope;
                nearMarker->Repaint(host);
                PumpFrames(window);
                nearWork = scope.Delta();
            }
            uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
            DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
            const std::string presented = PresentedAgainstWholeDraw(window, false);
            std::cout << std::format("    [W4.9] {} clip-dependent drawings ({} merged per whole frame): 3 far changes -> {} presents, {} partial; a "
                                     "rectangle on a merged extent -> {} partial, {} px, {} verified, {} differ; presented image {}\n",
                                     surfaces,
                                     merges,
                                     presents,
                                     partial,
                                     nearWork.frame.presentsPartial,
                                     nearWork.frame.presentPixels,
                                     verifiedAfter - verifiedBefore,
                                     mismatchesAfter - mismatchesBefore,
                                     presented.empty() ? "current" : presented);
            if (presents != 3u || partial != 3u)
                failures.push_back(std::format("{} drawings: 3 far changes gave {} presents, {} partial", surfaces, presents, partial));
            if (surfaces > 16u && merges == 0u)
                failures.push_back(std::format("{} drawings: none was merged", surfaces));
            if (nearWork.frame.presentsPartial != 1u || verifiedAfter != verifiedBefore + 1u || mismatchesAfter != mismatchesBefore)
                failures.push_back(std::format("{} drawings: the rectangle on a merged extent is not one verified region frame", surfaces));
            if (! presented.empty())
                failures.push_back(std::format("{} drawings: presented image: {}", surfaces, presented));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: however many clip-dependent drawings, a change far from them stays a region frame and one that meets them is exact");
}

namespace
{
// Plain text rows: no animated cell, no checkbox, no tooltip (every caption fits its cell).
class HoverRowsModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 40u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 3u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        return DxUi::GridColumnDesc{.id = std::to_wstring(column), .title = std::format(L"Column {}", column), .widthDip = 140.0f};
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        cell.text = std::format(L"R{} C{}", row, column);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id < 40u ? std::optional<size_t>(static_cast<size_t>(id)) : std::nullopt;
    }
};
} // namespace

void TestPartialPresentGridHoverRegionFrames()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
        DxUi::WindowHost& host   = window.Host();
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = true;
        theme.overlayMaterial    = DxUi::OverlayMaterial::Solid;
        theme.scrollEdgeFadeDip  = 0.0f; // no clip-dependent fade turns a region frame whole
        host.SetTheme(theme);
        // Shown off-screen without activation, and first presented whole, as the other region-frame probes are.
        PlaceAt96Dpi(window, SIZE{480, 320});
        HoverRowsModel model;
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(10.0f, 10.0f, 470.0f, 310.0f));
        grid->SetModel(&model);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 480.0f, 320.0f));
        host.SetRoot(std::move(root));
        window.PumpMessages();
        for (int frame = 0; frame < 2; ++frame)
        {
            host.Invalidate();
            PumpFrames(window);
        }
        PumpFrames(window);
        const auto moveTo = [&](size_t row)
        {
            const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, 1u);
            Require(cell.has_value(), "the hovered cell is visible");
            // The move goes to the window's own procedure, never through the real pointer. The host then asks Windows to track
            // the mouse's leave (TrackMouseEvent); the real pointer is not over this off-screen window, so Windows queues a
            // WM_MOUSELEAVE at once, which would end the hover before its frame (the earlier attempt's 0 partial presents). The
            // emulated pointer stays over the window: that queued leave is removed, not dispatched.
            SendMessageW(
                window.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(std::lround((cell->left + cell->right) * 0.5f), std::lround((cell->top + cell->bottom) * 0.5f)));
            MSG leave{};
            while (PeekMessageW(&leave, window.Hwnd(), WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE) != FALSE)
            {
            }
            // W3.7: the paced window holds the move for its next frame (no credit yet), and PumpFrames waits only for an update
            // region or a deferred paint: a credit is taken until the move is dispatched, then its frame is pumped.
            for (int round = 0; round < 32 && host.DebugGetFramePacerStateForTest().pointerMovePending; ++round)
            {
                Require(AwaitFrameCreditForTest(host), "a credit for the pointer move's frame");
                window.PumpMessages();
            }
            Require(! host.DebugGetFramePacerStateForTest().pointerMovePending, "the pointer move is dispatched");
            PumpFrames(window);
        };
        moveTo(2u);
        uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
        DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
        constexpr size_t kMoves = 6u;
        for (size_t row = 2u; row < 2u + kMoves; ++row)
        {
            const std::optional<D2D1_RECT_F> left = grid->GetVisibleRowRect(row), entered = grid->GetVisibleRowRect(row + 1u);
            Require(left.has_value() && entered.has_value(), "the rows concerned are visible");
            const DxUi::Detail::WorkCounterScope scope;
            moveTo(row + 1u);
            const auto work = scope.Delta();
            // The two rows' rectangles at 96 DPI, each pixel row they touch, across the Grid's width.
            const uint64_t rowsPx = static_cast<uint64_t>(std::ceil(entered->bottom) - std::floor(left->top));
            const uint64_t bound  = rowsPx * static_cast<uint64_t>(std::ceil(grid->GetBounds().right) - std::floor(grid->GetBounds().left));
            std::cout << std::format("    [W10.1] Grid hover row {} to {}: {} presents, {} partial, {} px (two rows: {} px), hovered row {}\n",
                                     row,
                                     row + 1u,
                                     work.frame.presents,
                                     work.frame.presentsPartial,
                                     work.frame.presentPixels,
                                     bound,
                                     grid->DebugGetHoveredRow() ? std::to_string(*grid->DebugGetHoveredRow()) : std::string("none"));
            if (grid->DebugGetHoveredRow() != std::optional<size_t>(row + 1u))
                failures.push_back(std::format("move to row {}: the Grid does not hover it", row + 1u));
            if (work.frame.presents != 1u || work.frame.presentsPartial != 1u)
                failures.push_back(
                    std::format("move to row {}: {} presents, {} partial (one partial expected)", row + 1u, work.frame.presents, work.frame.presentsPartial));
            if (work.frame.presentPixels == 0u || work.frame.presentPixels > bound)
                failures.push_back(std::format("move to row {}: {} px presented, the two rows hold {} px", row + 1u, work.frame.presentPixels, bound));
        }
        uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
        DxUi::Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
        const std::string presented = PresentedAgainstWholeDraw(window, false);
        std::cout << std::format("    [W10.1] Grid hover: {} frames verified, {} differ; presented image {}\n",
                                 verifiedAfter - verifiedBefore,
                                 mismatchesAfter - mismatchesBefore,
                                 presented.empty() ? "current" : presented);
        if (verifiedAfter < verifiedBefore + kMoves || mismatchesAfter != mismatchesBefore)
            failures.push_back(
                std::format("{} hover frames verified ({} expected), {} differ", verifiedAfter - verifiedBefore, kMoves, mismatchesAfter - mismatchesBefore));
        if (! presented.empty())
            failures.push_back(std::format("presented image: {}", presented));
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W10.1: a Grid's hover moves on a window host present region frames of the rows concerned, verified exact");
}

void TestPartialPresentWholeFrameRequirementRaisedDuringAPaintSurvives()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
        DxUi::WindowHost& host = window.Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        host.SetTheme(theme);
        PlaceAt96Dpi(window, SIZE{240, 160});
        auto root   = std::make_unique<DxUi::Panel>();
        auto* shows = root->AddChild<ShowDuringPaint>();
        shows->SetBounds(D2D1::RectF(10.0f, 10.0f, 40.0f, 40.0f));
        shows->hwnd = window.Hwnd();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
        host.SetRoot(std::move(root));
        window.PumpMessages();
        PumpFrames(window);
        // The frame that paints the show: a region frame (only the control repaints).
        DxUi::Detail::WorkCounters during{};
        {
            const DxUi::Detail::WorkCounterScope scope;
            shows->armed = true;
            shows->Repaint(host);
            Require(AwaitFrameCreditForTest(host), "a credit for the frame");
            static_cast<void>(UpdateWindow(window.Hwnd()));
            during = scope.Delta();
        }
        Require(shows->delivered == 1, "the show was delivered while the frame painted");
        // The next frame: whole, for the show.
        DxUi::Detail::WorkCounters next{};
        {
            const DxUi::Detail::WorkCounterScope scope;
            PumpFrames(window);
            next = scope.Delta();
        }
        std::cout << std::format("    [W4.9] show during a paint: that frame {} present(s), {} partial; next frames {} present(s), {} partial, whole for the "
                                 "show {}, for the region {}\n",
                                 during.frame.presents,
                                 during.frame.presentsPartial,
                                 next.frame.presents,
                                 next.frame.presentsPartial,
                                 next.frame.wholeFramesShown,
                                 next.frame.wholeFramesRegion);
        if (during.frame.presentsPartial != 1u)
            failures.push_back("the frame that painted the show was not a region frame");
        if (next.frame.presents != 1u || next.frame.presentsPartial != 0u || next.frame.wholeFramesShown != 1u)
            failures.push_back("the frame after it was not one whole frame counted under the show");
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a whole-frame requirement raised while a frame paints is the next frame's");
}

void TestPartialPresentTransparentContentInCompositionMode()
{
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const FailingVerifier verifier;
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        AttachedHostWindow window(DxUi::WindowHost::PresentationMode::CompositionSwapChain, true);
        DxUi::WindowHost& host = window.Host();
        auto theme             = host.GetTheme();
        theme.reducedMotion    = true;
        host.SetTheme(theme);
        PlaceAt96Dpi(window, SIZE{240, 160});
        auto root   = std::make_unique<DxUi::Panel>();
        auto* scene = root->AddChild<TranslucentScene>();
        scene->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
        host.SetRoot(std::move(root));
        window.PumpMessages();
        PumpFrames(window);
        // Rectangles over opaque, translucent and transparent content.
        for (size_t patch = 0u; patch < kPatchRects.size(); ++patch)
        {
            const RECT& rect = kPatchRects[patch];
            ++scene->generations[patch]; // the test's rectangle is the change's whole extent (DebugRenderDirtyRectForTest adds it)
            Require(AwaitFrameCreditForTest(host), "a credit for the region frame");
            DxUi::WindowHostBitmapCapture prePresent;
            const DxUi::Detail::WorkCounterScope scope;
            Require(host.DebugRenderDirtyRectForTest(rect, prePresent), "the region frame renders with a pre-present read");
            if (scope.Delta().frame.presentsPartial != 1u)
            {
                failures.push_back(std::format("rectangle [{},{},{},{}) is not one region frame", rect.left, rect.top, rect.right, rect.bottom));
                continue;
            }
            DxUi::WindowHostBitmapCapture reference;
            Require(DxUi::Detail::GetLastWindowFrameReferenceForTest(window.Hwnd(), reference), "the verifier checked the region frame");
            size_t differing = 0u, transparent = 0u, translucent = 0u;
            for (LONG y = rect.top; y < rect.bottom; ++y)
                for (LONG x = rect.left; x < rect.right; ++x)
                {
                    const size_t offset = (static_cast<size_t>(y) * reference.widthPx + static_cast<size_t>(x)) * 4u;
                    differing += std::memcmp(&prePresent.bgraPixels[offset], &reference.bgraPixels[offset], 4u) != 0 ? 1u : 0u;
                    const uint8_t alpha = prePresent.bgraPixels[offset + 3u];
                    transparent += alpha == 0u ? 1u : 0u;
                    translucent += alpha != 0u && alpha != 255u ? 1u : 0u;
                }
            const std::string presented = PresentedAgainstWholeDraw(window, true);
            std::cout << std::format("    [W4.9] composition, rectangle [{},{},{},{}): back buffer {} pixels differ from the whole frame ({} transparent, {} "
                                     "translucent); presented image {}\n",
                                     rect.left,
                                     rect.top,
                                     rect.right,
                                     rect.bottom,
                                     differing,
                                     transparent,
                                     translucent,
                                     presented.empty() ? "current" : presented);
            if (differing != 0u)
                failures.push_back(std::format("rectangle [{},{},{},{}): the back buffer differs from the whole frame in {} pixels",
                                               rect.left,
                                               rect.top,
                                               rect.right,
                                               rect.bottom,
                                               differing));
            if (! presented.empty())
                failures.push_back(std::format("rectangle [{},{},{},{}): presented image: {}", rect.left, rect.top, rect.right, rect.bottom, presented));
            if (rect.bottom == 160 && transparent == 0u)
                failures.push_back("the rectangle over nothing holds no transparent pixel (it was not cleared to transparent)");
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: in composition mode a region rectangle over transparent content gives the whole frame's pixels");
}

void TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle()
{
    using namespace PerformanceFixtures;
    std::vector<std::string> failures;
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        struct Case final
        {
            const char* name;
            const Definition* definition;
            const Variant* variant;
        };
        const std::array<Case, 2u> cases{Case{"FX5", &Fx5::kDefinition, &Fx5::kVariants[0]}, Case{"FX12 form-10k", &Fx12::kDefinition, &Fx12::kVariants[3]}};
        for (const Case& each : cases)
        {
            AttachedHostWindow window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true);
            DxUi::WindowHost& host = window.Host();
            window.AllowOuterSizeBeyondDesktop(SIZE{4096, 4096});
            auto theme          = host.GetTheme();
            theme.reducedMotion = true;
            host.SetTheme(theme);
            IdlePort port;
            Context context{Host::Window, *each.variant, host, port};
            const std::unique_ptr<Scenario> scene = each.definition->create();
            RequireSucceeded(scene->Build(context), "the fixture builds on the window host");
            PlaceAt96Dpi(window, SIZE{LONG(each.variant->width), LONG(each.variant->height)});
            auto* root = dynamic_cast<DxUi::Panel*>(host.GetRoot());
            Require(root != nullptr, "the fixture's root is a Panel");
            // Eight markers scattered over the view: invalidated together, one region frame of 8 small rectangles.
            std::array<Marker*, 8u> markers{};
            const float w = static_cast<float>(each.variant->width), h = static_cast<float>(each.variant->height);
            for (size_t index = 0u; index < markers.size(); ++index)
            {
                markers[index] = root->AddChild<Marker>();
                const float x  = w * (0.05f + 0.115f * static_cast<float>(index));
                const float y  = h * (0.1f + 0.1f * static_cast<float>(index % 4u) + 0.35f * static_cast<float>(index / 4u));
                markers[index]->SetBounds(D2D1::RectF(x, y, x + 12.0f, y + 12.0f));
            }
            window.PumpMessages();
            for (int frame = 0; frame < 3; ++frame)
            {
                host.Invalidate();
                PumpFrames(window);
            }
            FrameCost whole{}, region{};
            {
                const DxUi::Detail::WorkCounterScope scope;
                host.Invalidate();
                PumpFrames(window);
                whole = CostOf(scope.Delta());
            }
            {
                const DxUi::Detail::WorkCounterScope scope;
                for (const Marker* marker : markers)
                    marker->Repaint(host);
                PumpFrames(window);
                region = CostOf(scope.Delta());
            }
            std::cout << std::format("    [W4.9] {}: whole frame: {} paint executions, {} controls visited, {} draw calls; region frame of {} rectangle(s) "
                                     "({} partial): {} paint executions, {} controls visited, {} draw calls\n",
                                     each.name,
                                     whole.paintExecutions,
                                     whole.treeVisits,
                                     whole.drawCalls,
                                     region.rects,
                                     region.presentsPartial,
                                     region.paintExecutions,
                                     region.treeVisits,
                                     region.drawCalls);
            // Each rectangle walks the tree again: no more than 8 whole walks, and no more Paint executions than the whole frame.
            // Which frame is faster is not judged here.
            if (region.presentsPartial != 1u || region.rects != markers.size())
                failures.push_back(std::format("{}: the markers' frame is not one region frame of 8 rectangles", each.name));
            if (region.treeVisits > markers.size() * whole.treeVisits || region.paintExecutions > whole.paintExecutions)
                failures.push_back(std::format("{}: the region frame walks more than once per rectangle or paints more than the whole frame", each.name));
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the presented-image capture needs an interactive desktop compositor");
        return;
    }
    ReportFailures(failures, "W4.9: a region frame of 8 scattered rectangles walks the tree once per rectangle and paints no more than a whole frame");
}

namespace
{
// Paints a filled square; armed, its next paint, and only that one, adds a mark inside its bounds. In a region frame the frame
// then differs from its reference paint, and a repaint agrees with a fresh reference: a difference gone after one repaint, the
// kind a paint that changes what its next paint draws makes.
class DiffersOnce final : public DxUi::Control
{
public:
    DiffersOnce() noexcept
    {
        DeclarePaintOverhang();
    }
    ~DiffersOnce() override                    = default;
    DiffersOnce(const DiffersOnce&)            = delete;
    DiffersOnce& operator=(const DiffersOnce&) = delete;
    DiffersOnce(DiffersOnce&&)                 = delete;
    DiffersOnce& operator=(DiffersOnce&&)      = delete;
    mutable bool armed                         = false;
    void Paint(DxUi::ControlHost& host) const override
    {
        const D2D1_RECT_F bounds = GetBounds();
        FillAliased(host, bounds, ToColor(0x3080C0u));
        if (std::exchange(armed, false))
            FillAliased(host, D2D1::RectF(bounds.left + 4.0f, bounds.top + 4.0f, bounds.left + 10.0f, bounds.top + 10.0f), ToColor(0xFF00FFu));
    }
    void Repaint(DxUi::ControlHost& host) const
    {
        Invalidate(host);
    }
};

// The mark's pixel (26,26) in premultiplied BGRA (the bounds start at 20,20; the mark is opaque magenta).
[[nodiscard]] bool ShowsMark(const std::vector<uint8_t>& bgra, UINT widthPx) noexcept
{
    const size_t offset = (static_cast<size_t>(26u) * widthPx + 26u) * 4u;
    return offset + 4u <= bgra.size() && bgra[offset] == 0xFFu && bgra[offset + 1u] == 0x00u && bgra[offset + 2u] == 0xFFu;
}
} // namespace

void TestPartialPresentVerifierFailsADifferenceGoneAfterOneRepaint()
{
    std::vector<std::string> failures;
    const auto check = [&](const char* where, uint64_t transients, bool markShown)
    {
        const auto& gone    = FrameVerifier::Collecting::Transients();
        const auto& reports = FrameVerifier::Collecting::Reports();
        std::cout << std::format("    [W4.9] {}: {} difference(s) gone after one repaint, {} mismatch report(s); the frame as drawn {}\n",
                                 where,
                                 transients,
                                 reports.size(),
                                 markShown ? "is what the host presents" : "is NOT what the host presents");
        for (const std::string& report : gone)
            std::cout << std::format("    [W4.9] {}: verifier: {}\n", where, report);
        if (transients != 1u || gone.size() != 1u || ! reports.empty())
            failures.push_back(std::format("{}: {} differences gone after a repaint ({} collected) and {} mismatch reports; expected 1, 1 and 0",
                                           where,
                                           transients,
                                           gone.size(),
                                           reports.size()));
        else if (gone.front().find("a difference gone after one repaint") == std::string::npos || gone.front().find("font face") == std::string::npos)
            failures.push_back(std::format("{}: the report does not say what it is and its known causes: {}", where, gone.front()));
        // The repaint went into a scratch copy: the host presents the frame as it drew it, mark and all, as without the verifier.
        if (! markShown)
            failures.push_back(std::format("{}: the verifier changed what the frame presents", where));
    };
    // The window host, both presentation modes.
    const bool ran = RunOnProbeThread([&]
    {
        const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
        Require(awareness.Applied(), "per-monitor DPI aware");
        for (const auto mode : kModes)
        {
            const char* const where = mode == DxUi::WindowHost::PresentationMode::CompositionSwapChain ? "window composition" : "window hwnd";
            AttachedHostWindow window(mode, true);
            DxUi::WindowHost& host = window.Host();
            PlaceAt96Dpi(window, SIZE{240, 160});
            auto root   = std::make_unique<DxUi::Panel>();
            auto* once  = root->AddChild<DiffersOnce>();
            auto* other = root->AddChild<Marker>();
            root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
            once->SetBounds(D2D1::RectF(20.0f, 20.0f, 60.0f, 60.0f));
            other->SetBounds(D2D1::RectF(200.0f, 140.0f, 210.0f, 150.0f));
            host.SetRoot(std::move(root));
            window.PumpMessages();
            PumpFrames(window);
            const FrameVerifier::Collecting verifier;
            host.Invalidate(); // a whole frame read by the verifier: the presented image is known
            PumpFrames(window);
            const uint64_t before = DxUi::Detail::GetPaintRegionTransientsForTest();
            const DxUi::Detail::WorkCounterScope scope;
            once->armed = true;
            once->Repaint(host);
            PumpFrames(window);
            if (scope.Delta().frame.presentsPartial != 1u)
                failures.push_back(std::format("{}: the armed paint was not one region frame", where));
            // Read without a capture (a capture paints, and would draw the square without its mark).
            PresentedWindowImage shown;
            const auto status = DxUi::TestSupport::WaitForPresentedFrame(
                window.Hwnd(), [](const PresentedWindowImage& image) { return ShowsMark(image.bgraPixels, image.widthPx); }, shown, kBackdrop);
            check(where, DxUi::Detail::GetPaintRegionTransientsForTest() - before, status == PresentedCaptureStatus::Captured);
        }
    });
    if (! ran)
    {
        SkipDxUiTest("the window frame verifier needs an interactive desktop compositor");
        return;
    }
    // The embedded host.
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
        auto* once  = root->AddChild<DiffersOnce>();
        auto* other = root->AddChild<Marker>();
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f));
        once->SetBounds(D2D1::RectF(20.0f, 20.0f, 60.0f, 60.0f));
        other->SetBounds(D2D1::RectF(200.0f, 140.0f, 210.0f, 150.0f));
        view.Controls().SetRoot(std::move(root));
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "the first preparation");
        const FrameVerifier::Collecting verifier;
        const uint64_t before = DxUi::Detail::GetPaintRegionTransientsForTest();
        const DxUi::Detail::WorkCounterScope scope;
        once->armed = true;
        once->Repaint(view.Controls());
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "the armed preparation");
        if (scope.Delta().frame.paintRegionRects == 0u)
            failures.push_back("embedded: the armed paint was not a region frame");
        DxUi::WindowHostBitmapCapture surface;
        RequireSucceeded(view.DebugReadSurfaceForTest(surface), "the view's surface reads");
        check("embedded", DxUi::Detail::GetPaintRegionTransientsForTest() - before, ShowsMark(surface.bgraPixels, surface.widthPx));
        view.Detach();
    }
    ReportFailures(failures, "W4.9: a difference gone after one repaint is reported on both hosts, apart from mismatches, and changes nothing presented");
}
