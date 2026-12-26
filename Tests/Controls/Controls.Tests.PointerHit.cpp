// Pointer-move cost on the WindowHost (plan W2.9). The rule: Specs/UI/UI_InputAndAccessibility.md, "Pointer hit result".
#include "Controls.Tests.PointerHit.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls/DxUi.Internal.h"
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027) // scenarios are never copied
#include "Embedded.Tests.PerformanceFixtureFx10.h"
#include "Embedded.Tests.PerformanceFixtureFx14.h"
#pragma warning(pop)
#include "Support.Tests.PointerHitDifferential.h"
#include "Support/Trace.h"
#include "Support/WorkCounters.h"

#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Scenes and probes are owned in place and never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4625 4626 5026 5027)
namespace
{
using DxUi::Detail::WorkCounterScope;
using PointerHitDifferential::Log;
using PointerHitDifferential::Recorder;

// A WARP WindowHost on a non-activating test window sized for the differential scene. Moves are announced by the cursor
// query a WM_SETCURSOR runs (the system sends it before the mouse message, at the same point); the queued WM_MOUSELEAVE the
// off-screen window receives after each move is dropped, as the fixture runner drops it.
class NativeHitScene final
{
public:
    static constexpr bool kNativePopups = true;

    explicit NativeHitScene(bool hitResultEnabled) : _window(DxUi::WindowHost::PresentationMode::HwndSwapChain, true)
    {
        _window.Host().DebugSetPointerHitResultEnabled(hitResultEnabled);
        auto theme          = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        _window.Host().SetTheme(theme);
        const float scale = _window.Host().GetDpi() / 96.0f;
        RECT outer{};
        RECT client{};
        GetWindowRect(_window.Hwnd(), &outer);
        GetClientRect(_window.Hwnd(), &client);
        SetWindowPos(_window.Hwnd(),
                     nullptr,
                     0,
                     0,
                     (outer.right - outer.left) - client.right + static_cast<LONG>(std::lround(440.0f * scale)),
                     (outer.bottom - outer.top) - client.bottom + static_cast<LONG>(std::lround(340.0f * scale)),
                     SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(_window.Hwnd(), SW_SHOWNOACTIVATE);
    }
    [[nodiscard]] DxUi::WindowHost& Host() noexcept
    {
        return _window.Host();
    }
    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return _window.Hwnd();
    }
    void SetRoot(std::unique_ptr<DxUi::Control> root)
    {
        _window.Host().SetRoot(std::move(root));
    }
    void Frame()
    {
        constexpr UINT kSystemTimer = 0x0118u;
        MSG message{};
        for (size_t count = 0u; count < 4096u; ++count)
        {
            if (! PeekMessageW(&message, nullptr, 0u, WM_TIMER - 1u, PM_REMOVE) && ! PeekMessageW(&message, nullptr, kSystemTimer + 1u, 0xFFFFu, PM_REMOVE))
                break;
            if (message.message == WM_MOUSELEAVE && message.hwnd == Hwnd())
                continue;
            static_cast<void>(DispatchQueuedMessageForTest(message));
        }
        // W3.6: with a frame-latency credit taken first, the paint renders at once instead of deferring.
        static_cast<void>(AwaitFrameCreditForTest(Host()));
        static_cast<void>(UpdateWindow(Hwnd()));
        // W3.7: and the scene is left idle, the frame retired and its credit held, so the next cursor query and the move it
        // announces are dispatched at once, in one pointer event.
        static_cast<void>(AwaitFrameCreditForTest(Host()));
    }
    [[nodiscard]] POINT Pixel(D2D1_POINT_2F dip) const noexcept
    {
        auto& host = const_cast<NativeHitScene*>(this)->Host();
        return POINT{static_cast<LONG>(std::lround(host.DipsToPixels(dip.x))), static_cast<LONG>(std::lround(host.DipsToPixels(dip.y)))};
    }
    // The point a mouse message at the pixel nearest `dip` carries, as the host computes it.
    [[nodiscard]] D2D1_POINT_2F Snap(D2D1_POINT_2F dip)
    {
        const POINT pixel = Pixel(dip);
        return D2D1::Point2F(Host().PixelsToDip(static_cast<float>(pixel.x)), Host().PixelsToDip(static_cast<float>(pixel.y)));
    }
    DxUi::WindowHostCursorKind CursorQuery(D2D1_POINT_2F dip)
    {
        return Host().DebugResolveCursorKindForPoint(Snap(dip));
    }
    // A move, then its frame (W3.7): on an idle window a move owes a frame, and a second move before that frame renders would
    // render it first and wait for the next one; the scene renders it after every move, as an idle window does between moves.
    void Move(D2D1_POINT_2F dip)
    {
        Send(WM_MOUSEMOVE, 0u, dip);
        Frame();
    }
    void Down(D2D1_POINT_2F dip)
    {
        Send(WM_LBUTTONDOWN, MK_LBUTTON, dip);
    }
    void Up(D2D1_POINT_2F dip)
    {
        Send(WM_LBUTTONUP, 0u, dip);
    }
    void MiddleDown(D2D1_POINT_2F dip)
    {
        Send(WM_MBUTTONDOWN, MK_MBUTTON, dip);
    }
    void MiddleUp(D2D1_POINT_2F dip)
    {
        Send(WM_MBUTTONUP, 0u, dip);
    }
    void Wheel(D2D1_POINT_2F dip, float delta, UINT keys = 0u)
    {
        POINT screen = Pixel(dip);
        static_cast<void>(ClientToScreen(Hwnd(), &screen));
        SendMessageW(Hwnd(),
                     WM_MOUSEWHEEL,
                     MAKEWPARAM(keys, static_cast<short>(std::lround(delta))),
                     MAKELPARAM(static_cast<short>(screen.x), static_cast<short>(screen.y)));
    }
    void Leave()
    {
        SendMessageW(Hwnd(), WM_MOUSELEAVE, 0u, 0);
    }
    void Key(UINT virtualKey)
    {
        SendMessageW(Hwnd(), WM_KEYDOWN, virtualKey, 1);
        SendMessageW(Hwnd(), WM_KEYUP, virtualKey, static_cast<LPARAM>(0xC0000001u));
    }

private:
    void Send(UINT message, WPARAM keys, D2D1_POINT_2F dip)
    {
        const POINT pixel = Pixel(dip);
        SendMessageW(Hwnd(), message, keys, MAKELPARAM(static_cast<short>(pixel.x), static_cast<short>(pixel.y)));
    }
    AttachedHostWindow _window;
};

class WheelModifierProbe final : public DxUi::Button
{
public:
    using DxUi::Button::Button;

