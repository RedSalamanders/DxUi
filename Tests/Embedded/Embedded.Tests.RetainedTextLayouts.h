#pragma once
// Retained text layouts (plan item W2.1) on the embedded host. Included once from Embedded.Tests.Embedded.cpp after the
// performance fixtures and the allocation instrument; uses Check and Hr from there.
//
// - TestFx5RetainedTextLayoutGate: the item's gate on FX5. Every step of every phase: the host's table holds no more
//   entries than the strings its last whole paint drew (the registry row ControlHost._textLayoutCache; a W4.10 region frame
//   keeps those outside its region and releases those it painted over, W9.5); every hover frame creates
//   0 text layouts and lays out nothing inside DrawText (G11); a first frame whose strings are all new creates its layouts
//   in preparation while composition creates nothing and allocates nothing (A3); and each of FX5's labels measures with 0
//   C++ allocations.
// - TestLabelMeasureAllocatesNothing: a single-line, a wrapped multi-line and a typography-override Label measure with 0
//   C++ allocations; a label with more lines than the stack buffer reads its line metrics on the heap, counted.
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.RetainedCaches.h"

namespace RetainedTextLayoutTests
{
[[nodiscard]] inline uint64_t TextLayoutCacheEntries(DxUi::EmbeddedHost& view)
{
    std::vector<DxUi::RetainedCacheCount> counts;
    DxUi::RetainedCacheAccess::Count(view, counts);
    for (const DxUi::RetainedCacheCount& count : counts)
        if (count.name == "ControlHost._textLayoutCache")
            return count.entries;
    Check(false, "the registry has a row for the host's text layout table");
    return 0u;
}

template <typename Visit> void VisitLabels(DxUi::Control* control, const Visit& visit)
{
    if (! control)
        return;
    if (auto* label = dynamic_cast<DxUi::Label*>(control))
        visit(*label);
    for (size_t index = 0u; index < control->GetLogicalChildCount(); ++index)
        VisitLabels(control->GetLogicalChild(index), visit);
}

// C++ allocations of measuring `label` once at `constraints`.
[[nodiscard]] inline size_t MeasureAllocations(DxUi::ControlHost& host, const DxUi::Label& label, const DxUi::LayoutConstraints& constraints, HRESULT& result)
{
    DxUi::DesiredSize desired{};
    const DxUi::MeasureContext context{host};
    allocations      = 0u;
    countAllocations = true;
    result           = label.Measure(context, constraints, desired);
    countAllocations = false;
    return allocations;
}

// A Label whose measurement can be invalidated from the test, so that every measure runs Label::MeasureOverride rather
// than answering from Control::Measure's cache (W6.2).
class MeasureProbeLabel final : public DxUi::Label
{
public:
    explicit MeasureProbeLabel(std::wstring text) : DxUi::Label(std::move(text))
    {
    }
    MeasureProbeLabel(const MeasureProbeLabel&)            = delete;
    MeasureProbeLabel& operator=(const MeasureProbeLabel&) = delete;
    MeasureProbeLabel(MeasureProbeLabel&&)                 = delete;
    MeasureProbeLabel& operator=(MeasureProbeLabel&&)      = delete;
    ~MeasureProbeLabel() override                          = default;
    void Invalidate() noexcept
    {
        InvalidateMeasure();
    }
};

__declspec(noinline) inline void TestFx5RetainedTextLayoutGate()
{
    using namespace PerformanceFixtures;
    const Definition& definition = Fx5::kDefinition;
    const Variant& variant       = Fx5::kVariants[0];
    GraphicsFixture gpu;
    gpu.width  = variant.width;
    gpu.height = variant.height;
    Hr(gpu.Create(true), "FX5 retained text layout gate device");
    EmbeddedInstance instance;
    instance.Instantiate(definition);
    Hr(instance.Create(gpu.device.get(), variant), "FX5 retained text layout gate build");

    // The first frame: every string is new. Preparation creates the layouts; composition only composites.
    {
        const DxUi::Detail::WorkCounterScope prepare;
        Hr(instance.Prepare(), "FX5 first preparation");
        const DxUi::Detail::WorkCounters prepared = prepare.Delta();
        gpu.Bind();
        const DxUi::Detail::WorkCounterScope compose;
        allocations      = 0u;
        countAllocations = true;
        Hr(instance.View().Composite(gpu.context.get(), gpu.Viewport()), "FX5 first composition");
        countAllocations                          = false;
        const size_t compositionAllocations       = allocations;
        const DxUi::Detail::WorkCounters composed = compose.Delta();
        std::cout << "  FX5 first frame: preparation created " << prepared.text.textLayoutCacheMisses << " retained layouts ("
                  << prepared.resources.textLayout.created << " text layouts in all); composition created " << DxUi::Detail::TotalCreated(composed)
                  << " resources and made " << compositionAllocations << " C++ allocations\n";
        Check(prepared.text.textLayoutCacheMisses > 0u && prepared.resources.implicitTextLayout.created == 0u,
              "FX5's first preparation creates its strings' layouts and lays out nothing inside DrawText");
        Check(DxUi::Detail::TotalCreated(composed) == 0u && composed.text.textLayoutCacheMisses == 0u && compositionAllocations == 0u,
              "FX5's first composition creates nothing and allocates nothing");
    }

    // Every step: the table holds at most the strings the last paint drew (and at least one when it drew any).
    uint64_t hoverFrames = 0u, maximumEntries = 0u, lastWholeEntries = TextLayoutCacheEntries(instance.View()), missesSinceWhole = 0u;
    for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
        for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
        {
            const DxUi::Detail::WorkCounterScope scope;
            instance.Step(phase, step);
            Hr(instance.Frame(gpu), "FX5 retained text layout gate frame");
            const DxUi::Detail::WorkCounters work = scope.Delta();
            const uint64_t drawn                  = work.text.textLayoutCacheHits + work.text.textLayoutCacheMisses;
            const uint64_t entries                = TextLayoutCacheEntries(instance.View());
            maximumEntries                        = (std::max)(maximumEntries, entries);
            // A frame that repaints only its paint region (W4.10) keeps the strings of the last whole paint outside it, releases
            // those it painted over without drawing (W9.5) and adds what it laid out itself: at most the last whole frame's
            // entries plus the misses of the region frames since.
            if (work.frame.preparations != 0u && work.frame.paintRegionFull != 0u)
            {
                Check(entries <= drawn && entries > 0u, "FX5: resident entries never exceed the strings the last whole paint drew");
                lastWholeEntries = entries;
                missesSinceWhole = 0u;
            }
            else if (work.frame.preparations != 0u)
            {
                missesSinceWhole += work.text.textLayoutCacheMisses;
                Check(entries <= lastWholeEntries + missesSinceWhole, "FX5: a region frame keeps at most the last whole frame's entries plus its own misses");
            }
            Check(work.text.textLayoutCacheOverflows == 0u, "FX5 never reaches the table's bound");
            if (definition.phases[phase].name == "hover")
            {
                ++hoverFrames;
                Check(work.frame.preparations == 1u && work.frame.paintExecutions > 0u, "an FX5 hover step repaints");
                Check(work.resources.textLayout.created == 0u && work.resources.implicitTextLayout.created == 0u,
                      "G11: an FX5 hover frame creates 0 text layouts, explicit or inside DrawText");
            }
            if (definition.phases[phase].name == "dirty")
                Check(work.resources.implicitTextLayout.created == 0u, "an FX5 dirty frame lays out nothing inside DrawText");
        }
    Check(hoverFrames == Fx5::kHoverSteps, "FX5 records its hover frames");

    // Every label of FX5 measures without a C++ allocation. Its first measurement also creates the control's measure cache
    // (W6.2), one block per control for its lifetime; every later measure is a cache hit or a Label::MeasureOverride run,
    // and neither allocates (TestLabelMeasureAllocatesNothing forces the runs).
    size_t labels = 0u;
    VisitLabels(instance.View().Controls().GetRoot(),
                [&](DxUi::Label& label)
    {
        HRESULT measured = E_FAIL;
        static_cast<void>(MeasureAllocations(instance.View().Controls(), label, {}, measured));
        Hr(measured, "an FX5 label measures");
        DxUi::LayoutConstraints narrower{};
        narrower.maximumWidthDip = 400.0f;
        for (const DxUi::LayoutConstraints& constraints : {DxUi::LayoutConstraints{}, narrower})
        {
            const size_t counted = MeasureAllocations(instance.View().Controls(), label, constraints, measured);
            Hr(measured, "an FX5 label measures again");
            Check(counted == 0u, "an FX5 Label measure makes 0 C++ allocations");
        }
        ++labels;
    });
    Check(labels == 16u, "FX5 measures its 16 labels");
    std::cout << "PASS FX5 retained text layouts: " << hoverFrames << " hover frames create 0 layouts; at most " << maximumEntries << " resident entries; "
              << labels << " label measures allocate nothing\n";
}

// W6.5: FX5's unchanged whole frames (ControlHost::Invalidate, every string drawn again) with the host's strings held as glyph
// runs and, the same scene in another instance, held as layouts (the switch off): the C++ allocations of a steady frame's
// preparation (the W0.1 instrument), which the glyph runs must not raise, and the work: every retained string FX5 draws is held
// as runs, a steady frame draws them with no layout created, no capture and no rebuild.
__declspec(noinline) inline void TestFx5GlyphRunSteadyFramesAllocateNothingMore()
{
    using namespace PerformanceFixtures;
    const Definition& definition = Fx5::kDefinition;
    const Variant& variant       = Fx5::kVariants[0];
    const bool switchBefore      = DxUi::Detail::TextGlyphRunsEnabled();
    const auto restore           = wil::scope_exit([switchBefore] { DxUi::Detail::SetTextGlyphRunsEnabledForTest(switchBefore); });
    struct Steady
    {
        size_t allocations = 0u; // the largest of the steady frames
        uint64_t runDraws  = 0u;
        uint64_t strings   = 0u;
        uint64_t created   = 0u;
        uint64_t captures  = 0u;
        uint64_t rebuilds  = 0u;
        size_t runEntries  = 0u;
        size_t entries     = 0u;
    };
    const auto measure = [&](bool glyphRuns)
    {
        DxUi::Detail::SetTextGlyphRunsEnabledForTest(glyphRuns);
        GraphicsFixture gpu;
        gpu.width  = variant.width;
        gpu.height = variant.height;
        Hr(gpu.Create(true), "FX5 glyph-run steady frames device");
        EmbeddedInstance instance;
        instance.Instantiate(definition);
        Hr(instance.Create(gpu.device.get(), variant), "FX5 glyph-run steady frames build");
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
            for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
            {
                instance.Step(phase, step);
                Hr(instance.Frame(gpu), "FX5 glyph-run steady frames phase frame");
            }
        DxUi::ControlHost& host = instance.View().Controls();
        Steady steady;
        for (size_t frame = 0u; frame < 6u; ++frame)
        {
            host.Invalidate();
            const DxUi::Detail::WorkCounterScope scope;
            allocations            = 0u;
            countAllocations       = true;
            const HRESULT prepared = instance.Prepare();
            countAllocations       = false;
            const size_t counted   = allocations;
            Hr(prepared, "FX5 glyph-run steady preparation");
            gpu.Bind();
            Hr(instance.View().Composite(gpu.context.get(), gpu.Viewport()), "FX5 glyph-run steady composition");
            if (frame < 2u)
                continue; // settling frames
            const DxUi::Detail::WorkCounters work = scope.Delta();
            steady.allocations                    = (std::max)(steady.allocations, counted);
            steady.runDraws += work.text.textGlyphRunDraws;
            steady.strings += work.text.textLayoutCacheHits + work.text.textLayoutCacheMisses;
            steady.created += work.resources.textLayout.created + work.resources.implicitTextLayout.created;
            steady.captures += work.text.textGlyphRunCaptures;
            steady.rebuilds += work.text.textGlyphRunRebuilds;
        }
        steady.runEntries = DxUi::TextLayoutCacheAccess::GlyphRunEntries(host);
        steady.entries    = host.DebugGetTextLayoutCacheEntries();
        return steady;
    };
    const Steady layouts = measure(false);
    const Steady runs    = measure(true);
    std::cout << "  FX5 steady whole frames: largest C++ allocations per preparation " << layouts.allocations << " with layouts, " << runs.allocations
              << " with glyph runs; " << runs.runEntries << " of " << runs.entries << " retained strings held as runs; " << runs.runDraws << " run draws of "
              << runs.strings << " retained strings over 4 frames\n";
    Check(layouts.runDraws == 0u && layouts.runEntries == 0u, "with the switch off FX5 keeps every string as its layout");
    Check(runs.entries > 0u && runs.runEntries == runs.entries, "every retained string FX5 draws is held as glyph runs");
    Check(runs.runDraws == runs.strings && runs.created == 0u && runs.captures == 0u && runs.rebuilds == 0u,
          "a steady FX5 frame draws its strings from runs, creating, capturing and rebuilding nothing");
    Check(runs.allocations <= layouts.allocations, "glyph runs add no C++ allocation to a steady frame (W0.1)");
    std::cout << "PASS FX5 glyph-run steady frames\n";
}

// A list scrolled one row a frame: each whole frame draws one new string, through DrawHostText, and its end releases the
// string that left.
class ScrollingRows final : public DxUi::Control
{
public:
    static constexpr size_t kRows = 12u;
    size_t first                  = 0u;

