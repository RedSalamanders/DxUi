#include "Controls.Tests.IncrementalParity.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.DxUiTestMovedControls.h"
#include "Controls/DxUi.PageTransition.h"
#include "Controls/DxUi.RetainedCaches.h"
#include "Controls/DxUi.RichLayoutOptions.h"
#include "Controls/DxUi.RichSemanticGeometry.h"
#include "Support.Tests.ComboBoxPopupLayout.h"
#include "Support.Tests.CrispGeometry.h"
#include "Support.Tests.IncrementalParity.h"

// After the two above (W5.13 M1, shared with the embedded suite).
#include "Embedded.Tests.CrispMotion.h"
#include "Support.Tests.LayoutScopes.h"
#include "Support.Tests.PageTransitions.h"
#include "Support.Tests.PaintRegions.h"
#include "Support.Tests.PointerContacts.h"
#include "Support.Tests.RenderEffects.h"
#include "Support.Tests.RenderEffectsInput.h"
#include "Support.Tests.TextFieldPaint.h"
#include "Support.Tests.UnseenMotion.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/Trace.h"
// Scenarios are never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
#include "Embedded.Tests.PerformanceFixtureFx10.h"
#include "Embedded.Tests.PerformanceFixtureFx12.h"
#pragma warning(pop)

#include <windowsx.h>

// The incremental-versus-fresh oracle on the native window host, WARP, HwndSwapChain, hidden window (no activation).
//
// What the native side reads today: the back buffer of a full frame (DebugCaptureBitmap renders the whole window and
// copies the back buffer before Present). Every native frame is a full frame today, because every control invalidation is
// full-window, so this covers what the host presents now. It does NOT read a presented image: a partial frame (W4.6/W4.9)
// leaves pixels outside its dirty rectangle in the back buffer that are two frames old until Present1 copies them, so a
// back-buffer read after a partial frame proves nothing. ReadNativeFrame is the seam: W0.6 replaces it with a non-activating
// capture of the presented, composed window, and partial-frame scripts must use that reader.
namespace
{
using namespace DxUi;
using namespace IncrementalParity;

constexpr D2D1_SIZE_F kSceneDip{660.0f, 480.0f};
constexpr uint64_t kClockStartMs = 1'000'000u;

// W0.6 seam: the native frame reader. Today: a full-frame back-buffer read (see above).
[[nodiscard]] bool ReadNativeFrame(WindowHost& host, WindowHostBitmapCapture& capture)
{
    return host.DebugCaptureBitmap(capture, true);
}

struct NativeParityScene final
{
    // The window is attached on WARP, where the tail of a retained popup shadow differs by one level (W5.12): exempted
    // only for a script that declares it too and names its open surface (ParityKnownDifference).
    static constexpr bool kForceWarp            = true;
    static constexpr uint32_t kKnownDifferences = kForceWarp ? kWarpRetainedPopupShadowTail : kNoKnownDifference;
    static constexpr bool kCrossStepCapture     = false;
    AttachedHostWindow window{WindowHost::PresentationMode::HwndSwapChain, kForceWarp};
    std::array<Control*, kParitySlots> slots{};
    std::vector<std::shared_ptr<void>> models;
    bool dragging  = false;
    uint64_t clock = kClockStartMs;

    NativeParityScene()
    {
        DxUiTestMoved::ConfigureHostPlace(window, 96u, false, Density::Standard, kSceneDip);
        Host().DebugSetAnimationClockForTest(clock);
        // A capture pumps both scenes' windows: their dispatcher wakes must tick at the scene's clock, never at real time, or a
        // script with motion on (unseen-motion) would see each scene advanced by whatever the pumps happened to deliver.
        Host().DebugSetAnimationClockOwnsWakesForTest(true);
    }
    ~NativeParityScene()
    {
        Host().DebugSetAnimationClockOwnsWakesForTest(false);
        Host().DebugSetAnimationClockForTest(std::nullopt);
    }
    NativeParityScene(const NativeParityScene&)            = delete;
    NativeParityScene& operator=(const NativeParityScene&) = delete;

    [[nodiscard]] ControlHost& Host() noexcept
    {
        return window.Host();
    }
    void SetRoot(std::unique_ptr<Control> root)
    {
        Host().SetRoot(std::move(root));
    }
    [[nodiscard]] POINT ToPixels(D2D1_POINT_2F dip)
    {
        return {static_cast<LONG>(std::lround(Host().DipsToPixels(dip.x))), static_cast<LONG>(std::lround(Host().DipsToPixels(dip.y)))};
    }
    void Pointer(ParityPointer kind, D2D1_POINT_2F dip, float wheelDelta = 0.0f)
    {
        POINT px         = ToPixels(dip);
        const LPARAM at  = MAKELPARAM(px.x, px.y);
        const HWND hwnd  = window.Hwnd();
        const WPARAM btn = dragging ? MK_LBUTTON : 0u;
        switch (kind)
        {
            case ParityPointer::Move: SendMessageW(hwnd, WM_MOUSEMOVE, btn, at); break;
            case ParityPointer::Down: SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at); break;
            case ParityPointer::Up: SendMessageW(hwnd, WM_LBUTTONUP, 0u, at); break;
            case ParityPointer::Wheel:
                ClientToScreen(hwnd, &px);
                SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0u, static_cast<short>(wheelDelta)), MAKELPARAM(px.x, px.y));
                break;
            case ParityPointer::Leave: SendMessageW(hwnd, WM_MOUSELEAVE, 0u, 0); break;
        }
        DispatchSystemLeave();
    }
    // A move makes the host call TrackMouseEvent; the real cursor is never over this off-screen window, so Windows posts a
    // WM_MOUSELEAVE. It belongs to the step that moved: dispatched now, not by whichever later pump reaches it first (a
    // capture's pump stops at its time bound, so under load one scene would show a hover the other had lost).
    void DispatchSystemLeave()
    {
        MSG leave{};
        while (PeekMessageW(&leave, window.Hwnd(), WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE) != FALSE)
            static_cast<void>(DispatchQueuedMessageForTest(leave));
    }
    void Key(UINT virtualKey)
    {
        SendMessageW(window.Hwnd(), WM_KEYDOWN, virtualKey, 1);
        SendMessageW(window.Hwnd(), WM_KEYUP, virtualKey, static_cast<LPARAM>(0xC0000001u));
    }
    void Character(wchar_t character)
    {
        SendMessageW(window.Hwnd(), WM_CHAR, character, 1);
    }
    void SetDpi(UINT dpi)
    {
        DxUiTestMoved::ConfigureHostPlace(window, dpi, Host().GetTheme().dark, Density::Standard, kSceneDip);
        // ConfigureHostPlace applies its own theme; restore the scene's pinned one.
        Host().SetTheme(ParityTheme(Host().GetTheme().dark));
    }
    // W3.4's script ticks motion, which a hidden host holds: its window is shown, off screen and without activation.
    void ShowWithoutActivation()
    {
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages(50u);
    }
    void Advance(uint64_t milliseconds)
    {
        clock += milliseconds;
        Host().DebugSetAnimationClockForTest(clock);
        static_cast<void>(Host().DebugAnimationTickForTest(clock));
    }
    // W5.3: the clock moves on and the next frame paints outside a wake (an exposure, input that repaints): the capture after
    // this step does not pump, so no wake ticks at the new time before it paints.
    bool paintOutsideWake = false;
    void MoveClockWithoutTick(uint64_t milliseconds) noexcept
    {
        clock += milliseconds;
        Host().DebugSetAnimationClockForTest(clock);
        paintOutsideWake = true;
    }
    [[nodiscard]] ParityFrame Capture(bool fresh)
    {
        if (fresh)
        {
            Host().DebugDropRetainedStateForTest();
            std::vector<RetainedCacheCount> counts;
            RetainedCacheAccess::Count(Host(), counts);
            RequireRetainedCachesEmpty(counts, "native drop");
        }
        // The pump delivers the host's own wake, which ticks motion that became seen: a negative control without the catch-up
        // before paint (W3.4) reads the frame without it, or the wake would stand in for the catch-up.
        if (! Detail::IsMotionCatchUpDisabledForTest() && ! std::exchange(paintOutsideWake, false))
            window.PumpMessages(50u);
        WindowHostBitmapCapture capture;
        bool read = false;
        for (int attempt = 0; attempt < 64 && ! read; ++attempt)
        {
            read = ReadNativeFrame(Host(), capture);
            if (! read)
                window.PumpMessages(10u);
        }
        Require(read, "the native parity frame is read");
        ParityFrame frame;
        frame.widthPx  = capture.widthPx;
        frame.heightPx = capture.heightPx;
        frame.dpi      = Host().GetDpi();
        frame.bgra     = std::move(capture.bgraPixels);
        frame.controls = CollectControls(Host());
        wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
        provider.attach(Host().DebugCreateAccessibilityProvider());
        Require(provider != nullptr, "the parity window exposes its accessibility provider");
        frame.uia = DescribeUia(provider.get());
        return frame;
    }
};

[[nodiscard]] std::unique_ptr<NativeParityScene> MakeNativeScene()
{
    return std::make_unique<NativeParityScene>();
}

constexpr std::string_view kReplay = "DxUi.ControlTests.exe --suite=Rendering --test=<the test named above>";

