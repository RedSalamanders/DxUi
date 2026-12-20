#pragma once
// FX1 idle caret (plan W0.4): a focused editable single-line TextField, then a focused read-only one, then a focused
// 64 Ki-unit multiline TextField, each left idle for 10 s of the frozen fixture clock; then that multiline field wheeled by
// quarter notches and paged down (W2.7: no text layout while its text and width stay). Proves G1; with FX5, G4. Motion is on and
// the caret settings are Windows' defaults (530 ms, 5 s timeout), pinned (W3.2): an editable caret blinks for 5 s after focus,
// then stays shown with nothing armed; the read-only caret is steady. Each focus change after the first (to the read-only and
// to the multiline field) is a short phase of its own, in which the two fields' focus looks move (W5.4), so the idle phase
// after it measures its field at rest.
//
// What is simulated: every idle step advances the fixture clock by 100 ms and delivers one animation tick when the host has
// animation pending (embedded: EmbeddedHost::AdvanceAnimation, counted as wakes.embeddedAdvance; window:
// DebugAnimationTickForTest, which counts no wake), then renders one frame. So a step whose counters show a tick walk
// (frame.treeVisitsTick) or an embedded advance is a step in which something kept the clock armed. Real time adds what the
// fixture cannot: a native host's AnimationDispatcher timer fires every 8 ms (10 ms after Windows' minimum), so an armed
// window receives about 1,000 timer wakes in 10 s where this fixture delivers 100 ticks; wakes.animationTimer stays 0 here
// because no WM_TIMER is ever dispatched.
#include "Embedded.Tests.PerformanceFixture.h"

#include <string>