    bool OnMouseWheel(DxUi::ControlHost&, D2D1_POINT_2F, float, UINT modifiers) override
    {
        observedModifiers = modifiers;
        return true;
    }

    std::optional<UINT> observedModifiers;
};

// A recorder that removes and destroys itself from inside its own move callback.
class SelfRemover final : public Recorder
{
public:
    SelfRemover(std::wstring name, Log& log) : Recorder(std::move(name), log, false)
    {
        DeclareHitTestReported(); // a declaration covers exactly its class
    }
    bool OnMouseMove(DxUi::ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override
    {
        static_cast<void>(Recorder::OnMouseMove(host, point, modifiers));
        DxUi::Panel* const parent = owner;
        for (size_t index = 0u; parent && index < parent->GetLogicalChildCount(); ++index)
            if (parent->GetLogicalChild(index) == this)
            {
                std::unique_ptr<DxUi::Control> self = parent->TakeChild(index);
                static_cast<void>(parent->CompactChildren());
                self.reset(); // `this` is gone: nothing below touches a member
                return true;
            }
        return true;
    }
    DxUi::Panel* owner = nullptr;
};

// A Button subclass that overrides nothing about hit testing and declares nothing: the host cannot tell what its hit test
// depends on, so it must never reuse a result while one is in the tree.
class UndeclaredButton final : public DxUi::Button
{
public:
    using DxUi::Button::Button;
};

class ExposedLabel final : public DxUi::Label
{
public:
    using DxUi::Label::Label;
    using DxUi::Label::PrepareVisualContent;
};

[[nodiscard]] D2D1_POINT_2F CenterOf(const DxUi::Control& control) noexcept
{
    const D2D1_RECT_F bounds = control.GetBounds();
    return D2D1::Point2F((bounds.left + bounds.right) * 0.5f, (bounds.top + bounds.bottom) * 0.5f);
}
} // namespace
#pragma warning(pop)

// FX14 on the window host: each move, announced by its cursor query, walks the tree once; the move reuses that walk.
void TestPointerHitFx14WindowHitTestsOncePerMove()
{
    using namespace PerformanceFixtures;
    const RunRecord run = RunWindowFixture(Fx14::kDefinition, Fx14::kVariants[0]);
    for (const std::string_view phase : {std::string_view("enter"), std::string_view("pending"), std::string_view("shown"), std::string_view("leave")})
    {
        const CounterSummary walks  = Summarize(run.Phase(phase), "frame.hitTests");
        const CounterSummary reused = Summarize(run.Phase(phase), "frame.hitTestReuses");
        std::cout << "    FX14 window " << phase << ": hit tests per move " << walks.minimum << '-' << walks.maximum << ", reused " << reused.minimum << '-'
                  << reused.maximum << '\n';
        Require(walks.minimum == 1u && walks.maximum == 1u, "FX14 on the window host: one hit test per pointer move");
        Require(reused.minimum == 1u && reused.maximum == 1u, "the move reuses the hit result of its cursor query");
    }
}

// FX10 on the window host: a live resize runs no IsControlInTree search during preparation and prepares no plain Label.
void TestPointerHitFx10WindowPreparesNoPlainLabelAndSearchesNoTree()
{
    using namespace PerformanceFixtures;
    const RunRecord run = RunWindowFixture(Fx10::kDefinition, Fx10::kVariants[0]);
    for (const std::string_view phase : {std::string_view("sweep"), std::string_view("rest")})
    {
        Require(Summarize(run.Phase(phase), "frame.preparationMembershipSearches").maximum == 0u, "FX10 window: no membership search during preparation");
        Require(Summarize(run.Phase(phase), "frame.plainLabelPreparations").maximum == 0u, "FX10 window: no plain Label is prepared");
    }
}

// The seeded differential: the same scripts on a host that reuses hit results and one that walks for every hit test record
// the same callbacks, in the same order, and leave the same hover, capture, focus and cursor.
void TestPointerHitWindowDifferentialMatchesTheUncachedHitTest()
{
    using namespace PointerHitDifferential;
    constexpr std::array<uint64_t, 4u> kSeeds{0x5EED2901u, 0x5EED2902u, 0x5EED2903u, 0x5EED2904u};
    for (const uint64_t seed : kSeeds)
    {
        for (const bool reportedHole : {true, false})
        {
            // The logs outlive the scenes: detaching a scene still reports hover changes.
            Log cachedLog;
            Log walkedLog;
            NativeHitScene cached(true);
            NativeHitScene walked(false);
            SceneSlots cachedSlots;
            SceneSlots walkedSlots;
            BuildScene(cached, cachedSlots, cachedLog, reportedHole);
            BuildScene(walked, walkedSlots, walkedLog, reportedHole);
            Rng cachedRng{seed};
            Rng walkedRng{seed};
            const WorkCounterScope scope;
            uint64_t reuses = 0u;
            for (size_t step = 0u; step < 160u; ++step)
            {
                const WorkCounterScope stepScope;
                const StepRecord a = Step(cached, cachedSlots, cachedLog, cachedRng);
                reuses += stepScope.Delta().frame.hitTestReuses;
                const StepRecord b = Step(walked, walkedSlots, walkedLog, walkedRng);
                if (a != b)
                {
                    std::cerr << "W2.9 differential (window) seed " << seed << " hole reported " << reportedHole << " step " << step
                              << ":\n  cached: " << a.state << '\n';
                    for (const auto& line : a.lines)
                        std::cerr << "    " << line << '\n';
                    std::cerr << "  walked: " << b.state << '\n';
                    for (const auto& line : b.lines)
                        std::cerr << "    " << line << '\n';
                }
                Require(a == b, "a host that reuses hit results delivers what the uncached hit test delivers");
            }
            std::cout << "    W2.9 differential window seed " << seed << (reportedHole ? " (reported hole)" : " (unreported hole)") << ": 160 steps, " << reuses
                      << " reused hit results, 0 differences\n";
            if (reportedHole)
                Require(reuses > 0u, "the cached scene reused hit results");
            else
                Require(reuses == 0u, "an unreported control in the tree turns reuse off");
        }
    }
}

void TestPointerHitWheelUsesDeliveredModifierState()
{
    NativeHitScene scene(true);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* probe = root->AddChild<WheelModifierProbe>(L"Wheel modifier probe");
    probe->SetBounds(D2D1::RectF(20.0f, 20.0f, 200.0f, 80.0f));
    scene.SetRoot(std::move(root));
    scene.Frame();
    Require(GetFocus() != scene.Hwnd(), "the wheel probe does not take native focus");

    const D2D1_POINT_2F point = CenterOf(*probe);
    const auto checkWheel     = [&](UINT keys, UINT expected)
    {
        probe->observedModifiers.reset();
        scene.Wheel(point, static_cast<float>(WHEEL_DELTA), keys);
        Require(probe->observedModifiers == expected, "the wheel target receives the message keys and host-owned Alt state");
    };
    checkWheel(MK_SHIFT | MK_CONTROL | MK_RBUTTON, MK_SHIFT | MK_CONTROL | MK_RBUTTON);
    SendMessageW(scene.Hwnd(), WM_SYSKEYDOWN, VK_MENU, 1);
    checkWheel(MK_LBUTTON, MK_LBUTTON | DxUi::kModifierAlt);
    SendMessageW(scene.Hwnd(), WM_SYSKEYUP, VK_MENU, static_cast<LPARAM>(0xC0000001u));
    checkWheel(MK_MBUTTON, 0u);
}

// The hit result never outlives its control: removal between the cursor query and its move, removal from inside the
// control's own move callback, root replacement, device loss and detach. Run under ASan Debug.
void TestPointerHitWindowResultNeverOutlivesItsControl()
{
    Log log; // outlives the scene, whose detach reports hover changes
    NativeHitScene scene(true);
    auto root          = std::make_unique<DxUi::Panel>();
    DxUi::Panel* panel = root.get();
    auto* victim       = root->AddChild<Recorder>(L"victim", log);
    victim->SetBounds(D2D1::RectF(20.0f, 20.0f, 200.0f, 80.0f));
    auto* remover  = root->AddChild<SelfRemover>(L"remover", log);
    remover->owner = panel;
    remover->SetBounds(D2D1::RectF(20.0f, 100.0f, 200.0f, 160.0f));
    scene.SetRoot(std::move(root));
    scene.Frame();
    auto& host = scene.Host();

    // Removed and destroyed between the cursor query and the move it announces.
    const D2D1_POINT_2F point = scene.Snap(CenterOf(*victim));
    static_cast<void>(scene.CursorQuery(point));
    Require(host.DebugHasPointerHitResult(), "the cursor query leaves its hit result for the move");
    for (size_t index = 0u; index < panel->GetLogicalChildCount(); ++index)
        if (panel->GetLogicalChild(index) == victim)
        {
            std::unique_ptr<DxUi::Control> taken = panel->TakeChild(index);
            static_cast<void>(panel->CompactChildren());
            taken.reset();
            break;
        }
    scene.Move(point);
    Require(! host.DebugHasPointerHitResult(), "the move's message ends the pointer event");
    Require(host.DebugGetHoveredControl() == panel, "the move hovers what is under the point now, not the destroyed control");

    // Removed and destroyed by itself, inside its own move callback; then a second move at the same point.
    const D2D1_POINT_2F second = scene.Snap(CenterOf(*remover));
    static_cast<void>(scene.CursorQuery(second));
    scene.Move(second);
    Require(log.lines.size() >= 2u && log.lines.back() == "remover move", "the remover received its move and removed itself");
    static_cast<void>(scene.CursorQuery(second));
    scene.Move(second);
    Require(host.DebugGetHoveredControl() == panel, "the second move at the same point finds the panel");

    // Root replacement, device loss and detach drop a pending result.
    static_cast<void>(scene.CursorQuery(second));
    Require(host.DebugHasPointerHitResult(), "a cursor query leaves a result");
    host.SetRoot(std::make_unique<DxUi::Panel>());
    Require(! host.DebugHasPointerHitResult(), "replacing the root drops it");
    static_cast<void>(scene.CursorQuery(second));
    host.DebugSimulateDeviceLoss();
    Require(! host.DebugHasPointerHitResult(), "device loss drops it");
    static_cast<void>(scene.CursorQuery(second));
    host.Detach();
    Require(! host.DebugHasPointerHitResult(), "detach drops it");
}

// One WM_MOUSEMOVE, one OnMouseMove: the reference the embedded host's DispatchPointer Move matches (the same cases in
// Embedded.Tests.PointerHit.h). A window message reports nothing back.
void TestPointerHitWindowMoveReachesItsControlOnce()
{
    using namespace PointerHitDifferential;
    Log log; // outlives the scene, whose detach reports hover changes
    NativeHitScene scene(true);
    const auto cases = RunMoveDeliveryCases(scene,
                                            log,
                                            [&scene](D2D1_POINT_2F dip) -> std::optional<bool>
    {
        scene.Move(dip);
        return std::nullopt;
    });
    constexpr std::array<std::array<size_t, 2u>, 10u> kExpected{{
        {0u, 0u}, // over nothing (first)
        {1u, 0u}, // entering the handler
        {1u, 0u}, // over the handler
        {0u, 1u}, // leaving the handler for the decliner
        {0u, 1u}, // over the decliner
        {0u, 0u}, // over the disabled probe
        {0u, 0u}, // over nothing
        {1u, 0u}, // entering the handler again
        {1u, 0u}, // captured, over the handler
        {1u, 0u}, // captured, over the decliner
    }};
    Require(cases.size() == kExpected.size(), "every move case ran");
    for (const MoveDeliveryCase& seen : cases)
        std::cout << "    window " << seen.name << ": handler " << seen.handlerMoves << ", decliner " << seen.declinerMoves << ", disabled "
                  << seen.disabledMoves << '\n';
    for (size_t index = 0u; index < cases.size(); ++index)
        Require(cases[index].handlerMoves == kExpected[index][0] && cases[index].declinerMoves == kExpected[index][1] && cases[index].disabledMoves == 0u,
                "one window pointer move reaches its control once");
}

// A control whose hit test the host cannot see turns reuse off while it is in the tree; library controls and a control that
// declares its hit test reported keep it.
void TestPointerHitWindowUnreportedControlIsNeverReused()
{
    Log log; // outlives the scene, whose detach reports hover changes
    NativeHitScene scene(true);
    auto root          = std::make_unique<DxUi::Panel>();
    DxUi::Panel* panel = root.get();
    auto* library      = root->AddChild<DxUi::Button>(L"library");
    library->SetBounds(D2D1::RectF(20.0f, 20.0f, 200.0f, 80.0f));
    auto* declared = root->AddChild<Recorder>(L"declared", log);
    declared->SetBounds(D2D1::RectF(20.0f, 100.0f, 200.0f, 160.0f));
    scene.SetRoot(std::move(root));
    scene.Frame();
    Require(library->DebugIsHitTestReported() && declared->DebugIsHitTestReported(), "library and declared controls are reported");

    const auto moveCounts = [&](const DxUi::Control& over)
    {
        const D2D1_POINT_2F point = scene.Snap(CenterOf(over));
        const WorkCounterScope scope;
        static_cast<void>(scene.CursorQuery(point));
        scene.Move(point);
        return scope.Delta().frame;
    };
    auto counts = moveCounts(*library);
    Require(counts.hitTests == 1u && counts.hitTestReuses == 1u, "a library tree walks once per announced move");

    auto* undeclared = panel->AddChild<UndeclaredButton>(L"undeclared");
    undeclared->SetBounds(D2D1::RectF(220.0f, 20.0f, 400.0f, 80.0f));
    scene.Frame();
    Require(! undeclared->DebugIsHitTestReported(), "a consumer subclass of a library control is not reported unless it declares so");
    counts = moveCounts(*library);
    Require(counts.hitTests == 2u && counts.hitTestReuses == 0u, "with an unreported control in the tree every hit test walks");

    for (size_t index = 0u; index < panel->GetLogicalChildCount(); ++index)
        if (panel->GetLogicalChild(index) == undeclared)
        {
            static_cast<void>(panel->TakeChild(index));
            static_cast<void>(panel->CompactChildren());
            break;
        }
    scene.Frame();
    counts = moveCounts(*declared);
    Require(counts.hitTests == 1u && counts.hitTestReuses == 1u, "removing it turns reuse back on");

    // InvalidateHitTest between the cursor query and the move: the move walks again.
    const D2D1_POINT_2F point = scene.Snap(CenterOf(*declared));
    const WorkCounterScope scope;
    static_cast<void>(scene.CursorQuery(point));
    declared->InvalidateHitTest();
    scene.Move(point);
    Require(scope.Delta().frame.hitTests == 2u && scope.Delta().frame.hitTestReuses == 0u, "InvalidateHitTest moves the hit revision");
}

// Plain labels are not prepared; a mnemonic or a typography override set later enables preparation. A label asked to
// prepare for a host it is not attached to is refused (by its GetHost() check: the tree walk is gone).
void TestPointerHitPlainLabelsAreNotPrepared()
{
    NativeHitScene scene(true);
    auto root     = std::make_unique<DxUi::Panel>();
    auto* plain   = root->AddChild<DxUi::Label>(L"Plain");
    auto* marked  = root->AddChild<DxUi::Label>(L"Name");
    auto* styled  = root->AddChild<DxUi::Label>(L"Styled");
    auto* wrapped = root->AddChild<DxUi::Label>(L"Wrapped and aligned text");
    plain->SetBounds(D2D1::RectF(10.0f, 10.0f, 200.0f, 30.0f));
    marked->SetBounds(D2D1::RectF(10.0f, 40.0f, 200.0f, 60.0f));
    styled->SetBounds(D2D1::RectF(10.0f, 70.0f, 200.0f, 100.0f));
    wrapped->SetBounds(D2D1::RectF(10.0f, 110.0f, 120.0f, 160.0f));
    wrapped->SetMultiline(true);
    wrapped->SetAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    wrapped->SetTextColor(D2D1::ColorF(0.8f, 0.1f, 0.1f));
    wrapped->SetFontRole(DxUi::FontRole::Small);
    scene.SetRoot(std::move(root));
    scene.Frame();
    Require(! plain->DebugVisualPreparationEnabled() && ! wrapped->DebugVisualPreparationEnabled(),
            "plain labels (wrapping, alignment, color and font role included) are not prepared");

    const auto layoutsBefore = DxUi::testMnemonicLayoutCreations;
    marked->SetMnemonic(L'N');
    Require(marked->DebugVisualPreparationEnabled(), "a mnemonic set later enables preparation");
    Require(SUCCEEDED(styled->SetTypographyOverride(DxUi::LabelTypography{18.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 0.0f})), "override accepted");
    Require(styled->DebugVisualPreparationEnabled(), "a typography override enables preparation");
    const WorkCounterScope scope;
    scene.Frame();
    Require(DxUi::testMnemonicLayoutCreations == layoutsBefore + 2u, "the next frame prepares exactly the two labels that stopped being plain");
    Require(scope.Delta().frame.plainLabelPreparations == 0u, "and no plain label");

    // Detached: refused without creating a layout.
    ExposedLabel detached(L"Detached");
    detached.SetMnemonic(L'D');
    detached.SetBounds(D2D1::RectF(0.0f, 0.0f, 100.0f, 20.0f));
    const auto beforeDetached = DxUi::testMnemonicLayoutCreations;
    detached.PrepareVisualContent(scene.Host());
    Require(DxUi::testMnemonicLayoutCreations == beforeDetached, "a label not attached to the host is refused");
}

namespace
{
// Hit-test classes for the reporting rules (F7): a consumer class that declares, a subclass of it that does not, and one that
// declares for itself.
// Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class DeclaringWidget : public DxUi::Control
{
public:
    DeclaringWidget()
    {
        DeclareHitTestReported();
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }
};
class UndeclaredWidget : public DeclaringWidget
{
};
class RedeclaringWidget final : public UndeclaredWidget
{
public:
    RedeclaringWidget()
    {
        DeclareHitTestReported();
    }
};
// A Label subclass with its own visual preparation (F4).
class PreparingLabel final : public DxUi::Label
{
public:
    using DxUi::Label::Label;
    size_t prepared = 0u;

protected:
    void PrepareVisualContent(DxUi::ControlHost& host) noexcept override
    {
        ++prepared;
        DxUi::Label::PrepareVisualContent(host);
    }
};
#pragma warning(pop)

void SendCursorQuery(HWND hwnd, HWND target, WORD hitCode, POINT screen)
{
    SendMessageW(hwnd, WM_NCHITTEST, 0u, MAKELPARAM(static_cast<short>(screen.x), static_cast<short>(screen.y)));
    SendMessageW(hwnd, WM_SETCURSOR, reinterpret_cast<WPARAM>(target), MAKELPARAM(hitCode, WM_MOUSEMOVE));
}
} // namespace

// The production cursor-query path, seam-driven (the real-input run is TestPointerHitRealInputReusesTheCursorQuery in the
// interactive Menu suite): WM_NCHITTEST carries the screen point of the input being delivered, WM_SETCURSOR for this window's
// client area opens the event at that point, converted exactly as the mouse message's client point is (here at 144 DPI, a
// non-integer scale, on a window whose screen coordinates are negative), and the WM_MOUSEMOVE reuses it. A non-client cursor
// query and one forwarded from a child window open no event.
void TestPointerHitWindowCursorQueryUsesTheDeliveredPoint()
{
    NativeHitScene scene(true);
    auto& host = scene.Host();
    RECT outer{};
    GetWindowRect(scene.Hwnd(), &outer);
    bool ignored = false;
    static_cast<void>(host.HandleMessage(scene.Hwnd(), WM_DPICHANGED, MAKEWPARAM(144, 144), reinterpret_cast<LPARAM>(&outer), ignored));
    Require(host.GetDpi() == 144.0f, "the host takes 144 DPI");
    auto root     = std::make_unique<DxUi::Panel>();
    auto* buttons = root.get();
    for (int index = 0; index < 4; ++index)
        buttons->AddChild<DxUi::Button>(std::format(L"B{}", index))
            ->SetBounds(D2D1::RectF(10.0f + 60.0f * static_cast<float>(index), 10.0f, 63.0f + 60.0f * static_cast<float>(index), 50.0f));
    scene.SetRoot(std::move(root));
    scene.Frame();
    HWND child = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 4, 4, scene.Hwnd(), nullptr, GetModuleHandleW(nullptr), nullptr);
    Require(child != nullptr, "a child window for a forwarded cursor query");
    const auto destroyChild = wil::scope_exit([child]() noexcept { DestroyWindow(child); });

