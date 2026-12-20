#pragma once
// W2.6 Tree data paths on the embedded host (plan Specs/Plans/Done/PerformanceAndMotion_2026-11-13.md): the gate on FX9
// (each navigation key reads the model's row of the focused item and no other), the gate on FX11 (an expand or collapse copies
// no row record and keeps whole records for the removed rows only), the id index's resident bytes, and the frame hashes of
// the collapse and expand transitions that Measurements/PerformanceAndMotion_2026-11-13/W2.6 compares before and after the
// change (--tree-motion-frames). Included once from Embedded.Tests.Embedded.cpp after Embedded.Tests.PerformanceFixtures.h;
// uses Check and Hr from there.
#include "Controls/DxUi.LayoutTransition.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support/Motion.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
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
    // The key also moves the selection; under the stopped clock its fading look would keep the Tree's motion block, which
    // is released at rest. Reduced motion lands that look at once, so the bytes counted are the index's alone.
    auto theme          = DxUi::MakeDefaultThemePalette(false);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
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

// FX11: every expand and collapse at every rate reads its item, the id index of FX11's default-lookup model (every row of the
// model) and the picture's rows, no more, and allocates the same in its own frame at every rate; a collapse's removed rows are
// one picture no larger than the viewport. Named for what it checks (round 3, point 6: re-review finding 7): the index makes
// its read bound the model's size, and the same folder at every rate allocates the same whether or not rows are copied, so
// per-row work is checked by TestTreeGlideCostDoesNotGrowWithTheFolder (folder sizes, a model that answers lookups itself).
inline void TestFx11TreeTransitionsReadTheItemTheIndexAndThePicture()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    LiveFixture live(Fx11::kDefinition, Fx11::kVariants[0]);
    DxUi::Tree* const tree = FindTree(live.instance.View().Controls().GetRoot());
    Check(tree != nullptr, "FX11 has its Tree");
    const D2D1_RECT_F bounds   = tree->GetBounds();
    const size_t viewportRows  = static_cast<size_t>((bounds.bottom - bounds.top) / 28.0f);
    size_t transitionsMeasured = 0u;
    // The allocations of an expand's and a collapse's own frame at 60 Hz; the faster rates make the same.
    std::optional<size_t> firstAllocations[2];
    for (size_t phase = 0u; phase < Fx11::kDefinition.phases.size(); ++phase)
    {
        const bool expand   = phase > 0u && phase < Fx11::kProgressSlide && (phase - 1u) % Fx11::kTransitions == size_t(Fx11::Transition::TreeExpand);
        const bool collapse = phase > 0u && phase < Fx11::kProgressSlide && (phase - 1u) % Fx11::kTransitions == size_t(Fx11::Transition::TreeCollapse);
        for (size_t step = 0u; step < Fx11::kDefinition.phases[phase].steps; ++step)
        {
            const bool toggle        = (expand || collapse) && step == 0u;
            const size_t allocBefore = allocations;
            countAllocations         = toggle;
            const auto work          = live.Step(phase, step);
            countAllocations         = false;
            if (toggle)
            {
                ++transitionsMeasured;
                const size_t made = allocations - allocBefore;
                std::cout << "W5.5: FX11 " << Fx11::kDefinition.phases[phase].name << " toggle frame: " << work.lists.treeItemReads << " rows read (viewport "
                          << viewportRows << " rows), " << made << " allocations\n";
                // The toggled item before and after the change, the id index of this default-lookup model (one read per row
                // after the change) and, for a collapse, the removed rows its picture shows: within the rows before the
                // change and the viewport's twice. A record kept or copied per row would not change this, the allocations
                // would: the same transition allocates the same in its own frame at every rate.
                constexpr size_t kModelRows = Fx11::MotionTreeModel::kFolders * (1u + Fx11::MotionTreeModel::kChildren);
                Check(work.lists.treeItemReads <= 2u + (2u * (viewportRows + 1u)) + kModelRows,
                      "an FX11 expand or collapse reads its item, the id index and the picture's rows only");
                // The 30 Hz expand is the tree's first toggle: its lookup first learns that the model keeps the default lookup
                // (Tree item lookup), and the index is built from the next toggle on, so the rates are compared from 60 Hz.
                if ((phase - 1u) / Fx11::kTransitions > 0u)
                {
                    std::optional<size_t>& first = firstAllocations[expand ? 0u : 1u];
                    if (! first)
                        first = made;
                    Check(made == *first, "an FX11 expand or collapse allocates the same in its own frame at every rate");
                }
                // A collapse draws its removed rows from one picture of those the viewport shows (no more than the viewport's
                // rows: at most the tree's width by its viewport's height); an expand makes none.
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
// place (Fx9::SyntheticTreeModel). A folder every 50 rows, each with 49 rows below it. BasicGlideView takes any model that is
// also its delegate and has Bind(Tree*). Made with InParentPanel, the Tree sits in a Panel over the whole view (Parent()), the
// one a test moves.
// Made with InPageHost, the Tree is the page of a PageHost (Pages()) with the Tree's bounds.
struct InParentPanel
{
};
struct InPageHost
{
};
template <typename Model> class BasicGlideView
{
    struct Build
    {
        bool inParentPanel = false;
        bool inPageHost    = false;
    };

public:
    template <typename... Args> explicit BasicGlideView(float dpi, Args&&... args) : BasicGlideView(Build{}, dpi, std::forward<Args>(args)...)
    {
    }
    template <typename... Args>
    BasicGlideView(InParentPanel, float dpi, Args&&... args) : BasicGlideView(Build{.inParentPanel = true}, dpi, std::forward<Args>(args)...)
    {
    }
    template <typename... Args>
    BasicGlideView(InPageHost, float dpi, Args&&... args) : BasicGlideView(Build{.inPageHost = true}, dpi, std::forward<Args>(args)...)
    {
    }

private:
    template <typename... Args> BasicGlideView(Build build, float dpi, Args&&... args) : _model(std::forward<Args>(args)...), _dpi(dpi)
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
        auto root           = std::make_unique<DxUi::Panel>();
        DxUi::Panel* holder = root.get();
        if (build.inParentPanel)
        {
            _parent = root->AddChild<DxUi::Panel>();
            _parent->SetBounds(D2D1::RectF(0.0f, 0.0f, static_cast<float>(variant.width), static_cast<float>(variant.height)));
            holder = _parent;
        }
        const D2D1_RECT_F treeBounds = D2D1::RectF(8.0f, 8.0f, 308.0f, static_cast<float>(variant.height) - 8.0f);
        if (build.inPageHost)
        {
            _pages = holder->AddChild<DxUi::PageHost>();
            _pages->SetBounds(treeBounds);
            auto page = std::make_unique<DxUi::Tree>();
            _tree     = page.get();
            _pages->SetPage(std::move(page));
        }
        else
            _tree = holder->AddChild<DxUi::Tree>();
        _tree->SetBounds(treeBounds);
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

public:
    BasicGlideView(const BasicGlideView&)            = delete;
    BasicGlideView& operator=(const BasicGlideView&) = delete;
    BasicGlideView(BasicGlideView&&)                 = delete;
    BasicGlideView& operator=(BasicGlideView&&)      = delete;
    ~BasicGlideView()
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
    [[nodiscard]] DxUi::Panel* Parent() noexcept
    {
        return _parent;
    }
    [[nodiscard]] DxUi::PageHost* Pages() noexcept
    {
        return _pages;
    }
    [[nodiscard]] float PixelsPerDip() const noexcept
    {
        return _dpi / 96.0f;
    }
    [[nodiscard]] DxUi::EmbeddedHost& View() noexcept
    {
        return _view;
    }
    [[nodiscard]] Model& GetModel() noexcept
    {
        return _model;
    }
    [[nodiscard]] GraphicsFixture& Gpu() noexcept
    {
        return _gpu;
    }
    // The last composited frame (BGRA, Width() pixels a row).
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        std::vector<uint8_t> pixels;
        Hr(_gpu.Read(pixels), "glide readback");
        return pixels;
    }
    [[nodiscard]] UINT Width() const noexcept
    {
        return _width;
    }
    [[nodiscard]] bool TickRequested() noexcept
    {
        return AnimationRequested(_view.GetAnimationRequest());
    }

private:
    GraphicsFixture _gpu;
    Model _model;
    DxUi::EmbeddedHost _view; // destroyed before the model it borrows
    DxUi::Tree* _tree      = nullptr;
    DxUi::Panel* _parent   = nullptr;
    DxUi::PageHost* _pages = nullptr;
    float _dpi             = 96.0f;
    UINT _width = 0u, _height = 0u;
    uint64_t _now = PerformanceFixtures::kClockOriginMs;
};

class GlideView final : public BasicGlideView<PerformanceFixtures::Fx9::SyntheticTreeModel>
{
public:
    explicit GlideView(size_t rows, float dpi = 96.0f) : BasicGlideView(dpi, rows)
    {
    }
    GlideView(const GlideView&)            = delete;
    GlideView& operator=(const GlideView&) = delete;
    GlideView(GlideView&&)                 = delete;
    GlideView& operator=(GlideView&&)      = delete;
    ~GlideView()                           = default;
};

// W5.5 (review M6): what an animated frame may allocate for each text layout it creates (a row new to the view). Measured
// with allocation call stacks on FX11's expands (Debug): a layout's entry in the host's layout table, its glyph-run capture
// and that capture's two vectors (their debug proxies), and the table's text storage when it grows; nothing else. The first
// fading row in a host allocates nothing either: the host sizes its transition brush table outside animated frames (round 2b).
inline constexpr uint64_t kAllocationsPerNewLayout = 5u;
inline constexpr int64_t kFirstFadeAllocations     = 0;

// One toggle played at `rate` from its request to 300 ms after it settles: what the gate counts.
struct GlidePlay
{
    size_t animatedFrames        = 0u; // frames after the toggle's own frame that started with the glide running
    size_t allocatingFrames      = 0u; // of those, frames that allocated
    size_t allocatingLayoutFree  = 0u; // of those, frames that allocated and created no text layout (a row new to the view)
    uint64_t allocations         = 0u; // over the animated frames
    uint64_t textLayoutsCreated  = 0u; // over the animated frames: rows that came into view
    uint64_t layoutCalls         = 0u; // Measure and Arrange calls over the animated frames
    uint64_t toggleReads         = 0u; // model rows the toggle and its own frame read outside Paint (the picture's included)
    size_t toggleAllocations     = 0u; // C++ allocations of the toggle and its own frame
    int64_t worstNewLayoutExcess = 0;  // over the animated frames: the most a frame allocated beyond kAllocationsPerNewLayout a layout
    size_t ticksAfterSettle      = 0u;
    uint64_t chevronLandsMs      = 0u; // from the toggle to the instant its chevron lands (spring.control, W5.4)
    uint64_t lastTickMs          = 0u; // the last frame that ticked
    size_t heldBytes             = 0u; // the glide's block and buffers, after the toggle
    uint64_t ghostBytes          = 0u;
    uint64_t settleMs            = 0u;   // from the toggle to the frame at which the glide had landed
    float worstSeamPx            = 0.0f; // the largest gap or overlap between a collapse's picture and the rows below it, device px
    float worstSnapPx            = 0.0f; // the largest distance of a drawn offset from a whole device pixel
    float worstGapPx             = 0.0f; // the largest gap above a moving segment (rows pulled down past the row above them)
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

// Round 3, point 6: the call stacks of the allocations an animated frame makes, when asked (raw frames kept in the hook, which
// must not allocate; named after the frame by PrintAllocationStacks).
struct AllocationStacks
{
    static constexpr size_t kStacks = 16u, kFrames = 28u;
    std::array<std::array<void*, kFrames>, kStacks> frames{};
    std::array<USHORT, kStacks> depth{};
    std::array<size_t, kStacks> bytes{};
    size_t seen = 0u;
};
inline thread_local AllocationStacks* g_allocationStacks = nullptr;
inline void CaptureAllocationStack(size_t bytes)
{
    AllocationStacks* const stacks = g_allocationStacks;
    if (! stacks)
        return;
    if (stacks->seen < AllocationStacks::kStacks)
    {
        stacks->bytes[stacks->seen] = bytes;
        stacks->depth[stacks->seen] = CaptureStackBackTrace(2u, static_cast<DWORD>(AllocationStacks::kFrames), stacks->frames[stacks->seen].data(), nullptr);
    }
    ++stacks->seen;
}
// Prints the stacks and returns how many allocations were not the host's layout table laying a row's text out (a stack through
// TextLayoutCacheAccess: its entries and their text storage grow with the strings it holds). Stacks past kStacks count as not.
inline size_t PrintAllocationStacks(const AllocationStacks& stacks)
{
    static const bool initialized = SymInitialize(GetCurrentProcess(), nullptr, TRUE) != FALSE;
    static_cast<void>(initialized);
    size_t unattributed = stacks.seen > AllocationStacks::kStacks ? stacks.seen - AllocationStacks::kStacks : 0u;
    for (size_t stack = 0u; stack < (std::min)(stacks.seen, AllocationStacks::kStacks); ++stack)
    {
        bool layout = false;
        for (USHORT index = 0u; index < stacks.depth[stack]; ++index)
        {
            alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 256u> buffer{};
            auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen   = 255u;
            DWORD64 displacement = 0u;
            if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stacks.frames[stack][index]), &displacement, symbol))
                layout = layout || std::string_view(symbol->Name).find("TextLayoutCacheAccess") != std::string_view::npos;
        }
        unattributed += layout ? 0u : 1u;
        std::cout << "  allocation of " << stacks.bytes[stack] << " bytes (" << (layout ? "the layout table" : "NOT a layout") << "):";
        for (USHORT index = 0u; index < stacks.depth[stack]; ++index)
        {
            alignas(SYMBOL_INFO) std::array<char, sizeof(SYMBOL_INFO) + 256u> buffer{};
            auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer.data());
            symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol->MaxNameLen   = 255u;
            DWORD64 displacement = 0u;
            if (SymFromAddr(GetCurrentProcess(), reinterpret_cast<DWORD64>(stacks.frames[stack][index]), &displacement, symbol))
                std::cout << "\n    <- " << symbol->Name;
        }
        std::cout << "\n";
    }
    return unattributed;
}

inline GlidePlay PlayToggle(GlideView& glide, size_t visibleRow, bool expand, unsigned rate, AllocationStacks* stacks = nullptr)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    GlidePlay play;
    const uint64_t toggleUs = glide.NowUs(); // the host's clock at the toggle: the chevron's start
    {
        const DxUi::Detail::WorkCounterScope scope;
        const bool wasCounting   = countAllocations;
        const size_t allocBefore = allocations;
        countAllocations         = true;
        Check(glide.Tree().RequestExpandedState(visibleRow, expand), "the glide's toggle is applied");
        glide.Frame();
        countAllocations       = wasCounting;
        play.toggleAllocations = allocations - allocBefore;
        play.toggleReads       = scope.Delta().lists.treeItemReads;
    }
    Check(glide.Moving(), "the toggle glides");
    MeasureGlideGeometry(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()), glide.PixelsPerDip(), play);
    play.heldBytes    = DxUi::TreeTransitionAccess::HeldBytes(glide.Tree());
    play.ghostBytes   = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
    bool landed       = false;
    uint64_t landedMs = 0u;
    // The toggled row's chevron turns beside the glide under spring.control (W5.4), from rest over one span, and lands after
    // it: its ticks are its own until the frame that lands it, and none may follow that frame.
    DxUi::Detail::MotionValue chevron(expand ? 0.0f : 1.0f, DxUi::Detail::MotionToken::SpringControl);
    chevron.Retarget(expand ? 1.0f : 0.0f, 0u, DxUi::MotionPolicy{false});
    const uint64_t chevronLandsMs = (chevron.SettleUs() + 999u) / 1'000u;
    play.chevronLandsMs           = chevronLandsMs;
    uint64_t previousUs           = toggleUs; // the host's clock at the frame before
    for (size_t step = 1u; step < 1'000u; ++step)
    {
        const bool movingBefore = glide.Moving();
        const DxUi::Detail::WorkCounterScope scope;
        const bool wasCounting   = countAllocations;
        const size_t allocBefore = allocations;
        countAllocations         = true;
        const bool wasLive       = countLiveBytes;
        const auto wasObserver   = liveBlockObserver;
        if (stacks && movingBefore)
        {
            g_allocationStacks = stacks;
            countLiveBytes     = true;
            liveBlockObserver  = &CaptureAllocationStack;
        }
        const bool ticked = glide.Advance(Fx11::FrameTimeMs(rate, step) - Fx11::FrameTimeMs(rate, step - 1u));
        glide.Frame();
        countLiveBytes     = wasLive;
        liveBlockObserver  = wasObserver;
        g_allocationStacks = nullptr;
        countAllocations   = wasCounting;
        const size_t made  = allocations - allocBefore;
        const auto work    = scope.Delta();
        const uint64_t layout =
            work.layout.measureCacheHits + work.layout.measureCacheMisses + work.layout.arrangedChildren + work.layout.intrinsicArrangements;
        if (movingBefore)
        {
            MeasureGlideGeometry(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()), glide.PixelsPerDip(), play);
            ++play.animatedFrames;
            play.allocations += made;
            play.textLayoutsCreated += work.resources.textLayout.created;
            play.layoutCalls += layout;
            play.allocatingFrames += made != 0u ? 1u : 0u;
            play.allocatingLayoutFree += made != 0u && work.resources.textLayout.created == 0u ? 1u : 0u;
            play.worstNewLayoutExcess =
                (std::max)(play.worstNewLayoutExcess,
                           static_cast<int64_t>(made) - static_cast<int64_t>(kAllocationsPerNewLayout * work.resources.textLayout.created));
            if (! glide.Moving())
            {
                landed        = true;
                landedMs      = Fx11::FrameTimeMs(rate, step);
                play.settleMs = landedMs;
            }
        }
        if (ticked)
            play.lastTickMs = Fx11::FrameTimeMs(rate, step);
        if (! movingBefore && ticked && previousUs - toggleUs >= chevron.SettleUs())
            ++play.ticksAfterSettle;
        previousUs = glide.NowUs();
        if (landed && Fx11::FrameTimeMs(rate, step) >= (std::max)(landedMs, chevronLandsMs) + 300u)
            break;
    }
    Check(landed, "the glide lands");
    return play;
}

