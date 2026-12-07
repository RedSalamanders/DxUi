#include "Controls.Tests.AccessibilityScrolledControls.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Embedded.Tests.EmbeddedUiaBridge.h"
#include "GraphicsFixture.h"
#include "Support.Tests.FailureHost.h"
#include "Support.Tests.UiaTestClient.h"

#include <array>
#include <cstdlib>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

// What a UI Automation client reads of the controls of a scrolled form: IsOffscreen and BoundingRectangle of each text field,
// before and after three wheel notches. A control the viewport of its ScrollPanel shows nothing of keeps its element, has no
// rectangle and is offscreen; a control the viewport cuts is onscreen with the rectangle of the part it shows.
namespace
{
constexpr UINT kWidth        = 320u;
constexpr UINT kHeight       = 200u;
constexpr size_t kRows       = 8u;
constexpr float kFieldLeft   = 16.0f;
constexpr float kFieldRight  = 176.0f;
constexpr float kFirstTop    = 12.0f;
constexpr float kRowPitch    = 32.0f;
constexpr float kFieldHeight = 28.0f;
// The panel's viewport runs from y 8 to y 88, and one wheel notch scrolls a ScrollPanel by 40 DIPs.
constexpr D2D1_RECT_F kPanel{8.0f, 8.0f, 208.0f, 88.0f};
constexpr float kThreeNotches = 120.0f;
// A point of the viewport that no field covers, so the panel itself takes the wheel.
constexpr D2D1_POINT_2F kWheelPoint{12.0f, 30.0f};
constexpr double kEmbeddedOrigin = -32000.0; // Where EmbeddedUiaTest::Bridge places the view on the screen.

// The part of a row's field that the viewport shows, as its top and bottom in view DIPs; none when it shows nothing of it.
struct Shown
{
    float top    = 0.0f;
    float bottom = 0.0f;
};
using Rows = std::array<std::optional<Shown>, kRows>;

// Row n's field is at y 12 + 32 n and 28 DIPs high. Before the scroll rows 0 and 1 are whole, the viewport's bottom edge cuts
// row 2 and rows 3 to 7 are below it.
constexpr Rows kBefore{{Shown{12.0f, 40.0f}, Shown{44.0f, 72.0f}, Shown{76.0f, 88.0f}, std::nullopt, std::nullopt, std::nullopt, std::nullopt, std::nullopt}};
// After three notches (120 DIPs) rows 0 to 2 are above the viewport, its top edge cuts row 3, rows 4 and 5 are whole, its
// bottom edge cuts row 6 and row 7 is below it.
constexpr Rows kAfter{
    {std::nullopt, std::nullopt, std::nullopt, Shown{8.0f, 16.0f}, Shown{20.0f, 48.0f}, Shown{52.0f, 80.0f}, Shown{84.0f, 88.0f}, std::nullopt}};

enum class Hosting
{
    Window,
    Embedded,
};

// What the client read of one field.
struct Reading
{
    bool offscreen = false;
    RECT rectangle{};
};
using Readings   = std::array<Reading, kRows>;
using Rectangles = std::array<RECT, kRows>;

// Everything the test asserts, read while the scene lived and checked after it is gone.
struct Observation
{
    Readings before{};
    Readings held{};  // After the scroll, through the elements found before it.
    Readings fresh{}; // After the scroll, through elements found again.
    Rectangles expectedBefore{};
    Rectangles expectedAfter{};
};

struct Scene final
{
    explicit Scene(Hosting hosting)
    {
        if (hosting == Hosting::Window)
        {
            window   = std::make_unique<AttachedHostWindow>();
            controls = &window->Host();
        }
        else
        {
            RequireSucceeded(graphics.Create(), "create a WARP device for the embedded scrolled form");
            std::shared_ptr<DxUi::GraphicsDevice> pool;
            RequireSucceeded(DxUi::GraphicsDevice::Create(graphics.device.get(), pool), "create the embedded scrolled form's graphics pool");
            RequireSucceeded(view.Attach(std::move(pool), StoppedTestClock()), "attach the embedded scrolled form to borrowed graphics");
            controls = &view.Controls();
        }
        auto root = std::make_unique<DxUi::Panel>();
        scroll    = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(kPanel);
        for (size_t row = 0u; row < kRows; ++row)
        {
            const float top = kFirstTop + kRowPitch * static_cast<float>(row);
            auto* field     = scroll->AddChild<DxUi::TextField>(std::format(L"Value {}", row));
            field->SetAccessibleName(std::format(L"Field {}", row));
            field->SetBounds(D2D1::RectF(kFieldLeft, top, kFieldRight, top + kFieldHeight));
        }
        scroll->SetContentHeight(kFirstTop + kRowPitch * static_cast<float>(kRows));
        controls->SetRoot(std::move(root));
        if (hosting == Hosting::Embedded)
        {
            RequireSucceeded(PrepareEmbeddedContentForTests(view, kWidth, kHeight), "prepare the embedded scrolled form before accessibility attachment");
            bridge = std::make_unique<EmbeddedUiaTest::Bridge>(view, kWidth, kHeight);
            RequireSucceeded(bridge->Attach(false, 0x5343'524F'4C4C'0001ull), "attach the embedded scrolled form's application UIA bridge");
        }
        const D2D1_RECT_F viewport = scroll->GetViewportRect();
        Require(viewport.top == kPanel.top && viewport.bottom == kPanel.bottom && viewport.left <= kFieldLeft && viewport.right >= kFieldRight,
                "the viewport is 80 DIPs high and as wide as the fields");
        Pump();
    }

    ~Scene()
    {
        bridge.reset();
        view.Detach();
    }

    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;

    void Pump() const
    {
        if (window)
            window->PumpMessages();
        else
            bridge->Pump();
    }

    [[nodiscard]] HWND Hwnd() const noexcept
    {
        return window ? window->Hwnd() : bridge->Hwnd();
    }

    // Three wheel notches as each host receives them: a window message, or the application's pointer event followed by the
    // preparation and accessibility update of its next frame.
    void ScrollThreeNotches()
    {
        if (window)
        {
            const POINT point = window->Host().DipPointToScreenPoint(kWheelPoint);
            static_cast<void>(SendMessageW(window->Hwnd(), WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-3 * WHEEL_DELTA)), MAKELPARAM(point.x, point.y)));
            SettleScrollMotionForTest(window->Host(), *scroll); // a notch animates (W5.7): land it as the following frames would
        }
        else
        {
            Require(view.DispatchPointer({.action     = DxUi::PointerAction::Wheel,
                                          .xPixels    = kWheelPoint.x,
                                          .yPixels    = kWheelPoint.y,
                                          .wheelDelta = -3.0f * static_cast<float>(WHEEL_DELTA)}),
                    "the embedded view takes the wheel");
            SettleScrollMotionForTest(view.Controls(), *scroll); // a notch animates (W5.7): land it as the following frames would
            RequireSucceeded(PrepareEmbeddedContentForTests(view, kWidth, kHeight), "prepare the embedded scrolled form after the wheel");
            RequireSucceeded(bridge->Update(), "publish the embedded scrolled form after the wheel");
        }
        Require(scroll->GetScrollOffset() == kThreeNotches, "three wheel notches scroll the panel by 120 DIPs");
        Pump();
    }