    for (const LONG x : {17, 23, 101, 157, 233})
    {
        const POINT client{x, 41};
        POINT screen = client;
        Require(ClientToScreen(scene.Hwnd(), &screen) != FALSE, "client to screen");
        Require(screen.x < 0 && screen.y < 0, "the off-screen test window has negative screen coordinates");
        const WorkCounterScope counters;
        SendCursorQuery(scene.Hwnd(), scene.Hwnd(), HTCLIENT, screen);
        SendMessageW(scene.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(static_cast<short>(client.x), static_cast<short>(client.y)));
        const auto work = counters.Delta().frame;
        Require(work.hitTests == 1u && work.hitTestReuses == 1u, "the move reuses the hit test of the cursor query its WM_NCHITTEST located");
        scene.Frame(); // W3.7: the move's frame renders and retires before the next move, as on an idle window
    }
    const POINT client{101, 41};
    POINT screen = client;
    Require(ClientToScreen(scene.Hwnd(), &screen) != FALSE, "client to screen");
    {
        const WorkCounterScope counters;
        SendCursorQuery(scene.Hwnd(), scene.Hwnd(), HTCAPTION, screen);
        SendMessageW(scene.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(static_cast<short>(client.x), static_cast<short>(client.y)));
        Require(counters.Delta().frame.hitTestReuses == 0u, "a non-client cursor query opens no event");
    }
    scene.Frame();
    {
        const WorkCounterScope counters;
        SendCursorQuery(scene.Hwnd(), child, HTCLIENT, screen);
        Require(! host.DebugHasPointerHitResult(), "a cursor query forwarded from a child window opens no event");
        SendMessageW(scene.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(static_cast<short>(client.x), static_cast<short>(client.y)));
        Require(counters.Delta().frame.hitTestReuses == 0u, "and the move walks the tree");
    }
}