// W5.5 (review M5): when a glide from rest lands, at `rate`. A linear spring's first arrival does not depend on its distance:
// every band of spring.spatial arrives about 283 ms after the toggle, and comes within half a device pixel of its place a
// little before (the farther it travels, the closer to its arrival). The window starts there (280 ms) and ends two frame
// periods after 283 ms: the first frame sampled at or after that moment draws the rows at their place, and the tick of the
// frame after it lands the glide (seen: 333 ms at 30 Hz, 300 at 60, 292 at 144, 283 to 288 at 240). So it is as wide as two
// frames at that rate, and the same at any row count.
struct LandingWindow
{
    uint64_t earliestMs = 0u, latestMs = 0u;
};
[[nodiscard]] constexpr LandingWindow GlideLandingWindow(unsigned rate) noexcept
{
    return LandingWindow{280u, 283u + (2u * ((1'000u + rate - 1u) / rate))};
}
inline void CheckLandingWindow(uint64_t settleMs, unsigned rate, const char* what)
{
    const LandingWindow window = GlideLandingWindow(rate);
    if (settleMs < window.earliestMs || settleMs > window.latestMs)
        std::cerr << "W5.5: " << what << " at " << rate << " Hz landed after " << settleMs << " ms, outside [" << window.earliestMs << ", " << window.latestMs
                  << "]\n";
    Check(settleMs >= window.earliestMs && settleMs <= window.latestMs, "W5.5 gate: a glide lands about 283 ms after its toggle, at any row count");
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
            const D2D1_RECT_F treeBounds   = glide.Tree().GetBounds();
            const uint64_t viewportRows    = static_cast<uint64_t>(std::ceil((treeBounds.bottom - treeBounds.top) / 28.0f)) + 1u;
            const uint64_t toggleReadBound = (2u * (viewportRows + 1u)) + 8u; // as TestTreeLargeFolderCollapseReadsOnlyTheViewport
            const size_t row               = folder * PerformanceFixtures::Fx9::SyntheticTreeModel::kFolderRows;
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
                          << play.layoutCalls << " layout calls, " << play.ticksAfterSettle << " ticks after settle (chevron lands at " << play.chevronLandsMs
                          << " ms, last tick at " << play.lastTickMs << " ms), glide " << play.heldBytes << " bytes, ghost " << play.ghostBytes
                          << " bytes, seam " << play.worstSeamPx << " px, gap " << play.worstGapPx << " px; the toggle's frame read " << play.toggleReads
                          << " rows (bound " << toggleReadBound << ") and allocated " << play.toggleAllocations << " times; worst animated frame "
                          << play.worstNewLayoutExcess << " allocations beyond " << kAllocationsPerNewLayout << " a new layout\n";
                // W5.5 (review M4): what a kept or copied row record would show. A toggle reads the toggled item and the rows its
                // picture shows (H1: at most a viewport's and one more per band, twice), never the folder's or the model's rows,
                // and its own frame's allocations do not grow with the folder (TestTreeGlideCostDoesNotGrowWithTheFolder).
                Check(play.toggleReads <= toggleReadBound, "W5.5 gate: a toggle reads no more rows than the viewport shows");
                CheckLandingWindow(play.settleMs, rate, expand ? "an expand of 49 rows" : "a collapse of 49 rows");
                Check(play.allocatingLayoutFree == 0u, "W5.5 gate: an animated frame that lays out no row new to the view allocates nothing");
                Check(play.worstNewLayoutExcess <= kFirstFadeAllocations,
                      "W5.5 gate: an animated frame allocates only for the rows new to the view it lays out (at most kAllocationsPerNewLayout each)");
                Check(play.layoutCalls == 0u, "W5.5 gate: no Measure and no Arrange during the glide");
                Check(play.ticksAfterSettle == 0u, "W5.5 gate: no tick after the glide settles");
                Check(expand ? play.ghostBytes == 0u : play.ghostBytes > 0u, "W5.5 gate: a collapse draws its leaving rows from one picture");
                Check(! AnimationRequested(glide.View().GetAnimationRequest()), "W5.5 gate: a settled glide leaves the view idle");
                CheckDrawerGeometry(play);
            }
            // Round 3, point 6 (re-review finding 6): the allowance per new layout above cannot show a stray allocation in a
            // frame that lays rows out. The same toggles again, the host's layout table now grown (its entries and glyph-run
            // captures are reused): every allocation of their animated frames is captured with its call stack, and each must be
            // the layout table laying a row's text out (seen: its text storage growing once, 80 bytes, on the repeated expand);
            // the rest is 0.
            for (const bool expand : {false, true})
            {
                AllocationStacks stacks;
                const GlidePlay again = PlayToggle(glide, row, expand, rate, &stacks);
                std::cout << "W5.5 r3 point 6: the same " << (expand ? "expand" : "collapse") << " of row " << row << " again at " << rate
                          << " Hz: " << again.animatedFrames << " animated frames, " << again.textLayoutsCreated << " text layouts created, "
                          << again.allocations << " allocations in " << again.allocatingFrames << " frames\n";
                // An allocation the hook did not see (not a plain operator new) counts as not a layout's.
                const size_t unseen = again.allocations > stacks.seen ? again.allocations - stacks.seen : 0u;
                const size_t rest   = PrintAllocationStacks(stacks) + unseen;
                std::cout << "W5.5 r3 point 6: " << rest << " of those allocations are not the layout table laying a row out\n";
                Check(rest == 0u, "W5.5 r3 point 6: an animated frame allocates nothing but the layout table's storage for the rows it lays out");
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
            // the picture). M7: the row below was below the viewport's bottom edge before and is at that edge after, within
            // half a device pixel; the picture's bottom meets it. The viewport in content coordinates: the tree's bounds less
            // its content inset at the top and the bottom (the same, Tree::GetContentRect).
            const D2D1_RECT_F bounds   = glide.Tree().GetBounds();
            const float inset          = glide.Tree().GetVisibleItemHitRect(kRow)->top - bounds.top;
            const float viewportBottom = (bounds.bottom - bounds.top) - (2.0f * inset);
            const float halfPixel      = 0.5f / glide.PixelsPerDip();
            std::cout << "W5.5 gate: retarget expand then collapse: viewport bottom " << viewportBottom << " DIP\n";
            Check(placeBefore >= viewportBottom - halfPixel, "W5.5 gate: the row below a collapse whose rows run past the viewport was hidden below it");
            Check(std::fabs(placeAfter - viewportBottom) <= halfPixel, "W5.5 gate: that row starts at the viewport's bottom edge after the retarget");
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

// ---- W5.5 review corrections (round 1) ---------------------------------------------------------------------------------
// Top-level folders, each with `children` rows of depth 1 of which one (`subAt`) may be a folder of `subChildren` rows of depth
// 2, then `tail` top-level rows. It counts its row reads and answers lookups by id itself. Its delegate applies a toggle and
// publishes it, refuses it (publishes the rows unchanged: the supported refused toggle) or loses the item (publishes rows without
// the toggled folder: the request fails).
class FolderGlideModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    static constexpr size_t kNone = static_cast<size_t>(-1);
    struct Folder
    {
        size_t children  = 0u;
        bool expanded    = false;
        size_t subAt     = kNone;
        size_t subChild  = 0u; // the subfolder's row count
        bool subExpanded = false;
        bool gone        = false;
    };
    enum class Answer : uint8_t
    {
        Apply,
        Refuse,
        Lose,
        Later, // changes nothing and publishes nothing now (a delegate that loads the children later)
    };

    FolderGlideModel(std::vector<Folder> folders, size_t tail) : _folders(std::move(folders)), _tail(tail)
    {
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _tree = tree;
    }
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        size_t count = _tail;
        for (const Folder& folder : _folders)
            count += folder.gone ? 0u : 1u + Shown(folder);
        return count;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        ++reads;
        if (onRead)
            onRead(visibleIndex);
        item         = {};
        size_t index = visibleIndex;
        for (size_t folder = 0u; folder < _folders.size(); ++folder)
        {
            const Folder& at = _folders[folder];
            if (at.gone)
                continue;
            if (index == 0u)
            {
                item.id          = FolderId(folder);
                item.text        = L"Folder " + std::to_wstring(folder);
                item.hasChildren = true;
                item.expanded    = at.expanded;
                return;
            }
            --index;
            const size_t shown = Shown(at);
            if (index < shown)
            {
                const bool subOpen = at.subAt < at.children && at.subExpanded;
                if (subOpen && index > at.subAt && index <= at.subAt + at.subChild)
                {
                    const size_t sub = index - at.subAt - 1u;
                    item.id          = FolderId(folder) + (uint64_t{1} << 31u) + sub;
                    item.parentId    = FolderId(folder) + 1u + at.subAt;
                    item.depth       = 2u;
                    item.text        = L"Leaf " + std::to_wstring(folder) + L"." + std::to_wstring(sub);
                    return;
                }
                const size_t child = subOpen && index > at.subAt ? index - at.subChild : index;
                item.id            = FolderId(folder) + 1u + child;
                item.parentId      = FolderId(folder);
                item.depth         = 1u;
                item.text          = L"Entry " + std::to_wstring(folder) + L"." + std::to_wstring(child);
                if (folder == 0u && child == renamedEntry)
                    item.text += L" renamed";
                item.hasChildren = child == at.subAt;
                item.expanded    = item.hasChildren && at.subExpanded;
                return;
            }
            index -= shown;
        }
        item.id   = (uint64_t{1} << 48u) + index;
        item.text = L"Tail " + std::to_wstring(index);
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t id) const noexcept override
    {
        size_t base = 0u;
        for (size_t folder = 0u; folder < _folders.size(); ++folder)
        {
            const Folder& at = _folders[folder];
            if (at.gone)
                continue;
            const uint64_t folderId = FolderId(folder);
            const size_t shown      = Shown(at);
            if (id == folderId)
                return base;
            const bool subOpen = at.subAt < at.children && at.subExpanded;
            if (at.expanded && id > folderId && id <= folderId + at.children)
            {
                const auto child = static_cast<size_t>(id - folderId - 1u);
                return base + 1u + child + (subOpen && child > at.subAt ? at.subChild : 0u);
            }
            const uint64_t subBase = folderId + (uint64_t{1} << 31u);
            if (at.expanded && subOpen && id >= subBase && id < subBase + at.subChild)
                return base + 1u + at.subAt + 1u + static_cast<size_t>(id - subBase);
            base += 1u + shown;
        }
        const uint64_t tailBase = uint64_t{1} << 48u;
        if (id >= tailBase && id < tailBase + _tail)
            return base + static_cast<size_t>(id - tailBase);
        return std::nullopt;
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        ++toggles;
        if (answer == Answer::Later)
            return;
        for (size_t folder = 0u; folder < _folders.size(); ++folder)
        {
            Folder& at = _folders[folder];
            if (answer == Answer::Lose && itemId == FolderId(folder))
                at.gone = true;
            else if (answer == Answer::Apply && itemId == FolderId(folder))
                at.expanded = expanded;
            else if (answer == Answer::Apply && oneOpen && ! expanded && folder > 0u && itemId == FolderId(folder - 1u))
                at.expanded = true; // one always open: collapsing a top-level folder opens the next one
            else if (answer == Answer::Apply && accordion && expanded && itemId >= FolderId(0u) && (itemId & 0xffff'ffffu) == 0u)
                at.expanded = false; // an accordion: expanding a top-level folder collapses the others
            else if (answer == Answer::Apply && at.subAt < at.children && itemId == FolderId(folder) + 1u + at.subAt)
                at.subExpanded = expanded;
        }
        if (_tree)
            _tree->NotifyDataChanged();
        if (onToggled)
            onToggled(); // after the publication (a delegate that scrolls the new rows into view)
    }
    // A change of the row count outside any toggle (one tail row more), published.
    void AddTailRow()
    {
        ++_tail;
        if (_tree)
            _tree->NotifyDataChanged();
    }
    // Round 5: a delegate that loads a folder's rows again: from now on the folder has `children` rows (applied while it is
    // collapsed, so nothing shown changes and nothing is published).
    void SetChildren(size_t folder, size_t children) noexcept
    {
        _folders[folder].children = children;
    }
    [[nodiscard]] static constexpr uint64_t FolderId(size_t folder) noexcept
    {
        return static_cast<uint64_t>(folder + 1u) << 32u;
    }

    mutable size_t reads = 0u;
    size_t toggles       = 0u;
    size_t renamedEntry  = kNone; // this entry of the first folder reads " renamed" after its text
    Answer answer        = Answer::Apply;
    bool accordion       = false; // expanding a top-level folder collapses the other top-level folders
    bool oneOpen         = false; // round 5: collapsing a top-level folder opens the next top-level folder
    std::function<void(size_t)> onRead;
    std::function<void()> onToggled;

private:
    [[nodiscard]] static size_t Shown(const Folder& folder) noexcept
    {
        if (! folder.expanded)
            return 0u;
        return folder.children + (folder.subAt < folder.children && folder.subExpanded ? folder.subChild : 0u);
    }

    std::vector<Folder> _folders;
    size_t _tail      = 0u;
    DxUi::Tree* _tree = nullptr;
};
using FolderGlideView = BasicGlideView<FolderGlideModel>;

// Steps the view's clock at 60 Hz for about `milliseconds`, a frame each.
inline void PlayFor(FolderGlideView& glide, uint64_t milliseconds)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (size_t step = 1u; Fx11::FrameTimeMs(60u, step) <= milliseconds; ++step)
    {
        static_cast<void>(glide.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u)));
        glide.Frame();
    }
}

// The rows a viewport of the Tree shows (rounded up), and one more.
[[nodiscard]] inline size_t ViewportRows(DxUi::Tree& tree) noexcept
{
    const D2D1_RECT_F bounds = tree.GetBounds();
    return static_cast<size_t>(std::ceil((bounds.bottom - bounds.top) / 28.0f)) + 1u;
}

// Bytes, reads and allocations: a toggle costs the same for a folder of 49 rows and one of 5,000 (both taller than the
// viewport), over a model that answers lookups itself (FolderGlideModel: no id index stands for the reads), and reads no
// more than the viewport's rows. A toggle that kept, copied or walked the folder's rows would read and allocate more for the
// larger one (round 3, point 6: re-review finding 7; before, the model's size varied, not the folder's).
inline void TestTreeGlideCostDoesNotGrowWithTheFolder()
{
    size_t held[2]{};
    uint64_t ghost[2]{};
    size_t toggleAllocations[2][2]{}; // [folder][collapse, expand]: the toggle and its own frame
    uint64_t toggleReads[2][2]{};
    size_t readBound = 0u;
    for (size_t index = 0u; index < 2u; ++index)
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = index == 0u ? 49u : 5'000u, .expanded = true}}, size_t{10u});
        readBound = (2u * (ViewportRows(glide.Tree()) + 1u)) + 8u; // as TestTreeLargeFolderCollapseReadsOnlyTheViewport
        for (const bool expand : {false, true})
        {
            const DxUi::Detail::WorkCounterScope scope;
            const bool wasCounting   = countAllocations;
            const size_t allocBefore = allocations;
            countAllocations         = true;
            Check(glide.Tree().RequestExpandedState(0u, expand), expand ? "the folder expands" : "the folder collapses");
            glide.Frame();
            countAllocations                           = wasCounting;
            toggleAllocations[index][expand ? 1u : 0u] = allocations - allocBefore;
            toggleReads[index][expand ? 1u : 0u]       = scope.Delta().lists.treeItemReads;
            if (! expand)
            {
                held[index]  = DxUi::TreeTransitionAccess::HeldBytes(glide.Tree());
                ghost[index] = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
            }
            for (size_t step = 0u; step < 60u && glide.Moving(); ++step)
            {
                static_cast<void>(glide.Advance(16u));
                glide.Frame();
            }
            Check(! glide.Moving(), "the toggle lands");
        }
    }
    std::cout << "W5.5 gate: a collapse holds " << held[0] << " bytes of glide and " << ghost[0] << " bytes of picture for a folder of 49 rows, " << held[1]
              << " and " << ghost[1] << " for 5,000 (read bound " << readBound << "); sizeof(Tree) " << sizeof(DxUi::Tree)
              << " bytes; the collapse's frame allocates " << toggleAllocations[0][0] << " and " << toggleAllocations[1][0] << " times and reads "
              << toggleReads[0][0] << " and " << toggleReads[1][0] << " rows, the expand's " << toggleAllocations[0][1] << " and " << toggleAllocations[1][1]
              << " times, " << toggleReads[0][1] << " and " << toggleReads[1][1] << " rows\n";
    Check(held[0] > 0u && held[0] == held[1], "W5.5 gate: the glide's bytes do not grow with the folder");
    Check(ghost[0] > 0u && ghost[0] == ghost[1], "W5.5 gate: the picture's bytes do not grow with the folder");
    Check(toggleAllocations[0][0] == toggleAllocations[1][0] && toggleAllocations[0][1] == toggleAllocations[1][1],
          "W5.5 gate: a toggle's own frame allocates the same for a folder of 49 rows and one of 5,000");
    Check(toggleReads[0][0] == toggleReads[1][0] && toggleReads[0][1] == toggleReads[1][1],
          "W5.5 gate: a toggle reads the same rows for a folder of 49 rows and one of 5,000");
    for (const auto& reads : toggleReads)
        Check(reads[0] <= readBound && reads[1] <= readBound, "W5.5 gate: a toggle reads no more rows than the viewport shows");
}

// Where Paint draws row `index` (top, DIPs, the view's coordinates) at the glide's geometry, given the row's top at rest.
[[nodiscard]] inline float DrawnTop(const DxUi::TreeGlideGeometry& geometry, uint64_t index, float restTop) noexcept
{
    size_t segment = 0u;
    while (segment < geometry.bandCount && geometry.bands[segment].from <= index)
        ++segment;
    return restTop + geometry.offsetDip[segment];
}

// H1: a collapse reads and draws the removed rows the viewport shows, not the folder's size. One folder of 100,000 rows.
// (a) expanded, 50 ms later collapsed: its rows are still drawn far above the viewport; (b) at rest, scrolled half way, so the
// folder's own row is above the viewport, collapsed through RequestExpandedState (the keyboard's and UI Automation's call).
// The bound: the rows a viewport shows, read once to find the run and once to draw it, and a few reads of the toggled row.
// TestTreeLargeExpansionSkipsAnimation (the Tree suite) toggles 5,000 rows that never change count: it keeps the check that no
// animation rows are captured; the checks that the toggles commit once, selection stays, and no tick is asked after landing
// are kept here as well.
inline void TestTreeLargeFolderCollapseReadsOnlyTheViewport()
{
    constexpr size_t kChildren = 100'000u;
    bool withinBound[2]{};
    for (const bool scrolled : {false, true})
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = kChildren, .expanded = scrolled}}, size_t{5u});
        FolderGlideModel& model      = glide.GetModel();
        const size_t viewport        = ViewportRows(glide.Tree());
        constexpr uint64_t kSelected = (uint64_t{1} << 48u) + 2u; // a row after the folder
        glide.Tree().SetSelectedItemId(kSelected);
        if (scrolled)
        {
            glide.Tree().DebugSetVerticalScrollOffset(static_cast<double>(kChildren / 2u) * 28.0);
            static_cast<void>(glide.Advance(16u));
            glide.Frame();
        }
        else
        {
            Check(glide.Tree().RequestExpandedState(0u, true), "H1: the large folder expands");
            glide.Frame();
            Check(glide.Moving(), "H1: the large expansion glides");
            PlayFor(glide, 50u);
            Check(glide.Moving(), "H1: 50 ms later the expansion still glides");
        }
        const size_t before = model.reads;
        Check(glide.Tree().RequestExpandedState(0u, false), "H1: the large folder collapses");
        const size_t reads = model.reads - before;
        const size_t bound = (2u * (viewport + 1u)) + 8u;
        std::cout << "W5.5 H1: collapse of 100,000 rows " << (scrolled ? "scrolled past its folder" : "50 ms after its expansion") << " read " << reads
                  << " rows (viewport " << viewport << " rows, bound " << bound << "), picture " << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree())
                  << " bytes\n";
        withinBound[scrolled ? 1u : 0u] = reads <= bound;
        Check(model.toggles == (scrolled ? 1u : 2u) && glide.Tree().IsItemSelected(kSelected), "H1: each toggle commits once and keeps the selection");
        PlayFor(glide, 1'000u);
        Check(! glide.Moving() && ! glide.TickRequested(), "H1: the large toggles leave no tick after landing");
    }
    Check(withinBound[0], "W5.5 H1 a: a collapse mid-expansion reads the removed rows the viewport shows, not the folder's rows");
    Check(withinBound[1], "W5.5 H1 b: a collapse of a folder scrolled above the viewport reads the rows the viewport shows");
    // M5: the same folder expanded and collapsed again from rest lands in the window of FX9's 49-row folder
    // (TestTreeGlideGateOnFx11), at 30 and 60 Hz.
    namespace Fx11 = PerformanceFixtures::Fx11;
    for (const unsigned rate : {30u, 60u})
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = kChildren}}, size_t{5u});
        for (const bool expand : {true, false})
        {
            Check(glide.Tree().RequestExpandedState(0u, expand), "M5: the large folder toggles");
            glide.Frame();
            Check(glide.Moving(), "M5: the large toggle glides");
            uint64_t settleMs = 0u;
            for (size_t step = 1u; step < 200u && settleMs == 0u; ++step)
            {
                static_cast<void>(glide.Advance(Fx11::FrameTimeMs(rate, step) - Fx11::FrameTimeMs(rate, step - 1u)));
                glide.Frame();
                if (! glide.Moving())
                    settleMs = Fx11::FrameTimeMs(rate, step);
            }
            std::cout << "W5.5 M5: " << (expand ? "expand" : "collapse") << " of 100,000 rows at " << rate << " Hz lands after " << settleMs << " ms\n";
            CheckLandingWindow(settleMs, rate, expand ? "an expand of 100,000 rows" : "a collapse of 100,000 rows");
            PlayFor(glide, 100u);
        }
    }
}

