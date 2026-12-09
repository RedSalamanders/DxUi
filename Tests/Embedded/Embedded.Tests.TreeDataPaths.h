#pragma once
// W2.6 Tree data paths on the embedded host (plan Specs/Plans/WIP/PerformanceAndMotion_2026-11-13.md): the gate on FX9
// (each navigation key reads the model's row of the focused item and no other), the gate on FX11 (an expand or collapse copies
// no row record and keeps whole records for the removed rows only), the id index's resident bytes, and the frame hashes of
// the collapse and expand transitions that Measurements/PerformanceAndMotion_2026-11-13/W2.6 compares before and after the
// change (--tree-motion-frames). Included once from Embedded.Tests.Embedded.cpp after Embedded.Tests.PerformanceFixtures.h;
// uses Check and Hr from there.
#include "Controls/DxUi.LayoutTransition.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace TreeDataPathTests
{
using PerformanceFixtures::EmbeddedInstance;

[[nodiscard]] inline uint64_t HashRegion(const std::vector<uint8_t>& pixels, UINT width, const D2D1_RECT_F& rect, float scale) noexcept
{
    const auto left   = static_cast<size_t>(rect.left * scale);
    const auto right  = static_cast<size_t>(rect.right * scale);
    const auto top    = static_cast<size_t>(rect.top * scale);
    const auto bottom = static_cast<size_t>(rect.bottom * scale);
    uint64_t hash     = 14695981039346656037ull;
    for (size_t y = top; y < bottom; ++y)
        for (size_t x = left * 4u; x < right * 4u; ++x)
        {
            hash ^= pixels[(y * width * 4u) + x];
            hash *= 1099511628211ull;
        }
    return hash;
}

[[nodiscard]] inline DxUi::Tree* FindTree(DxUi::Control* control) noexcept
{
    if (! control)
        return nullptr;
    if (auto* tree = dynamic_cast<DxUi::Tree*>(control))
        return tree;
    for (size_t index = 0u; index < control->GetLogicalChildCount(); ++index)
        if (DxUi::Tree* found = FindTree(control->GetLogicalChild(index)))
            return found;
    return nullptr;
}

// A fixture instance on a fresh WARP target of its variant's size.
struct LiveFixture
{
    GraphicsFixture gpu;
    EmbeddedInstance instance;

    LiveFixture(const PerformanceFixtures::Definition& definition, const PerformanceFixtures::Variant& variant)
    {
        gpu.width  = variant.width;
        gpu.height = variant.height;
        Hr(gpu.Create(), "tree data path WARP device");
        instance.Instantiate(definition);
        Hr(instance.Create(gpu.device.get(), variant), "tree data path fixture build");
    }
    LiveFixture(const LiveFixture&)            = delete;
    LiveFixture& operator=(const LiveFixture&) = delete;
    LiveFixture(LiveFixture&&)                 = delete;
    LiveFixture& operator=(LiveFixture&&)      = delete;
    ~LiveFixture()                             = default;

    // One step and its frame, as a receipt records it.
    DxUi::Detail::WorkCounters Step(size_t phase, size_t step)
    {
        const DxUi::Detail::WorkCounterScope scope;
        instance.Step(phase, step);
        Hr(instance.Frame(gpu), "tree data path frame");
        return scope.Delta();
    }
};

[[nodiscard]] inline DxUi::RetainedCacheCount IdIndexCache(DxUi::EmbeddedHost& view)
{
    std::vector<DxUi::RetainedCacheCount> counts;
    DxUi::RetainedCacheAccess::Count(view, counts);
    for (const DxUi::RetainedCacheCount& count : counts)
        if (count.name == "Tree._visibleIdIndexCache")
            return count;
    Check(false, "the Tree id index is a registered retained cache");
    return {};
}

// FX9: after its warm-up, the tree-keys phase focuses the Tree and presses 24 navigation keys. Each key reads one row of
// the model, the one that takes the focus, and builds no id index (the model answers FindVisibleItemById itself).
inline void TestFx9TreeKeysReadOnlyTheFocusedRow()
{
    namespace Fx9 = PerformanceFixtures::Fx9;
    LiveFixture live(Fx9::kDefinition, Fx9::kVariants[0]);
    for (size_t step = 0u; step < Fx9::kDefinition.phases[0].steps; ++step)
        static_cast<void>(live.Step(0u, step));
    DxUi::Tree* const tree = FindTree(live.instance.View().Controls().GetRoot());
    Check(tree != nullptr, "FX9 has its Tree");
    static_cast<void>(live.Step(Fx9::kTreeKeysPhase, 0u));
    Check(tree->GetFocusedItemId().has_value(), "FX9 tree-keys focuses a row");
    for (size_t step = 1u; step < Fx9::kDefinition.phases[Fx9::kTreeKeysPhase].steps; ++step)
    {
        const std::optional<uint64_t> before = tree->GetFocusedItemId();
        const auto work                      = live.Step(Fx9::kTreeKeysPhase, step);
        Check(tree->GetFocusedItemId() != before, "every FX9 navigation key moves the focus");
        Check(work.lists.treeItemReads == 1u, "an FX9 navigation key reads the model's row of the newly focused item and no other");
        Check(work.lists.treeIdIndexBuilds == 0u, "a model with its own FindVisibleItemById gets no id index");
    }
    Check(IdIndexCache(live.instance.View()).residentBytes == 0u, "FX9's Tree holds no id index bytes");
}

// The id index's memory: 12 bytes per distinct visible id, nothing for a model with its own lookup (FX9's), and the live
// C++ bytes it adds are those bytes. Prints the measurement for the W2.6 receipt.
inline void TestTreeIdIndexBytesPerVisibleRow()
{
    class FlatModel final : public DxUi::ITreeModel
    {
    public:
        [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
        {
            return 10'000u;
        }
        void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
        {
            item      = {};
            item.id   = 1u + visibleIndex;
            item.text = L"Row " + std::to_wstring(visibleIndex);
        }
    } model;
    GraphicsFixture gpu;
    Hr(gpu.Create(), "id index WARP device");
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "id index graphics");
    Hr(view.Attach(graphics, StoppedTestClock()), "id index host");
    auto root        = std::make_unique<DxUi::Panel>();
    DxUi::Tree* tree = root->AddChild<DxUi::Tree>();
    tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 300.0f, 400.0f));
    tree->SetModel(&model);
    view.Controls().SetRoot(std::move(root));
    view.Controls().SetFocusControl(tree, false);
    Hr(view.Prepare(320u, 420u), "id index preparation");
    tree->SetFocusedItemId(5'000u); // learns that the model keeps the default lookup
    liveBytes      = 0;
    countLiveBytes = true;
    static_cast<void>(view.DispatchKey(VK_DOWN, true));
    countLiveBytes                         = false;
    const ptrdiff_t added                  = liveBytes;
    const DxUi::RetainedCacheCount indexed = IdIndexCache(view);
    std::cout << "    [W2.6] id index over 10,000 visible rows: " << indexed.entries << " entries, " << indexed.residentBytes << " resident bytes, " << added
              << " live C++ bytes added by the key that built it\n";
    Check(indexed.entries == 10'000u && indexed.residentBytes == 120'000u, "the id index holds 12 bytes per distinct visible id");
    // Debug iterator checking may add a container proxy per vector; nothing else stays behind.
    Check(added >= 120'000 && added <= 120'000 + 256, "building the index leaves its two arrays behind and nothing else");
    view.Controls().SetRoot({});
}

