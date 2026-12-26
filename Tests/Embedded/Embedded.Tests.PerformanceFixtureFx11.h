#pragma once
// FX11 Motion (plan W0.4; proves G14 and G7): with motion enabled, a PageHost slide, a Tree expand and collapse, Toggle,
// Checkbox and Slider state changes and a ComboBox popup open and close, each sampled on the frozen fixture clock at 30, 60,
// 144 and 240 Hz. Records today's motion (the "before" of the W5 motion wave): per transition window, the ticks the host
// delivered, the frames rendered and the layouts and allocations of every animated frame, and the ticks still delivered
// after the transition settled.
//
// Shape: one measured phase per (transition, rate), named "<transition>-<rate>hz". Step 0 applies the state change and its
// frame; step k >= 1 advances the clock to FrameTimeMs(rate, k) (whole milliseconds, rounded from k * 1000 / rate, so 144 and
// 240 Hz alternate 6/7 and 4/5 ms) and renders. Each window lasts kWindowMs, beyond the longest transition today (Tree rows,
// 320 ms), so its last steps show what happens after settle. A phase slides a page holding an indeterminate ProgressBar
// out at 60 Hz (the W3.4 case). A last phase (W3.4) adds a ScrollPanel holding an indeterminate ProgressBar and a Slider whose
// value animates, scrolls them out of view half way through the Slider's transition, holds them out for 400 ms and scrolls
// them back: unseen, the loop ticks 0 times and the transition once, when it settles. Its controls exist only from that
// phase on, so the phases before it measure what they measured before.
//
// State changes go through the controls' own requests, never real input: PageHost::SetPage, Tree::RequestExpandedState with
// a delegate that publishes the model change, Toggle and Checkbox SetChecked, Slider::RequestValue (the committed user edit),
// and F4 delivered to the ComboBox's own key handler, which opens and closes its in-host overlay popup (no popup window).
// Nothing takes focus or captures the pointer, so the fixture runs on both hosts. MenuPopup open and close needs a native
// popup window and is not part of this fixture.
#include "Embedded.Tests.PerformanceFixture.h"