// H1 c: the picture of the ordinary case (FX9's 49-row folder at the top) shows what was drawn: the frame at the collapse's
// instant equals the frame before it below the toggled row. Prints its hash (compared before and after the correction).
inline void TestTreeCollapsePictureIsTheRowsAsDrawn()
{
    GlideView glide(1'000u);
    const std::optional<D2D1_RECT_F> folderRow = glide.Tree().GetVisibleItemHitRect(0u);
    Check(folderRow.has_value(), "H1 c: the folder's row is shown");
    const D2D1_RECT_F bounds = glide.Tree().GetBounds();
    const D2D1_RECT_F below  = D2D1::RectF(bounds.left, folderRow->bottom, bounds.right - 16.0f, bounds.bottom - 4.0f);
    const uint64_t rest      = HashRegion(glide.Pixels(), glide.Width(), below, 1.0f);
    Check(glide.Tree().RequestExpandedState(0u, false), "H1 c: the folder collapses");
    glide.Frame();
    Check(glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u, "H1 c: the collapse glides on its picture");
    const uint64_t shown = HashRegion(glide.Pixels(), glide.Width(), below, 1.0f);
    std::cout << "W5.5 H1 c: rows below the folder hash " << std::hex << rest << " at rest, " << shown << " at the collapse's instant" << std::dec << "\n";
    Check(shown == rest, "W5.5 H1 c: the collapse's first frame draws exactly the rows that were drawn");
}

// W10.3: an expanded folder (row 0) whose six children the model has not got (pending), above forty ready rows. Its toggle
// publishes at once.
class PendingFolderGlideModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate, public DxUi::ITreeRowAvailability
{
public:
    static constexpr size_t kChildren = 6u, kTail = 40u;
    // With content: the pending rows also carry a text, an icon, a badge and a tooltip, which the Tree must not use.
    explicit PendingFolderGlideModel(bool withContent = false) noexcept : _withContent(withContent)
    {
    }
    void Bind(DxUi::Tree* tree) noexcept
    {
        _tree = tree;
    }
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 1u + (expanded ? kChildren : 0u) + kTail;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        item = {};
        if (visibleIndex == 0u)
        {
            item.id          = 1u;
            item.text        = L"Folder";
            item.hasChildren = true;
            item.expanded    = expanded;
            return;
        }
        if (expanded && visibleIndex <= kChildren)
        {
            item.id       = 100u + visibleIndex;
            item.parentId = 1u;
            item.depth    = 1u;
            item.text     = _withContent ? L"Secret child row" : L"Child";
            if (_withContent)
            {
                item.iconText    = L"S";
                item.badgeText   = L"Secret badge";
                item.tooltipText = L"Secret tooltip";
            }
            return;
        }
        const size_t tail = visibleIndex - 1u - (expanded ? kChildren : 0u);
        item.id           = 1'000u + tail;
        item.text         = std::format(L"Row {}", tail);
    }
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        const size_t count = GetVisibleItemCount();
        if (maxCount == 0u || first >= count)
            return {DxUi::ModelRowState::Ready, maxCount == 0u ? 0u : 1u};
        const bool pending = expanded && first >= 1u && first <= kChildren;
        const size_t end   = pending ? kChildren + 1u : (expanded && first == 0u ? 1u : count);
        return {pending ? DxUi::ModelRowState::Pending : DxUi::ModelRowState::Ready, (std::min)(maxCount, end - first)};
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool value) override
    {
        if (itemId != 1u || ! _tree)
            return;
        expanded = value;
        _tree->NotifyDataChanged();
    }
    bool expanded = true;

private:
    DxUi::Tree* _tree = nullptr;
    bool _withContent = false;
};

// W10.3: no pending row's content is used by the paint: past the grace, pending rows whose model also fills a text, an icon, a
// badge and a tooltip draw exactly the pixels of pending rows with none (their placeholder bars are laid out without icon or
// badge).
inline void TestTreePendingRowsDrawNoContent()
{
    BasicGlideView<PendingFolderGlideModel> bare(96.0f, false);
    BasicGlideView<PendingFolderGlideModel> filled(96.0f, true);
    uint64_t bars = 0u;
    {
        const DxUi::Detail::WorkCounterScope work;
        for (size_t frame = 0u; frame < 12u; ++frame)
        {
            static_cast<void>(bare.Advance(16u));
            bare.Frame();
            static_cast<void>(filled.Advance(16u));
            filled.Frame();
        }
        bars = work.Delta().lists.treePlaceholderRows;
    }
    Check(bars > 0u, "W10.3: past the grace the pending rows draw their bars");
    const D2D1_RECT_F bounds = bare.Tree().GetBounds();
    const uint64_t bareHash  = HashRegion(bare.Pixels(), bare.Width(), bounds, 1.0f);
    const uint64_t shownHash = HashRegion(filled.Pixels(), filled.Width(), bounds, 1.0f);
    std::cout << "W10.3 pending rows with content hash " << std::hex << shownHash << ", without " << bareHash << std::dec << " (" << bars << " bars)\n";
    Check(shownHash == bareHash, "W10.3: pending rows draw no content of theirs: the same pixels as rows with none");
}

// W10.3: a collapse's picture draws a pending row as the live paint drew it at that instant: within the 150 ms grace without a
// placeholder bar, past it with the bar at the pulse's opacity of that instant.
inline void TestTreeCollapsePictureDrawsPendingRowsAsDrawn()
{
    for (const bool pastGrace : {false, true})
    {
        BasicGlideView<PendingFolderGlideModel> glide(96.0f);
        uint64_t barsAtRest = 0u;
        if (pastGrace)
        {
            const DxUi::Detail::WorkCounterScope work;
            for (size_t frame = 0u; frame < 12u; ++frame)
            {
                static_cast<void>(glide.Advance(16u));
                glide.Frame();
            }
            barsAtRest = work.Delta().lists.treePlaceholderRows;
            Check(barsAtRest > 0u, "W10.3: past the grace the pending rows draw their bars");
        }
        const std::optional<D2D1_RECT_F> folderRow = glide.Tree().GetVisibleItemHitRect(0u);
        Check(folderRow.has_value(), "W10.3: the folder's row is shown");
        const D2D1_RECT_F bounds = glide.Tree().GetBounds();
        const D2D1_RECT_F below  = D2D1::RectF(bounds.left, folderRow->bottom, bounds.right - 16.0f, bounds.bottom - 4.0f);
        const uint64_t rest      = HashRegion(glide.Pixels(), glide.Width(), below, 1.0f);
        const DxUi::Detail::WorkCounterScope work;
        Check(glide.Tree().RequestExpandedState(0u, false), "W10.3: the folder collapses");
        glide.Frame();
        Check(glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u, "W10.3: the collapse glides on its picture");
        const uint64_t shown = HashRegion(glide.Pixels(), glide.Width(), below, 1.0f);
        std::cout << "W10.3 collapse " << (pastGrace ? "past" : "within") << " the grace: " << work.Delta().lists.treePlaceholderRows
                  << " bars in the picture (" << barsAtRest << " at rest), rows below the folder hash " << std::hex << rest << " at rest, " << shown
                  << " at the collapse's instant" << std::dec << "\n";
        Check(shown == rest,
              pastGrace ? "W10.3: past the grace the picture draws the pending rows' bars as drawn"
                        : "W10.3: within the grace the picture draws no placeholder bar, as the live paint");
    }
}

// The largest difference of one colour channel between two frames over `rect` (DIPs at 96 DPI), and how many pixels differ.
struct RegionDifference
{
    int largest      = 0;
    size_t differing = 0u;
    // The pixels that differ by more than 3 levels lie in [leftPx, rightPx) x [topPx, bottomPx) (empty: none).
    size_t leftPx = SIZE_MAX, topPx = SIZE_MAX, rightPx = 0u, bottomPx = 0u;
};
[[nodiscard]] inline RegionDifference CompareRegion(const std::vector<uint8_t>& want,
                                                    const std::vector<uint8_t>& got,
                                                    UINT width,
                                                    const D2D1_RECT_F& rect) noexcept
{
    RegionDifference difference;
    for (auto y = static_cast<size_t>(rect.top); y < static_cast<size_t>(rect.bottom); ++y)
        for (auto x = static_cast<size_t>(rect.left); x < static_cast<size_t>(rect.right); ++x)
        {
            int pixel = 0;
            for (size_t channel = 0u; channel < 4u; ++channel)
            {
                const size_t at = (((y * width) + x) * 4u) + channel;
                pixel           = (std::max)(pixel, std::abs(static_cast<int>(want[at]) - static_cast<int>(got[at])));
            }
            difference.largest = (std::max)(difference.largest, pixel);
            difference.differing += pixel != 0 ? 1u : 0u;
            if (pixel > 3)
            {
                difference.topPx    = (std::min)(difference.topPx, y);
                difference.bottomPx = (std::max)(difference.bottomPx, y + 1u);
                difference.leftPx   = (std::min)(difference.leftPx, x);
                difference.rightPx  = (std::max)(difference.rightPx, x + 1u);
            }
        }
    return difference;
}