// The Tree's paint reuses one row record per thread (W5.6). A model that sets only some fields must still receive every
// other field at its declared default, never a value a row of another tree, or of the tree's previous model, left there:
// two trees in one view, B's model sets an icon, a badge, a parent and children, A's model sets only id, text and depth.
// Painting B, then A, and moving one tree from B's model to A's, A's model receives a default record for every row.
inline void TestTreePaintRecordStartsAtDefaults()
{
    class RecordingModel final : public DxUi::ITreeModel
    {
    public:
        explicit RecordingModel(bool decorated) noexcept : _decorated(decorated)
        {
        }
        [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
        {
            return 6u;
        }
        void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
        {
            if (! _decorated)
            {
                // What the model receives, before it writes: every field it does not set must already be at its default.
                ++received;
                if (! item.iconText.empty() || ! item.badgeText.empty() || ! item.tooltipText.empty() || item.hasChildren || item.expanded ||
                    item.parentId.has_value() || item.badgeIsDot || item.badgeTone != DxUi::AdornmentTone::Accent)
                    ++receivedStale;
            }
            item.id    = 1u + visibleIndex;
            item.text  = L"Row";
            item.depth = _decorated ? 1u : 0u;
            if (_decorated)
            {
                item.parentId    = 100u;
                item.iconText    = L"I";
                item.badgeText   = L"7";
                item.tooltipText = L"Tip";
                item.hasChildren = true;
                item.expanded    = true;
                item.badgeIsDot  = true;
                item.badgeTone   = DxUi::AdornmentTone::Error;
            }
        }
        mutable size_t received      = 0u;
        mutable size_t receivedStale = 0u;

    private:
        bool _decorated = false;
    };
    RecordingModel modelA(false);
    RecordingModel modelB(true);
    GraphicsFixture gpu;
    Hr(gpu.Create(), "paint record WARP device");
    DxUi::EmbeddedHost view;
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "paint record graphics");
    Hr(view.Attach(graphics, StoppedTestClock()), "paint record host");
    auto root         = std::make_unique<DxUi::Panel>();
    DxUi::Tree* treeB = root->AddChild<DxUi::Tree>();
    treeB->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 200.0f));
    treeB->SetModel(&modelB);
    DxUi::Tree* treeA = root->AddChild<DxUi::Tree>();
    treeA->SetBounds(D2D1::RectF(160.0f, 0.0f, 310.0f, 200.0f));
    treeA->SetModel(&modelA);
    view.Controls().SetRoot(std::move(root));
    Hr(view.Prepare(320u, 220u), "paint record two trees");
    Check(modelA.received >= 6u, "the second tree painted its rows");
    Check(modelA.receivedStale == 0u, "a row of one tree receives no field another tree's model set");
    // One tree moves from B's model to A's: its first rows receive no field B's model set.
    modelA.received      = 0u;
    modelA.receivedStale = 0u;
    treeA->SetModel(&modelB);
    Hr(view.Prepare(320u, 220u), "paint record decorated");
    treeA->SetModel(&modelA);
    treeB->SetModel(&modelA);
    Hr(view.Prepare(320u, 220u), "paint record after SetModel");
    Check(modelA.received >= 6u, "the trees painted their rows after SetModel");
    Check(modelA.receivedStale == 0u, "after SetModel a row receives no field the previous model set");
    view.Controls().SetRoot({});
}

// FX11: every expand and collapse at every rate copies no row record and, since W5.5, keeps none; a collapse's removed rows
// are one picture no larger than the viewport.
inline void TestFx11TreeTransitionsCopyNoRecords()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    LiveFixture live(Fx11::kDefinition, Fx11::kVariants[0]);
    DxUi::Tree* const tree = FindTree(live.instance.View().Controls().GetRoot());
    Check(tree != nullptr, "FX11 has its Tree");
    const D2D1_RECT_F bounds   = tree->GetBounds();
    const size_t viewportRows  = static_cast<size_t>((bounds.bottom - bounds.top) / 28.0f);
    size_t transitionsMeasured = 0u;
    for (size_t phase = 0u; phase < Fx11::kDefinition.phases.size(); ++phase)
    {
        const bool expand   = phase > 0u && phase < Fx11::kProgressSlide && (phase - 1u) % Fx11::kTransitions == size_t(Fx11::Transition::TreeExpand);
        const bool collapse = phase > 0u && phase < Fx11::kProgressSlide && (phase - 1u) % Fx11::kTransitions == size_t(Fx11::Transition::TreeCollapse);
        for (size_t step = 0u; step < Fx11::kDefinition.phases[phase].steps; ++step)
        {
            const auto work = live.Step(phase, step);
            if ((expand || collapse) && step == 0u)
            {
                ++transitionsMeasured;
                Check(work.lists.treeExpansionRecordCopies == 0u, "an FX11 expand or collapse copies no row record");
                // W5.5: neither keeps a row record. A collapse draws its removed rows from one picture of those the viewport
                // shows (no more than the viewport's rows: at most the tree's width by its viewport's height); an expand
                // makes none.
                Check(work.lists.treeExpansionRecords == 0u, "an FX11 expand or collapse keeps no row record");
                const uint64_t viewportBytes = static_cast<uint64_t>(bounds.right - bounds.left) * static_cast<uint64_t>(viewportRows + 1u) * 28u * 4u;
                if (collapse)
                    Check(work.memory.pageSnapshotBytes > 0u && work.memory.pageSnapshotBytes <= viewportBytes,
                          "an FX11 collapse makes one picture of its visible removed rows, within the viewport");
                else
                    Check(work.memory.pageSnapshotBytes == 0u, "an FX11 expand makes no picture");
            }
        }
    }
    Check(transitionsMeasured == 2u * Fx11::kRates.size(), "FX11 measured every Tree transition");
}