// W2.9 with W3.7: a move a paced host holds while a frame is in flight (here: a test-owned frame-latency object without a free
// unit) is dispatched at the next paced frame with the hit result its cursor query left, so one walk still serves the cursor
// query, the hover and the dispatch. Merged moves keep the latest move's result, and a change between the cursor query and the
// dispatch (a bounds change moves the interaction revision) costs exactly one more walk.
void TestPointerHitHeldMoveReusesItsCursorQuery()
{
    NativeHitScene scene(true);
    auto& host = scene.Host();
    auto root  = std::make_unique<DxUi::Panel>();
    std::array<DxUi::Button*, 4u> buttons{};
    for (size_t index = 0u; index < buttons.size(); ++index)
    {
        const float left = 10.0f + 60.0f * static_cast<float>(index);
        buttons[index]   = root->AddChild<DxUi::Button>(std::format(L"B{}", index));
        buttons[index]->SetBounds(D2D1::RectF(left, 10.0f, left + 53.0f, 50.0f));
    }
    scene.SetRoot(std::move(root));
    scene.Frame();
    wil::unique_handle units;
    const auto restorePacer = wil::scope_exit([&]() noexcept { host.DebugSetFramePacerWaitableForTest(nullptr); });
    // Each case starts idle (the previous case's frame rendered unpaced) with no free unit: a move that arrives now is held for
    // the next paced frame.
    const auto holdMoves = [&]()
    {
        host.DebugSetFramePacerWaitableForTest(nullptr);
        scene.Frame();
        units.reset(CreateSemaphoreW(nullptr, 0, 64, nullptr));
        Require(units.is_valid(), "the test's frame-latency object");
        host.DebugSetFramePacerWaitableForTest(units.get());
        const auto state = host.DebugGetFramePacerStateForTest();
        Require(state.paced && ! state.credit && ! state.pointerMovePending, "the paced host holds no credit");
    };
    // As Windows delivers a move: WM_NCHITTEST with the screen point, the client cursor query, then the move.
    const auto deliver = [&](D2D1_POINT_2F dip)
    {
        const POINT client = scene.Pixel(dip);
        POINT screen       = client;
        Require(ClientToScreen(scene.Hwnd(), &screen) != FALSE, "client to screen");
        SendCursorQuery(scene.Hwnd(), scene.Hwnd(), HTCLIENT, screen);
        SendMessageW(scene.Hwnd(), WM_MOUSEMOVE, 0u, MAKELPARAM(static_cast<short>(client.x), static_cast<short>(client.y)));
        Require(host.DebugGetFramePacerStateForTest().pointerMovePending, "the move is held while the frame is in flight");
    };
    // The frame in flight retires; the paced frame dispatches the held move. Bounded by the test watchdog.
    const auto retire = [&]()
    {
        Require(ReleaseSemaphore(units.get(), 1, nullptr) != FALSE, "a frame retires");
        MSG message{};
        while (host.DebugGetFramePacerStateForTest().pointerMovePending)
        {
            while (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE) != FALSE)
            {
                if (message.message == WM_MOUSELEAVE && message.hwnd == scene.Hwnd())
                    continue;
                static_cast<void>(DispatchQueuedMessageForTest(message));
            }
            if (host.DebugGetFramePacerStateForTest().pointerMovePending)
                static_cast<void>(MsgWaitForMultipleObjectsEx(0u, nullptr, 20u, QS_ALLINPUT, MWMO_INPUTAVAILABLE));
        }
    };
    const auto report = [](const char* name, const DxUi::Detail::WorkCounters& delta)
    {
        std::cout << "    [W2.9] held " << name << ": hitTests=" << delta.frame.hitTests << " hitTestReuses=" << delta.frame.hitTestReuses
                  << " movesHeld=" << delta.frame.pointerMovesCoalesced << " moveDispatches=" << delta.frame.pointerMoveDispatches << "\n";
    };

    holdMoves();
    {
        const WorkCounterScope counters;
        deliver(D2D1::Point2F(30.0f, 30.0f));
        retire();
        const auto delta = counters.Delta();
        report("move", delta);
        Require(delta.frame.pointerMovesCoalesced == 1u && delta.frame.pointerMoveDispatches == 1u, "one move was held and dispatched");
        Require(delta.frame.hitTests == 1u && delta.frame.hitTestReuses == 1u, "the held move's dispatch reuses the walk of its cursor query");
    }
    holdMoves();
    {
        const WorkCounterScope counters;
        deliver(D2D1::Point2F(80.0f, 30.0f));
        deliver(D2D1::Point2F(95.0f, 30.0f));
        retire();
        const auto delta = counters.Delta();
        report("merged moves", delta);
        Require(delta.frame.pointerMovesCoalesced == 2u && delta.frame.pointerMoveDispatches == 1u, "two moves merged into one dispatch");
        Require(delta.frame.hitTests == 2u && delta.frame.hitTestReuses == 1u, "the dispatch reuses the latest move's cursor query walk");
    }
    holdMoves();
    {
        const WorkCounterScope counters;
        deliver(D2D1::Point2F(140.0f, 30.0f));
        // Between the cursor query and the dispatch the tree changes (another button's bounds: the interaction revision).
        buttons[3]->SetBounds(D2D1::RectF(190.0f, 12.0f, 243.0f, 50.0f));
        retire();
        const auto delta = counters.Delta();
        report("move after a bounds change", delta);
        Require(delta.frame.pointerMoveDispatches == 1u && delta.frame.hitTests == 2u && delta.frame.hitTestReuses == 0u,
                "a revision moved after the cursor query: the dispatch walks once more");
    }
}

