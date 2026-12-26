#pragma once
// Paint regions and culling (plan item W4.10) on the embedded host. Included once from Embedded.Tests.Embedded.cpp after the
// performance fixtures, the allocation instrument and the incremental-parity scene; uses Check and Hr from there.
//
// - TestFx5HoverRegionGate: FX5's hover frames repaint only around the two toggles that lost and gained hover: one region
//   rectangle per toggle, and in each the root, the toggle's card, the toggle and the slider just below it (which the toggle's
//   3 DIP reach meets) paint, nothing else: the gate restated for a region design (changed controls, their ancestors and the
//   neighbours their reach meets, under each rectangle). Prints the C++ allocations of a hover frame with regions on and off
//   (G3).
// - TestFx5RegionFramesKeepCaches: region frames keep the entries of the controls outside the region (text layouts, formats,
//   brushes): a whole frame after many hover frames creates nothing.
// - TestFx12ScrollPaintsVisibleChildren: FX12 form-10k and form-layout-10k scrolled: child paints <= the controls in the
//   viewport plus one row.
// - TestEnclosedClipIsNotPushed: a region rectangle inside a ScrollPanel's viewport: the ScrollPanel pushes no clip.
// - TestUndeclaredControlsRepaintTheWholeView: an undeclared consumer control, and a library control below an undeclared
//   consumer panel, repaint the whole view; a declared one repaints its region; text that escapes its control does too.
// - TestDeclaredReachCoversEveryPixel: every library control kind, painted alone in each of its states and after each
//   transition that shrinks its reach, draws no pixel outside its bounds plus declared reach, snapped outward.
// - TestRegionParityScripts: the regions scripts of the oracle (Support.Tests.PaintRegions.h) at 96, 144 and 192 DPI, with
//   a check that the incremental scene really painted partial frames.
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.PaintReach.h"
#include "Support.Tests.PaintRegions.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <set>

#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")

namespace PaintRegionTests
{
// Diagnostics: the call stack that made a paint region whole (installed while a gate expects regions).
inline void PrintFullRegionStack() noexcept
{
    static bool initialized = false;
    static int printed      = 0;
    if (++printed > 60)
        return;
    if (! initialized)
        initialized = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    std::array<void*, 12u> frames{};
    const USHORT count = CaptureStackBackTrace(1u, static_cast<DWORD>(frames.size()), frames.data(), nullptr);
    std::cerr << "  region made whole by:";
    for (USHORT index = 0u; index < count; ++index)
    {
        alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 256u> buffer{};
        auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
        symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
        symbol->MaxNameLen   = 255u;
        DWORD64 displacement = 0u;
        if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(frames[index]), &displacement, symbol))
            std::cerr << " <- " << symbol->Name;
    }
    std::cerr << '\n' << std::flush;
}
// The controls each frame's Panels dispatched Paint to.
struct PaintLog final
{
    std::vector<const DxUi::Control*> painted;
    static void Observe(const DxUi::Control& control, void* context) noexcept
    {
        auto* log = static_cast<PaintLog*>(context);
        if (log->painted.size() < log->painted.capacity())
            log->painted.push_back(&control);
    }
};
class PaintLogScope final
{
public:
    explicit PaintLogScope(PaintLog& log) noexcept
    {
        DxUi::Detail::SetPaintObserverForTest(&PaintLog::Observe, &log);
    }
    ~PaintLogScope()
    {
        DxUi::Detail::SetPaintObserverForTest(nullptr, nullptr);
    }
    PaintLogScope(const PaintLogScope&)            = delete;
    PaintLogScope& operator=(const PaintLogScope&) = delete;
};
class RegionsSwitch final
{
public:
    explicit RegionsSwitch(bool enabled) noexcept
    {
        DxUi::Detail::SetPaintRegionsEnabledForTest(enabled);
    }
    ~RegionsSwitch()
    {
        DxUi::Detail::SetPaintRegionsEnabledForTest(true);
    }
    RegionsSwitch(const RegionsSwitch&)            = delete;
    RegionsSwitch& operator=(const RegionsSwitch&) = delete;
};

[[nodiscard]] inline bool IsDescendantOf(const DxUi::Control& control, const DxUi::Control& ancestor)
{
    for (size_t index = 0u; index < ancestor.GetLogicalChildCount(); ++index)
        if (const DxUi::Control* child = ancestor.GetLogicalChild(index); child && (child == &control || IsDescendantOf(control, *child)))
            return true;
    return false;
}

// One FX5 run through its warm, clean and dirty phases, then its hover phase with every frame checked. Returns the C++
// allocations of the hover frames.
[[nodiscard]] inline uint64_t RunFx5Hover(bool regions, uint64_t& hoverFrames)
{
    using namespace PerformanceFixtures;
    const RegionsSwitch regionsSwitch(regions);
    const Definition& definition = Fx5::kDefinition;
    const Variant& variant       = Fx5::kVariants[0];
    GraphicsFixture gpu;
    gpu.width  = variant.width;
    gpu.height = variant.height;
    Hr(gpu.Create(true), "W4.10 FX5 device");
    EmbeddedInstance instance;
    instance.Instantiate(definition);
    Hr(instance.Create(gpu.device.get(), variant), "W4.10 FX5 build");
    uint64_t hoverAllocations = 0u;
    hoverFrames               = 0u;
    PaintLog log;
    log.painted.reserve(4096u);
    const DxUi::Control* root = instance.View().Controls().GetRoot();
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
        {
            const bool hover = definition.phases[phase].name == "hover";
            DxUi::Detail::SetFullRegionObserverForTest(hover && regions ? &PrintFullRegionStack : nullptr);
            const auto clearObserver = wil::scope_exit([] { DxUi::Detail::SetFullRegionObserverForTest(nullptr); });
            log.painted.clear();
            const PaintLogScope observing(log);
            const DxUi::Detail::WorkCounterScope scope;
            allocations      = 0u;
            countAllocations = hover;
            instance.Step(phase, step);
            Hr(instance.Frame(gpu), "W4.10 FX5 frame");
            countAllocations                      = false;
            const DxUi::Detail::WorkCounters work = scope.Delta();
            if (! hover)
                continue;
            ++hoverFrames;
            hoverAllocations += allocations;
            if (! regions)
                continue;
            // The toggles that lost and gained hover: the leaves this frame painted.
            std::vector<const DxUi::Control*> leaves;
            for (const DxUi::Control* control : log.painted)
                if (control->GetLogicalChildCount() == 0u)
                    leaves.push_back(control);
            std::set<const DxUi::Control*> distinctLeaves(leaves.begin(), leaves.end());
            const uint64_t rectangles = work.frame.paintRegionRects;
            if (step == 0u)
                for (const DxUi::Control* control : log.painted)
                {
                    const D2D1_RECT_F b = control->GetBounds();
                    std::cout << "    painted " << typeid(*control).name()
                              << std::format(" [{:.1f}, {:.1f}, {:.1f}, {:.1f}]\n", b.left, b.top, b.right, b.bottom);
                }
            std::cout << "  FX5 hover step " << step << ": " << rectangles << " region rectangles, " << work.frame.paintExecutions << " Paint executions ("
                      << leaves.size() << " leaves), " << work.frame.paintCulled << " culled, " << work.frame.pixelsPainted << " pixels, " << allocations
                      << " C++ allocations\n";
            if (work.frame.paintRegionFull != 0u)
                std::cerr << "  FX5 hover step " << step << " repainted the whole view: invalidations " << work.frame.invalidations << ", tooltip marks "
                          << work.frame.tooltipTargetMarks << ", tooltip validations " << work.frame.tooltipTargetValidations << ", preparations "
                          << work.frame.preparations << ", ink escapes " << work.frame.inkEscapes << ", fresh " << DxUi::IsFreshPreparationForTest()
                          << ", regions " << DxUi::Detail::PaintRegionsEnabled() << ", tooltip " << instance.View().Controls().HasTooltip() << '\n'
                          << std::flush;
            Check(work.frame.preparations == 1u && work.frame.paintRegionFull == 0u, "W4.10: an FX5 hover frame repaints its region, not the whole view");
            Check(rectangles >= 1u && rectangles <= 2u, "W4.10: an FX5 hover frame has one rectangle per toggle that changed hover");
            // The leaves: each changed toggle once, and the slider just below it in its card, whose extent the toggle's reach
            // (its focus ring, 2 DIP below the toggle, over the slider's top edge) meets.
            size_t toggles = 0u, sliders = 0u;
            for (const DxUi::Control* leaf : leaves)
            {
                toggles += dynamic_cast<const DxUi::Toggle*>(leaf) != nullptr ? 1u : 0u;
                sliders += dynamic_cast<const DxUi::Slider*>(leaf) != nullptr ? 1u : 0u;
            }
            Check(toggles == rectangles && sliders == rectangles && leaves.size() == toggles + sliders && distinctLeaves.size() == leaves.size(),
                  "W4.10: the leaves an FX5 hover frame paints are each changed toggle and the slider its reach meets, once each");
            // In each rectangle: the root (dispatched by the host), the toggle's card, the toggle and the slider below it.
            Check(work.frame.paintExecutions == 4u * rectangles,
                  "W4.10 (G2 as restated): Paint executions equal the changed controls, their ancestors and the neighbours their reach "
                  "meets, under each rectangle");
            for (const DxUi::Control* control : log.painted)
                Check(control->GetLogicalChildCount() == 0u ||
                          (dynamic_cast<const DxUi::CardPanel*>(control) != nullptr && root && IsDescendantOf(*control, *root)),
                      "W4.10: the containers painted are the changed toggles' cards");
        }
    return hoverAllocations;
}

__declspec(noinline) inline void TestFx5HoverRegionGate()
{
    uint64_t framesOn = 0u, framesOff = 0u;
    const uint64_t on  = RunFx5Hover(true, framesOn);
    const uint64_t off = RunFx5Hover(false, framesOff);
    Check(framesOn == PerformanceFixtures::Fx5::kHoverSteps && framesOff == framesOn, "FX5 records its hover frames");
    std::cout << "  FX5 hover C++ allocations per frame (G3): " << static_cast<double>(on) / static_cast<double>(framesOn) << " with regions, "
              << static_cast<double>(off) / static_cast<double>(framesOff) << " with regions off\n";
    std::cout << "PASS W4.10 FX5 hover: per changed toggle the root, its card, the toggle and the slider its reach meets "
                 "(4 Paint executions per rectangle; G2's literal <= 2 is not met)\n";
}

__declspec(noinline) inline void TestFx5RegionFramesKeepCaches()
{
    using namespace PerformanceFixtures;
    const Definition& definition = Fx5::kDefinition;
    const Variant& variant       = Fx5::kVariants[0];
    GraphicsFixture gpu;
    gpu.width  = variant.width;
    gpu.height = variant.height;
    Hr(gpu.Create(true), "W4.10 FX5 cache device");
    EmbeddedInstance instance;
    instance.Instantiate(definition);
    Hr(instance.Create(gpu.device.get(), variant), "W4.10 FX5 cache build");
    // Settle: every phase once, then one whole frame, so every string, format and brush of the scene is retained.
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
        {
            instance.Step(phase, step);
            Hr(instance.Frame(gpu), "W4.10 FX5 cache settle");
        }
    instance.View().Controls().Invalidate();
    Hr(instance.Frame(gpu), "W4.10 FX5 whole frame");
    size_t hoverPhase = 0u;
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        if (definition.phases[phase].name == "hover")
            hoverPhase = phase;
    uint64_t regionFrames = 0u;
    for (size_t step = 0u; step < 3u * Fx5::kHoverSteps; ++step)
    {
        const DxUi::Detail::WorkCounterScope scope;
        instance.Step(hoverPhase, step);
        Hr(instance.Frame(gpu), "W4.10 FX5 region frame");
        regionFrames += scope.Delta().frame.paintRegionRects != 0u ? 1u : 0u;
    }
    Check(regionFrames == 3u * Fx5::kHoverSteps, "W4.10: every hover frame paints a region");
    instance.View().Controls().Invalidate();
    const DxUi::Detail::WorkCounterScope scope;
    Hr(instance.Frame(gpu), "W4.10 FX5 whole frame after regions");
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  FX5 whole frame after " << regionFrames << " region frames: " << work.resources.textLayout.created << " text layouts, "
              << DxUi::Detail::TotalCreated(work) << " resources created, " << work.text.textLayoutCacheMisses << " table misses\n";
    Check(work.frame.paintRegionFull == 1u, "the frame after ControlHost::Invalidate is whole");
    Check(work.resources.textLayout.created == 0u && work.text.textLayoutCacheMisses == 0u && DxUi::Detail::TotalCreated(work) == 0u,
          "W4.10: region frames release no text layout, format or brush of the controls outside them");
    std::cout << "PASS W4.10 region frames keep the caches of the controls outside them\n";
}

// The controls below `scroll` whose bounds (plus the library reach) meet its viewport.
inline void CountVisible(const DxUi::Control& control, const D2D1_RECT_F& viewContent, size_t& visible)
{
    for (size_t index = 0u; index < control.GetLogicalChildCount(); ++index)
    {
        const DxUi::Control* child = control.GetLogicalChild(index);
        if (! child || ! child->IsVisible())
            continue;
        const D2D1_RECT_F b = child->GetBounds();
        const float reach   = DxUi::kLibraryPaintReachDip;
        if (b.left - reach < viewContent.right && viewContent.left < b.right + reach && b.top - reach < viewContent.bottom &&
            viewContent.top < b.bottom + reach)
            ++visible;
        CountVisible(*child, viewContent, visible);
    }
}

__declspec(noinline) inline void TestFx12ScrollPaintsVisibleChildren()
{
    using namespace PerformanceFixtures;
    const Definition& definition = Fx12::kDefinition;
    for (const std::string_view name : {std::string_view("form-10k"), std::string_view("form-layout-10k")})
    {
        const Variant* variant = FindVariant(definition, name);
        Check(variant != nullptr, "FX12 has the form variant");
        GraphicsFixture gpu;
        gpu.width  = variant->width;
        gpu.height = variant->height;
        Hr(gpu.Create(true), "W4.10 FX12 device");
        EmbeddedInstance instance;
        instance.Instantiate(definition);
        Hr(instance.Create(gpu.device.get(), *variant), "W4.10 FX12 build");
        const DxUi::Control* root = instance.View().Controls().GetRoot();
        const auto* scroll        = root ? dynamic_cast<const DxUi::ScrollPanel*>(root->GetLogicalChild(0u)) : nullptr;
        Check(scroll != nullptr, "FX12's form is a ScrollPanel");
        PaintLog log;
        log.painted.reserve(32768u);
        size_t scrollFrames = 0u, worst = 0u, worstVisible = 0u;
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
            for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
            {
                log.painted.clear();
                const PaintLogScope observing(log);
                const DxUi::Detail::WorkCounterScope scope;
                instance.Step(phase, step);
                Hr(instance.Frame(gpu), "W4.10 FX12 frame");
                const DxUi::Detail::WorkCounters work = scope.Delta();
                if (definition.phases[phase].name != "scroll" || work.frame.preparations == 0u)
                    continue;
                ++scrollFrames;
                // Children below the ScrollPanel this frame painted, against the controls its viewport shows plus one row.
                size_t childPaints = 0u;
                for (const DxUi::Control* control : log.painted)
                    childPaints += IsDescendantOf(*control, *scroll) ? 1u : 0u;
                D2D1_RECT_F viewport = scroll->GetViewportRect();
                viewport.top += scroll->GetScrollOffset();
                viewport.bottom += scroll->GetScrollOffset();
                size_t visible = 0u;
                CountVisible(*scroll, viewport, visible);
                const size_t oneRow = name == "form-10k" ? Fx12::kFormRowControls : Fx12::kFormRowControls + 1u; // a laid-out row is a FlexPanel too
                Check(childPaints <= visible + oneRow, "W4.10: FX12 scrolled: child paints <= visible children + one row");
                if (childPaints > worst)
                {
                    worst        = childPaints;
                    worstVisible = visible;
                }
            }
        Check(scrollFrames > 0u, "FX12 scrolls");
        std::cout << "  FX12 " << name << " scrolled: at most " << worst << " child paints for " << worstVisible
                  << " children in the viewport (of 10,000 controls) over " << scrollFrames << " frames\n";
    }
    std::cout << "PASS W4.10 FX12 scrolled: child paints <= visible children + one row\n";
}

// A probe view of its own on the given device.
struct SmallView final
{
    DxUi::EmbeddedHost view;
    UINT width  = 480u;
    UINT height = 320u;
    explicit SmallView(GraphicsFixture& gpu)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W4.10 view graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "W4.10 view");
        view.Controls().SetTheme(IncrementalParity::ParityTheme(false));
    }
    ~SmallView()
    {
        view.Detach();
    }
    SmallView(const SmallView&)            = delete;
    SmallView& operator=(const SmallView&) = delete;
    DxUi::Detail::WorkCounters Frame(float dpi = 96.0f)
    {
        const DxUi::Detail::WorkCounterScope scope;
        for (int turn = 0; turn < 8; ++turn)
        {
            const HRESULT prepared = view.Prepare(width, height, dpi);
            Check(SUCCEEDED(prepared) || prepared == E_ABORT, "W4.10 probe view preparation");
            if (! view.NeedsPreparation())
                break;
        }
        return scope.Delta();
    }
};

__declspec(noinline) inline void TestEnclosedClipIsNotPushed(GraphicsFixture& gpu)
{
    SmallView probe(gpu);
    auto root  = std::make_unique<DxUi::Panel>();
    auto* rows = root->AddChild<DxUi::ScrollPanel>();
    rows->SetBounds(D2D1::RectF(20, 20, 300, 300));
    std::vector<DxUi::Label*> labels;
    for (int index = 0; index < 40; ++index)
    {
        auto* label = rows->AddChild<DxUi::Label>(std::format(L"Row {}", index));
        label->SetBounds(D2D1::RectF(30, 24.0f + 28.0f * static_cast<float>(index), 200, 48.0f + 28.0f * static_cast<float>(index)));
        labels.push_back(label);
    }
    rows->SetContentHeight(28.0f * 40.0f + 8.0f);
    probe.view.Controls().SetRoot(std::move(root));
    const DxUi::Detail::WorkCounters first = probe.Frame();
    Check(first.frame.paintRegionFull == 1u && first.frame.clipPushesSkipped == 0u, "the first frame is whole and clips to the viewport");
    Check(first.frame.paintCulled > 0u, "W4.10: a whole frame culls the rows outside the viewport");
    labels[3]->SetText(L"Row three, changed");
    const DxUi::Detail::WorkCounters changed = probe.Frame();
    std::cout << "  enclosed clip: " << changed.frame.paintRegionRects << " rectangle, " << changed.frame.clipPushesSkipped << " inner clips skipped, "
              << changed.frame.paintExecutions << " paints, " << changed.frame.paintCulled << " culled\n";
    Check(changed.frame.paintRegionRects == 1u && changed.frame.paintRegionFull == 0u, "the changed row repaints a region");
    Check(changed.frame.clipPushesSkipped == 1u, "W4.10: the ScrollPanel pushes no clip when the region lies inside its viewport (0 inner pushes)");
    // The ScrollPanel, the changed row and the rows whose extent (3 DIP reach) meets its snapped rectangle: 5, measured.
    Check(changed.frame.paintExecutions == 5u, "W4.10: the region paints the changed row, its ancestors and the rows its rectangle meets");
    std::cout << "PASS W4.10 enclosed clips emit no inner PushAxisAlignedClip\n";
}

__declspec(noinline) inline void TestUndeclaredControlsRepaintTheWholeView(GraphicsFixture& gpu)
{
    using PaintRegionScript::HaloButton;
    SmallView probe(gpu);
    auto root        = std::make_unique<DxUi::Panel>();
    auto* undeclared = root->AddChild<HaloButton>(L"Undeclared");
    undeclared->SetBounds(D2D1::RectF(20, 20, 140, 50));
    auto* declared = root->AddChild<PaintRegionScript::DeclaredHaloButton>(L"Declared");
    declared->SetBounds(D2D1::RectF(20, 80, 140, 110));
    auto* shifted = root->AddChild<PaintRegionScript::ShiftingPanel>();
    shifted->SetBounds(D2D1::RectF(200, 20, 400, 120));
    auto* inside = shifted->AddChild<DxUi::Button>(L"Inside");
    inside->SetBounds(D2D1::RectF(210, 30, 330, 60));
    auto* plain = root->AddChild<DxUi::Button>(L"Plain");
    plain->SetBounds(D2D1::RectF(20, 140, 140, 170));
    auto* escaping = root->AddChild<DxUi::Label>(L"Fits");
    escaping->SetMultiline(true);
    escaping->SetBounds(D2D1::RectF(200, 140, 260, 164));
    probe.view.Controls().SetRoot(std::move(root));
    static_cast<void>(probe.Frame());

    const auto expect = [&](std::string_view what, bool whole)
    {
        const DxUi::Detail::WorkCounters work = probe.Frame();
        std::cout << "  " << what << ": " << (work.frame.paintRegionFull != 0u ? "whole view" : "region") << ", " << work.frame.paintRegionRects
                  << " rectangles\n";
        // A preparation in which text newly escapes drops remaining rectangles and paints the whole view.
        Check(work.frame.preparations == 1u && (work.frame.paintRegionFull != 0u) == whole && (whole || work.frame.paintRegionRects != 0u),
              std::string(what).c_str());
    };
    plain->SetText(L"Plain 2");
    expect("a library control repaints its region", false);
    undeclared->SetHalo(true);
    expect("W4.10: an undeclared consumer control repaints the whole view", true);
    declared->SetHalo(true);
    expect("W4.10: a declared consumer control repaints its region", false);
    declared->SetHalo(false);
    expect("W4.10: a declared consumer control's shrinking reach repaints its region", false);
    inside->SetText(L"Inside 2");
    expect("W4.10: a library control below an undeclared consumer panel repaints the whole view", true);
    {
        const DxUi::Detail::WorkCounterScope scope;
        escaping->SetText(L"A caption far wider than its narrow box, escaping it");
        plain->SetText(L"Other");
        expect("W4.10: text that newly escapes its control repaints the whole view in the same preparation", true);
        const auto work            = scope.Delta().frame;
        const uint64_t framePixels = static_cast<uint64_t>(probe.width) * probe.height;
        Check(work.inkEscapes == 1u, "W4.10: the escape is counted once");
        Check(work.paintRegionRects == 1u && work.pixelsPainted > framePixels,
              "skip the second disjoint rectangle and count the first before the whole repaint");
    }
    escaping->SetText(L"Fits");
    expect("W4.10: a control whose ink escaped repaints the whole view when it changes", true);
    plain->SetText(L"Plain 3");
    expect("W4.10: once it fits again, regions resume", false);
    std::cout << "PASS W4.10 undeclared, declared and escaping controls\n";
}

__declspec(noinline) inline void TestDisjointDirtyRectFallbackMatchesWholeFrame(GraphicsFixture& gpu)
{
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ClipCutProbe final : public DxUi::Control
    {
    public:
        ClipCutProbe() noexcept
        {
            DeclarePaintOverhang();
        }
        void Paint(DxUi::ControlHost& host) const override
        {
            auto* const dc = host.GetDeviceContext();
            if (! dc)
                return;
            const auto bounds = GetBounds();
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(_expanded ? 0x2090D0u : 0x406080u)))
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

    class CountedPatch final : public DxUi::Control
    {
    public:
        CountedPatch() noexcept
        {
            DeclarePaintOverhang();
        }
        void Paint(DxUi::ControlHost& host) const override
        {
            ++paintCalls;
            auto* const dc = host.GetDeviceContext();
            if (! dc)
                return;
            if (auto* const brush = host.GetSolidBrush(D2D1::ColorF(_toggle ? 0xD04020u : 0x30A040u)))
                dc->FillRectangle(GetBounds(), brush);
        }
        void Flip(DxUi::ControlHost& host) noexcept
        {
            _toggle = ! _toggle;
            Invalidate(host);
        }
        mutable size_t paintCalls = 0u;

    private:
        bool _toggle = false;
    };
#pragma warning(pop)

    SmallView probe(gpu);
    auto root      = std::make_unique<DxUi::Panel>();
    auto* escaping = root->AddChild<DxUi::Label>(L"Fits");
    escaping->SetMultiline(true);
    escaping->SetBounds(D2D1::RectF(20.0f, 20.0f, 80.0f, 44.0f));
    auto* clipCut = root->AddChild<ClipCutProbe>();
    clipCut->SetBounds(D2D1::RectF(20.0f, 64.0f, 80.0f, 94.0f));
    auto* tail = root->AddChild<CountedPatch>();
    tail->SetBounds(D2D1::RectF(220.0f, 120.0f, 300.0f, 160.0f));
    probe.view.Controls().SetRoot(std::move(root));
    static_cast<void>(probe.Frame());

    const uint64_t framePixels = static_cast<uint64_t>(probe.width) * probe.height;

    const auto capturePixels = [&]()
    {
        Hr(gpu.Resize(probe.width, probe.height), "resize GPU target for probe readback");
        gpu.Bind();
        Hr(probe.view.Composite(gpu.context.get(), gpu.Viewport()), "composite probe frame");
        std::vector<uint8_t> pixels;
        Hr(gpu.Read(pixels), "read probe frame pixels");
        return pixels;
    };
    const auto verifyWholeParity = [&](const char* what)
    {
        const auto actual = capturePixels();
        probe.view.Controls().DebugDropRetainedStateForTest();
        Hr(probe.view.Prepare(probe.width, probe.height), "prepare clean whole reference frame");
        const auto expected = capturePixels();
        Check(actual == expected, what);
    };

    // Disjoint ink-escape fallback: rect 0 triggers _paintInkEscapedNew; rect 1 (tail) is skipped in partial loop.
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    tail->paintCalls         = 0u;
    {
        const DxUi::Detail::WorkCounterScope scope;
        escaping->SetText(L"A caption far wider than its narrow box, escaping it");
        tail->Flip(probe.view.Controls());
        static_cast<void>(probe.Frame());
        const auto after = scope.Delta().frame;
        Check(after.inkEscapes == 1u && after.paintRegionRects == 1u && after.paintRegionFull == 1u,
              "disjoint ink-escape triggers immediate whole fallback after rect 0");
        Check(tail->paintCalls == 1u, "disjoint rect 1 is skipped before whole fallback (painted once total)");
        Check(after.pixelsPainted > framePixels && after.pixelsPainted < framePixels * 2u,
              "pixelsPainted sums rect 0 before fallback plus whole fallback frame");
    }
    verifyWholeParity("embedded disjoint ink-escape fallback matches clean whole frame");

    // Reset escaping text and settle one clean frame before testing _paintClipDependentCut.
    escaping->SetText(L"Fits");
    static_cast<void>(probe.Frame());

    // Disjoint clip-dependent cut fallback: rect 0 triggers _paintClipDependentCut; rect 1 (tail) is skipped.
    tail->paintCalls = 0u;
    {
        const DxUi::Detail::WorkCounterScope scope;
        clipCut->SetExpanded(probe.view.Controls(), true);
        tail->Flip(probe.view.Controls());
        static_cast<void>(probe.Frame());
        const auto after = scope.Delta().frame;
        Check(after.inkEscapes == 0u && after.paintRegionRects == 1u && after.paintRegionFull == 1u,
              "disjoint clip-dependent cut triggers immediate whole fallback after rect 0");
        Check(tail->paintCalls == 1u, "disjoint rect 1 is skipped before clip-dependent whole fallback");
        Check(after.pixelsPainted > framePixels && after.pixelsPainted < framePixels * 2u,
              "clip-dependent pixelsPainted sums rect 0 before fallback plus whole fallback frame");
    }
    verifyWholeParity("embedded disjoint clip-dependent cut fallback matches clean whole frame");
}