// ---- Collapse and expand frames (W2.6 receipt) ---------------------------------------------------------------------
// A tree of three folders: A with 40 children, B with 5, C with 60, all open, over a model that keeps ITreeModel's default
// lookup. Its delegate publishes every toggle before it returns.
class MotionCaseModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    static constexpr std::array<size_t, 3> kChildren{40u, 5u, 60u};

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        size_t count = 0u;
        for (size_t folder = 0u; folder < kChildren.size(); ++folder)
            count += 1u + (_expanded[folder] ? kChildren[folder] : 0u);
        return count;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item = {};
        for (size_t folder = 0u; folder < kChildren.size(); ++folder)
        {
            if (visibleIndex == 0u)
            {
                item.id          = FolderId(folder);
                item.text        = L"Folder " + std::to_wstring(folder + 1u);
                item.iconText    = L"F";
                item.hasChildren = true;
                item.expanded    = _expanded[folder];
                return;
            }
            --visibleIndex;
            if (! _expanded[folder])
                continue;
            if (visibleIndex < kChildren[folder])
            {
                item.id       = FolderId(folder) + 1u + visibleIndex;
                item.parentId = FolderId(folder);
                item.text     = L"Entry " + std::to_wstring(folder + 1u) + L"." + std::to_wstring(visibleIndex + 1u);
                item.depth    = 1u;
                if (visibleIndex % 5u == 0u)
                    item.badgeText = std::to_wstring(visibleIndex);
                return;
            }
            visibleIndex -= kChildren[folder];
        }
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        for (size_t folder = 0u; folder < kChildren.size(); ++folder)
            if (FolderId(folder) == itemId)
                _expanded[folder] = expanded;
        if (_tree)
            _tree->NotifyDataChanged();
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _tree = tree;
    }
    [[nodiscard]] static constexpr uint64_t FolderId(size_t folder) noexcept
    {
        return 1000u * (folder + 1u);
    }

private:
    std::array<bool, 3> _expanded{true, true, true};
    DxUi::Tree* _tree = nullptr;
};

// One scripted case: the action at each 60 Hz step of a 400 ms window, frame hashes of the Tree's area.
enum class MotionCase : uint8_t
{
    CollapseScrolled, // collapse A from the top; a wheel notch at step 3 scrolls rows the collapse still draws
    CollapseResized,  // collapse A; the tree grows at step 4, showing removed rows that were below the viewport
    CollapseReopened, // collapse A; expand it again at step 3, before the collapse finishes
    ExpandScrolled,   // collapse A without motion, then expand it while scrolled one notch
    CollapseMidList,  // scroll so A's children straddle the viewport, then collapse A
};
inline constexpr std::array kMotionCases{std::pair{MotionCase::CollapseScrolled, "collapse-scrolled"},
                                         std::pair{MotionCase::CollapseResized, "collapse-resized"},
                                         std::pair{MotionCase::CollapseReopened, "collapse-reopened"},
                                         std::pair{MotionCase::ExpandScrolled, "expand-scrolled"},
                                         std::pair{MotionCase::CollapseMidList, "collapse-mid-list"}};

inline std::vector<uint64_t> RunMotionCase(MotionCase motionCase)
{
    constexpr UINT kWidth = 480u, kHeight = 360u;
    GraphicsFixture gpu;
    gpu.width  = kWidth;
    gpu.height = kHeight;
    Hr(gpu.Create(), "tree motion WARP device");
    MotionCaseModel model;
    std::vector<uint64_t> hashes;
    {
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "tree motion graphics");
        Hr(view.Attach(graphics, StoppedTestClock()), "tree motion host");
        auto theme          = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion = false;
        view.Controls().SetTheme(theme);
        auto root              = std::make_unique<DxUi::Panel>();
        DxUi::Tree* tree       = root->AddChild<DxUi::Tree>();
        const D2D1_RECT_F area = D2D1::RectF(8.0f, 8.0f, 300.0f, 352.0f);
        tree->SetBounds(D2D1::RectF(area.left, area.top, area.right, 200.0f));
        tree->SetModel(&model);
        tree->SetDelegate(&model);
        model.Bind(tree);
        view.Controls().SetRoot(std::move(root));
        uint64_t now       = PerformanceFixtures::kClockOriginMs;
        const auto advance = [&](uint64_t milliseconds)
        {
            now += milliseconds;
            if (AnimationRequested(view.GetAnimationRequest()))
                static_cast<void>(view.AdvanceAnimation(now));
        };
        std::vector<uint8_t> pixels;
        const auto frame = [&](bool record)
        {
            Hr(view.Prepare(kWidth, kHeight), "tree motion preparation");
            gpu.Bind();
            Hr(view.Composite(gpu.context.get(), gpu.Viewport()), "tree motion composition");
            if (record)
            {
                Hr(gpu.Read(pixels), "tree motion readback");
                hashes.push_back(HashRegion(pixels, kWidth, area, 1.0f));
            }
        };
        const auto wheel = [&]
        {
            const D2D1_RECT_F bounds = tree->GetBounds();
            DxUi::PointerEvent event{DxUi::PointerAction::Wheel, (bounds.left + bounds.right) * 0.5f, (bounds.top + bounds.bottom) * 0.5f};
            event.wheelDelta = -120.0f;
            static_cast<void>(view.DispatchPointer(event));
        };
        for (size_t warm = 0u; warm < 4u; ++warm)
        {
            advance(16u);
            frame(false);
        }
        if (motionCase == MotionCase::ExpandScrolled)
        {
            theme.reducedMotion = true;
            view.Controls().SetTheme(theme);
            static_cast<void>(tree->RequestExpandedState(0u, false));
            frame(false);
            theme.reducedMotion = false;
            view.Controls().SetTheme(theme);
            advance(16u);
            frame(false);
        }
        if (motionCase == MotionCase::CollapseMidList || motionCase == MotionCase::ExpandScrolled)
        {
            wheel();
            advance(16u);
            frame(false);
        }
        const size_t steps = PerformanceFixtures::Fx11::WindowSteps(60u);
        for (size_t step = 0u; step < steps; ++step)
        {
            if (step > 0u)
                advance(PerformanceFixtures::Fx11::FrameTimeMs(60u, step) - PerformanceFixtures::Fx11::FrameTimeMs(60u, step - 1u));
            if (step == 0u)
                static_cast<void>(tree->RequestExpandedState(0u, motionCase == MotionCase::ExpandScrolled));
            if (motionCase == MotionCase::CollapseScrolled && step == 3u)
                wheel();
            if (motionCase == MotionCase::CollapseResized && step == 4u)
                tree->SetBounds(area);
            if (motionCase == MotionCase::CollapseReopened && step == 3u)
                static_cast<void>(tree->RequestExpandedState(0u, true));
            frame(true);
        }
        view.Controls().SetRoot({});
    }
    return hashes;
}