namespace PerformanceFixtures::Fx11
{
inline constexpr std::array kBudgets{std::string_view("G14"), std::string_view("G7")};

inline constexpr std::array kRates{30u, 60u, 144u, 240u};
inline constexpr uint64_t kWindowMs = 400u;
// The fixture clock time of step `step` of a window sampled at `rate` Hz, relative to the state change.
[[nodiscard]] constexpr uint64_t FrameTimeMs(unsigned rate, size_t step) noexcept
{
    return (static_cast<uint64_t>(step) * 2000u / rate + 1u) / 2u;
}
// Steps of one window: the state change and every sample up to kWindowMs.
[[nodiscard]] constexpr size_t WindowSteps(unsigned rate) noexcept
{
    return 1u + static_cast<size_t>((kWindowMs * rate + 999u) / 1000u);
}

// Transitions in their order within each rate block.
enum class Transition : uint8_t
{
    PageSlide,
    TreeExpand,
    TreeCollapse,
    ToggleOn,
    ToggleOff,
    CheckboxOn,
    CheckboxOff,
    SliderUp,
    SliderDown,
    PopupOpen,
    PopupClose,
    Count,
};
inline constexpr size_t kTransitions = static_cast<size_t>(Transition::Count);
inline constexpr size_t kWarm        = 0u;
// The first phase of each rate block is 1 + rateIndex * kTransitions; the ProgressBar phase comes last.
inline constexpr size_t kProgressSlide = 1u + kRates.size() * kTransitions;
inline constexpr size_t kProgressSteps = 1u + static_cast<size_t>(2u * kWindowMs * 60u / 1000u);
// The first step of progress-slide-60hz after the slide out settled (the slide starts at step 24 and lasts kPageTransition).
inline constexpr size_t kProgressSettledStep = 40u;
// W3.4: unseen-60hz. Step 0 adds the scrolled panel; step kUnseenStartStep (16 ms, after the Slider's first paint: W5.4, L3)
// starts the Slider's value motion (spring.control); step kUnseenOutStep (100 ms) scrolls the panel's content out of view; step
// kUnseenBackStep (500 ms) scrolls it back; the rest show it running.
inline constexpr size_t kUnseen          = kProgressSlide + 1u;
inline constexpr size_t kUnseenStartStep = 1u;
inline constexpr size_t kUnseenOutStep   = 6u;
inline constexpr size_t kUnseenBackStep  = 30u;
inline constexpr size_t kUnseenSteps     = 49u;

#define DXUI_FX11_RATE_PHASES(rate)                                                                                                                            \
    Phase{"page-slide-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "PageHost::SetPage to a new page"},                                                \
        Phase{"tree-expand-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Tree::RequestExpandedState opens a folder of 6 rows"},                       \
        Phase{"tree-collapse-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Tree::RequestExpandedState closes that folder"},                           \
        Phase{"toggle-on-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Toggle::SetChecked(true)"},                                                    \
        Phase{"toggle-off-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Toggle::SetChecked(false)"},                                                  \
        Phase{"checkbox-on-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Checkbox::SetChecked(true)"},                                                \
        Phase{"checkbox-off-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Checkbox::SetChecked(false)"},                                              \
        Phase{"slider-up-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Slider::RequestValue from 20 to 80"},                                          \
        Phase{"slider-down-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "Slider::RequestValue from 80 to 20"},                                        \
        Phase{"popup-open-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "ComboBox F4 opens its in-host overlay popup"},                                \
        Phase{"popup-close-" #rate "hz", WindowSteps(rate), PhaseKind::Measured, "ComboBox F4 closes the popup"}

inline constexpr std::array kPhases{
    Phase{"warm", 8u, PhaseKind::Warmup, "the scene's first frames, 16 ms apart: resources and first layouts settle"},
    DXUI_FX11_RATE_PHASES(30),
    DXUI_FX11_RATE_PHASES(60),
    DXUI_FX11_RATE_PHASES(144),
    DXUI_FX11_RATE_PHASES(240),
    Phase{"progress-slide-60hz",
          kProgressSteps,
          PhaseKind::Measured,
          "60 Hz: a page holding an indeterminate ProgressBar slides in at step 0, slides out at step 24 (400 ms); ticks after step 40 come from what remains"},
    Phase{"unseen-60hz",
          kUnseenSteps,
          PhaseKind::Measured,
          "60 Hz (W3.4): a ScrollPanel with an indeterminate ProgressBar and a Slider animating its value is added at step 0 (its value animation starts at "
          "step 1, after its first paint), scrolled out of view at step 6 "
          "(100 ms), held out for 400 ms and scrolled back at step 30"},
};
#undef DXUI_FX11_RATE_PHASES
static_assert(kPhases.size() == kUnseen + 1u);

// The phase index of a transition at a rate (kRates index).
[[nodiscard]] constexpr size_t PhaseIndex(size_t rateIndex, Transition transition) noexcept
{
    return 1u + rateIndex * kTransitions + static_cast<size_t>(transition);
}

// The scene under the three forms of motion (MotionMode): "default" moves everything; "reduce" and "remove" turn the theme's
// reduced motion on in the form of their name (Scene::Build). Every transition runs in each: under "remove" it lands in the
// change's own frame, under "reduce" its colors and opacities fade.
inline constexpr std::array kVariants{
    Variant{"default", 480u, 360u, 96.0f, false},
    Variant{"reduce", 480u, 360u, 96.0f, false},
    Variant{"remove", 480u, 360u, 96.0f, false},
};

// A two-level tree: three folders of six items; the first folder starts collapsed. The delegate publishes every toggle
// before it returns, so the Tree animates from the rows before the request to the rows after it.
class MotionTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    static constexpr size_t kFolders = 3u, kChildren = 6u;

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        size_t count = kFolders;
        for (const bool open : _expanded)
            count += open ? kChildren : 0u;
        return count;
    }
    // The model's own cost stays out of what FX11 measures: its texts are built once, and every row is assigned into the
    // caller's item, whose strings keep their capacity (no allocation once the item has held a row).
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item.id = 0u;
        item.parentId.reset();
        item.text.clear();
        item.iconText.clear();
        item.badgeText.clear();
        item.tooltipText.clear();
        item.depth       = 0u;
        item.hasChildren = false;
        item.expanded    = false;
        item.badgeTone   = DxUi::AdornmentTone::Accent;
        item.badgeIsDot  = false;
        for (size_t folder = 0u; folder < kFolders; ++folder)
        {
            if (visibleIndex == 0u)
            {
                item.id = FolderId(folder);
                item.text.assign(_folderTexts[folder]);
                item.hasChildren = true;
                item.expanded    = _expanded[folder];
                return;
            }
            --visibleIndex;
            if (! _expanded[folder])
                continue;
            if (visibleIndex < kChildren)
            {
                item.id       = FolderId(folder) + 1u + visibleIndex;
                item.parentId = FolderId(folder);
                item.text.assign(_itemTexts[folder * kChildren + visibleIndex]);
                item.depth = 1u;
                return;
            }
            visibleIndex -= kChildren;
        }
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        for (size_t folder = 0u; folder < kFolders; ++folder)
            if (FolderId(folder) == itemId)
                _expanded[folder] = expanded;
        if (_tree)
            _tree->NotifyDataChanged();
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _tree = tree;
    }