// The verifier of declared reach: every library control class alone on a transparent surface, in each state and at the sizes
// that maximise its reach, at 96, 120, 144, 168 and 192 DPI. Every inked pixel lies inside the extent a panel culls it by
// (PaintExtentAccess::Extent: its bounds plus its reach, a panel's with its children), snapped outward. A control whose
// extent is unbounded in a state (an open ComboBox popup, text that escaped) has nothing to bound and is counted apart.
// Not covered here: TooltipLayer (the host's own layer, never in a tree; the host repaints the whole view for every
// tooltip change), PageHost during a transition (unbounded by declaration) and the ComboBox popup and Menu popups (W2.4).
// Tree and Grid borrow a model the probe keeps alive.
using ReachAdd = DxUi::Control* (*)(DxUi::Panel&, std::vector<std::shared_ptr<void>>&);
struct ReachCase final
{
    const char* name;
    ReachAdd add;
    D2D1_SIZE_F size;
};
// Every library control kind at its usual size and at the sizes that maximise its reach (the reach verifier's cases, also
// sampled mid-animation by TestReachMidAnimation).
[[nodiscard]] inline std::vector<ReachCase> ReachCases()
{
    using Case = ReachCase;
    return std::vector<Case>{
        {"Label", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Label>(L"Label text gjpqy"); }, {120, 24}},
        {"Label (wrapped, overflowing)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* label = r.AddChild<DxUi::Label>(L"A caption far wider than its narrow box, escaping it");
        label->SetMultiline(true);
        return label;
    },
         {60, 20}},
        {"Separator", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Separator>(); }, {160, 8}},
        {"Button", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Button>(L"Apply"); }, {100, 32}},
        {"Button (short)", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Button>(L"Apply"); }, {40, 12}},
        {"Toggle", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Toggle>(L"Sync"); }, {140, 28}},
        {"Toggle (short)", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Toggle>(L"Sync"); }, {40, 12}},
        {"Checkbox", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Checkbox>(L"Check"); }, {140, 28}},
        {"Checkbox (indeterminate, short)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* c = r.AddChild<DxUi::Checkbox>(L"Check");
        c->SetIndeterminate(true);
        return c;
    },
         {40, 12}},
        {"RadioButton", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::RadioButton>(L"Radio"); }, {140, 28}},
        {"RadioButtons",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* group = r.AddChild<DxUi::RadioButtons>();
        group->SetHeader(L"Header");
        group->AddItem(L"One");
        group->AddItem(L"Two");
        group->SetSelectedIndex(1);
        return group;
    },
         {160, 90}},
        {"ProgressBar",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* bar = r.AddChild<DxUi::ProgressBar>();
        bar->SetValue(60.0);
        return bar;
    },
         {160, 16}},
        {"ProgressBar (indeterminate, short)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* bar = r.AddChild<DxUi::ProgressBar>();
        bar->SetIndeterminate(true);
        return bar;
    },
         {60, 4}},
        {"PageIndicator (5)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* dots = r.AddChild<DxUi::PageIndicator>();
        dots->SetPageCount(5u);
        return dots;
    },
         {120, 20}},
        {"PageIndicator (16 in 120)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* dots = r.AddChild<DxUi::PageIndicator>();
        dots->SetPageCount(16u);
        dots->SetSelectedIndex(15u);
        return dots;
    },
         {120, 20}},
        {"PageIndicator (16 in 60, 8 tall)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* dots = r.AddChild<DxUi::PageIndicator>();
        dots->SetPageCount(16u);
        return dots;
    },
         {60, 8}},
        {"ThroughputGraph", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::ThroughputGraph>(); }, {160, 60}},
        {"Slider",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* slider = r.AddChild<DxUi::Slider>();
        slider->SetValue(0.0);
        return slider;
    },
         {160, 32}},
        {"Slider (12 tall, ticks, value 100)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* slider = r.AddChild<DxUi::Slider>();
        slider->SetTickMarks({0.0, 50.0, 100.0});
        slider->SetValue(100.0);
        return slider;
    },
         {200, 12}},
        {"Slider (vertical, 10 wide, ticks)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* slider = r.AddChild<DxUi::Slider>();
        slider->SetOrientation(DxUi::SliderOrientation::Vertical);
        slider->SetTickMarks({0.0, 50.0, 100.0});
        slider->SetValue(50.0);
        return slider;
    },
         {10, 160}},
        {"Slider (8-DIP horizontal axis)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* slider = r.AddChild<DxUi::Slider>();
        slider->SetTickMarks({0.0, 100.0});
        return slider;
    },
         {8, 32}},
        {"Slider (8-DIP vertical axis)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* slider = r.AddChild<DxUi::Slider>();
        slider->SetOrientation(DxUi::SliderOrientation::Vertical);
        slider->SetTickMarks({0.0, 100.0});
        return slider;
    },
         {32, 8}},
        {"Toolbar",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* bar = r.AddChild<DxUi::Toolbar>();
        bar->AddChild<DxUi::Button>(L"Tool")->SetBounds(D2D1::RectF(84, 64, 140, 88));
        return bar;
    },
         {200, 32}},
        {"MenuBar",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* bar = r.AddChild<DxUi::MenuBar>();
        bar->SetItems({{L"File", L'F'}, {L"Edit", L'E'}});
        return bar;
    },
         {200, 28}},
        {"TabControl (8 tabs in 160)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* tabs = r.AddChild<DxUi::TabControl>();
        for (int index = 0; index < 8; ++index)
            tabs->AddTab<DxUi::Label>(std::format(L"Tab title {}", index), L"Page");
        return tabs;
    },
         {160, 100}},
        {"ColorSwatch", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::ColorSwatch>(0xFF3366CCu); }, {32, 32}},
        {"RichTextEditor", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::RichTextEditor>(L"Rich text in a box"); }, {160, 60}},
        {"TextField", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::TextField>(L"Field text"); }, {160, 32}},
        {"TextField (short)", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::TextField>(L"Field text"); }, {60, 12}},
        {"ComboBox",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* combo = r.AddChild<DxUi::ComboBox>();
        combo->SetItems({{L"a", L"Alpha"}, {L"b", L"Beta"}});
        combo->SetSelectedIndex(0u);
        return combo;
    },
         {160, 32}},
        {"TagPicker",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* tags = r.AddChild<DxUi::TagPicker>();
        tags->SetOptions(L"All", {L"Red", L"Green", L"Blue"});
        return tags;
    },
         {200, 32}},
        {"StatusStrip", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::StatusStrip>(L"Ready"); }, {200, 24}},
        {"Splitter", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::Splitter>(); }, {8, 100}},
        {"NumericStepper", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::NumericStepper>(); }, {140, 32}},
        {"ColorPicker", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::ColorPicker>(); }, {316, 236}},
        {"ColorPicker (200x160)", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::ColorPicker>(); }, {200, 160}},
        {"Tree",
         [](DxUi::Panel& r, std::vector<std::shared_ptr<void>>& models) -> DxUi::Control*
    {
        auto model = std::make_shared<IncrementalParity::ParityTreeModel>();
        auto* tree = r.AddChild<DxUi::Tree>();
        tree->SetModel(model.get());
        models.push_back(std::move(model));
        return tree;
    },
         {160, 100}},
        {"Grid",
         [](DxUi::Panel& r, std::vector<std::shared_ptr<void>>& models) -> DxUi::Control*
    {
        auto model = std::make_shared<IncrementalParity::ParityGridModel>();
        auto* grid = r.AddChild<DxUi::Grid>();
        grid->SetModel(model.get());
        models.push_back(std::move(model));
        return grid;
    },
         {200, 100}},
        {"CardPanel", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::CardPanel>(); }, {160, 80}},
        {"FormField", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::FormField>(L"name", L"Name"); }, {200, 32}},
        {"Panel (a Button child)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* panel = r.AddChild<DxUi::Panel>();
        panel->AddChild<DxUi::Button>(L"Child")->SetBounds(D2D1::RectF(90, 70, 190, 102));
        return panel;
    },
         {160, 60}},
        {"StackPanel", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::StackPanel>(); }, {160, 60}},
        {"FlexPanel", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::FlexPanel>(); }, {160, 60}},
        {"FormPanel", [](DxUi::Panel& r, auto&) -> DxUi::Control* { return r.AddChild<DxUi::FormPanel>(); }, {160, 60}},
        {"ScrollPanel (rows)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* scroll = r.AddChild<DxUi::ScrollPanel>();
        for (int index = 0; index < 8; ++index)
            scroll->AddChild<DxUi::Button>(std::format(L"Row {}", index))
                ->SetBounds(D2D1::RectF(84, 64.0f + 30.0f * static_cast<float>(index), 220, 90.0f + 30.0f * static_cast<float>(index)));
        scroll->SetContentHeight(260.0f);
        return scroll;
    },
         {160, 80}},
        {"PopupLayer (a Button child)",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* layer = r.AddChild<DxUi::PopupLayer>();
        layer->AddChild<DxUi::Button>(L"Popup")->SetBounds(D2D1::RectF(90, 70, 190, 102));
        return layer;
    },
         {160, 60}},
        {"PageHost",
         [](DxUi::Panel& r, auto&) -> DxUi::Control*
    {
        auto* host = r.AddChild<DxUi::PageHost>();
        return host;
    },
         {160, 60}},
    };
}

__declspec(noinline) inline void TestDeclaredReachCoversEveryPixel(GraphicsFixture& gpu)
{
    using Case                    = ReachCase;
    const std::vector<Case> cases = ReachCases();
    enum class State : uint8_t
    {
        Normal,
        Hovered,
        Pressed,
        FocusVisible,
        FocusLost,
        Disabled,
    };
    constexpr std::array<std::pair<State, const char*>, 6u> states{{{State::Normal, "normal"},
                                                                    {State::Hovered, "hovered"},
                                                                    {State::Pressed, "pressed"},
                                                                    {State::FocusVisible, "focused, focus visible"},
                                                                    {State::FocusLost, "after the focus ring left"},
                                                                    {State::Disabled, "disabled"}}};
    size_t checked = 0u, unbounded = 0u;
    for (const Case& kind : cases)
    {
        float worst = -1000.0f;
        std::string worstWhere;
        for (const float dpi : {96.0f, 120.0f, 144.0f, 168.0f, 192.0f})
            for (const auto& [state, stateName] : states)
            {
                std::vector<std::shared_ptr<void>> models;
                SmallView probe(gpu);
                probe.width            = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
                probe.height           = static_cast<UINT>(std::lround(360.0f * dpi / 96.0f));
                auto root              = std::make_unique<DxUi::Panel>();
                DxUi::Control* control = kind.add(*root, models);
                // A fractional origin, so the fractional scales put the edges between pixels.
                const D2D1_RECT_F bounds = D2D1::RectF(140.3f, 100.6f, 140.3f + kind.size.width, 100.6f + kind.size.height);
                control->SetBounds(bounds);
                probe.view.Controls().SetRoot(std::move(root));
                static_cast<void>(probe.Frame(dpi));
                const auto point   = D2D1::Point2F((bounds.left + bounds.right) * 0.5f * dpi / 96.0f, (bounds.top + bounds.bottom) * 0.5f * dpi / 96.0f);
                const auto pointer = [&](DxUi::PointerAction action)
                {
                    DxUi::PointerEvent event{action, std::round(point.x), std::round(point.y)};
                    static_cast<void>(probe.view.DispatchPointer(event));
                };
                switch (state)
                {
                    case State::Normal: break;
                    case State::Hovered: pointer(DxUi::PointerAction::Move); break;
                    case State::Pressed:
                        pointer(DxUi::PointerAction::Move);
                        pointer(DxUi::PointerAction::Down);
                        break;
                    case State::FocusVisible:
                    case State::FocusLost:
                        probe.view.Controls().SetFocusControl(control, false);
                        static_cast<void>(probe.view.DispatchKey(VK_SHIFT, true));
                        static_cast<void>(probe.view.DispatchKey(VK_SHIFT, false));
                        if (state == State::FocusLost)
                        {
                            static_cast<void>(probe.Frame(dpi));
                            probe.view.Controls().SetFocusControl(nullptr, false);
                        }
                        break;
                    case State::Disabled: control->SetEnabled(false); break;
                }
                // A tooltip (a Tree's overflowing row) is the host's own layer, not the control's ink.
                static_cast<void>(probe.view.Controls().ClearTooltip());
                static_cast<void>(probe.Frame(dpi));
                DxUi::WindowHostBitmapCapture surface;
                Hr(probe.view.DebugReadSurfaceForTest(surface), "W4.10 verifier surface");
                if (state == State::Pressed)
                    pointer(DxUi::PointerAction::Up);
                D2D1_RECT_F extent{};
                if (! DxUi::PaintExtentAccess::Extent(probe.view.Controls(), *control, extent))
                {
                    ++unbounded; // nothing to bound: every invalidation of it repaints the whole view
                    continue;
                }
                DxUi::PaintOverhang drawn{};
                if (PaintReach::MeasureInkReach(surface, bounds, dpi, drawn))
                {
                    const float reach = (std::max)((std::max)(drawn.left, drawn.top), (std::max)(drawn.right, drawn.bottom));
                    if (reach > worst)
                    {
                        worst      = reach;
                        worstWhere = std::format("{} at {:.0f} DPI (left {:.2f} top {:.2f} right {:.2f} bottom {:.2f})",
                                                 stateName,
                                                 dpi,
                                                 drawn.left,
                                                 drawn.top,
                                                 drawn.right,
                                                 drawn.bottom);
                    }
                }
                if (const std::string where = PaintReach::InkOutsideExtent(surface, extent, dpi); ! where.empty())
                {
                    std::cerr << "  " << kind.name << ' ' << stateName << " at " << dpi << " DPI: " << where
                              << std::format(" (ink reaches left {:.2f} top {:.2f} right {:.2f} bottom {:.2f} DIP; extent [{:.2f}, {:.2f}, {:.2f}, {:.2f}])",
                                             drawn.left,
                                             drawn.top,
                                             drawn.right,
                                             drawn.bottom,
                                             extent.left,
                                             extent.top,
                                             extent.right,
                                             extent.bottom)
                              << '\n';
                    Check(false, "W4.10: a library control draws only within its painted extent (bounds plus declared reach)");
                }
                ++checked;
            }
        std::cout << "  reach " << kind.name << ": at most " << std::format("{:.2f}", worst) << " DIP outside its bounds, " << worstWhere << '\n';
    }
    std::cout << "PASS W4.10 declared reach covers every pixel: " << checked << " cases of " << cases.size()
              << " control kinds at 96, 120, 144, 168 and 192 DPI (" << unbounded << " unbounded cases skipped)\n";
}

// The clip-miss predicate at an extent's edge: an extent that ends exactly where the clip begins misses it, one that reaches
// any part of the clip's first pixel meets it (a cull with the extent short by one device pixel fails here).
__declspec(noinline) inline void TestClipMissAtTheExtentEdge(GraphicsFixture& gpu)
{
    for (const float dpi : {96.0f, 120.0f, 168.0f})
    {
        SmallView probe(gpu);
        probe.view.Controls().SetRoot(std::make_unique<DxUi::Panel>());
        static_cast<void>(probe.Frame(dpi));
        DxUi::ControlHost& host = probe.view.Controls();
        const float pixel       = 96.0f / dpi;
        // The clip is the pixel columns 100 to 120 and rows 100 to 120, as a region rectangle is.
        const D2D1_RECT_F clip = D2D1::RectF(100.0f * pixel, 100.0f * pixel, 120.0f * pixel, 120.0f * pixel);
        const DxUi::PaintExtentAccess::ClipScope restore(host);
        DxUi::PaintExtentAccess::SetClip(host, clip);
        const D2D1_MATRIX_3X2_F identity = D2D1::Matrix3x2F::Identity();
        const auto misses                = [&](float left, float top, float right, float bottom)
        { return DxUi::PaintExtentAccess::MissesClip(host, identity, D2D1::RectF(left, top, right, bottom)); };
        const float tenth = pixel * 0.1f;
        Check(misses(clip.left - 5.0f, clip.top, clip.left, clip.bottom), "W4.10: an extent that ends where the clip begins misses it");
        Check(! misses(clip.left - 5.0f, clip.top, clip.left + tenth, clip.bottom), "W4.10: an extent reaching a tenth into the clip's first pixel meets it");
        Check(! misses(clip.right - tenth, clip.top, clip.right + 5.0f, clip.bottom), "W4.10: an extent beginning in the clip's last pixel meets it");
        Check(misses(clip.right, clip.top, clip.right + 5.0f, clip.bottom), "W4.10: an extent beginning where the clip ends misses it");
        Check(! misses(clip.left, clip.bottom - tenth, clip.right, clip.bottom + 5.0f) && misses(clip.left, clip.bottom, clip.right, clip.bottom + 5.0f),
              "W4.10: the same holds at the clip's bottom edge");
    }
    std::cout << "PASS W4.10 the clip-miss predicate at the extent edge, 96, 120 and 168 DPI\n";
}

__declspec(noinline) inline void TestNonFiniteDamageRepaintsTheWholeView(GraphicsFixture& gpu)
{
    SmallView probe(gpu);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* patch = root->AddChild<PaintRegionScript::Patch>();
    patch->SetBounds(D2D1::RectF(30.0f, 40.0f, 50.0f, 60.0f));
    DxUi::ControlHost& host = probe.view.Controls();
    host.SetRoot(std::move(root));
    static_cast<void>(probe.Frame());

    const auto repaintIsWhole = [&]
    {
        patch->Flip();
        const auto work = probe.Frame().frame;
        return work.paintRegionFull == 1u && work.paintRegionRects == 0u;
    };
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (const D2D1_RECT_F bounds : {D2D1::RectF(10.0f, 20.0f, nan, 40.0f), D2D1::RectF(10.0f, 20.0f, 30.0f, inf)})
    {
        DxUi::PaintExtentAccess::AddDip(host, bounds);
        Check(repaintIsWhole(), "non-finite damage falls back to a whole repaint");
        DxUi::PaintExtentAccess::NoteClipDependentDraw(host, D2D1::Matrix3x2F::Identity(), bounds);
        Check(repaintIsWhole(), "non-finite clip-dependent drawing bounds fall back to a whole repaint");
    }
}

// Deterministic oracle scripts (Support.Tests.PaintRegions.h): the EdgeInk's last pixel column under a one-column region at
// 96, 120 and 168 DPI, a declared reach taken away, a moved control's old place, an overfull PageIndicator and a 12 DIP
// Slider. Each frame after the first is a region frame, compared with a fresh whole repaint.
__declspec(noinline) inline void TestRegionEdgeScripts(GraphicsFixture& gpu)
{
    using EmbeddedParity::EmbeddedParityScene;
    const auto make                   = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    constexpr std::string_view replay = "DxUi.EmbeddedTests.exe --test-paint-regions";
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::EdgeScript<96u, EmbeddedParityScene>(), make, "embedded 96 DPI", replay);
    RunParityScript(PaintRegionScript::EdgeScript<120u, EmbeddedParityScene>(), make, "embedded 120 DPI", replay);
    RunParityScript(PaintRegionScript::EdgeScript<168u, EmbeddedParityScene>(), make, "embedded 168 DPI", replay);
    RunParityScript(PaintRegionScript::OverfullPageIndicatorScript<EmbeddedParityScene>(), make, "embedded", replay);
    RunParityScript(PaintRegionScript::ThinSliderScript<EmbeddedParityScene>(), make, "embedded", replay);
    Check(scope.Delta().frame.paintRegionRects > 0u, "W4.10: the edge scripts compare region frames");
    std::cout << "PASS W4.10 region edges: a one-pixel extent edge, a reach taken away, a moved control, an overfull PageIndicator and a "
                 "12 DIP Slider, 0 differences\n";
}

// An undeclared consumer panel that paints its children into a command list and draws it 200 DIP lower: its child above the
// view must still be drawn. Also a library Panel inside it (declared, but painted through the undeclared parent's list).
class OffsetImagePanel final : public DxUi::Panel
{
public:
    OffsetImagePanel()                                   = default;
    OffsetImagePanel(const OffsetImagePanel&)            = delete;
    OffsetImagePanel& operator=(const OffsetImagePanel&) = delete;
    OffsetImagePanel(OffsetImagePanel&&)                 = delete;
    OffsetImagePanel& operator=(OffsetImagePanel&&)      = delete;
    ~OffsetImagePanel() override                         = default;
    void Paint(DxUi::ControlHost& host) const override
    {
        auto* dc = host.GetDeviceContext();
        if (! dc)
            return;
        wil::com_ptr<ID2D1CommandList> list;
        if (FAILED(dc->CreateCommandList(list.put())))
            return;
        wil::com_ptr<ID2D1Image> previous;
        dc->GetTarget(previous.put());
        dc->SetTarget(list.get());
        DxUi::Panel::Paint(host);
        dc->SetTarget(previous.get());
        if (FAILED(list->Close()))
            return;
        dc->DrawImage(list.get(), D2D1::Point2F(0.0f, 200.0f));
    }
};

__declspec(noinline) inline void TestUndeclaredComposingPanelsCullNothing(GraphicsFixture& gpu)
{
    for (const bool nested : {false, true})
    {
        const auto render = [&](bool regions, uint64_t& culled) -> std::vector<uint8_t>
        {
            const RegionsSwitch regionsSwitch(regions);
            SmallView probe(gpu);
            auto root           = std::make_unique<DxUi::Panel>();
            auto* panel         = root->AddChild<OffsetImagePanel>();
            DxUi::Panel* parent = panel;
            panel->SetBounds(D2D1::RectF(0, 0, 400, 300));
            if (nested)
            {
                parent = panel->AddChild<DxUi::Panel>();
                parent->SetBounds(D2D1::RectF(0, -200, 400, 300));
            }
            parent->AddChild<DxUi::Button>(L"Above the view")->SetBounds(D2D1::RectF(20, -150, 160, -118));
            parent->AddChild<DxUi::Button>(L"In the view")->SetBounds(D2D1::RectF(200, 20, 340, 52));
            probe.view.Controls().SetRoot(std::move(root));
            culled = probe.Frame().frame.paintCulled;
            DxUi::WindowHostBitmapCapture surface;
            Hr(probe.view.DebugReadSurfaceForTest(surface), "W4.10 composing panel surface");
            return std::move(surface.bgraPixels);
        };
        uint64_t culledOn = 0u, culledOff = 0u;
        const std::vector<uint8_t> on  = render(true, culledOn);
        const std::vector<uint8_t> off = render(false, culledOff);
        size_t differing               = 0u;
        for (size_t index = 0u; index + 4u <= on.size() && index + 4u <= off.size(); index += 4u)
            differing += std::memcmp(&on[index], &off[index], 4u) != 0 ? 1u : 0u;
        std::cout << "  undeclared composing panel" << (nested ? " around a library Panel" : "") << ": " << culledOn << " culled, " << differing
                  << " pixels differ from regions off\n";
        Check(on.size() == off.size() && differing == 0u && culledOn == 0u,
              "W4.10: nothing below an undeclared control is culled; it paints exactly as with regions off");
    }
    std::cout << "PASS W4.10 an undeclared panel that paints its children elsewhere loses none of them\n";
}

// A ColorPicker in a box smaller than its parts (200 x 160 DIP, the probe): its field, strip and swatches are drawn
// past the box, which its reach covers; its R, G, B and hex rows are laid out in less room than they need and their text
// overflows their boxes, which ink escape detects, so every change repaints the whole view (a known cost, recorded in the
// receipt). The oracle requires the pixels to stay right at 96 and 168 DPI.
template <UINT Dpi> void BuildSmallColorPicker(EmbeddedParity::EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* picker = root->AddChild<DxUi::ColorPicker>();
    picker->SetColor(0xFF3366CCu);
    picker->SetBounds(D2D1::RectF(100.3f, 80.6f, 300.3f, 240.6f));
    scene.slots[0] = root.get();
    scene.slots[1] = picker;
    scene.SetRoot(std::move(root));
}
template <UINT Dpi> void StepSmallColorPicker(EmbeddedParity::EmbeddedParityScene& scene, IncrementalParity::Rng& rng, size_t step)
{
    if (step == 1u)
    {
        IncrementalParity::NoteStep("dpi");
        scene.SetDpi(Dpi);
        return;
    }
    IncrementalParity::NoteStep("ColorPicker::SetColor");
    static_cast<DxUi::ColorPicker*>(scene.slots[1])->SetColor(0xFF000000u | rng.Below(0xFFFFFFu));
}
inline constexpr std::array<uint64_t, 2u> kSmallColorPickerSeeds{0x04101001u, 0x04101002u};

__declspec(noinline) inline void TestSmallColorPickerStaysRight(GraphicsFixture& gpu)
{
    using EmbeddedParity::EmbeddedParityScene;
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(
        IncrementalParity::ParityScript<EmbeddedParityScene>{
            "small-color-picker", kSmallColorPickerSeeds, 8u, &BuildSmallColorPicker<96u>, &StepSmallColorPicker<96u>},
        make,
        "embedded 96 DPI",
        "DxUi.EmbeddedTests.exe --test-paint-regions");
    RunParityScript(
        IncrementalParity::ParityScript<EmbeddedParityScene>{
            "small-color-picker", kSmallColorPickerSeeds, 8u, &BuildSmallColorPicker<168u>, &StepSmallColorPicker<168u>},
        make,
        "embedded 168 DPI",
        "DxUi.EmbeddedTests.exe --test-paint-regions");
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  ColorPicker 200 x 160: " << work.frame.paintRegionRects << " region rectangles, " << work.frame.paintRegionFull << " whole repaints, "
              << work.frame.inkEscapes << " ink escapes over the two scripts (incremental and fresh scenes)\n";
    std::cout << "PASS W4.10 a ColorPicker smaller than its parts stays right (its changes repaint the whole view)\n";
}
__declspec(noinline) inline void TestRegionParityScripts(GraphicsFixture& gpu)
{
    using EmbeddedParity::EmbeddedParityScene;
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::RegionScript<EmbeddedParityScene>(), make, "embedded", "DxUi.EmbeddedTests.exe --test-paint-regions");
    RunParityScript(PaintRegionScript::RegionDpiScript<EmbeddedParityScene>(), make, "embedded", "DxUi.EmbeddedTests.exe --test-paint-regions");
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  regions oracle: " << work.frame.paintRegionRects << " region rectangles and " << work.frame.paintRegionFull << " whole repaints, "
              << work.frame.paintCulled << " children culled, " << work.frame.inkEscapes << " ink escapes\n";
    Check(work.frame.paintRegionRects > 0u && work.frame.paintCulled > 0u && work.frame.inkEscapes > 0u,
          "W4.10: the regions oracle compares partial frames, culled children and escaping text");
    std::cout << "PASS W4.10 regions oracle: 0 differences after every partial frame\n";
}

// The cost of culling (receipt): DxUi.EmbeddedTests.exe --paint-region-cull-bench <frames> [Hardware|Warp]. One view
// (1920x1080, 96 DPI) whose root holds a Label that changes every frame and, in mode "cull", 10,000 Labels below the view's
// region that a frame skips; mode "empty" holds the changing Label alone. Per frame the UI thread's cycles in Prepare
// (QueryThreadCycleTime); the medians' difference over 10,000 is the cycles per culled child. One JSON line per mode.
inline int RunCullBench(int argc, wchar_t** argv)
{
    if (argc < 3)
    {
        std::fputs("--paint-region-cull-bench requires a frame count.\n", stderr);
        return 2;
    }
    const size_t frames      = static_cast<size_t>(std::wcstoull(argv[2], nullptr, 10));
    const bool warp          = argc < 4 || std::wstring_view(argv[3]) != L"Hardware";
    constexpr size_t kCulled = 10'000u;
    GraphicsFixture gpu;
    gpu.width  = 1920u;
    gpu.height = 1080u;
    Hr(gpu.Create(warp), "cull bench device");
    std::array<uint64_t, 2u> medians{};
    for (size_t mode = 0u; mode < 2u; ++mode)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "cull bench graphics");
        DxUi::EmbeddedHost view;
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "cull bench view");
        auto root     = std::make_unique<DxUi::Panel>();
        auto* changed = root->AddChild<DxUi::Label>(L"Value 0");
        changed->SetBounds(D2D1::RectF(8, 8, 200, 32));
        if (mode == 0u)
            for (size_t index = 0u; index < kCulled; ++index)
                // 500 distinct strings, within the host's text layout table (beyond its bound a string's ink is unknown and its
                // control is never culled).
                root->AddChild<DxUi::Label>(std::format(L"Row {}", index % 500u))
                    ->SetBounds(D2D1::RectF(8, 60.0f + 2.0f * static_cast<float>(index % 500u), 200, 80.0f + 2.0f * static_cast<float>(index % 500u)));
        view.Controls().SetRoot(std::move(root));
        Hr(view.Prepare(gpu.width, gpu.height), "cull bench first frame");
        std::vector<uint64_t> cycles;
        cycles.reserve(frames);
        uint64_t culled = 0u, rects = 0u;
        for (size_t frame = 0u; frame < frames + 8u; ++frame)
        {
            changed->SetText(frame % 2u == 0u ? L"Value 1" : L"Value 2");
            const DxUi::Detail::WorkCounterScope scope;
            ULONG64 before = 0u, after = 0u;
            QueryThreadCycleTime(GetCurrentThread(), &before);
            Hr(view.Prepare(gpu.width, gpu.height), "cull bench frame");
            QueryThreadCycleTime(GetCurrentThread(), &after);
            gpu.Bind();
            Hr(view.Composite(gpu.context.get(), gpu.Viewport()), "cull bench composition");
            gpu.context->Flush();
            if (frame < 8u)
                continue;
            const DxUi::Detail::WorkCounters work = scope.Delta();
            culled += work.frame.paintCulled;
            rects += work.frame.paintRegionRects;
            cycles.push_back(after - before);
        }
        std::ranges::sort(cycles);
        medians[mode] = cycles[cycles.size() / 2u];
        std::cout << "{\"mode\":\"" << (mode == 0u ? "cull" : "empty") << "\",\"adapter\":\"" << (warp ? "WARP" : "Hardware") << "\",\"frames\":" << frames
                  << ",\"prepareCyclesMedian\":" << medians[mode] << ",\"prepareCyclesP10\":" << cycles[cycles.size() / 10u]
                  << ",\"prepareCyclesP90\":" << cycles[cycles.size() * 9u / 10u] << ",\"culledPerFrame\":" << culled / frames
                  << ",\"regionRectsPerFrame\":" << static_cast<double>(rects) / static_cast<double>(frames) << "}\n";
        view.Detach();
    }
    std::cout << "{\"cyclesPerCulledChild\":" << (static_cast<double>(medians[0]) - static_cast<double>(medians[1])) / static_cast<double>(kCulled) << "}\n";
    return 0;
}

inline void Run(GraphicsFixture& gpu)
{
    TestDeclaredReachCoversEveryPixel(gpu);
    TestFx5HoverRegionGate();
    TestFx5RegionFramesKeepCaches();
    TestFx12ScrollPaintsVisibleChildren();
    TestEnclosedClipIsNotPushed(gpu);
    TestUndeclaredControlsRepaintTheWholeView(gpu);
    TestDisjointDirtyRectFallbackMatchesWholeFrame(gpu);
    TestRegionEdgeScripts(gpu);
    TestClipMissAtTheExtentEdge(gpu);
    TestNonFiniteDamageRepaintsTheWholeView(gpu);
    TestUndeclaredComposingPanelsCullNothing(gpu);
    TestSmallColorPickerStaysRight(gpu);
    TestRegionParityScripts(gpu);
}
} // namespace PaintRegionTests