// FX11's own Tree transitions, every step of every tree-expand and tree-collapse phase, hashed over the Tree's bounds.
inline std::vector<std::pair<std::string, std::vector<uint64_t>>> RunFx11TreeFrames()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    LiveFixture live(Fx11::kDefinition, Fx11::kVariants[0]);
    DxUi::Tree* const tree = FindTree(live.instance.View().Controls().GetRoot());
    Check(tree != nullptr, "FX11 has its Tree");
    const D2D1_RECT_F bounds = tree->GetBounds();
    std::vector<std::pair<std::string, std::vector<uint64_t>>> phases;
    std::vector<uint8_t> pixels;
    for (size_t phase = 0u; phase < Fx11::kDefinition.phases.size(); ++phase)
    {
        const size_t transition = phase > 0u && phase < Fx11::kProgressSlide ? (phase - 1u) % Fx11::kTransitions : Fx11::kTransitions;
        const bool treePhase    = transition == size_t(Fx11::Transition::TreeExpand) || transition == size_t(Fx11::Transition::TreeCollapse);
        if (treePhase)
            phases.emplace_back(std::string(Fx11::kDefinition.phases[phase].name), std::vector<uint64_t>{});
        for (size_t step = 0u; step < Fx11::kDefinition.phases[phase].steps; ++step)
        {
            static_cast<void>(live.Step(phase, step));
            if (treePhase)
            {
                Hr(live.gpu.Read(pixels), "FX11 tree readback");
                phases.back().second.push_back(HashRegion(pixels, live.gpu.width, bounds, 1.0f));
            }
        }
    }
    return phases;
}

// --tree-motion-frames <path>: every hash above as JSON, for the before/after comparison of the W2.6 receipt.
inline int WriteMotionFrames(const std::filesystem::path& path)
{
    std::ofstream output(path, std::ios::binary);
    Check(bool(output), "tree motion frames file");
    // The receipt stamps its inputs' SHA-256 (benchmarkInputs) and baseCommit when it is retained under Measurements.
    output << "{\"workloadOwner\":\"DxUi\",\"fixture\":\"dxui-tree-motion-frames-v1\",\"fixtureId\":\"FX11\",\"phases\":[";
    bool first = true;
    for (const auto& [name, hashes] : RunFx11TreeFrames())
    {
        output << (first ? "" : ",") << "{\"name\":\"" << name << "\",\"hashes\":[";
        for (size_t index = 0u; index < hashes.size(); ++index)
            output << (index == 0u ? "" : ",") << '"' << std::hex << hashes[index] << std::dec << '"';
        output << "]}";
        first = false;
    }
    output << "],\"cases\":[";
    first = true;
    for (const auto& [motionCase, name] : kMotionCases)
    {
        const std::vector<uint64_t> hashes = RunMotionCase(motionCase);
        output << (first ? "" : ",") << "{\"name\":\"" << name << "\",\"hashes\":[";
        for (size_t index = 0u; index < hashes.size(); ++index)
            output << (index == 0u ? "" : ",") << '"' << std::hex << hashes[index] << std::dec << '"';
        output << "]}";
        first = false;
    }
    output << "]}\n";
    output.close();
    Check(bool(output), "tree motion frames written");
    return 0;
}

// The scripted cases run to completion under every configuration (ASan Debug included) and draw the same frames twice.
inline void TestTreeMotionCasesAreDeterministic()
{
    for (const auto& [motionCase, name] : kMotionCases)
    {
        const std::vector<uint64_t> first  = RunMotionCase(motionCase);
        const std::vector<uint64_t> second = RunMotionCase(motionCase);
        Check(first.size() == PerformanceFixtures::Fx11::WindowSteps(60u) && first == second, name);
    }
}