private:
    [[nodiscard]] static constexpr uint64_t FolderId(size_t folder) noexcept
    {
        return 100u * (folder + 1u);
    }
    [[nodiscard]] static std::array<std::wstring, kFolders> FolderTexts()
    {
        std::array<std::wstring, kFolders> texts;
        for (size_t folder = 0u; folder < kFolders; ++folder)
            texts[folder] = L"Folder " + std::to_wstring(folder + 1u);
        return texts;
    }
    [[nodiscard]] static std::array<std::wstring, kFolders * kChildren> ItemTexts()
    {
        std::array<std::wstring, kFolders * kChildren> texts;
        for (size_t folder = 0u; folder < kFolders; ++folder)
            for (size_t child = 0u; child < kChildren; ++child)
                texts[folder * kChildren + child] = L"Item " + std::to_wstring(folder + 1u) + L"." + std::to_wstring(child + 1u);
        return texts;
    }
    std::array<std::wstring, kFolders> _folderTexts           = FolderTexts();
    std::array<std::wstring, kFolders * kChildren> _itemTexts = ItemTexts();
    std::array<bool, kFolders> _expanded{false, true, true};
    DxUi::Tree* _tree = nullptr;
};

class Scene final : public Scenario
{
public:
    HRESULT Build(Context& context) override
    {
        // Only the two reduced variants, by their names: a caller's own variant (the Tree's scaled scenes) keeps full motion.
        if (context.variant.name == "reduce" || context.variant.name == "remove")
        {
            DxUi::ThemePalette theme = context.controls.GetTheme();
            theme.reducedMotion      = true;
            theme.reducedMotionForm  = context.variant.name == "reduce" ? DxUi::MotionMode::Reduce : DxUi::MotionMode::Remove;
            context.controls.SetTheme(theme);
        }
        auto root  = std::make_unique<DxUi::Panel>();
        _root      = root.get();
        _pageHost  = root->AddChild<DxUi::PageHost>();
        _tree      = root->AddChild<DxUi::Tree>();
        _toggle    = root->AddChild<DxUi::Toggle>(L"Wi-Fi");
        _checkbox  = root->AddChild<DxUi::Checkbox>(L"Remember");
        _slider    = root->AddChild<DxUi::Slider>();
        _comboBox  = root->AddChild<DxUi::ComboBox>();
        auto* note = root->AddChild<DxUi::Label>(L"Motion fixture");
        _pageHost->SetBounds(D2D1::RectF(8.0f, 8.0f, 232.0f, 168.0f));
        _tree->SetBounds(D2D1::RectF(240.0f, 8.0f, 472.0f, 352.0f));
        _toggle->SetBounds(D2D1::RectF(8.0f, 176.0f, 232.0f, 204.0f));
        _checkbox->SetBounds(D2D1::RectF(8.0f, 208.0f, 232.0f, 236.0f));
        _slider->SetBounds(D2D1::RectF(8.0f, 240.0f, 232.0f, 268.0f));
        _comboBox->SetBounds(D2D1::RectF(8.0f, 272.0f, 232.0f, 300.0f));
        note->SetBounds(D2D1::RectF(8.0f, 320.0f, 232.0f, 344.0f));
        _tree->SetModel(&_model);
        _tree->SetDelegate(&_model);
        _model.Bind(_tree);
        _slider->SetMinimum(0.0);
        _slider->SetMaximum(100.0);
        _slider->SetValue(20.0);
        std::vector<DxUi::ComboBox::Item> items;
        for (size_t index = 0u; index < 6u; ++index)
            items.push_back({L"v" + std::to_wstring(index), L"Choice " + std::to_wstring(index + 1u)});
        _comboBox->SetItems(std::move(items));
        _comboBox->SetSelectedIndex(0u);
        _pageHost->SetPage(MakePage(false));
        context.controls.SetRoot(std::move(root));
        return S_OK;
    }