    ScrollingRows()                                = default;
    ScrollingRows(const ScrollingRows&)            = delete;
    ScrollingRows& operator=(const ScrollingRows&) = delete;
    ScrollingRows(ScrollingRows&&)                 = delete;
    ScrollingRows& operator=(ScrollingRows&&)      = delete;
    ~ScrollingRows() override                      = default;

    void Paint(DxUi::ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc    = host.GetDeviceContext();
        auto* const brush               = host.GetSolidBrush(host.GetTheme().text);
        IDWriteTextFormat* const format = host.GetTextFormat(DxUi::FontRole::Body);
        if (! dc || ! brush || ! format)
            return;
        std::array<wchar_t, 64> buffer{};
        for (size_t row = 0u; row < kRows; ++row)
        {
            const int length = swprintf_s(buffer.data(), buffer.size(), L"Scrolled row %zu of the list", first + row);
            if (length <= 0)
                return;
            const float top = static_cast<float>(row) * 20.0f;
            DxUi::DrawHostText(host,
                               dc,
                               std::wstring_view(buffer.data(), static_cast<size_t>(length)),
                               format,
                               D2D1::RectF(4.0f, top, 300.0f, top + 18.0f),
                               brush,
                               DxUi::kTextDrawOptions);
        }
    }
};

// W6.5: the C++ allocations of a scroll step's preparation (the W0.1 instrument): one string laid out and one released per frame.
// Held as glyph runs, the new string's runs reuse the storage of a released entry, so the step allocates no more than with
// every string held as its layout.
__declspec(noinline) inline void TestScrollStepGlyphRunsAllocateNothingMore(GraphicsFixture& gpu)
{
    const bool switchBefore = DxUi::Detail::TextGlyphRunsEnabled();
    const auto restore      = wil::scope_exit([switchBefore] { DxUi::Detail::SetTextGlyphRunsEnabledForTest(switchBefore); });
    struct Steps
    {
        size_t allocations = 0u; // the largest of the measured steps
        uint64_t misses    = 0u;
        uint64_t captures  = 0u;
        uint64_t runDraws  = 0u;
    };
    constexpr size_t kSettlingSteps = 4u, kMeasuredSteps = 12u;
    const auto measure = [&](bool glyphRuns)
    {
        DxUi::Detail::SetTextGlyphRunsEnabledForTest(glyphRuns);
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "scroll step graphics device");
        DxUi::EmbeddedHost view;
        Hr(view.Attach(std::move(graphics), StoppedTestClock()), "scroll step view");
        auto owner          = std::make_unique<ScrollingRows>();
        ScrollingRows& rows = *owner;
        view.Controls().SetRoot(std::move(owner));
        Steps steps;
        for (size_t step = 0u; step < kSettlingSteps + kMeasuredSteps; ++step)
        {
            ++rows.first;
            view.Controls().Invalidate();
            const DxUi::Detail::WorkCounterScope scope;
            allocations            = 0u;
            countAllocations       = true;
            const HRESULT prepared = view.Prepare(320u, 260u);
            countAllocations       = false;
            const size_t counted   = allocations;
            Hr(prepared, "scroll step preparation");
            gpu.Bind();
            Hr(view.Composite(gpu.context.get(), gpu.Viewport()), "scroll step composition");
            if (step < kSettlingSteps)
                continue;
            const DxUi::Detail::WorkCounters work = scope.Delta();
            steps.allocations                     = (std::max)(steps.allocations, counted);
            steps.misses += work.text.textLayoutCacheMisses;
            steps.captures += work.text.textGlyphRunCaptures;
            steps.runDraws += work.text.textGlyphRunDraws;
        }
        view.Detach();
        return steps;
    };
    const Steps layouts = measure(false);
    const Steps runs    = measure(true);
    std::cout << "  Scroll step (one string in, one out, " << kMeasuredSteps << " steps): largest C++ allocations per preparation " << layouts.allocations
              << " with layouts, " << runs.allocations << " with glyph runs; " << runs.captures << " captures, " << runs.runDraws << " run draws\n";
    Check(layouts.misses == kMeasuredSteps && runs.misses == kMeasuredSteps, "each scroll step lays out one new string");
    Check(runs.captures == kMeasuredSteps && runs.runDraws == kMeasuredSteps * ScrollingRows::kRows,
          "each scroll step captures its new string and draws every row from runs");
    Check(runs.allocations <= layouts.allocations, "a scroll step's capture reuses released run storage: no C++ allocation beyond the layouts' (W0.1)");
    std::cout << "PASS scroll step glyph runs\n";
}