// ---- W6.3's stable layout box on the embedded host -------------------------------------------------------------------------
// FX11 on the embedded host, W9.5's region release on and off: over every Tree expand window an expand creates layouts for its 6
// new rows only, and a collapse only for the strings that come into view and were not still retained: the rows that slide up
// into the removed rows' 6 places and the chevron's other glyph (a sliding row hits its one layout in every frame: it draws at
// its nominal box size).
inline void TestFx11TreeSlideCreatesLayoutsOnlyForNewRowsEmbedded()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (const bool regionRelease : {true, false})
    {
        DxUi::Detail::SetTextLayoutRegionReleaseForTest(regionRelease);
        const PerformanceFixtures::RunRecord run = PerformanceFixtures::RunEmbedded(Fx11::kDefinition, Fx11::kVariants[0]);
        DxUi::Detail::SetTextLayoutRegionReleaseForTest(true);
        for (size_t rate = 0u; rate < Fx11::kRates.size(); ++rate)
            for (const Fx11::Transition transition : {Fx11::Transition::TreeExpand, Fx11::Transition::TreeCollapse})
            {
                const size_t phase   = Fx11::PhaseIndex(rate, transition);
                const auto& record   = run.phases[phase];
                const uint64_t made  = PerformanceFixtures::Summarize(record, "resources.textLayout.created").total;
                const uint64_t hits  = PerformanceFixtures::Summarize(record, "text.textLayoutCacheHits").total;
                const uint64_t miss  = PerformanceFixtures::Summarize(record, "text.textLayoutCacheMisses").total;
                const uint64_t drawn = PerformanceFixtures::Summarize(record, "resources.implicitTextLayout.created").total;
                // W6.5: the expander glyph, held as glyph runs, rotates over the transition: its layout is rebuilt once and kept.
                const uint64_t rebuilt = PerformanceFixtures::Summarize(record, "text.textGlyphRunRebuilds").total;
                std::cout << "FX11 " << Fx11::kPhases[phase].name << " (embedded, region release " << (regionRelease ? "on" : "off")
                          << "): text layouts created " << made << " (" << rebuilt << " rebuilt from glyph runs), table hits " << hits << ", misses " << miss
                          << ", implicit " << drawn << '\n';
                Check(drawn == 0u, "W6.3 FX11: the Tree transitions draw no text through DrawText (embedded)");
                Check(rebuilt <= 1u, "W6.5 FX11: at most the rotating expander glyph rebuilds its layout from glyph runs, once (embedded)");
                if (transition == Fx11::Transition::TreeExpand)
                    Check(made == Fx11::MotionTreeModel::kChildren + rebuilt, "W6.3 FX11: a Tree expand creates layouts for its new rows only (embedded)");
                else
                    Check(made <= Fx11::MotionTreeModel::kChildren + 1u + rebuilt,
                          "W6.3 FX11: a Tree collapse creates layouts only for the strings that come into view (embedded)");
            }
    }
}

// FX11's warm-up, then its 60 Hz Tree expand and collapse windows (held fixture clock), at `dpi`: the full frame after every step
// of the two Tree windows, drawn with the nominal box (on) or the old rectangle (off).
inline std::vector<std::vector<uint8_t>> Fx11TreeEmbeddedFrames(float dpi, bool nominalBox)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    DxUi::Detail::SetTreeNominalTextBoxForTest(nominalBox);
    const PerformanceFixtures::Variant variant{"scaled", static_cast<UINT>(480.0f * dpi / 96.0f), static_cast<UINT>(360.0f * dpi / 96.0f), dpi, false};
    std::vector<std::vector<uint8_t>> frames;
    {
        LiveFixture live(Fx11::kDefinition, variant);
        for (size_t step = 0u; step < Fx11::kPhases[Fx11::kWarm].steps; ++step)
            static_cast<void>(live.Step(Fx11::kWarm, step));
        for (const Fx11::Transition transition : {Fx11::Transition::TreeExpand, Fx11::Transition::TreeCollapse})
        {
            const size_t phase = Fx11::PhaseIndex(1u, transition); // 60 Hz
            for (size_t step = 0u; step < Fx11::kPhases[phase].steps; ++step)
            {
                static_cast<void>(live.Step(phase, step));
                std::vector<uint8_t> pixels;
                Hr(live.gpu.Read(pixels), "FX11 Tree frame readback");
                frames.push_back(std::move(pixels));
            }
        }
    }
    DxUi::Detail::SetTreeNominalTextBoxForTest(true);
    return frames;
}

// The pixel proof on the embedded host: the nominal box draws exactly what the old rectangle drew in every sampled frame of an
// expand and a collapse (25 fixture-clock times each over a 320 ms slide) at 100, 125, 150 and 200 %.
inline void TestFx11TreeNominalTextBoxDrawsTheSamePixelsEmbedded()
{
    for (const float dpi : {96.0f, 120.0f, 144.0f, 192.0f})
    {
        const auto derived = Fx11TreeEmbeddedFrames(dpi, false);
        const auto nominal = Fx11TreeEmbeddedFrames(dpi, true);
        Check(derived.size() == nominal.size() && derived.size() >= 16u, "both FX11 Tree plays capture every step");
        size_t differingPixels = 0u, differingFrames = 0u, movingFrames = 0u;
        for (size_t frame = 0u; frame < derived.size(); ++frame)
        {
            Check(derived[frame].size() == nominal[frame].size(), "FX11 Tree frames have one size");
            size_t pixels = 0u;
            for (size_t offset = 0u; offset + 4u <= derived[frame].size(); offset += 4u)
                pixels += std::memcmp(derived[frame].data() + offset, nominal[frame].data() + offset, 4u) != 0 ? 1u : 0u;
            differingPixels += pixels;
            differingFrames += pixels != 0u ? 1u : 0u;
            movingFrames += frame > 0u && derived[frame] != derived[frame - 1u] ? 1u : 0u;
            if (pixels != 0u)
                std::cout << "FX11 Tree (embedded, " << dpi << " DPI) frame " << frame << ": " << pixels << " pixels differ\n";
        }
        std::cout << "FX11 Tree expand and collapse (embedded, " << dpi << " DPI): " << derived.size() << " frames, " << movingFrames << " moving, "
                  << differingFrames << " differing, " << differingPixels << " pixels differ\n";
        Check(movingFrames >= 16u, "the sampled FX11 Tree frames show the rows moving");
        Check(differingPixels == 0u, "W6.3: a Tree row drawn with its nominal box draws the same pixels as the old rectangle (embedded)");
    }
}