void TestNativeIncrementalParityLayout()
{
    RunParityScript(LayoutScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

void TestNativeIncrementalParityInteraction()
{
    RunParityScript(InteractionScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

void TestNativeIncrementalParityRich()
{
    RunParityScript(RichScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

void TestNativeIncrementalParityRichBlocks()
{
    RunParityScript(RichBlocksScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W7.6: line number and badge layouts carried across edits against a fresh preparation that builds every layout: pixels equal
// at 96, 120 and 144 DPI, with theme, font size, width and scroll steps.
void TestNativeIncrementalParityRichCodeBlocks()
{
    RunParityScript(RichCodeBlocksScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W7.5: Subtle table measurements carried across edits and width steps against a fresh preparation that measures every
// cell: pixels equal at 96, 120 and 144 DPI, with theme, zoom, width, prose and cell steps.
void TestNativeIncrementalParityRichTables()
{
    RunParityScript(RichTablesScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W2.3: formulas, diagrams, raster images and SVG rasters carried across edits against a fresh preparation of every object.
// W7.3: position-independent v0 chunks against a fresh preparation with the same chunking, Source and multiplier.
void TestNativeIncrementalParityRichChunks()
{
    DxUi::RichText::Detail::testRichRecordChunkPlan = true;
    const auto stopRecording                        = wil::scope_exit([]() noexcept { DxUi::RichText::Detail::testRichRecordChunkPlan = false; });
    RunParityScript(RichChunksScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    RunParityScript(RichChunksMultiplierScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W7.3 negative control: every chunk after the first placed one DIP off in the incremental scene must differ.
void TestNativeIncrementalParityRichChunksDetectsAWrongOffset()
{
    DxUi::RichText::Detail::testRichRecordChunkPlan  = true;
    DxUi::RichText::Detail::testRichChunkOffsetError = 1.0f;
    const auto restore                               = wil::scope_exit([]() noexcept
    {
        DxUi::RichText::Detail::testRichRecordChunkPlan  = false;
        DxUi::RichText::Detail::testRichChunkOffsetError = 0.0f;
    });
    const std::string difference                     = RunParityScriptOnce(RichChunksScript<NativeParityScene>(), kRichChunksSeeds[0], MakeNativeScene);
    std::cout << "  native wrong-offset negative control: " << difference << '\n';
    Require(difference.find("pixels differ") != std::string::npos, "a chunk placed one DIP off differs from a fresh preparation of the same chunking");
}

void TestNativeIncrementalParityRichObjects()
{
    RunParityScript(RichObjectsScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W2.3 negative control: a deliberately wrong carry key (the formula source ignored) must show as a difference when the
// script edits inside a formula.
void TestNativeIncrementalParityRichObjectsDetectsAWrongCarry()
{
    DxUi::RichText::Detail::testRichMathCarryIgnoresSource = true;
    const auto restore                                     = wil::scope_exit([] { DxUi::RichText::Detail::testRichMathCarryIgnoresSource = false; });
    const std::string difference                           = RunParityScriptOnce(RichObjectsScript<NativeParityScene>(), kRichObjectsSeeds[0], MakeNativeScene);
    std::cout << "  native wrong-carry negative control: " << difference << '\n';
    Require(difference.starts_with("step 4 ") && difference.find("inside the first formula") != std::string::npos,
            "a formula carried under a wrong key differs from a fresh preparation at the edit inside it");
}

// W5.12: the one known difference the oracle exempts (kWarpRetainedPopupShadowTail) is narrow. On synthetic frames with an
// open surface of 40 x 40 DIP whose corners have a radius of 4 DIP, at 96 and at 192 DPI: pixels one level apart are
// exempted and reported next to each edge of the surface, in its rounded corners and up to the shadow's reach on each side,
// up to the pixel limit. The same difference fails on each edge and inside each corner of the surface, one pixel beyond the
// reach on each side, at two levels, on one pixel more than the limit, when it is not declared and without an open surface;
// and an exempted pixel difference hides no difference of the controls.
void TestParityShadowTailExemptionIsNarrow()
{
    struct Pixel
    {
        UINT x;
        UINT y;
    };
    struct Refused
    {
        Pixel at;
        const char* reason;
    };
    for (const UINT scale : {1u, 2u})
    {
        const UINT side  = 160u * scale;
        const auto frame = [&]
        {
            ParityFrame made;
            made.widthPx  = side;
            made.heightPx = side;
            made.dpi      = 96.0f * static_cast<float>(scale);
            made.bgra.assign(size_t{side} * side * 4u, uint8_t{0x80});
            return made;
        };
        const auto touch = [&](ParityFrame& made, Pixel at, int levels)
        { made.bgra[(size_t{at.y} * side + at.x) * 4u + 1u] = static_cast<uint8_t>(0x80 + levels); };
        const auto where = [&](Pixel at) { return std::format("({},{}) at scale {}", at.x, at.y, scale); };
        // The surface is (first,first)-(end,end); the shadow reaches 40 DIP further on each side: (reachFirst,reachFirst)-(reachEnd,reachEnd).
        const UINT first = 60u * scale, end = 100u * scale, reachFirst = 20u * scale, reachEnd = 140u * scale, middle = 80u * scale;
        const float radius              = 4.0f * static_cast<float>(scale);
        const D2D1_ROUNDED_RECT surface = D2D1::RoundedRect(
            D2D1::RectF(static_cast<float>(first), static_cast<float>(first), static_cast<float>(end), static_cast<float>(end)), radius, radius);
        // On the surface's first row, the last pixel whose centre is outside the rounded corner. At radius 4 the centre (1.5,0.5)
        // from the corner is 1.08 radii from the arc's centre and (2.5,0.5) is 0.95; at radius 8, (4.5,0.5) is 1.03 and
        // (5.5,0.5) is 0.99.
        const UINT corner       = scale == 1u ? 1u : 4u;
        const UINT last         = end - 1u;
        const Pixel accepted[]  = {{first - 1u, middle},
                                   {end, middle},
                                   {middle, first - 1u},
                                   {middle, end},
                                   {first, first},
                                   {first + corner, first},
                                   {last, first},
                                   {last - corner, first},
                                   {first, last},
                                   {first + corner, last},
                                   {last, last},
                                   {last - corner, last},
                                   {reachFirst, middle},
                                   {reachEnd - 1u, middle},
                                   {middle, reachFirst},
                                   {middle, reachEnd - 1u}};
        const Refused refused[] = {{{first, middle}, "on the open surface"},
                                   {{last, middle}, "on the open surface"},
                                   {{middle, first}, "on the open surface"},
                                   {{middle, last}, "on the open surface"},
                                   {{first + corner + 1u, first}, "on the open surface"},
                                   {{last - corner - 1u, first}, "on the open surface"},
                                   {{first + corner + 1u, last}, "on the open surface"},
                                   {{last - corner - 1u, last}, "on the open surface"},
                                   {{reachFirst - 1u, middle}, "beyond the shadow's reach"},
                                   {{reachEnd, middle}, "beyond the shadow's reach"},
                                   {{middle, reachFirst - 1u}, "beyond the shadow's reach"},
                                   {{middle, reachEnd}, "beyond the shadow's reach"}};
        const ParityFrame fresh = frame();
        const auto compare      = [&](const ParityFrame& incremental, uint32_t declared, const D2D1_ROUNDED_RECT* open, std::string& reported)
        { return FirstDifference(incremental, fresh, 0u, declared, &reported, open); };

        ParityFrame all = frame();
        for (const Pixel at : accepted)
        {
            touch(all, at, 1);
            ParityFrame one = frame();
            touch(one, at, 1);
            std::string reported;
            const std::string difference = compare(one, kWarpRetainedPopupShadowTail, &surface, reported);
            Require(difference.empty() && ! reported.empty(),
                    std::format("a shadow pixel one level apart is exempted, {}: [{}]", where(at), difference).c_str());
        }
        std::string together;
        const std::string none = compare(all, kWarpRetainedPopupShadowTail, &surface, together);
        Require(none.empty() && together.find("16 BGRA pixels differ by one level") == 0u,
                std::format("the sixteen shadow pixels are exempted and reported together: [{}] [{}]", none, together).c_str());
        std::cout << "  exempted: " << together << '\n';
        std::string silent;
        Require(compare(all, kNoKnownDifference, &surface, silent).find("16 BGRA pixels differ") == 0u && silent.empty(),
                "not declared: the shadow pixels fail");
        Require(compare(all, kWarpRetainedPopupShadowTail, nullptr, silent).find("no open surface") != std::string::npos && silent.empty(),
                "no open surface: the shadow pixels fail");
        {
            ParityFrame moved = all;
            moved.controls.push_back({"root", "Panel", D2D1::RectF(0.0f, 0.0f, 1.0f, 1.0f), true, true, false, false});
            ParityFrame freshWithControl = fresh;
            freshWithControl.controls.push_back({"root", "Panel", D2D1::RectF(0.0f, 0.0f, 2.0f, 1.0f), true, true, false, false});
            std::string exempted;
            const std::string controls = FirstDifference(moved, freshWithControl, 0u, kWarpRetainedPopupShadowTail, &exempted, &surface);
            Require(controls.find("control root") == 0u, std::format("an exempted pixel difference hides no control difference: [{}]", controls).c_str());
        }

        const auto fails = [&](const std::string& what, const char* reason, const auto& change)
        {
            ParityFrame incremental = frame();
            change(incremental);
            std::string reported;
            const std::string difference = compare(incremental, kWarpRetainedPopupShadowTail, &surface, reported);
            Require(reported.empty() && difference.find(reason) != std::string::npos, std::format("{}: [{}] [{}]", what, difference, reported).c_str());
        };
        for (const Refused& probe : refused)
            fails(std::format("a pixel {} fails, {}", probe.reason, where(probe.at)), probe.reason, [&](ParityFrame& made) { touch(made, probe.at, 1); });
        fails("two levels fail", "more than one level", [&](ParityFrame& made) { touch(made, accepted[0], 2); });
        // The limit: 128 pixels above the surface are exempted, one more is not, and one of 128 two levels apart is not.
        const auto block = [&](ParityFrame& made, UINT pixels)
        {
            for (UINT index = 0u; index < pixels; ++index)
                touch(made, {first + index % 16u, 30u * scale + index / 16u}, 1);
        };
        {
            ParityFrame limit = frame();
            block(limit, static_cast<UINT>(kWarpShadowTailMaxPixels));
            std::string reported;
            const std::string difference = compare(limit, kWarpRetainedPopupShadowTail, &surface, reported);
            Require(difference.empty() && reported.find("128 BGRA pixels differ by one level") == 0u,
                    std::format("as many pixels as the limit are exempted: [{}] [{}]", difference, reported).c_str());
        }
        fails("one pixel more than the limit fails", "too many pixels differ", [&](ParityFrame& made) {
            block(made, static_cast<UINT>(kWarpShadowTailMaxPixels) + 1u);
        });
        fails("the limit with one pixel two levels apart fails",
              "more than one level",
              [&](ParityFrame& made)
        {
            block(made, static_cast<UINT>(kWarpShadowTailMaxPixels));
            touch(made, {first + 15u, 30u * scale + 7u}, 2);
        });
    }
}

// W2.2: the ComboBox popup's retained widths and placement against a fresh measurement, on the window host (where the
// popup is painted into the host window as an overlay).
void TestNativeIncrementalParityComboPopup()
{
    RunParityScript(ComboBoxPopupLayoutTests::ComboPopupScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    // W5.12: an Acrylic list blurs the view's own surface; content changes behind it.
    RunParityScript(ComboBoxPopupLayoutTests::ComboBlurScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W2.7: the TextField's retained multiline layout, line metrics and single-line layout against a fresh layout, on the window
// host.
void TestNativeIncrementalParityTextField()
{
    RunParityScript(TextFieldPaintTests::TextFieldScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W4.10: the regions scripts on the window host, which still paints whole frames but culls children outside the window and
// the ScrollPanel viewports; a frame of the system's damage alone (DebugRenderDirtyRectForTest) culls against it.
void TestNativeIncrementalParityPaintRegions()
{
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::RegionScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    RunParityScript(PaintRegionScript::RegionDpiScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    // W4.7: blink flips between edits (the window host's flips still paint whole frames until W4.9 presents the region).
    RunParityScript(PaintRegionScript::CaretFlipScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  native regions oracle: " << work.frame.paintCulled << " children culled, " << work.frame.inkEscapes << " ink escapes\n";
    Require(work.frame.paintCulled > 0u, "W4.10: the native regions oracle compares frames that culled children");
}

// W10.1 slice E: the grid-hover scripts on the window host (whole frames, culled children).
void TestNativeIncrementalParityGridHover()
{
    RunParityScript(PaintRegionScript::GridHoverScript<96u, false, NativeParityScene>(), MakeNativeScene, "native 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<144u, false, NativeParityScene>(), MakeNativeScene, "native 144 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<144u, true, NativeParityScene>(), MakeNativeScene, "native 144 DPI", kReplay);
}

// W6.3: layout invalidation scopes on the window host. The negative control stops every queued measure invalidation at its
// control unchecked, as a wrong cutoff would: a Label that grew must then differ from the fresh layout.
void TestNativeIncrementalParityLayoutScopes()
{
    // Debug builds also compare every pruned preparation pass of both scenes with a whole layout.
    const bool previous  = DxUi::Detail::LayoutScopeVerificationEnabled();
    const bool verifying = DxUi::Detail::SetLayoutScopeVerificationForTest(true);
    const auto restore   = wil::scope_exit([previous] { static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(previous)); });
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(LayoutScopes::LayoutScopesScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    const auto work = scope.Delta();
    std::cout << "  native layout-scopes verification " << (verifying ? "on" : "not in this build") << ": " << work.layout.scopeVerifyMismatches
              << " mismatches\n";
    Require(work.layout.scopeVerifyMismatches == 0u, "W6.3: every pruned pass of the script equals a whole layout");
    std::cout << "  native layout-scopes: " << work.layout.measureCutoffs << " cutoffs, " << work.frame.treeVisitsPreparation << " preparation visits\n";
    Require(work.layout.measureCutoffs > 0u, "W6.3: the layout-scopes script compares frames after a cutoff");
}

void TestNativeIncrementalParityLayoutScopesDetectsAWrongCutoff()
{
    constexpr std::array<uint64_t, 1u> seed{0x06030F01u};
    const ParityScript<NativeParityScene> script{"wrong-cutoff",
                                                 seed,
                                                 1u,
                                                 &LayoutScopes::BuildLayoutScopesScene<NativeParityScene>,
                                                 [](NativeParityScene& scene, Rng&, size_t)
    {
        static_cast<Label*>(scene.slots[LayoutScopes::kLabelFirst + 1u])
            ->SetText(L"Row 1 with a caption long enough to push the button and the field to the trailing side");
    }};
    Require(RunParityScriptOnce(script, seed[0], MakeNativeScene).empty(), "W6.3: without the injection the growing Label renders identically");
    // The verification would lay the stale bound out again before the oracle reads it: off for the injected run.
    const bool verifying = DxUi::Detail::LayoutScopeVerificationEnabled();
    static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(false));
    DxUi::Detail::SetLayoutCutoffUncheckedForTest(true);
    const auto restore           = wil::scope_exit([verifying]
    {
        DxUi::Detail::SetLayoutCutoffUncheckedForTest(false);
        static_cast<void>(DxUi::Detail::SetLayoutScopeVerificationForTest(verifying));
    });
    const std::string difference = RunParityScriptOnce(script, seed[0], MakeNativeScene);
    std::cout << "  native wrong-cutoff negative control: " << difference << '\n';
    Require(difference.starts_with("step 1 ") && ! difference.empty(), "W6.3: an unchecked cutoff leaves a stale bound the oracle sees");
}

// W4.10 round 3 (X1): a PageHost's pages follow the culling rules of a panel's children on the window host, whose whole frames
// cull against the window: nothing below an undeclared page is culled, a declared page's child whose reach meets the window is
// painted, and a page transition in flight stays right. The fresh scene paints with culling off.
void TestNativeIncrementalParityPageHostCulling()
{
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::PageHostCullingScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    Require(scope.Delta().frame.paintCulled > 0u, "W4.10: the native page-host script compares frames that culled a child");
}

// W3.4: motion held while unseen (scrolled out, an unselected tab) against a fresh scene that ticked it every frame on the same
// clock: the first frame that shows it again is at its clock-correct state. Negative control: without the catch-up before
// paint, the incremental scene shows it one frame late and the oracle must see a difference.
// The negative control's subject is the script's test-only TickStampControl, held through the diagnostics seam: since W5.4 no
// library control paints state only its own Tick advances, so none of them can show a skipped catch-up (checked positively).
void TestNativeIncrementalParityUnseenMotion()
{
    const UnseenMotionScript::TickStampMotionRegistration registration;
    const DxUi::Detail::WorkCounterScope scope;
    const uint64_t cutsBefore = AttachedHostWindow::PacedWaitsCutForTest();
    RunParityScript(UnseenMotionScript::UnseenMotionScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    // Both scenes animate on every frame (the ProgressBars), so a pump returns at its bound, not on an empty queue, whenever a
    // frame takes longer than a refresh interval (the frame verifier in x64 ASan Debug): printed, not failed.
    std::cout << "  native unseen-motion oracle: " << work.frame.tickHeldUnseen << " held, " << work.frame.tickCatchUps << " caught up, "
              << (AttachedHostWindow::PacedWaitsCutForTest() - cutsBefore) << " paced waits stopped on their bound\n";
    Require(work.frame.tickHeldUnseen > 0u && work.frame.tickCatchUps > 0u, "W3.4: the native oracle compares frames that held and caught up motion");
    // The test-only subject is held and caught up like a library class: one seed with it against one without.
    const auto counted = [](auto script)
    {
        const DxUi::Detail::WorkCounterScope once;
        const std::string difference = RunParityScriptOnce(script, UnseenMotionScript::kUnseenMotionSeeds[0], MakeNativeScene);
        if (! difference.empty())
            std::cout << "  " << script.name << ": " << difference << '\n';
        Require(difference.empty(), "W3.4: the seed renders identically");
        return once.Delta().frame;
    };
    const auto withStamp    = counted(UnseenMotionScript::UnseenMotionScript<NativeParityScene, true>());
    const auto withoutStamp = counted(UnseenMotionScript::UnseenMotionScript<NativeParityScene, false>());
    std::cout << "  native unseen-motion test subject: held " << withStamp.tickHeldUnseen << " vs " << withoutStamp.tickHeldUnseen << ", caught up "
              << withStamp.tickCatchUps << " vs " << withoutStamp.tickCatchUps << " without it\n";
    Require(withStamp.tickHeldUnseen > withoutStamp.tickHeldUnseen && withStamp.tickCatchUps > withoutStamp.tickCatchUps,
            "W5.4: the test-only subject is held while unseen and caught up when shown again");
    DxUi::Detail::SetMotionCatchUpDisabledForTest(true);
    const auto restore = wil::scope_exit([]() noexcept { DxUi::Detail::SetMotionCatchUpDisabledForTest(false); });
    const std::string difference =
        RunParityScriptOnce(UnseenMotionScript::UnseenMotionScript<NativeParityScene>(), UnseenMotionScript::kUnseenMotionSeeds[0], MakeNativeScene);
    std::cout << "  native unseen-motion negative control: " << difference << '\n';
    Require(difference.find("pixels differ") != std::string::npos && difference.find("TickStampControl") != std::string::npos,
            "W3.4: motion shown one frame late differs from a scene that ticked it all along, at the test-only subject");
    // W5.4: the library controls alone draw held motion from the host clock, so without the catch-up they still agree.
    const std::string library =
        RunParityScriptOnce(UnseenMotionScript::UnseenMotionScript<NativeParityScene, false>(), UnseenMotionScript::kUnseenMotionSeeds[0], MakeNativeScene);
    std::cout << "  native unseen-motion library controls without catch-up: " << (library.empty() ? "0 differences" : library) << '\n';
    Require(library.empty(), "W5.4: held library motion is drawn from the clock: no difference without the catch-up");
}

// W5.3: render effects (a transform, an opacity, a clip) changing between frames, at once and animated, on the window host,
// whose frames cull against the window: the incremental scene against a fresh one painted whole with culling off.
// The window verifier's reference paints read the clock under the effects (W4.9's time-dependent note samples them again).
void TestNativeIncrementalParityRenderEffects()
{
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(RenderEffectsScript::Script<NativeParityScene>(), MakeNativeScene, "native", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  native render-effects oracle: " << work.frame.renderEffectLayers << " layers, " << work.frame.renderEffectSkips << " skipped subtrees\n";
    Require(work.frame.renderEffectLayers > 0u && work.frame.renderEffectSkips > 0u,
            "W5.3: the native oracle compares frames with layers and skipped subtrees");
}
// W5.6: page transitions with and without a connected element, retargeted twice, on the window host (Support.Tests.PageTransitions.h).
void TestNativeIncrementalParityPageTransition()
{
    RunParityScript(PageTransitionScript::Script<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
// W5.6 rule 2 on the window host, whose text is ClearType by default (HwndSwapChain, D2D1_TEXT_ANTIALIAS_MODE_DEFAULT on an
// opaque target). Direct2D draws text inside a layer grayscale, so a transition frame never showed ClearType text, before W5.6
// (a layer per page every frame) or after it (the fading page's layer). The reference for the snapshot is therefore the live
// path of the transition at the same progress: the outgoing page painted live under its layer (the conductor's decision 2).
void TestNativePageTransitionFirstFrameOnClearTypeHost()
{
    struct Shot
    {
        ParityFrame rest;
        ParityFrame first;
        bool fromSnapshot = false;
    };
    const auto shoot = [](bool liveReference)
    {
        if (liveReference)
        {
            Detail::SetPageSnapshotBudgetForTest(0u);
            Detail::SetPageLiveLayerForTest(true);
        }
        const auto restore = wil::scope_exit([]() noexcept
        {
            Detail::SetPageSnapshotBudgetForTest(std::nullopt);
            Detail::SetPageLiveLayerForTest(false);
        });
        NativeParityScene scene;
        PageTransitionScript::BuildPageTransitionScene(scene);
        Shot shot;
        shot.rest   = scene.Capture(false);
        auto* pages = static_cast<PageHost*>(scene.slots[PageTransitionScript::kPages]);
        pages->SetPage(PageTransitionScript::MakeParityPage(1u), L"");
        Require(pages->HasActiveTransition(), "W5.6 native rule 2: the page change starts a transition");
        pages->DebugFreezeTransitionProgress(0.0f);
        shot.first        = scene.Capture(false);
        shot.fromSnapshot = pages->DebugGetTransitionState(0u).outgoingFromSnapshot;
        return shot;
    };
    const Shot snapshot  = shoot(false);
    const Shot reference = shoot(true);
    Require(snapshot.fromSnapshot && ! reference.fromSnapshot, "W5.6 native rule 2: one run draws the outgoing page from its snapshot, the other live");
    const auto w                                               = snapshot.first.widthPx;
    const auto h                                               = snapshot.first.heightPx;
    const PageTransitionScript::CoverageDifference againstLive = PageTransitionScript::CompareCoverage(reference.first.bgra, snapshot.first.bgra, w, h, false);
    const PageTransitionScript::CoverageDifference againstRest = PageTransitionScript::CompareCoverage(snapshot.rest.bgra, snapshot.first.bgra, w, h, false);
    const PageTransitionScript::CoverageDifference liveAgainstRest =
        PageTransitionScript::CompareCoverage(reference.rest.bgra, reference.first.bgra, w, h, false);
    std::cout << "  W5.6 native rule 2: snapshot against the live layered paint: " << againstLive.pixels << " pixels differ, largest "
              << againstLive.largestChannel << ", " << againstLive.fullyCovered
              << " fully covered; against the frame before the transition (ClearType): " << againstRest.pixels << " pixels, largest "
              << againstRest.largestChannel << "; the live layered paint against that frame: " << liveAgainstRest.pixels << " pixels, largest "
              << liveAgainstRest.largestChannel << '\n';
    Require(PageTransitionScript::WithinRule2(againstLive),
            "W5.6 native rule 2: at progress 0 the snapshot equals the live path of the transition within 1 level, on partially covered pixels only");
}
// The W5.3 review's cases, each a focused script (Support.Tests.RenderEffects.h), on the window host.
void TestNativeIncrementalParityRenderEffectsScaledScroll()
{
    RunParityScript(RenderEffectsScript::ScaledScrollScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
// W5.13: a ScrollPanel scrolling between device pixels at 100, 125, 150 and 175%, a region frame against a whole one.
void TestNativeIncrementalParityScrollDevicePixels()
{
    RunParityScript(RenderEffectsScript::ScrollDevicePixelsScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
void TestNativeIncrementalParityRenderEffectsSlideIn()
{
    RunParityScript(RenderEffectsScript::SlideInScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
void TestNativeIncrementalParityRenderEffectsNestedChildFirst()
{
    RunParityScript(RenderEffectsScript::NestedChildFirstScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
void TestNativeIncrementalParityRenderEffectsNestedParentFirst()
{
    RunParityScript(RenderEffectsScript::NestedParentFirstScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
void TestNativeIncrementalParityRenderEffectsOverlayUnderClip()
{
    RunParityScript(RenderEffectsScript::OverlayUnderClipScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
void TestNativeIncrementalParityRenderEffectsClockMoves()
{
    RunParityScript(RenderEffectsScript::ClockMovesScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}
// W5.12 round 2 (seeds 0x5EED1097 and 0x5EED10AC): a clipped Button whose edge lies on a scaled viewport's edge.
void TestNativeIncrementalParityRenderEffectsEdgeOfViewport()
{
    RunParityScript(RenderEffectsScript::EdgeOfViewportScript<NativeParityScene>(), MakeNativeScene, "native", kReplay);
}

// W5.13: hairline borders and separators are whole device pixels on the window host (Support.Tests.CrispGeometry.h).
void TestNativeHairlinesAreWholeDevicePixels()
{
    CrispGeometry::RunCrispHairlines<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13: an animated pure translation moves its subtree by whole device pixels vertically on the window host.
void TestNativeTranslationSnapsY()
{
    CrispGeometry::RunSnappedTranslation<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13 (M1): a card sliding by fractional steps keeps a whole border row and its text's rows, in the window's pixels.
void TestNativeSlidingCardKeepsTextOnItsBorder()
{
    CrispMotion::RunSlidingCardKeepsTextOnItsBorder<NativeParityScene>(MakeNativeScene, "native");
}

// W5.13 round 3b-1, point 5 (review M3): the window-host twins of the nested and scrolled cases, and an open blurred list and a
// PageHost transition inside a sliding subtree (Embedded.Tests.CrispMotion.h).
void TestNativeNestedSlidingCardKeepsTextOnItsBorder()
{
    CrispMotion::RunSlidingCardKeepsTextOnItsBorder<NativeParityScene>(MakeNativeScene, "native", CrispMotion::SlidingCardPlace::InSlidingPanel);
    CrispMotion::RunSlidingCardKeepsTextOnItsBorder<NativeParityScene>(MakeNativeScene, "native", CrispMotion::SlidingCardPlace::InScrolledPanel);
}
void TestNativeScrolledCardKeepsTextOnItsBorder()
{
    CrispMotion::RunScrolledCardKeepsTextOnItsBorder<NativeParityScene>(MakeNativeScene, "native");
}
void TestNativeOverlaySurfacesInSlidingSubtree()
{
    CrispMotion::RunOverlaySurfacesInSlidingSubtree<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13 round 3b-2, point 2: the plan's gate on the window host, the twin of the embedded TestFx11SlideKeepsTextRowsOnTheBorderRows:
// a slow PageHost slide keeps its text's rows against its box in every frame at 100, 125, 150 and 175%.
void TestNativePageSlideKeepsTextRows()
{
    CrispMotion::RunPageSlideKeepsTextRows<NativeParityScene>(MakeNativeScene, "native");
}

// W5.13 round 3b-1, point 1 (review M2): the wide scene's pixels on both paths on the window host, with ClearType. The test
// replaces the font-smoothing setting the host reads with ClearType (DebugSetFontSmoothingForTest; the system setting is
// not changed and is printed); the host binds its monitor's rendering parameters (ControlHost::ApplyTextRendering).
void TestNativeTranslatedPixelIdentity()
{
    BOOL smoothing = FALSE;
    UINT type      = 0u;
    static_cast<void>(SystemParametersInfoW(SPI_GETFONTSMOOTHING, 0u, &smoothing, 0u));
    static_cast<void>(SystemParametersInfoW(SPI_GETFONTSMOOTHINGTYPE, 0u, &type, 0u));
    std::cout << "  native W5.13 pixel identity: the system's font smoothing is " << (smoothing ? "on" : "off") << ", type "
              << (type == FE_FONTSMOOTHINGCLEARTYPE ? "ClearType" : "standard") << "; the test runs with ClearType\n";
    DebugSetFontSmoothingForTest(FontSmoothingForTest::ClearType);
    const auto restore = wil::scope_exit([] { DebugSetFontSmoothingForTest(std::nullopt); });
    CrispMotion::RunTranslatedPixelIdentity<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13 round 3b-2, point 3: the rigid move on the window host with ClearType (forced as above; the system setting is not
// changed): a static translation of k device pixels draws the untransformed frame moved by k rows and columns.
void TestNativeRigidMove()
{
    DebugSetFontSmoothingForTest(FontSmoothingForTest::ClearType);
    const auto restore = wil::scope_exit([] { DebugSetFontSmoothingForTest(std::nullopt); });
    CrispMotion::RunRigidMove<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13 round 4b, point 1: the rigid-move scene under a parent sliding on spring.spatial, on the window host with ClearType
// (forced as above).
void TestNativeSlidingParentMovesRigidly()
{
    DebugSetFontSmoothingForTest(FontSmoothingForTest::ClearType);
    const auto restore = wil::scope_exit([] { DebugSetFontSmoothingForTest(std::nullopt); });
    CrispMotion::RunSlidingParentMovesRigidly<NativeParityScene>(MakeNativeScene, "native");
}
// W5.13 round 4b, point 2: the window-host twins of round 4a's transition tests and the page slide inside a translated Panel.
void TestNativeTransitionStartedInTranslatedSubtree()
{
    CrispMotion::RunTransitionStartedInTranslatedSubtree<NativeParityScene>(MakeNativeScene, "native");
}
void TestNativeTransitionPageTakesTheKeptScale()
{
    CrispMotion::RunTransitionPageTakesTheKeptScale<NativeParityScene>(MakeNativeScene, "native");
}
void TestNativePageSlideInTranslatedPanelKeepsTextRows()
{
    CrispMotion::RunPageSlideKeepsTextRows<NativeParityScene>(MakeNativeScene, "native", 3.3f);
}

// W5.3: the root at opacity 0 paints nothing below it (its Paint is not called), as any control at opacity 0.
void TestNativeRootAtOpacityZeroPaintsNothing()
{
    NativeParityScene scene;
    auto root = std::make_unique<Panel>();
    root->AddChild<Button>(L"Below a transparent root")->SetBounds(D2D1::RectF(40, 40, 240, 80));
    root->AddChild<Label>(L"And a label")->SetBounds(D2D1::RectF(40, 100, 240, 124));
    Panel* const rootPanel = root.get();
    scene.SetRoot(std::move(root));
    static_cast<void>(scene.Capture(false));
    rootPanel->SetOpacity(0.0f);
    const Detail::WorkCounterScope scope;
    static_cast<void>(scene.Capture(true)); // a whole frame
    const Detail::WorkCounters work = scope.Delta();
    std::cout << "  native root at opacity 0: " << work.frame.paintExecutions << " paints below it, " << work.frame.renderEffectSkips << " skipped\n";
    Require(work.frame.renderEffectSkips > 0u && work.frame.paintExecutions == 0u, "W5.3: the root at opacity 0 is not painted, nor anything below it");
}

// Review question (b): a control at opacity 0.5 (a pushed layer, and a rounded clip's geometry layer) whose Paint switches the
// device context's target (PaintTransientSurface's retained blur, made with SetTarget inside the paint): the frame's EndDraw
// succeeds and the pass ran.
class TargetSwitchingProbe final : public Control
{
public:
    TargetSwitchingProbe()                                       = default;
    TargetSwitchingProbe(const TargetSwitchingProbe&)            = delete;
    TargetSwitchingProbe& operator=(const TargetSwitchingProbe&) = delete;
    TargetSwitchingProbe(TargetSwitchingProbe&&)                 = delete;
    TargetSwitchingProbe& operator=(TargetSwitchingProbe&&)      = delete;
    ~TargetSwitchingProbe() override                             = default;
    mutable TransientSurfaceBackdrop backdrop;
    void Paint(ControlHost& host) const override
    {
        TransientSurfaceOptions options;
        options.backdrop = &backdrop;
        PaintTransientSurface(host, GetBounds(), options);
    }
};
[[nodiscard]] WindowHostBitmapCapture MakeBackdropCapture(UINT width, UINT height)
{
    WindowHostBitmapCapture capture;
    capture.widthPx  = width;
    capture.heightPx = height;
    capture.bgraPixels.resize(static_cast<size_t>(width) * height * 4u);
    for (size_t index = 0u; index < capture.bgraPixels.size(); ++index)
        capture.bgraPixels[index] = static_cast<uint8_t>(index % 4u == 3u ? 255u : (index * 37u) % 251u);
    return capture;
}
// W5.3 part B (H1): the shared pointer scenes through the native window procedure (HandleMessage of a host without a window,
// whose client point is the message's point), and one touch contact through the pointer seam.
namespace
{
class NativeInputPort final
{
public:
    NativeInputPort()
    {
        ThemePalette theme  = host.GetTheme();
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto panel = std::make_unique<Panel>();
        root       = panel.get();
        host.SetRoot(std::move(panel));
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 400.0f));
    }
    NativeInputPort(const NativeInputPort&)            = delete;
    NativeInputPort& operator=(const NativeInputPort&) = delete;
    NativeInputPort(NativeInputPort&&)                 = delete;
    NativeInputPort& operator=(NativeInputPort&&)      = delete;
    ~NativeInputPort()                                 = default;
    [[nodiscard]] Panel& Root() noexcept
    {
        return *root;
    }
    void Settle() noexcept
    {
    }
    void Pointer(PointerAction action, float x, float y)
    {
        const LPARAM at = MAKELPARAM(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
        bool handled    = false;
        if (action == PointerAction::Down)
        {
            pressed = true;
            static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDOWN, MK_LBUTTON, at, handled));
        }
        else if (action == PointerAction::Up)
        {
            pressed = false;
            static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0u, at, handled));
        }
        else if (action == PointerAction::Wheel)
            static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEWHEEL, MAKEWPARAM(0u, static_cast<WORD>(-120)), at, handled));
        else
            static_cast<void>(host.HandleMessage(nullptr, WM_MOUSEMOVE, pressed ? MK_LBUTTON : 0u, at, handled));
    }
    [[nodiscard]] ControlHost& Host() noexcept
    {
        return host;
    }
    void RightClick(float x, float y)
    {
        Pointer(PointerAction::Move, x, y);
        const LPARAM at = MAKELPARAM(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
        bool handled    = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONDOWN, MK_RBUTTON, at, handled));
        static_cast<void>(host.HandleMessage(nullptr, WM_RBUTTONUP, 0u, at, handled));
    }
    // Part D: one touch contact down and up at the same point, through the pointer seam.
    void Tap(float x, float y)
    {
        const POINT at{static_cast<LONG>(std::lround(x)), static_cast<LONG>(std::lround(y))};
        PointerContactsTest::FakePointers fake;
        bool handled = false;
        fake.Touch(8u, at, PointerContactsTest::kTouchDown);
        static_cast<void>(host.HandleMessage(nullptr, WM_POINTERDOWN, MAKEWPARAM(8u, 0u), 0, handled));
        fake.Touch(8u, at, PointerContactsTest::kTouchUp);
        static_cast<void>(host.HandleMessage(nullptr, WM_POINTERUP, MAKEWPARAM(8u, 0u), 0, handled));
    }
    // Part D: the second click of a double click, right after a click at the same point: the window's double-click message
    // and its release.
    void DoubleClick(float x, float y)
    {
        const LPARAM at = MAKELPARAM(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
        bool handled    = false;
        static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONDBLCLK, MK_LBUTTON, at, handled));
        static_cast<void>(host.HandleMessage(nullptr, WM_LBUTTONUP, 0u, at, handled));
    }
    // Part E: one animation tick 16 ms after the last, through the host's scheduled wake; the hover updates it ran for a moved
    // effect.
    [[nodiscard]] size_t Advance()
    {
        clockMs += 16u;
        const Detail::WorkCounterScope scope;
        static_cast<void>(host.DebugAnimationTickForTest(clockMs));
        return static_cast<size_t>(scope.Delta().frame.effectHoverUpdates);
    }
    WindowHost host;

private:
    Panel* root      = nullptr;
    bool pressed     = false;
    uint64_t clockMs = 1'000'000u;
};
} // namespace

void TestNativePointerPositionsUnderEffects()
{
    using namespace RenderEffectsInputTest;
    NativeInputPort port;
    bool all       = true;
    const auto run = [&](const char* name, Outcome outcome)
    {
        std::cout << "  W5.3 H1 native " << (outcome.passed ? "ok   " : "FAIL ") << name << ": " << outcome.detail << "\n";
        all = all && outcome.passed;
    };
    run("translated Button clicks", TranslatedButtonClicks(port));
    run("scaled Button's outer ring clicks", ScaledButtonRingClicks(port));
    run("Slider under a scaled parent follows the pointer", SliderUnderScaledParentFollows(port));
    run("probe receives its own coordinates", ProbeReceivesItsOwnCoordinates(port));
    run("M2 hit outside the parent", HitOutsideTheParent(port));
    run("C1 context menu opens where clicked", ContextMenuOpensWhereClicked(port));
    run("C2 keyboard menu opens at the shown rectangle", KeyboardMenuOpensAtTheShownRectangle(port));
    run("D1 translated Button in a scrolled panel clicks where drawn", ScrolledTranslatedButtonClicks(port));
    run("D2 scaled Slider in a scrolled panel follows the pointer", ScrolledScaledSliderFollows(port));
    run("D3 translated TextField in a scrolled panel: caret and word", ScrolledTranslatedTextFieldEdits(port));
    run("D4 rotated probe in a scrolled panel", ScrolledRotatedProbeGetsItsOwnPoint(port));
    run("D5 transformed inner ScrollPanel takes the wheel", ScrolledInnerPanelTakesTheWheel(port));
    run("D6 probe under a transformed panel in a scrolled panel", ScrolledProbeUnderATransformedPanel(port));
    run("D7 touch tap on a translated Button in a scrolled panel", ScrolledTranslatedButtonTaps(port));
    run("D8 hover in a scrolled panel", ScrolledProbeHovered(port));
    run("D9 singular transform: the release is a capture loss", ScrolledSingularProbeLosesTheCapture(port));
    run("D10 translated ComboBox popup clicks", TranslatedComboBoxPopupClicks(port));
    run("E1 hover follows a moving effect", HoverFollowsAMovingEffect(port));
    // One touch contact: a probe translated by (100, 0) pressed by contact 7 at (160, 40) and released outside it.
    auto* probe = port.Root().AddChild<PositionProbe>();
    probe->SetBounds(D2D1::RectF(20.0f, 20.0f, 100.0f, 60.0f));
    probe->SetRenderTransform(D2D1::Matrix3x2F::Translation(100.0f, 0.0f));
    PointerContactsTest::FakePointers fake;
    bool handled = false;
    fake.Touch(7u, POINT{160, 40}, PointerContactsTest::kTouchDown);
    static_cast<void>(port.host.HandleMessage(nullptr, WM_POINTERDOWN, MAKEWPARAM(7u, 0u), 0, handled));
    const D2D1_POINT_2F pressed = probe->last;
    fake.Touch(7u, POINT{230, 40}, PointerContactsTest::kTouchUp);
    static_cast<void>(port.host.HandleMessage(nullptr, WM_POINTERUP, MAKEWPARAM(7u, 0u), 0, handled));
    std::cout << "  W5.3 H1 native touch: press (" << pressed.x << ", " << pressed.y << "), release (" << probe->last.x << ", " << probe->last.y << ")\n";
    const bool touched = probe->downs == 1u && Near(pressed.x, 60.0f) && Near(pressed.y, 40.0f) && probe->ups == 1u && Near(probe->last.x, 130.0f);
    port.Root().ClearChildren();
    Require(all, "W5.3 H1 native: every pointer scene delivers the control's own coordinates");
    Require(touched, "W5.3 H1 native: a touch contact's press and captured release are in the probe's own coordinates");
}

// W5.3 part E (2): the cursor of a translated control is resolved where the control is drawn, in its own coordinates. A
// TextField laid out 20 - 160 x 20 - 52 and translated by (140, 0) (drawn 160 - 300) and a Splitter laid out 0 - 300 x 100 - 200
// whose divider is at own x 100 - 106, translated the same way (divider drawn at 240 - 246).
void TestNativeCursorUnderEffects()
{
    WindowHost host;
    auto root      = std::make_unique<Panel>();
    auto* field    = root->AddChild<TextField>();
    auto* splitter = root->AddChild<Splitter>();
    field->SetBounds(D2D1::RectF(20.0f, 20.0f, 160.0f, 52.0f));
    field->SetText(L"text");
    splitter->SetBounds(D2D1::RectF(0.0f, 100.0f, 300.0f, 200.0f));
    splitter->SetPosition(100.0f);
    host.SetRoot(std::move(root));
    static_cast<Panel*>(host.GetRoot())->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 400.0f));
    field->SetRenderTransform(D2D1::Matrix3x2F::Translation(140.0f, 0.0f));
    splitter->SetRenderTransform(D2D1::Matrix3x2F::Translation(140.0f, 0.0f));
    const WindowHostCursorKind drawnText  = host.DebugResolveCursorKindForPoint(D2D1::Point2F(180.0f, 36.0f));
    const WindowHostCursorKind laidText   = host.DebugResolveCursorKindForPoint(D2D1::Point2F(40.0f, 36.0f));
    const WindowHostCursorKind drawnSplit = host.DebugResolveCursorKindForPoint(D2D1::Point2F(243.0f, 150.0f));
    std::cout << "  W5.3 E2 cursor: text drawn " << static_cast<int>(drawnText) << ", text laid out " << static_cast<int>(laidText) << ", divider drawn "
              << static_cast<int>(drawnSplit) << "\n";
    Require(drawnText == WindowHostCursorKind::IBeam, "W5.3 E2: a translated TextField gives the text cursor over its drawn box");
    Require(laidText == WindowHostCursorKind::Default, "W5.3 E2: and the default cursor over its laid-out box");
    Require(drawnSplit == WindowHostCursorKind::HorizontalResize, "W5.3 E2: a translated Splitter gives its resize cursor over its drawn divider");
}

// The cursor inside a ScrollPanel: the panel asks the child its pointer events would go to, at that child's own point. Each
// scene is a ScrollPanel filling 320 x 200 DIP, its content 1000 DIP high and scrolled by 50 (content y is drawn 50 higher).
void TestNativeCursorInsideScrollPanel()
{
    WindowHost host;
    auto rootOwner = std::make_unique<Panel>();
    Panel* root    = rootOwner.get();
    host.SetRoot(std::move(rootOwner));
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, 640.0f, 400.0f));
    const auto scrolled = [](Panel& parent, const D2D1_RECT_F& bounds) -> ScrollPanel&
    {
        auto* scroll = parent.AddChild<ScrollPanel>();
        scroll->SetBounds(bounds);
        scroll->SetContentHeight(1000.0f);
        scroll->SetScrollOffset(50.0f);
        return *scroll;
    };
    const auto cursorAt = [&](float x, float y) { return host.DebugResolveCursorKindForPoint(D2D1::Point2F(x, y)); };
    const auto field    = [](Panel& parent, const D2D1_RECT_F& bounds)
    {
        auto* text = parent.AddChild<TextField>();
        text->SetBounds(bounds);
        text->SetText(L"text");
        return text;
    };
    // A TextField laid out 20 - 160 x 100 - 132: drawn 20 - 160 x 50 - 82.
    ScrollPanel& plain = scrolled(*root, D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    field(plain, D2D1::RectF(20.0f, 100.0f, 160.0f, 132.0f));
    const WindowHostCursorKind overField   = cursorAt(60.0f, 66.0f);
    const WindowHostCursorKind besideField = cursorAt(240.0f, 66.0f);
    root->ClearChildren();
    // The same in a ScrollPanel inside a ScrollPanel: the inner panel laid out 0 - 300 x 50 - 450 in the outer content, its own
    // content scrolled by 50, the TextField at its content 20 - 160 x 150 - 182: drawn 20 - 160 x 50 - 82.
    ScrollPanel& outer = scrolled(*root, D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    ScrollPanel& inner = scrolled(outer, D2D1::RectF(0.0f, 50.0f, 300.0f, 450.0f));
    field(inner, D2D1::RectF(20.0f, 150.0f, 160.0f, 182.0f));
    const WindowHostCursorKind nestedField  = cursorAt(60.0f, 66.0f);
    const WindowHostCursorKind nestedBeside = cursorAt(240.0f, 66.0f);
    root->ClearChildren();
    // A Splitter laid out 0 - 300 x 100 - 200, its divider at own x 100 - 106: drawn at 100 - 106 x 50 - 150.
    ScrollPanel& split = scrolled(*root, D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    auto* splitter     = split.AddChild<Splitter>();
    splitter->SetBounds(D2D1::RectF(0.0f, 100.0f, 300.0f, 200.0f));
    splitter->SetPosition(100.0f);
    const WindowHostCursorKind overDivider = cursorAt(103.0f, 100.0f);
    root->ClearChildren();
    // The scrollbar thumb over a TextField as wide as the content: the panel's own scrollbar gives the default cursor.
    ScrollPanel& bar = scrolled(*root, D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    D2D1_RECT_F thumb{};
    const bool hasThumb = bar.DebugGetScrollbarThumbHitRect(thumb);
    field(bar, D2D1::RectF(0.0f, thumb.top + 50.0f - 10.0f, 320.0f, thumb.bottom + 50.0f + 10.0f));
    const WindowHostCursorKind overThumb = cursorAt((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
    root->ClearChildren();
    // The TextField of the first scene translated by (140, 0): drawn 160 - 300 x 50 - 82.
    ScrollPanel& moved    = scrolled(*root, D2D1::RectF(0.0f, 0.0f, 320.0f, 200.0f));
    TextField* movedField = field(moved, D2D1::RectF(20.0f, 100.0f, 160.0f, 132.0f));
    movedField->SetRenderTransform(D2D1::Matrix3x2F::Translation(140.0f, 0.0f));
    const WindowHostCursorKind overMoved = cursorAt(200.0f, 66.0f);
    const WindowHostCursorKind laidMoved = cursorAt(60.0f, 66.0f);
    root->ClearChildren();
    std::cout << "  ScrollPanel cursor: field " << static_cast<int>(overField) << ", beside " << static_cast<int>(besideField) << ", nested field "
              << static_cast<int>(nestedField) << ", nested beside " << static_cast<int>(nestedBeside) << ", divider " << static_cast<int>(overDivider)
              << ", thumb " << static_cast<int>(overThumb) << " (thumb " << (hasThumb ? "found" : "MISSING") << "), translated field drawn "
              << static_cast<int>(overMoved) << ", laid out " << static_cast<int>(laidMoved) << "\n";
    Require(overField == WindowHostCursorKind::IBeam, "a TextField inside a scrolled ScrollPanel gives the text cursor over its drawn box");
    Require(besideField == WindowHostCursorKind::Default, "and the default cursor beside it");
    Require(nestedField == WindowHostCursorKind::IBeam, "a TextField inside a ScrollPanel inside a ScrollPanel gives the text cursor");
    Require(nestedBeside == WindowHostCursorKind::Default, "and the default cursor beside it");
    Require(overDivider == WindowHostCursorKind::HorizontalResize, "a Splitter inside a ScrollPanel gives its resize cursor over its divider");
    Require(hasThumb && overThumb == WindowHostCursorKind::Default, "the ScrollPanel's own scrollbar thumb gives the default cursor");
    Require(overMoved == WindowHostCursorKind::IBeam && laidMoved == WindowHostCursorKind::Default,
            "a translated TextField inside a ScrollPanel gives the text cursor where it is drawn, not where it is laid out");
}

void TestNativeTargetSwitchInsideAnEffectLayer()
{
    NativeParityScene scene;
    ThemePalette theme    = ParityTheme(false);
    theme.overlayMaterial = OverlayMaterial::Acrylic;
    scene.Host().SetTheme(theme);
    auto root   = std::make_unique<Panel>();
    auto* probe = root->AddChild<TargetSwitchingProbe>();
    probe->SetBounds(D2D1::RectF(60, 60, 300, 200));
    probe->backdrop.SetCapture(MakeBackdropCapture(240u, 140u));
    probe->SetOpacity(0.5f);
    probe->SetClip(D2D1::RoundedRect(D2D1::RectF(0, 0, 240, 140), 12.0f, 12.0f));
    scene.SetRoot(std::move(root));
    std::vector<HRESULT> results;
    Detail::Trace::InstallSinkForTest(
        [](void* context, const Detail::Trace::Record& record) noexcept
    {
        if (record.event == Detail::Trace::Event::PrepareEnd)
            static_cast<std::vector<HRESULT>*>(context)->push_back(record.result);
    },
        &results);
    const auto removeSink = wil::scope_exit([]() noexcept { Detail::Trace::InstallSinkForTest(nullptr, nullptr); });
    const Detail::WorkCounterScope scope;
    static_cast<void>(scene.Capture(true));
    const Detail::WorkCounters work = scope.Delta();
    const bool allSucceeded         = ! results.empty() && std::ranges::all_of(results, [](HRESULT hr) { return SUCCEEDED(hr); });
    std::cout << "  native target switch inside an effect layer: " << results.size() << " frame(s), first EndDraw 0x" << std::hex
              << (results.empty() ? 0u : static_cast<uint32_t>(results.front())) << std::dec << ", " << work.popups.backdropBlurPasses << " blur pass(es), "
              << work.frame.renderEffectLayers << " effect layer(s)\n";
    Require(work.popups.backdropBlurPasses > 0u && work.frame.renderEffectLayers > 0u, "W5.3 (b): the blur pass ran inside the effect layer");
    Require(allSucceeded, "W5.3 (b): SetTarget inside a pushed effect layer leaves EndDraw successful");
}
// The scene's pointer input is complete when Pointer returns. A synthesized WM_MOUSEMOVE makes the host call TrackMouseEvent
// (TME_LEAVE); the real cursor is never over the off-screen parity window, so Windows posts WM_MOUSELEAVE to the thread's
// queue. Left there, it was dispatched by whichever capture pumped first, and under load a capture's pump can stop at its
// 50 ms bound before reaching it: one scene then showed the hover the other had already lost (the interaction script, seed
// 0x5EED00B1, step 28, a Tree row on an 87 % loaded machine). After Pointer, no leave of the window may still be queued.
void TestNativeParityPointerInputCompletesInItsStep()
{
    NativeParityScene scene;
    scene.Host().SetTheme(ParityTheme(false));
    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<Button>(L"Hover target");
    field->SetBounds(D2D1::RectF(20, 20, 200, 52));
    scene.SetRoot(std::move(root));
    static_cast<void>(scene.Capture(false));
    const HWND hwnd = scene.window.Hwnd();
    scene.Pointer(ParityPointer::Move, CenterOf(*field));
    MSG pending{};
    const bool leaveQueued = PeekMessageW(&pending, hwnd, WM_MOUSELEAVE, WM_MOUSELEAVE, PM_NOREMOVE) != FALSE;
    std::cout << "  pointer move: WM_MOUSELEAVE " << (leaveQueued ? "still queued" : "dispatched") << " when Pointer returns, hovered "
              << (scene.Host().DebugGetHoveredControl() != nullptr) << '\n';
    Require(! leaveQueued, "W4.10 round 3: a parity scene's pointer input, the system's leave included, is dispatched within its step");
    scene.window.PumpMessages(50u);
}

// The gate's negative control: a cache that forgets one invalidation must show as a difference, at that control.
void TestNativeIncrementalParityDetectsAStaleCache()
{
    constexpr std::array<uint64_t, 1u> seed{0x5EED00D1u};
    const ParityScript<NativeParityScene> script{"stale-label",
                                                 seed,
                                                 1u,
                                                 &BuildControlsScene<NativeParityScene>,
                                                 [](NativeParityScene& scene, Rng&, size_t)
    { static_cast<Label*>(scene.slots[kMnemonicLabel])->SetText(L"Renamed with mnemonic"); }};
    Require(RunParityScriptOnce(script, seed[0], MakeNativeScene).empty(), "without the injection the label edit renders identically");
    Detail::SetStaleLabelLayoutInjectionForTest(true);
    const auto restore           = wil::scope_exit([] { Detail::SetStaleLabelLayoutInjectionForTest(false); });
    const std::string difference = RunParityScriptOnce(script, seed[0], MakeNativeScene);
    std::cout << "  native stale-cache negative control: " << difference << '\n';
    Require(difference.starts_with("step 1 ") && difference.find("pixels differ") != std::string::npos && difference.find("root/1 (") != std::string::npos,
            "an injected stale Label layout yields a nonzero BGRA difference at the label");
}

// A performance fixture replayed by the oracle: its Scenario builds on the scene's host and each oracle step k applies the
// fixture's step k - 1 through this port (Tests/README.md, "Performance fixtures"). Pointer and key input arrive as the
// window messages the fixture's window runner sends; Resize sets the scene's client area and DPI.
class FixtureParityPort final : public PerformanceFixtures::HostPort
{
public:
    FixtureParityPort(NativeParityScene& scene, const PerformanceFixtures::Definition& definition, const PerformanceFixtures::Variant& variant)
        : _scene(scene),
          _definition(definition),
          _scenario(definition.create())
    {
        _context.emplace(PerformanceFixtures::Context{PerformanceFixtures::Host::Window, variant, scene.Host(), *this});
    }
    FixtureParityPort(const FixtureParityPort&)            = delete;
    FixtureParityPort& operator=(const FixtureParityPort&) = delete;
    FixtureParityPort(FixtureParityPort&&)                 = delete;
    FixtureParityPort& operator=(FixtureParityPort&&)      = delete;
    ~FixtureParityPort() override                          = default;
    void Build()
    {
        _scene.window.AllowOuterSizeBeyondDesktop(SIZE{8192, 8192});
        Resize(_context->variant.width, _context->variant.height, _context->variant.dpi);
        RequireSucceeded(_scenario->Build(*_context), "the fixture builds on the oracle scene");
    }
    void Step(size_t index)
    {
        const auto at = PerformanceFixtures::StepAt(_definition, index);
        Require(at.has_value(), "the oracle step is a fixture step");
        NoteStep(_definition.phases[at->phase].name);
        _scenario->Step(*_context, at->phase, at->step);
    }
    bool Pointer(const PointerEvent& event) override
    {
        const LPARAM at = MAKELPARAM(static_cast<short>(std::lround(event.xPixels)), static_cast<short>(std::lround(event.yPixels)));
        const HWND hwnd = _scene.window.Hwnd();
        switch (event.action)
        {
            case PointerAction::Move: SendMessageW(hwnd, WM_MOUSEMOVE, 0u, at); break;
            case PointerAction::Down: SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, at); break;
            case PointerAction::Up: SendMessageW(hwnd, WM_LBUTTONUP, 0u, at); break;
            case PointerAction::MiddleDown: SendMessageW(hwnd, WM_MBUTTONDOWN, MK_MBUTTON, at); break;
            case PointerAction::MiddleUp: SendMessageW(hwnd, WM_MBUTTONUP, 0u, at); break;
            case PointerAction::Cancel: SendMessageW(hwnd, WM_CANCELMODE, 0u, 0); break;
            case PointerAction::Leave: SendMessageW(hwnd, WM_MOUSELEAVE, 0u, 0); break;
            case PointerAction::Wheel:
            {
                POINT screen{GET_X_LPARAM(at), GET_Y_LPARAM(at)};
                ClientToScreen(hwnd, &screen);
                SendMessageW(hwnd,
                             WM_MOUSEWHEEL,
                             MAKEWPARAM(0u, static_cast<short>(std::lround(event.wheelDelta))),
                             MAKELPARAM(static_cast<short>(screen.x), static_cast<short>(screen.y)));
                break;
            }
        }
        _scene.DispatchSystemLeave();
        return true;
    }
    bool Key(UINT virtualKey, bool down, UINT) override
    {
        SendMessageW(_scene.window.Hwnd(), down ? WM_KEYDOWN : WM_KEYUP, virtualKey, down ? 1 : static_cast<LPARAM>(0xC0000001u));
        return true;
    }
    bool Character(wchar_t character, UINT) override
    {
        _scene.Character(character);
        return true;
    }
    void AdvanceTime(uint64_t milliseconds) override
    {
        _scene.Advance(milliseconds);
    }
    void Resize(UINT width, UINT height, float dpi) override
    {
        const float scale = dpi / 96.0f;
        DxUiTestMoved::ConfigureHostPlace(_scene.window,
                                          static_cast<UINT>(std::lround(dpi)),
                                          true,
                                          Density::Standard,
                                          D2D1::SizeF(static_cast<float>(width) / scale, static_cast<float>(height) / scale));
        _scene.Host().SetTheme(ParityTheme(true));
    }
    [[nodiscard]] uint64_t NowMs() const noexcept override
    {
        return _scene.clock;
    }

private:
    NativeParityScene& _scene;
    const PerformanceFixtures::Definition& _definition;
    std::unique_ptr<PerformanceFixtures::Scenario> _scenario;
    std::optional<PerformanceFixtures::Context> _context;
};

// Runs a fixture variant through the oracle: after every step the incremental scene (warm measure caches and every other
// retained cache) and the fresh scene (all of them dropped) must agree on the bounds and state of every control (the
// bounds oracle), then on every pixel and UIA element.
template <const PerformanceFixtures::Definition& Fixture> void RunFixtureParity(std::string_view variantName)
{
    const PerformanceFixtures::Variant* variant = Fixture.FindVariant(variantName);
    Require(variant != nullptr, "the fixture variant exists");
    const auto build = [&](NativeParityScene& scene)
    {
        auto port = std::make_shared<FixtureParityPort>(scene, Fixture, *variant);
        scene.models.push_back(port);
        port->Build();
        return port;
    };
    const auto incremental     = MakeNativeScene();
    const auto fresh           = MakeNativeScene();
    const auto incrementalPort = build(*incremental);
    const auto freshPort       = build(*fresh);
    const size_t steps         = PerformanceFixtures::TotalSteps(Fixture);
    for (size_t step = 0u; step <= steps; ++step)
    {
        if (step != 0u)
        {
            incrementalPort->Step(step - 1u);
            freshPort->Step(step - 1u);
        }
        const ParityFrame a = incremental->Capture(false);
        const ParityFrame b = fresh->Capture(true);
        if (a.controls != b.controls)
        {
            ParityFrame boundsOnlyA = a;
            ParityFrame boundsOnlyB = b;
            boundsOnlyA.bgra        = boundsOnlyB.bgra;
            boundsOnlyA.uia         = boundsOnlyB.uia;
            Fail(std::format("bounds oracle, {} {}, step {} ({}): {}", Fixture.id, variantName, step, g_lastStep, FirstDifference(boundsOnlyA, boundsOnlyB)));
        }
        // No script here, so no known difference is declared by both the scene and a script: none is exempted.
        if (std::string difference = FirstDifference(a, b); ! difference.empty())
        {
            Fail(std::format("incremental-versus-fresh oracle, {} {}, step {} ({}): {}", Fixture.id, variantName, step, g_lastStep, difference));
        }
    }
    std::cout << "  parity native " << Fixture.id << ' ' << variantName << ": " << steps << " steps, 0 differences in bounds, pixels or UIA\n";
}

// W6.2's FX10 finding, on the window host outside the oracle: the body row's RichTextEditor follows a Grid, whose
// OnBoundsChanged clamps its scroll through InvalidateGeometry. The arranging FlexPanel took that for a foreign geometry
// change, aborted with E_ABORT, and the host kept the half-arranged geometry: the editor stayed at empty bounds from the first
// frame and through every later frame. Every body child is arranged after the build, after a resize and on later frames.
void TestFx10LiveResizeArrangesEveryBodyChild()
{
    const auto scene = MakeNativeScene();
    auto port        = std::make_shared<FixtureParityPort>(*scene, PerformanceFixtures::Fx10::kDefinition, PerformanceFixtures::Fx10::kVariants[0]);
    scene->models.push_back(port);
    port->Build();
    const auto requireArranged = [&](const char* when)
    {
        static_cast<void>(scene->Capture(false));
        const Control* const body = scene->Host().GetRoot()->GetLogicalChild(2u);
        Require(body && body->GetLogicalChildCount() == 3u, "the FX10 body row holds the form, the list and the notes");
        for (size_t index = 0u; index < body->GetLogicalChildCount(); ++index)
        {
            const auto bounds = body->GetLogicalChild(index)->GetBounds();
            if (! (bounds.right > bounds.left && bounds.bottom > bounds.top))
                Fail(std::format("FX10 body child {} has empty bounds {}", index, when));
        }
    };
    requireArranged("after the build");
    port->Step(0u); // resized to 800x600
    requireArranged("after the first resize");
    requireArranged("on the next frame");
}

// W6.2: FX10's live resize and FX12's dense screen lay out and paint exactly as when every retained cache, the measure caches
// included, is dropped.
void TestNativeIncrementalParityFx10LiveResize()
{
    RunFixtureParity<PerformanceFixtures::Fx10::kDefinition>("default");
}
void TestNativeIncrementalParityFx12DenseScreen()
{
    RunFixtureParity<PerformanceFixtures::Fx12::kDefinition>("default");
}

// After the drop every registered cache reads 0, and the scenes populate the rows they exercise beforehand.
void TestNativeRetainedCachesDropToZero()
{
    std::vector<RetainedCacheCount> populated;
    for (auto build : {&BuildControlsScene<NativeParityScene>, &BuildRichScene<NativeParityScene>, &BuildRichCodeBlocksScene<NativeParityScene>})
    {
        NativeParityScene scene;
        build(scene);
        if (scene.slots[kTree])
        {
            scene.Host().SetFocusControl(scene.slots[kField], false);
            scene.Pointer(ParityPointer::Move, CenterOf(*scene.slots[kButton]));
        }
        static_cast<void>(scene.Capture(false));
        std::vector<RetainedCacheCount> counts;
        RetainedCacheAccess::Count(scene.Host(), counts);
        if (populated.empty())
            populated = counts;
        else
            for (size_t index = 0u; index < counts.size(); ++index)
                populated[index].entries += counts[index].entries;
        static_cast<void>(scene.Capture(true)); // Requires every count to read 0 right after the drop.
    }
    std::string unpopulated;
    for (const auto& count : populated)
    {
        std::cout << "  native retained cache " << count.name << ": " << count.entries << " before the drop\n";
        const bool exempt = std::ranges::find(kRowsNotPopulatedByScenes, count.name) != kRowsNotPopulatedByScenes.end();
        if (! exempt && count.entries == 0u)
            unpopulated += std::string(count.name) + ' ';
    }
    if (! unpopulated.empty())
        std::cerr << "  unpopulated rows: " << unpopulated << '\n';
    Require(unpopulated.empty(), "every registered cache the parity scenes exercise is populated before the drop");
}
} // namespace

void RunIncrementalParityTests()
{
    DXUI_RUN_TEST(TestNativeRetainedCachesDropToZero);
    DXUI_RUN_TEST(TestNativeIncrementalParityDetectsAStaleCache);
    DXUI_RUN_TEST(TestNativeIncrementalParityLayout);
    DXUI_RUN_TEST(TestNativeIncrementalParityInteraction);
    DXUI_RUN_TEST(TestNativeIncrementalParityRich);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichBlocks);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichCodeBlocks);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichTables);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichObjects);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichObjectsDetectsAWrongCarry);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichChunks);
    DXUI_RUN_TEST(TestNativeIncrementalParityRichChunksDetectsAWrongOffset);
    DXUI_RUN_TEST(TestParityShadowTailExemptionIsNarrow);
    DXUI_RUN_TEST(TestNativeIncrementalParityComboPopup);
    DXUI_RUN_TEST(TestFx10LiveResizeArrangesEveryBodyChild);
    DXUI_RUN_TEST(TestNativeIncrementalParityFx10LiveResize);
    DXUI_RUN_TEST(TestNativeIncrementalParityFx12DenseScreen);
    DXUI_RUN_TEST(TestNativeIncrementalParityTextField);
    DXUI_RUN_TEST(TestNativeIncrementalParityPaintRegions);
    DXUI_RUN_TEST(TestNativeIncrementalParityGridHover);
    DXUI_RUN_TEST(TestNativeIncrementalParityPageHostCulling);
    DXUI_RUN_TEST(TestNativeIncrementalParityLayoutScopes);
    DXUI_RUN_TEST(TestNativeIncrementalParityLayoutScopesDetectsAWrongCutoff);
    DXUI_RUN_TEST(TestNativeIncrementalParityUnseenMotion);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffects);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsScaledScroll);
    DXUI_RUN_TEST(TestNativeIncrementalParityScrollDevicePixels);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsSlideIn);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsNestedChildFirst);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsNestedParentFirst);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsOverlayUnderClip);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsClockMoves);
    DXUI_RUN_TEST(TestNativeIncrementalParityRenderEffectsEdgeOfViewport);
    DXUI_RUN_TEST(TestNativeIncrementalParityPageTransition);
    DXUI_RUN_TEST(TestNativePageTransitionFirstFrameOnClearTypeHost);
    DXUI_RUN_TEST(TestNativeRootAtOpacityZeroPaintsNothing);
    DXUI_RUN_TEST(TestNativeHairlinesAreWholeDevicePixels);
    DXUI_RUN_TEST(TestNativeTranslationSnapsY);
    DXUI_RUN_TEST(TestNativeSlidingCardKeepsTextOnItsBorder);
    DXUI_RUN_TEST(TestNativeTranslatedPixelIdentity);
    DXUI_RUN_TEST(TestNativeRigidMove);
    DXUI_RUN_TEST(TestNativeSlidingParentMovesRigidly);
    DXUI_RUN_TEST(TestNativeTransitionStartedInTranslatedSubtree);
    DXUI_RUN_TEST(TestNativeTransitionPageTakesTheKeptScale);
    DXUI_RUN_TEST(TestNativePageSlideInTranslatedPanelKeepsTextRows);
    DXUI_RUN_TEST(TestNativeNestedSlidingCardKeepsTextOnItsBorder);
    DXUI_RUN_TEST(TestNativeScrolledCardKeepsTextOnItsBorder);
    DXUI_RUN_TEST(TestNativeOverlaySurfacesInSlidingSubtree);
    DXUI_RUN_TEST(TestNativePageSlideKeepsTextRows);
    DXUI_RUN_TEST(TestNativeTargetSwitchInsideAnEffectLayer);
    DXUI_RUN_TEST(TestNativePointerPositionsUnderEffects);
    DXUI_RUN_TEST(TestNativeCursorUnderEffects);
    DXUI_RUN_TEST(TestNativeCursorInsideScrollPanel);
    DXUI_RUN_TEST(TestNativeParityPointerInputCompletesInItsStep);
}