// F6/F7: why a host reuses nothing, the declaration covering exactly its class, and the count of a control destroyed while
// still attached through the legacy GetChildren() span.
void TestPointerHitWindowReportsWhyReuseIsOff()
{
    NativeHitScene scene(true);
    auto& host         = scene.Host();
    auto root          = std::make_unique<DxUi::Panel>();
    DxUi::Panel* panel = root.get();
    auto* declaring    = panel->AddChild<DeclaringWidget>();
    scene.SetRoot(std::move(root));
    Require(declaring->DebugIsHitTestReported() && host.DebugGetUnreportedHitControlCount() == 0u && host.DebugGetFirstUnreportedHitControlType() == nullptr,
            "a declaring consumer class is reported");

    struct TraceProbe
    {
        size_t reuseOff = 0u;
    } probe;
    DxUi::Detail::Trace::InstallSinkForTest(
        [](void* context, const DxUi::Detail::Trace::Record& record) noexcept
    {
        if (record.event == DxUi::Detail::Trace::Event::HitReuseOff)
            ++static_cast<TraceProbe*>(context)->reuseOff;
    },
        &probe);
    const auto removeSink = wil::scope_exit([]() noexcept { DxUi::Detail::Trace::InstallSinkForTest(nullptr, nullptr); });
    auto* undeclared      = panel->AddChild<UndeclaredWidget>();
    auto* redeclaring     = panel->AddChild<RedeclaringWidget>();
    Require(! undeclared->DebugIsHitTestReported(), "a subclass of a declaring class is not reported until it declares for itself");
    Require(redeclaring->DebugIsHitTestReported(), "a subclass that declares for itself is reported");
    Require(host.DebugGetUnreportedHitControlCount() == 1u, "the host counts the one unreported control");
    const char* const type = host.DebugGetFirstUnreportedHitControlType();
    Require(type && std::string_view(type).find("UndeclaredWidget") != std::string_view::npos, "and names its type");
    Require(probe.reuseOff == 1u, "one trace event says the host stopped reusing hit results");

    // Destroyed while attached, through the legacy span: the count goes back to 0.
    for (std::unique_ptr<DxUi::Control>& slot : panel->GetChildren())
        if (slot.get() == undeclared)
            slot.reset();
    Require(host.DebugGetUnreportedHitControlCount() == 0u, "a control destroyed while attached leaves the count");
    static_cast<void>(panel->CompactChildren());
}