// ---------------------------------------------------------------------------------------------------------------------
// The second round's findings (W4.10 round 3), each a test that failed before its fix, and the reach verifier's coverage of
// the states the first one left out (every Button variant and appearance, every TabControl selection with focus, motion
// mid-flight, right-to-left flow and high contrast). The frame verifier (Support.Tests.FrameVerifier.h) checks every region
// and culled frame these tests make as well.
namespace PaintRegionRoundTwo
{
using EmbeddedParity::EmbeddedParityScene;
using IncrementalParity::CenterOf;
using IncrementalParity::NoteStep;
using IncrementalParity::ParityPointer;
using IncrementalParity::Rng;
using PaintRegionScript::Patch;
using PaintRegionTests::RegionsSwitch;
using PaintRegionTests::SmallView;

inline constexpr std::array<uint64_t, 1u> kSeed{0x0410'0003u};
inline constexpr std::string_view kReplay = "DxUi.EmbeddedTests.exe --test-paint-regions";

// The number and box of differing BGRA pixels, or an empty string.
[[nodiscard]] inline std::string DiffPixels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT width)
{
    if (a.size() != b.size())
        return std::format("sizes differ {} {}", a.size(), b.size());
    size_t differing = 0u;
    UINT left = UINT_MAX, top = UINT_MAX, right = 0u, bottom = 0u;
    for (size_t offset = 0u; offset + 4u <= a.size(); offset += 4u)
    {
        if (std::memcmp(&a[offset], &b[offset], 4u) == 0)
            continue;
        const UINT x = static_cast<UINT>((offset / 4u) % width), y = static_cast<UINT>((offset / 4u) / width);
        ++differing;
        left   = (std::min)(left, x);
        top    = (std::min)(top, y);
        right  = (std::max)(right, x);
        bottom = (std::max)(bottom, y);
    }
    if (differing == 0u)
        return {};
    return std::format("{} pixels differ inside ({},{})-({},{})", differing, left, top, right, bottom);
}

// --- E1: a Selector button focused with focus visible; a Patch 3.5 DIP to its right flips (a region frame that culled the
// button, whose ring reaches 4.5 DIP).
inline void BuildSelectorNeighbour(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* button = root->AddChild<DxUi::Button>(L"Selector");
    button->SetVariant(DxUi::ButtonVariant::Selector);
    button->SetBounds(D2D1::RectF(100, 100, 220, 132));
    auto* patch = root->AddChild<Patch>();
    patch->SetBounds(D2D1::RectF(223.5f, 100, 260, 132));
    scene.slots[0] = root.get();
    scene.slots[1] = button;
    scene.slots[2] = patch;
    scene.SetRoot(std::move(root));
}
inline void StepFocusThenFlip(EmbeddedParityScene& scene, Rng&, size_t step)
{
    if (step == 1u)
    {
        NoteStep("focus slot 1, focus visible");
        scene.Host().SetFocusControl(scene.slots[1], false);
        scene.Key(VK_SHIFT);
        return;
    }
    NoteStep("the Patch beside it flips");
    static_cast<Patch*>(scene.slots[2])->Flip();
}

// --- H1 / E1 in whole frames: a Selector whose declared 3 DIP extent ended outside the view while its ring reached into it.
inline void BuildSelectorOffView(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* button = root->AddChild<DxUi::Button>(L"Selector");
    button->SetVariant(DxUi::ButtonVariant::Selector);
    button->SetBounds(D2D1::RectF(-120, 100, -3.5f, 132));
    auto* patch = root->AddChild<Patch>();
    patch->SetBounds(D2D1::RectF(0.0f, 90.0f, 40.0f, 140.0f));
    scene.slots[0] = root.get();
    scene.slots[1] = button;
    scene.slots[2] = patch;
    scene.SetRoot(std::move(root));
}

// --- E2: a focused TabControl whose one tab title is far wider than the control; a Patch where its ring landed flips.
inline void BuildTabRing(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root  = std::make_unique<DxUi::Panel>();
    auto* tabs = root->AddChild<DxUi::TabControl>();
    tabs->AddTab<DxUi::Label>(L"A very long piece of text that cannot fit the box at all WWWWWWWW", L"Page");
    tabs->SetBounds(D2D1::RectF(140.3f, 100.6f, 220.3f, 200.6f));
    auto* patch = root->AddChild<Patch>();
    patch->SetBounds(D2D1::RectF(0.0f, 90.0f, 40.0f, 140.0f));
    scene.slots[0] = root.get();
    scene.slots[1] = tabs;
    scene.slots[2] = patch;
    scene.SetRoot(std::move(root));
}

// --- B1: the pointer moves straight onto a TagPicker's input box (its inner ComboBox) and away: TagPicker::Paint draws its
// whole frame in the hover colours of that ComboBox.
inline void BuildTagPicker(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root  = std::make_unique<DxUi::Panel>();
    auto* tags = root->AddChild<DxUi::TagPicker>();
    tags->SetOptions(L"All", {L"Red", L"Green", L"Blue", L"Cyan"});
    tags->SetSelectedValues({L"Red", L"Green"});
    tags->SetBounds(D2D1::RectF(40, 40, 440, 110));
    scene.slots[0] = root.get();
    scene.slots[1] = tags;
    scene.slots[2] = tags->DebugGetEmbeddedCombo();
    scene.SetRoot(std::move(root));
}
inline void StepTagPicker(EmbeddedParityScene& scene, Rng&, size_t step)
{
    if (step % 2u == 1u)
    {
        NoteStep("pointer onto the TagPicker's input box (its inner ComboBox)");
        scene.Pointer(ParityPointer::Move, CenterOf(*scene.slots[2]));
    }
    else
    {
        NoteStep("pointer away from the TagPicker");
        scene.Pointer(ParityPointer::Move, D2D1::Point2F(600.0f, 440.0f));
    }
}
// The same TagPicker inside a ScrollPanel: the inner hover a ScrollPanel tracks.
inline void BuildScrolledTagPicker(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    auto* tags   = scroll->AddChild<DxUi::TagPicker>();
    tags->SetOptions(L"All", {L"Red", L"Green", L"Blue", L"Cyan"});
    tags->SetSelectedValues({L"Red"});
    tags->SetBounds(D2D1::RectF(40, 40, 440, 110));
    scroll->SetContentHeight(400.0f);
    scroll->SetBounds(D2D1::RectF(20, 20, 470, 300));
    scene.slots[0] = root.get();
    scene.slots[1] = tags;
    scene.slots[2] = tags->DebugGetEmbeddedCombo();
    scene.SetRoot(std::move(root));
}

// --- B3: a PopupLayer inside a ScrollPanel: its overlay child, below the ScrollPanel's bounds, moves when the panel scrolls.
inline void BuildScrolledPopup(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    for (int index = 0; index < 20; ++index)
        scroll->AddChild<DxUi::Button>(std::format(L"Row {}", index))
            ->SetBounds(D2D1::RectF(30, 26.0f + 30.0f * static_cast<float>(index), 200, 52.0f + 30.0f * static_cast<float>(index)));
    auto* layer = scroll->AddChild<DxUi::PopupLayer>();
    layer->SetBounds(D2D1::RectF(40, 180, 260, 300));
    layer->AddChild<DxUi::Button>(L"Popup below the panel")->SetBounds(D2D1::RectF(40, 180, 260, 300));
    scroll->SetContentHeight(30.0f * 20.0f + 8.0f);
    scroll->SetBounds(D2D1::RectF(20, 20, 300, 200));
    scene.slots[0] = root.get();
    scene.slots[1] = scroll;
    scene.slots[2] = layer;
    scene.SetRoot(std::move(root));
}
inline void StepScrolledPopup(EmbeddedParityScene& scene, Rng&, size_t step)
{
    const D2D1_POINT_2F point = D2D1::Point2F(120.0f, 60.0f);
    switch (step % 4u)
    {
        case 1u:
        case 2u:
            NoteStep("wheel over the ScrollPanel (its PopupLayer child moves with the content)");
            scene.Pointer(ParityPointer::Move, point);
            scene.Pointer(ParityPointer::Wheel, point, step % 4u == 1u ? -120.0f : 120.0f);
            break;
        case 3u:
            NoteStep("ScrollPanel::SetScrollOffset");
            static_cast<DxUi::ScrollPanel*>(scene.slots[1])->SetScrollOffset(45.5f);
            break;
        default:
            NoteStep("the PopupLayer hides and shows");
            scene.slots[2]->SetVisible(! scene.slots[2]->IsVisible());
            break;
    }
}

// --- W5.12 (seed 0x5EED10AC of layout-scopes): the pointer moves from one TextField to another inside the same ScrollPanel.
// The host's hovered control stays the ScrollPanel; only the hover the ScrollPanel tracks itself changes, and that change
// alone must ask for the frame that repaints both fields.
inline void BuildScrolledFields(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    auto* first  = scroll->AddChild<DxUi::TextField>(L"First");
    first->SetBounds(D2D1::RectF(40, 40, 300, 72));
    auto* second = scroll->AddChild<DxUi::TextField>(L"Second");
    second->SetBounds(D2D1::RectF(40, 90, 300, 122));
    scroll->SetContentHeight(400.0f);
    scroll->SetBounds(D2D1::RectF(20, 20, 470, 300));
    scene.slots[0] = root.get();
    scene.slots[1] = first;
    scene.slots[2] = second;
    scene.SetRoot(std::move(root));
}
inline void StepScrolledFields(EmbeddedParityScene& scene, Rng&, size_t step)
{
    NoteStep(step % 2u == 1u ? "pointer onto the first TextField" : "pointer onto the second TextField, in the same ScrollPanel");
    scene.Pointer(ParityPointer::Move, CenterOf(*scene.slots[step % 2u == 1u ? 1u : 2u]));
}

__declspec(noinline) inline void TestScrollPanelInnerHoverAsksForAFrame(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    using Script    = IncrementalParity::ParityScript<EmbeddedParityScene>;
    RunParityScript(Script{"scrolled-field-to-field-hover", kSeed, 4u, &BuildScrolledFields, &StepScrolledFields}, make, "embedded", kReplay);
    std::cout << "PASS W5.12 a hover that moves between two children of one ScrollPanel repaints both, 0 differences\n";
}

// --- W5.12 (seed 0x5EED100A of layout-scopes): a hidden row becomes a PageHost's page. Hidden, it was never arranged at its
// new bounds, so its children still stand where the row was. A whole frame must not paint the hidden page either: a region
// frame culls the PageHost by its own extent and never reaches those children.
inline void BuildHiddenPage(EmbeddedParityScene& scene)
{
    scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
    auto root    = std::make_unique<DxUi::Panel>();
    auto* column = root->AddChild<DxUi::FlexPanel>();
    auto* row    = column->AddChild<DxUi::FlexPanel>();
    static_cast<void>(row->SetOrientation(DxUi::StackOrientation::Horizontal));
    row->AddChild<DxUi::Label>(L"Row");
    row->AddChild<DxUi::Button>(L"Go");
    column->SetBounds(D2D1::RectF(20, 20, 400, 60));
    auto* pages = root->AddChild<DxUi::PageHost>();
    pages->SetBounds(D2D1::RectF(20, 100, 400, 140));
    auto* probe = root->AddChild<DxUi::Label>(L"Probe");
    probe->SetBounds(D2D1::RectF(20, 20, 400, 60));
    scene.slots[0] = column;
    scene.slots[1] = row;
    scene.slots[2] = pages;
    scene.slots[3] = probe;
    scene.SetRoot(std::move(root));
}
inline void StepHiddenPage(EmbeddedParityScene& scene, Rng&, size_t step)
{
    switch (step)
    {
        case 1u:
            NoteStep("the row hides");
            scene.slots[1]->SetVisible(false);
            break;
        case 2u:
        {
            NoteStep("the hidden row becomes the PageHost's page");
            auto* column                       = static_cast<DxUi::FlexPanel*>(scene.slots[0]);
            std::unique_ptr<DxUi::Control> row = column->TakeChild(0u);
            static_cast<void>(column->CompactChildren());
            static_cast<DxUi::PageHost*>(scene.slots[2])->SetPage(std::move(row));
            break;
        }
        default:
            NoteStep("a Label where the row stood changes");
            static_cast<DxUi::Label*>(scene.slots[3])->SetText(std::format(L"Probe {}", step));
            break;
    }
}

__declspec(noinline) inline void TestHiddenPageIsNotPainted(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    using Script    = IncrementalParity::ParityScript<EmbeddedParityScene>;
    RunParityScript(Script{"hidden-page", kSeed, 4u, &BuildHiddenPage, &StepHiddenPage}, make, "embedded", kReplay);
    std::cout << "PASS W5.12 a hidden PageHost page paints nothing, in region and whole frames, 0 differences\n";
}

// W5.12 round 2: B1 on the transition path. A hidden page that comes in by a transition paints nothing during it: the frame
// half way equals the same transition to an empty page.
[[nodiscard]] inline IncrementalParity::ParityFrame CaptureTransitionHalfWay(GraphicsFixture& gpu, std::unique_ptr<DxUi::Control> incoming)
{
    EmbeddedParityScene scene(gpu.device.get());
    DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
    theme.reducedMotion      = false;
    scene.Host().SetTheme(theme);
    auto root   = std::make_unique<DxUi::Panel>();
    auto* pages = root->AddChild<DxUi::PageHost>();
    pages->SetBounds(D2D1::RectF(20, 40, 420, 240));
    auto outgoing = std::make_unique<DxUi::Label>(L"Outgoing page");
    outgoing->SetBounds(D2D1::RectF(20, 40, 420, 80));
    pages->SetPage(std::move(outgoing));
    scene.SetRoot(std::move(root));
    static_cast<void>(scene.Capture(false));
    pages->SetPage(std::move(incoming));
    Check(pages->HasActiveTransition(), "W5.12: a page set with motion on starts a transition");
    pages->DebugFreezeTransitionProgress(0.5f);
    return scene.Capture(true);
}

__declspec(noinline) inline void TestHiddenIncomingPageIsNotPaintedInTransition(GraphicsFixture& gpu)
{
    auto hidden = std::make_unique<DxUi::Button>(L"Hidden incoming page");
    hidden->SetBounds(D2D1::RectF(20, 40, 420, 240));
    hidden->SetVisible(false);
    IncrementalParity::ParityFrame withHidden = CaptureTransitionHalfWay(gpu, std::move(hidden));
    auto empty                                = std::make_unique<DxUi::Panel>();
    empty->SetBounds(D2D1::RectF(20, 40, 420, 240));
    IncrementalParity::ParityFrame withEmpty = CaptureTransitionHalfWay(gpu, std::move(empty));
    // The pixels alone: the two trees differ (a hidden Button, an empty Panel) by design.
    withHidden.controls.clear();
    withHidden.uia.clear();
    withEmpty.controls.clear();
    withEmpty.uia.clear();
    const std::string difference = IncrementalParity::FirstDifference(withHidden, withEmpty, 0u, EmbeddedParityScene::kKnownDifferences, nullptr);
    Check(difference.empty(),
          std::format("W5.12: a hidden incoming page paints nothing during a PageHost transition (against an empty page): {}", difference).c_str());
    std::cout << "PASS W5.12 a hidden incoming page paints nothing during a PageHost transition\n";
}

__declspec(noinline) inline void TestRoundTwoScripts(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    using Script    = IncrementalParity::ParityScript<EmbeddedParityScene>;
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(Script{"selector-neighbour", kSeed, 3u, &BuildSelectorNeighbour, &StepFocusThenFlip}, make, "embedded", kReplay);
    RunParityScript(Script{"selector-off-view", kSeed, 3u, &BuildSelectorOffView, &StepFocusThenFlip}, make, "embedded", kReplay);
    RunParityScript(Script{"tabcontrol-ring", kSeed, 3u, &BuildTabRing, &StepFocusThenFlip}, make, "embedded", kReplay);
    RunParityScript(Script{"tagpicker-hover", kSeed, 6u, &BuildTagPicker, &StepTagPicker}, make, "embedded", kReplay);
    RunParityScript(Script{"scrolled-tagpicker-hover", kSeed, 6u, &BuildScrolledTagPicker, &StepTagPicker}, make, "embedded", kReplay);
    RunParityScript(Script{"scrolled-popup-layer", kSeed, 8u, &BuildScrolledPopup, &StepScrolledPopup}, make, "embedded", kReplay);
    Check(scope.Delta().frame.paintRegionRects > 0u, "W4.10: the round-two scripts compare region frames");
    std::cout << "PASS W4.10 round 3 scripts: Selector focus ring (E1, H1), TabControl ring outside the control (E2), TagPicker inner "
                 "hover (B1), a PopupLayer in a scrolled ScrollPanel (B3), 0 differences\n";
}

// --- A1: a fractional DPI. The region and the cull snap with the DPI the surface is painted at, not an integer rounding of it.
__declspec(noinline) inline void TestFractionalDpiRegions(GraphicsFixture& gpu)
{
    for (const float dpi : {120.75f, 150.5f, 144.0f})
    {
        SmallView incremental(gpu), fresh(gpu);
        Patch* patches[2]{};
        SmallView* views[2]{&incremental, &fresh};
        for (int index = 0; index < 2; ++index)
        {
            auto root = std::make_unique<DxUi::Panel>();
            root->AddChild<DxUi::Label>(L"Fractional scale")->SetBounds(D2D1::RectF(10, 10, 200, 34));
            patches[index] = root->AddChild<Patch>();
            patches[index]->SetBounds(D2D1::RectF(100.3f, 60.7f, 250.6f, 150.2f));
            views[index]->view.Controls().SetRoot(std::move(root));
            static_cast<void>(views[index]->Frame(dpi));
        }
        for (int flip = 0; flip < 2; ++flip)
        {
            patches[0]->Flip();
            patches[1]->Flip();
            const DxUi::Detail::WorkCounters work = incremental.Frame(dpi);
            {
                const RegionsSwitch off(false);
                fresh.view.Controls().Invalidate();
                static_cast<void>(fresh.Frame(dpi));
            }
            DxUi::WindowHostBitmapCapture a, b;
            Hr(incremental.view.DebugReadSurfaceForTest(a), "W4.10 fractional DPI region surface");
            Hr(fresh.view.DebugReadSurfaceForTest(b), "W4.10 fractional DPI whole surface");
            const std::string difference = DiffPixels(a.bgraPixels, b.bgraPixels, a.widthPx);
            std::cout << "  " << dpi << " DPI, flip " << flip + 1 << ": " << work.frame.paintRegionRects << " region rectangle, "
                      << (difference.empty() ? std::string("0 differences") : difference) << '\n';
            Check(work.frame.paintRegionRects == 1u && work.frame.paintRegionFull == 0u, "W4.10: a flip at a fractional DPI repaints its region");
            Check(difference.empty(), "W4.10 (A1): at a fractional DPI the region frame equals the whole repaint");
        }
    }
    std::cout << "PASS W4.10 fractional DPI: regions at 120.75, 150.5 and 144 DPI equal whole repaints\n";
}

// --- D1, F1, H1: whole frames with regions and culling on equal the same scene with them off.
inline std::string OnOff(GraphicsFixture& gpu, void (*build)(DxUi::Panel&, std::vector<DxUi::Control*>&), float dpi, uint64_t& culled, uint64_t& skipped)
{
    const auto render = [&](bool regions) -> DxUi::WindowHostBitmapCapture
    {
        const RegionsSwitch regionsSwitch(regions);
        SmallView probe(gpu);
        probe.width  = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
        probe.height = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
        auto root    = std::make_unique<DxUi::Panel>();
        std::vector<DxUi::Control*> focus;
        build(*root, focus);
        probe.view.Controls().SetRoot(std::move(root));
        DxUi::Detail::WorkCounters work = probe.Frame(dpi);
        if (! focus.empty())
        {
            probe.view.Controls().SetFocusControl(focus[0], false);
            static_cast<void>(probe.view.DispatchKey(VK_SHIFT, true));
            static_cast<void>(probe.view.DispatchKey(VK_SHIFT, false));
            probe.view.Controls().Invalidate();
            work = probe.Frame(dpi);
        }
        if (regions)
        {
            culled  = work.frame.paintCulled;
            skipped = work.frame.clipPushesSkipped;
        }
        DxUi::WindowHostBitmapCapture surface;
        Hr(probe.view.DebugReadSurfaceForTest(surface), "W4.10 regions on/off surface");
        return surface;
    };
    // The verifier would report the same difference first: this test names it itself.
    const DxUi::WindowHostBitmapCapture on = [&]
    {
        const bool verifying = DxUi::Detail::GetPaintRegionVerificationForTest();
        DxUi::Detail::SetPaintRegionVerificationForTest(false);
        auto surface = render(true);
        DxUi::Detail::SetPaintRegionVerificationForTest(verifying);
        return surface;
    }();
    const DxUi::WindowHostBitmapCapture off = render(false);
    return DiffPixels(on.bgraPixels, off.bgraPixels, on.widthPx);
}
// D1: the inner viewport encloses the outer one on three sides and ends 0.1 DIP above it: after the outer antialiased clip, the
// paint clip's last row is partly covered, and the inner clip must be pushed to cover it less.
inline void BuildNestedScroll(DxUi::Panel& root, std::vector<DxUi::Control*>&)
{
    auto* outer = root.AddChild<DxUi::ScrollPanel>();
    outer->SetBounds(D2D1::RectF(10, 10, 300, 200.3f));
    auto* inner = outer->AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(5, 5, 310, 200.2f));
    inner->AddChild<Patch>()->SetBounds(D2D1::RectF(0, 0, 320, 260));
}
// A whole pixel-aligned viewport inside the view: the inner clip is still skipped where it changes nothing.
inline void BuildAlignedNestedScroll(DxUi::Panel& root, std::vector<DxUi::Control*>&)
{
    auto* outer = root.AddChild<DxUi::ScrollPanel>();
    outer->SetBounds(D2D1::RectF(0, 0, 480, 320));
    auto* inner = outer->AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(-5, -5, 490, 330));
    inner->AddChild<Patch>()->SetBounds(D2D1::RectF(0, 0, 320, 260));
}
// F1: an undeclared consumer panel that composes its overlay pass through a command list drawn 200 DIP lower; a PopupLayer
// below it holds a Button above the view.
class OverlayImagePanel final : public DxUi::Panel
{
public:
    OverlayImagePanel()                                    = default;
    OverlayImagePanel(const OverlayImagePanel&)            = delete;
    OverlayImagePanel& operator=(const OverlayImagePanel&) = delete;
    OverlayImagePanel(OverlayImagePanel&&)                 = delete;
    OverlayImagePanel& operator=(OverlayImagePanel&&)      = delete;
    ~OverlayImagePanel() override                          = default;
    void PaintOverlay(DxUi::ControlHost& host) const override
    {
        auto* dc = host.GetDeviceContext();
        if (! dc)
            return;
        wil::com_ptr<ID2D1CommandList> list;
        if (FAILED(dc->CreateCommandList(list.put())))
            return;
        wil::com_ptr<ID2D1Image> previous;
        dc->GetTarget(previous.put());
        dc->SetTarget(list.get());
        DxUi::Panel::PaintOverlay(host);
        dc->SetTarget(previous.get());
        if (FAILED(list->Close()))
            return;
        dc->DrawImage(list.get(), D2D1::Point2F(0.0f, 200.0f));
    }
};
inline void BuildOverlayImage(DxUi::Panel& root, std::vector<DxUi::Control*>&)
{
    auto* panel = root.AddChild<OverlayImagePanel>();
    panel->SetBounds(D2D1::RectF(0, 0, 400, 300));
    auto* layer = panel->AddChild<DxUi::PopupLayer>();
    layer->SetBounds(D2D1::RectF(0, -200, 400, 300));
    layer->AddChild<DxUi::Button>(L"Overlay above the view")->SetBounds(D2D1::RectF(20, -150, 200, -118));
}
inline void BuildSelectorOffViewPanel(DxUi::Panel& root, std::vector<DxUi::Control*>& focus)
{
    auto* button = root.AddChild<DxUi::Button>(L"Selector");
    button->SetVariant(DxUi::ButtonVariant::Selector);
    button->SetBounds(D2D1::RectF(-120, 100, -3.5f, 132));
    focus.push_back(button);
}

__declspec(noinline) inline void TestWholeFramesEqualRegionsOff(GraphicsFixture& gpu)
{
    struct Case final
    {
        const char* name;
        void (*build)(DxUi::Panel&, std::vector<DxUi::Control*>&);
        float dpi;
    };
    constexpr std::array<Case, 6u> cases{{{"D1 nested viewports, 96 DPI", &BuildNestedScroll, 96.0f},
                                          {"D1 nested viewports, 168 DPI", &BuildNestedScroll, 168.0f},
                                          {"D1 nested viewports, 150.5 DPI", &BuildNestedScroll, 150.5f},
                                          {"aligned nested viewports", &BuildAlignedNestedScroll, 96.0f},
                                          {"F1 undeclared overlay composer", &BuildOverlayImage, 96.0f},
                                          {"E1/H1 focused Selector outside the view", &BuildSelectorOffViewPanel, 96.0f}}};
    for (const Case& kind : cases)
    {
        uint64_t culled = 0u, skipped = 0u;
        const std::string difference = OnOff(gpu, kind.build, kind.dpi, culled, skipped);
        std::cout << "  " << kind.name << ": " << culled << " culled, " << skipped << " clips skipped, "
                  << (difference.empty() ? std::string("0 differences") : difference) << " against regions and culling off\n";
        Check(difference.empty(), "W4.10: a whole frame with culling equals the same scene with regions and culling off");
        if (kind.build == &BuildAlignedNestedScroll)
            Check(skipped == 2u, "W4.10: viewports that enclose a whole-pixel paint clip (the outer one and the inner one) are still not pushed");
    }
    std::cout << "PASS W4.10 whole frames with culling equal regions off (nested fractional viewports, an undeclared overlay composer, a "
                 "focused Selector outside the view)\n";
}

// The reach check of one control painted alone in the view; returns the failure text or an empty string.
[[nodiscard]] inline std::string ReachOutside(SmallView& probe, const DxUi::Control& control, float dpi)
{
    DxUi::WindowHostBitmapCapture surface;
    Hr(probe.view.DebugReadSurfaceForTest(surface), "W4.10 reach surface");
    D2D1_RECT_F extent{};
    if (! DxUi::PaintExtentAccess::Extent(probe.view.Controls(), control, extent))
        return {};
    std::string where = PaintReach::InkOutsideExtent(surface, extent, dpi);
    if (! where.empty())
    {
        DxUi::PaintOverhang drawn{};
        static_cast<void>(PaintReach::MeasureInkReach(surface, control.GetBounds(), dpi, drawn));
        where += std::format(" (ink reaches left {:.2f} top {:.2f} right {:.2f} bottom {:.2f} DIP)", drawn.left, drawn.top, drawn.right, drawn.bottom);
    }
    return where;
}

// --- E1: every Button variant and appearance, normal, hovered, pressed and focused with focus visible.
__declspec(noinline) inline void TestButtonVariantReach(GraphicsFixture& gpu)
{
    constexpr std::array<std::pair<DxUi::ButtonVariant, const char*>, 8u> variants{{{DxUi::ButtonVariant::Standard, "Standard"},
                                                                                    {DxUi::ButtonVariant::DropDown, "DropDown"},
                                                                                    {DxUi::ButtonVariant::Selector, "Selector"},
                                                                                    {DxUi::ButtonVariant::Split, "Split"},
                                                                                    {DxUi::ButtonVariant::Hyperlink, "Hyperlink"},
                                                                                    {DxUi::ButtonVariant::IconOnly, "IconOnly"},
                                                                                    {DxUi::ButtonVariant::Disclosure, "Disclosure"},
                                                                                    {DxUi::ButtonVariant::Repeat, "Repeat"}}};
    constexpr std::array<std::pair<DxUi::ButtonAppearance, const char*>, 6u> appearances{{{DxUi::ButtonAppearance::Filled, "Filled"},
                                                                                          {DxUi::ButtonAppearance::Subtle, "Subtle"},
                                                                                          {DxUi::ButtonAppearance::Outline, "Outline"},
                                                                                          {DxUi::ButtonAppearance::Tab, "Tab"},
                                                                                          {DxUi::ButtonAppearance::Caption, "Caption"},
                                                                                          {DxUi::ButtonAppearance::CaptionClose, "CaptionClose"}}};
    size_t checked = 0u;
    for (const float dpi : {96.0f, 120.0f, 168.0f})
        for (const auto& [variant, variantName] : variants)
            for (const auto& [appearance, appearanceName] : appearances)
                for (int state = 0; state < 4; ++state)
                {
                    SmallView probe(gpu);
                    probe.width              = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
                    probe.height             = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
                    auto root                = std::make_unique<DxUi::Panel>();
                    auto* button             = root->AddChild<DxUi::Button>(L"Choose");
                    const D2D1_RECT_F bounds = D2D1::RectF(140.3f, 100.6f, 260.3f, 132.6f);
                    button->SetVariant(variant);
                    button->SetAppearance(appearance);
                    button->SetBounds(bounds);
                    probe.view.Controls().SetRoot(std::move(root));
                    static_cast<void>(probe.Frame(dpi));
                    const auto point = D2D1::Point2F(std::round(200.3f * dpi / 96.0f), std::round(116.6f * dpi / 96.0f));
                    if (state == 3)
                    {
                        probe.view.Controls().SetFocusControl(button, false);
                        static_cast<void>(probe.view.DispatchKey(VK_SHIFT, true));
                        static_cast<void>(probe.view.DispatchKey(VK_SHIFT, false));
                    }
                    else if (state != 0)
                    {
                        static_cast<void>(probe.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Move, point.x, point.y}));
                        if (state == 2)
                            static_cast<void>(probe.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Down, point.x, point.y}));
                    }
                    static_cast<void>(probe.view.Controls().ClearTooltip());
                    static_cast<void>(probe.Frame(dpi));
                    const std::string where = ReachOutside(probe, *button, dpi);
                    if (state == 2)
                        static_cast<void>(probe.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Up, point.x, point.y}));
                    if (! where.empty())
                        std::cerr << "  Button " << variantName << ' ' << appearanceName << " state " << state << " at " << dpi << " DPI: " << where << '\n';
                    Check(where.empty(), "W4.10 (E1): every Button variant and appearance draws only within its painted extent");
                    ++checked;
                }
    std::cout << "PASS W4.10 Button reach: " << checked << " cases (8 variants, 6 appearances, normal, hovered, pressed, focus visible; 96, 120 and 168 DPI)\n";
}

// --- E2: a TabControl focused with focus visible, at every selection, with more tabs than fit and with one long title.
__declspec(noinline) inline void TestTabControlFocusReach(GraphicsFixture& gpu)
{
    size_t checked = 0u;
    for (const float dpi : {96.0f, 120.0f, 168.0f})
        for (int layout = 0; layout < 3; ++layout)
        {
            const size_t count = layout == 0 ? 8u : (layout == 1 ? 3u : 1u);
            for (size_t selected = 0u; selected < count; ++selected)
            {
                SmallView probe(gpu);
                probe.width              = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
                probe.height             = static_cast<UINT>(std::lround(320.0f * dpi / 96.0f));
                auto root                = std::make_unique<DxUi::Panel>();
                auto* tabs               = root->AddChild<DxUi::TabControl>();
                const D2D1_RECT_F bounds = layout == 2 ? D2D1::RectF(140.3f, 100.6f, 220.3f, 200.6f) : D2D1::RectF(140.3f, 100.6f, 300.3f, 200.6f);
                for (size_t index = 0u; index < count; ++index)
                    tabs->AddTab<DxUi::Label>(layout == 2 ? std::wstring(L"A very long piece of text that cannot fit the box at all WWWWWWWW")
                                                          : std::format(L"Tab title {}", index),
                                              L"Page");
                tabs->SetBounds(bounds);
                tabs->SetSelectedIndex(selected);
                probe.view.Controls().SetRoot(std::move(root));
                static_cast<void>(probe.Frame(dpi));
                probe.view.Controls().SetFocusControl(tabs, false);
                static_cast<void>(probe.view.DispatchKey(VK_SHIFT, true));
                static_cast<void>(probe.view.DispatchKey(VK_SHIFT, false));
                static_cast<void>(probe.view.Controls().ClearTooltip());
                static_cast<void>(probe.Frame(dpi));
                const std::string where = ReachOutside(probe, *tabs, dpi);
                if (! where.empty())
                    std::cerr << "  TabControl layout " << layout << " tab " << selected << " at " << dpi << " DPI: " << where << '\n';
                Check(where.empty(), "W4.10 (E2): a focused TabControl draws its selected tab's ring only within its painted extent");
                ++checked;
            }
        }
    std::cout << "PASS W4.10 TabControl focus reach: " << checked << " cases (every selection of 8 tabs in 160 DIP and of 3, one long title)\n";
}