// ---- W5.5 gate: the Tree's glide on FX11's host and clock over FX9's tree --------------------------------------------------
// FX11's embedded variant (its size), its frozen clock origin and its frame times at each rate, with FX9's synthetic tree
// (10,000 rows, or 1,000 for the bytes clause) in its gate form: folders toggle through its delegate, texts are written in
// place (Fx9::SyntheticTreeModel). A folder every 50 rows, each with 49 rows below it.
class GlideView final
{
public:
    explicit GlideView(size_t rows, float dpi = 96.0f) : _model(rows), _dpi(dpi)
    {
        const auto& variant = PerformanceFixtures::Fx11::kVariants[0];
        _width              = static_cast<UINT>(static_cast<float>(variant.width) * dpi / 96.0f);
        _height             = static_cast<UINT>(static_cast<float>(variant.height) * dpi / 96.0f);
        _gpu.width          = _width;
        _gpu.height         = _height;
        Hr(_gpu.Create(), "glide WARP device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(_gpu.device.get(), graphics), "glide graphics");
        Hr(_view.Attach(graphics, StoppedTestClock()), "glide host");
        SetReducedMotion(false);
        auto root = std::make_unique<DxUi::Panel>();
        _tree     = root->AddChild<DxUi::Tree>();
        _tree->SetBounds(D2D1::RectF(8.0f, 8.0f, 308.0f, static_cast<float>(variant.height) - 8.0f));
        _tree->SetModel(&_model);
        _tree->SetDelegate(&_model);
        _model.Bind(_tree);
        _view.Controls().SetRoot(std::move(root));
        for (size_t warm = 0u; warm < 4u; ++warm)
        {
            Advance(16u);
            Frame();
        }
    }
    GlideView(const GlideView&)            = delete;
    GlideView& operator=(const GlideView&) = delete;
    GlideView(GlideView&&)                 = delete;
    GlideView& operator=(GlideView&&)      = delete;
    ~GlideView()
    {
        _view.Controls().SetRoot({});
    }

    void SetReducedMotion(bool reduced)
    {
        auto theme          = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion = reduced;
        _view.Controls().SetTheme(theme);
    }
    // The clock moves on; a tick is delivered when the host asked for one. Returns whether it was.
    bool Advance(uint64_t milliseconds)
    {
        _now += milliseconds;
        if (! AnimationRequested(_view.GetAnimationRequest()))
            return false;
        static_cast<void>(_view.AdvanceAnimation(_now));
        return true;
    }
    void Frame()
    {
        Hr(_view.Prepare(_width, _height, _dpi), "glide preparation");
        _gpu.Bind();
        Hr(_view.Composite(_gpu.context.get(), _gpu.Viewport()), "glide composition");
    }
    [[nodiscard]] uint64_t NowUs() const noexcept
    {
        return DxUi::Detail::AnimationClockUs(_view.Controls().GetAnimationTickMs());
    }
    [[nodiscard]] bool Moving() const noexcept
    {
        return _tree->DebugGetExpansionAnimationItemId().has_value();
    }
    [[nodiscard]] DxUi::Tree& Tree() noexcept
    {
        return *_tree;
    }
    [[nodiscard]] float PixelsPerDip() const noexcept
    {
        return _dpi / 96.0f;
    }
    [[nodiscard]] DxUi::EmbeddedHost& View() noexcept
    {
        return _view;
    }

private:
    GraphicsFixture _gpu;
    PerformanceFixtures::Fx9::SyntheticTreeModel _model;
    DxUi::EmbeddedHost _view; // destroyed before the model it borrows
    DxUi::Tree* _tree = nullptr;
    float _dpi        = 96.0f;
    UINT _width = 0u, _height = 0u;
    uint64_t _now = PerformanceFixtures::kClockOriginMs;
};

// One toggle played at `rate` from its request to 300 ms after it settles: what the gate counts.
struct GlidePlay
{
    size_t animatedFrames       = 0u; // frames after the toggle's own frame that started with the glide running
    size_t allocatingFrames     = 0u; // of those, frames that allocated
    size_t allocatingLayoutFree = 0u; // of those, frames that allocated and created no text layout (a row new to the view)
    uint64_t allocations        = 0u; // over the animated frames
    uint64_t textLayoutsCreated = 0u; // over the animated frames: rows that came into view
    uint64_t layoutCalls        = 0u; // Measure and Arrange calls over the animated frames
    uint64_t recordCopies       = 0u; // row records copied or kept, toggle included
    size_t ticksAfterSettle     = 0u;
    size_t heldBytes            = 0u; // the glide's block and buffers, after the toggle
    uint64_t ghostBytes         = 0u;
    uint64_t settleMs           = 0u;   // from the toggle to the frame at which the glide had landed
    float worstSeamPx           = 0.0f; // the largest gap or overlap between a collapse's picture and the rows below it, device px
    float worstSnapPx           = 0.0f; // the largest distance of a drawn offset from a whole device pixel
    float worstGapPx            = 0.0f; // the largest gap above a moving segment (rows pulled down past the row above them)
};

// The drawer look at one instant (point 3c): each segment's offset is a whole number of device pixels; rows below a band
// never part from the rows above (an inserting band's rows start under the row above and slide out); a collapse's picture
// covers from the row above down to the rows below with no gap and no overlap.
inline void MeasureGlideGeometry(const DxUi::TreeGlideGeometry& geometry, float pixelsPerDip, GlidePlay& play)
{
    for (size_t segment = 0u; segment <= geometry.bandCount; ++segment)
    {
        const float pixels = geometry.offsetDip[segment] * pixelsPerDip;
        play.worstSnapPx   = (std::max)(play.worstSnapPx, std::abs(pixels - std::round(pixels)));
        if (segment == 0u || segment == geometry.ghostSegment)
            continue;
        play.worstGapPx = (std::max)(play.worstGapPx, (geometry.offsetDip[segment] - geometry.offsetDip[segment - 1u]) * pixelsPerDip);
    }
    if (geometry.ghostSegment != 0u)
    {
        play.worstSeamPx = (std::max)(play.worstSeamPx, std::abs(geometry.ghostDest.bottom - geometry.ghostRowsBelowTop) * pixelsPerDip);
        play.worstGapPx  = (std::max)(play.worstGapPx, (geometry.ghostDest.top - geometry.ghostClipTop) * pixelsPerDip);
        // The rows below never slide under the row above the picture.
        play.worstGapPx = (std::max)(play.worstGapPx, (geometry.ghostClipTop - geometry.ghostRowsBelowTop) * pixelsPerDip);
    }
}

inline GlidePlay PlayToggle(GlideView& glide, size_t visibleRow, bool expand, unsigned rate)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    GlidePlay play;
    {
        const DxUi::Detail::WorkCounterScope scope;
        Check(glide.Tree().RequestExpandedState(visibleRow, expand), "the glide's toggle is applied");
        glide.Frame();
        const auto work   = scope.Delta();
        play.recordCopies = work.lists.treeExpansionRecordCopies + work.lists.treeExpansionRecords;
    }
    Check(glide.Moving(), "the toggle glides");
    MeasureGlideGeometry(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()), glide.PixelsPerDip(), play);
    play.heldBytes    = DxUi::TreeTransitionAccess::HeldBytes(glide.Tree());
    play.ghostBytes   = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
    bool landed       = false;
    uint64_t landedMs = 0u;
    for (size_t step = 1u; step < 1'000u; ++step)
    {
        const bool movingBefore = glide.Moving();
        const DxUi::Detail::WorkCounterScope scope;
        const bool wasCounting   = countAllocations;
        const size_t allocBefore = allocations;
        countAllocations         = true;
        const bool ticked        = glide.Advance(Fx11::FrameTimeMs(rate, step) - Fx11::FrameTimeMs(rate, step - 1u));
        glide.Frame();
        countAllocations  = wasCounting;
        const size_t made = allocations - allocBefore;
        const auto work   = scope.Delta();
        const uint64_t layout =
            work.layout.measureCacheHits + work.layout.measureCacheMisses + work.layout.arrangedChildren + work.layout.intrinsicArrangements;
        play.recordCopies += work.lists.treeExpansionRecordCopies + work.lists.treeExpansionRecords;
        if (movingBefore)
        {
            MeasureGlideGeometry(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()), glide.PixelsPerDip(), play);
            ++play.animatedFrames;
            play.allocations += made;
            play.textLayoutsCreated += work.resources.textLayout.created;
            play.layoutCalls += layout;
            play.allocatingFrames += made != 0u ? 1u : 0u;
            play.allocatingLayoutFree += made != 0u && work.resources.textLayout.created == 0u ? 1u : 0u;
            if (! glide.Moving())
            {
                landed        = true;
                landedMs      = Fx11::FrameTimeMs(rate, step);
                play.settleMs = landedMs;
            }
        }
        else if (ticked)
            ++play.ticksAfterSettle;
        if (landed && Fx11::FrameTimeMs(rate, step) >= landedMs + 300u)
            break;
    }
    Check(landed, "the glide lands");
    return play;
}