// F4/F5: a Label subclass keeps its visual preparation; a label that was non-plain and is plain again stops being prepared.
void TestPointerHitLabelSubclassAndReplainedLabel()
{
    NativeHitScene scene(true);
    auto root      = std::make_unique<DxUi::Panel>();
    auto* subclass = root->AddChild<PreparingLabel>(L"Subclass");
    auto* label    = root->AddChild<DxUi::Label>(L"Name");
    subclass->SetBounds(D2D1::RectF(10.0f, 10.0f, 200.0f, 30.0f));
    label->SetBounds(D2D1::RectF(10.0f, 40.0f, 200.0f, 60.0f));
    label->SetMnemonic(L'N');
    scene.SetRoot(std::move(root));
    scene.Frame();
    Require(subclass->DebugVisualPreparationEnabled() && subclass->prepared >= 1u, "a Label subclass is prepared as before");
    Require(label->DebugVisualPreparationEnabled(), "a label with a mnemonic is prepared");

    label->SetMnemonic(L'\0');
    Require(! label->DebugVisualPreparationEnabled(), "clearing its mnemonic makes it plain again");
    const WorkCounterScope counters;
    label->SetBounds(D2D1::RectF(10.0f, 40.0f, 240.0f, 64.0f));
    subclass->SetBounds(D2D1::RectF(10.0f, 10.0f, 240.0f, 34.0f));
    const size_t before = subclass->prepared;
    scene.Frame();
    Require(subclass->prepared > before, "the resized subclass is prepared");
    // The subclass is plain too and reaches Label::PrepareVisualContent by design; the plain-again Label adds nothing.
    Require(counters.Delta().frame.plainLabelPreparations == subclass->prepared - before, "a resized plain-again label is not prepared");

    Require(SUCCEEDED(label->SetTypographyOverride(DxUi::LabelTypography{18.0f, DWRITE_FONT_WEIGHT_NORMAL, 0.0f})) && label->DebugVisualPreparationEnabled(),
            "an override enables preparation");
    static_cast<void>(label->SetTypographyOverride(std::nullopt));
    Require(! label->DebugVisualPreparationEnabled(), "clearing it disables preparation again");
}