// --- Motion: every library control kind with motion on, sampled mid-flight after each transition, and the reach verifier's
// modes of right-to-left flow and high contrast. The frame verifier checks every region frame the samples make.
__declspec(noinline) inline void TestReachMidAnimation(GraphicsFixture& gpu)
{
    const std::vector<PaintRegionTests::ReachCase> cases = PaintRegionTests::ReachCases();
    enum class Mode : uint8_t
    {
        Motion,
        RightToLeft,
        HighContrast,
    };
    size_t checked = 0u, unbounded = 0u;
    for (const auto& [mode, modeName] :
         {std::pair{Mode::Motion, "motion"}, std::pair{Mode::RightToLeft, "right to left, motion"}, std::pair{Mode::HighContrast, "high contrast"}})
        for (const PaintRegionTests::ReachCase& kind : cases)
            for (const float dpi : {96.0f, 144.0f})
            {
                std::vector<std::shared_ptr<void>> models;
                SmallView probe(gpu);
                probe.width              = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
                probe.height             = static_cast<UINT>(std::lround(360.0f * dpi / 96.0f));
                DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
                theme.reducedMotion      = mode == Mode::HighContrast;
                theme.highContrast       = mode == Mode::HighContrast;
                probe.view.Controls().SetTheme(theme);
                auto root = std::make_unique<DxUi::Panel>();
                if (mode == Mode::RightToLeft)
                    root->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
                DxUi::Control* control   = kind.add(*root, models);
                const D2D1_RECT_F bounds = D2D1::RectF(140.3f, 100.6f, 140.3f + kind.size.width, 100.6f + kind.size.height);
                control->SetBounds(bounds);
                probe.view.Controls().SetRoot(std::move(root));
                uint64_t now = 1'000u;
                static_cast<void>(probe.view.AdvanceAnimation(now));
                static_cast<void>(probe.Frame(dpi));
                const auto point =
                    D2D1::Point2F(std::round((bounds.left + bounds.right) * 0.5f * dpi / 96.0f), std::round((bounds.top + bounds.bottom) * 0.5f * dpi / 96.0f));
                const auto pointer = [&](DxUi::PointerAction action)
                { static_cast<void>(probe.view.DispatchPointer(DxUi::PointerEvent{action, point.x, point.y})); };
                // Each transition, then samples at 16, 48, 96, 160 and 400 ms after it: mid-flight and at rest.
                const std::array<void (*)(SmallView&, DxUi::Control&, const std::function<void(DxUi::PointerAction)>&), 6u> transitions{
                    [](SmallView&, DxUi::Control&, const std::function<void(DxUi::PointerAction)>& move) { move(DxUi::PointerAction::Move); },
                    [](SmallView&, DxUi::Control&, const std::function<void(DxUi::PointerAction)>& move) { move(DxUi::PointerAction::Down); },
                    [](SmallView&, DxUi::Control&, const std::function<void(DxUi::PointerAction)>& move) { move(DxUi::PointerAction::Up); },
                    [](SmallView& view, DxUi::Control&, const std::function<void(DxUi::PointerAction)>&)
                { static_cast<void>(view.view.DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Move, 2.0f, 2.0f})); },
                    [](SmallView& view, DxUi::Control& target, const std::function<void(DxUi::PointerAction)>&)
                {
                    view.view.Controls().SetFocusControl(&target, false);
                    static_cast<void>(view.view.DispatchKey(VK_SHIFT, true));
                    static_cast<void>(view.view.DispatchKey(VK_SHIFT, false));
                },
                    [](SmallView& view, DxUi::Control&, const std::function<void(DxUi::PointerAction)>&)
                { view.view.Controls().SetFocusControl(nullptr, false); },
                };
                const std::function<void(DxUi::PointerAction)> move = pointer;
                for (const auto& transition : transitions)
                {
                    transition(probe, *control, move);
                    uint64_t sampled = now;
                    for (const uint64_t after : {16u, 48u, 96u, 160u, 400u})
                    {
                        sampled = now + after;
                        static_cast<void>(probe.view.AdvanceAnimation(sampled));
                        static_cast<void>(probe.view.Controls().ClearTooltip());
                        static_cast<void>(probe.Frame(dpi));
                        D2D1_RECT_F extent{};
                        if (! DxUi::PaintExtentAccess::Extent(probe.view.Controls(), *control, extent))
                        {
                            ++unbounded;
                            continue;
                        }
                        const std::string where = ReachOutside(probe, *control, dpi);
                        if (! where.empty())
                            std::cerr << "  " << kind.name << ' ' << modeName << " at " << dpi << " DPI, " << after << " ms after a transition: " << where
                                      << '\n';
                        Check(where.empty(), "W4.10: a library control draws only within its painted extent mid-animation too");
                        ++checked;
                    }
                    now = sampled;
                }
            }
    std::cout << "PASS W4.10 reach mid-animation, right to left and in high contrast: " << checked << " samples of " << cases.size() << " control kinds ("
              << unbounded << " unbounded samples skipped)\n";
}

// --- The states the first round did not reach, as region frames the frame verifier checks: a FlexPanel that wraps and one
// in right-to-left flow, a FormPanel, an italic and an emoji label, a hyperlink's underline, high contrast and motion.
template <bool HighContrast> void BuildUncoveredStates(EmbeddedParityScene& scene)
{
    DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
    theme.highContrast       = HighContrast;
    theme.reducedMotion      = HighContrast;
    scene.Host().SetTheme(theme);
    auto root  = std::make_unique<DxUi::Panel>();
    auto* flex = root->AddChild<DxUi::FlexPanel>();
    Check(SUCCEEDED(flex->SetWrap(true)) && SUCCEEDED(flex->SetGap(4.0f)), "flex options");
    flex->SetFlowDirection(DxUi::FlowDirection::RightToLeft);
    for (int index = 0; index < 7; ++index)
        flex->AddChild<DxUi::Button>(std::format(L"Wrapped {}", index));
    flex->SetBounds(D2D1::RectF(10, 10, 250, 150));
    auto* form = root->AddChild<DxUi::FormPanel>();
    form->AddChild<DxUi::FormField>(L"name", L"Name");
    form->AddChild<DxUi::FormField>(L"mail", L"Mail");
    form->SetBounds(D2D1::RectF(260, 10, 470, 150));
    auto* emoji = root->AddChild<DxUi::Label>(L"Emoji \U0001F600\U0001F680 text");
    emoji->SetBounds(D2D1::RectF(10, 160, 200, 184));
    auto* link = root->AddChild<DxUi::Button>(L"A hyperlink");
    link->SetVariant(DxUi::ButtonVariant::Hyperlink);
    link->SetBounds(D2D1::RectF(210, 160, 330, 190));
    auto* field = root->AddChild<DxUi::TextField>(L"Field");
    field->SetBounds(D2D1::RectF(10, 200, 200, 232));
    auto* toggle = root->AddChild<DxUi::Toggle>(L"Toggle");
    toggle->SetBounds(D2D1::RectF(210, 200, 360, 228));
    scene.slots[0] = root.get();
    scene.slots[1] = flex;
    scene.slots[2] = emoji;
    scene.slots[3] = link;
    scene.slots[4] = field;
    scene.slots[5] = toggle;
    scene.slots[6] = form;
    scene.SetRoot(std::move(root));
}
inline void StepUncoveredStates(EmbeddedParityScene& scene, Rng& rng, size_t step)
{
    switch (rng.Below(7u))
    {
        case 0u:
            NoteStep("hover a random control");
            scene.Pointer(ParityPointer::Move, CenterOf(*scene.slots[1u + rng.Below(6u)]));
            break;
        case 1u:
            NoteStep("the emoji label's text");
            static_cast<DxUi::Label*>(scene.slots[2])->SetText(step % 2u == 0u ? L"Emoji \U0001F600 text" : L"Emoji \U0001F680\U0001F600\U0001F680 more");
            break;
        case 2u:
            NoteStep("focus the hyperlink, focus visible");
            scene.Host().SetFocusControl(scene.slots[3], false);
            scene.Key(VK_SHIFT);
            break;
        case 3u:
            NoteStep("press the toggle");
            scene.Pointer(ParityPointer::Move, CenterOf(*scene.slots[5]));
            scene.Pointer(ParityPointer::Down, CenterOf(*scene.slots[5]));
            scene.Pointer(ParityPointer::Up, CenterOf(*scene.slots[5]));
            break;
        case 4u:
            NoteStep("type into the field");
            scene.Host().SetFocusControl(scene.slots[4], false);
            scene.Character(L'x');
            break;
        case 5u:
            NoteStep("advance the clock 40 ms (mid-animation)");
            scene.Advance(40u);
            break;
        default:
            NoteStep("move the flex panel by a fractional amount");
            scene.slots[1]->SetBounds(D2D1::RectF(10.5f, 10.25f, step % 2u == 0u ? 230.0f : 250.0f, 150));
            break;
    }
}
inline constexpr std::array<uint64_t, 2u> kUncoveredSeeds{0x0410'3001u, 0x0410'3002u};

__declspec(noinline) inline void TestUncoveredStates(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    using Script    = IncrementalParity::ParityScript<EmbeddedParityScene>;
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(Script{"uncovered-states", kUncoveredSeeds, 24u, &BuildUncoveredStates<false>, &StepUncoveredStates}, make, "embedded", kReplay);
    RunParityScript(
        Script{"uncovered-states-high-contrast", kUncoveredSeeds, 24u, &BuildUncoveredStates<true>, &StepUncoveredStates}, make, "embedded", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  uncovered states: " << work.frame.paintRegionRects << " region rectangles, " << work.frame.paintCulled << " culled, "
              << work.frame.inkEscapes << " ink escapes\n";
    Check(work.frame.paintRegionRects > 0u, "W4.10: the uncovered-states scripts compare region frames");
    std::cout << "PASS W4.10 right-to-left wrapped flex, form, emoji, hyperlink underline, text field, high contrast and motion: 0 differences\n";
}

// --- X1: a PageHost's pages follow the culling rules of a panel's children (an undeclared page culls nothing below it, a
// declared page's child whose reach meets the clip is painted, a transition in flight stays right); the native suite runs
// the same script (TestNativeIncrementalParityPageHostCulling).
__declspec(noinline) inline void TestPageHostCulling(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::PageHostCullingScript<EmbeddedParityScene>(), make, "embedded", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  page-host culling: " << work.frame.paintRegionRects << " region rectangles, " << work.frame.paintCulled << " culled\n";
    Check(work.frame.paintCulled > 0u, "W4.10: the page-host script compares frames that culled a child");
    std::cout << "PASS W4.10 PageHost pages follow the culling rules (undeclared page, a reach into the view, a transition in flight)\n";
}

// W10.1 round G2: the two scenes of a parity script start at one instant of animation time, however far apart in wall time
// they are made. An attachment continues the host's timeline from the clock it read before, which for a new host is the
// process's clock (EmbeddedHost::Attach): the incremental and the fresh scene, made one after the other, began that far
// apart, and a spinner cell's first frame ("grid-hover", step 0) differed whenever a 120 ms frame edge fell between them.
__declspec(noinline) inline void TestParityScenesShareTheirClock(GraphicsFixture& gpu)
{
    const auto first        = std::make_unique<EmbeddedParityScene>(gpu.device.get());
    const uint64_t madeAtMs = GetTickCount64();
    while (GetTickCount64() < madeAtMs + 130u) // past a spinner frame (120 ms): waits on the time it means, bounded by the watchdog
        Sleep(10u);
    const auto second         = std::make_unique<EmbeddedParityScene>(gpu.device.get());
    const uint64_t firstTick  = first->Host().GetAnimationTickMs();
    const uint64_t secondTick = second->Host().GetAnimationTickMs();
    Check(firstTick == secondTick,
          std::format("two parity scenes made {} ms apart start at animation times {} and {}", GetTickCount64() - madeAtMs, firstTick, secondTick).c_str());
    std::cout << "PASS W10.1 the two scenes of a parity script start at one animation time (" << firstTick << " ms)\n";
}

// --- W10.1 slice E: a change of a Grid's hovered row alone repaints the rows concerned (Support.Tests.PaintRegions.h,
// "grid-hover"), in the standard look and the folder view, at 96, 120 and 144 DPI (scrolled between device pixels at the
// last two); the native suite runs the same scripts on whole frames (TestNativeIncrementalParityGridHover).
__declspec(noinline) inline void TestGridHoverScripts(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParityScene>(gpu.device.get()); };
    const DxUi::Detail::WorkCounterScope scope;
    RunParityScript(PaintRegionScript::GridHoverScript<96u, false, EmbeddedParityScene>(), make, "embedded 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<120u, false, EmbeddedParityScene>(), make, "embedded 120 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<144u, false, EmbeddedParityScene>(), make, "embedded 144 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<96u, true, EmbeddedParityScene>(), make, "embedded 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridHoverScript<144u, true, EmbeddedParityScene>(), make, "embedded 144 DPI", kReplay);
    // W10.1 review L7: multiline cells whose ink overflows their rows, beside the hovered ones.
    RunParityScript(PaintRegionScript::GridMultilineInkScript<96u, EmbeddedParityScene>(), make, "embedded 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridMultilineInkScript<120u, EmbeddedParityScene>(), make, "embedded 120 DPI", kReplay);
    RunParityScript(PaintRegionScript::GridMultilineInkScript<144u, EmbeddedParityScene>(), make, "embedded 144 DPI", kReplay);
    // W10.1 review M2: the Grid a ScrollPanel's viewport cuts, the Grid past the view's edge and the translated Grid.
    using PaintRegionScript::HoverGridPlace;
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<96u, HoverGridPlace::ScrollPanel, EmbeddedParityScene>(), make, "embedded 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<144u, HoverGridPlace::ScrollPanel, EmbeddedParityScene>(), make, "embedded 144 DPI", kReplay);
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<96u, HoverGridPlace::ViewEdge, EmbeddedParityScene>(), make, "embedded 96 DPI", kReplay);
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<120u, HoverGridPlace::ViewEdge, EmbeddedParityScene>(), make, "embedded 120 DPI", kReplay);
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<120u, HoverGridPlace::Translated, EmbeddedParityScene>(), make, "embedded 120 DPI", kReplay);
    RunParityScript(PaintRegionScript::PlacedGridHoverScript<144u, HoverGridPlace::Translated, EmbeddedParityScene>(), make, "embedded 144 DPI", kReplay);
    const DxUi::Detail::WorkCounters work = scope.Delta();
    std::cout << "  grid hover: " << work.frame.paintRegionRects << " region rectangles, " << work.frame.paintRegionFull << " whole frames\n";
    Check(work.frame.paintRegionRects > 0u, "W10.1: the grid-hover scripts compare region frames");
    std::cout << "PASS W10.1 Grid hover scripts: rows, selection, focus ring, checkbox cell, group header, spinner, leave; cut by a "
                 "ScrollPanel viewport, past the view's edge, translated; 0 differences\n";
}

// W5.4: a Grid model of 200 rows in four columns (text, checkbox, a translucent swatch, text with a badge), counting the cells it
// is asked for (per row too) and the stable ids it is asked for. A row's id is 1,000 plus its place in the data; rows inserted
// above the first (ids 10,000 and above) or the order reversed (a sort) move the rows under their ids. The row `pendingRow`
// reports Pending (IGridRowAvailability), every other row Ready. Cells are assigned in place, with short texts: a frame that
// reads rows allocates nothing of the model's own in a Release build.
class FadeCountingGridModel final : public DxUi::IGridModel, public DxUi::IGridRowAvailability
{
public:
    static constexpr size_t kRows    = 200u;
    static constexpr size_t kColumns = 4u;
    mutable size_t cellCalls         = 0u;
    mutable size_t idCalls           = 0u;
    mutable std::array<size_t, kRows + 8u> cellCallsByRow{};
    size_t rows          = kRows; // the rows of the data, inserted rows aside
    size_t insertedAbove = 0u;
    bool reversed        = false;
    std::optional<size_t> pendingRow;

    void ResetCounts() noexcept
    {
        cellCalls = 0u;
        idCalls   = 0u;
        cellCallsByRow.fill(0u);
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return rows + insertedAbove;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return kColumns;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id       = std::format(L"c{}", column);
        desc.title    = std::format(L"Column {}", column);
        desc.widthDip = 220.0f;
        return desc;
    }
    [[nodiscard]] uint64_t IdOf(size_t row) const noexcept
    {
        if (row < insertedAbove)
            return 10'000u + row;
        const size_t place = row - insertedAbove;
        return 1'000u + (reversed ? rows - 1u - place : place);
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        ++idCalls;
        return IdOf(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        if (id >= 10'000u && id < 10'000u + insertedAbove)
            return static_cast<size_t>(id - 10'000u);
        if (id < 1'000u || id >= 1'000u + rows)
            return std::nullopt;
        const size_t place = static_cast<size_t>(id - 1'000u);
        return insertedAbove + (reversed ? rows - 1u - place : place);
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        ++cellCalls;
        ++cellCallsByRow[(std::min)(row, cellCallsByRow.size() - 1u)];
        std::array<wchar_t, 8> text{};
        static_cast<void>(swprintf_s(text.data(), text.size(), L"R%zu", static_cast<size_t>(IdOf(row) % 10'000u)));
        cell.text.assign(text.data());
        switch (column)
        {
            case 1u:
                cell.kind    = DxUi::GridCellKind::Checkbox;
                cell.checked = (row % 2u) == 0u;
                break;
            case 2u:
                cell.kind           = DxUi::GridCellKind::ColorSwatch;
                cell.hasSwatchValue = true;
                cell.swatchArgb     = 0x80'2E'7D'32u; // half transparent: the swatch's fill blends with the row's
                break;
            case 3u: cell.badgeText.assign(L"B"); break;
            default: break;
        }
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstRow, size_t maxCount) const noexcept override
    {
        if (pendingRow && firstRow == *pendingRow)
            return {DxUi::ModelRowState::Pending, 1u};
        if (pendingRow && firstRow < *pendingRow)
            return {DxUi::ModelRowState::Ready, (std::min)(maxCount, *pendingRow - firstRow)};
        return {DxUi::ModelRowState::Ready, maxCount};
    }
    void RequestRows(size_t /*firstRow*/, size_t /*count*/, uint64_t /*generation*/) noexcept override
    {
    }
};

// W5.4: a Grid filling a 1280x720 view (rows of 20 DIP, the least a row may be), regions on, motion on (the parity theme turns it
// off) on the view's stopped clock, at 96 DPI.
struct GridHoverFadeView final
{
    FadeCountingGridModel model; // outlives the view
    PaintRegionTests::SmallView probe;
    DxUi::Grid* grid = nullptr;
    uint64_t clockMs = 1'000u;
    GridHoverFadeView(GraphicsFixture& gpu, bool dark, DxUi::GridVisualMode mode, bool reducedMotion = false, size_t rows = FadeCountingGridModel::kRows)
        : probe(gpu)
    {
        model.rows               = rows;
        probe.width              = 1280u;
        probe.height             = 720u;
        DxUi::ThemePalette theme = IncrementalParity::ParityTheme(dark);
        theme.reducedMotion      = reducedMotion;
        theme.scrollEdgeFadeDip  = 0.0f; // no clip-dependent fade grows a region
        probe.view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        grid      = root->AddChild<DxUi::Grid>();
        grid->SetVisualMode(mode);
        grid->SetRowHeightDip(20.0f);
        grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 1280.0f, 720.0f));
        grid->SetModel(&model);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, 1280.0f, 720.0f));
        probe.view.Controls().SetRoot(std::move(root));
        static_cast<void>(probe.Frame());
    }
    GridHoverFadeView(const GridHoverFadeView&)            = delete;
    GridHoverFadeView& operator=(const GridHoverFadeView&) = delete;
    GridHoverFadeView(GridHoverFadeView&&)                 = delete;
    GridHoverFadeView& operator=(GridHoverFadeView&&)      = delete;
    ~GridHoverFadeView()                                   = default;
    void Pointer(DxUi::PointerAction action, D2D1_POINT_2F dip, UINT modifiers = 0u)
    {
        DxUi::PointerEvent event{};
        event.xPixels   = std::round(dip.x);
        event.yPixels   = std::round(dip.y);
        event.action    = action;
        event.modifiers = modifiers;
        static_cast<void>(probe.view.DispatchPointer(event));
    }
    // A click on a row's first cell (W5.4: a selection change), with the modifiers held.
    void Click(size_t row, UINT modifiers = 0u)
    {
        const D2D1_POINT_2F at = RowPoint(row);
        Pointer(DxUi::PointerAction::Down, at, modifiers);
        Pointer(DxUi::PointerAction::Up, at, modifiers);
    }
    // A row's rectangle in device pixels snapped outward, and its pixel count (0 out of view).
    [[nodiscard]] uint64_t RowPixels(size_t row) const
    {
        const std::optional<D2D1_RECT_F> rect = grid->GetVisibleRowRect(row);
        if (! rect || rect->bottom <= rect->top)
            return 0u;
        const auto span = [](float low, float high) { return static_cast<uint64_t>(std::ceil(high) - std::floor(low)); };
        return span(rect->left, rect->right) * span(rect->top, rect->bottom);
    }
    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t row) const
    {
        const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, 0u);
        Check(cell.has_value(), "the row to hover is in view");
        return D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f);
    }
    [[nodiscard]] std::vector<uint8_t> ReadSurface()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(probe.view.DebugReadSurfaceForTest(surface), "the Grid view's surface read");
        return std::move(surface.bgraPixels);
    }
    // The picture of the same state painted whole from nothing (no region, no retained state); the next frame is incremental.
    [[nodiscard]] std::vector<uint8_t> FreshSurface()
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        probe.view.DebugDropRetainedStateForTest();
        static_cast<void>(probe.Frame());
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
        return ReadSurface();
    }
    [[nodiscard]] bool Animating() const noexcept
    {
        return probe.view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None;
    }
    // One frame 16 ms later on the application's clock: the view's tick, then its preparation (the frame's work).
    DxUi::Detail::WorkCounters FadeFrame()
    {
        clockMs += 16u;
        static_cast<void>(probe.view.AdvanceAnimation(clockMs));
        return probe.Frame();
    }
    // Frames until nothing moves (at most 2 s): the hover fills land at rest.
    void Settle()
    {
        for (size_t frame = 0u; frame < 125u && Animating(); ++frame)
            static_cast<void>(FadeFrame());
        Check(! Animating(), "the Grid's hover fills land");
    }
    // Frames until no hover fill moves (at most 2 s), for a view whose pending rows keep their placeholders pulsing.
    void LandFades()
    {
        for (size_t frame = 0u; frame < 125u && grid->DebugGetFadingHoverRowCount() != 0u; ++frame)
            static_cast<void>(FadeFrame());
        Check(grid->DebugGetFadingHoverRowCount() == 0u, "the Grid's hover fills land beside a pending row");
    }
};

// W5.4: a change of the Grid's hovered row fades the fill of the row left out and of the row entered in (spring.micro), in the
// standard look and the folder view, in the light and the dark theme. The move itself asks the model for no cell more than the
// hovered cell (the tooltip's query, as before the fade); its frame repaints the two rows alone (W10.1), and so does each frame
// of the fade until it lands, each asking only for the cells of the rows it repaints and equal to a whole fresh paint of the
// same instant; nothing asks a frame after the landing. A pending row shows its hover at once and is never read. The figures
// over the 250 ms after one change between two rows are printed with the same change under reduced motion (the hover snaps, as
// it did before the fade) beside them.
__declspec(noinline) inline void TestGridHoverFadeRepaintsItsRows(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify      = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kMoveQueries = 1u; // the hovered cell, once per move (Grid::OnMouseMove's tooltip query)
    std::vector<std::string> failures;
    for (const DxUi::GridVisualMode mode : {DxUi::GridVisualMode::Standard, DxUi::GridVisualMode::FolderView})
        for (const bool dark : {false, true})
        {
            GridHoverFadeView view(gpu, dark, mode);
            const size_t columns   = view.grid->GetVisibleColumnCount();
            const std::string name = std::format("{}, {}", mode == DxUi::GridVisualMode::Standard ? "standard" : "folder view", dark ? "dark" : "light");
            // A bound of 0 on the first frame: the host's own hover change (the pointer enters or leaves the Grid) repaints the whole
            // Grid; only the picture is checked. `rows`: the rows whose fill fades, which bound each later frame's pixels and cells.
            const auto step = [&](std::string_view what, uint64_t boundPixels, std::initializer_list<size_t> rows, auto&& change)
            {
                uint64_t fadePixels = 0u;
                for (const size_t row : rows)
                    fadePixels += view.RowPixels(row);
                view.model.ResetCounts();
                change();
                const size_t moveCells = view.model.cellCalls;
                if (moveCells > kMoveQueries)
                    failures.push_back(std::format("{}, {}: the move asks for {} cells, bound {}", name, what, moveCells, kMoveQueries));
                view.model.ResetCounts();
                const DxUi::Detail::WorkCounters work = view.probe.Frame();
                const size_t firstCells               = view.model.cellCalls;
                if (boundPixels != 0u && (work.frame.paintRegionFull != 0u || work.frame.pixelsPainted > boundPixels))
                    failures.push_back(std::format("{}, {}: {} pixels repainted, {} whole frames, bound {}",
                                                   name,
                                                   what,
                                                   work.frame.pixelsPainted,
                                                   work.frame.paintRegionFull,
                                                   boundPixels));
                if (view.ReadSurface() != view.FreshSurface())
                    failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", name, what));
                size_t fadeFrames = 0u, fadeCells = 0u, mostCells = 0u;
                uint64_t fadePixelSum = 0u;
                while (view.Animating() && fadeFrames < 60u)
                {
                    view.model.ResetCounts();
                    const DxUi::Detail::WorkCounters fade = view.FadeFrame();
                    ++fadeFrames;
                    fadePixelSum += fade.frame.pixelsPainted;
                    fadeCells += view.model.cellCalls;
                    mostCells = (std::max)(mostCells, view.model.cellCalls);
                    if (fade.frame.paintRegionFull != 0u || fade.frame.pixelsPainted > fadePixels)
                        failures.push_back(std::format("{}, {}, fade frame {}: {} pixels repainted, {} whole frames, bound {}",
                                                       name,
                                                       what,
                                                       fadeFrames,
                                                       fade.frame.pixelsPainted,
                                                       fade.frame.paintRegionFull,
                                                       fadePixels));
                    if (view.model.cellCalls > rows.size() * columns)
                        failures.push_back(std::format(
                            "{}, {}, fade frame {}: {} cells asked, bound {}", name, what, fadeFrames, view.model.cellCalls, rows.size() * columns));
                    if (view.ReadSurface() != view.FreshSurface())
                        failures.push_back(std::format("{}, {}, fade frame {}: the frame differs from a whole fresh paint", name, what, fadeFrames));
                }
                std::cout << "    " << name << ", " << what << ": the move asked " << moveCells << " cells, its frame " << work.frame.pixelsPainted
                          << " pixels and " << firstCells << " cells; then " << fadeFrames << " fade frames, " << fadePixelSum << " pixels, " << fadeCells
                          << " cells (at most " << mostCells << " in one, bound " << rows.size() * columns << ")\n";
                if (fadeFrames == 0u)
                    failures.push_back(std::format("{}, {}: the hover fill does not fade", name, what));
                if (view.Animating() || view.grid->DebugGetFadingHoverRowCount() != 0u)
                    failures.push_back(std::format("{}, {}: the Grid still moves after its fade", name, what));
            };
            step("the pointer enters the Grid onto row 10", 0u, {10u}, [&] { view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u)); });
            step("row 10 to row 11", view.RowPixels(10u) + view.RowPixels(11u), {10u, 11u}, [&] {
                view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u));
            });
            step("row 11 to row 30", view.RowPixels(11u) + view.RowPixels(30u), {11u, 30u}, [&] {
                view.Pointer(DxUi::PointerAction::Move, view.RowPoint(30u));
            });
            step("the pointer leaves the Grid from row 30", 0u, {30u}, [&] { view.Pointer(DxUi::PointerAction::Leave, D2D1::Point2F(-1.0f, -1.0f)); });

            // A pending row: entered, it shows its hover at once; left, its hover goes at once. It is never read, and the Ready row
            // beside it fades as any row.
            view.model.pendingRow = 13u;
            view.grid->NotifyRowStatesChanged(13u, 1u, view.grid->GetRowRequestGeneration());
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(12u));
            view.LandFades();
            view.model.ResetCounts();
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(13u));
            if (view.grid->DebugGetHoverFillProgress(view.model.IdOf(13u)).has_value() || ! view.grid->DebugGetHoverFillProgress(view.model.IdOf(12u)))
                failures.push_back(std::format("{}: the pending row's hover shows at once and the Ready row left fades", name));
            static_cast<void>(view.probe.Frame());
            view.LandFades();
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(14u));
            if (view.grid->DebugGetHoverFillProgress(view.model.IdOf(13u)).has_value())
                failures.push_back(std::format("{}: the pending row's hover goes at once", name));
            static_cast<void>(view.probe.Frame());
            view.LandFades();
            std::cout << "    " << name << ", a pending row entered and left: " << view.model.cellCallsByRow[13u] << " of its cells asked, "
                      << view.model.idCalls << " ids asked\n";
            if (view.model.cellCallsByRow[13u] != 0u)
                failures.push_back(std::format("{}: the pending row is read {} times", name, view.model.cellCallsByRow[13u]));
            view.model.pendingRow.reset();
            view.grid->NotifyRowStatesChanged(13u, 1u, view.grid->GetRowRequestGeneration());
            view.Pointer(DxUi::PointerAction::Leave, D2D1::Point2F(-1.0f, -1.0f));
            view.Settle();
        }

    // Before the fade (the same change under reduced motion, where the hover snaps as it did): one frame.
    {
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard, true);
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        static_cast<void>(view.probe.Frame());
        view.model.ResetCounts();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u));
        const size_t moveCells                = view.model.cellCalls;
        const DxUi::Detail::WorkCounters work = view.probe.Frame();
        std::cout << "  Grid hover, row 10 to row 11, reduced motion (no fade): the move asked " << moveCells << " cells; 1 frame, " << work.frame.pixelsPainted
                  << " pixels, " << view.model.cellCalls - moveCells << " cells; then request kind "
                  << static_cast<int>(view.probe.view.GetAnimationRequest().kind) << " due " << view.probe.view.GetAnimationRequest().dueTickMs;
        size_t later = 0u, laterCells = 0u;
        uint64_t laterPixels = 0u;
        view.model.ResetCounts();
        while (view.Animating() && later < 125u)
        {
            laterPixels += view.FadeFrame().frame.pixelsPainted;
            ++later;
        }
        laterCells = view.model.cellCalls;
        std::cout << "; " << later << " later frames, " << laterPixels << " pixels, " << laterCells << " cells\n";
        Check(moveCells <= kMoveQueries && view.grid->DebugGetFadingHoverRowCount() == 0u && laterCells == 0u && ! view.Animating(),
              "W5.4: under reduced motion a hover change snaps and its later frames read no cell");
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: each frame of a Grid hover fade repaints its rows alone, asks only their cells and equals a fresh paint");
    std::cout << "PASS W5.4 a Grid hover change fades its two rows, each frame repainting and reading those rows alone, equal to a fresh paint "
                 "(standard, folder view; light, dark), a pending row snapping unread\n";
}