inline void CheckDrawerGeometry(const GlidePlay& play)
{
    Check(play.worstSnapPx <= 1e-3f, "W5.5 drawer: every drawn row offset is a whole number of device pixels");
    Check(play.worstSeamPx <= 1.0f, "W5.5 drawer: a collapse's picture meets the rows below it within a device pixel");
    Check(play.worstGapPx <= 1.0f, "W5.5 drawer: no gap opens above moving rows");
}

// The gate (W5.5 point 4) on 10,000 rows: a folder near the top (row 0) and one in the middle (row 5,000), collapsed and
// expanded at each FX11 rate.
inline void TestTreeGlideGateOnFx11()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (const size_t folder : {size_t{0u}, size_t{100u}})
        for (const unsigned rate : Fx11::kRates)
        {
            GlideView glide(PerformanceFixtures::Fx9::kTreeRows);
            const size_t row = folder * PerformanceFixtures::Fx9::SyntheticTreeModel::kFolderRows;
            if (row > 0u)
            {
                glide.Tree().DebugSetVerticalScrollOffset(static_cast<double>(row - 3u) * 28.0);
                glide.Advance(16u);
                glide.Frame();
            }
            for (const bool expand : {false, true})
            {
                const GlidePlay play = PlayToggle(glide, row, expand, rate);
                std::cout << "W5.5 gate: " << (expand ? "expand" : "collapse") << " of row " << row << " at " << rate << " Hz: lands after " << play.settleMs
                          << " ms, " << play.animatedFrames << " animated frames, " << play.allocations << " allocations in " << play.allocatingFrames
                          << " frames (" << play.allocatingLayoutFree << " without a new text layout), " << play.textLayoutsCreated << " text layouts created, "
                          << play.layoutCalls << " layout calls, " << play.ticksAfterSettle << " ticks after settle, glide " << play.heldBytes
                          << " bytes, ghost " << play.ghostBytes << " bytes, seam " << play.worstSeamPx << " px, gap " << play.worstGapPx << " px\n";
                Check(play.recordCopies == 0u, "W5.5 gate: a toggle copies and keeps no row record");
                Check(play.allocatingLayoutFree == 0u, "W5.5 gate: an animated frame that lays out no row new to the view allocates nothing");
                Check(play.layoutCalls == 0u, "W5.5 gate: no Measure and no Arrange during the glide");
                Check(play.ticksAfterSettle == 0u, "W5.5 gate: no tick after the glide settles");
                Check(expand ? play.ghostBytes == 0u : play.ghostBytes > 0u, "W5.5 gate: a collapse draws its leaving rows from one picture");
                Check(! AnimationRequested(glide.View().GetAnimationRequest()), "W5.5 gate: a settled glide leaves the view idle");
                CheckDrawerGeometry(play);
            }
        }
}