// Round 3, point 1 (re-review finding 1): a toggle that reverses its folder's own toggle in flight keeps the fade its rows
// show. A folder of 5 entries above 10 tail rows (a) expands, and 100 ms later (its entries still fading in) collapses: the
// collapse's picture holds the entries without the expansion's fade, which the merged band then applies once (a failing frame
// draws them at about p squared instead of p, a dimming step); (b) collapses, and 100 ms later expands again (a guard). The
// region below the folder's row in the reversing toggle's first frame equals the frame before it: the same instant, so the
// same places and the same alpha. A channel may differ by the rounding of drawing a row through a picture rather than
// directly (kRounding); the fade drawn twice differs by tens of levels.
inline void TestTreeReversedToggleKeepsTheFade()
{
    constexpr int kRounding = 3;
    size_t failing          = 0u;
    for (const bool expandFirst : {true, false})
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 5u, .expanded = ! expandFirst}}, size_t{10u});
        Check(glide.Tree().RequestExpandedState(0u, expandFirst), "point 1: the folder toggles");
        glide.Frame();
        PlayFor(glide, 100u);
        Check(glide.Moving(), "point 1: 100 ms later the first toggle still glides");
        const std::optional<D2D1_RECT_F> folderRow = glide.Tree().GetVisibleItemHitRect(0u);
        Check(folderRow.has_value(), "point 1: the folder's row is shown");
        const D2D1_RECT_F bounds = glide.Tree().GetBounds();
        // The folder's entries and the row below them. Not the viewport's bottom edge: (b)'s expansion makes the content
        // scrollable, so the edge fade over the rows there (W5.7) appears at its first frame, whatever the glide draws.
        const D2D1_RECT_F below =
            D2D1::RectF(bounds.left, folderRow->bottom, bounds.right - 16.0f, (std::min)(bounds.bottom - 4.0f, folderRow->bottom + (6.0f * 28.0f)));
        const std::vector<uint8_t> want = glide.Pixels();
        const auto describe             = [&](const char* when)
        {
            const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
            std::cout << "  " << when << ":";
            for (size_t band = 0u; band < geometry.bandCount; ++band)
                std::cout << " band [" << geometry.bands[band].from << ", " << geometry.bands[band].key << ") kind "
                          << static_cast<int>(geometry.bands[band].kind) << " offset " << geometry.bands[band].offset << " fraction "
                          << geometry.bands[band].fraction << ";";
            std::cout << " picture at " << geometry.ghostDest.top << " (segment " << geometry.ghostSegment << ")\n";
        };
        describe("before");
        Check(glide.Tree().RequestExpandedState(0u, ! expandFirst), "point 1: the folder toggles back");
        glide.Frame();
        describe("after");
        Check(glide.Moving(), "point 1: the reversing toggle glides");
        const bool picture                = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u;
        const RegionDifference difference = CompareRegion(want, glide.Pixels(), glide.Width(), below);
        std::cout << "W5.5 r3 point 1 " << (expandFirst ? "a (collapse reverses an expansion)" : "b (expansion reverses a collapse)") << ": picture " << picture
                  << ", largest channel difference " << difference.largest << ", " << difference.differing
                  << " pixels differ below the folder at the reversing toggle's first frame";
        if (difference.bottomPx != 0u)
            std::cout << " (by more than 3 levels in x [" << difference.leftPx << ", " << difference.rightPx << "), y [" << difference.topPx << ", "
                      << difference.bottomPx << "); region y [" << below.top << ", " << below.bottom << "))";
        std::cout << "\n";
        failing += difference.largest <= kRounding && (! expandFirst || picture) ? 0u : 1u;
    }
    Check(failing == 0u, "W5.5 r3 point 1: a toggle that reverses its folder's toggle in flight draws its rows at the alpha they had");
    // (c) Round 4, point 3 (third review, finding 3): F (5 entries, the second of them G, a folder of 5) expands; 100 ms later
    // G expands; 50 ms later, both still fading in, F collapses. G's band merges into the collapse's too, so a fraction taken
    // from the extent draws the picture at the rows' weighted mean fade (F's entries dimmer, G's leaves dimmer still). The
    // region below F's row (all of its 10 rows fit the viewport: nothing scrolls) in the collapse's first frame equals the
    // frame before it. Each band's fade is printed; a failing frame differs by tens of levels.
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 5u, .subAt = 1u, .subChild = 5u}}, size_t{0u});
        Check(glide.Tree().RequestExpandedState(0u, true), "point 3: F expands");
        glide.Frame();
        PlayFor(glide, 100u);
        Check(glide.Tree().RequestExpandedState(2u, true), "point 3: G expands inside F's revealed range");
        glide.Frame();
        PlayFor(glide, 50u);
        const DxUi::TreeGlideGeometry before = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        Check(glide.Moving() && before.bandCount == 2u, "point 3: both expansions still glide");
        const std::optional<D2D1_RECT_F> folderRow = glide.Tree().GetVisibleItemHitRect(0u);
        const D2D1_RECT_F bounds                   = glide.Tree().GetBounds();
        Check(folderRow.has_value() && folderRow->bottom + (10.0f * 28.0f) <= bounds.bottom - 4.0f, "point 3: F's rows fit the viewport");
        const D2D1_RECT_F below         = D2D1::RectF(bounds.left, folderRow->bottom, bounds.right - 16.0f, folderRow->bottom + (10.0f * 28.0f));
        const std::vector<uint8_t> want = glide.Pixels();
        Check(glide.Tree().RequestExpandedState(0u, false), "point 3: F collapses");
        glide.Frame();
        const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        const bool picture                  = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u;
        const RegionDifference difference   = CompareRegion(want, glide.Pixels(), glide.Width(), below);
        std::cout << "W5.5 r4 point 3 (nested): before, F's fade " << before.bands[0].fraction << " and G's " << before.bands[1].fraction << " (G's leaves at "
                  << before.bands[0].fraction * before.bands[1].fraction << "); after, " << after.bandCount << " band(s), the picture's fade "
                  << (after.bandCount > 0u ? after.bands[0].fraction : 0.0f) << "; picture " << picture << ", largest channel difference " << difference.largest
                  << ", " << difference.differing << " pixels differ below F";
        if (difference.bottomPx != 0u)
            std::cout << " (by more than 3 levels in x [" << difference.leftPx << ", " << difference.rightPx << "), y [" << difference.topPx << ", "
                      << difference.bottomPx << "))";
        std::cout << "\n";
        Check(picture && difference.largest <= kRounding,
              "W5.5 r4 point 3: collapsing a folder still opening with an inner folder still opening keeps every row's alpha");
    }
}

// L4: the picture's paint reads the model; a read that publishes a change of another count ends the glide in flight during
// that paint. The collapse then ends cleanly: nothing reads the released glide (run under the address sanitizer too), the
// rows land and nothing is held or ticked afterwards.
inline void TestTreeCollapsePictureSurvivesAModelThatEndsTheGlide()
{
    FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 49u}}, size_t{10u});
    FolderGlideModel& model = glide.GetModel();
    Check(glide.Tree().RequestExpandedState(0u, true), "L4: the folder expands");
    glide.Frame();
    PlayFor(glide, 100u);
    Check(glide.Moving(), "L4: the expansion still glides when the collapse comes");
    // The first row read a second time during the collapse is read by the picture's paint (the first reads find the run).
    std::vector<size_t> seen;
    bool published = false;
    model.onRead   = [&](size_t index)
    {
        if (published || index == 0u)
            return;
        if (std::find(seen.begin(), seen.end(), index) == seen.end())
        {
            seen.push_back(index);
            return;
        }
        published = true;
        model.AddTailRow();
    };
    static_cast<void>(glide.Tree().RequestExpandedState(0u, false));
    model.onRead = nullptr;
    Check(published, "L4: a read of the picture's paint published a change of another count");
    glide.Frame();
    PlayFor(glide, 1'000u);
    Check(! glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) == 0u && ! glide.TickRequested(),
          "W5.5 L4: the collapse ends cleanly after the model ended its glide during the picture's paint");
    std::cout << "W5.5 L4: the picture's paint survived a model that ended the glide (" << model.GetVisibleItemCount() << " rows)\n";
}

// Plays both views at 60 Hz in step until `test` has landed and one frame more, calling `compare` after each frame.
template <typename Compare> inline size_t PlayInStep(FolderGlideView& reference, FolderGlideView& test, Compare&& compare)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    size_t frames  = 0u;
    for (size_t step = 1u; step < 200u; ++step)
    {
        const bool moving = test.Moving() || reference.Moving();
        const uint64_t ms = Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u);
        static_cast<void>(reference.Advance(ms));
        static_cast<void>(test.Advance(ms));
        reference.Frame();
        test.Frame();
        compare();
        ++frames;
        if (! moving)
            break;
    }
    return frames;
}

// M1 a: collapse A (its picture glides); 50 ms later a collapse of B that the delegate refuses (it publishes B still expanded).
// Every frame until the landing equals the same collapse of A without the attempt on B. A failing frame shows B's rows in A's
// gap (the refused toggle's picture took the place of A's).
inline void TestTreeRefusedCollapseLeavesTheGlideInFlight()
{
    const std::vector<FolderGlideModel::Folder> folders{{.children = 6u, .expanded = true}, {.children = 6u, .expanded = true}};
    FolderGlideView reference(96.0f, folders, size_t{10u});
    FolderGlideView test(96.0f, folders, size_t{10u});
    for (FolderGlideView* view : {&reference, &test})
    {
        Check(view->Tree().RequestExpandedState(0u, false), "M1 a: A collapses");
        view->Frame();
        PlayFor(*view, 50u);
        Check(view->Moving(), "M1 a: A's collapse glides");
    }
    test.GetModel().answer = FolderGlideModel::Answer::Refuse;
    Check(! test.Tree().RequestExpandedState(1u, false), "M1 a: the refused collapse of B fails");
    test.GetModel().answer = FolderGlideModel::Answer::Apply;
    size_t differing       = 0u;
    const size_t frames    = PlayInStep(reference, test, [&] { differing += reference.Pixels() == test.Pixels() ? 0u : 1u; });
    std::cout << "W5.5 M1 a: " << differing << " of " << frames << " frames differ after a refused collapse mid-glide\n";
    Check(differing == 0u, "W5.5 M1 a: a refused collapse mid-glide changes no frame of the glide in flight");
}

// Round 3, point 2 (re-review finding 2): a toggle that does not glide leaves the glide in flight as it is. A (6 entries)
// expands, or collapses on its picture; 50 ms later folder B (below A) is expanded and does not glide: its delegate does not
// publish (it would load the children later), refuses (publishes B still collapsed), or B is an empty folder (the count
// does not change). At the same instant, before and after B's toggle, every segment's drawn offset and the picture's place
// are the same, A's rows still glide and A's picture is kept. A failing case lands A's rows (they jump to their places) and
// releases the picture.
inline void TestTreeToggleThatDoesNotGlideLeavesTheGlideInFlight()
{
    enum class Variant : uint8_t
    {
        NotPublished,
        Refused,
        EmptyFolder,
    };
    size_t failing = 0u;
    for (const bool expandA : {true, false})
        for (const Variant variant : {Variant::NotPublished, Variant::Refused, Variant::EmptyFolder})
        {
            const std::vector<FolderGlideModel::Folder> folders{{.children = 6u, .expanded = ! expandA},
                                                                {.children = variant == Variant::EmptyFolder ? 0u : 6u}};
            FolderGlideView glide(96.0f, folders, size_t{10u});
            FolderGlideModel& model = glide.GetModel();
            Check(glide.Tree().RequestExpandedState(0u, expandA), "point 2: A toggles");
            glide.Frame();
            PlayFor(glide, 50u);
            Check(glide.Moving(), "point 2: 50 ms later A still glides");
            const std::optional<size_t> b = model.FindVisibleItemById(FolderGlideModel::FolderId(1u));
            Check(b.has_value(), "point 2: B is shown");
            const DxUi::TreeGlideGeometry before = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
            const uint64_t pictureBefore         = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
            model.answer                         = variant == Variant::NotPublished ? FolderGlideModel::Answer::Later
                                                   : variant == Variant::Refused    ? FolderGlideModel::Answer::Refuse
                                                                                    : FolderGlideModel::Answer::Apply;
            static_cast<void>(glide.Tree().RequestExpandedState(*b, true));
            model.answer                        = FolderGlideModel::Answer::Apply;
            const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
            const uint64_t pictureAfter         = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
            bool same = glide.Moving() && after.bandCount == before.bandCount && after.ghostSegment == before.ghostSegment &&
                        after.ghostDest.top == before.ghostDest.top && pictureAfter == pictureBefore && (expandA || pictureBefore > 0u);
            for (size_t segment = 0u; same && segment <= before.bandCount; ++segment)
                same = after.offsetDip[segment] == before.offsetDip[segment];
            const char* const names[]{"not published", "refused", "empty folder"};
            std::cout << "W5.5 r3 point 2: A " << (expandA ? "expanding" : "collapsing") << ", B's toggle " << names[static_cast<size_t>(variant)]
                      << ": still gliding " << glide.Moving() << ", bands " << before.bandCount << " -> " << after.bandCount << ", offset of the rows below A "
                      << before.offsetDip[before.bandCount] << " -> " << after.offsetDip[after.bandCount] << " DIP, picture " << pictureBefore << " -> "
                      << pictureAfter << " bytes\n";
            failing += same ? 0u : 1u;
        }
    Check(failing == 0u, "W5.5 r3 point 2: a toggle that does not glide leaves the glide in flight and its picture as they are");
    // Round 4, point 2 (third review, finding 4): an accordion. Expanding B collapses A, both of 6 entries, while A's expansion
    // still glides: the count is the same, but the rows are others (B moved to row 1, its entries are where A's were). The
    // toggle publishes a change the glide cannot follow, so it lands. A failing case keeps A's band on B's row and entries.
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 6u}, {.children = 6u}}, size_t{10u});
        FolderGlideModel& model = glide.GetModel();
        Check(glide.Tree().RequestExpandedState(0u, true), "point 2: A expands");
        glide.Frame();
        PlayFor(glide, 50u);
        Check(glide.Moving(), "point 2: 50 ms later A still glides");
        const DxUi::TreeGlideGeometry before = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        const size_t countBefore             = model.GetVisibleItemCount();
        model.accordion                      = true;
        Check(glide.Tree().RequestExpandedState(model.FindVisibleItemById(FolderGlideModel::FolderId(1u)).value(), true), "point 2: B expands");
        model.accordion                     = false;
        const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        std::cout << "W5.5 r4 point 2 (accordion): rows " << countBefore << " -> " << model.GetVisibleItemCount() << ", B at row "
                  << model.FindVisibleItemById(FolderGlideModel::FolderId(1u)).value() << "; still gliding " << glide.Moving() << ", bands " << before.bandCount
                  << " -> " << after.bandCount << ", B's row offset " << before.offsetDip[before.bandCount] << " -> "
                  << (after.bandCount > 0u ? after.offsetDip[1u] : 0.0f) << " DIP at fraction " << (after.bandCount > 0u ? after.bands[0].fraction : 1.0f)
                  << ", picture " << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) << " bytes\n";
        Check(! glide.Moving() && after.bandCount == 0u && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) == 0u,
              "W5.5 r4 point 2: a published toggle that keeps the count but changes the rows lands the glide in flight");
    }
}

// Prints a glide's bands (the drawn offset, the fade) and its picture, for a test's log.
inline void PrintTreeGlide(const char* when, const DxUi::TreeGlideGeometry& geometry)
{
    std::cout << "  " << when << ":";
    for (size_t band = 0u; band < geometry.bandCount; ++band)
        std::cout << " band [" << geometry.bands[band].from << ", " << geometry.bands[band].key << ") kind " << static_cast<int>(geometry.bands[band].kind)
                  << " drawn " << geometry.bands[band].offset << " fraction " << geometry.bands[band].fraction << ";";
    std::cout << " picture at " << geometry.ghostDest.top << " (segment " << geometry.ghostSegment << ")\n";
}