// W5.4: the pointer crosses six rows in six frames (one row per frame at 60 Hz). No more rows fade at once than the Grid's
// hover slots (four), every frame equals a fresh paint of its instant, and the crossing ends with every row at its resting look
// and no tick. The frames and the moves allocate nothing once warm in a Release build (a Debug or sanitizer build's Grid paint
// constructs containers whose checked-iterator proxies allocate: the convention of Embedded.Tests.PerformanceGridDataPaths.h).
__declspec(noinline) inline void TestGridHoverFadeCrossesRowsInSlots(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kSlots  = 4u;
    GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
    size_t firstMoveAllocations = 0u;
    const auto cross            = [&](size_t from, bool count, size_t& most, size_t& moveAllocations, size_t& frameAllocations)
    {
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(from));
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (size_t row = from + 1u; row <= from + 6u; ++row)
        {
            allocations      = 0u;
            countAllocations = count;
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(row));
            countAllocations = false;
            (row == from + 1u ? firstMoveAllocations : moveAllocations) += allocations;
            allocations      = 0u;
            countAllocations = count;
            static_cast<void>(view.FadeFrame());
            countAllocations = false;
            frameAllocations += allocations;
            most = (std::max)(most, view.grid->DebugGetFadingHoverRowCount());
            Check(view.ReadSurface() == view.FreshSurface(), "W5.4: a frame of the crossing equals a fresh paint of its instant");
        }
    };
    // Warm: one crossing and its landing (the motion block, the transition brushes, the cells' layouts).
    size_t most = 0u, moveAllocations = 0u, frameAllocations = 0u;
    cross(10u, false, most, moveAllocations, frameAllocations);
    view.Settle();
    most                 = 0u;
    firstMoveAllocations = 0u;
    cross(10u, true, most, moveAllocations, frameAllocations);
    std::cout << "  Grid hover crossing six rows in six frames: at most " << most << " rows fading at once (" << kSlots << " slots), " << firstMoveAllocations
              << " C++ allocations in the first move, " << moveAllocations << " in the five others, " << frameAllocations << " in the frames\n";
    Check(most >= 2u, "W5.4: the crossing leaves rows fading");
    Check(most <= kSlots, "W5.4: no more rows fade at once than the Grid's hover slots");
#if _ITERATOR_DEBUG_LEVEL == 0 && ! defined(__SANITIZE_ADDRESS__)
    // The crossing starts from rest, whose motion block went at the landing: its first move allocates the block once.
    Check(frameAllocations == 0u, "W5.4: the crossing's frames allocate nothing once warm");
    Check(firstMoveAllocations <= 1u && moveAllocations == 0u, "W5.4: the crossing's moves allocate only the motion block, once, when warm");
#endif
    view.Settle();
    Check(view.grid->DebugGetFadingHoverRowCount() == 0u, "W5.4: once the crossing has landed no row fades");
    Check(view.ReadSurface() == view.FreshSurface(), "W5.4: every row shows its resting look");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t frame = 0u; frame < 10u; ++frame)
        static_cast<void>(view.FadeFrame());
    Check(DxUi::Detail::Work().frame.tickCalls == ticks, "W5.4: nothing ticks once the crossing has landed");
    std::cout << "PASS W5.4 a pointer crossing six Grid rows in six frames fades at most four rows at once and lands with no tick\n";
}

// W5.4: what a selection, a scroll, a model change and a sort do to a Grid hover fill in flight, in the light and the dark theme.
// The fill under a selected row is not drawn (the selection is) and keeps moving on the host's clock; the row unselected again
// shows the fill the fade has reached then. A scroll moves the fading rows with their stable ids and their fades go on, each
// frame repainting those rows at their new places. A model change (rows inserted above) lands the fill fading in (the hovered
// row is kept by its index, which may now show another row) and the fill fading out goes on with its id at its new row. A sort
// that takes the row fading out out of view leaves its fill to land unseen, with no frame. Every frame equals a fresh paint.
__declspec(noinline) inline void TestGridHoverFadeUnderSelectionScrollAndModelChange(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    for (const bool dark : {false, true})
    {
        GridHoverFadeView view(gpu, dark, DxUi::GridVisualMode::Standard);
        const char* const themeName = dark ? "dark" : "light";
        const auto parity           = [&](std::string_view what)
        {
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", themeName, what));
        };
        const auto moving = [&](uint64_t rowId)
        {
            const std::optional<float> fill = view.grid->DebugGetHoverFillProgress(rowId);
            return fill.has_value() && *fill > 0.0f && *fill < 1.0f;
        };
        const auto frames = [&](std::string_view what, size_t count, uint64_t boundPixels)
        {
            for (size_t frame = 0u; frame < count; ++frame)
            {
                const DxUi::Detail::WorkCounters work = view.FadeFrame();
                if (boundPixels != 0u && (work.frame.paintRegionFull != 0u || work.frame.pixelsPainted > boundPixels))
                    failures.push_back(std::format("{}, {}, frame {}: {} pixels repainted, {} whole frames, bound {}",
                                                   themeName,
                                                   what,
                                                   frame,
                                                   work.frame.pixelsPainted,
                                                   work.frame.paintRegionFull,
                                                   boundPixels));
                parity(what);
            }
        };
        const auto settled = [&](std::string_view what)
        {
            view.Settle();
            parity(what);
            if (view.grid->DebugGetFadingHoverRowCount() != 0u || view.Animating())
                failures.push_back(std::format("{}, {}: a fill still moves after the landing", themeName, what));
        };
        const auto select = [&](std::optional<uint64_t> rowId)
        {
            if (rowId)
            {
                const std::array<uint64_t, 1u> ids{*rowId};
                view.grid->SetSelectedRowIds(ids);
            }
            else
                view.grid->SetSelectedRowIds({});
        };

        // Selection: row 11 (id 1011) fades in, is selected mid-fade, then unselected mid-fade.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u));
        frames("row 10 to row 11", 3u, 0u);
        if (! moving(1011u))
            failures.push_back(std::format("{}: the hover fill of row 11 is in flight before the selection", themeName));
        select(1011u);
        frames("row 11 selected mid-fade", 2u, 0u);
        select(1030u);
        static_cast<void>(view.probe.Frame());
        parity("row 11 unselected mid-fade");
        if (! moving(1011u))
            failures.push_back(std::format("{}: row 11 unselected mid-fade shows its fill in flight", themeName));
        settled("the selection's fade landed");
        select(std::nullopt);
        static_cast<void>(view.probe.Frame());

        // A row that stays selected under its fade: the fill lands unseen, and nothing moves after it.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(12u));
        select(1012u);
        static_cast<void>(view.probe.Frame());
        settled("a selected row's fade landed unseen");
        select(std::nullopt);
        static_cast<void>(view.probe.Frame());

        // Scroll: row 12 to row 13, then the view scrolls two rows mid-fade; the fades go on with ids 1012 and 1013.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(13u));
        frames("row 12 to row 13", 2u, view.RowPixels(12u) + view.RowPixels(13u));
        view.grid->DebugSetVerticalScrollOffset(40.0);
        static_cast<void>(view.probe.Frame());
        parity("scrolled two rows mid-fade");
        if (! moving(1012u) || ! moving(1013u))
            failures.push_back(std::format("{}: a scroll keeps the fades of rows 12 and 13 in flight", themeName));
        frames("the fades after the scroll", 3u, view.RowPixels(12u) + view.RowPixels(13u));
        settled("the scroll's fades landed");
        view.grid->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());

        // Model change: row 13 to row 14 (id 1013 fades out, 1014 in), then two rows inserted above every row mid-fade: id 1013
        // goes on fading out at row 15, the hovered row 14 now shows id 1012 at rest.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(13u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(14u));
        frames("row 13 to row 14", 2u, view.RowPixels(13u) + view.RowPixels(14u));
        view.model.insertedAbove = 2u;
        view.grid->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
        parity("two rows inserted above mid-fade");
        if (! moving(1013u) || view.grid->DebugGetHoverFillProgress(1014u).has_value())
            failures.push_back(std::format("{}: a model change lands the fill fading in and keeps the fill fading out", themeName));
        frames("the fade after the model change", 3u, view.RowPixels(15u));
        settled("the model change's fade landed");
        view.model.insertedAbove = 0u;
        view.grid->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());

        // Sort: row 20 to row 21 (id 1020 fades out, 1021 in), then the order reversed mid-fade: id 1020 goes to row 179, out of
        // view, and lands there unseen; the hovered row 21 now shows id 1178 at rest.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(20u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(21u));
        frames("row 20 to row 21", 2u, view.RowPixels(20u) + view.RowPixels(21u));
        view.model.reversed = true;
        view.grid->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
        parity("the order reversed mid-fade");
        if (view.grid->DebugGetHoverFillProgress(1021u).has_value() || ! view.grid->DebugGetHoverFillProgress(1020u).has_value())
            failures.push_back(std::format("{}: a sort lands the fill fading in and keeps the fill fading out with its id", themeName));
        settled("the sort's fade landed unseen");
        view.model.reversed = false;
        view.grid->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a selection, a scroll, a model change and a sort under a Grid hover fade draw what a fresh paint draws");
    std::cout << "PASS W5.4 a Grid hover fade under a selection, a scroll, a model change and a sort (light, dark)\n";
}

// W5.4: the C++ allocations of one Grid selection change, and those of them the selection fade makes: each block's call stack is
// read when it is allocated (into storage made before, so the hook allocates nothing) and named after the change; a stack through
// Grid::CaptureSelectionLooks or Grid::MoveSelectionLooks is the fade's (the motion block aside). The selection's own work (the
// range it builds, the accessibility refresh) is counted beside it, not as the fade's.
struct GridSelectionChangeStacks
{
    static constexpr size_t kStacks = 256u, kFrames = 24u;
    std::array<std::array<void*, kFrames>, kStacks> frames{};
    std::array<USHORT, kStacks> depth{};
    size_t seen = 0u;
};
inline thread_local GridSelectionChangeStacks* g_gridSelectionChangeStacks = nullptr;
inline void CaptureGridSelectionChangeStack(size_t /*bytes*/)
{
    GridSelectionChangeStacks* const stacks = g_gridSelectionChangeStacks;
    if (! stacks)
        return;
    if (stacks->seen < GridSelectionChangeStacks::kStacks)
        stacks->depth[stacks->seen] =
            CaptureStackBackTrace(2u, static_cast<DWORD>(GridSelectionChangeStacks::kFrames), stacks->frames[stacks->seen].data(), nullptr);
    ++stacks->seen;
}
struct GridSelectionChangeAllocations
{
    size_t count  = 0u; // every C++ allocation of the change
    size_t bytes  = 0u;
    size_t fade   = 0u; // those whose stack goes through the selection fade's capture or comparison, the motion block aside
    size_t unread = 0u; // allocations past the stacks kept (not named)
};
template <typename Change> [[nodiscard]] GridSelectionChangeAllocations MeasureGridSelectionChange(Change&& change)
{
    const auto stacks = std::make_unique<GridSelectionChangeStacks>();
    GridSelectionChangeAllocations made;
    const auto wasObserver      = std::exchange(liveBlockObserver, &CaptureGridSelectionChangeStack);
    const bool wasLive          = std::exchange(countLiveBytes, true);
    g_gridSelectionChangeStacks = stacks.get();
    const size_t countBefore    = allocations;
    const size_t bytesBefore    = allocationBytes;
    const bool wasCounting      = std::exchange(countAllocations, true);
    change();
    countAllocations              = wasCounting;
    made.count                    = allocations - countBefore;
    made.bytes                    = allocationBytes - bytesBefore;
    g_gridSelectionChangeStacks   = nullptr;
    countLiveBytes                = wasLive;
    liveBlockObserver             = wasObserver;
    static const bool initialized = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    static_cast<void>(initialized);
    made.unread = stacks->seen > GridSelectionChangeStacks::kStacks ? stacks->seen - GridSelectionChangeStacks::kStacks : 0u;
    for (size_t stack = 0u; stack < (std::min)(stacks->seen, GridSelectionChangeStacks::kStacks); ++stack)
    {
        bool fade = false, block = false;
        for (USHORT index = 0u; index < stacks->depth[stack] && ! fade; ++index)
        {
            alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 256u> buffer{};
            auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen   = 255u;
            DWORD64 displacement = 0u;
            if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stacks->frames[stack][index]), &displacement, symbol))
            {
                const std::string_view name(symbol->Name);
                block = block || name.find("EnsureMotion") != std::string_view::npos;
                fade  = name.find("Grid::CaptureSelectionLooks") != std::string_view::npos || name.find("Grid::MoveSelectionLooks") != std::string_view::npos;
            }
        }
        made.fade += fade && ! block ? 1u : 0u;
    }
    return made;
}

// W5.4: a selection change moves the look of each row whose selection changed (spring.micro), every colour the selection changes
// with it (fill, text, focus ring, checkbox, swatch, badge), in the standard look and the folder view, in the light and the dark
// theme, with multiple and with single selection. Its first frame repaints the whole Grid, as a selection change did before; every
// later frame of the fade repaints no more pixels than the rows whose look moves (the pointer rests on the row clicked),
// asks the model for no more cells than theirs, and equals a fresh whole paint of the same instant; nothing asks a frame after the
// landing. The click itself asks the model for no more cells than the same click asked before the fade (under reduced motion,
// where the selection snaps as it did), and for no more ids than then plus one per row around the view (the capture, which reads
// each Ready row's id once). A pending row clicked shows its selection at once and is never read for the fade.
// In High Contrast every change lands at once.
__declspec(noinline) inline void TestGridSelectionFadeRepaintsItsRows(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    // The click from row 10 to row 11 as it was before the fade: the selection snaps under reduced motion.
    std::array<size_t, 2u> snapCells{}, snapIds{};
    for (const bool single : {false, true})
    {
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard, true);
        if (single)
            view.grid->SetSelectionMode(DxUi::GridSelectionMode::Single);
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        view.Click(10u);
        static_cast<void>(view.probe.Frame());
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u)); // the click then moves no hover
        static_cast<void>(view.probe.Frame());
        view.model.ResetCounts();
        view.Click(11u);
        snapCells[single ? 1u : 0u] = view.model.cellCalls;
        snapIds[single ? 1u : 0u]   = view.model.idCalls;
        view.model.ResetCounts();
        static_cast<void>(view.probe.Frame());
        size_t later = 0u;
        view.model.ResetCounts();
        while (view.Animating() && later < 125u)
        {
            static_cast<void>(view.FadeFrame());
            ++later;
        }
        std::cout << "  Grid selection, " << (single ? "single" : "multiple") << ", row 10 to row 11 clicked, reduced motion (no fade): the click asked "
                  << snapCells[single ? 1u : 0u] << " cells and " << snapIds[single ? 1u : 0u] << " ids; " << later << " later frames, " << view.model.cellCalls
                  << " cells\n";
    }
    for (const DxUi::GridVisualMode mode : {DxUi::GridVisualMode::Standard, DxUi::GridVisualMode::FolderView})
        for (const bool dark : {false, true})
            for (const bool single : {false, true})
            {
                GridHoverFadeView view(gpu, dark, mode);
                if (single)
                    view.grid->SetSelectionMode(DxUi::GridSelectionMode::Single);
                const size_t columns    = view.grid->GetVisibleColumnCount();
                const size_t aroundView = view.grid->GetVisibleRowCount() + 2u; // the rows the capture reads, at most
                const std::string name  = std::format(
                    "{}, {}, {}", mode == DxUi::GridVisualMode::Standard ? "standard" : "folder view", dark ? "dark" : "light", single ? "single" : "multiple");
                const auto step = [&](std::string_view what, std::initializer_list<size_t> rows, size_t looks, auto&& change)
                {
                    uint64_t fadePixels = 0u;
                    for (const size_t row : rows)
                        fadePixels += view.RowPixels(row);
                    view.model.ResetCounts();
                    change();
                    const size_t changeCells = view.model.cellCalls, changeIds = view.model.idCalls;
                    const size_t idBound = snapIds[single ? 1u : 0u] + aroundView;
                    if (changeCells > snapCells[single ? 1u : 0u] || changeIds > idBound)
                        failures.push_back(std::format("{}, {}: the change asks {} cells and {} ids, bound {} and {}",
                                                       name,
                                                       what,
                                                       changeCells,
                                                       changeIds,
                                                       snapCells[single ? 1u : 0u],
                                                       idBound));
                    const size_t fading = view.grid->DebugGetFadingSelectionRowCount();
                    if (fading != looks)
                        failures.push_back(std::format("{}, {}: {} rows' selection looks move, not {}", name, what, fading, looks));
                    view.model.ResetCounts();
                    const DxUi::Detail::WorkCounters first = view.probe.Frame();
                    const size_t firstCells                = view.model.cellCalls;
                    if (view.ReadSurface() != view.FreshSurface())
                        failures.push_back(std::format("{}, {}: the first frame differs from a whole fresh paint", name, what));
                    size_t fadeFrames = 0u, fadeCells = 0u;
                    uint64_t fadePixelSum = 0u;
                    while (view.Animating() && fadeFrames < 60u)
                    {
                        view.model.ResetCounts();
                        const DxUi::Detail::WorkCounters fade = view.FadeFrame();
                        ++fadeFrames;
                        fadePixelSum += fade.frame.pixelsPainted;
                        fadeCells += view.model.cellCalls;
                        if (fade.frame.paintRegionFull != 0u || fade.frame.pixelsPainted > fadePixels)
                            failures.push_back(std::format("{}, {}, fade frame {}: {} pixels repainted, {} whole frames, bound {}",
                                                           name,
                                                           what,
                                                           fadeFrames,
                                                           fade.frame.pixelsPainted,
                                                           fade.frame.paintRegionFull,
                                                           fadePixels));
                        if (view.model.cellCalls > rows.size() * columns)
                            failures.push_back(std::format(
                                "{}, {}, fade frame {}: {} cells asked, bound {}", name, what, fadeFrames, view.model.cellCalls, rows.size() * columns));
                        if (view.ReadSurface() != view.FreshSurface())
                            failures.push_back(std::format("{}, {}, fade frame {}: the frame differs from a whole fresh paint", name, what, fadeFrames));
                    }
                    std::cout << "    Grid selection, " << name << ", " << what << ": the change asked " << changeCells << " cells and " << changeIds
                              << " ids; its frame " << first.frame.pixelsPainted << " pixels and " << firstCells << " cells; then " << fadeFrames
                              << " fade frames, " << fadePixelSum << " pixels, " << fadeCells << " cells\n";
                    if (looks != 0u && fadeFrames == 0u)
                        failures.push_back(std::format("{}, {}: the selection look does not move", name, what));
                    if (view.Animating() || view.grid->DebugGetFadingSelectionRowCount() != 0u)
                        failures.push_back(std::format("{}, {}: the Grid still asks frames after its fade", name, what));
                };
                // The pointer rests on the row clicked first, so that the click moves no hover.
                const auto hoverOnto = [&](size_t row)
                {
                    view.Pointer(DxUi::PointerAction::Move, view.RowPoint(row));
                    view.Settle();
                };
                hoverOnto(10u);
                step("row 10 clicked", {10u}, 1u, [&] { view.Click(10u); });
                hoverOnto(11u);
                step("row 10 to row 11", {10u, 11u}, 2u, [&] { view.Click(11u); });
                hoverOnto(30u);
                step("row 11 to row 30", {11u, 30u}, 2u, [&] { view.Click(30u); });
                if (! single)
                    step("row 30 Ctrl+clicked out of the selection", {30u}, 1u, [&] { view.Click(30u, MK_CONTROL); });

                // A pending row clicked: its selection shows at once and it is never read; the row that left fades out.
                view.Click(12u);
                view.Settle();
                view.model.pendingRow = 13u;
                view.grid->NotifyRowStatesChanged(13u, 1u, view.grid->GetRowRequestGeneration());
                static_cast<void>(view.probe.Frame());
                view.LandFades();
                view.model.ResetCounts();
                view.Click(13u);
                if (view.grid->DebugGetSelectionProgress(view.model.IdOf(13u)).has_value() || ! view.grid->DebugGetSelectionProgress(view.model.IdOf(12u)))
                    failures.push_back(std::format("{}: the pending row's selection shows at once and the Ready row left fades", name));
                static_cast<void>(view.probe.Frame());
                for (size_t frame = 0u; frame < 30u; ++frame)
                    static_cast<void>(view.FadeFrame());
                if (view.model.cellCallsByRow[13u] != 0u)
                    failures.push_back(std::format("{}: the pending row is read {} times", name, view.model.cellCallsByRow[13u]));
                view.model.pendingRow.reset();
                view.grid->NotifyRowStatesChanged(13u, 1u, view.grid->GetRowRequestGeneration());
                static_cast<void>(view.probe.Frame());
                view.Settle();
            }
    // High Contrast: a selected row uses system colours, and a colour between two of them is none: the change lands at once.
    {
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
        DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
        theme.reducedMotion      = false;
        theme.highContrast       = true;
        theme.scrollEdgeFadeDip  = 0.0f;
        view.probe.view.Controls().SetTheme(theme);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (const std::optional<uint64_t> rowId : {std::optional<uint64_t>(1'006u), std::optional<uint64_t>(1'007u), std::optional<uint64_t>()})
        {
            const std::array<uint64_t, 1u> ids{rowId.value_or(0u)};
            view.grid->SetSelectedRowIds(rowId ? std::span<const uint64_t>(ids) : std::span<const uint64_t>());
            if (view.grid->DebugGetFadingSelectionRowCount() != 0u)
                failures.push_back("high contrast: a selection change moves a look");
            static_cast<void>(view.probe.Frame());
            if (view.Animating())
                failures.push_back("high contrast: the Grid asks a frame after the selection change's frame");
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back("high contrast: the selection change's frame differs from a whole fresh paint");
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(),
          "W5.4: a Grid selection fade repaints and reads its rows alone after its first frame, as a fresh paint draws them; High Contrast lands at once");
    std::cout << "PASS W5.4 a Grid selection change moves its rows' looks, each later frame repainting and reading those rows alone, equal to a "
                 "fresh paint (standard, folder view; light, dark; multiple, single); a pending row snaps unread; High Contrast lands at once\n";
}

// W5.4: a held arrow key moves the selection one row per repeat. Twelve repeats, one per frame at 60 Hz: no more rows' looks move
// at once than the Grid's selection slots (four), every frame equals a fresh paint of its instant, and the run ends with every
// row at its resting look and no tick. The frames allocate nothing once warm in a Release build (a Debug or sanitizer build's Grid
// paint constructs containers whose checked-iterator proxies allocate).
__declspec(noinline) inline void TestGridSelectionFadeUnderHeldArrowKey(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kSlots  = 4u;
    GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
    view.probe.view.Controls().SetFocusControl(view.grid, false);
    const auto hold = [&](bool count, size_t& most, size_t& frameAllocations)
    {
        const std::array<uint64_t, 1u> from{view.model.IdOf(5u)};
        view.grid->SetSelectedRowIds(from);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (size_t repeat = 0u; repeat < 12u; ++repeat)
        {
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true));
            allocations      = 0u;
            countAllocations = count;
            static_cast<void>(view.FadeFrame());
            countAllocations = false;
            frameAllocations += allocations;
            most = (std::max)(most, view.grid->DebugGetFadingSelectionRowCount());
            Check(view.ReadSurface() == view.FreshSurface(), "W5.4: a frame of the held key equals a fresh paint of its instant");
        }
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false));
    };
    // Warm: one run and its landing (the motion block, the transition brushes, the cells' layouts).
    size_t most = 0u, frameAllocations = 0u;
    hold(false, most, frameAllocations);
    view.Settle();
    most = 0u;
    hold(true, most, frameAllocations);
    std::cout << "  Grid selection under a held arrow key, twelve repeats in twelve frames: at most " << most << " rows' looks moving at once (" << kSlots
              << " slots), " << frameAllocations << " C++ allocations in the frames\n";
    const std::span<const uint64_t> selected = view.grid->GetSelectionModel().GetOrderedSelection();
    Check(selected.size() == 1u && selected.front() == view.model.IdOf(17u), "W5.4: twelve repeats move the selection twelve rows");
    Check(most >= 2u, "W5.4: the held key leaves rows' looks moving");
    Check(most <= kSlots, "W5.4: no more rows' looks move at once than the Grid's selection slots");
#if _ITERATOR_DEBUG_LEVEL == 0 && ! defined(__SANITIZE_ADDRESS__)
    Check(frameAllocations == 0u, "W5.4: the held key's frames allocate nothing once warm");
#endif
    view.Settle();
    Check(view.grid->DebugGetFadingSelectionRowCount() == 0u, "W5.4: once the held key's looks have landed no row's look moves");
    Check(view.ReadSurface() == view.FreshSurface(), "W5.4: every row shows its resting look");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t frame = 0u; frame < 10u; ++frame)
        static_cast<void>(view.FadeFrame());
    Check(DxUi::Detail::Work().frame.tickCalls == ticks, "W5.4: nothing ticks once the held key's looks have landed");
    std::cout << "PASS W5.4 a held arrow key over twelve Grid rows moves at most four rows' looks at once, allocates nothing in its frames "
                 "(Release) and lands with no tick\n";
}