    void Step(Context& context, size_t phase, size_t step) override
    {
        if (phase == kWarm)
        {
            context.port.AdvanceTime(16u);
            return;
        }
        if (phase == kUnseen)
        {
            if (step > 0u)
                context.port.AdvanceTime(FrameTimeMs(60u, step) - FrameTimeMs(60u, step - 1u));
            if (step == 0u)
            {
                // Over the left column (the page host, toggle, checkbox, slider and combo box keep their places below it).
                _unseenScroll = _root->AddChild<DxUi::ScrollPanel>();
                _unseenScroll->SetBounds(D2D1::RectF(8.0f, 176.0f, 232.0f, 300.0f));
                auto* bar = _unseenScroll->AddChild<DxUi::ProgressBar>();
                bar->SetBounds(D2D1::RectF(16.0f, 184.0f, 216.0f, 200.0f));
                bar->SetIndeterminate(true);
                auto* slider = _unseenScroll->AddChild<DxUi::Slider>();
                slider->SetBounds(D2D1::RectF(16.0f, 212.0f, 216.0f, 240.0f));
                slider->SetMinimum(0.0);
                slider->SetMaximum(100.0);
                slider->SetValue(20.0);
                _unseenScroll->SetContentHeight(1'200.0f);
                _unseenSlider = slider;
            }
            else if (step == kUnseenStartStep)
            {
                // W5.4 (L3): a state set before a control's first paint lands at once, so the value animation starts
                // once the Slider has painted at step 0.
                static_cast<void>(_unseenSlider->RequestValue(context.controls, 80.0));
            }
            else if (step == kUnseenOutStep)
                _unseenScroll->SetScrollOffset(900.0f);
            else if (step == kUnseenBackStep)
                _unseenScroll->SetScrollOffset(0.0f);
            return;
        }
        if (phase == kProgressSlide)
        {
            if (step > 0u)
                context.port.AdvanceTime(FrameTimeMs(60u, step) - FrameTimeMs(60u, step - 1u));
            if (step == 0u)
                _pageHost->SetPage(MakePage(true));
            else if (step == (kProgressSteps - 1u) / 2u)
                _pageHost->SetPage(MakePage(false));
            return;
        }
        const size_t rateIndex = ((phase - 1u) / kTransitions) % kRates.size();
        const auto transition  = static_cast<Transition>((phase - 1u) % kTransitions);
        const unsigned rate    = kRates[rateIndex];
        // The timing harness plays a phase beyond its declared steps: it repeats the window.
        const size_t local = step % WindowSteps(rate);
        if (local > 0u)
        {
            context.port.AdvanceTime(FrameTimeMs(rate, local) - FrameTimeMs(rate, local - 1u));
            return;
        }
        switch (transition)
        {
            case Transition::PageSlide: _pageHost->SetPage(MakePage(false)); break;
            case Transition::TreeExpand: static_cast<void>(_tree->RequestExpandedState(0u, true)); break;
            case Transition::TreeCollapse: static_cast<void>(_tree->RequestExpandedState(0u, false)); break;
            case Transition::ToggleOn: _toggle->SetChecked(true); break;
            case Transition::ToggleOff: _toggle->SetChecked(false); break;
            case Transition::CheckboxOn: _checkbox->SetChecked(true); break;
            case Transition::CheckboxOff: _checkbox->SetChecked(false); break;
            case Transition::SliderUp: static_cast<void>(_slider->RequestValue(context.controls, 80.0)); break;
            case Transition::SliderDown: static_cast<void>(_slider->RequestValue(context.controls, 20.0)); break;
            case Transition::PopupOpen: // F4 through the control's own key handler: opens without focus.
            case Transition::PopupClose: static_cast<void>(_comboBox->OnKeyDown(context.controls, VK_F4, 0u)); break;
            case Transition::Count:
            default: break;
        }
    }

    // Whether every control holds the state that the changes made up to and including `step` of `phase` ask for, a page change
    // landed. Read before the next change, by a gate that must know the change was made.
    [[nodiscard]] bool Reached(size_t phase, size_t step) const noexcept
    {
        const auto pageShown = [this] { return _newestPage && _pageHost->GetPage() == _newestPage && ! _pageHost->HasActiveTransition(); };
        if (phase == kWarm)
            return true;
        if (phase == kUnseen)
            return _unseenSlider && _unseenSlider->GetValue() == (step < kUnseenStartStep ? 20.0 : 80.0) &&
                   _unseenScroll->GetScrollOffset() == (step >= kUnseenOutStep && step < kUnseenBackStep ? 900.0f : 0.0f);
        if (phase == kProgressSlide)
            return pageShown() && _newestHasProgress == (step < (kProgressSteps - 1u) / 2u);
        switch (static_cast<Transition>((phase - 1u) % kTransitions))
        {
            case Transition::PageSlide: return pageShown() && ! _newestHasProgress;
            case Transition::TreeExpand: return _model.GetVisibleItemCount() == MotionTreeModel::kFolders * (1u + MotionTreeModel::kChildren);
            case Transition::TreeCollapse:
                return _model.GetVisibleItemCount() == MotionTreeModel::kFolders * (1u + MotionTreeModel::kChildren) - MotionTreeModel::kChildren;
            case Transition::ToggleOn: return _toggle->IsChecked();
            case Transition::ToggleOff: return ! _toggle->IsChecked();
            case Transition::CheckboxOn: return _checkbox->IsChecked();
            case Transition::CheckboxOff: return ! _checkbox->IsChecked();
            case Transition::SliderUp: return _slider->GetValue() == 80.0;
            case Transition::SliderDown: return _slider->GetValue() == 20.0;
            case Transition::PopupOpen: return _comboBox->IsPopupOpen();
            case Transition::PopupClose: return ! _comboBox->IsPopupOpen();
            case Transition::Count:
            default: return false;
        }
    }

private:
    // A page of a title, a line of text and a button; with `progress`, an indeterminate ProgressBar too.
    std::unique_ptr<DxUi::Control> MakePage(bool progress)
    {
        auto page = std::make_unique<DxUi::Panel>();
        page->AddChild<DxUi::Label>(L"Page " + std::to_wstring(++_pages))->SetBounds(D2D1::RectF(8.0f, 8.0f, 216.0f, 32.0f));
        page->AddChild<DxUi::Label>(L"Slides in from the trailing side")->SetBounds(D2D1::RectF(8.0f, 40.0f, 216.0f, 64.0f));
        page->AddChild<DxUi::Button>(L"Continue")->SetBounds(D2D1::RectF(8.0f, 72.0f, 120.0f, 104.0f));
        if (progress)
        {
            auto* bar = page->AddChild<DxUi::ProgressBar>();
            bar->SetIndeterminate(true);
            bar->SetBounds(D2D1::RectF(8.0f, 120.0f, 216.0f, 136.0f));
        }
        _newestPage        = page.get();
        _newestHasProgress = progress;
        return page;
    }

    // The model outlives the tree that borrows it: the runner destroys the host first.
    MotionTreeModel _model;
    DxUi::Panel* _root               = nullptr;
    DxUi::ScrollPanel* _unseenScroll = nullptr;
    DxUi::Slider* _unseenSlider      = nullptr;
    DxUi::PageHost* _pageHost        = nullptr;
    DxUi::Tree* _tree                = nullptr;
    DxUi::Toggle* _toggle            = nullptr;
    DxUi::Checkbox* _checkbox        = nullptr;
    DxUi::Slider* _slider            = nullptr;
    DxUi::ComboBox* _comboBox        = nullptr;
    size_t _pages                    = 0u;
    DxUi::Control* _newestPage       = nullptr; // the last page made, given to the page host at once
    bool _newestHasProgress          = false;
};

inline constexpr std::array kSources{std::string_view("Tests/Embedded/Embedded.Tests.PerformanceFixtureFx11.h")};

inline constexpr Definition kDefinition{
    .id         = "FX11",
    .title      = "Motion",
    .scenario   = "PageHost slide, Tree expand and collapse, toggle/checkbox/slider state changes, popup open and close, all with motion enabled, sampled at "
                  "30/60/144/240 Hz. Proves G14, G7. 480x360 at 96 DPI, dark theme, motion enabled (variants reduce and remove: reduced motion in that form); "
                  "one phase per transition and rate, each a 400 ms window "
                  "on the frozen fixture clock (step 0 the state change, then one tick and frame per sample); a last 60 Hz phase slides out a page holding "
                  "an indeterminate ProgressBar. ComboBox popup only: MenuPopup needs a native window.",
    .budgets    = kBudgets,
    .hosts      = kBothHosts,
    .variants   = kVariants,
    .phases     = kPhases,
    .timedPhase = "page-slide-60hz",
    .sources    = kSources,
    .reducedMotion = false,
    .create        = []() -> std::unique_ptr<Scenario> { return std::make_unique<Scene>(); },
};
} // namespace PerformanceFixtures::Fx11