// Round 5, finding 1: H (6 entries, the last of them C, a folder) at row 0 above one tail row. (a) H expands; 120 ms later C
// expands (3 leaves): the new key equals H's moved key. (b) C is open (2 leaves); H expands, and 50 ms later, H still more than
// C's leaves from its place, C collapses: the run ends at H's key. Two bands of one key whose `from` differs were merged, so H's
// entries jumped and lost their fade. The region below H's row (every row fits the viewport: nothing scrolls) in the second
// toggle's first frame equals the frame before it; a collapse draws its picture. A failing frame differs by tens of levels.
inline void TestTreeToggleOfTheLastRevealedChildKeepsTheRows()
{
    constexpr int kRounding = 3;
    size_t failing          = 0u;
    for (const bool expandC : {true, false})
    {
        FolderGlideView glide(
            96.0f, std::vector<FolderGlideModel::Folder>{{.children = 6u, .subAt = 5u, .subChild = expandC ? 3u : 2u, .subExpanded = ! expandC}}, size_t{1u});
        Check(glide.Tree().RequestExpandedState(0u, true), "finding 1: H expands");
        glide.Frame();
        PlayFor(glide, expandC ? 120u : 50u);
        const DxUi::TreeGlideGeometry before = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        Check(glide.Moving() && before.bandCount == 1u && (expandC || before.offsetDip[1] < -56.0f), "finding 1: H still glides, far enough from its place");
        const std::optional<D2D1_RECT_F> folderRow = glide.Tree().GetVisibleItemHitRect(0u);
        const D2D1_RECT_F bounds                   = glide.Tree().GetBounds();
        Check(folderRow.has_value() && folderRow->bottom + (10.0f * 28.0f) <= bounds.bottom - 4.0f, "finding 1: H's rows fit the viewport");
        const D2D1_RECT_F below         = D2D1::RectF(bounds.left, folderRow->bottom, bounds.right - 16.0f, folderRow->bottom + (10.0f * 28.0f));
        const std::vector<uint8_t> want = glide.Pixels();
        PrintTreeGlide("before", before);
        Check(glide.Tree().RequestExpandedState(6u, expandC), "finding 1: C toggles");
        glide.Frame();
        PrintTreeGlide("after", DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()));
        const bool picture                = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u;
        const RegionDifference difference = CompareRegion(want, glide.Pixels(), glide.Width(), below);
        std::cout << "W5.5 r5 finding 1 " << (expandC ? "a (C expands)" : "b (C collapses)") << ": still gliding " << glide.Moving() << ", picture " << picture
                  << ", largest channel difference " << difference.largest << ", " << difference.differing << " pixels differ below H";
        if (difference.bottomPx != 0u)
            std::cout << " (by more than 3 levels in x [" << difference.leftPx << ", " << difference.rightPx << "), y [" << difference.topPx << ", "
                      << difference.bottomPx << "))";
        std::cout << "\n";
        failing += glide.Moving() && difference.largest <= kRounding && (expandC || picture) ? 0u : 1u;
    }
    Check(failing == 0u, "W5.5 r5 finding 1: toggling the last child of a folder still revealing draws every row where and as it was drawn");
}

// Round 5, finding 3: a lazily loading delegate. F (10 entries, 280 DIP) above one tail row collapses; 100 ms later (its
// picture about 200 DIP from rest) F expands again and the reload gives 2 entries. The merged band starts below its place: it
// is drawn from that side (a band drawn from its kind's side was drawn at 0: the tail row jumped up and the entries showed at
// once at full opacity). The tail row is drawn where it was, and the entries start at the picture's fade.
inline void TestTreeLazyReloadRevealsFromBelowItsPlace()
{
    constexpr int kRounding = 3;
    FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 10u, .expanded = true}}, size_t{1u});
    FolderGlideModel& model = glide.GetModel();
    Check(glide.Tree().RequestExpandedState(0u, false), "finding 3: F collapses");
    glide.Frame();
    PlayFor(glide, 100u);
    const DxUi::TreeGlideGeometry before = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
    Check(glide.Moving() && before.bandCount == 1u && before.ghostSegment == 1u && before.offsetDip[1] > 56.0f,
          "finding 3: the collapse still glides on its picture, more than the reload's rows from rest");
    const D2D1_RECT_F bounds = glide.Tree().GetBounds();
    const D2D1_RECT_F tail   = D2D1::RectF(bounds.left, before.ghostRowsBelowTop, bounds.right - 16.0f, before.ghostRowsBelowTop + 28.0f);
    Check(tail.bottom <= bounds.bottom - 4.0f, "finding 3: the tail row is in the viewport");
    const std::vector<uint8_t> want = glide.Pixels();
    PrintTreeGlide("before", before);
    model.SetChildren(0u, 2u);
    Check(glide.Tree().RequestExpandedState(0u, true), "finding 3: F expands again");
    glide.Frame();
    const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
    PrintTreeGlide("after", after);
    const RegionDifference difference = CompareRegion(want, glide.Pixels(), glide.Width(), tail);
    const float entries               = after.bandCount == 1u ? DxUi::TreeRowOpacity(after, 1u, 1u) : 1.0f;
    std::cout << "W5.5 r5 finding 3: picture's fade " << before.bands[0].fraction << ", the reloaded entries' " << entries
              << "; tail row largest channel difference " << difference.largest << ", " << difference.differing << " pixels differ\n";
    Check(glide.Moving() && after.bandCount == 1u && after.offsetDip[1] > 0.0f && difference.largest <= kRounding,
          "W5.5 r5 finding 3: a reveal that starts below its place is drawn from there: the rows below do not jump");
    Check(std::fabs(entries - before.bands[0].fraction) <= 1.0e-3f, "W5.5 r5 finding 3: the reloaded entries start at the fade the picture had");
}

// Round 5, finding 2: a delegate whose publication moves other rows too. (a) An accordion: B (5 entries) above A (open, 2
// entries) expands, and the delegate collapses A: the count moves by +3 the way an expansion moves it and B
// keeps its row, but the rows are not B's 5 entries inserted at row 1 (the row after B before, A, is not 5 rows lower). (b)
// One always open: B (3 entries) above A (3 entries) expands; 150 ms later B collapses and the delegate opens A: the count is
// the same and B keeps its row, but B's entries were not empty before. Each glide cannot follow its change: the rows land.
inline void TestTreeToggleThatMovesOtherRowsLands()
{
    size_t failing = 0u;
    for (const bool expandB : {true, false})
    {
        const std::vector<FolderGlideModel::Folder> folders{{.children = expandB ? 5u : 3u}, {.children = expandB ? 2u : 3u, .expanded = expandB}};
        FolderGlideView glide(96.0f, folders, size_t{3u});
        FolderGlideModel& model = glide.GetModel();
        if (! expandB)
        {
            Check(glide.Tree().RequestExpandedState(0u, true), "finding 2: B expands");
            glide.Frame();
            PlayFor(glide, 150u);
            Check(glide.Moving(), "finding 2: 150 ms later B still glides");
        }
        const size_t countBefore = model.GetVisibleItemCount();
        model.accordion          = expandB;
        model.oneOpen            = ! expandB;
        Check(glide.Tree().RequestExpandedState(0u, expandB), "finding 2: B toggles");
        model.accordion = false;
        model.oneOpen   = false;
        glide.Frame();
        const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
        std::cout << "W5.5 r5 finding 2 " << (expandB ? "a (accordion)" : "b (one always open)") << ": rows " << countBefore << " -> "
                  << model.GetVisibleItemCount() << ", A at row " << model.FindVisibleItemById(FolderGlideModel::FolderId(1u)).value() << "; still gliding "
                  << glide.Moving() << ", " << after.bandCount << " band(s), picture " << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) << " bytes\n";
        PrintTreeGlide("after", after);
        failing += ! glide.Moving() && after.bandCount == 0u && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) == 0u ? 0u : 1u;
    }
    Check(failing == 0u, "W5.5 r5 finding 2: a published toggle that also moved other rows lands the glide");
}

// Round 6, the limit: a COLLAPSE whose publication also changes rows below by another count still glides as a plain removal,
// because the Tree cannot know before the change how many rows the collapse removes. B (5 entries, open) above A (2 entries,
// closed) collapses and the delegate opens A: the count falls by 3, not by B's 5. This test prints what the Tree does there
// (no assertion on the glide); the spec states the limit.
inline void TestTreeCollapseThatAlsoOpensAnotherFolderPrintsItsGlide()
{
    const std::vector<FolderGlideModel::Folder> folders{{.children = 5u, .expanded = true}, {.children = 2u}};
    FolderGlideView glide(96.0f, folders, size_t{3u});
    FolderGlideModel& model  = glide.GetModel();
    const size_t countBefore = model.GetVisibleItemCount();
    model.oneOpen            = true;
    Check(glide.Tree().RequestExpandedState(0u, false), "limit: B collapses");
    model.oneOpen = false;
    glide.Frame();
    const DxUi::TreeGlideGeometry after = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs());
    std::cout << "W5.5 r6 limit (collapse that also opens another folder): rows " << countBefore << " -> " << model.GetVisibleItemCount() << ", A at row "
              << model.FindVisibleItemById(FolderGlideModel::FolderId(1u)).value() << "; gliding " << glide.Moving() << ", " << after.bandCount
              << " band(s), picture " << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) << " bytes\n";
    PrintTreeGlide("after", after);
}

// Round 3, point 3 (re-review finding 3): a collapse that makes the scroll offset clamp. 30 folders, then folder F of 5
// entries (open), then 2 tail rows, scrolled to the end; F collapses (the offset clamps by its 140 DIP). (a) No row is drawn
// at another place in the collapse's first frame than in the frame before: each row shown before and kept (the rows above F,
// F, the rows below it) is drawn where it was (its rest place after the change moved by its segment's offset), and the
// picture of F's entries starts where they were. (b) The same with 200 entries: the clamp is larger than the viewport, so
// nothing of the old picture would stay in view; the collapse lands at once and holds no picture.
inline void TestTreeCollapseThatClampsTheScrollKeepsTheDrawnPlaces()
{
    constexpr size_t kFolders = 30u;
    // (a)
    {
        std::vector<FolderGlideModel::Folder> folders(kFolders, FolderGlideModel::Folder{.children = 1u});
        folders.push_back({.children = 5u, .expanded = true});
        FolderGlideView glide(96.0f, folders, size_t{2u});
        DxUi::Tree& tree = glide.Tree();
        tree.DebugSetVerticalScrollOffset(1.0e9);
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        const double scrollBefore = tree.DebugGetVerticalScrollOffsetDip();
        const size_t count        = glide.GetModel().GetVisibleItemCount();
        std::vector<std::optional<float>> before(count);
        for (size_t row = 0u; row < count; ++row)
            if (const std::optional<D2D1_RECT_F> rect = tree.GetVisibleItemHitRect(row))
                before[row] = rect->top;
        Check(before[kFolders].has_value() && before[kFolders + 1u].has_value(), "point 3 a: F and its first entry are shown");
        Check(tree.RequestExpandedState(kFolders, false), "point 3 a: F collapses");
        glide.Frame();
        const double scrollAfter               = tree.DebugGetVerticalScrollOffsetDip();
        const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(tree, glide.NowUs());
        size_t moved = 0u, compared = 0u;
        float largest = 0.0f;
        std::string places;
        for (size_t row = 0u; row < count; ++row)
        {
            if (! before[row] || (row > kFolders && row <= kFolders + 5u))
                continue;
            const size_t now                         = row > kFolders ? row - 5u : row;
            const std::optional<D2D1_RECT_F> restNow = tree.GetVisibleItemHitRect(now);
            if (! restNow)
                continue;
            const float drawn = DrawnTop(geometry, now, restNow->top);
            ++compared;
            largest = (std::max)(largest, std::abs(drawn - *before[row]));
            moved += std::abs(drawn - *before[row]) > 0.5f ? 1u : 0u;
            places += std::format(" {}:{}->{}", row, *before[row], drawn);
        }
        const bool picture      = geometry.ghostSegment != 0u;
        const float pictureFrom = before[kFolders + 1u].value();
        std::cout << "W5.5 r3 point 3 a: scroll " << scrollBefore << " -> " << scrollAfter << " DIP; " << moved << " of " << compared
                  << " kept rows drawn elsewhere (largest " << largest << " DIP); picture " << picture << " at " << geometry.ghostDest.top
                  << " (entries were at " << pictureFrom << "); row:before->drawn" << places << "\n";
        Check(compared > 0u && moved == 0u && picture && std::abs(geometry.ghostDest.top - pictureFrom) <= 0.5f,
              "W5.5 r3 point 3 a: a collapse that clamps the scroll offset draws every row where it was in its first frame");
        PlayFor(glide, 1'000u);
        Check(! glide.Moving() && ! glide.TickRequested() && DxUi::TreeTransitionAccess::GhostBytes(tree) == 0u, "point 3 a: the glide lands");
    }
    // (b)
    {
        std::vector<FolderGlideModel::Folder> folders(kFolders, FolderGlideModel::Folder{.children = 1u});
        folders.push_back({.children = 200u, .expanded = true});
        FolderGlideView glide(96.0f, folders, size_t{2u});
        glide.Tree().DebugSetVerticalScrollOffset(1.0e9);
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        const double scrollBefore = glide.Tree().DebugGetVerticalScrollOffsetDip();
        Check(glide.Tree().RequestExpandedState(kFolders, false), "point 3 b: F collapses");
        glide.Frame();
        const uint64_t picture = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        std::cout << "W5.5 r3 point 3 b: scroll " << scrollBefore << " -> " << glide.Tree().DebugGetVerticalScrollOffsetDip() << " DIP; gliding "
                  << glide.Moving() << ", picture " << picture << " bytes, statistics " << glide.View().GetStatistics().pageSnapshotBytes << " bytes\n";
        Check(! glide.Moving() && picture == 0u && glide.View().GetStatistics().pageSnapshotBytes == 0u,
              "W5.5 r3 point 3 b: a collapse whose clamp exceeds the viewport lands at once and holds no picture");
    }
    // (c) Round 4, point 1 (third review, finding 1): three bands in flight when the collapse clamps. X0 (12 entries, open)
    // collapses while X1 and X2 (6 entries each) expand, at one instant, so the rows from X2's on are drawn at rest (+336 - 168
    // - 168) while each band is further from its rest than the clamp's 140 DIP. Then, scrolled to the end, F collapses: its
    // band and the scroll's make five. Every kept row and the picture start where they were drawn; a failing case drops the
    // collapse's band (the nearest its rest): no picture, and the rows below F drawn a clamp away from where they were.
    {
        std::vector<FolderGlideModel::Folder> folders{{.children = 12u, .expanded = true}, {.children = 6u}, {.children = 6u}};
        folders.resize(3u + 27u, FolderGlideModel::Folder{.children = 1u});
        folders.push_back({.children = 5u, .expanded = true});
        FolderGlideView glide(96.0f, folders, size_t{2u});
        DxUi::Tree& tree        = glide.Tree();
        FolderGlideModel& model = glide.GetModel();
        const auto toggle       = [&](size_t folder, bool expand)
        {
            const std::optional<size_t> at = model.FindVisibleItemById(FolderGlideModel::FolderId(folder));
            Check(at.has_value() && tree.RequestExpandedState(*at, expand), "point 1: a folder toggles");
            glide.Frame();
        };
        toggle(0u, false);
        toggle(1u, true);
        toggle(2u, true);
        tree.DebugSetVerticalScrollOffset(1.0e9);
        glide.Frame();
        const DxUi::TreeGlideGeometry held = DxUi::TreeTransitionAccess::Geometry(tree, glide.NowUs());
        Check(held.bandCount == 3u, "point 1: three bands are in flight");
        const size_t f            = model.FindVisibleItemById(FolderGlideModel::FolderId(30u)).value();
        const double scrollBefore = tree.DebugGetVerticalScrollOffsetDip();
        const size_t count        = model.GetVisibleItemCount();
        std::vector<std::optional<float>> before(count);
        for (size_t row = 0u; row < count; ++row)
            if (const std::optional<D2D1_RECT_F> rect = tree.GetVisibleItemHitRect(row))
                before[row] = DrawnTop(held, row, rect->top);
        Check(before[f].has_value() && before[f + 1u].has_value(), "point 1: F and its first entry are shown");
        Check(tree.RequestExpandedState(f, false), "point 1: F collapses");
        glide.Frame();
        const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(tree, glide.NowUs());
        size_t moved = 0u, compared = 0u;
        float largest = 0.0f;
        for (size_t row = 0u; row < count; ++row)
        {
            if (! before[row] || (row > f && row <= f + 5u))
                continue;
            const size_t now                         = row > f ? row - 5u : row;
            const std::optional<D2D1_RECT_F> restNow = tree.GetVisibleItemHitRect(now);
            if (! restNow)
                continue;
            const float drawn = DrawnTop(geometry, now, restNow->top);
            ++compared;
            largest = (std::max)(largest, std::abs(drawn - *before[row]));
            moved += std::abs(drawn - *before[row]) > 0.5f ? 1u : 0u;
        }
        const bool picture = geometry.ghostSegment != 0u;
        std::cout << "W5.5 r4 point 1 (four bands and the scroll's): scroll " << scrollBefore << " -> " << tree.DebugGetVerticalScrollOffsetDip()
                  << " DIP; bands " << held.bandCount << " -> " << geometry.bandCount << "; " << moved << " of " << compared
                  << " kept rows drawn elsewhere (largest " << largest << " DIP); picture " << picture << " at " << geometry.ghostDest.top
                  << " (entries were at " << before[f + 1u].value() << ")\n";
        Check(compared > 0u && moved == 0u && picture && std::abs(geometry.ghostDest.top - before[f + 1u].value()) <= 0.5f,
              "W5.5 r4 point 1: a collapse that clamps beside three bands in flight draws every row and its picture where they were");
        PlayFor(glide, 1'500u);
        Check(! glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(tree) == 0u, "point 1: the glide lands");
    }
    // (d) Round 4, point 4 (third review, finding 2): a shift of the other sign merges. F collapses and clamps the scroll by
    // -140 DIP; 50 ms later folder X just above F (10 entries) expands and its delegate scrolls the Tree down by 100 DIP (the
    // new rows into view). The shift band's start is the sum (still about -120, plus 100), whose sign is the old one: drawn
    // from the newest shift's side it would be 0, a jump of what was left. Every row shown before and kept is drawn where it
    // was in the expansion's first frame. Also printed: the glide's progress (DebugGetExpansionProgress) beside each band's.
    {
        std::vector<FolderGlideModel::Folder> folders(29u, FolderGlideModel::Folder{.children = 1u});
        folders.push_back({.children = 10u});
        folders.push_back({.children = 5u, .expanded = true});
        FolderGlideView glide(96.0f, folders, size_t{2u});
        DxUi::Tree& tree        = glide.Tree();
        FolderGlideModel& model = glide.GetModel();
        tree.DebugSetVerticalScrollOffset(1.0e9);
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        const double scrollFirst = tree.DebugGetVerticalScrollOffsetDip();
        Check(tree.RequestExpandedState(30u, false), "point 4: F collapses");
        glide.Frame();
        const double scrollClamped = tree.DebugGetVerticalScrollOffsetDip();
        PlayFor(glide, 50u);
        Check(glide.Moving(), "point 4: 50 ms later the collapse still glides");
        const DxUi::TreeGlideGeometry held = DxUi::TreeTransitionAccess::Geometry(tree, glide.NowUs());
        const float progress               = tree.DebugGetExpansionProgress(glide.View().Controls().GetAnimationTickMs());
        std::string bands;
        for (size_t band = 0u; band < held.bandCount; ++band)
            bands +=
                std::format(" [{}, {}) offset {} extent {};", held.bands[band].from, held.bands[band].key, held.bands[band].offset, held.bands[band].extent);
        const size_t count = model.GetVisibleItemCount();
        std::vector<std::optional<float>> before(count);
        for (size_t row = 0u; row < count; ++row)
            if (const std::optional<D2D1_RECT_F> rect = tree.GetVisibleItemHitRect(row))
                before[row] = DrawnTop(held, row, rect->top);
        model.onToggled = [&] { tree.DebugSetVerticalScrollOffset(tree.DebugGetVerticalScrollOffsetDip() + 100.0); };
        Check(tree.RequestExpandedState(29u, true), "point 4: X expands");
        model.onToggled = nullptr;
        glide.Frame();
        const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(tree, glide.NowUs());
        size_t moved = 0u, compared = 0u;
        float largest = 0.0f;
        for (size_t row = 0u; row < count; ++row)
        {
            if (! before[row])
                continue;
            const size_t now                         = row >= 30u ? row + 10u : row;
            const std::optional<D2D1_RECT_F> restNow = tree.GetVisibleItemHitRect(now);
            if (! restNow)
                continue;
            const float drawn = DrawnTop(geometry, now, restNow->top);
            ++compared;
            largest = (std::max)(largest, std::abs(drawn - *before[row]));
            moved += std::abs(drawn - *before[row]) > 0.5f ? 1u : 0u;
        }
        std::string after;
        for (size_t band = 0u; band < geometry.bandCount; ++band)
            after += std::format(" [{}, {}) offset {} extent {};",
                                 geometry.bands[band].from,
                                 geometry.bands[band].key,
                                 geometry.bands[band].offset,
                                 geometry.bands[band].extent);
        std::cout << "W5.5 r4 point 4: scroll " << scrollFirst << " -> " << scrollClamped << " -> " << tree.DebugGetVerticalScrollOffsetDip()
                  << " DIP; at the expansion, progress " << progress << ", bands" << bands << " after" << after << "; " << moved << " of " << compared
                  << " kept rows drawn elsewhere (largest " << largest << " DIP)\n";
        Check(compared > 0u && moved == 0u, "W5.5 r4 point 4: a merged shift of the other sign draws every row where it was");
        PlayFor(glide, 1'500u);
        Check(! glide.Moving(), "point 4: the glide lands");
    }
}

// M1 b, c: a collapse that does not glide keeps nothing: refused (published unchanged) or failed (the item is gone after the
// delegate's publication), with no glide in flight. No picture is held (on the embedded host's statistics too) and no tick is
// asked. A delegate that throws ends the process (Core_FailureHandling.md: a callback exception is fatal), so it leaves no
// state to check; the failed request stands for it.
inline void TestTreeCollapseThatDoesNotGlideKeepsNoPicture()
{
    size_t keeping = 0u;
    for (const FolderGlideModel::Answer answer : {FolderGlideModel::Answer::Refuse, FolderGlideModel::Answer::Lose})
    {
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 6u, .expanded = true}}, size_t{10u});
        glide.GetModel().answer = answer;
        Check(! glide.Tree().RequestExpandedState(0u, false), "M1 b: the collapse fails");
        const uint64_t ghost = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        const uint64_t held  = glide.View().GetStatistics().pageSnapshotBytes;
        // The chevron's tick is asked before the delegate answers (its turn starts with the request); the refused or failed
        // toggle removes the turn, so that one tick finds nothing to do and asks for no other.
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        const bool ticks = glide.TickRequested() || glide.Moving();
        std::cout << "W5.5 M1 " << (answer == FolderGlideModel::Answer::Refuse ? "b (refused)" : "c (failed)") << ": picture " << ghost << " bytes, statistics "
                  << held << " bytes, tick " << ticks << "\n";
        keeping += ghost == 0u && held == 0u && ! ticks && DxUi::TreeTransitionAccess::HeldBytes(glide.Tree()) == 0u &&
                           glide.View().GetStatistics().pageSnapshotBytes == 0u
                       ? 0u
                       : 1u;
    }
    Check(keeping == 0u, "W5.5 M1: a collapse that does not glide holds no picture and asks no tick");
}