__declspec(noinline) inline void TestLabelMeasureAllocatesNothing(GraphicsFixture& gpu)
{
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "label measure graphics device");
    DxUi::EmbeddedHost view;
    Hr(view.Attach(std::move(graphics), StoppedTestClock()), "label measure view");
    auto root     = std::make_unique<DxUi::Panel>();
    auto* single  = root->AddChild<MeasureProbeLabel>(L"Metric 7");
    auto* wrapped = root->AddChild<MeasureProbeLabel>(L"A label long enough to wrap onto a few lines at a narrow width");
    auto* tall    = root->AddChild<MeasureProbeLabel>(L"1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n20");
    auto* typed   = root->AddChild<MeasureProbeLabel>(L"Typed label");
    wrapped->SetMultiline(true);
    tall->SetMultiline(true);
    Hr(typed->SetTypographyOverride(DxUi::LabelTypography{15.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 0.5f}), "label typography override");
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(320u, 240u), "label measure preparation");
    DxUi::LayoutConstraints narrow{};
    narrow.maximumWidthDip = 80.0f;
    for (const auto& [label, constraints, what] : {std::tuple{single, DxUi::LayoutConstraints{}, "single-line"},
                                                   std::tuple{wrapped, narrow, "wrapped"},
                                                   std::tuple{typed, DxUi::LayoutConstraints{}, "typography override"}})
    {
        HRESULT measured = E_FAIL;
        static_cast<void>(MeasureAllocations(view.Controls(), *label, constraints, measured)); // formats and the measure cache
        label->Invalidate();                                                                   // the next measure runs the override
        const DxUi::Detail::WorkCounterScope run;
        const size_t counted = MeasureAllocations(view.Controls(), *label, constraints, measured);
        Hr(measured, "a label measures");
        Check(run.Delta().layout.measureOverrideExecutions == 1u, "the measure ran Label::MeasureOverride, not a cache hit");
        std::cout << "  Label measure (" << what << "): " << counted << " C++ allocations\n";
        Check(counted == 0u, "a Label measure makes 0 C++ allocations");
    }
    // Twenty lines exceed the stack buffer of line metrics: that one measure reads them into a counted heap buffer.
    tall->Invalidate();
    const DxUi::Detail::WorkCounterScope scope;
    HRESULT measured             = E_FAIL;
    const size_t tallAllocations = MeasureAllocations(view.Controls(), *tall, {}, measured);
    Hr(measured, "a twenty-line label measures");
    Check(scope.Delta().text.lineMetricsHeapFallbacks == 1u && tallAllocations > 0u,
          "a label with more lines than the stack buffer reads its line metrics into a counted heap buffer");
    view.Detach();
    std::cout << "PASS Label measure allocates nothing below 17 lines\n";
}