// W5.4: a Grid selection change compares the rows in view, never the whole selection, and decides as the Tree does. A hovered row
// clicked while its hover fill fades in moves both looks; Shift+Down adds one row (one look) and Shift+End a range of more rows
// than slots (every look lands); select all lands at once with no allocation for the fade; a scroll moves the looks in flight with
// their rows' ids and a model change lands them. With 100,000 of 200,000 rows selected, a Ctrl+click and a Shift+Down each move
// exactly one look with no allocation for the fade; ten rows selected out of view replaced by a click move the clicked row's look
// in; Down at the last row in view (the view scrolls one row) moves the rows that left and joined, single and multiple; a view
// with more rows around it than the record lands at once. Every frame checked equals a fresh paint of its instant.
__declspec(noinline) inline void TestGridSelectionChangeComparesTheRowsInView(GraphicsFixture& gpu)
{
    const PaintRegionTests::RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    const auto moving = [](std::optional<float> progress) { return progress.has_value() && *progress > 0.0f && *progress < 1.0f; };
    const auto print  = [](std::string_view what, const GridSelectionChangeAllocations& made)
    {
        std::cout << "  Grid selection, " << what << ": " << made.count << " C++ allocations of " << made.bytes << " bytes at the change, " << made.fade
                  << " of them the fade's (" << made.unread << " not named)\n";
    };
    for (const bool dark : {false, true})
    {
        GridHoverFadeView view(gpu, dark, DxUi::GridVisualMode::Standard);
        const char* const themeName = dark ? "dark" : "light";
        const auto parity           = [&](std::string_view what)
        {
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", themeName, what));
        };
        const auto frames = [&](std::string_view what, size_t count)
        {
            for (size_t frame = 0u; frame < count; ++frame)
            {
                static_cast<void>(view.FadeFrame());
                parity(what);
            }
        };
        const auto settled = [&](std::string_view what)
        {
            view.Settle();
            parity(what);
            if (view.grid->DebugGetFadingSelectionRowCount() != 0u || view.Animating())
                failures.push_back(std::format("{}, {}: a look still moves after the landing", themeName, what));
        };
        const auto id = [&](size_t row) { return view.model.IdOf(row); };

        // A hovered row clicked while its hover fill fades in: both move, each frame equals a fresh paint, both land.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(9u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        frames("row 9 to row 10", 2u);
        view.Click(10u);
        static_cast<void>(view.probe.Frame());
        parity("the hovered row 10 clicked");
        frames("the hovered row 10 clicked", 2u);
        if (! moving(view.grid->DebugGetHoverFillProgress(id(10u))) || ! moving(view.grid->DebugGetSelectionProgress(id(10u))))
            failures.push_back(std::format("{}: the clicked row's hover fill and selection look both move", themeName));
        settled("the clicked row's looks landed");

        // Shift+Down adds one row (one look); Shift+End a range of more rows than slots (every look lands).
        view.probe.view.Controls().SetFocusControl(view.grid, false);
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_SHIFT));
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_SHIFT));
        if (view.grid->DebugGetFadingSelectionRowCount() != 1u || ! view.grid->GetSelectionModel().IsSelected(id(11u)))
            failures.push_back(std::format("{}: Shift+Down adds one row, whose look moves", themeName));
        static_cast<void>(view.probe.Frame());
        frames("Shift+Down", 2u);
        settled("Shift+Down landed");
        static_cast<void>(view.probe.view.DispatchKey(VK_END, true, MK_SHIFT));
        static_cast<void>(view.probe.view.DispatchKey(VK_END, false, MK_SHIFT));
        if (view.grid->DebugGetFadingSelectionRowCount() != 0u || view.grid->GetSelectionModel().GetCount() < 10u)
            failures.push_back(std::format("{}: Shift+End selects many rows at once, every look at rest", themeName));
        static_cast<void>(view.probe.Frame());
        if (view.Animating())
            failures.push_back(std::format("{}: a range of more rows than slots asks a frame after its own", themeName));
        parity("Shift+End");

        // Select all, the selection holding every row in view but two: lands at once, nothing allocated for the fade.
        std::vector<uint64_t> allButTwo;
        for (size_t row = 0u; row < view.model.rows; ++row)
            if (row != 12u && row != 13u)
                allButTwo.push_back(id(row));
        view.grid->SetSelectedRowIds(allButTwo);
        view.grid->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        const GridSelectionChangeAllocations all = MeasureGridSelectionChange([&] { static_cast<void>(view.probe.view.DispatchKey('A', true, MK_CONTROL)); });
        static_cast<void>(view.probe.view.DispatchKey('A', false, MK_CONTROL));
        if (! dark)
            print("select all, two rows in view joining", all);
        if (view.grid->GetSelectionModel().GetCount() != view.model.rows)
            failures.push_back(std::format("{}: Ctrl+A selects every row", themeName));
        if (view.grid->DebugGetFadingSelectionRowCount() != 0u || all.fade != 0u || all.unread != 0u)
            failures.push_back(std::format("{}: select all lands every look at once, the fade allocating {} ({} not named)", themeName, all.fade, all.unread));
        static_cast<void>(view.probe.Frame());
        if (view.Animating())
            failures.push_back(std::format("{}: select all asks a frame after its own", themeName));
        parity("select all");

        // A scroll under looks in flight: the looks go on with their rows' ids.
        view.Click(13u);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.Click(14u);
        static_cast<void>(view.probe.Frame());
        frames("row 13 to row 14", 2u);
        view.grid->DebugSetVerticalScrollOffset(40.0);
        static_cast<void>(view.probe.Frame());
        parity("scrolled two rows mid-look");
        if (! moving(view.grid->DebugGetSelectionProgress(id(13u))) || ! moving(view.grid->DebugGetSelectionProgress(id(14u))))
            failures.push_back(std::format("{}: a scroll keeps the looks of rows 13 and 14 in flight", themeName));
        frames("the looks after the scroll", 3u);
        settled("the scroll's looks landed");
        view.grid->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());

        // A model change under a look in flight: every look lands, the rows show their resting looks at their new places.
        view.Click(16u);
        static_cast<void>(view.probe.Frame());
        frames("row 14 to row 16", 2u);
        view.model.insertedAbove = 2u;
        view.grid->NotifyDataChanged();
        if (view.grid->DebugGetFadingSelectionRowCount() != 0u)
            failures.push_back(std::format("{}: a model change lands every selection look", themeName));
        static_cast<void>(view.probe.Frame());
        parity("two rows inserted above mid-look");
        settled("the model change's looks landed");
        view.model.insertedAbove = 0u;
        view.grid->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
    }
    {
        // 200,000 rows; rows 0 to 99,999 selected as one range from the anchor on row 0 (row 0 selected, then a Shift+click on
        // row 99,999 with the view scrolled so that it stands in its middle).
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard, false, 200'000u);
        const std::array<uint64_t, 1u> anchor{view.model.IdOf(0u)};
        view.grid->SetSelectedRowIds(anchor);
        view.grid->DebugSetVerticalScrollOffset((99'999.0 - 15.0) * 20.0);
        view.probe.view.Controls().SetFocusControl(view.grid, false);
        static_cast<void>(view.probe.Frame());
        view.Click(99'999u, MK_SHIFT);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        Check(view.grid->GetSelectionModel().GetCount() == 100'000u, "W5.4: 100,000 rows are selected");
        // Warm (the transition brushes, the rows' text): Shift+Down, then Shift+Up, each landed.
        for (const UINT key : {static_cast<UINT>(VK_DOWN), static_cast<UINT>(VK_UP)})
        {
            static_cast<void>(view.probe.view.DispatchKey(key, true, MK_SHIFT));
            static_cast<void>(view.probe.view.DispatchKey(key, false, MK_SHIFT));
            static_cast<void>(view.probe.Frame());
            view.Settle();
        }
        // The pointer enters a row first: its hover fade holds the motion block, so what the change allocates is its own.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(99'992u));
        const GridSelectionChangeAllocations extend =
            MeasureGridSelectionChange([&] { static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_SHIFT)); });
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_SHIFT));
        print("Shift+Down adding one row in view to 100,000", extend);
        if (! view.grid->GetSelectionModel().IsSelected(view.model.IdOf(100'000u)) || view.grid->DebugGetFadingSelectionRowCount() != 1u)
            failures.push_back(std::format("Shift+Down on 100,000 rows: {} rows' looks move, not 1", view.grid->DebugGetFadingSelectionRowCount()));
        if (extend.fade != 0u || extend.unread != 0u)
            failures.push_back(std::format("Shift+Down on 100,000 rows: the fade makes {} allocations ({} not named)", extend.fade, extend.unread));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.grid->DebugGetSelectionProgress(view.model.IdOf(100'000u))))
            failures.push_back("Shift+Down on 100,000 rows: the joining row's look moves in");
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(99'995u));
        const GridSelectionChangeAllocations toggle = MeasureGridSelectionChange([&] { view.Click(99'995u, MK_CONTROL); });
        print("Ctrl+click removing one row in view from 100,001", toggle);
        if (view.grid->GetSelectionModel().IsSelected(view.model.IdOf(99'995u)) || view.grid->DebugGetFadingSelectionRowCount() != 1u)
            failures.push_back(std::format("Ctrl+click on 100,001 rows: {} rows' looks move, not 1", view.grid->DebugGetFadingSelectionRowCount()));
        if (toggle.fade != 0u || toggle.unread != 0u)
            failures.push_back(std::format("Ctrl+click on 100,001 rows: the fade makes {} allocations ({} not named)", toggle.fade, toggle.unread));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.grid->DebugGetSelectionProgress(view.model.IdOf(99'995u))))
            failures.push_back("Ctrl+click on 100,001 rows: the row's look moves out");
        view.Settle();
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("100,000 rows: the landed looks differ from a whole fresh paint");
    }
    {
        // Ten rows selected out of view, replaced by a click on row 10 in view.
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
        std::vector<uint64_t> outOfView;
        for (size_t row = 150u; row < 160u; ++row)
            outOfView.push_back(view.model.IdOf(row));
        view.grid->SetSelectedRowIds(outOfView);
        view.grid->DebugSetVerticalScrollOffset(0.0);
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.Click(10u);
        const size_t fading = view.grid->DebugGetFadingSelectionRowCount();
        std::cout << "  Grid selection, ten rows out of view replaced by a click on a row in view: " << fading << " rows' looks move\n";
        if (view.grid->GetSelectionModel().GetCount() != 1u || fading != 1u)
            failures.push_back(std::format("ten rows out of view replaced by a click: {} rows' looks move, not the clicked row's alone", fading));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.grid->DebugGetSelectionProgress(view.model.IdOf(10u))))
            failures.push_back("ten rows out of view replaced by a click: the clicked row's look moves in");
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("ten rows out of view replaced by a click: a frame of the fade differs from a whole fresh paint");
        view.Settle();
    }
    for (const bool single : {false, true})
    {
        // Down at the last row wholly in view: the view scrolls one row after the selection callbacks.
        const char* const selection = single ? "single" : "multiple";
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
        if (single)
            view.grid->SetSelectionMode(DxUi::GridSelectionMode::Single);
        view.probe.view.Controls().SetFocusControl(view.grid, false);
        size_t last = 0u;
        while (view.grid->GetVisibleRowRect(last + 1u).has_value() && view.grid->GetVisibleRowRect(last + 1u)->bottom <= 720.0f)
            ++last;
        const std::array<uint64_t, 1u> at{view.model.IdOf(last)};
        view.grid->SetSelectedRowIds(at);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (size_t press = 0u; press < 3u; ++press)
        {
            const double scrollBefore = view.grid->DebugGetVerticalScrollOffsetDip();
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true));
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false));
            const uint64_t joined = view.model.IdOf(last + press + 1u);
            const size_t fading   = view.grid->DebugGetFadingSelectionRowCount();
            std::cout << "  Grid selection, " << selection << ", Down at the last row in view (scroll " << scrollBefore << " to "
                      << view.grid->DebugGetVerticalScrollOffsetDip() << " DIP): " << fading << " rows' looks move\n";
            if (! view.grid->GetSelectionModel().IsSelected(joined) || view.grid->DebugGetVerticalScrollOffsetDip() <= scrollBefore)
                failures.push_back(std::format("{}, press {}: Down reveals and selects the next row", selection, press));
            if (fading != 2u)
                failures.push_back(std::format("{}, press {}: {} rows' looks move, not the two that changed", selection, press, fading));
            static_cast<void>(view.probe.Frame());
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, press {}: the change's frame differs from a whole fresh paint", selection, press));
            for (size_t frame = 0u; frame < 3u; ++frame)
            {
                static_cast<void>(view.FadeFrame());
                if (view.ReadSurface() != view.FreshSurface())
                    failures.push_back(std::format("{}, press {}, fade frame {}: the frame differs from a whole fresh paint", selection, press, frame + 1u));
            }
            if (! moving(view.grid->DebugGetSelectionProgress(joined)) || ! moving(view.grid->DebugGetSelectionProgress(joined - 1u)))
                failures.push_back(std::format("{}, press {}: the joining and the leaving rows' looks both move", selection, press));
            view.Settle();
        }
    }
    {
        // A Grid of 140 rows in view: more rows around it than the record holds, so a change lands at once.
        GridHoverFadeView view(gpu, false, DxUi::GridVisualMode::Standard);
        view.grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 1280.0f, 2800.0f));
        static_cast<void>(view.probe.Frame());
        view.probe.view.Controls().SetFocusControl(view.grid, false);
        const std::array<uint64_t, 1u> at{view.model.IdOf(5u)};
        view.grid->SetSelectedRowIds(at);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_CONTROL));
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_CONTROL));
        static_cast<void>(view.probe.view.DispatchKey(VK_SPACE, true, MK_CONTROL));
        static_cast<void>(view.probe.view.DispatchKey(VK_SPACE, false, MK_CONTROL));
        const size_t fading = view.grid->DebugGetFadingSelectionRowCount();
        std::cout << "  Grid selection, a Grid of 140 rows, Ctrl+Space: " << fading << " rows' looks move\n";
        if (! view.grid->GetSelectionModel().IsSelected(view.model.IdOf(6u)) || fading != 0u)
            failures.push_back("a Grid of 140 rows: Ctrl+Space selects the focused row and lands at once");
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a Grid selection change compares the rows in view, without an allocation for the fade");
    std::cout << "PASS W5.4 a Grid selection change compares the rows in view: a hovered row clicked, Shift+Down, a range, select all, a scroll, "
                 "a model change, one look for one row of 100,000 with none allocated for the fade, a click among a selection out of view, "
                 "Down at the last row in view (single, multiple); a view taller than the record lands at once\n";
}

inline void Run(GraphicsFixture& gpu)
{
    TestHiddenIncomingPageIsNotPaintedInTransition(gpu);
    TestRoundTwoScripts(gpu);
    TestScrollPanelInnerHoverAsksForAFrame(gpu);
    TestHiddenPageIsNotPainted(gpu);
    TestParityScenesShareTheirClock(gpu);
    TestGridHoverScripts(gpu);
    TestGridHoverFadeRepaintsItsRows(gpu);
    TestGridHoverFadeCrossesRowsInSlots(gpu);
    TestGridHoverFadeUnderSelectionScrollAndModelChange(gpu);
    TestGridSelectionFadeRepaintsItsRows(gpu);
    TestGridSelectionFadeUnderHeldArrowKey(gpu);
    TestGridSelectionChangeComparesTheRowsInView(gpu);
    TestPageHostCulling(gpu);
    TestFractionalDpiRegions(gpu);
    TestWholeFramesEqualRegionsOff(gpu);
    TestButtonVariantReach(gpu);
    TestTabControlFocusReach(gpu);
    TestReachMidAnimation(gpu);
    TestUncoveredStates(gpu);
}
} // namespace PaintRegionRoundTwo

// W10.1 review H2: a Grid that a ScrollPanel's viewport or the view's edge cuts. Its own invalidation paints all of it that
// can be seen, so that paint does the Grid's whole bookkeeping (a text generation, the sweep of retained cell layouts and
// glyph runs, the animated-cells flag): a spinner scrolled out of the Grid's view ends the motion loop, and what the Grid
// retains stays bounded by the cells it shows. Region frames on; the scenario runs with the frame verifier off (as the
// counter test of slice E) and on (review M1: its reference paints must change nothing of the Grid).
namespace GridCutRegions
{
using EmbeddedParity::EmbeddedParityScene;
using IncrementalParity::ParityPointer;
using PaintRegionTests::RegionsSwitch;

enum class Cut
{
    ScrollPanel, // the Grid's lower half lies outside a ScrollPanel's viewport
    ViewEdge,    // the Grid's lower part lies past the view's bottom edge
};

[[nodiscard]] inline const char* CutName(Cut cut) noexcept
{
    return cut == Cut::ScrollPanel ? "ScrollPanel viewport" : "view edge";
}

// A Grid over the grid-hover model (a spinner in row 3), cut as `cut` says, motion on.
inline DxUi::Grid& BuildCutGrid(EmbeddedParityScene& scene, Cut cut)
{
    DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
    theme.reducedMotion      = false;
    // No edge fades: a fade the viewport cuts is a clip-dependent drawing, which turns a scroll's region frame whole and so
    // would hide what a region paint leaves undone.
    theme.scrollEdgeFadeDip = 0.0f;
    scene.Host().SetTheme(theme);
    auto root        = std::make_unique<DxUi::Panel>();
    DxUi::Grid* grid = nullptr;
    if (cut == Cut::ScrollPanel)
    {
        auto* viewport = root->AddChild<DxUi::ScrollPanel>();
        grid           = viewport->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(20.0f, 12.0f, 500.0f, 468.0f));
        viewport->SetContentHeight(470.0f);
        viewport->SetBounds(D2D1::RectF(20.0f, 12.0f, 520.0f, 240.0f));
    }
    else
    {
        grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(20.0f, 300.0f, 500.0f, 756.0f));
    }
    grid->SetModel(&PaintRegionScript::g_hoverGridModel);
    root->SetBounds(D2D1::RectF(0.0f, 0.0f, EmbeddedParity::kSceneDip.width, EmbeddedParity::kSceneDip.height));
    scene.SetRoot(std::move(root));
    return *grid;
}

// Prepares until the view asks for nothing more.
inline void Frame(EmbeddedParityScene& scene)
{
    for (int turn = 0; turn < 64; ++turn)
    {
        const HRESULT prepared = scene.view.Prepare(scene.WidthPx(), scene.HeightPx(), scene.paintDpi);
        Check(SUCCEEDED(prepared) || prepared == E_ABORT, "the cut Grid's scene prepares");
        if (! scene.view.NeedsPreparation())
            return;
    }
    Check(false, "the cut Grid's scene settles");
}

// Every check of every case runs, so that one failure does not hide another; the test fails at the end with all of them.
inline std::vector<std::string> g_cutGridFailures;
inline void Expect(bool condition, Cut cut, bool verifying, std::string_view what)
{
    if (condition)
        return;
    std::string failure = std::format("cut Grid ({}, verifier {}): {}", CutName(cut), verifying ? "on" : "off", what);
    std::cerr << "  " << failure << '\n';
    g_cutGridFailures.push_back(std::move(failure));
}

// The cell layouts and glyph runs the Grid retains, against the cells it shows.
inline void CheckRetainedWithinVisible(const DxUi::Grid& grid, Cut cut, bool verifying, const char* when)
{
    const DxUi::Grid::GridDebugTextLayoutStatistics held = grid.DebugGetTextLayoutStatistics();
    const DxUi::GridVisibleWorkMetrics shown             = grid.GetVisibleWorkMetrics();
    const size_t retained                                = held.retainedLayouts + held.glyphRunCells;
    Expect(retained <= shown.visibleCellCount,
           cut,
           verifying,
           std::format("{}: {} layouts and {} glyph-run cells retained for {} cells shown (the bound)",
                       when,
                       held.retainedLayouts,
                       held.glyphRunCells,
                       shown.visibleCellCount));
}

inline void CheckCutGrid(GraphicsFixture& gpu, Cut cut, bool verifying)
{
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(verifying);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    EmbeddedParityScene scene(gpu.device.get());
    DxUi::Grid& grid = BuildCutGrid(scene, cut);
    Frame(scene);
    Expect(AnimationRequested(scene.view.GetAnimationRequest()), cut, verifying, "the visible spinner loops");
    scene.Advance(16u);
    Frame(scene);

    // b: hover and scroll frames over the whole list; each scroll is the Grid's own invalidation, a region frame.
    uint64_t regionRects = 0u;
    for (size_t row = 0u; row < PaintRegionScript::HoverGridModel::kRows; row += 7u)
    {
        const DxUi::Detail::WorkCounterScope scope;
        grid.EnsureRowVisible(row);
        Frame(scene);
        if (const std::optional<D2D1_RECT_F> cell = grid.GetVisibleCellRect(row, 0u))
        {
            scene.Pointer(ParityPointer::Move, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f));
            Frame(scene);
        }
        regionRects += scope.Delta().frame.paintRegionRects;
        CheckRetainedWithinVisible(grid, cut, verifying, std::format("after a scroll to row {} and a hover", row).c_str());
    }
    Expect(regionRects > 0u, cut, verifying, "the scroll and hover frames are region frames");
    // W5.4: the last hover's fills fade (about 220 ms); a fill scrolled out of view asks one tick at its settle. They land
    // first, so that what follows asks about the spinner's loop alone.
    for (int frame = 0; frame < 30 && grid.DebugGetFadingHoverRowCount() != 0u; ++frame)
    {
        scene.Advance(16u);
        Frame(scene);
    }

    // a: the spinner's row is out of the Grid's view: ticks end the loop and invalidate nothing.
    grid.EnsureRowVisible(PaintRegionScript::HoverGridModel::kRows - 1u);
    Frame(scene);
    Expect(! grid.GetVisibleCellRect(3u, 2u).has_value(), cut, verifying, "the spinner's row is scrolled out of the Grid's view");
    for (int tick = 0; tick < 4 && AnimationRequested(scene.view.GetAnimationRequest()); ++tick)
    {
        scene.Advance(16u);
        Frame(scene);
    }
    Expect(! AnimationRequested(scene.view.GetAnimationRequest()),
           cut,
           verifying,
           "the spinner left its view, and still the Grid asks for frames after four ticks");
    scene.Advance(16u);
    Expect(! scene.view.NeedsPreparation(), cut, verifying, "a tick after the loop should have ended invalidates the view");
    CheckRetainedWithinVisible(grid, cut, verifying, "after the loop ended");
}

__declspec(noinline) inline void TestCutGridBookkeeping(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    g_cutGridFailures.clear();
    for (const Cut cut : {Cut::ScrollPanel, Cut::ViewEdge})
        for (const bool verifying : {false, true})
            CheckCutGrid(gpu, cut, verifying);
    Check(g_cutGridFailures.empty(), "a Grid cut by a ScrollPanel viewport or the view's edge sweeps what it no longer shows and ends its motion loop");
    std::cout << "PASS W10.1 a Grid cut by a ScrollPanel viewport or the view's edge sweeps and ends its motion loop (verifier off and on)\n";
}

// W10.1 review M1: the frame verifier's reference paint (and its repaint of a differing frame) changes nothing of the Grid: after
// each region frame of hover changes, the Grid's text generation and its animated-cells flag are the same with the verifier
// on as with it off. Debug builds verify frames; elsewhere both scenes are the same run.
__declspec(noinline) inline void TestVerifierLeavesGridBookkeeping(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    const auto restoreVerify  = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::array<std::unique_ptr<EmbeddedParityScene>, 2u> scenes;
    std::array<DxUi::Grid*, 2u> grids{};
    for (size_t index = 0u; index < scenes.size(); ++index)
    {
        scenes[index] = std::make_unique<EmbeddedParityScene>(gpu.device.get());
        grids[index]  = &BuildCutGrid(*scenes[index], Cut::ScrollPanel);
        DxUi::Detail::SetPaintRegionVerificationForTest(index == 1u);
        Frame(*scenes[index]);
    }
    std::vector<std::string> differences;
    for (const size_t row : {1u, 2u, 5u, 4u})
    {
        uint64_t regionRects = 0u;
        for (size_t index = 0u; index < scenes.size(); ++index)
        {
            DxUi::Detail::SetPaintRegionVerificationForTest(index == 1u);
            const DxUi::Detail::WorkCounterScope scope;
            const std::optional<D2D1_RECT_F> cell = grids[index]->GetVisibleCellRect(row, 0u);
            Check(cell.has_value(), "the hovered row is visible");
            scenes[index]->Pointer(ParityPointer::Move, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f));
            Frame(*scenes[index]);
            if (index == 0u)
                regionRects = scope.Delta().frame.paintRegionRects;
        }
        Check(regionRects > 0u, "a hover change of the cut Grid is a region frame");
        const DxUi::Grid::GridDebugPaintBookkeeping off = grids[0]->DebugGetPaintBookkeeping();
        const DxUi::Grid::GridDebugPaintBookkeeping on  = grids[1]->DebugGetPaintBookkeeping();
        const auto flag                                 = [](const std::optional<bool>& value) { return value ? (*value ? "true" : "false") : "unknown"; };
        if (off.textGeneration != on.textGeneration || off.animatedVisibleCells != on.animatedVisibleCells)
            differences.push_back(std::format("hover onto row {}: verifier off: generation {}, animated cells {}; on: generation {}, animated cells {}",
                                              row,
                                              off.textGeneration,
                                              flag(off.animatedVisibleCells),
                                              on.textGeneration,
                                              flag(on.animatedVisibleCells)));
    }
    // W10.1 round G2: what the reference paints may still change, the retained cell layouts and glyph runs (created, or their
    // last use refreshed, by a paint the region frame did not make): a scroll in steps takes rows out of the Grid's view and
    // brings others in, each step followed by a hover; after each, what the Grid retains and what its sweep left are the same
    // with the verifier on as with it off.
    const auto retained = [](const DxUi::Grid& grid)
    {
        const DxUi::Grid::GridDebugTextLayoutStatistics held = grid.DebugGetTextLayoutStatistics();
        return std::format("{} layouts in {} entries, {} omitted tails in {}, {} glyph-run cells, {} refused, {} spares, {} text units, generation {}",
                           held.retainedLayouts,
                           held.capacity,
                           held.displayLayouts,
                           held.displayCapacity,
                           held.glyphRunCells,
                           held.glyphRunRefusals,
                           held.glyphRunSpares,
                           held.textUnits,
                           grid.DebugGetPaintBookkeeping().textGeneration);
    };
    size_t retainedSteps = 0u;
    // The grid-hover rows (single-line cells: glyph runs), then the multiline-ink rows (retained multiline layouts).
    constexpr std::array<size_t, 11u> kScrollRows{12u, 24u, 36u, 48u, 59u, 30u, 0u, 8u, 15u, 4u, 0u};
    for (size_t step = 0u; step < kScrollRows.size(); ++step)
    {
        const size_t row = kScrollRows[step];
        for (size_t index = 0u; index < scenes.size(); ++index)
        {
            DxUi::Detail::SetPaintRegionVerificationForTest(index == 1u);
            if (step == 7u)
            {
                grids[index]->SetModel(&PaintRegionScript::g_multilineInkGridModel);
                Frame(*scenes[index]);
            }
            grids[index]->EnsureRowVisible(row);
            Frame(*scenes[index]);
            if (const std::optional<D2D1_RECT_F> cell = grids[index]->GetVisibleCellRect(row, 0u))
            {
                scenes[index]->Pointer(ParityPointer::Move, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f));
                Frame(*scenes[index]);
            }
        }
        const std::string off = retained(*grids[0]), on = retained(*grids[1]);
        std::cout << "  scroll to row " << row << " and a hover: verifier off: " << off << "\n";
        if (off != on)
            differences.push_back(std::format("scroll to row {} and a hover: verifier off: {}; on: {}", row, off, on));
        ++retainedSteps;
    }
    for (const std::string& difference : differences)
        std::cerr << "  " << difference << '\n';
    Check(differences.empty(), "the frame verifier's reference paints leave the Grid's bookkeeping as the region frames left it");
    std::cout << "PASS W10.1 the frame verifier's reference paints change nothing of the Grid's bookkeeping (" << retainedSteps
              << " scroll steps: retained layouts, glyph runs and the sweep's result the same)\n";
}

// The grid-hover model, counting the cells it is asked for.
class CountingHoverGridModel final : public DxUi::IGridModel
{
public:
    mutable size_t cellCalls = 0u;
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return PaintRegionScript::g_hoverGridModel.GetRowCount();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return PaintRegionScript::g_hoverGridModel.GetColumnCount();
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        return PaintRegionScript::g_hoverGridModel.GetColumn(column);
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        ++cellCalls;
        PaintRegionScript::g_hoverGridModel.GetCellData(row, column, cell);
    }
    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        return PaintRegionScript::g_hoverGridModel.GetGroupCount();
    }
    [[nodiscard]] DxUi::GridGroupDesc GetGroup(size_t groupIndex) const override
    {
        return PaintRegionScript::g_hoverGridModel.GetGroup(groupIndex);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return PaintRegionScript::g_hoverGridModel.FindRowByStableId(id);
    }
};

// W10.1 review M2: the counter test of slice E with rows between device pixels. At 120 and 144 DPI, the Grid scrolled 7.3 DIP,
// the pointer moves from one row to the next. The region is the two rows' rectangles snapped outward to device pixels, and
// the Grid draws every row whose rectangle meets it: the bound on the cells it asks the model for is the columns times the
// rows whose rectangle meets that snapped region (the two rows and at most one neighbour on each side, which shares a pixel
// row with them), plus the hovered cell's own two queries of the move (Grid::OnMouseMove, once from ControlHost::UpdateHover
// and once from EmbeddedHost::DispatchPointer). The frame verifier is off, as in the counter test of slice E.
__declspec(noinline) inline void TestGridHoverCountsBetweenPixels(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify       = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kHoverQueries = 2u;
    for (const UINT dpi : {120u, 144u})
    {
        // Declared before the scene, so it outlives the Grid: the scene's destructor detaches the host, and the Grid, still
        // hovered then, asks its model for the row the pointer leaves.
        CountingHoverGridModel model;
        EmbeddedParityScene scene(gpu.device.get());
        scene.SetDpi(dpi);
        DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
        theme.scrollEdgeFadeDip  = 0.0f; // no clip-dependent fade grows the region
        scene.Host().SetTheme(theme);
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(20.0f, 12.0f, 500.0f, 468.0f));
        grid->SetModel(&model);
        scene.SetRoot(std::move(root));
        Frame(scene);
        grid->DebugSetVerticalScrollOffset(7.3);
        scene.Host().Invalidate();
        Frame(scene);
        const float scale  = static_cast<float>(dpi) / 96.0f;
        const auto rowRect = [&](size_t row)
        {
            const std::optional<D2D1_RECT_F> rect = grid->GetVisibleRowRect(row);
            Check(rect.has_value(), "the hovered row is visible");
            return *rect;
        };
        const auto moveTo = [&](size_t row)
        {
            const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, 0u);
            Check(cell.has_value(), "the hovered cell is visible");
            scene.Pointer(ParityPointer::Move, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f));
            Frame(scene);
        };
        moveTo(7u);
        size_t most = 0u, mostBound = 0u;
        for (size_t row = 7u; row < 12u; ++row)
        {
            const D2D1_RECT_F left = rowRect(row), entered = rowRect(row + 1u);
            const float regionTop    = std::floor((std::min)(left.top, entered.top) * scale) / scale;
            const float regionBottom = std::ceil((std::max)(left.bottom, entered.bottom) * scale) / scale;
            size_t rowsMet           = 0u;
            for (size_t other = 0u; other < PaintRegionScript::HoverGridModel::kRows; ++other)
                if (const std::optional<D2D1_RECT_F> rect = grid->GetVisibleRowRect(other); rect && rect->top < regionBottom && regionTop < rect->bottom)
                    ++rowsMet;
            const size_t bound = rowsMet * grid->GetVisibleColumnCount() + kHoverQueries;
            const DxUi::Detail::WorkCounterScope scope;
            model.cellCalls = 0u;
            moveTo(row + 1u);
            const DxUi::Detail::WorkCounters work = scope.Delta();
            std::cout << "  Grid hover at " << dpi << " DPI, row " << row << " to " << row + 1u << ": " << work.frame.paintRegionRects << " region rectangles, "
                      << work.frame.pixelsPainted << " pixels, " << model.cellCalls << " cells asked (bound " << bound << ", " << rowsMet
                      << " rows meet the region)\n";
            Check(work.frame.paintRegionFull == 0u && work.frame.paintRegionRects != 0u, "a hover change between pixel rows repaints a region");
            Check(model.cellCalls <= bound, "a hover change asks only for the cells of the rows that meet its snapped region");
            most      = (std::max)(most, model.cellCalls);
            mostBound = (std::max)(mostBound, bound);
        }
        std::cout << "  Grid hover at " << dpi << " DPI between pixel rows: at most " << most << " cells asked (bound at most " << mostBound << ")\n";
    }
    std::cout << "PASS W10.1 a Grid hover change between pixel rows asks only for the rows its snapped region meets (120 and 144 DPI)\n";
}