// M2: a band inside another band's revealed range keeps that band's clip and fade. A at row 0 (49 rows, the first of them B,
// a folder of 8) expands; 50 ms later B expands, or (B open from the start) collapses. Each frame is compared with the same
// expansion of A alone: A's own row is the same (no row of the inner band is drawn over it: a failing frame shows rows drawn
// from the viewport's top over A's row), and each of A's later rows fully shown in both is the same (drawn at A's fade: a
// failing frame shows them opaque while A's rows fade in).
inline void TestTreeNestedBandKeepsTheOuterClipAndFade()
{
    for (const bool innerExpands : {false, true})
    {
        const FolderGlideModel::Folder folder{.children = 49u, .subAt = 0u, .subChild = 8u, .subExpanded = ! innerExpands};
        FolderGlideView reference(96.0f, std::vector<FolderGlideModel::Folder>{folder}, size_t{10u});
        FolderGlideView test(96.0f, std::vector<FolderGlideModel::Folder>{folder}, size_t{10u});
        const float contentTop   = test.Tree().GetVisibleItemHitRect(0u)->top;
        const D2D1_RECT_F bounds = test.Tree().GetBounds();
        for (FolderGlideView* view : {&reference, &test})
        {
            Check(view->Tree().RequestExpandedState(0u, true), "M2: A expands");
            view->Frame();
            PlayFor(*view, 50u);
        }
        Check(test.Tree().RequestExpandedState(1u, innerExpands), "M2: B toggles inside A's revealed range");
        test.Frame();
        reference.Frame();
        const auto rowRect  = [&](float top) { return D2D1::RectF(bounds.left, top, bounds.right - 20.0f, top + 28.0f); };
        size_t outerDiffers = 0u, rowsCompared = 0u, rowsDiffer = 0u;
        float faintest      = 1.0f;
        const size_t frames = PlayInStep(reference,
                                         test,
                                         [&]
        {
            const std::vector<uint8_t> want = reference.Pixels(), got = test.Pixels();
            outerDiffers +=
                HashRegion(want, reference.Width(), rowRect(contentTop), 1.0f) != HashRegion(got, test.Width(), rowRect(contentTop), 1.0f) ? 1u : 0u;
            if (! innerExpands)
                return;
            const DxUi::TreeGlideGeometry inTest = DxUi::TreeTransitionAccess::Geometry(test.Tree(), test.NowUs());
            const DxUi::TreeGlideGeometry inRef  = DxUi::TreeTransitionAccess::Geometry(reference.Tree(), reference.NowUs());
            if (inTest.bandCount < 2u || inRef.bandCount < 1u)
                return;
            // A's later rows: 10 to 57 in the test (after B's 8), 2 to 49 in the reference.
            for (uint64_t row = 10u; row < 58u; ++row)
            {
                const float top    = DrawnTop(inTest, row, contentTop + (static_cast<float>(row) * 28.0f));
                const float refTop = DrawnTop(inRef, row - 8u, contentTop + (static_cast<float>(row - 8u) * 28.0f));
                const auto shown   = [&](float at) { return at >= contentTop + 28.0f && at + 28.0f <= bounds.bottom - 90.0f; };
                if (! shown(top) || ! shown(refTop))
                    continue;
                ++rowsCompared;
                faintest = (std::min)(faintest, inRef.bands[0].fraction);
                rowsDiffer += HashRegion(want, reference.Width(), rowRect(refTop), 1.0f) != HashRegion(got, test.Width(), rowRect(top), 1.0f) ? 1u : 0u;
            }
        });
        std::cout << "W5.5 M2 (B " << (innerExpands ? "expands" : "collapses") << "): A's row differs in " << outerDiffers << " of " << frames
                  << " frames; A's later rows differ in " << rowsDiffer << " of " << rowsCompared << " compared (A's fade down to " << faintest << ")\n";
        Check(outerDiffers == 0u, "W5.5 M2: no row of a band inside A's revealed range is drawn over A's row");
        if (innerExpands)
        {
            Check(rowsCompared > 0u && faintest < 0.8f, "M2: A's later rows were compared while A still fades in");
            Check(rowsDiffer == 0u, "W5.5 M2: A's later rows inside B's segment are drawn at A's fade");
        }
    }
}

// M3: a retarget never jumps by an overshoot that was not drawn. A (8 rows) expands; about 100 ms later C (the row after A's
// rows) expands. In the window where A has passed its first arrival (its spring is past rest, drawn at rest) and C still
// moves, found by sampling (the frame of A's largest overshoot), A collapses: the row below A's rows (C) is drawn within half
// a device pixel of where it was. A failing retarget moves it down by A's undrawn overshoot.
inline void TestTreeRetargetAfterFirstArrivalKeepsTheDrawnPlace()
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    const std::vector<FolderGlideModel::Folder> folders{{.children = 8u}, {.children = 3u}};
    constexpr uint64_t kBelow = 9u; // C's row while A is open
    const auto play           = [&](FolderGlideView& glide, size_t collapseAt, float& overshoot) -> size_t
    {
        Check(glide.Tree().RequestExpandedState(0u, true), "M3: A expands");
        glide.Frame();
        size_t best = 0u;
        overshoot   = 0.0f;
        for (size_t step = 1u; step < 60u; ++step)
        {
            static_cast<void>(glide.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u)));
            if (step == 6u)
                Check(glide.Tree().RequestExpandedState(kBelow, true), "M3: C expands about 100 ms later");
            if (step == collapseAt)
                return step;
            glide.Frame();
            if (step <= 6u)
                continue;
            // A is past its first arrival when C's row (the first row below A's rows) is drawn at rest after A moved; C still
            // moves while its band (from C's first child, kBelow + 1) is drawn away from rest. A's undrawn overshoot is the
            // spring's value there (RowMotion, unclamped; 0 once A has landed). The window's frame: the largest overshoot, else
            // the first.
            const uint64_t nowUs                   = glide.NowUs();
            const float a                          = DxUi::TreeTransitionAccess::RowMotion(glide.Tree(), kBelow, nowUs).value;
            const DxUi::TreeGlideGeometry geometry = DxUi::TreeTransitionAccess::Geometry(glide.Tree(), nowUs);
            bool cMoves                            = false;
            for (size_t band = 0u; band < geometry.bandCount; ++band)
                cMoves = cMoves || (geometry.bands[band].from == kBelow + 1u && std::fabs(geometry.bands[band].offset) > 0.5f);
            const bool aArrived = DrawnTop(geometry, kBelow, 0.0f) == 0.0f;
            if (cMoves && aArrived && (best == 0u || a > overshoot))
            {
                overshoot = (std::max)(a, 0.0f);
                best      = step;
            }
        }
        return best;
    };
    float overshoot = 0.0f;
    size_t window   = 0u;
    {
        FolderGlideView sampling(96.0f, folders, size_t{20u});
        window = play(sampling, 0u, overshoot);
    }
    // Before the correction A's band kept its overshoot there (4.4 DIP seen); after it A has landed (0).
    Check(window != 0u, "M3: a frame where A is past its first arrival while C moves was found");
    FolderGlideView glide(96.0f, folders, size_t{20u});
    float unused = 0.0f;
    static_cast<void>(play(glide, window, unused));
    const uint64_t nowUs     = glide.NowUs();
    const D2D1_RECT_F bounds = glide.Tree().GetBounds();
    const float contentTop   = glide.Tree().GetVisibleItemHitRect(0u)->top;
    const float placeBefore  = DrawnTop(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), nowUs), kBelow, contentTop + (static_cast<float>(kBelow) * 28.0f));
    Check(glide.Tree().RequestExpandedState(0u, false), "M3: A collapses in the window");
    const float placeAfter = DrawnTop(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), nowUs), 1u, contentTop + 28.0f);
    std::cout << "W5.5 M3: collapse at " << Fx11::FrameTimeMs(60u, window) << " ms (A's undrawn overshoot " << overshoot << " DIP): the row below drawn at "
              << placeBefore << " -> " << placeAfter << " DIP (viewport bottom " << bounds.bottom << ")\n";
    Check(std::fabs(placeAfter - placeBefore) <= 0.5f, "W5.5 M3: a retarget after a band's first arrival moves the row below by no more than half a pixel");
}

// L2: no hook tells a control at once that its host's device was lost or replaced (ControlHost::DiscardDeviceResources
// walks no control; a PageHost learns it at its next paint too). The collapse's picture and its context go at the Tree's
// next paint (or when the glide lands, whichever comes first), which this guards: the device replaced mid-collapse, the
// next frame holds no picture.
inline void TestTreeCollapsePictureGoesWithItsDevice()
{
    FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = 6u, .expanded = true}}, size_t{10u});
    Check(glide.Tree().RequestExpandedState(0u, false), "L2: the folder collapses");
    glide.Frame();
    Check(glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u, "L2: the collapse glides on its picture");
    std::shared_ptr<DxUi::GraphicsDevice> graphics;
    Hr(DxUi::GraphicsDevice::Create(glide.Gpu().device.get(), graphics), "L2 replacement graphics");
    Hr(glide.View().ReplaceDevice(std::move(graphics)), "L2 replace the device");
    const uint64_t heldUntilPaint = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
    static_cast<void>(glide.Advance(16u));
    glide.Frame();
    std::cout << "W5.5 L2: after a device replacement mid-collapse the picture holds " << heldUntilPaint << " bytes until the next frame, then "
              << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) << "\n";
    Check(DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) == 0u && glide.View().GetStatistics().pageSnapshotBytes == 0u,
          "W5.5 L2: the frame after a device replacement holds no picture of the old device");
}