namespace PerformanceFixtures::Fx1
{
inline constexpr std::array kBudgets{std::string_view("G1"), std::string_view("G4")};
inline constexpr size_t kIdleSteps          = 100u; // 10 s at 100 ms per step
inline constexpr uint64_t kStepMs           = 100u;
inline constexpr size_t kMultilineUnits     = 65536u;
inline constexpr size_t kMultilineIdleSteps = 20u; // 10 s at 500 ms per step: each 64 Ki-unit paint is expensive
inline constexpr uint64_t kMultilineStepMs  = 500u;
// The focus changes to the read-only and to the multiline field, each played in a phase of its own: the two fields' focus
// looks move under spring.micro (W5.4) and land within 300 ms of fixture clock, so the phase after starts with them at rest.
inline constexpr size_t kFocusChangeSteps = 5u;
inline constexpr size_t kWarm             = 0u;
inline constexpr size_t kEditable         = 1u;
inline constexpr size_t kReadOnlyFocus    = 2u;
inline constexpr size_t kReadOnly         = 3u;
inline constexpr size_t kMultilineFocus   = 4u;
inline constexpr size_t kMultiline        = 5u;
inline constexpr size_t kMultilineWheel   = 6u;
inline constexpr size_t kMultilinePage    = 7u;
inline constexpr size_t kWheelSteps       = 16u; // a quarter notch per step: the field scrolls at every fourth step
inline constexpr float kWheelDelta        = -30.0f;
inline constexpr size_t kPageSteps        = 8u;
// Lines per wheel notch, pinned through the test seam so the user's setting is never read (Windows' default is 3).
inline constexpr UINT kWheelScrollLines = 3u;
// Windows' defaults: a 530 ms blink phase, and blinking stops 5 s after the latest input with the caret shown (W3.2).
inline constexpr DxUi::ControlHost::CaretBlinkSettingsForTest kCaretSettings{530u, 5000u};

inline constexpr std::array kVariants{Variant{"default", 800u, 600u, 96.0f, false}};
inline constexpr std::array kPhases{
    Phase{"warm", 2u, PhaseKind::Warmup, "step 0 focuses the editable field (no native focus transfer); first frames"},
    Phase{"editable", kIdleSteps, PhaseKind::Measured, "editable single-line field focused and idle: 100 ms of fixture clock per step, 10 s"},
    Phase{"readonly-focus",
          kFocusChangeSteps,
          PhaseKind::Measured,
          "step 0 focuses the read-only single-line field; the two fields' focus looks move and land; 100 ms per step"},
    Phase{"readonly", kIdleSteps, PhaseKind::Measured, "the read-only single-line field focused and idle, at rest: 100 ms per step, 10 s"},
    Phase{"multiline-focus",
          kFocusChangeSteps,
          PhaseKind::Measured,
          "step 0 focuses the 64 Ki-unit multiline field; the two fields' focus looks move and land; 100 ms per step"},
    Phase{"multiline", kMultilineIdleSteps, PhaseKind::Measured, "the 64 Ki-unit multiline field focused and idle: 500 ms per step, 10 s"},
    Phase{"multiline-wheel",
          kWheelSteps,
          PhaseKind::Measured,
          "the focused multiline field wheeled down a quarter notch per step; it scrolls three lines every fourth step"},
    Phase{"multiline-page", kPageSteps, PhaseKind::Measured, "PageDown in the focused multiline field, one per step"},
};
inline constexpr std::array kSources{std::string_view("Tests/Embedded/Embedded.Tests.PerformanceFixtureFx1.h")};

// 64 Ki UTF-16 units of prose in lines of 64 units (63 letters and spaces, then a line feed).
[[nodiscard]] inline std::wstring MultilineText()
{
    std::wstring text;
    text.reserve(kMultilineUnits);
    constexpr std::wstring_view kWords = L"the quick brown fox jumps over the lazy dog ";
    while (text.size() < kMultilineUnits)
    {
        const size_t column = text.size() % 64u;
        text.push_back(column == 63u ? L'\n' : kWords[text.size() % kWords.size()]);
    }
    return text;
}

class Scene final : public Scenario
{
public:
    Scene()                        = default;
    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&)                 = delete;
    Scene& operator=(Scene&&)      = delete;
    ~Scene() override
    {
        DxUi::DebugSetWheelScrollLinesForTest(std::nullopt);
    }
    HRESULT Build(Context& context) override
    {
        DxUi::DebugSetWheelScrollLinesForTest(kWheelScrollLines);
        // The caret follows the user's blink time and caret timeout: pinned to Windows' defaults through the host's test seam,
        // never read from the desktop that runs the fixture. Motion is on (the definition), so the editable caret blinks.
        context.controls.DebugSetCaretBlinkSettingsForTest(kCaretSettings);
        auto root = std::make_unique<DxUi::Panel>();
        _editable = root->AddChild<DxUi::TextField>();
        _editable->SetText(L"Editable field");
        _editable->SetBounds(D2D1::RectF(16.0f, 16.0f, 336.0f, 48.0f));
        _readOnly = root->AddChild<DxUi::TextField>();
        _readOnly->SetText(L"Read-only field");
        _readOnly->SetReadOnly(true);
        _readOnly->SetBounds(D2D1::RectF(16.0f, 64.0f, 336.0f, 96.0f));
        _multiline = root->AddChild<DxUi::TextField>();
        _multiline->SetMultiline(true);
        _multiline->SetText(MultilineText());
        _multiline->SetBounds(D2D1::RectF(16.0f, 112.0f, 776.0f, 584.0f));
        context.controls.SetRoot(std::move(root));
        return S_OK;
    }
    void Step(Context& context, size_t phase, size_t step) override
    {
        switch (phase)
        {
            case kWarm:
                if (step == 0u)
                    context.controls.SetFocusControl(_editable, false);
                break;
            case kEditable: context.port.AdvanceTime(kStepMs); break;
            case kReadOnlyFocus:
                if (step == 0u)
                    context.controls.SetFocusControl(_readOnly, false);
                context.port.AdvanceTime(kStepMs);
                break;
            case kReadOnly: context.port.AdvanceTime(kStepMs); break;
            case kMultilineFocus:
                if (step == 0u)
                    context.controls.SetFocusControl(_multiline, false);
                context.port.AdvanceTime(kStepMs);
                break;
            case kMultiline: context.port.AdvanceTime(kMultilineStepMs); break;
            case kMultilineWheel:
            {
                // Over the field's centre, in device pixels of the variant.
                const D2D1_RECT_F bounds = _multiline->GetBounds();
                const float scale        = context.variant.dpi / 96.0f;
                static_cast<void>(context.port.Pointer(
                    {DxUi::PointerAction::Wheel, (bounds.left + bounds.right) * 0.5f * scale, (bounds.top + bounds.bottom) * 0.5f * scale, 0u, kWheelDelta}));
                break;
            }
            case kMultilinePage:
                static_cast<void>(context.port.Key(VK_NEXT, true));
                static_cast<void>(context.port.Key(VK_NEXT, false));
                break;
            default: context.port.AdvanceTime(kStepMs); break;
        }
    }

private:
    DxUi::TextField* _editable  = nullptr;
    DxUi::TextField* _readOnly  = nullptr;
    DxUi::TextField* _multiline = nullptr;
};

inline constexpr Definition kDefinition{
    .id            = "FX1",
    .title         = "Idle caret",
    .scenario      = "A focused single-line TextField, editable and read-only, for 10 s; plus a focused 64 Ki-unit multiline TextField, idle, then "
                     "wheeled by quarter notches and paged down. Proves G1; with FX5, G4. The fixture clock advances 100 ms per step (500 ms on the multiline "
                     "field) with one animation tick per step when "
                     "animation is pending; a native 8 ms timer would deliver about ten times as many wakes in real time. Motion on; caret "
                     "settings pinned to Windows' defaults (530 ms blink, 5 s caret timeout).",
    .budgets       = kBudgets,
    .hosts         = kBothHosts,
    .variants      = kVariants,
    .phases        = kPhases,
    .timedPhase    = "editable",
    .sources       = kSources,
    .reducedMotion = false,
    .create        = []() -> std::unique_ptr<Scenario> { return std::make_unique<Scene>(); },
};
} // namespace PerformanceFixtures::Fx1