// W10.1 re-review finding 2: a hover's partial paint skips the spinner's row, and a Grid whose last whole paint drew the spinner
// knows that one is shown: the paint keeps that answer (it only adds to it). Were it forgotten, the next tick would ask the
// model about the visible cells, one by one, until it met the spinner (HasAnimatedVisibleCells), and allocate their list.
// The spinner is in row 3; the pointer moves over rows 8 to 12, and after each move the tick of the next frame asks the model no
// more than a tick with no hover before it does (the control measured first). Before the correction it also read the rows above
// the spinner's, one cell after the other.
__declspec(noinline) inline void TestGridHoverKeepsTheAnimatedCellsAnswer(GraphicsFixture& gpu)
{
    constexpr uint64_t kSpinnerStepMs = 125u; // a spinner step: curve.loop's 2,000 ms in 16 steps (W5.4)
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    // Declared before the scene, so it outlives the Grid, which is still hovered when the scene's destructor detaches the host.
    CountingHoverGridModel model;
    EmbeddedParityScene scene(gpu.device.get());
    DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
    theme.reducedMotion      = false;
    theme.scrollEdgeFadeDip  = 0.0f;
    scene.Host().SetTheme(theme);
    auto root  = std::make_unique<DxUi::Panel>();
    auto* grid = root->AddChild<DxUi::Grid>();
    grid->SetBounds(D2D1::RectF(20.0f, 12.0f, 500.0f, 468.0f));
    grid->SetModel(&model);
    scene.SetRoot(std::move(root));
    Frame(scene);
    Check(grid->DebugGetPaintBookkeeping().animatedVisibleCells == std::optional<bool>{true},
          "the whole paint that draws the spinner knows an animated cell is shown");
    const size_t columns = grid->GetVisibleColumnCount();
    const auto moveTo    = [&](size_t row)
    {
        const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(row, 0u);
        Check(cell.has_value(), "the hovered cell is visible");
        scene.Pointer(ParityPointer::Move, D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f));
        Frame(scene);
    };
    // The control: a tick and its frame with no hover before them (the flag is known from the whole paint). What the frame asks of
    // the model is whatever the spinner's animation repaints; a tick that also had to find the answer asks more than that.
    // W5.4: the spinner loops on curve.loop and repaints once per step of 125 ms (it repainted every frame before): the first
    // tick starts its loop, and each later tick comes a whole step later, so it repaints the spinner once.
    scene.Advance(16u);
    Frame(scene);
    model.cellCalls = 0u;
    scene.Advance(kSpinnerStepMs);
    Frame(scene);
    const size_t baseline = model.cellCalls;
    Check(baseline != 0u, "a tick of the motion loop repaints the spinner's cells (the control asks the model)");
    moveTo(8u);
    size_t most = 0u;
    for (size_t row = 9u; row <= 12u; ++row)
    {
        moveTo(row);
        const std::optional<bool> answer = grid->DebugGetPaintBookkeeping().animatedVisibleCells;
        model.cellCalls                  = 0u;
        scene.Advance(kSpinnerStepMs);
        Frame(scene); // the tick of the spinner's next step, then the spinner's repaint
        std::cout << "  hover onto row " << row << ": animated cells answer " << (answer ? (*answer ? "true" : "false") : "unknown")
                  << ", the next tick and frame asked " << model.cellCalls << " cells (" << baseline << " with no hover before it, " << columns
                  << " columns)\n";
        Check(model.cellCalls <= baseline, "after a hover's partial paint the next tick asks the model no more than a tick with no hover before it");
        most = (std::max)(most, model.cellCalls);
    }
    std::cout << "PASS W10.1 a hover's partial paint keeps a Grid's known animated-cells answer (the next tick asks at most " << most << " cells)\n";
}

// The grid-hover model, counting every IGridModel call made of it.
class CountingEveryCallGridModel final : public DxUi::IGridModel
{
public:
    mutable size_t calls = 0u;
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetRowCount();
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetColumnCount();
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetColumn(column);
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        ++calls;
        PaintRegionScript::g_hoverGridModel.GetCellData(row, column, cell);
    }
    [[nodiscard]] DxUi::GridRowStyle GetRowStyle(size_t row) const override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetRowStyle(row);
    }
    [[nodiscard]] size_t GetGroupCount() const noexcept override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetGroupCount();
    }
    [[nodiscard]] DxUi::GridGroupDesc GetGroup(size_t groupIndex) const override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetGroup(groupIndex);
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.GetStableRowId(row);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        ++calls;
        return PaintRegionScript::g_hoverGridModel.FindRowByStableId(id);
    }
};

// A flat Tree model of 200 rows (or `rows`), counting every ITreeModel call made of it.
class CountingEveryCallTreeModel final : public DxUi::ITreeModel
{
public:
    mutable size_t calls = 0u;
    // The rows before any insertion; ids 1 to `rows` (W5.4: a selection of 100,000 rows needs more than 200).
    size_t rows = 200u;
    // Rows inserted above the first (W5.4: a model change under a hover fade): every item moves down by that many rows. The
    // inserted rows' ids are 10,000 and above.
    size_t insertedAbove = 0u;
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        ++calls;
        return rows + insertedAbove;
    }
    // Assigned in place, with no temporary record or string: the frames that read rows allocate nothing in any build.
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        ++calls;
        item.parentId.reset();
        item.iconText.clear();
        item.badgeText.clear();
        item.tooltipText.clear();
        item.depth          = 0u;
        item.hasChildren    = false;
        item.expanded       = false;
        item.badgeTone      = DxUi::AdornmentTone::Accent;
        item.badgeIsDot     = false;
        const bool inserted = visibleIndex < insertedAbove;
        const size_t number = inserted ? visibleIndex : visibleIndex - insertedAbove;
        item.id             = inserted ? 10'000u + visibleIndex : 1u + number;
        std::array<wchar_t, 16> text{};
        if (inserted)
            static_cast<void>(swprintf_s(text.data(), text.size(), L"New %zu", number));
        else
            static_cast<void>(swprintf_s(text.data(), text.size(), L"Row %zu", number));
        item.text.assign(text.data());
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        ++calls;
        if (itemId >= 10'000u && itemId < 10'000u + insertedAbove)
            return static_cast<size_t>(itemId - 10'000u);
        return itemId >= 1u && itemId <= rows ? std::optional<size_t>(static_cast<size_t>(itemId - 1u) + insertedAbove) : std::nullopt;
    }
    [[nodiscard]] std::shared_ptr<const DxUi::IPreparedTreeAccessibilityRows> CapturePreparedAccessibilityRows() const noexcept override
    {
        ++calls;
        return {};
    }
};

enum class ResetCaller
{
    Detach,      // EmbeddedHost::Detach, as a scene's destructor makes it
    ReplaceRoot, // ControlHost::SetRoot with another root
    Reset,       // ControlHost::ResetInteractionState
};

[[nodiscard]] inline const char* ResetCallerName(ResetCaller caller) noexcept
{
    switch (caller)
    {
        case ResetCaller::Detach: return "detach";
        case ResetCaller::ReplaceRoot: return "root replaced";
        case ResetCaller::Reset: return "ResetInteractionState";
    }
    return "?";
}

inline void ApplyResetCaller(EmbeddedParityScene& scene, ResetCaller caller)
{
    switch (caller)
    {
        case ResetCaller::Detach: scene.view.Detach(); break;
        case ResetCaller::ReplaceRoot: scene.SetRoot(std::make_unique<DxUi::Panel>()); break;
        case ResetCaller::Reset: scene.Host().ResetInteractionState(); break;
    }
}

// Grid close round, point 2: the host resetting its interaction state (detach, a root replaced, ResetInteractionState) tells the
// hovered, focused or captured Grid, which then asks its model nothing: a caller's model may already be gone at a detach (a
// model declared after its host), and the other two callers repaint the whole host. The Tree is held to the same.
__declspec(noinline) inline void TestInteractionResetAsksNoModel(GraphicsFixture& gpu)
{
    enum class GridState
    {
        Hovered,
        HoveredFocused,
        Captured,
    };
    constexpr std::array<ResetCaller, 3u> kCallers{ResetCaller::Detach, ResetCaller::ReplaceRoot, ResetCaller::Reset};
    std::vector<std::string> failures;
    for (const GridState state : {GridState::Hovered, GridState::HoveredFocused, GridState::Captured})
    {
        const char* const stateName = state == GridState::Hovered          ? "row hovered"
                                      : state == GridState::HoveredFocused ? "row hovered, Grid focused"
                                                                           : "press captured";
        for (const ResetCaller caller : kCallers)
        {
            CountingEveryCallGridModel model;
            EmbeddedParityScene scene(gpu.device.get());
            scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
            auto root  = std::make_unique<DxUi::Panel>();
            auto* grid = root->AddChild<DxUi::Grid>();
            grid->SetBounds(D2D1::RectF(20.0f, 12.0f, 500.0f, 468.0f));
            grid->SetModel(&model);
            scene.SetRoot(std::move(root));
            Frame(scene);
            const std::optional<D2D1_RECT_F> cell = grid->GetVisibleCellRect(7u, 0u);
            Check(cell.has_value(), "the row to hover is visible");
            const D2D1_POINT_2F point = D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f);
            scene.Pointer(ParityPointer::Move, point);
            Frame(scene);
            if (state == GridState::HoveredFocused)
            {
                scene.Host().SetFocusControl(grid, false);
                Frame(scene);
                Check(scene.Host().GetFocusControl() == grid, "the Grid is focused");
            }
            if (state == GridState::Captured)
            {
                scene.Pointer(ParityPointer::Down, point);
                Frame(scene);
                Check(scene.Host().GetCapturedControl() == grid, "the press on a row captures the pointer for the Grid");
            }
            Check(grid->DebugGetHoveredRow().has_value() && scene.Host().DebugGetHoveredControl() == grid, "the Grid is hovered");
            model.calls = 0u;
            ApplyResetCaller(scene, caller);
            std::cout << "  Grid, " << stateName << ", " << ResetCallerName(caller) << ": " << model.calls << " model calls\n";
            if (model.calls != 0u)
                failures.push_back(std::format("Grid, {}, {}: {} model calls", stateName, ResetCallerName(caller), model.calls));
        }
    }
    for (const ResetCaller caller : kCallers)
    {
        CountingEveryCallTreeModel model;
        EmbeddedParityScene scene(gpu.device.get());
        scene.Host().SetTheme(IncrementalParity::ParityTheme(false));
        auto root  = std::make_unique<DxUi::Panel>();
        auto* tree = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(20.0f, 12.0f, 400.0f, 468.0f));
        tree->SetModel(&model);
        scene.SetRoot(std::move(root));
        Frame(scene);
        scene.Pointer(ParityPointer::Move, D2D1::Point2F(80.0f, 120.0f));
        Frame(scene);
        Check(scene.Host().DebugGetHoveredControl() == tree, "the Tree is hovered");
        model.calls = 0u;
        ApplyResetCaller(scene, caller);
        std::cout << "  Tree, row hovered, " << ResetCallerName(caller) << ": " << model.calls << " model calls\n";
        if (model.calls != 0u)
            failures.push_back(std::format("Tree, row hovered, {}: {} model calls", ResetCallerName(caller), model.calls));
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "the host resetting its interaction state asks the Grid's or the Tree's model nothing");
    std::cout << "PASS Grid close round: a reset of the interaction state asks no model (detach, root replaced, ResetInteractionState)\n";
}

// A Tree of 36 rows in view at 1280x720 (rows of 20 DIP, the least a row may be, over 200 rows), regions on, the frame verifier off, at 96 DPI.
struct TreeHoverView final
{
    CountingEveryCallTreeModel model; // outlives the view
    PaintRegionTests::SmallView probe;
    DxUi::Tree* tree = nullptr;
    // W5.4: `rows` rows in the model, and a view of `width` by `height` (a tall view holds more rows than the selection's record).
    explicit TreeHoverView(GraphicsFixture& gpu, bool dark, size_t rows = 200u, uint32_t width = 1280u, uint32_t height = 720u) : probe(gpu)
    {
        model.rows   = rows;
        probe.width  = width;
        probe.height = height;
        // W5.4: motion on (the parity theme turns it off), so a hover change fades its rows' fills on the view's stopped clock.
        DxUi::ThemePalette theme = IncrementalParity::ParityTheme(dark);
        theme.reducedMotion      = false;
        probe.view.Controls().SetTheme(theme);
        auto root = std::make_unique<DxUi::Panel>();
        tree      = root->AddChild<DxUi::Tree>();
        tree->SetRowHeightDip(20.0f);
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        tree->SetModel(&model);
        root->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        probe.view.Controls().SetRoot(std::move(root));
        static_cast<void>(probe.Frame());
    }
    TreeHoverView(const TreeHoverView&)            = delete;
    TreeHoverView& operator=(const TreeHoverView&) = delete;
    TreeHoverView(TreeHoverView&&)                 = delete;
    TreeHoverView& operator=(TreeHoverView&&)      = delete;
    ~TreeHoverView()                               = default;
    void Pointer(DxUi::PointerAction action, D2D1_POINT_2F dip, UINT modifiers = 0u)
    {
        DxUi::PointerEvent event{};
        event.xPixels   = std::round(dip.x);
        event.yPixels   = std::round(dip.y);
        event.action    = action;
        event.modifiers = modifiers;
        static_cast<void>(probe.view.DispatchPointer(event));
    }
    // The visible part of a row's rectangle as the Tree paints it, in device pixels snapped outward, and its pixel count.
    [[nodiscard]] uint64_t RowPixels(size_t row) const
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(row);
        if (! rect)
            return 0u;
        // The viewport: the Tree's bounds less its 2 DIP inset (GetContentRect).
        const float top    = (std::max)(rect->top, 2.0f);
        const float bottom = (std::min)(rect->bottom, 718.0f);
        if (bottom <= top)
            return 0u;
        const auto span = [](float low, float high) { return static_cast<uint64_t>(std::ceil(high) - std::floor(low)); };
        return span(rect->left, rect->right) * span(top, bottom);
    }
    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t row, float fraction = 0.5f) const
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(row);
        Check(rect.has_value(), "the row to hover is in view");
        return D2D1::Point2F(rect->left + 40.0f, rect->top + (rect->bottom - rect->top) * fraction);
    }
    [[nodiscard]] std::vector<uint8_t> ReadSurface()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(probe.view.DebugReadSurfaceForTest(surface), "the Tree view's surface read");
        return std::move(surface.bgraPixels);
    }
    // The picture of the same state painted whole from nothing (no region, no retained state); the next frame is incremental.
    [[nodiscard]] std::vector<uint8_t> FreshSurface()
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        probe.view.DebugDropRetainedStateForTest();
        static_cast<void>(probe.Frame());
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
        return ReadSurface();
    }
    // W5.4: whether the view asks the application's clock for anything (a hover fill that moves asks frames).
    [[nodiscard]] bool Animating() const noexcept
    {
        return probe.view.GetAnimationRequest().kind != DxUi::EmbeddedAnimationRequest::Kind::None;
    }
    // One frame 16 ms later on the application's clock: the view's tick, then its preparation (the frame's work).
    DxUi::Detail::WorkCounters FadeFrame()
    {
        clockMs += 16u;
        static_cast<void>(probe.view.AdvanceAnimation(clockMs));
        return probe.Frame();
    }
    // Frames until nothing moves (at most 2 s): the hover fills land at rest.
    void Settle()
    {
        for (size_t frame = 0u; frame < 125u && Animating(); ++frame)
            static_cast<void>(FadeFrame());
        Check(! Animating(), "the Tree's hover fills land");
    }
    uint64_t clockMs = 1'000u;
};

// A change of the Tree's hovered row alone repaints the row the pointer left and the row it entered, each clipped to the
// viewport, and nothing else: after a move from one row to another, a leave, and a move onto a row scrolled half out of view,
// the frame repaints no more pixels than those rows (snapped outward to device pixels), and its picture equals a whole fresh
// paint of the same state pixel for pixel, in the light and the dark theme. W5.4: so does every frame of the hover fill's fade
// that follows, on the host's animation clock, until it lands (the rows that fade alone, also after the host's own whole
// repaint when the pointer enters or leaves the Tree); nothing asks a frame after the landing.
__declspec(noinline) inline void TestTreeHoverRepaintsItsRows(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    for (const bool dark : {false, true})
    {
        TreeHoverView view(gpu, dark);
        const char* const themeName = dark ? "dark" : "light";
        // A bound of 0: the host's own hover change (the pointer enters or leaves the Tree) repaints the whole Tree; only the
        // picture is checked, and the count is printed. `fadePixels`: the rows whose fill fades, the bound of each later frame.
        const auto step = [&](std::string_view what, uint64_t boundPixels, uint64_t fadePixels, auto&& change)
        {
            change();
            const DxUi::Detail::WorkCounters work = view.probe.Frame();
            const std::vector<uint8_t> frame      = view.ReadSurface();
            const std::vector<uint8_t> fresh      = view.FreshSurface();
            std::cout << "  Tree hover, " << themeName << ", " << what << ": " << work.frame.pixelsPainted << " pixels repainted (bound " << boundPixels
                      << "), " << work.frame.paintRegionRects << " region rectangles, " << work.frame.paintRegionFull << " whole frames\n";
            if (boundPixels != 0u && (work.frame.paintRegionFull != 0u || work.frame.pixelsPainted == 0u || work.frame.pixelsPainted > boundPixels))
                failures.push_back(std::format("{}, {}: {} pixels repainted, {} whole frames, bound {} pixels",
                                               themeName,
                                               what,
                                               work.frame.pixelsPainted,
                                               work.frame.paintRegionFull,
                                               boundPixels));
            if (frame != fresh)
                failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", themeName, what));
            // The fade's frames until it lands.
            size_t fadeFrames     = 0u;
            uint64_t fadePixelSum = 0u, mostPixels = 0u;
            while (view.Animating() && fadeFrames < 60u)
            {
                const DxUi::Detail::WorkCounters fade = view.FadeFrame();
                ++fadeFrames;
                fadePixelSum += fade.frame.pixelsPainted;
                mostPixels = (std::max)(mostPixels, fade.frame.pixelsPainted);
                if (fade.frame.paintRegionFull != 0u || fade.frame.pixelsPainted > fadePixels)
                    failures.push_back(std::format("{}, {}, fade frame {}: {} pixels repainted, {} whole frames, bound {} pixels",
                                                   themeName,
                                                   what,
                                                   fadeFrames,
                                                   fade.frame.pixelsPainted,
                                                   fade.frame.paintRegionFull,
                                                   fadePixels));
                const std::vector<uint8_t> fadeFrame = view.ReadSurface();
                if (fadeFrame != view.FreshSurface())
                    failures.push_back(std::format("{}, {}, fade frame {}: the frame differs from a whole fresh paint", themeName, what, fadeFrames));
            }
            std::cout << "    then " << fadeFrames << " fade frames on the host's clock, " << fadePixelSum << " pixels repainted (at most " << mostPixels
                      << " in one, bound " << fadePixels << ")\n";
            if (fadeFrames == 0u)
                failures.push_back(std::format("{}, {}: the hover fill does not fade", themeName, what));
            if (view.Animating())
                failures.push_back(std::format("{}, {}: the Tree still asks frames after its fade", themeName, what));
        };
        size_t visibleRows = 0u;
        while (view.tree->GetVisibleItemHitRect(visibleRows))
            ++visibleRows;
        std::cout << "  Tree hover, " << themeName << ": " << visibleRows << " rows in view at 1280x720\n";
        Check(visibleRows >= 36u, "the Tree shows at least 36 rows");
        step("the pointer enters the Tree onto row 10", 0u, view.RowPixels(10u), [&] { view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u)); });
        step("row 10 to row 11", view.RowPixels(10u) + view.RowPixels(11u), view.RowPixels(10u) + view.RowPixels(11u), [&] {
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u));
        });
        step("row 11 to row 30", view.RowPixels(11u) + view.RowPixels(30u), view.RowPixels(11u) + view.RowPixels(30u), [&] {
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(30u));
        });
        // The pointer leaves row 30 for the Tree's top inset, over the Tree and over no row.
        step("row 30 left for no row", view.RowPixels(30u), view.RowPixels(30u), [&] { view.Pointer(DxUi::PointerAction::Move, D2D1::Point2F(40.0f, 1.0f)); });
        step("no row to row 5", view.RowPixels(5u), view.RowPixels(5u), [&] { view.Pointer(DxUi::PointerAction::Move, view.RowPoint(5u)); });
        step("the pointer leaves the Tree from row 5", 0u, view.RowPixels(5u), [&] { view.Pointer(DxUi::PointerAction::Leave, D2D1::Point2F(-1.0f, -1.0f)); });
        step("the pointer enters the Tree onto row 3", 0u, view.RowPixels(3u), [&] { view.Pointer(DxUi::PointerAction::Move, view.RowPoint(3u)); });
        // The first row scrolled half out of view: the hover onto it, and back off it, repaint inside the viewport only.
        view.tree->DebugSetVerticalScrollOffset(10.0);
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FreshSurface());
        step("row 3 to row 0, half out of view", view.RowPixels(3u) + view.RowPixels(0u), view.RowPixels(3u) + view.RowPixels(0u), [&] {
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(0u, 0.75f));
        });
        step("row 0, half out of view, to row 1", view.RowPixels(0u) + view.RowPixels(1u), view.RowPixels(0u) + view.RowPixels(1u), [&] {
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(1u));
        });
        step("row 1 to row 0, half out of view", view.RowPixels(0u) + view.RowPixels(1u), view.RowPixels(0u) + view.RowPixels(1u), [&] {
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(0u, 0.75f));
        });
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "a change of the Tree's hovered row repaints its two rows alone, inside the viewport, as a fresh paint draws them");
    std::cout << "PASS a change of the Tree's hovered row repaints the row left and the row entered alone, clipped to the viewport, "
                 "equal to a fresh paint, on every frame of its fade (light, dark)\n";
}

// W5.4: the pointer crosses six rows in six frames (one row per frame at 60 Hz). Each change fades the fill of the row left out
// and of the row entered in, each in a slot of the Tree's motion block: no more rows fade at once than its slots (four), the
// frames and the moves allocate nothing once warm, every frame equals a fresh paint of its instant, and the crossing ends
// with every row at its resting look and no tick.
__declspec(noinline) inline void TestTreeHoverFadeCrossesRowsInSlots(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kSlots  = 4u;
    TreeHoverView view(gpu, false);
    size_t firstMoveAllocations = 0u; // the first move of a crossing's, apart
    const auto cross            = [&](size_t from, bool count, size_t& most, size_t& moveAllocations, size_t& frameAllocations)
    {
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(from));
        view.Settle();
        for (size_t row = from + 1u; row <= from + 6u; ++row)
        {
            allocations      = 0u;
            countAllocations = count;
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(row));
            countAllocations = false;
            (row == from + 1u ? firstMoveAllocations : moveAllocations) += allocations;
            allocations      = 0u;
            countAllocations = count;
            static_cast<void>(view.FadeFrame());
            countAllocations = false;
            frameAllocations += allocations;
            most = (std::max)(most, view.tree->DebugGetFadingHoverRowCount());
            Check(view.ReadSurface() == view.FreshSurface(), "W5.4: a frame of the crossing equals a fresh paint of its instant");
        }
    };
    // Warm: one crossing and its landing (the motion block, the transition brushes, the text layouts of the rows).
    size_t most = 0u, moveAllocations = 0u, frameAllocations = 0u;
    cross(10u, false, most, moveAllocations, frameAllocations);
    view.Settle();
    most                 = 0u;
    firstMoveAllocations = 0u;
    cross(10u, true, most, moveAllocations, frameAllocations);
    std::cout << "  Tree hover crossing six rows in six frames: at most " << most << " rows fading at once (" << kSlots << " slots), " << firstMoveAllocations
              << " C++ allocations in the first move, " << moveAllocations << " in the five others, " << frameAllocations << " in the frames\n";
    Check(most >= 2u, "W5.4: the crossing leaves rows fading");
    Check(most <= kSlots, "W5.4: no more rows fade at once than the Tree's hover slots");
    Check(frameAllocations == 0u, "W5.4: the crossing's frames allocate nothing once warm");
#if _ITERATOR_DEBUG_LEVEL == 0 && ! defined(__SANITIZE_ADDRESS__)
    // A move reads the rows it concerns into a record whose strings, in Debug and sanitizer builds, each allocate a
    // checked-iterator proxy: the moves' clause holds where the library adds no proxies. The crossing starts from rest, whose
    // motion block went at the landing: its first move allocates the block once, and no move after it allocates.
    Check(firstMoveAllocations <= 1u && moveAllocations == 0u, "W5.4: the crossing's moves allocate only the motion block, once, when warm");
#endif
    view.Settle();
    Check(view.tree->DebugGetFadingHoverRowCount() == 0u, "W5.4: once the crossing has landed no row fades");
    Check(view.ReadSurface() == view.FreshSurface(), "W5.4: every row shows its resting look");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t frame = 0u; frame < 10u; ++frame)
        static_cast<void>(view.FadeFrame());
    Check(DxUi::Detail::Work().frame.tickCalls == ticks, "W5.4: nothing ticks once the crossing has landed");
    std::cout << "PASS W5.4 a pointer crossing six rows in six frames fades at most four rows at once, allocates nothing in its frames (its motion block at "
                 "its first move) and lands with no tick\n";
}

// W5.4: what a selection, a scroll and a model change do to a hover fill in flight. The fill under a selected row is not
// drawn (the selection is) and keeps moving on the host's clock; the row unselected again shows the fill the fade has reached
// then. A scroll moves the fading rows with their items and their fades go on, each frame repainting those rows at their new
// places. A model change that moves the rows lands the fill fading in (the hovered row is kept by its index and may now show
// another item) and the fills fading out go on with their items at their new rows. Every frame equals a fresh paint of its
// instant, in the light and the dark theme.
__declspec(noinline) inline void TestTreeHoverFadeUnderSelectionScrollAndModelChange(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    for (const bool dark : {false, true})
    {
        TreeHoverView view(gpu, dark);
        const char* const themeName = dark ? "dark" : "light";
        const auto parity           = [&](std::string_view what)
        {
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", themeName, what));
        };
        const auto moving = [&](uint64_t itemId)
        {
            const std::optional<float> fill = view.tree->DebugGetHoverFillProgress(itemId);
            return fill.has_value() && *fill > 0.0f && *fill < 1.0f;
        };
        const auto frames = [&](std::string_view what, size_t count, uint64_t boundPixels)
        {
            for (size_t frame = 0u; frame < count; ++frame)
            {
                const DxUi::Detail::WorkCounters work = view.FadeFrame();
                if (boundPixels != 0u && (work.frame.paintRegionFull != 0u || work.frame.pixelsPainted > boundPixels))
                    failures.push_back(std::format("{}, {}, frame {}: {} pixels repainted, {} whole frames, bound {} pixels",
                                                   themeName,
                                                   what,
                                                   frame,
                                                   work.frame.pixelsPainted,
                                                   work.frame.paintRegionFull,
                                                   boundPixels));
                parity(what);
            }
        };
        const auto settled = [&](std::string_view what)
        {
            view.Settle();
            parity(what);
            if (view.tree->DebugGetFadingHoverRowCount() != 0u || view.Animating())
                failures.push_back(std::format("{}, {}: a fill still moves after the landing", themeName, what));
        };

        // Selection: row 11 (item 12) fades in, is selected mid-fade, then unselected mid-fade.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(11u));
        frames("row 10 to row 11", 3u, 0u);
        if (! moving(12u))
            failures.push_back(std::format("{}: the hover fill of row 11 is in flight before the selection", themeName));
        view.tree->SetSelectedItemId(12u);
        frames("row 11 selected mid-fade", 2u, 0u);
        view.tree->SetSelectedItemId(30u);
        static_cast<void>(view.probe.Frame());
        parity("row 11 unselected mid-fade");
        if (! moving(12u))
            failures.push_back(std::format("{}: row 11 unselected mid-fade shows its fill in flight", themeName));
        settled("the selection's fade landed");
        // The selection cleared in a step of its own, its look landed before the scroll's frames are measured (W5.4: a
        // selection change moves its row's look).
        view.tree->SetSelectedItemId(std::nullopt);
        static_cast<void>(view.probe.Frame());
        view.Settle();

        // Scroll: row 11 to row 12, then the view scrolls two rows mid-fade; the fades go on with items 12 and 13.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(12u));
        frames("row 11 to row 12", 2u, view.RowPixels(11u) + view.RowPixels(12u));
        view.tree->DebugSetVerticalScrollOffset(40.0);
        static_cast<void>(view.probe.Frame());
        parity("scrolled two rows mid-fade");
        if (! moving(12u) || ! moving(13u))
            failures.push_back(std::format("{}: a scroll keeps the fades of items 12 and 13 in flight", themeName));
        frames("the fades after the scroll", 3u, view.RowPixels(11u) + view.RowPixels(12u));
        settled("the scroll's fades landed");
        view.tree->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());

        // Model change: row 12 to row 13 (item 13 fades out, item 14 in), then two rows inserted above every item mid-fade: item
        // 13 goes on fading out at row 14, the hovered row 13 now shows item 12 at rest.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(12u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(13u));
        frames("row 12 to row 13", 2u, view.RowPixels(12u) + view.RowPixels(13u));
        view.model.insertedAbove = 2u;
        view.tree->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
        parity("two rows inserted above mid-fade");
        if (! moving(13u) || view.tree->DebugGetHoverFillProgress(14u).has_value())
            failures.push_back(std::format("{}: a model change lands the fill fading in and keeps the fill fading out", themeName));
        frames("the fade after the model change", 3u, view.RowPixels(14u));
        settled("the model change's fade landed");
        view.model.insertedAbove = 0u;
        view.tree->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a selection, a scroll and a model change under a Tree hover fade draw what a fresh paint draws");
    std::cout << "PASS W5.4 a Tree hover fade under a selection, a scroll and a model change (light, dark)\n";
}