// Round 2b, point 1 (W5.13 review H1): at 125, 150 and 175 % a subtree under a pure translation is painted at 96 DPI with the
// pixel scale in the world (RenderEffectsAccess::Push). A collapse of FX9's first folder in a Panel over the view: without a
// transform (the reference); under a static translation of 4 DIP set before the collapse; under the same translation set just
// after it (a picture made before the transform began); and in a Panel sliding down (spring.spatial). Each collapse makes its
// picture, and under the static translation every frame of the glide is the reference moved by the translation, pixel for pixel,
// over the Tree's bounds but its frame's four rounded corners (round 4: its edges and content inset compared too).
inline void TestTreeCollapsePictureUnderATranslatedParent()
{
    using View                = BasicGlideView<PerformanceFixtures::Fx9::SyntheticTreeModel>;
    namespace Fx11            = PerformanceFixtures::Fx11;
    constexpr float kShiftDip = 4.0f;
    enum class Form : uint8_t
    {
        None,
        StaticBefore,
        StaticAfter,
        Sliding,
    };
    constexpr std::array<const char*, 4u> kFormNames{"no transform", "static translation", "translation set after the collapse", "sliding parent"};
    std::vector<std::string> failures;
    for (const float dpi : {120.0f, 144.0f, 168.0f})
    {
        UINT width = 0u;
        // Each frame's pixels and the parent's vertical translation (DIPs) as sampled after it was drawn.
        std::vector<float> slideDip;
        const auto play = [&](Form form, uint64_t& ghostBytes)
        {
            slideDip.clear();
            View glide(InParentPanel{}, dpi, size_t{1'000u});
            width = glide.Width();
            if (form == Form::StaticBefore)
                glide.Parent()->SetRenderTransform(D2D1::Matrix3x2F::Translation(kShiftDip, kShiftDip));
            else if (form == Form::Sliding)
                glide.Parent()->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 40.0f), DxUi::PropertyMotion::SpringSpatial);
            for (size_t frame = 0u; form != Form::None && form != Form::StaticAfter && frame < 3u; ++frame)
            {
                static_cast<void>(glide.Advance(16u));
                glide.Frame();
            }
            if (form == Form::Sliding)
            {
                const DxUi::RenderEffectsAccess::Sample sample = DxUi::RenderEffectsAccess::Current(*glide.Parent());
                Check(sample.transformed && sample.matrix._32 > 0.0f && sample.matrix._32 < 40.0f, "W5.5 r2b point 1: the parent slides at the collapse");
            }
            Check(glide.Tree().RequestExpandedState(0u, false), "W5.5 r2b point 1: the folder collapses");
            if (form == Form::StaticAfter)
                glide.Parent()->SetRenderTransform(D2D1::Matrix3x2F::Translation(kShiftDip, kShiftDip));
            std::vector<std::vector<uint8_t>> frames;
            glide.Frame();
            ghostBytes = glide.Moving() ? DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) : 0u;
            frames.push_back(glide.Pixels());
            slideDip.push_back(DxUi::RenderEffectsAccess::Current(*glide.Parent()).matrix._32);
            for (size_t step = 1u; step <= 20u; ++step)
            {
                static_cast<void>(glide.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u)));
                glide.Frame();
                frames.push_back(glide.Pixels());
                slideDip.push_back(DxUi::RenderEffectsAccess::Current(*glide.Parent()).matrix._32);
            }
            return frames;
        };
        uint64_t referenceGhost = 0u;
        const auto reference    = play(Form::None, referenceGhost);
        Check(referenceGhost > 0u, "W5.5 r2b point 1: the reference collapse makes its picture");
        const float scale = dpi / 96.0f;
        const auto left   = static_cast<size_t>(std::floor(8.0f * scale));
        const auto right  = static_cast<size_t>(std::ceil(308.0f * scale));
        const size_t top  = left;
        const auto bottom = static_cast<size_t>(std::ceil((static_cast<float>(Fx11::kVariants[0].height) - 8.0f) * scale));
        // Round 4, point 5 (second review, finding 8): only the frame's four rounded corners are left out (squares of 8 DIP),
        // not whole 4 DIP strips along its edges, so the picture's bottom edge at the viewport's bottom and the content inset
        // are compared too.
        const auto corner  = static_cast<size_t>(std::ceil(8.0f * scale));
        const size_t lines = reference[0].size() / (static_cast<size_t>(width) * 4u);
        for (const Form form : {Form::StaticBefore, Form::StaticAfter, Form::Sliding})
        {
            uint64_t ghostBytes = 0u;
            const auto frames   = play(form, ghostBytes);
            const char* name    = kFormNames[static_cast<size_t>(form)];
            std::cout << "W5.5 r2b point 1 (" << dpi << " DPI, " << name << "): picture " << ghostBytes << " bytes (reference " << referenceGhost << ")";
            if (ghostBytes == 0u)
                failures.push_back(std::format("{} DPI, {}: the collapse made no picture", dpi, name));
            // The Tree's bounds, but its frame's corners: the frame's hairline border, DrawRoundedRectangle on the rectangle
            // ResolveHairlineBorder snapped (centre line 8.333 DIP, 0.667 DIP wide), differs at its rounded corners under a
            // move (13 pixels a frame at 150 %, up to 4 levels, at rest too: not the glide's, printed only). W5.13 round 3c
            // found the primitive: Direct2D alone draws that stroke moved by 2 to 12 whole pixels with 14 to 20 pixels
            // differing by up to 24 levels from the unmoved stroke moved by those pixels, identically at 96 DPI with the pixel
            // scale in the world and at 144 DPI with the move in DIPs, and the fill of the same rectangle identically under
            // every move: inherent to Direct2D's stroke at positions that are whole pixels only up to float rounding, not to
            // the paint at device scale (the cause of the Checkbox case kRigidNamedExceptions leaves out in
            // Embedded.Tests.CrispMotion.h). The sliding parent's frames are compared with the reference moved by the whole
            // device pixels of the translation sampled after each was drawn.
            size_t differingFrames = 0u, differingPixels = 0u, framePixels = 0u;
            size_t outLeft = SIZE_MAX, outTop = SIZE_MAX, outRight = 0u, outBottom = 0u;
            for (size_t frame = 0u; frame < frames.size(); ++frame)
            {
                const size_t dx = form == Form::Sliding ? 0u : static_cast<size_t>(std::lround(kShiftDip * scale));
                const size_t dy = form == Form::Sliding ? static_cast<size_t>(std::lround((std::max)(0.0f, slideDip[frame]) * scale))
                                                        : static_cast<size_t>(std::lround(kShiftDip * scale));
                size_t pixels   = 0u;
                for (size_t y = top; y + dy < lines && y < bottom; ++y)
                    for (size_t x = left; x < right; ++x)
                    {
                        const size_t at    = (y * width + x) * 4u;
                        const size_t moved = ((y + dy) * width + x + dx) * 4u;
                        if (std::memcmp(reference[frame].data() + at, frames[frame].data() + moved, 4u) == 0)
                            continue;
                        const bool inCorner = (x < left + corner || x + corner >= right) && (y < top + corner || y + corner >= bottom);
                        pixels += inCorner ? 0u : 1u;
                        framePixels += inCorner ? 1u : 0u;
                        if (! inCorner)
                        {
                            outLeft   = (std::min)(outLeft, x);
                            outTop    = (std::min)(outTop, y);
                            outRight  = (std::max)(outRight, x + 1u);
                            outBottom = (std::max)(outBottom, y + 1u);
                        }
                    }
                differingPixels += pixels;
                differingFrames += pixels != 0u ? 1u : 0u;
            }
            std::cout << ", " << frames.size() << " frames, " << differingFrames
                      << " differ outside the frame's corners from the reference moved by the translation (" << differingPixels << " pixels";
            if (outBottom != 0u)
                std::cout << " in x [" << outLeft << ", " << outRight << "), y [" << outTop << ", " << outBottom << "); bounds x [" << left << ", " << right
                          << "), y [" << top << ", " << bottom << ")";
            std::cout << "; " << framePixels << " on the frame's corners)\n";
            // The sliding parent stays printed only, by name (round 4 found, with the comparison above): while the parent
            // still slides, 18 of 21 frames differ from the reference moved by the translation's whole device pixels across
            // the rows (3,970 to 20,289 pixels a frame, up to 206 levels at 120, 144 and 168 DPI; the best whole-pixel move
            // is often another, by up to 10 pixels); once it rests (40.8 DIP at 120 DPI) the frames are equal. Not
            // diagnosed in this round: it concerns how a sliding subtree is composed, not the Tree's glide.
            if (differingPixels != 0u && form != Form::Sliding)
                failures.push_back(std::format("{} DPI, {}: {} of {} frames differ from the reference moved by the translation ({} pixels)",
                                               dpi,
                                               name,
                                               differingFrames,
                                               frames.size(),
                                               differingPixels));
        }
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 r2b point 1: " << failure << '\n';
    Check(failures.empty(), "W5.5 r2b point 1: a collapse under a translated parent makes its picture and draws the reference moved by the translation");
}