// The bound's balance measurement (W2.1 receipt): DxUi.EmbeddedTests.exe --measure-text-layout-bound FX<N>[@variant]
// <bound> <frames>. Bound 0 draws every string through DrawText (the table off); any other bound lowers the table's
// ceiling to it (a power of two). The fixture plays every phase once, then `frames` unchanged frames (ControlHost::
// Invalidate, a full repaint of the same strings) after two settling ones. Per frame: the UI thread's cycles in Prepare
// (QueryThreadCycleTime), the strings drawn and the layouts created. One JSON line on stdout; one process per run, so the
// private bytes of different bounds are compared between processes.
// W6.5: optional [Warp|Hardware] (WARP by default) and [runs|layouts] (runs by default; layouts keeps every retained string as
// its layout, as before W6.5, the same as DXUI_TEXT_GLYPH_RUNS=0). The line then also reports the entries held as glyph runs,
// the table's own resident bytes (entries, key strings, runs) and the live heap per retained string. Private bytes are
// sampled after IDXGIDevice3::Trim, since a hardware driver may pool freed textures until a present or a trim.
inline int RunBoundMeasurement(int argc, wchar_t** argv)
{
    using namespace PerformanceFixtures;
    if (argc < 5 || argc > 7 || (argc >= 6 && std::wstring_view(argv[5]) != L"Warp" && std::wstring_view(argv[5]) != L"Hardware") ||
        (argc == 7 && std::wstring_view(argv[6]) != L"runs" && std::wstring_view(argv[6]) != L"layouts"))
    {
        std::fputs("--measure-text-layout-bound requires FX<N>[@variant], a bound and a frame count, then optionally Warp|Hardware and runs|layouts.\n",
                   stderr);
        return 2;
    }
    const bool hardware = argc >= 6 && std::wstring_view(argv[5]) == L"Hardware";
    if (argc == 7 && std::wstring_view(argv[6]) == L"layouts")
        DxUi::Detail::SetTextGlyphRunsEnabledForTest(false);
    const FixtureSelection selection = ParseSelection(argv[2]);
    const Definition* definition     = FindFixture(selection.id);
    const Variant* variant           = definition ? FindVariant(*definition, selection.variant) : nullptr;
    const size_t bound               = static_cast<size_t>(std::wcstoull(argv[3], nullptr, 10));
    const size_t frames              = static_cast<size_t>(std::wcstoull(argv[4], nullptr, 10));
    if (! variant || ! definition->Built() || ! Supports(definition->hosts, Host::Embedded) || frames == 0u)
    {
        std::fputs("--measure-text-layout-bound names no embedded fixture variant.\n", stderr);
        return 2;
    }
    GraphicsFixture gpu;
    gpu.width  = variant->width;
    gpu.height = variant->height;
    Hr(gpu.Create(! hardware), "bound measurement device");
    EmbeddedInstance instance;
    instance.Instantiate(*definition);
    Hr(instance.Create(gpu.device.get(), *variant), "bound measurement build");
    DxUi::ControlHost& host = instance.View().Controls();
    host.DebugSetTextLayoutCacheEnabledForTest(bound != 0u);
    host.DebugSetTextLayoutCacheLimitForTest(bound);
    for (size_t phase = 0u; phase < definition->phases.size(); ++phase)
        for (size_t step = 0u; step < definition->phases[phase].steps; ++step)
        {
            instance.Step(phase, step);
            Hr(instance.Frame(gpu), "bound measurement phase frame");
        }
    std::vector<uint64_t> cycles;
    cycles.reserve(frames);
    uint64_t drawn = 0u, created = 0u, overflow = 0u, maximumCreated = 0u, runDraws = 0u;
    size_t maximumAllocations = 0u; // C++ allocations of a measured frame's preparation (the W0.1 instrument)
    for (size_t frame = 0u; frame < frames + 2u; ++frame)
    {
        host.Invalidate();
        const DxUi::Detail::WorkCounterScope scope;
        ULONG64 before = 0u, after = 0u;
        allocations      = 0u;
        countAllocations = true;
        QueryThreadCycleTime(GetCurrentThread(), &before);
        const HRESULT prepared = instance.Prepare();
        QueryThreadCycleTime(GetCurrentThread(), &after);
        countAllocations = false;
        Hr(prepared, "bound measurement preparation");
        const size_t frameAllocations = allocations;
        gpu.Bind();
        Hr(instance.View().Composite(gpu.context.get(), gpu.Viewport()), "bound measurement composition");
        gpu.context->Flush();
        if (frame < 2u)
            continue;
        const DxUi::Detail::WorkCounters work = scope.Delta();
        const uint64_t frameCreated           = work.resources.textLayout.created + work.resources.implicitTextLayout.created;
        drawn = work.text.textLayoutCacheHits + work.text.textLayoutCacheMisses + work.text.textLayoutCacheBypasses + work.text.textLayoutCacheOverflows;
        created += frameCreated;
        maximumCreated     = (std::max)(maximumCreated, frameCreated);
        maximumAllocations = (std::max)(maximumAllocations, frameAllocations);
        runDraws += work.text.textGlyphRunDraws;
        overflow += work.text.textLayoutCacheOverflows;
        cycles.push_back(after - before);
    }
    std::vector<uint64_t> sorted = cycles;
    std::ranges::sort(sorted);
    const auto percentile = [&](size_t p) { return sorted[(sorted.size() - 1u) * p / 100u]; };
    const auto trim       = [&]() noexcept
    {
        gpu.context->Flush();
        if (wil::com_ptr_nothrow<IDXGIDevice3> device3; SUCCEEDED(gpu.device->QueryInterface(IID_PPV_ARGS(device3.put()))))
            device3->Trim();
    };
    trim();
    const PROCESS_MEMORY_COUNTERS_EX memory = ComplexUiBenchmark::Memory();
    // DirectWrite's bytes per retained layout, in this process: the live heap bytes that releasing the table returns, and
    // those that one more unchanged frame adds when it creates every layout again.
    const size_t entries         = host.DebugGetTextLayoutCacheEntries();
    const size_t glyphRunEntries = DxUi::TextLayoutCacheAccess::GlyphRunEntries(host);
    const uint64_t tableResident = DxUi::TextLayoutCacheAccess::ResidentBytes(host);
    const size_t eligible        = host.DebugCountGlyphRunEligibleTextLayouts();
    const size_t capacity        = host.DebugGetTextLayoutCacheCapacity();
    const uint64_t heapRetained  = MemoryMetricsTests::LiveHeapBytes();
    DxUi::TextLayoutCacheAccess::Release(host);
    trim();
    const uint64_t heapReleased            = MemoryMetricsTests::LiveHeapBytes();
    const PROCESS_MEMORY_COUNTERS_EX empty = ComplexUiBenchmark::Memory();
    host.Invalidate();
    Hr(instance.Frame(gpu), "bound measurement rebuild frame");
    trim();
    const uint64_t heapRebuilt = MemoryMetricsTests::LiveHeapBytes();
    const int64_t released     = static_cast<int64_t>(heapRetained) - static_cast<int64_t>(heapReleased);
    std::cout << "{\"fixture\":\"" << definition->id << '@' << variant->name << "\",\"adapter\":\"" << (hardware ? "hardware" : "warp")
              << "\",\"glyphRuns\":" << (DxUi::Detail::TextGlyphRunsEnabled() ? "true" : "false") << ",\"glyphRunEntries\":" << glyphRunEntries
              << ",\"tableResidentBytes\":" << tableResident
              << ",\"releasedHeapBytesPerEntry\":" << (entries != 0u ? released / static_cast<int64_t>(entries) : 0)
              << ",\"privateBytesReleased\":" << static_cast<int64_t>(memory.PrivateUsage) - static_cast<int64_t>(empty.PrivateUsage) << ",\"bound\":" << bound
              << ",\"frames\":" << frames << ",\"stringsPerFrame\":" << drawn << ",\"entries\":" << entries
              << ",\"releasedHeapBytes\":" << static_cast<int64_t>(heapRetained) - static_cast<int64_t>(heapReleased)
              << ",\"rebuiltHeapBytes\":" << static_cast<int64_t>(heapRebuilt) - static_cast<int64_t>(heapReleased) << ",\"glyphRunEligible\":" << eligible
              << ",\"tableEntries\":" << capacity << ",\"layoutsCreatedPerFrame\":" << static_cast<double>(created) / static_cast<double>(frames)
              << ",\"maxLayoutsCreatedInAFrame\":" << maximumCreated << ",\"maxAllocationsInAPreparation\":" << maximumAllocations
              << ",\"glyphRunDrawsPerFrame\":" << static_cast<double>(runDraws) / static_cast<double>(frames)
              << ",\"overflowPerFrame\":" << static_cast<double>(overflow) / static_cast<double>(frames) << ",\"prepareCyclesMedian\":" << percentile(50u)
              << ",\"prepareCyclesP10\":" << percentile(10u) << ",\"prepareCyclesP90\":" << percentile(90u) << ",\"privateBytes\":" << memory.PrivateUsage
              << "}\n";
    return 0;
}

inline void Run(GraphicsFixture& gpu)
{
    TestFx5RetainedTextLayoutGate();
    TestFx5GlyphRunSteadyFramesAllocateNothingMore();
    TestScrollStepGlyphRunsAllocateNothingMore(gpu);
    TestLabelMeasureAllocatesNothing(gpu);
}
} // namespace RetainedTextLayoutTests