    // The screen rectangle of the part of each row the viewport shows; all zeros for a row it shows nothing of.
    [[nodiscard]] Rectangles ScreenRectangles(const Rows& rows) const
    {
        Rectangles rectangles{};
        for (size_t row = 0u; row < kRows; ++row)
        {
            if (! rows[row])
                continue;
            if (window)
            {
                const POINT topLeft     = window->Host().DipPointToScreenPoint(D2D1::Point2F(kFieldLeft, rows[row]->top));
                const POINT bottomRight = window->Host().DipPointToScreenPoint(D2D1::Point2F(kFieldRight, rows[row]->bottom));
                rectangles[row]         = RECT{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
            }
            else
            {
                // The view is prepared at 96 DPI, so a DIP is a pixel.
                const auto screen = [](float dip) noexcept { return static_cast<LONG>(kEmbeddedOrigin + static_cast<double>(dip)); };
                rectangles[row]   = RECT{screen(kFieldLeft), screen(rows[row]->top), screen(kFieldRight), screen(rows[row]->bottom)};
            }
        }
        return rectangles;
    }

    GraphicsFixture graphics;
    DxUi::EmbeddedHost view;
    std::unique_ptr<AttachedHostWindow> window;
    std::unique_ptr<EmbeddedUiaTest::Bridge> bridge;
    DxUi::ControlHost* controls = nullptr;
    DxUi::ScrollPanel* scroll   = nullptr;
};

using Elements = std::array<UiaTest::ElementId, kRows>;

// The eight fields as the client reaches them from the window, each an Edit element named after its row.
void CollectFields(UiaTest::Client& client, UiaTest::ElementId parent, size_t depth, Elements& found)
{
    Require(depth < 6u, "the client's walk to the fields is bounded");
    for (const UiaTest::ElementId child : client.Children(parent))
    {
        const UiaTest::ElementInfo info = client.Describe(child);
        bool isField                    = false;
        for (size_t row = 0u; row < kRows && ! isField; ++row)
        {
            if (info.controlType == UIA_EditControlTypeId && info.name == std::format(L"Field {}", row))
            {
                Require(found[row] == 0u, "each field is one element");
                found[row] = child;
                isField    = true;
            }
        }
        if (! isField)
            CollectFields(client, child, depth + 1u, found);
    }
}

[[nodiscard]] Elements FindFields(UiaTest::Client& client)
{
    Elements found{};
    CollectFields(client, client.Root(), 0u, found);
    for (const UiaTest::ElementId element : found)
        Require(element != 0u, "a field stays an element of the content view whatever the viewport shows of it");
    return found;
}

[[nodiscard]] Readings Read(UiaTest::Client& client, const Elements& elements)
{
    Readings readings{};
    for (size_t row = 0u; row < kRows; ++row)
    {
        Reading& reading = readings[row];
        RequireSucceeded(client.Perform("IsOffscreen and BoundingRectangle of a field",
                                        [&reading, id = elements[row]](UiaTest::Session& session)
        {
            IUIAutomationElement* const element = session.Get(id);
            if (! element)
                return E_INVALIDARG;
            BOOL offscreen = FALSE;
            RETURN_IF_FAILED(element->get_CurrentIsOffscreen(&offscreen));
            reading.offscreen = offscreen != FALSE;
            return element->get_CurrentBoundingRectangle(&reading.rectangle);
        }),
                         "the client reads a field's IsOffscreen and BoundingRectangle");
    }
    return readings;
}

[[nodiscard]] Observation Observe(Hosting hosting)
{
    Observation observation;
    Scene scene(hosting);
    UiaTest::Client client(scene.Hwnd(), {}, [&scene]() { scene.Pump(); });
    const Elements held        = FindFields(client);
    observation.expectedBefore = scene.ScreenRectangles(kBefore);
    observation.before         = Read(client, held);
    scene.ScrollThreeNotches();
    observation.expectedAfter = scene.ScreenRectangles(kAfter);
    observation.held          = Read(client, held);
    observation.fresh         = Read(client, FindFields(client));
    return observation;
}

[[nodiscard]] bool Near(const RECT& actual, const RECT& expected) noexcept
{
    const auto near1 = [](LONG a, LONG b) noexcept { return std::abs(a - b) <= 1; };
    return near1(actual.left, expected.left) && near1(actual.top, expected.top) && near1(actual.right, expected.right) && near1(actual.bottom, expected.bottom);
}

// IsOffscreen is true exactly for a row the viewport shows nothing of, whose rectangle is empty; any other row has the screen
// rectangle of the part shown, so a row the viewport cuts is onscreen with less than its whole height.
[[nodiscard]] bool Verify(const char* host, const char* phase, const Rows& rows, const Rectangles& expected, const Readings& readings)
{
    bool agreed = true;
    for (size_t row = 0u; row < kRows; ++row)
    {
        const Reading& reading  = readings[row];
        const bool shown        = rows[row].has_value();
        const bool whole        = shown && rows[row]->bottom - rows[row]->top == kFieldHeight;
        const char* const state = ! shown ? "outside the viewport" : whole ? "whole in the viewport" : "cut by the viewport";
        const RECT& r           = reading.rectangle;
        const RECT& e           = expected[row];
        const std::string what = std::format("{} host, {}, field {} ({}): IsOffscreen {}, BoundingRectangle {},{},{},{} (expected IsOffscreen {}, {},{},{},{})",
                                             host,
                                             phase,
                                             row,
                                             state,
                                             reading.offscreen,
                                             r.left,
                                             r.top,
                                             r.right,
                                             r.bottom,
                                             ! shown,
                                             e.left,
                                             e.top,
                                             e.right,
                                             e.bottom);
        std::cerr << "    [scrolled] " << what << '\n';
        const bool empty = r.left == 0 && r.top == 0 && r.right == 0 && r.bottom == 0;
        if (! CheckDxUiTestResult(reading.offscreen == ! shown, (what + ": IsOffscreen says whether the viewport shows none of the field").c_str()))
            agreed = false;
        if (! CheckDxUiTestResult(shown ? Near(r, e) && r.bottom > r.top && r.right > r.left : empty,
                                  (what + ": BoundingRectangle is the part of the field the viewport shows").c_str()))
            agreed = false;
    }
    return agreed;
}

void VerifyAll(const char* host, const Observation& observation)
{
    const bool before = Verify(host, "before the scroll", kBefore, observation.expectedBefore, observation.before);
    const bool held   = Verify(host, "after three notches (elements held from before)", kAfter, observation.expectedAfter, observation.held);
    const bool fresh  = Verify(host, "after three notches (elements found again)", kAfter, observation.expectedAfter, observation.fresh);
    static_cast<void>(CheckDxUiTestResult(before && held && fresh, "a scrolled control's IsOffscreen agrees with its BoundingRectangle"));
}
} // namespace

void TestAccessibilityScrolledControlsWindowOffscreenAgreesWithBounds()
{
    VerifyAll("window", Observe(Hosting::Window));
}

void TestAccessibilityScrolledControlsEmbeddedOffscreenAgreesWithBounds()
{
    // An application's embedded bridge owns a pumping STA: the embedded case gets its own apartment and activation guard.
    Observation observation;
    RequireSucceeded(DxUiFailureTests::RunRetainedAccessibilitySta(
                         [&observation]()
    {
        DxUi::TestSupport::ScopedWindowActivationBlocker activation;
        Require(activation.Start(), "the embedded scrolled form's application STA refuses activation");
        observation = Observe(Hosting::Embedded);
    }),
                     "run the embedded scrolled form in a retained application STA");
    VerifyAll("embedded", observation);
}

void TestAccessibilityScrolledPasswordRevealButtonTracksClipAndOffscreen()
{
    const auto runCase = [](Hosting hosting)
    {
        std::unique_ptr<AttachedHostWindow> window;
        GraphicsFixture graphics;
        DxUi::EmbeddedHost view;
        std::unique_ptr<EmbeddedUiaTest::Bridge> bridge;
        DxUi::ControlHost* controls = nullptr;
        uint64_t clockMs            = 10'000u;
        if (hosting == Hosting::Window)
        {
            window   = std::make_unique<AttachedHostWindow>();
            controls = &window->Host();
            window->Host().DebugSetAnimationClockForTest(clockMs);
        }
        else
        {
            RequireSucceeded(graphics.Create(), "create WARP device for scrolled password reveal test");
            std::shared_ptr<DxUi::GraphicsDevice> pool;
            RequireSucceeded(DxUi::GraphicsDevice::Create(graphics.device.get(), pool), "create graphics pool for scrolled password reveal test");
            DxUi::EmbeddedCallbacks callbacks{};
            callbacks.context   = &clockMs;
            callbacks.nowTickMs = [](void* ctx) noexcept { return *static_cast<const uint64_t*>(ctx); };
            RequireSucceeded(view.Attach(std::move(pool), callbacks), "attach embedded scrolled password reveal view");
            controls = &view.Controls();
        }
        const auto clearClock = wil::scope_exit([&]
        {
            if (window)
                window->Host().DebugSetAnimationClockForTest(std::nullopt);
        });

        auto root    = std::make_unique<DxUi::Panel>();
        auto* scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(10.0f, 20.0f, 260.0f, 100.0f));
        scroll->SetContentHeight(300.0f);
        auto* field = scroll->AddChild<DxUi::TextField>(L"secret-token");
        field->SetAccessibleName(L"Secret");
        field->SetMasked(true);
        field->SetPasswordRevealMode(DxUi::PasswordRevealMode::Peek);
        field->SetBounds(D2D1::RectF(16.0f, 20.0f, 220.0f, 52.0f));
        controls->SetRoot(std::move(root));
        controls->SetFocusControl(field, false);
        Require(field->IsPasswordRevealButtonVisibleForAccessibility(), "focused non-empty password field exposes reveal button");

        const auto syncHost = [&]
        {
            clockMs += 200u;
            if (window)
            {
                window->Host().DebugSetAnimationClockForTest(clockMs);
                window->PumpMessages();
            }
            else
            {
                static_cast<void>(view.AdvanceAnimation(clockMs));
                RequireSucceeded(view.Prepare(kWidth, kHeight, 96.0f), "prepare scrolled password view");
                RequireSucceeded(bridge->Update(), "publish scrolled password view");
                bridge->Pump();
            }
        };
        if (hosting == Hosting::Embedded)
        {
            RequireSucceeded(view.Prepare(kWidth, kHeight, 96.0f), "prepare initial embedded password view");
            bridge = std::make_unique<EmbeddedUiaTest::Bridge>(view, kWidth, kHeight);
            RequireSucceeded(bridge->Attach(true, 0x5245'5645'414C'0001ull), "attach embedded password reveal UIA bridge");
            bridge->Pump();
        }
        else
            window->PumpMessages();

        const HWND hwnd = window ? window->Hwnd() : bridge->Hwnd();
        UiaTest::Client client(hwnd,
                               {},
                               [&]
        {
            if (window)
                window->PumpMessages();
            else
                bridge->Pump();
        });

        const UiaTest::ElementId fieldEl = [&]
        {
            std::function<UiaTest::ElementId(UiaTest::ElementId)> findField = [&](UiaTest::ElementId parent) -> UiaTest::ElementId
            {
                for (const auto child : client.Children(parent))
                {
                    const auto info = client.Describe(child);
                    if (info.controlType == UIA_EditControlTypeId && info.name == L"Secret")
                        return child;
                    if (const auto nested = findField(child); nested != 0u)
                        return nested;
                }
                return 0u;
            };
            return findField(client.Root());
        }();
        Require(fieldEl != 0u, "password field appears in UIA tree");
        const auto children = client.Children(fieldEl);
        Require(children.size() == 1u, "focused password field exposes its reveal button child");
        const UiaTest::ElementId revealEl = children.front();

        const auto readRevealState = [&](bool& offscreen, bool& enabled, bool& isControl, bool& isContent, RECT& rect, std::wstring& name)
        {
            RequireSucceeded(client.Perform("read reveal button properties",
                                            [&](UiaTest::Session& session)
            {
                IUIAutomationElement* const element = session.Get(revealEl);
                if (! element)
                    return E_INVALIDARG;
                BOOL bOff = FALSE, bEn = FALSE, bCtrl = FALSE, bCont = FALSE;
                BSTR bName = nullptr;
                RETURN_IF_FAILED(element->get_CurrentIsOffscreen(&bOff));
                RETURN_IF_FAILED(element->get_CurrentIsEnabled(&bEn));
                RETURN_IF_FAILED(element->get_CurrentIsControlElement(&bCtrl));
                RETURN_IF_FAILED(element->get_CurrentIsContentElement(&bCont));
                RETURN_IF_FAILED(element->get_CurrentName(&bName));
                const auto freeName = wil::scope_exit([&] { SysFreeString(bName); });
                RETURN_IF_FAILED(element->get_CurrentBoundingRectangle(&rect));
                offscreen = bOff != FALSE;
                enabled   = bEn != FALSE;
                isControl = bCtrl != FALSE;
                isContent = bCont != FALSE;
                name      = bName ? std::wstring(bName, SysStringLen(bName)) : std::wstring{};
                return S_OK;
            }),
                             "read reveal button UIA state");
        };

        bool offscreen = false, enabled = false, isCtrl = false, isCont = false;
        RECT initialRect{};
        std::wstring revealName;
        readRevealState(offscreen, enabled, isCtrl, isCont, initialRect, revealName);
        Require(! offscreen && enabled && isCtrl && isCont && ! revealName.empty(), "visible reveal button is onscreen, enabled, content/control, and named");
        Require(initialRect.right > initialRect.left && initialRect.bottom > initialRect.top, "visible reveal button has non-empty BoundingRectangle");

        const int initialHeight       = initialRect.bottom - initialRect.top;
        const D2D1_RECT_F revealDip   = field->GetPasswordRevealButtonAccessibilityRect();
        const D2D1_RECT_F viewportDip = scroll->GetViewportRect();
        const float partialOffset     = (revealDip.top - viewportDip.top) + (revealDip.bottom - revealDip.top) * 0.5f;
        const float fullClipOffset    = (revealDip.bottom - viewportDip.top) + 4.0f;
        scroll->SetScrollOffset(partialOffset);
        syncHost();
        RECT partialRect{};
        readRevealState(offscreen, enabled, isCtrl, isCont, partialRect, revealName);
        Require(! offscreen && enabled && isCtrl && isCont, "partially clipped reveal button stays onscreen and preserves enabled/content/control properties");
        Require(partialRect.bottom > partialRect.top && (partialRect.bottom - partialRect.top) < initialHeight,
                "partially clipped reveal button reports reduced clipped height");

        // Scroll completely past the top clip.
        scroll->SetScrollOffset(fullClipOffset);
        syncHost();
        RECT hiddenRect{};
        readRevealState(offscreen, enabled, isCtrl, isCont, hiddenRect, revealName);
        Require(offscreen && enabled && isCtrl && isCont,
                "fully clipped reveal button reports IsOffscreen == true while preserving enabled/content/control properties");
        Require(hiddenRect.left == 0 && hiddenRect.top == 0 && hiddenRect.right == 0 && hiddenRect.bottom == 0,
                "fully clipped reveal button reports empty BoundingRectangle");
        Require(client.Children(fieldEl).size() == 1u, "fully clipped reveal button stays reachable in UIA navigation");

        // Scroll back into view.
        scroll->SetScrollOffset(0.0f);
        syncHost();
        RECT restoredRect{};
        readRevealState(offscreen, enabled, isCtrl, isCont, restoredRect, revealName);
        Require(! offscreen && restoredRect.left == initialRect.left && restoredRect.top == initialRect.top && restoredRect.right == initialRect.right &&
                    restoredRect.bottom == initialRect.bottom,
                "restoring scroll returns reveal button to onscreen with original BoundingRectangle");
    };

    runCase(Hosting::Window);
    RequireSucceeded(DxUiFailureTests::RunRetainedAccessibilitySta(
                         [&]
    {
        DxUi::TestSupport::ScopedWindowActivationBlocker activation;
        Require(activation.Start(), "embedded password reveal STA refuses activation");
        runCase(Hosting::Embedded);
    }),
                     "run embedded scrolled password reveal case in retained STA");
}

void TestAccessibilityScrolledControlsRaiseBoundsAndOffscreenEventsWithCoalescing()
{
    const auto previousListening = DxUi::DebugGetAccessibilitySystemListenersForTest();
    const auto restoreListening  = wil::scope_exit([&] { DxUi::DebugSetAccessibilitySystemListenersForTest(previousListening); });

    struct RecordedEventList final
    {
        std::vector<long> ids;
        static void Record(const DxUi::AccessibilityRaisedEventForTest& event, void* ctx) noexcept
        {
            if (event.kind == DxUi::AccessibilityRaisedEventKindForTest::Property)
                static_cast<RecordedEventList*>(ctx)->ids.push_back(event.id);
        }
    };

    // 1. No listening client -> zero extra UIA event work on scroll.
    {
        DxUi::DebugSetAccessibilitySystemListenersForTest(false);
        RecordedEventList recorded;
        DxUi::DebugSetAccessibilityEventRecorderForTest(&RecordedEventList::Record, &recorded);
        const auto clearRec = wil::scope_exit([] { DxUi::DebugSetAccessibilityEventRecorderForTest(nullptr, nullptr); });

        AttachedHostWindow window;
        // The listener override leaves provider requests active. Keep this window free of desktop client requests.
        window.SetMessageObserver([](void*, UINT message, WPARAM, LPARAM) noexcept { return message == WM_GETOBJECT; }, nullptr);
        auto root    = std::make_unique<DxUi::Panel>();
        auto* scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(8.0f, 8.0f, 220.0f, 88.0f));
        scroll->SetContentHeight(300.0f);
        auto* field = scroll->AddChild<DxUi::TextField>(L"val");
        field->SetBounds(D2D1::RectF(12.0f, 12.0f, 180.0f, 44.0f));
        window.Host().SetRoot(std::move(root));
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();

        scroll->SetScrollOffset(120.0f);
        window.PumpMessages();
        Require(recorded.ids.empty(), "scroll raises zero UIA events when no client listens");
    }

    // 2. Listening client -> burst scroll coalesces via geometryMarks + raises BoundingRectangle & IsOffscreen once settled.
    {
        DxUi::DebugSetAccessibilitySystemListenersForTest(true);
        RecordedEventList recorded;
        DxUi::DebugSetAccessibilityEventRecorderForTest(&RecordedEventList::Record, &recorded);
        const auto clearRec = wil::scope_exit([] { DxUi::DebugSetAccessibilityEventRecorderForTest(nullptr, nullptr); });

        AttachedHostWindow window;
        auto root    = std::make_unique<DxUi::Panel>();
        auto* scroll = root->AddChild<DxUi::ScrollPanel>();
        scroll->SetBounds(D2D1::RectF(8.0f, 8.0f, 220.0f, 88.0f));
        scroll->SetContentHeight(300.0f);
        auto* field = scroll->AddChild<DxUi::TextField>(L"secret");
        field->SetAccessibleName(L"Pin");
        field->SetMasked(true);
        field->SetPasswordRevealMode(DxUi::PasswordRevealMode::Peek);
        field->SetBounds(D2D1::RectF(12.0f, 12.0f, 180.0f, 44.0f));
        window.Host().SetRoot(std::move(root));
        window.Host().SetFocusControl(field, false);
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();

        // Prime initial snapshot & event baseline by setting a held clock and triggering an interested root query.
        UiaTest::Client client(window.Hwnd(), {}, [&window] { window.PumpMessages(); });
        window.PumpMessages();
        const uint64_t t0 = GetTickCount64() + 900'000u;
        window.Host().DebugSetAnimationClockForTest(t0);
        const auto clearClock = wil::scope_exit([&] { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
        // Trigger a recent geometry baseline at t0.
        field->SetBounds(D2D1::RectF(12.0f, 13.0f, 180.0f, 45.0f));
        window.PumpMessages();
        recorded.ids.clear();

        // Burst 3 scroll offsets within 100ms deferral window -> coalesced, not published on each intermediate step.
        const DxUi::Detail::WorkCounterScope burstScope;
        window.Host().DebugSetAnimationClockForTest(t0 + 10u);
        scroll->SetScrollOffset(16.0f);
        window.PumpMessages();
        window.Host().DebugSetAnimationClockForTest(t0 + 20u);
        scroll->SetScrollOffset(32.0f);
        window.PumpMessages();
        window.Host().DebugSetAnimationClockForTest(t0 + 30u);
        scroll->SetScrollOffset(100.0f);
        window.PumpMessages();
        Require(burstScope.Delta().accessibility.geometryPublicationsDeferred >= 1u, "scroll bursts coalesce through DeferGeometryOnlyPublication");

        // Advance past deferral interval and settle.
        window.Host().DebugSetAnimationClockForTest(t0 + 160u);
        static_cast<void>(window.Host().DebugAnimationTickForTest(t0 + 160u));
        window.PumpMessages();

        const bool sawBounds    = std::ranges::find(recorded.ids, UIA_BoundingRectanglePropertyId) != recorded.ids.end();
        const bool sawOffscreen = std::ranges::find(recorded.ids, UIA_IsOffscreenPropertyId) != recorded.ids.end();
        Require(sawBounds && sawOffscreen, "settled scroll raises BoundingRectangle and IsOffscreen property events");

        // Replacing root stops/rejects any stale subsequent update cleanly.
        recorded.ids.clear();
        window.Host().SetRoot(std::make_unique<DxUi::Panel>());
        window.PumpMessages();
        Require(std::ranges::find(recorded.ids, UIA_BoundingRectanglePropertyId) == recorded.ids.end(),
                "root replacement clears previous scrolled controls without stale bounds events");
    }
}