// Point 3c at 150%: the drawer look holds when a DIP is not a whole number of device pixels.
inline void TestTreeGlideDrawerAtOneHundredFiftyPercent()
{
    GlideView glide(1'000u, 144.0f);
    for (const bool expand : {false, true})
    {
        const GlidePlay play = PlayToggle(glide, 0u, expand, 60u);
        std::cout << "W5.5 drawer at 150%: " << (expand ? "expand" : "collapse") << " lands after " << play.settleMs << " ms, seam " << play.worstSeamPx
                  << " px, gap " << play.worstGapPx << " px, snap " << play.worstSnapPx << " px\n";
        CheckDrawerGeometry(play);
    }
}

// Bytes: the glide holds the same at 1,000 and 10,000 rows with the same viewport (its band rule is inline; nothing per row).
inline void TestTreeGlideBytesDoNotGrowWithTheModel()
{
    size_t held[2]{};
    uint64_t ghost[2]{};
    for (size_t index = 0u; index < 2u; ++index)
    {
        GlideView glide(index == 0u ? 1'000u : PerformanceFixtures::Fx9::kTreeRows);
        Check(glide.Tree().RequestExpandedState(0u, false), "the folder collapses");
        held[index]  = DxUi::TreeTransitionAccess::HeldBytes(glide.Tree());
        ghost[index] = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
    }
    std::cout << "W5.5 gate: a collapse holds " << held[0] << " bytes of glide and " << ghost[0] << " bytes of picture at 1,000 rows, " << held[1] << " and "
              << ghost[1] << " at 10,000; sizeof(Tree) " << sizeof(DxUi::Tree) << " bytes\n";
    Check(held[0] > 0u && held[0] == held[1], "W5.5 gate: the glide's bytes do not grow with the model");
    Check(ghost[0] > 0u && ghost[0] == ghost[1], "W5.5 gate: the picture's bytes do not grow with the model");
}

// A second toggle at about half way continues the rows from where they are: the row below the folder keeps its place within
// half a device pixel and its velocity.
inline void TestTreeGlideRetargetKeepsPlaceAndVelocity()
{
    namespace Fx11             = PerformanceFixtures::Fx11;
    constexpr size_t kRow      = 0u;
    constexpr size_t kChildren = PerformanceFixtures::Fx9::SyntheticTreeModel::kFolderRows - 1u;
    for (const bool firstExpand : {false, true})
    {
        GlideView glide(PerformanceFixtures::Fx9::kTreeRows);
        if (firstExpand)
        {
            glide.SetReducedMotion(true);
            Check(glide.Tree().RequestExpandedState(kRow, false), "the folder starts collapsed");
            glide.SetReducedMotion(false);
            glide.Frame();
        }
        Check(glide.Tree().RequestExpandedState(kRow, firstExpand), "the first toggle");
        glide.Frame();
        // About half way: 150 ms into the glide at 60 Hz.
        for (size_t step = 1u; Fx11::FrameTimeMs(60u, step) <= 150u; ++step)
        {
            glide.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u));
            glide.Frame();
        }
        Check(glide.Moving(), "the first glide still runs half way");
        // The first row below the folder: before the second toggle at kRow + 1 (collapsed) or kRow + 1 + 49 (expanded).
        const size_t belowBefore = firstExpand ? kRow + 1u + kChildren : kRow + 1u;
        const size_t belowAfter  = firstExpand ? kRow + 1u : kRow + 1u + kChildren;
        const uint64_t nowUs     = glide.NowUs();
        const auto before        = DxUi::TreeTransitionAccess::RowMotion(glide.Tree(), belowBefore, nowUs);
        Check(glide.Tree().RequestExpandedState(kRow, ! firstExpand), "the second toggle mid-glide");
        Check(glide.Moving(), "the second toggle glides on");
        const auto after        = DxUi::TreeTransitionAccess::RowMotion(glide.Tree(), belowAfter, nowUs);
        const float placeBefore = (static_cast<float>(belowBefore) * 28.0f) + before.value;
        const float placeAfter  = (static_cast<float>(belowAfter) * 28.0f) + after.value;
        std::cout << "W5.5 gate: retarget " << (firstExpand ? "expand then collapse" : "collapse then expand") << ": row below at " << placeBefore << " -> "
                  << placeAfter << " DIP, velocity " << before.velocity << " -> " << after.velocity << " DIP/s\n";
        Check(std::fabs(before.velocity) > 1.0f, "the row below moves when the second toggle comes");
        if (firstExpand && placeAfter < placeBefore - 0.5f)
        {
            // A collapse whose removed rows run past the viewport: its picture ends at the viewport's bottom edge, and the
            // rows below, hidden under that edge before, start there (rather than further down, which would part them from
            // the picture). Seen: they start exactly at the picture's bottom, so they were and stay hidden.
            const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), nowUs);
            Check(geometry.ghostSegment != 0u && std::fabs(geometry.ghostDest.bottom - geometry.ghostRowsBelowTop) <= 1.0f,
                  "W5.5 gate: rows below the viewport start at the bottom of the collapse's picture");
        }
        else
            Check(std::fabs(placeAfter - placeBefore) <= 0.5f, "W5.5 gate: the retarget moves the row below by no more than half a device pixel");
        Check(std::fabs(after.velocity - before.velocity) <= 1.0e-3f * std::fabs(before.velocity), "W5.5 gate: the retarget keeps the row's velocity");
    }
}

// Reduced motion: the toggle lands at once and asks for no tick.
inline void TestTreeGlideReducedMotionLandsAtOnce()
{
    GlideView glide(PerformanceFixtures::Fx9::kTreeRows);
    glide.SetReducedMotion(true);
    for (const bool expand : {false, true})
    {
        Check(glide.Tree().RequestExpandedState(0u, expand), "the toggle under reduced motion");
        glide.Frame();
        Check(! glide.Moving() && DxUi::TreeTransitionAccess::HeldBytes(glide.Tree()) == 0u, "W5.5 gate: reduced motion lands the toggle at once");
        Check(! AnimationRequested(glide.View().GetAnimationRequest()), "W5.5 gate: reduced motion asks for no tick");
    }
}

inline void Run()
{
    TestTreeGlideGateOnFx11();
    TestTreeGlideBytesDoNotGrowWithTheModel();
    TestTreeGlideRetargetKeepsPlaceAndVelocity();
    TestTreeGlideReducedMotionLandsAtOnce();
    TestTreeGlideDrawerAtOneHundredFiftyPercent();
    TestFx9TreeKeysReadOnlyTheFocusedRow();
    TestFx11TreeTransitionsCopyNoRecords();
    TestFx11TreeSlideCreatesLayoutsOnlyForNewRowsEmbedded();
    TestFx11TreeNominalTextBoxDrawsTheSamePixelsEmbedded();
    TestTreeIdIndexBytesPerVisibleRow();
    TestTreePaintRecordStartsAtDefaults();
    TestTreeMotionCasesAreDeterministic();
}
} // namespace TreeDataPathTests