// Round 2b, point 3: a Tree hidden before its collapse lands. (a) SetVisible(false) on the Tree: a hidden control is not
// ticked, so its glide would hold the picture (hundreds of kilobytes) until it is shown again; it lands on the hide instead,
// and the next frame holds nothing. (b) The Tree is a PageHost's page and the PageHost changes page (motion on): the old page
// goes out with the PageHost's transition; once that transition has landed, the next frame holds no picture. The view's
// statistics (pageSnapshotBytes, the Tree's picture and the PageHost's snapshots) are printed frame by frame until they read 0.
inline void TestTreeHiddenMidCollapseHoldsNoPicture()
{
    using SyntheticModel = PerformanceFixtures::Fx9::SyntheticTreeModel;
    namespace Fx11       = PerformanceFixtures::Fx11;
    const auto frameMs   = [](size_t step) { return Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u); };
    // (a)
    {
        BasicGlideView<SyntheticModel> glide(96.0f, size_t{1'000u});
        Check(glide.Tree().RequestExpandedState(0u, false), "point 3 a: the folder collapses");
        glide.Frame();
        Check(glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u, "point 3 a: the collapse glides on its picture");
        glide.Tree().SetVisible(false);
        const uint64_t atHide = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        static_cast<void>(glide.Advance(frameMs(1u)));
        glide.Frame();
        const uint64_t nextPicture = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        const uint64_t nextStats   = glide.View().GetStatistics().pageSnapshotBytes;
        const bool nextMoving      = glide.Moving();
        size_t heldFrames          = 0u;
        for (size_t step = 2u; step <= 120u && glide.View().GetStatistics().pageSnapshotBytes != 0u; ++step)
        {
            static_cast<void>(glide.Advance(frameMs(step)));
            glide.Frame();
            ++heldFrames;
        }
        const uint64_t hiddenAfter2s = glide.View().GetStatistics().pageSnapshotBytes;
        glide.Tree().SetVisible(true);
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        std::cout << "W5.5 r2b point 3 a (hidden): picture " << atHide << " bytes at the hide, " << nextPicture << " (statistics " << nextStats
                  << ") the next frame, still gliding " << nextMoving << "; " << hiddenAfter2s << " bytes after " << heldFrames
                  << " more hidden frames; shown again: picture " << DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) << ", gliding " << glide.Moving()
                  << "\n";
        Check(nextPicture == 0u && nextStats == 0u && ! nextMoving, "W5.5 r2b point 3 a: a Tree hidden mid-collapse lands its glide and holds no picture");
    }
    // (b)
    {
        BasicGlideView<SyntheticModel> glide(InPageHost{}, 96.0f, size_t{1'000u});
        Check(glide.Tree().RequestExpandedState(0u, false), "point 3 b: the folder collapses");
        glide.Frame();
        const uint64_t picture = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        Check(glide.Moving() && picture > 0u, "point 3 b: the collapse glides on its picture");
        DxUi::PageHost& pages = *glide.Pages();
        pages.SetPage(std::make_unique<DxUi::Panel>()); // the Tree goes out: no use of glide.Tree() from here
        Check(pages.HasActiveTransition(), "point 3 b: the page change runs a transition");
        std::string seen;
        size_t transitionFrames = 0u;
        for (size_t step = 1u; step <= 120u && pages.HasActiveTransition(); ++step)
        {
            static_cast<void>(glide.Advance(frameMs(step)));
            glide.Frame();
            ++transitionFrames;
            seen += std::format(" {}", glide.View().GetStatistics().pageSnapshotBytes);
        }
        static_cast<void>(glide.Advance(16u));
        glide.Frame();
        const uint64_t afterLanding = glide.View().GetStatistics().pageSnapshotBytes;
        std::cout << "W5.5 r2b point 3 b (page changed): picture " << picture << " bytes; statistics over the " << transitionFrames
                  << " transition frames:" << seen << "; the frame after it landed: " << afterLanding << "\n";
        Check(! pages.HasActiveTransition() && afterLanding == 0u, "W5.5 r2b point 3 b: once the page change has landed, nothing holds the Tree's picture");
    }
    // (c) Round 3, point 4: an ancestor of the Tree is hidden mid-collapse (the Tree itself stays visible).
    {
        BasicGlideView<SyntheticModel> glide(InParentPanel{}, 96.0f, size_t{1'000u});
        Check(glide.Tree().RequestExpandedState(0u, false), "point 3 c: the folder collapses");
        glide.Frame();
        Check(glide.Moving() && DxUi::TreeTransitionAccess::GhostBytes(glide.Tree()) > 0u, "point 3 c: the collapse glides on its picture");
        glide.Parent()->SetVisible(false);
        static_cast<void>(glide.Advance(frameMs(1u)));
        glide.Frame();
        const uint64_t picture = DxUi::TreeTransitionAccess::GhostBytes(glide.Tree());
        const uint64_t stats   = glide.View().GetStatistics().pageSnapshotBytes;
        std::cout << "W5.5 r3 point 4 (ancestor hidden mid-collapse): picture " << picture << " bytes, statistics " << stats << ", gliding " << glide.Moving()
                  << "\n";
        Check(picture == 0u && stats == 0u && ! glide.Moving(), "W5.5 r3 point 4: a Tree whose ancestor is hidden mid-collapse lands and holds no picture");
    }
}

// Round 3, point 4 (re-review finding 4): a toggle while the Tree is not shown starts no glide and makes no picture: (a) the
// Tree is hidden, (b) its parent is hidden, (c) it is the page a PageHost is changing away from (the outgoing page of a
// page transition). The collapse holds 0 bytes (the view's statistics too, where no PageHost holds snapshots) and does not
// glide; (a) and (b) shown again draw the rows at rest.
inline void TestTreeToggleWhileNotShownStartsNoGlide()
{
    using SyntheticModel = PerformanceFixtures::Fx9::SyntheticTreeModel;
    size_t failing       = 0u;
    for (const bool ancestor : {false, true})
    {
        auto glide            = ancestor ? std::make_unique<BasicGlideView<SyntheticModel>>(InParentPanel{}, 96.0f, size_t{1'000u})
                                         : std::make_unique<BasicGlideView<SyntheticModel>>(96.0f, size_t{1'000u});
        DxUi::Control& hidden = ancestor ? static_cast<DxUi::Control&>(*glide->Parent()) : static_cast<DxUi::Control&>(glide->Tree());
        hidden.SetVisible(false);
        static_cast<void>(glide->Advance(16u));
        glide->Frame();
        Check(glide->Tree().RequestExpandedState(0u, false), "point 4: the hidden folder collapses");
        const uint64_t picture = DxUi::TreeTransitionAccess::GhostBytes(glide->Tree());
        const uint64_t stats   = glide->View().GetStatistics().pageSnapshotBytes;
        const bool gliding     = glide->Moving();
        hidden.SetVisible(true);
        static_cast<void>(glide->Advance(16u));
        glide->Frame();
        std::cout << "W5.5 r3 point 4 " << (ancestor ? "b (parent hidden)" : "a (Tree hidden)") << ": picture " << picture << " bytes, statistics " << stats
                  << ", gliding " << gliding << "; shown again: gliding " << glide->Moving() << "\n";
        failing += picture == 0u && stats == 0u && ! gliding && ! glide->Moving() ? 0u : 1u;
    }
    {
        BasicGlideView<SyntheticModel> glide(InPageHost{}, 96.0f, size_t{1'000u});
        DxUi::PageHost& pages = *glide.Pages();
        DxUi::Tree& tree      = glide.Tree();
        pages.SetPage(std::make_unique<DxUi::Panel>());
        Check(pages.HasActiveTransition() && pages.GetPage() != &tree, "point 4 c: the Tree is the outgoing page");
        static_cast<void>(tree.RequestExpandedState(0u, false));
        const uint64_t picture = DxUi::TreeTransitionAccess::GhostBytes(tree);
        const bool gliding     = glide.Moving();
        std::cout << "W5.5 r3 point 4 c (outgoing page): picture " << picture << " bytes, gliding " << gliding << "\n";
        failing += picture == 0u && ! gliding ? 0u : 1u; // the Tree goes with the transition: not used after this
    }
    Check(failing == 0u, "W5.5 r3 point 4: a toggle while the Tree is not shown starts no glide and makes no picture");
}

// Round 2b, point 4: during a glide, a frame painted through the paint regions equals a whole frame. Two views of one folder
// of 8 entries above 10 tail rows (a 200 DIP square Tree), in lockstep at 60 Hz: one paints its regions, the other whole frames from a fresh
// preparation (the incremental-versus-fresh oracle's switches). Both expand (or collapse) the folder; during the glide the
// pointer moves over the gliding rows every other frame and, at the sixth frame, one entry's text changes
// (NotifyDataChanged, the row count kept). Every frame of the glide and two after it are compared, at 96, 120 and 144 DPI.
inline void TestTreeGlideRegionFramesMatchWholeFrames()
{
    namespace Fx11   = PerformanceFixtures::Fx11;
    const auto whole = [](auto&& operation)
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        operation();
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
    };
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 120.0f, 144.0f})
        for (const bool expand : {true, false})
        {
            const std::vector<FolderGlideModel::Folder> folders{{.children = 8u, .expanded = ! expand}};
            FolderGlideView regions(dpi, folders, size_t{10u});
            std::optional<FolderGlideView> full;
            whole([&] { full.emplace(dpi, folders, size_t{10u}); });
            uint64_t regionRects = 0u, regionWhole = 0u; // what the region view painted: rectangles alone, or the whole view
            const auto both = [&](auto&& operation)
            {
                {
                    const DxUi::Detail::WorkCounterScope scope;
                    operation(regions);
                    regionRects += scope.Delta().frame.paintRegionRects;
                    regionWhole += scope.Delta().frame.paintRegionFull;
                }
                whole([&] { operation(*full); });
            };
            // A Tree of a quarter of the view: a region over half the view is painted whole (W4.9), as FX11's Tree would be.
            both([&](FolderGlideView& view)
            {
                view.Tree().SetBounds(D2D1::RectF(8.0f, 8.0f, 208.0f, 208.0f));
                static_cast<void>(view.Advance(16u));
                view.Frame();
            });
            regionRects = regionWhole = 0u;
            both([&](FolderGlideView& view) { Check(view.Tree().RequestExpandedState(0u, expand), "point 4: the folder toggles"); });
            size_t frames = 0u, moving = 0u, differingFrames = 0u, differingPixels = 0u;
            std::string firstDifference;
            for (size_t step = 0u; step <= 24u; ++step)
            {
                both([&](FolderGlideView& view)
                {
                    if (step != 0u)
                        static_cast<void>(view.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u)));
                    if (step % 2u == 1u)
                    {
                        // Over the rows that glide: the third to the sixth row, a row further each time.
                        const float y = 8.0f + 28.0f * static_cast<float>(2u + (step / 2u) % 4u) + 10.0f;
                        static_cast<void>(view.View().DispatchPointer(DxUi::PointerEvent{DxUi::PointerAction::Move, 120.0f, y}));
                    }
                    if (step == 6u)
                    {
                        view.GetModel().renamedEntry = 1u;
                        view.Tree().NotifyDataChanged();
                    }
                    view.Frame();
                });
                moving += regions.Moving() ? 1u : 0u;
                const std::vector<uint8_t> a = regions.Pixels();
                const std::vector<uint8_t> b = full->Pixels();
                Check(a.size() == b.size(), "point 4: both views have one size");
                size_t pixels = 0u;
                for (size_t offset = 0u; offset + 4u <= a.size(); offset += 4u)
                    if (std::memcmp(a.data() + offset, b.data() + offset, 4u) != 0)
                    {
                        if (pixels == 0u && firstDifference.empty())
                        {
                            const size_t at = offset / 4u;
                            firstDifference = std::format(" first at step {}, pixel ({}, {})", step, at % regions.Width(), at / regions.Width());
                        }
                        ++pixels;
                    }
                ++frames;
                differingPixels += pixels;
                differingFrames += pixels != 0u ? 1u : 0u;
            }
            std::cout << "W5.5 r2b point 4 (" << dpi << " DPI, " << (expand ? "expand" : "collapse") << "): " << frames << " frames, " << moving << " gliding, "
                      << differingFrames << " differ between region and whole frames (" << differingPixels << " pixels)" << firstDifference
                      << "; the region view painted " << regionRects << " rectangles alone and " << regionWhole << " whole frames\n";
            if (regionRects == 0u)
                failures.push_back(std::format("{} DPI {}: the region view painted no rectangle alone", dpi, expand ? "expand" : "collapse"));
            if (moving < 10u)
                failures.push_back(std::format("{} DPI {}: only {} frames glided", dpi, expand ? "expand" : "collapse", moving));
            if (differingPixels != 0u)
                failures.push_back(std::format("{} DPI {}: {} frames differ{}", dpi, expand ? "expand" : "collapse", differingFrames, firstDifference));
            whole([&] { full.reset(); });
        }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 r2b point 4: " << failure << '\n';
    Check(failures.empty(), "W5.5 r2b point 4: a region frame during a glide, with the pointer moving and a row's text changing, equals a whole frame");
}

// Round 2c, point 5: "Hit testing and UI Automation use the final layout during the glide" (UI_ControlsAndLayout.md, Tree
// expansion and collapse motion). A folder of 3 entries above 10 tail rows; the clock is held where the first tail row is drawn
// about half way between its two places (an expand and a collapse). A press and release at the first tail row's DRAWN place
// selects the row of the FINAL layout that lies there (not the tail row drawn there); at its FINAL place they select the tail
// row. The UI Automation element at either point is the row of the final layout there, with that row's final rectangle.
// Each check is printed with the numbers; the ones that fail are listed after them and make the test fail.
inline void TestTreeHitsAndUiaUseTheFinalLayoutDuringAGlide()
{
    namespace Fx11      = PerformanceFixtures::Fx11;
    const auto& variant = Fx11::kVariants[0];
    std::vector<std::string> failures;
    for (const bool expand : {true, false})
    {
        const char* const what = expand ? "expand" : "collapse";
        constexpr size_t kKids = 3u;
        FolderGlideView glide(96.0f, std::vector<FolderGlideModel::Folder>{{.children = kKids, .expanded = ! expand}}, size_t{10u});
        FolderGlideModel& model = glide.GetModel();
        AccessibilityBuildCost::Client client(glide.View(), expand ? 0x5C2A01u : 0x5C2A02u, variant.width, variant.height);
        static_cast<void>(client.Publish());
        Check(glide.Tree().RequestExpandedState(0u, expand), "point 5: the folder toggles");
        glide.Frame();
        // The first tail row's index in the final layout, and where it is drawn at the start.
        const size_t finalIndex     = expand ? 1u + kKids : 1u;
        const D2D1_RECT_F finalRect = *glide.Tree().GetVisibleItemHitRect(finalIndex);
        const float contentTop      = glide.Tree().GetVisibleItemHitRect(0u)->top;
        const float distance        = static_cast<float>(kKids) * 28.0f;
        float drawnTop              = finalRect.top;
        size_t held                 = 0u;
        for (size_t step = 1u; step <= 40u; ++step)
        {
            static_cast<void>(glide.Advance(Fx11::FrameTimeMs(60u, step) - Fx11::FrameTimeMs(60u, step - 1u)));
            glide.Frame();
            drawnTop = DrawnTop(DxUi::TreeTransitionAccess::Geometry(glide.Tree(), glide.NowUs()), finalIndex, finalRect.top);
            if (std::fabs(drawnTop - finalRect.top) <= distance * 0.5f)
            {
                held = step;
                break;
            }
        }
        Check(held != 0u && glide.Moving(), "point 5: the clock stops with the glide half way");
        const float offset = drawnTop - finalRect.top;
        const float drawnY = drawnTop + 14.0f;
        const float finalY = finalRect.top + 14.0f;
        // The row of the final layout under the drawn place.
        size_t underDrawn  = static_cast<size_t>(-1);
        const size_t count = model.GetVisibleItemCount();
        for (size_t row = 0u; row < count; ++row)
        {
            const std::optional<D2D1_RECT_F> rect = glide.Tree().GetVisibleItemHitRect(row);
            if (rect && drawnY >= rect->top && drawnY < rect->bottom)
                underDrawn = row;
        }
        Check(underDrawn != static_cast<size_t>(-1) && underDrawn != finalIndex && underDrawn != 0u,
              "point 5: the drawn place lies on another row of the final layout");
        DxUi::TreeItemData drawnItem, finalItem;
        model.GetVisibleItem(underDrawn, drawnItem);
        model.GetVisibleItem(finalIndex, finalItem);
        std::cout << "W5.5 r2c point 5 (" << what << "): clock held at frame " << held << "; first tail row (final index " << finalIndex << ") drawn at top "
                  << drawnTop << " DIP, final top " << finalRect.top << " (offset " << offset << ", content top " << contentTop
                  << "); the final layout's row at the drawn place is " << underDrawn << "\n";
        const auto click = [&](float y) -> std::vector<uint64_t>
        {
            static_cast<void>(glide.View().DispatchPointer({DxUi::PointerAction::Move, 120.0f, y}));
            static_cast<void>(glide.View().DispatchPointer({DxUi::PointerAction::Down, 120.0f, y}));
            static_cast<void>(glide.View().DispatchPointer({DxUi::PointerAction::Up, 120.0f, y}));
            return glide.Tree().GetSelectedItemIds();
        };
        const auto ids = [](const std::vector<uint64_t>& selected)
        {
            std::string text;
            for (const uint64_t id : selected)
                text += std::format(" {:#x}", id);
            return selected.empty() ? std::string(" none") : text;
        };
        const std::vector<uint64_t> atDrawn = click(drawnY);
        const std::vector<uint64_t> atFinal = click(finalY);
        std::cout << "W5.5 r2c point 5 (" << what << "): a click at the drawn place (y " << drawnY << ") selects" << ids(atDrawn)
                  << " (final layout's row there: " << std::format("{:#x}", drawnItem.id) << "), a click at the final place (y " << finalY << ") selects"
                  << ids(atFinal) << " (the tail row: " << std::format("{:#x}", finalItem.id) << ")\n";
        if (atDrawn != std::vector<uint64_t>{drawnItem.id})
            failures.push_back(std::format("{}: a click at the drawn place did not select the final layout's row there", what));
        if (atFinal != std::vector<uint64_t>{finalItem.id})
            failures.push_back(std::format("{}: a click at the final place did not select the tail row", what));
        Check(glide.Moving(), "point 5: the clicks leave the glide running");
        // UI Automation. The same two points.
        glide.Frame();
        static_cast<void>(client.Publish());
        const auto element = [&](float y, const std::wstring& expectedName, const D2D1_RECT_F& expectedRect, const char* place)
        {
            wil::com_ptr_nothrow<IRawElementProviderFragment> hit;
            Hr(client.Provider()->ElementProviderFromPoint(120.0, y, hit.put()), "point 5: UIA element from point");
            if (! hit)
            {
                failures.push_back(std::format("{}: no UIA element at the {} place", what, place));
                return;
            }
            wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
            Hr(hit->QueryInterface(IID_PPV_ARGS(simple.put())), "point 5: UIA simple provider");
            wil::unique_variant value;
            Hr(simple->GetPropertyValue(UIA_NamePropertyId, value.addressof()), "point 5: UIA name");
            const std::wstring name = value.vt == VT_BSTR && value.bstrVal ? value.bstrVal : L"";
            UiaRect bounds{};
            Hr(hit->get_BoundingRectangle(&bounds), "point 5: UIA bounding rectangle");
            std::wcout << L"W5.5 r2c point 5 (" << (expand ? L"expand" : L"collapse") << L"): UIA at the " << (place[0] == 'd' ? L"drawn" : L"final")
                       << L" place: \"" << name << L"\" top " << bounds.top << L" height " << bounds.height << L" (the final layout's row there: \""
                       << expectedName << L"\" top " << expectedRect.top << L")\n";
            if (name.find(expectedName) == std::wstring::npos || std::fabs(bounds.top - static_cast<double>(expectedRect.top)) > 0.5)
                failures.push_back(std::format("{}: the UIA element at the {} place is not the final layout's row there", what, place));
        };
        element(drawnY, drawnItem.text, *glide.Tree().GetVisibleItemHitRect(underDrawn), "drawn");
        element(finalY, finalItem.text, finalRect, "final");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 r2c point 5: " << failure << '\n';
    Check(failures.empty(), "W5.5 r2c point 5: hit testing and UI Automation use the final layout while the rows glide");
}

// The W5.5 review corrections, by name (--test-tree-glide <name>, no window); "all" runs each. Returns 1 for an unknown name.
inline int RunCorrection(std::wstring_view name)
{
    const std::pair<std::wstring_view, void (*)()> tests[]{
        {L"TestTreeLargeFolderCollapseReadsOnlyTheViewport", &TestTreeLargeFolderCollapseReadsOnlyTheViewport},
        {L"TestTreeCollapsePictureDrawsPendingRowsAsDrawn", &TestTreeCollapsePictureDrawsPendingRowsAsDrawn},
        {L"TestTreePendingRowsDrawNoContent", &TestTreePendingRowsDrawNoContent},
        {L"TestTreeCollapsePictureIsTheRowsAsDrawn", &TestTreeCollapsePictureIsTheRowsAsDrawn},
        {L"TestTreeRefusedCollapseLeavesTheGlideInFlight", &TestTreeRefusedCollapseLeavesTheGlideInFlight},
        {L"TestTreeCollapseThatDoesNotGlideKeepsNoPicture", &TestTreeCollapseThatDoesNotGlideKeepsNoPicture},
        {L"TestTreeNestedBandKeepsTheOuterClipAndFade", &TestTreeNestedBandKeepsTheOuterClipAndFade},
        {L"TestTreeRetargetAfterFirstArrivalKeepsTheDrawnPlace", &TestTreeRetargetAfterFirstArrivalKeepsTheDrawnPlace},
        {L"TestTreeCollapsePictureSurvivesAModelThatEndsTheGlide", &TestTreeCollapsePictureSurvivesAModelThatEndsTheGlide},
        {L"TestTreeCollapsePictureGoesWithItsDevice", &TestTreeCollapsePictureGoesWithItsDevice},
        {L"TestTreeCollapsePictureUnderATranslatedParent", &TestTreeCollapsePictureUnderATranslatedParent},
        {L"TestTreeHiddenMidCollapseHoldsNoPicture", &TestTreeHiddenMidCollapseHoldsNoPicture},
        {L"TestTreeGlideRegionFramesMatchWholeFrames", &TestTreeGlideRegionFramesMatchWholeFrames},
        {L"TestTreeHitsAndUiaUseTheFinalLayoutDuringAGlide", &TestTreeHitsAndUiaUseTheFinalLayoutDuringAGlide},
        {L"TestTreeReversedToggleKeepsTheFade", &TestTreeReversedToggleKeepsTheFade},
        {L"TestTreeToggleThatDoesNotGlideLeavesTheGlideInFlight", &TestTreeToggleThatDoesNotGlideLeavesTheGlideInFlight},
        {L"TestTreeToggleOfTheLastRevealedChildKeepsTheRows", &TestTreeToggleOfTheLastRevealedChildKeepsTheRows},
        {L"TestTreeLazyReloadRevealsFromBelowItsPlace", &TestTreeLazyReloadRevealsFromBelowItsPlace},
        {L"TestTreeToggleThatMovesOtherRowsLands", &TestTreeToggleThatMovesOtherRowsLands},
        {L"TestTreeCollapseThatAlsoOpensAnotherFolderPrintsItsGlide", &TestTreeCollapseThatAlsoOpensAnotherFolderPrintsItsGlide},
        {L"TestTreeCollapseThatClampsTheScrollKeepsTheDrawnPlaces", &TestTreeCollapseThatClampsTheScrollKeepsTheDrawnPlaces},
        {L"TestTreeToggleWhileNotShownStartsNoGlide", &TestTreeToggleWhileNotShownStartsNoGlide},
    };
    bool found = false;
    for (const auto& [testName, test] : tests)
        if (name == L"all" || name == testName)
        {
            found = true;
            test();
            std::wcout << L"PASS " << testName << L"\n";
        }
    return found ? 0 : 1;
}

inline void Run()
{
    TestTreeGlideGateOnFx11();
    TestTreeGlideCostDoesNotGrowWithTheFolder();
    TestTreeGlideRetargetKeepsPlaceAndVelocity();
    TestTreeGlideReducedMotionLandsAtOnce();
    TestTreeGlideDrawerAtOneHundredFiftyPercent();
    TestFx9TreeKeysReadOnlyTheFocusedRow();
    TestFx11TreeTransitionsReadTheItemTheIndexAndThePicture();
    TestFx11TreeSlideCreatesLayoutsOnlyForNewRowsEmbedded();
    TestFx11TreeNominalTextBoxDrawsTheSamePixelsEmbedded();
    TestTreeIdIndexBytesPerVisibleRow();
    TestTreePaintRecordStartsAtDefaults();
    TestTreeMotionCasesAreDeterministic();
    static_cast<void>(RunCorrection(L"all"));
}
} // namespace TreeDataPathTests