// W5.4: a selection change moves the look of each row whose selection changed (spring.micro). Its first frame repaints the
// whole Tree, as a selection change did before; every later frame of the fade repaints no more pixels than the rows whose
// look moves and equals a fresh whole paint of the same instant, in the light and the dark theme, and nothing asks a frame
// after the landing. In High Contrast the change lands at once: one frame, no tick after it.
__declspec(noinline) inline void TestTreeSelectionFadeRepaintsItsRows(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    for (const bool dark : {false, true})
    {
        TreeHoverView view(gpu, dark);
        const char* const themeName = dark ? "dark" : "light";
        // `rows`: the rows whose look moves (each item is its row: the view is not scrolled), the bound of each later frame.
        const auto step = [&](std::string_view what, std::initializer_list<size_t> rows, std::optional<uint64_t> itemId)
        {
            view.tree->SetSelectedItemId(itemId);
            const DxUi::Detail::WorkCounters first = view.probe.Frame();
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, {}: the first frame differs from a whole fresh paint", themeName, what));
            uint64_t fadePixels = 0u;
            for (const size_t row : rows)
                fadePixels += view.RowPixels(row);
            size_t fadeFrames     = 0u;
            uint64_t fadePixelSum = 0u, mostPixels = 0u;
            while (view.Animating() && fadeFrames < 60u)
            {
                const DxUi::Detail::WorkCounters fade = view.FadeFrame();
                ++fadeFrames;
                fadePixelSum += fade.frame.pixelsPainted;
                mostPixels = (std::max)(mostPixels, fade.frame.pixelsPainted);
                if (fade.frame.paintRegionFull != 0u || fade.frame.pixelsPainted > fadePixels)
                    failures.push_back(std::format("{}, {}, fade frame {}: {} pixels repainted, {} whole frames, bound {} pixels",
                                                   themeName,
                                                   what,
                                                   fadeFrames,
                                                   fade.frame.pixelsPainted,
                                                   fade.frame.paintRegionFull,
                                                   fadePixels));
                if (view.ReadSurface() != view.FreshSurface())
                    failures.push_back(std::format("{}, {}, fade frame {}: the frame differs from a whole fresh paint", themeName, what, fadeFrames));
            }
            std::cout << "  Tree selection, " << themeName << ", " << what << ": first frame " << first.frame.pixelsPainted << " pixels ("
                      << first.frame.paintRegionFull << " whole), then " << fadeFrames << " fade frames on the host's clock, " << fadePixelSum
                      << " pixels repainted (at most " << mostPixels << " in one, bound " << fadePixels << ")\n";
            if (fadeFrames == 0u)
                failures.push_back(std::format("{}, {}: the selection look does not move", themeName, what));
            if (view.Animating() || view.tree->DebugGetFadingSelectionRowCount() != 0u)
                failures.push_back(std::format("{}, {}: the Tree still asks frames after its fade", themeName, what));
        };
        step("row 10 selected", {10u}, 11u);
        step("row 10 to row 11", {10u, 11u}, 12u);
        step("row 11 to row 30", {11u, 30u}, 31u);
        step("the selection cleared", {30u}, std::nullopt);
    }
    // High Contrast: a selected row uses system colours, and a colour between two of them is none: the change lands at once.
    {
        TreeHoverView view(gpu, false);
        DxUi::ThemePalette theme = IncrementalParity::ParityTheme(false);
        theme.reducedMotion      = false;
        theme.highContrast       = true;
        view.probe.view.Controls().SetTheme(theme);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (const std::optional<uint64_t> itemId : {std::optional<uint64_t>(6u), std::optional<uint64_t>(7u), std::optional<uint64_t>()})
        {
            view.tree->SetSelectedItemId(itemId);
            if (view.tree->DebugGetFadingSelectionRowCount() != 0u)
                failures.push_back("high contrast: a selection change moves a look");
            static_cast<void>(view.probe.Frame());
            if (view.Animating())
                failures.push_back("high contrast: the Tree asks a frame after the selection change's frame");
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back("high contrast: the selection change's frame differs from a whole fresh paint");
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(),
          "W5.4: a Tree selection fade repaints its rows alone after its first frame, as a fresh paint draws them; High Contrast lands at once");
    std::cout << "PASS W5.4 a Tree selection change moves its rows' looks, each later frame repainting those rows alone, equal to a fresh paint "
                 "(light, dark); in High Contrast it lands at once\n";
}

// W5.4: a held arrow key moves the selection one row per repeat. Eight repeats, one per frame at 60 Hz: no more rows' looks
// move at once than the Tree's selection slots (four), the frames allocate nothing once warm, every frame equals a fresh paint
// of its instant, and the run ends with every row at its resting look and no tick.
__declspec(noinline) inline void TestTreeSelectionFadeUnderHeldArrowKey(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    constexpr size_t kSlots  = 4u;
    TreeHoverView view(gpu, false);
    view.probe.view.Controls().SetFocusControl(view.tree, false);
    const auto hold = [&](uint64_t fromItem, bool count, size_t& most, size_t& frameAllocations)
    {
        view.tree->SetSelectedItemId(fromItem);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (size_t repeat = 0u; repeat < 8u; ++repeat)
        {
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true));
            allocations      = 0u;
            countAllocations = count;
            static_cast<void>(view.FadeFrame());
            countAllocations = false;
            frameAllocations += allocations;
            most = (std::max)(most, view.tree->DebugGetFadingSelectionRowCount());
            Check(view.ReadSurface() == view.FreshSurface(), "W5.4: a frame of the held key equals a fresh paint of its instant");
        }
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false));
    };
    // Warm: one run and its landing (the motion block, the transition brushes, the text layouts of the rows).
    size_t most = 0u, frameAllocations = 0u;
    hold(11u, false, most, frameAllocations);
    view.Settle();
    most = 0u;
    hold(11u, true, most, frameAllocations);
    std::cout << "  Tree selection under a held arrow key, eight repeats in eight frames: at most " << most << " rows' looks moving at once (" << kSlots
              << " slots), " << frameAllocations << " C++ allocations in the frames\n";
    Check(view.tree->GetSelectedItemId() == std::optional<uint64_t>(19u), "W5.4: eight repeats move the selection eight rows");
    Check(most >= 2u, "W5.4: the held key leaves rows' looks moving");
    Check(most <= kSlots, "W5.4: no more rows' looks move at once than the Tree's selection slots");
    Check(frameAllocations == 0u, "W5.4: the held key's frames allocate nothing once warm");
    view.Settle();
    Check(view.tree->DebugGetFadingSelectionRowCount() == 0u, "W5.4: once the held key's looks have landed no row's look moves");
    Check(view.ReadSurface() == view.FreshSurface(), "W5.4: every row shows its resting look");
    const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t frame = 0u; frame < 10u; ++frame)
        static_cast<void>(view.FadeFrame());
    Check(DxUi::Detail::Work().frame.tickCalls == ticks, "W5.4: nothing ticks once the held key's looks have landed");
    std::cout << "PASS W5.4 a held arrow key over eight rows moves at most four rows' looks at once, allocates nothing in its frames and lands "
                 "with no tick\n";
}

// W5.4: the selection's look composed with the hover, and what a range, a scroll and a model change do to a look in flight.
// A hovered row that is clicked while its hover fill fades in moves from its unselected look (its hover fill where it stands)
// to its selected look, both moving. A range of more rows than slots (Shift+End) lands at once for every row; a change of a
// few rows moves each. A scroll moves the moving looks with their items, which go on. A change the model publishes lands every
// look. Every frame equals a fresh paint of its instant, in the light and the dark theme, and each end is the resting look.
__declspec(noinline) inline void TestTreeSelectionFadeUnderHoverRangeScrollAndModelChange(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    for (const bool dark : {false, true})
    {
        TreeHoverView view(gpu, dark);
        const char* const themeName = dark ? "dark" : "light";
        const auto parity           = [&](std::string_view what)
        {
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, {}: the frame differs from a whole fresh paint", themeName, what));
        };
        const auto moving = [](std::optional<float> progress) { return progress.has_value() && *progress > 0.0f && *progress < 1.0f; };
        const auto frames = [&](std::string_view what, size_t count)
        {
            for (size_t frame = 0u; frame < count; ++frame)
            {
                static_cast<void>(view.FadeFrame());
                parity(what);
            }
        };
        const auto settled = [&](std::string_view what)
        {
            view.Settle();
            parity(what);
            if (view.tree->DebugGetFadingSelectionRowCount() != 0u || view.Animating())
                failures.push_back(std::format("{}, {}: a look still moves after the landing", themeName, what));
        };

        // A hovered row clicked while its hover fill fades in: both move, each frame equals a fresh paint, both land.
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(9u));
        view.Settle();
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(10u));
        frames("row 9 to row 10", 2u);
        view.Pointer(DxUi::PointerAction::Down, view.RowPoint(10u));
        view.Pointer(DxUi::PointerAction::Up, view.RowPoint(10u));
        static_cast<void>(view.probe.Frame());
        parity("the hovered row 10 clicked");
        frames("the hovered row 10 clicked", 2u);
        if (! moving(view.tree->DebugGetHoverFillProgress(11u)) || ! moving(view.tree->DebugGetSelectionProgress(11u)))
            failures.push_back(std::format("{}: the clicked row's hover fill and selection look both move", themeName));
        settled("the clicked row's looks landed");
        if (view.tree->GetSelectedItemId() != std::optional<uint64_t>(11u))
            failures.push_back(std::format("{}: the click selects row 10", themeName));

        // A range of more rows than slots lands at once; a change of a few rows moves each.
        view.tree->SetMultiSelectEnabled(true);
        static_cast<void>(view.probe.Frame());
        view.probe.view.Controls().SetFocusControl(view.tree, false);
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_SHIFT));
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_SHIFT));
        if (view.tree->DebugGetFadingSelectionRowCount() != 1u || ! view.tree->IsItemSelected(12u))
            failures.push_back(std::format("{}: Shift+Down adds one row, whose look moves", themeName));
        static_cast<void>(view.probe.Frame());
        frames("Shift+Down", 2u);
        settled("Shift+Down landed");
        static_cast<void>(view.probe.view.DispatchKey(VK_END, true, MK_SHIFT));
        static_cast<void>(view.probe.view.DispatchKey(VK_END, false, MK_SHIFT));
        if (view.tree->DebugGetFadingSelectionRowCount() != 0u || view.tree->GetSelectedItemIds().size() < 10u)
            failures.push_back(std::format("{}: Shift+End selects many rows at once, every look at rest", themeName));
        static_cast<void>(view.probe.Frame());
        if (view.Animating())
            failures.push_back(std::format("{}: a range of more rows than slots asks a frame after its own", themeName));
        parity("Shift+End");
        const std::array<uint64_t, 3u> few{11u, 12u, 14u};
        view.tree->SetSelectedItemIds(few);
        static_cast<void>(view.probe.Frame());
        if (view.tree->DebugGetFadingSelectionRowCount() != 0u)
            failures.push_back(std::format("{}: a set that unselects more rows than slots lands at once", themeName));
        // The set above scrolled its last row to the top of the view; back to the top, so that the three rows the next set
        // changes are in view (a row out of view takes no look).
        view.tree->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());
        const std::array<uint64_t, 2u> swap{11u, 13u};
        view.tree->SetSelectedItemIds(swap);
        if (view.tree->DebugGetFadingSelectionRowCount() != 3u)
            failures.push_back(std::format("{}: a set that changes three rows moves three looks", themeName));
        static_cast<void>(view.probe.Frame());
        frames("three rows' looks", 3u);
        settled("three rows' looks landed");
        view.tree->SetMultiSelectEnabled(false);
        static_cast<void>(view.probe.Frame());

        // A scroll under a look in flight: the looks go on with their items at their new rows.
        view.tree->SetSelectedItemId(13u);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.tree->SetSelectedItemId(14u);
        static_cast<void>(view.probe.Frame());
        frames("item 13 to item 14", 2u);
        view.tree->DebugSetVerticalScrollOffset(40.0);
        static_cast<void>(view.probe.Frame());
        parity("scrolled two rows mid-look");
        if (! moving(view.tree->DebugGetSelectionProgress(13u)) || ! moving(view.tree->DebugGetSelectionProgress(14u)))
            failures.push_back(std::format("{}: a scroll keeps the looks of items 13 and 14 in flight", themeName));
        frames("the looks after the scroll", 3u);
        settled("the scroll's looks landed");
        view.tree->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());

        // A model change under a look in flight: every look lands, the rows show their resting looks at their new places.
        view.tree->SetSelectedItemId(16u);
        static_cast<void>(view.probe.Frame());
        frames("item 14 to item 16", 2u);
        view.model.insertedAbove = 2u;
        view.tree->NotifyDataChanged();
        if (view.tree->DebugGetFadingSelectionRowCount() != 0u)
            failures.push_back(std::format("{}: a model change lands every selection look", themeName));
        static_cast<void>(view.probe.Frame());
        parity("two rows inserted above mid-look");
        settled("the model change's looks landed");
        view.model.insertedAbove = 0u;
        view.tree->NotifyDataChanged();
        static_cast<void>(view.probe.Frame());
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a Tree selection look under a hover, a range, a scroll and a model change draws what a fresh paint draws");
    std::cout << "PASS W5.4 a Tree selection look with a hover in flight, under a range, a scroll and a model change (light, dark)\n";
}

// W5.4: the C++ allocations one selection change makes, and those of them the selection fade makes: each block's call stack is
// read when it is allocated (into storage made before, so the hook allocates nothing) and named after the change; a stack
// through Tree::CaptureSelectionBefore or Tree::MoveSelectionLooks is the fade's. The selection's own work (the ids it
// collects, the delegate's reports, the accessibility refresh) is counted beside it, not as the fade's.
struct SelectionChangeStacks
{
    static constexpr size_t kStacks = 256u, kFrames = 24u;
    std::array<std::array<void*, kFrames>, kStacks> frames{};
    std::array<USHORT, kStacks> depth{};
    size_t seen = 0u;
};
inline thread_local SelectionChangeStacks* g_selectionChangeStacks = nullptr;
inline void CaptureSelectionChangeStack(size_t /*bytes*/)
{
    SelectionChangeStacks* const stacks = g_selectionChangeStacks;
    if (! stacks)
        return;
    if (stacks->seen < SelectionChangeStacks::kStacks)
        stacks->depth[stacks->seen] =
            CaptureStackBackTrace(2u, static_cast<DWORD>(SelectionChangeStacks::kFrames), stacks->frames[stacks->seen].data(), nullptr);
    ++stacks->seen;
}
struct SelectionChangeAllocations
{
    size_t count  = 0u; // every C++ allocation of the change
    size_t bytes  = 0u; // the bytes they asked for
    size_t fade   = 0u; // those whose stack goes through the selection fade's capture or comparison, the motion block aside
    size_t block  = 0u; // the Tree's motion block, made by the first change that moves while nothing else moves (freed at rest)
    size_t unread = 0u; // allocations past the stacks kept (not named)
};
template <typename Change> [[nodiscard]] SelectionChangeAllocations MeasureSelectionChange(Change&& change)
{
    const auto stacks = std::make_unique<SelectionChangeStacks>();
    SelectionChangeAllocations made;
    const auto wasObserver   = std::exchange(liveBlockObserver, &CaptureSelectionChangeStack);
    const bool wasLive       = std::exchange(countLiveBytes, true);
    g_selectionChangeStacks  = stacks.get();
    const size_t countBefore = allocations;
    const size_t bytesBefore = allocationBytes;
    const bool wasCounting   = std::exchange(countAllocations, true);
    change();
    countAllocations              = wasCounting;
    made.count                    = allocations - countBefore;
    made.bytes                    = allocationBytes - bytesBefore;
    g_selectionChangeStacks       = nullptr;
    countLiveBytes                = wasLive;
    liveBlockObserver             = wasObserver;
    static const bool initialized = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    static_cast<void>(initialized);
    made.unread = stacks->seen > SelectionChangeStacks::kStacks ? stacks->seen - SelectionChangeStacks::kStacks : 0u;
    for (size_t stack = 0u; stack < (std::min)(stacks->seen, SelectionChangeStacks::kStacks); ++stack)
    {
        bool fade = false, block = false;
        for (USHORT index = 0u; index < stacks->depth[stack] && ! fade; ++index)
        {
            alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 256u> buffer{};
            auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen   = 255u;
            DWORD64 displacement = 0u;
            if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stacks->frames[stack][index]), &displacement, symbol))
            {
                const std::string_view name(symbol->Name);
                block = block || name.find("EnsureMotion") != std::string_view::npos;
                fade  = name.find("CaptureSelectionBefore") != std::string_view::npos || name.find("MoveSelectionLooks") != std::string_view::npos;
            }
        }
        made.block += fade && block ? 1u : 0u;
        made.fade += fade && ! block ? 1u : 0u;
    }
    return made;
}

// W5.4: a selection change compares the rows in view, never the whole selection. With a multiple selection of 100,000 rows
// (the rows in view among them), Shift+Down that adds one row in view and a Ctrl+click that removes one each move exactly one
// row's look, and the fade makes no C++ allocation at the change (the change's own allocations are printed beside it). A
// selection of ten rows out of view replaced by a click on a row in view moves the clicked row's look in (the change counts
// the rows in view: one). Select all lands at once, whatever the rows in view, with no allocation for the fade.
__declspec(noinline) inline void TestTreeSelectionChangeComparesTheRowsInView(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    const auto moving = [](std::optional<float> progress) { return progress.has_value() && *progress > 0.0f && *progress < 1.0f; };
    const auto print  = [](std::string_view what, const SelectionChangeAllocations& made)
    {
        std::cout << "  Tree selection, " << what << ": " << made.count << " C++ allocations of " << made.bytes << " bytes at the change, " << made.fade
                  << " of them the fade's, " << made.block << " the motion block (" << made.unread << " not named)\n";
    };
    {
        // 200,000 rows; rows 0 to 99,999 (ids 1 to 100,000) selected as one range from the anchor on row 0, then the view
        // scrolled so that the range's last row stands in its middle.
        TreeHoverView view(gpu, false, 200'000u);
        view.tree->SetMultiSelectEnabled(true);
        static_cast<void>(view.probe.Frame());
        view.probe.view.Controls().SetFocusControl(view.tree, false);
        view.tree->SetSelectedItemId(1u);
        view.tree->SetFocusedItemId(99'999u);
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_SHIFT));
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_SHIFT));
        Check(view.tree->GetSelectedItemIds().size() == 100'000u, "W5.4: the range selects 100,000 rows");
        view.tree->DebugSetVerticalScrollOffset((99'999.0 - 15.0) * 20.0);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        // Warm (the transition brushes, the rows' text), the anchor kept on row 0: Shift+Down, then Shift+Up, each landed.
        for (const UINT key : {static_cast<UINT>(VK_DOWN), static_cast<UINT>(VK_UP)})
        {
            static_cast<void>(view.probe.view.DispatchKey(key, true, MK_SHIFT));
            static_cast<void>(view.probe.view.DispatchKey(key, false, MK_SHIFT));
            static_cast<void>(view.probe.Frame());
            view.Settle();
        }
        Check(view.tree->GetSelectedItemIds().size() == 100'000u && view.tree->GetFocusedItemId() == std::optional<uint64_t>(100'000u),
              "W5.4: the warming keys leave the 100,000 rows selected and the range's last row focused");

        // Shift+Down from the range's last row: one row in view joins. The pointer enters a row first: its hover fade holds the
        // Tree's motion block, so what the change allocates is its own (as under a held key, where the block lives on).
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(99'992u));
        const SelectionChangeAllocations extend = MeasureSelectionChange([&] { static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true, MK_SHIFT)); });
        static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false, MK_SHIFT));
        print("Shift+Down adding one row in view to 100,000", extend);
        if (view.tree->GetSelectedItemIds().size() != 100'001u || ! view.tree->IsItemSelected(100'001u))
            failures.push_back("Shift+Down extends the range of 100,000 rows by the next row");
        if (view.tree->DebugGetFadingSelectionRowCount() != 1u)
            failures.push_back(std::format("Shift+Down on 100,000 rows: {} rows' looks move, not 1", view.tree->DebugGetFadingSelectionRowCount()));
        if (extend.fade != 0u || extend.unread != 0u)
            failures.push_back(std::format("Shift+Down on 100,000 rows: the fade makes {} allocations ({} not named)", extend.fade, extend.unread));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.tree->DebugGetSelectionProgress(100'001u)))
            failures.push_back(std::format("Shift+Down on 100,000 rows: the joining row's look moves in (at {})",
                                           view.tree->DebugGetSelectionProgress(100'001u).value_or(-1.0f)));
        view.Settle();

        // Ctrl+click on a selected row in view: it leaves the selection (the pointer's hover fade holds the motion block).
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(99'995u));
        const SelectionChangeAllocations toggle = MeasureSelectionChange([&]
        {
            view.Pointer(DxUi::PointerAction::Down, view.RowPoint(99'995u), MK_CONTROL);
            view.Pointer(DxUi::PointerAction::Up, view.RowPoint(99'995u), MK_CONTROL);
        });
        print("Ctrl+click removing one row in view from 100,001", toggle);
        if (view.tree->IsItemSelected(99'996u) || view.tree->GetSelectedItemIds().size() != 100'000u)
            failures.push_back("the Ctrl+click removes its row from the selection");
        if (view.tree->DebugGetFadingSelectionRowCount() != 1u)
            failures.push_back(std::format("Ctrl+click on 100,001 rows: {} rows' looks move, not 1", view.tree->DebugGetFadingSelectionRowCount()));
        if (toggle.fade != 0u || toggle.unread != 0u)
            failures.push_back(std::format("Ctrl+click on 100,001 rows: the fade makes {} allocations ({} not named)", toggle.fade, toggle.unread));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.tree->DebugGetSelectionProgress(99'996u)))
            failures.push_back(
                std::format("Ctrl+click on 100,001 rows: the row's look moves out (at {})", view.tree->DebugGetSelectionProgress(99'996u).value_or(-1.0f)));
        view.Settle();
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("100,000 rows: the landed looks differ from a whole fresh paint");
    }
    {
        // Ten rows selected out of view, replaced by a click on row 10 in view.
        TreeHoverView view(gpu, false);
        view.tree->SetMultiSelectEnabled(true);
        static_cast<void>(view.probe.Frame());
        const std::array<uint64_t, 10u> outOfView{151u, 152u, 153u, 154u, 155u, 156u, 157u, 158u, 159u, 160u};
        view.tree->SetSelectedItemIds(outOfView);
        view.tree->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.Pointer(DxUi::PointerAction::Down, view.RowPoint(10u));
        view.Pointer(DxUi::PointerAction::Up, view.RowPoint(10u));
        const size_t fading = view.tree->DebugGetFadingSelectionRowCount();
        std::cout << "  Tree selection, ten rows out of view replaced by a click on a row in view: " << fading << " rows' looks move\n";
        if (view.tree->GetSelectedItemIds() != std::vector<uint64_t>{11u})
            failures.push_back("the click selects row 10 alone");
        if (fading != 1u)
            failures.push_back(std::format("ten rows out of view replaced by a click: {} rows' looks move, not the clicked row's alone", fading));
        static_cast<void>(view.probe.Frame());
        static_cast<void>(view.FadeFrame());
        static_cast<void>(view.FadeFrame());
        if (! moving(view.tree->DebugGetSelectionProgress(11u)))
            failures.push_back("ten rows out of view replaced by a click: the clicked row's look moves in");
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("ten rows out of view replaced by a click: a frame of the fade differs from a whole fresh paint");
        view.Settle();

        // Select all, the selection holding every row but two in view: lands at once.
        std::vector<uint64_t> allButTwo;
        for (uint64_t itemId = 1u; itemId <= 200u; ++itemId)
            if (itemId != 12u && itemId != 13u)
                allButTwo.push_back(itemId);
        view.tree->SetSelectedItemIds(allButTwo);
        view.tree->DebugSetVerticalScrollOffset(0.0);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        view.probe.view.Controls().SetFocusControl(view.tree, false);
        static_cast<void>(view.probe.Frame());
        const SelectionChangeAllocations all = MeasureSelectionChange([&] { static_cast<void>(view.probe.view.DispatchKey('A', true, MK_CONTROL)); });
        static_cast<void>(view.probe.view.DispatchKey('A', false, MK_CONTROL));
        print("select all, two rows in view joining", all);
        if (view.tree->GetSelectedItemIds().size() != 200u)
            failures.push_back("Ctrl+A selects every row");
        if (view.tree->DebugGetFadingSelectionRowCount() != 0u)
            failures.push_back(std::format("select all: {} rows' looks move; every look lands at once", view.tree->DebugGetFadingSelectionRowCount()));
        if (all.fade != 0u || all.unread != 0u)
            failures.push_back(std::format("select all: the fade makes {} allocations ({} not named)", all.fade, all.unread));
        static_cast<void>(view.probe.Frame());
        if (view.Animating())
            failures.push_back("select all asks a frame after its own");
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("select all: the frame differs from a whole fresh paint");
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a Tree selection change compares the rows in view, without an allocation for the fade");
    std::cout << "PASS W5.4 a Tree selection change compares the rows in view: one look for one row of 100,000, none allocated for the fade; "
                 "a click among a selection out of view fades its row; select all lands at once\n";
}

// W5.4: an arrow key at the last row in view reveals and selects the next row (the view scrolls): the change compares the rows
// in view after the scroll with those recorded before it (the rows around the view, one more on each side), so the row that
// leaves the selection moves its look out and the row that joins moves its look in, with a single and with a multiple
// selection, and every frame, the change's included, equals a fresh whole paint. A view taller than the record (more than
// 128 rows around it) lands each change at once.
__declspec(noinline) inline void TestTreeSelectionChangeThatScrolls(GraphicsFixture& gpu)
{
    const RegionsSwitch regions(true);
    const bool previousVerify = DxUi::Detail::GetPaintRegionVerificationForTest();
    DxUi::Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerify = wil::scope_exit([previousVerify]() noexcept { DxUi::Detail::SetPaintRegionVerificationForTest(previousVerify); });
    std::vector<std::string> failures;
    const auto moving = [](std::optional<float> progress) { return progress.has_value() && *progress > 0.0f && *progress < 1.0f; };
    for (const bool multi : {false, true})
    {
        const char* const mode = multi ? "multiple" : "single";
        TreeHoverView view(gpu, false);
        view.tree->SetMultiSelectEnabled(multi);
        static_cast<void>(view.probe.Frame());
        view.probe.view.Controls().SetFocusControl(view.tree, false);
        // Row 34 (item 35) is the last row wholly in view; row 35 is cut by the viewport's bottom.
        view.tree->SetSelectedItemId(35u);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        for (size_t press = 0u; press < 3u; ++press)
        {
            const double scrollBefore = view.tree->DebugGetVerticalScrollOffsetDip();
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, true));
            static_cast<void>(view.probe.view.DispatchKey(VK_DOWN, false));
            const uint64_t joined = 36u + press;
            const size_t fading   = view.tree->DebugGetFadingSelectionRowCount();
            std::cout << "  Tree selection, " << mode << ", Down at the last row in view (scroll " << scrollBefore << " to "
                      << view.tree->DebugGetVerticalScrollOffsetDip() << " DIP): " << fading << " rows' looks move\n";
            if (view.tree->GetSelectedItemId() != std::optional<uint64_t>(joined) || view.tree->DebugGetVerticalScrollOffsetDip() <= scrollBefore)
                failures.push_back(std::format("{}, press {}: Down reveals and selects the next row", mode, press));
            if (fading != 2u)
                failures.push_back(std::format("{}, press {}: {} rows' looks move, not the two that changed", mode, press, fading));
            static_cast<void>(view.probe.Frame());
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, press {}: the change's frame differs from a whole fresh paint", mode, press));
            for (size_t frame = 0u; frame < 3u; ++frame)
            {
                static_cast<void>(view.FadeFrame());
                if (view.ReadSurface() != view.FreshSurface())
                    failures.push_back(std::format("{}, press {}, fade frame {}: the frame differs from a whole fresh paint", mode, press, frame + 1u));
            }
            if (! moving(view.tree->DebugGetSelectionProgress(joined)) || ! moving(view.tree->DebugGetSelectionProgress(joined - 1u)))
                failures.push_back(std::format("{}, press {}: the joining and the leaving rows' looks both move", mode, press));
            view.Settle();
            if (view.ReadSurface() != view.FreshSurface())
                failures.push_back(std::format("{}, press {}: the landed looks differ from a whole fresh paint", mode, press));
        }
    }
    {
        // A view of 140 rows: more rows around it than the record holds, so a change lands at once.
        TreeHoverView view(gpu, false, 400u, 200u, 2800u);
        view.tree->SetMultiSelectEnabled(true);
        static_cast<void>(view.probe.Frame());
        // Ctrl+Space toggles the focused row 5 (a key: no hover moves with it).
        view.probe.view.Controls().SetFocusControl(view.tree, false);
        view.tree->SetFocusedItemId(6u);
        static_cast<void>(view.probe.Frame());
        view.Settle();
        static_cast<void>(view.probe.view.DispatchKey(VK_SPACE, true, MK_CONTROL));
        static_cast<void>(view.probe.view.DispatchKey(VK_SPACE, false, MK_CONTROL));
        const size_t fading = view.tree->DebugGetFadingSelectionRowCount();
        std::cout << "  Tree selection, a view of 140 rows, Ctrl+Space: " << fading << " rows' looks move\n";
        if (! view.tree->IsItemSelected(6u))
            failures.push_back("a view of 140 rows: Ctrl+Space selects the focused row");
        if (fading != 0u)
            failures.push_back("a view of 140 rows: the change lands at once");
        static_cast<void>(view.probe.Frame());
        if (view.Animating())
            failures.push_back("a view of 140 rows: the change asks a frame after its own");
        if (view.ReadSurface() != view.FreshSurface())
            failures.push_back("a view of 140 rows: the frame differs from a whole fresh paint");
    }
    for (const std::string& failure : failures)
        std::cerr << "  " << failure << '\n';
    Check(failures.empty(), "W5.4: a Tree selection change that scrolls moves the looks of the rows that changed, as a fresh paint draws them");
    std::cout << "PASS W5.4 an arrow key at the last row in view moves the leaving and the joining rows' looks (single, multiple); a view "
                 "taller than the record lands at once\n";
}

inline void Run(GraphicsFixture& gpu)
{
    TestCutGridBookkeeping(gpu);
    TestVerifierLeavesGridBookkeeping(gpu);
    TestGridHoverCountsBetweenPixels(gpu);
    TestGridHoverKeepsTheAnimatedCellsAnswer(gpu);
    TestInteractionResetAsksNoModel(gpu);
    TestTreeHoverRepaintsItsRows(gpu);
    TestTreeHoverFadeCrossesRowsInSlots(gpu);
    TestTreeHoverFadeUnderSelectionScrollAndModelChange(gpu);
    TestTreeSelectionFadeRepaintsItsRows(gpu);
    TestTreeSelectionFadeUnderHeldArrowKey(gpu);
    TestTreeSelectionFadeUnderHoverRangeScrollAndModelChange(gpu);
    TestTreeSelectionChangeComparesTheRowsInView(gpu);
    TestTreeSelectionChangeThatScrolls(gpu);
}
} // namespace GridCutRegions

namespace PaintRegionTests
{
// Every paint-regions test: the gates and the first round's (Run), then the second round's.
inline void RunAll(GraphicsFixture& gpu)
{
    Run(gpu);
    PaintRegionRoundTwo::Run(gpu);
    GridCutRegions::Run(gpu);
}
} // namespace PaintRegionTests
