#pragma once
// A Tree's rows in view glide to their new places after a reorder drop (plan item W5.5; Specs/UI/UI_ControlsAndLayout.md,
// "Layout transitions"), on the embedded host, WARP, the clock driven by the test. Included once from
// Embedded.Tests.Embedded.cpp after the Grid's rows glide tests; uses Check, Hr, StoppedTestClock, AnimationRequested, the
// allocation instrument and AccessibilityBuildCost::Client from there. The Embedded suite runs it, and alone with
// --test-tree-reorder-glide <name|all>.
//
// The scene: a Tree filling a 400 x 480 view (rows of 28 DIP), 40 root items 100..139. Root 102 is expanded with children 2001
// and 2002, root 108 is collapsed with child 2101, root 112 is expanded with children 2201 and 2202. Visible rows: 100 101 102
// 2001 2002 103 104 105 106 107 108 109 110 111 112 2201 2202 113 ... A drop is a pointer drag of a row on the embedded host;
// the delegate moves the model and publishes the change.
#include "Controls/DxUi.LayoutTransition.h"
#include "Support/WorkCounters.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

namespace TreeReorderGlideTests
{
struct Calls
{
    size_t count = 0u;
    size_t items = 0u;
    size_t finds = 0u;
    [[nodiscard]] size_t Total() const noexcept
    {
        return count + items + finds;
    }
};

struct Node
{
    uint64_t id   = 0u;
    bool expanded = false;
    std::vector<Node> children;
};

struct Row
{
    uint64_t id = 0u;
    std::optional<uint64_t> parent;
    uint32_t depth   = 0u;
    bool hasChildren = false;
    bool expanded    = false;
};

class Model : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    explicit Model(size_t roots = 40u)
    {
        for (size_t root = 0u; root < roots; ++root)
            this->roots.push_back(Node{100u + root, false, {}});
        const auto give = [this](uint64_t id, bool expanded, std::initializer_list<uint64_t> children)
        {
            Node* const node = Find(this->roots, id);
            if (! node)
                return;
            node->expanded = expanded;
            for (const uint64_t child : children)
                node->children.push_back(Node{child, false, {}});
        };
        give(102u, true, {2001u, 2002u});
        give(108u, false, {2101u});
        give(112u, true, {2201u, 2202u});
        Flatten();
    }
    std::vector<Node> roots;
    std::vector<Row> rows;
    mutable Calls calls;
    DxUi::Tree* tree = nullptr;
    bool publish     = true;  // the delegate publishes its move inside the callback
    bool publishTwo  = false; // as two notifications: the row taken out, then put back at its new place
    bool applyToggle = true;  // false: the delegate applies an expand or collapse later (nothing changes, nothing is published)
    // Multiple selection: the other selected rows, which the delegate moves with the pressed row (each put before it, in order).
    std::vector<uint64_t> carried;
    size_t drops     = 0u;
    size_t dropCalls = 0u; // the model calls the Tree made from the release to the callback
    size_t callsAtUp = 0u;
    DxUi::TreeDrop last{};

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        ++calls.count;
        return rows.size();
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& item) const override
    {
        ++calls.items;
        const Row& row   = rows[visibleIndex];
        item.id          = row.id;
        item.parentId    = row.parent;
        item.depth       = row.depth;
        item.hasChildren = row.hasChildren;
        item.expanded    = row.expanded;
        wchar_t text[32]{};
        static_cast<void>(swprintf_s(text, L"Item %llu", static_cast<unsigned long long>(row.id)));
        item.text.assign(text);
    }
    [[nodiscard]] std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept override
    {
        ++calls.finds;
        return IndexOf(itemId);
    }
    void OnTreeReorder(const DxUi::TreeDrop& drop) override
    {
        dropCalls = calls.Total() - callsAtUp;
        ++drops;
        last = drop;
        Move(drop, publish && publishTwo);
        for (const uint64_t id : carried)
            Move(DxUi::TreeDrop{id, drop.sourceId, DxUi::TreeDropPlace::Before});
        if (publish && tree)
            tree->NotifyDataChanged();
    }
    void OnTreeToggleExpanded(uint64_t itemId, bool expanded) override
    {
        if (! applyToggle)
            return;
        if (Node* const node = Find(roots, itemId))
            node->expanded = expanded;
        Flatten();
        if (tree)
            tree->NotifyDataChanged();
    }
    [[nodiscard]] std::optional<size_t> IndexOf(uint64_t itemId) const noexcept
    {
        for (size_t index = 0u; index < rows.size(); ++index)
            if (rows[index].id == itemId)
                return index;
        return std::nullopt;
    }
    // `publishTaken`: the row taken out is published before it is put back (the caller publishes the rest).
    void Move(const DxUi::TreeDrop& drop, bool publishTaken = false)
    {
        std::vector<Node>* from = nullptr;
        size_t at               = 0u;
        if (! Locate(roots, drop.sourceId, from, at))
            return;
        Node moved = std::move((*from)[at]);
        from->erase(from->begin() + static_cast<std::ptrdiff_t>(at));
        if (publishTaken && tree)
        {
            Flatten();
            tree->NotifyDataChanged();
        }
        if (drop.place == DxUi::TreeDropPlace::Inside)
        {
            if (Node* const target = Find(roots, drop.targetId))
                target->children.push_back(std::move(moved));
        }
        else
        {
            std::vector<Node>* into = nullptr;
            size_t place            = 0u;
            if (Locate(roots, drop.targetId, into, place))
                into->insert(into->begin() + static_cast<std::ptrdiff_t>(place + (drop.place == DxUi::TreeDropPlace::After ? 1u : 0u)), std::move(moved));
        }
        Flatten();
    }
    void Flatten()
    {
        rows.clear();
        const std::function<void(const std::vector<Node>&, std::optional<uint64_t>, uint32_t)> walk =
            [&](const std::vector<Node>& nodes, std::optional<uint64_t> parent, uint32_t depth)
        {
            for (const Node& node : nodes)
            {
                rows.push_back(Row{node.id, parent, depth, ! node.children.empty(), node.expanded});
                if (node.expanded)
                    walk(node.children, node.id, depth + 1u);
            }
        };
        walk(roots, std::nullopt, 0u);
    }

private:
    [[nodiscard]] static Node* Find(std::vector<Node>& nodes, uint64_t id)
    {
        for (Node& node : nodes)
        {
            if (node.id == id)
                return &node;
            if (Node* const found = Find(node.children, id))
                return found;
        }
        return nullptr;
    }
    [[nodiscard]] static bool Locate(std::vector<Node>& nodes, uint64_t id, std::vector<Node>*& in, size_t& at)
    {
        for (size_t index = 0u; index < nodes.size(); ++index)
        {
            if (nodes[index].id == id)
            {
                in = &nodes;
                at = index;
                return true;
            }
            if (Locate(nodes[index].children, id, in, at))
                return true;
        }
        return false;
    }
};

// An embedded WARP view: a Panel root holding one Tree that fills it, painted and settled; reordering on.
struct TreeView
{
    GraphicsFixture& gpu;
    Model& model;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root = nullptr;
    DxUi::Tree* tree  = nullptr;
    uint64_t clockMs  = 1'000'000u;
    float dpi         = 96.0f;
    UINT width        = 0u;
    UINT height       = 0u;
    // The application's requestPreparation: counted; armed, it takes the Tree out of its parent and destroys it there.
    size_t requests    = 0u;
    bool dropOnRequest = false;
    bool dropped       = false;

    // `requestPreparation`: the view is given the application's callback below (the other tests run without one).
    TreeView(GraphicsFixture& device,
             Model& treeModel,
             UINT widthPx            = 400u,
             UINT heightPx           = 480u,
             float treeHeightDip     = 0.0f,
             float viewDpi           = 96.0f,
             bool requestPreparation = false)
        : gpu(device),
          model(treeModel),
          dpi(viewDpi),
          width(widthPx),
          height(heightPx)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "Tree reorder glide graphics");
        DxUi::EmbeddedCallbacks callbacks{};
        callbacks.context            = this;
        callbacks.requestPreparation = requestPreparation ? &TreeView::Requested : nullptr;
        Hr(view.Attach(std::move(graphics), StoppedTestClock(callbacks)), "Tree reorder glide attach");
        SetReducedMotion(false);
        const float wide = static_cast<float>(width) * 96.0f / dpi;
        const float tall = static_cast<float>(height) * 96.0f / dpi;
        auto panel       = std::make_unique<DxUi::Panel>();
        panel->SetBounds(D2D1::RectF(0.0f, 0.0f, wide, tall));
        root = panel.get();
        tree = root->AddChild<DxUi::Tree>();
        tree->SetBounds(D2D1::RectF(0.0f, 0.0f, wide, treeHeightDip > 0.0f ? treeHeightDip : tall));
        tree->SetModel(&model);
        tree->SetDelegate(&model);
        tree->SetReorderEnabled(true);
        model.tree = tree;
        view.Controls().SetRoot(std::move(panel));
        Frame();
        static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
        Settle();
    }
    TreeView(const TreeView&)            = delete;
    TreeView& operator=(const TreeView&) = delete;
    TreeView(TreeView&&)                 = delete;
    TreeView& operator=(TreeView&&)      = delete;
    ~TreeView()
    {
        model.tree = nullptr;
        view.Controls().SetRoot({});
    }
    static void Requested(void* context) noexcept
    {
        auto* const self = static_cast<TreeView*>(context);
        ++self->requests;
        if (! self->dropOnRequest || ! self->tree)
            return;
        self->dropOnRequest                  = false;
        self->dropped                        = true;
        self->tree                           = nullptr;
        self->model.tree                     = nullptr;
        std::unique_ptr<DxUi::Control> taken = self->root->TakeChild(0u);
        static_cast<void>(self->root->CompactChildren());
        taken.reset();
    }
    void SetReducedMotion(bool reduced, DxUi::MotionMode form = DxUi::MotionMode::Remove)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = reduced;
        theme.reducedMotionForm  = form;
        view.Controls().SetTheme(theme);
    }
    void Frame()
    {
        Hr(view.Prepare(width, height, dpi), "Tree reorder glide prepare");
    }
    [[nodiscard]] bool TickRequested() const noexcept
    {
        return AnimationRequested(view.GetAnimationRequest());
    }
    void Advance(uint64_t stepMs)
    {
        clockMs += stepMs;
        if (TickRequested())
            static_cast<void>(view.AdvanceAnimation(clockMs));
        Frame();
    }
    size_t Settle()
    {
        size_t frames = 0u;
        for (; frames < 300u && TickRequested(); ++frames)
            Advance(16u);
        return frames;
    }
    [[nodiscard]] std::vector<uint8_t> Pixels()
    {
        DxUi::WindowHostBitmapCapture surface;
        Hr(view.DebugReadSurfaceForTest(surface), "Tree reorder glide surface read");
        return std::move(surface.bgraPixels);
    }
    // The same state painted whole, with nothing in flight added: the pixels a fresh paint gives.
    [[nodiscard]] std::vector<uint8_t> WholePixels()
    {
        view.MarkDirty();
        Frame();
        return Pixels();
    }
    [[nodiscard]] bool Gliding() const noexcept
    {
        return DxUi::TreeTransitionAccess::IsReorderGliding(*tree);
    }
    [[nodiscard]] float Offset(uint64_t id) const noexcept
    {
        return DxUi::TreeTransitionAccess::ReorderRowOffset(*tree, id);
    }
    [[nodiscard]] size_t Held() const noexcept
    {
        return DxUi::TreeTransitionAccess::ReorderHeldBytes(*tree);
    }
    void Pointer(DxUi::PointerAction action, D2D1_POINT_2F dip, float wheel = 0.0f)
    {
        DxUi::PointerEvent event{};
        event.xPixels    = std::round(dip.x * dpi / 96.0f);
        event.yPixels    = std::round(dip.y * dpi / 96.0f);
        event.action     = action;
        event.wheelDelta = wheel;
        static_cast<void>(view.DispatchPointer(event));
    }
    // A point on row `index`'s text, `along` of the way down the row.
    [[nodiscard]] D2D1_POINT_2F RowPoint(size_t index, float along = 0.5f) const
    {
        const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(index);
        Check(rect.has_value(), "the Tree row is in view");
        return D2D1::Point2F(rect->left + 140.0f, rect->top + (rect->bottom - rect->top) * along);
    }
    // The tops at rest of the rows in view, by id.
    [[nodiscard]] std::vector<std::pair<uint64_t, float>> RestTops() const
    {
        std::vector<std::pair<uint64_t, float>> tops;
        for (size_t row = 0u; row < model.rows.size(); ++row)
            if (const std::optional<D2D1_RECT_F> rect = tree->GetVisibleItemHitRect(row); rect && rect->bottom > rect->top)
                tops.emplace_back(model.rows[row].id, rect->top);
        return tops;
    }
    // A reorder drag of row `source` released on row `target` at `along`; a frame is painted during the drag. Returns the drop
    // the delegate received (none: no drop). The release paints nothing.
    std::optional<DxUi::TreeDrop> Drag(size_t source, size_t target, float along)
    {
        const size_t dropsBefore    = model.drops;
        const D2D1_POINT_2F press   = RowPoint(source);
        const D2D1_POINT_2F release = RowPoint(target, along);
        Pointer(DxUi::PointerAction::Move, press);
        Pointer(DxUi::PointerAction::Down, press);
        Advance(16u);
        Pointer(DxUi::PointerAction::Move, D2D1::Point2F(release.x, release.y));
        Advance(16u);
        model.callsAtUp = model.calls.Total();
        Pointer(DxUi::PointerAction::Up, release);
        return model.drops != dropsBefore ? std::optional<DxUi::TreeDrop>(model.last) : std::nullopt;
    }
};

[[nodiscard]] inline std::optional<float> TopOf(const std::vector<std::pair<uint64_t, float>>& tops, uint64_t id)
{
    for (const auto& [rowId, top] : tops)
        if (rowId == id)
            return top;
    return std::nullopt;
}

// The expected glide of a drop: every row in view before and after moves from its old top to its new one.
[[nodiscard]] inline std::vector<std::string> CheckStartedGlide(const TreeView& view,
                                                                const std::vector<std::pair<uint64_t, float>>& before,
                                                                const std::vector<std::pair<uint64_t, float>>& after,
                                                                size_t& moved,
                                                                float scale = 1.0f)
{
    std::vector<std::string> failures;
    moved = 0u;
    for (const auto& [id, top] : after)
    {
        const std::optional<float> old = TopOf(before, id);
        const float expected           = old ? *old - top : 0.0f;
        if (old && *old != top)
            ++moved;
        const float drawn = view.Offset(id);
        if (std::fabs(drawn - std::round(expected * scale) / scale) > 0.01f)
            failures.push_back(std::format("row {}: drawn {} DIP from its place, expected {}", id, drawn, expected));
    }
    return failures;
}

// ---- 1. A drop Before, After and Inside an expanded target ----------------------------------------------------------------
// The drop's change starts the glide: in its first frame every row in view is drawn where it was drawn before; at the frozen
// half every moving row is half way (whole device pixels); at rest no row is offset, no frame is asked, nothing is held and the
// pixels equal a whole paint of the same state.
inline void TestTreeReorderGlideDrops(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    struct Case
    {
        const char* name;
        size_t source;
        size_t target;
        float along;
        DxUi::TreeDropPlace place;
        bool publishLater;
    };
    const Case cases[]{
        {"Before", 6u, 12u, 0.1f, DxUi::TreeDropPlace::Before, false},         // 104 before 110
        {"After", 13u, 1u, 0.9f, DxUi::TreeDropPlace::After, true},            // 111 after 101, published after the callback
        {"Inside expanded", 7u, 14u, 0.5f, DxUi::TreeDropPlace::Inside, false} // 105 into 112, after 2202
    };
    for (const Case& test : cases)
    {
        Model model;
        model.publish = ! test.publishLater;
        TreeView view(gpu, model);
        const auto before                        = view.RestTops();
        const std::optional<DxUi::TreeDrop> drop = view.Drag(test.source, test.target, test.along);
        if (! drop || drop->place != test.place)
        {
            failures.push_back(std::format("{}: the drag made no {} drop", test.name, test.name));
            continue;
        }
        const bool marked = DxUi::TreeTransitionAccess::IsReorderDropMarked(*view.tree);
        if (test.publishLater)
            view.tree->NotifyDataChanged();
        const auto after = view.RestTops();
        view.Frame();
        size_t moved                     = 0u;
        std::vector<std::string> started = CheckStartedGlide(view, before, after, moved);
        const bool asked                 = view.TickRequested();
        const size_t gliding             = DxUi::TreeTransitionAccess::ReorderMovingRows(*view.tree);
        const size_t held                = view.Held();
        std::cout << "W5.5 Tree reorder test 1 (" << test.name << "): " << model.dropCalls << " model calls from the release to the delegate, marked " << marked
                  << "; " << moved << " rows move, " << gliding << " glide, tick asked " << asked << ", block " << held << " bytes\n";
        for (const std::string& failure : started)
            failures.push_back(std::format("{}: {}", test.name, failure));
        if (moved == 0u || gliding != moved || ! asked || held == 0u)
            failures.push_back(std::format("{}: the first frame does not start the glide of the {} rows that moved", test.name, moved));
        DxUi::Detail::SetLayoutGlideFrozenForTest(0.5f);
        view.view.MarkDirty();
        view.Frame();
        size_t halfWay = 0u;
        for (const auto& [id, top] : after)
            if (const std::optional<float> old = TopOf(before, id); old && *old != top && std::fabs(view.Offset(id) - std::round((*old - top) * 0.5f)) <= 0.01f)
                ++halfWay;
        DxUi::Detail::SetLayoutGlideFrozenForTest(std::nullopt);
        const size_t frames                = view.Settle();
        const bool atRest                  = ! view.Gliding() && ! view.TickRequested() && view.Held() == 0u;
        const std::vector<uint8_t> settled = view.Pixels();
        const bool equal                   = settled == view.WholePixels();
        std::cout << "W5.5 Tree reorder test 1 (" << test.name << "): at the frozen half " << halfWay << " of " << moved << " rows half way; settled after "
                  << frames << " frames, at rest " << atRest << ", pixels equal a whole paint " << equal << "\n";
        if (halfWay != moved || frames < 8u || ! atRest || ! equal)
            failures.push_back(std::format("{}: the glide is not half way at the half or does not land at rest on a whole paint", test.name));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 1: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 1: after a drop Before, After or Inside, the rows in view glide from where they were drawn");
}

// ---- 2. A dropped expanded item -------------------------------------------------------------------------------------------
// Its children travel with it: each is drawn at the dropped row's offset in every frame of the glide.
inline void TestTreeReorderGlideChildrenTravel(GraphicsFixture& gpu)
{
    Model model;
    TreeView view(gpu, model);
    const auto before                        = view.RestTops();
    const std::optional<DxUi::TreeDrop> drop = view.Drag(2u, 11u, 0.9f); // 102 (with 2001, 2002) after 109
    const auto after                         = view.RestTops();
    view.Frame();
    size_t moved                      = 0u;
    std::vector<std::string> failures = CheckStartedGlide(view, before, after, moved);
    size_t frames = 0u, together = 0u;
    for (; frames < 300u && view.Gliding(); ++frames)
    {
        const float parent = view.Offset(102u);
        together += (view.Offset(2001u) == parent && view.Offset(2002u) == parent) ? 1u : 0u; // the last frames: 0 for all three
        view.Advance(16u);
    }
    std::cout << "W5.5 Tree reorder test 2 (expanded item): drop " << (drop ? static_cast<int>(drop->place) : -1) << ", " << moved << " rows move; " << together
              << " of " << frames << " glide frames draw both children at their parent's offset\n";
    if (! drop || drop->place != DxUi::TreeDropPlace::After || frames < 8u || together != frames)
        failures.push_back("the children of the dropped item do not travel with it");
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 2: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 2: the visible children of a dropped expanded item travel with it");
}

// ---- 3. Only a drop's change glides ---------------------------------------------------------------------------------------
// The same move made by the application with no drop is painted at once: no frame asked, no block, the paint's model calls
// printed (the base's figures for the same scene). A drop whose delegate publishes nothing: the mark goes at the first whole
// paint, nothing glides, nothing is held; a change published after that paint is drawn at once.
inline void TestTreeReorderGlideOnlyForADrop(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    {
        Model model;
        TreeView view(gpu, model);
        model.calls = {};
        model.Move(DxUi::TreeDrop{104u, 110u, DxUi::TreeDropPlace::Before});
        view.tree->NotifyDataChanged();
        const Calls atChange = model.calls;
        model.calls          = {};
        view.Frame();
        const Calls atPaint            = model.calls;
        const bool asked               = view.TickRequested();
        const size_t frames            = view.Settle();
        const size_t held              = view.Held();
        const std::vector<uint8_t> now = view.Pixels();
        const bool equal               = now == view.WholePixels();
        std::cout << "W5.5 Tree reorder test 3 (no drop): sizeof(Tree) " << sizeof(DxUi::Tree) << " bytes; at the change " << atChange.Total()
                  << " model calls; the paint " << atPaint.count << " counts, " << atPaint.items << " items, " << atPaint.finds << " finds; tick asked "
                  << asked << ", frames after " << frames << ", block " << held << " bytes, gliding " << view.Gliding() << ", pixels equal a whole paint "
                  << equal << "\n";
        if (asked || frames != 0u || held != 0u || view.Gliding() || ! equal)
            failures.push_back("a change with no drop does not paint at once");
    }
    {
        Model model;
        model.publish = false;
        TreeView view(gpu, model);
        const std::optional<DxUi::TreeDrop> drop = view.Drag(6u, 12u, 0.1f);
        const bool marked                        = DxUi::TreeTransitionAccess::IsReorderDropMarked(*view.tree);
        view.Frame(); // the first whole paint after the drop, with no change
        const bool markedAfter = DxUi::TreeTransitionAccess::IsReorderDropMarked(*view.tree);
        const size_t heldAfter = view.Held();
        view.tree->NotifyDataChanged(); // too late: drawn at once
        view.Frame();
        const bool gliding = view.Gliding();
        const bool asked   = view.TickRequested();
        view.Settle();
        std::cout << "W5.5 Tree reorder test 3 (drop, nothing published): drop " << drop.has_value() << ", marked " << marked << ", after a paint marked "
                  << markedAfter << ", block " << heldAfter << " bytes; a change published after it glides " << gliding << ", tick asked " << asked << "\n";
        if (! drop || ! marked || markedAfter || heldAfter != 0u || gliding || view.Held() != 0u)
            failures.push_back("a drop whose delegate publishes nothing leaves a mark, a glide or a block");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 3: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 3: only the change that answers a drop glides; any other change is drawn at once");
}

// ---- 4. Landings ----------------------------------------------------------------------------------------------------------
// "Lands": a glide in flight, the cause, then one frame: nothing glides, and no frame is asked after it (but an expand or a
// collapse, whose own glide then runs). "Never": reduced motion before the drop: its change does not glide.
inline void TestTreeReorderGlideLandings(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    using Cause = std::function<void(TreeView&)>;
    const std::vector<std::pair<const char*, Cause>> causes{
        {"reduced motion", [](TreeView& view) { view.SetReducedMotion(true); }},
        {"the Reduce form", [](TreeView& view) { view.SetReducedMotion(true, DxUi::MotionMode::Reduce); }},
        {"hidden",
         [](TreeView& view)
    {
        view.tree->SetVisible(false);
        view.tree->SetVisible(true);
    }},
        {"disabled", [](TreeView& view) { view.tree->SetEnabled(false); }},
        {"new model", [](TreeView& view) { view.tree->SetModel(&view.model); }},
        {"row height", [](TreeView& view) { view.tree->SetRowHeightDip(32.0f); }},
        {"size", [](TreeView& view) { view.tree->SetBounds(D2D1::RectF(0.0f, 0.0f, 380.0f, 470.0f)); }},
        {"DPI", [](TreeView& view) { view.dpi = 120.0f; }},
        {"density", [](TreeView& view) { view.tree->SetDensity(DxUi::Density::Compact); }},
        {"flow direction", [](TreeView& view) { view.tree->SetFlowDirection(DxUi::FlowDirection::RightToLeft); }},
        {"scroll by the application", [](TreeView& view) { view.tree->DebugSetVerticalScrollOffset(56.0); }},
        {"scroll by the user", [](TreeView& view) { view.Pointer(DxUi::PointerAction::Wheel, view.RowPoint(3u), -120.0f); }},
        {"a change with no drop", [](TreeView& view) { view.tree->NotifyDataChanged(); }},
        {"ResetInteractionState", [](TreeView& view) { view.view.Controls().ResetInteractionState(); }},
        {"collapse", [](TreeView& view) { static_cast<void>(view.tree->RequestExpandedState(*view.model.IndexOf(112u), false)); }},
    };
    for (const auto& [what, cause] : causes)
    {
        Model model;
        TreeView view(gpu, model);
        static_cast<void>(view.Drag(6u, 12u, 0.1f));
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        const bool before = view.Gliding();
        cause(view);
        view.Advance(16u);
        const bool after  = view.Gliding();
        const size_t held = view.Held();
        view.Advance(16u);
        // A collapse runs its own glide, a wheel its own scroll spring: they may ask frames of their own.
        const bool expansion = std::string_view(what) == "collapse" || std::string_view(what) == "scroll by the user";
        const bool asked     = view.TickRequested();
        std::cout << "W5.5 Tree reorder test 4 (lands: " << what << "): gliding before " << before << ", after " << after << ", block " << held
                  << " bytes, a frame later tick asked " << asked << (expansion ? " (its own motion)" : "") << "\n";
        if (! before || after || held != 0u || (asked && ! expansion))
            failures.push_back(std::format("{} does not land the glide at once", what));
    }
    for (const DxUi::MotionMode form : {DxUi::MotionMode::Remove, DxUi::MotionMode::Reduce})
    {
        // Reduced motion before the drop, in both its forms: nothing glides.
        Model model;
        TreeView view(gpu, model);
        view.SetReducedMotion(true, form);
        view.Frame();
        static_cast<void>(view.Drag(6u, 12u, 0.1f));
        view.Frame();
        std::cout << "W5.5 Tree reorder test 4 (never: reduced motion): gliding " << view.Gliding() << ", block " << view.Held() << " bytes\n";
        if (view.Gliding() || view.Held() != 0u)
            failures.push_back("a drop under reduced motion glides");
    }
    {
        // Taken out of its host under a glide.
        Model model;
        TreeView view(gpu, model);
        static_cast<void>(view.Drag(6u, 12u, 0.1f));
        view.Frame();
        view.Advance(16u);
        const bool before                    = view.Gliding();
        std::unique_ptr<DxUi::Control> taken = view.root->TakeChild(0u);
        static_cast<void>(view.root->CompactChildren());
        const auto* const out = static_cast<DxUi::Tree*>(taken.get());
        const bool after      = DxUi::TreeTransitionAccess::IsReorderGliding(*out);
        const size_t held     = DxUi::TreeTransitionAccess::ReorderHeldBytes(*out);
        view.Advance(16u);
        std::cout << "W5.5 Tree reorder test 4 (lands: out of its host): gliding before " << before << ", after " << after << ", block " << held
                  << " bytes, a frame later tick asked " << view.TickRequested() << "\n";
        if (! before || after || held != 0u || view.TickRequested())
            failures.push_back("taken out of its host, the Tree keeps gliding");
        view.tree       = nullptr;
        view.model.tree = nullptr;
    }
    {
        // A drop Inside a collapsed target: the row goes into it, the rows below close the gap and land.
        Model model;
        TreeView view(gpu, model);
        const std::optional<DxUi::TreeDrop> drop = view.Drag(7u, 10u, 0.5f); // 105 into 108
        view.Frame();
        const bool gone     = ! model.IndexOf(105u).has_value();
        const size_t frames = view.Settle();
        const bool equal    = view.Pixels() == view.WholePixels();
        std::cout << "W5.5 Tree reorder test 4 (Inside a collapsed target): drop " << (drop ? static_cast<int>(drop->place) : -1) << ", the row hidden " << gone
                  << ", settled after " << frames << " frames, at rest " << ! view.Gliding() << ", pixels equal a whole paint " << equal << "\n";
        if (! drop || drop->place != DxUi::TreeDropPlace::Inside || ! gone || view.Gliding() || view.Held() != 0u || ! equal)
            failures.push_back("a drop Inside a collapsed target does not land at rest");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 4: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 4: every landing cause lands the glide at once with no frame after");
}

// ---- 5. The state is at once ----------------------------------------------------------------------------------------------
// From the change on (before any frame, and in the first frame of the glide) the hit test, the selection, the focus, the row
// rectangles and UI Automation's element and rectangle at the dropped row's place are those of the rows at rest.
inline void TestTreeReorderGlideStateAtOnce(GraphicsFixture& gpu)
{
    Model model;
    TreeView view(gpu, model);
    AccessibilityBuildCost::Client client(view.view, 0x5C2B56u, view.width, view.height);
    static_cast<void>(client.Publish());
    std::vector<std::string> failures;
    const auto check = [&](const char* when)
    {
        const std::optional<size_t> index     = model.IndexOf(104u);
        const std::optional<D2D1_RECT_F> rect = index ? view.tree->GetVisibleItemHitRect(*index) : std::nullopt;
        if (! index || ! rect)
        {
            failures.push_back(std::format("{}: the dropped row is not in view", when));
            return;
        }
        const D2D1_POINT_2F center{(rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f};
        const std::optional<size_t> hit = view.tree->FindVisibleItemAtPoint(center);
        const bool selection            = view.tree->IsItemSelected(104u) && view.tree->GetSelectedItemId() == std::optional<uint64_t>(104u);
        const bool focus                = view.tree->GetFocusedItemId() == std::optional<uint64_t>(104u);
        static_cast<void>(client.Publish());
        wil::com_ptr_nothrow<IRawElementProviderFragment> element;
        Hr(client.Provider()->ElementProviderFromPoint(center.x, center.y, element.put()), "W5.5 Tree reorder test 5: UIA element from point");
        UiaRect bounds{};
        if (element)
            Hr(element->get_BoundingRectangle(&bounds), "W5.5 Tree reorder test 5: UIA bounding rectangle");
        const bool uia = element && std::fabs(bounds.top - static_cast<double>(rect->top)) <= 0.5 &&
                         std::fabs(bounds.height - static_cast<double>(rect->bottom - rect->top)) <= 0.5;
        std::cout << "W5.5 Tree reorder test 5 (" << when << "): item 104 at index " << *index << ", top " << rect->top << "; hit " << (hit ? *hit : 999u)
                  << ", selected " << selection << ", focused " << focus << ", UIA rectangle top " << bounds.top << " height " << bounds.height
                  << "; drawn offset " << view.Offset(104u) << "\n";
        if (hit != index || ! selection || ! focus || ! uia)
            failures.push_back(std::format("{}: the state is not the rows' at rest", when));
    };
    static_cast<void>(view.Drag(6u, 12u, 0.1f)); // 104 before 110
    check("at the change");
    view.Frame();
    check("in the first frame");
    if (! view.Gliding() || view.Offset(104u) == 0.0f)
        failures.push_back("the dropped row does not glide");
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 5: " << failure << '\n';
    Check(failures.empty(),
          "W5.5 Tree reorder test 5: the hit test, selection, focus, row rectangles and UI Automation use the rows at rest from the change on");
}

// ---- 6. A second drop under a glide ---------------------------------------------------------------------------------------
// Its change starts every row from where it is drawn: in its first frame each row in view before and after is drawn at the place
// it was drawn in the drag's last frame.
inline void TestTreeReorderGlideSecondDropKeepsPlaces(GraphicsFixture& gpu)
{
    Model model;
    TreeView view(gpu, model);
    static_cast<void>(view.Drag(6u, 12u, 0.1f));
    view.Frame();
    view.Advance(16u);
    // The second drag: its frames go on gliding; the places drawn in its last frame are the record.
    const D2D1_POINT_2F press   = view.RowPoint(2u);
    const D2D1_POINT_2F release = view.RowPoint(9u, 0.9f);
    view.Pointer(DxUi::PointerAction::Move, press);
    view.Pointer(DxUi::PointerAction::Down, press);
    view.Advance(16u);
    view.Pointer(DxUi::PointerAction::Move, release);
    view.Advance(16u);
    const bool glidingAtDrop = view.Gliding();
    std::vector<std::pair<uint64_t, float>> drawn;
    for (const auto& [id, top] : view.RestTops())
        drawn.emplace_back(id, top + view.Offset(id));
    view.Pointer(DxUi::PointerAction::Up, release);
    view.Frame();
    size_t kept = 0u, jumped = 0u;
    for (const auto& [id, top] : view.RestTops())
        if (const std::optional<float> was = TopOf(drawn, id))
            (std::fabs(top + view.Offset(id) - *was) <= 0.01f ? kept : jumped) += 1u;
    const size_t frames = view.Settle();
    std::cout << "W5.5 Tree reorder test 6 (second drop): gliding at the drop " << glidingAtDrop << "; " << kept << " rows drawn where they were, " << jumped
              << " jumped; settled after " << frames << " frames\n";
    Check(glidingAtDrop && kept >= 10u && jumped == 0u && ! view.Gliding() && view.Held() == 0u,
          "W5.5 Tree reorder test 6: a second drop under a glide starts every row from where it is drawn");
}

// ---- 7. Frames ------------------------------------------------------------------------------------------------------------
// Two views in lockstep at 60 Hz, at 96 and 120 DPI: one paints its regions, the other whole frames from a fresh preparation.
// Every frame of the glide and two after it are equal; every glide frame of the region view repaints the rows' area alone (no
// whole frame, no more pixels than the Tree holds). The Tree is 220 DIP tall in a 400 x 480 view. The pointer moves over a row
// under the glide (a hover fill moving with its row).
inline void TestTreeReorderGlideRegionFramesEqualWholeFrames(GraphicsFixture& gpu)
{
    const auto whole = [](auto&& operation)
    {
        const bool regions = DxUi::Detail::PaintRegionsEnabled();
        DxUi::Detail::SetFreshPreparationForTest(true);
        DxUi::Detail::SetPaintRegionsEnabledForTest(false);
        operation();
        DxUi::Detail::SetPaintRegionsEnabledForTest(regions);
        DxUi::Detail::SetFreshPreparationForTest(false);
    };
    constexpr float kTallDip = 220.0f;
    std::vector<std::string> failures;
    for (const float dpi : {96.0f, 120.0f})
    {
        const UINT side = static_cast<UINT>(std::lround(400.0f * dpi / 96.0f));
        const UINT tall = static_cast<UINT>(std::lround(480.0f * dpi / 96.0f));
        Model regionModel;
        Model wholeModel;
        std::optional<TreeView> regions;
        std::optional<TreeView> full;
        regions.emplace(gpu, regionModel, side, tall, kTallDip, dpi);
        whole([&] { full.emplace(gpu, wholeModel, side, tall, kTallDip, dpi); });
        const auto drag = [](TreeView& view, DxUi::PointerAction action, size_t row, float along) { view.Pointer(action, view.RowPoint(row, along)); };
        // 101 after 103: rows 102 and 103 and the children of 102 shift up.
        for (const auto& [action, row, along] : {std::tuple{DxUi::PointerAction::Move, 1u, 0.5f}, std::tuple{DxUi::PointerAction::Down, 1u, 0.5f}})
        {
            drag(*regions, action, row, along);
            whole([&] { drag(*full, action, row, along); });
        }
        regions->Advance(16u);
        whole([&] { full->Advance(16u); });
        drag(*regions, DxUi::PointerAction::Move, 5u, 0.9f);
        whole([&] { drag(*full, DxUi::PointerAction::Move, 5u, 0.9f); });
        regions->Advance(16u);
        whole([&] { full->Advance(16u); });
        drag(*regions, DxUi::PointerAction::Up, 5u, 0.9f);
        whole([&] { drag(*full, DxUi::PointerAction::Up, 5u, 0.9f); });
        const double scale    = dpi / 96.0;
        const uint64_t treePx = static_cast<uint64_t>(std::ceil(400.0 * scale) * std::ceil(kTallDip * scale));
        size_t frames = 0u, glideFrames = 0u, differing = 0u, overRows = 0u, restFrames = 0u;
        Calls frameCalls{};
        for (size_t step = 0u; step < 80u; ++step)
        {
            const bool moving = regions->Gliding();
            if (step == 3u)
            {
                drag(*regions, DxUi::PointerAction::Move, 3u, 0.5f);
                whole([&] { drag(*full, DxUi::PointerAction::Move, 3u, 0.5f); });
            }
            // Read before the frame: the tick that lands the fill repaints the whole Tree too.
            const bool hoverFading = regions->tree->DebugGetFadingHoverRowCount() != 0u;
            regionModel.calls      = {};
            const DxUi::Detail::WorkCounterScope scope;
            if (step == 0u)
                regions->Frame();
            else
                regions->Advance(16u);
            const DxUi::Detail::WorkCounters delta = scope.Delta();
            if (step == 2u)
                frameCalls = regionModel.calls;
            whole([&]
            {
                if (step == 0u)
                    full->Frame();
                else
                    full->Advance(16u);
            });
            ++frames;
            glideFrames += moving ? 1u : 0u;
            if (regions->Pixels() != full->Pixels())
            {
                ++differing;
                failures.push_back(std::format("{} DPI frame {}: the region frame differs from the whole frame", dpi, step));
            }
            // A hover fill in flight under the glide repaints the whole Tree (its rows are drawn away from their places): its frames
            // are the hover's, not the glide's.
            if (step != 0u && step != 3u && moving && ! hoverFading && (delta.frame.paintRegionFull != 0u || delta.frame.pixelsPainted > treePx))
            {
                ++overRows;
                failures.push_back(std::format("{} DPI frame {}: painted {} pixels (whole {}), the Tree holds {}",
                                               dpi,
                                               step,
                                               delta.frame.pixelsPainted,
                                               delta.frame.paintRegionFull,
                                               treePx));
            }
            restFrames = moving || regions->TickRequested() ? 0u : restFrames + 1u;
            if (step > 3u && restFrames >= 2u)
                break;
        }
        std::cout << "W5.5 Tree reorder test 7 (" << dpi << " DPI): " << frames << " frames compared (" << glideFrames << " of the glide), " << differing
                  << " differ; " << overRows << " glide frames painted beyond the rows' area; one glide frame asked " << frameCalls.count << " counts, "
                  << frameCalls.items << " items, " << frameCalls.finds << " finds\n";
        if (glideFrames < 8u)
            failures.push_back(std::format("{} DPI: the rows did not glide", dpi));
        regions.reset();
        whole([&] { full.reset(); });
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 7: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 7: glide frames equal whole frames, a hover under the glide included, and repaint the rows' area alone");
}

// ---- 8. Allocations, bytes ------------------------------------------------------------------------------------------------
// Once warm (one drop made, then undone by a second), a third drop's glide frames (each tick and preparation, from the frame
// after the change to the settle) allocate nothing in Release; in Debug no glide frame allocates more than a hover frame at rest.
// The block's bytes while it glides and sizeof(Tree) are printed.
inline void TestTreeReorderGlideAllocatesNothing(GraphicsFixture& gpu)
{
    Model model;
    TreeView view(gpu, model, 400u, 480u, 220.0f);
    static_cast<void>(view.Drag(1u, 5u, 0.9f)); // 101 after 104
    view.Frame();
    view.Settle();
    static_cast<void>(view.Drag(5u, 0u, 0.9f)); // back: 101 after 100
    view.Frame();
    view.Settle();
    static_cast<void>(view.Drag(1u, 5u, 0.9f));
    view.Frame();
    const bool gliding  = view.Gliding();
    const size_t held   = view.Held();
    const bool counting = std::exchange(countAllocations, true);
    const size_t before = allocations;
    size_t frames = 0u, mostInFrame = 0u;
    for (; frames < 300u && view.TickRequested(); ++frames)
    {
        const size_t frameBefore = allocations;
        view.Advance(16u);
        mostInFrame = (std::max)(mostInFrame, allocations - frameBefore);
    }
    const size_t made = allocations - before;
    view.Pointer(DxUi::PointerAction::Move, view.RowPoint(3u));
    const size_t restBefore = allocations;
    view.Advance(16u);
    const size_t restMade = allocations - restBefore;
    countAllocations      = counting;
    std::cout << "W5.5 Tree reorder test 8: " << frames << " glide frames made " << made << " allocations (at most " << mostInFrame
              << " in one; a hover frame at rest " << restMade << "); the block holds " << held << " bytes while the rows glide, " << view.Held()
              << " at rest; sizeof(Tree) " << sizeof(DxUi::Tree) << " bytes\n";
#ifdef NDEBUG
    const bool allocatesNothing = made == 0u;
#else
    const bool allocatesNothing = mostInFrame <= restMade;
#endif
    Check(gliding && frames >= 8u && allocatesNothing && held != 0u && view.Held() == 0u,
          "W5.5 Tree reorder test 8: once warm, a glide's frames allocate nothing");
}

// ---- 9. Cost of one glide -------------------------------------------------------------------------------------------------
// A Tree of 26 rows in view (400 x 744), a drop that moves a row across ten: the model calls of the drop, of its change and first
// paint, then of the frames to rest. Printed (Release is the figure to report).
inline void TestTreeReorderGlideCost(GraphicsFixture& gpu)
{
    Model model(60u);
    TreeView view(gpu, model, 400u, 744u);
    model.calls                              = {};
    const std::optional<DxUi::TreeDrop> drop = view.Drag(12u, 22u, 0.9f); // 110 after 118: across ten rows
    const Calls drag                         = model.calls;
    model.calls                              = {};
    view.Frame();
    const Calls first   = model.calls;
    model.calls         = {};
    const size_t frames = view.Settle();
    const Calls rest    = model.calls;
    std::cout << "W5.5 Tree reorder test 9 (26 rows in view, a row across ten): drop " << (drop ? static_cast<int>(drop->place) : -1)
              << "; the drag and its drop " << drag.Total() << " model calls (" << model.dropCalls
              << " from the release to the delegate); the change's first paint " << first.count << " counts, " << first.items << " items, " << first.finds
              << " finds; then " << frames << " frames: " << rest.count << " counts, " << rest.items << " items, " << rest.finds << " finds ("
              << (frames ? rest.items / frames : 0u) << " items per frame)\n";
    Check(drop.has_value(), "W5.5 Tree reorder test 9: the drag makes a drop");
}

// ---- 10. UI Automation ----------------------------------------------------------------------------------------------------
// With a UI Automation client listening, a glide changes nothing it reads: after the drop's own paint (the data changed), no
// frame of the glide, and no landing forced in flight (the Tree disabled, the host resetting its interaction state) makes an
// undeclared invalidation or a whole publication. The step that makes the cause itself is counted apart: the cause's own
// change (the enabled state, the host's hover exit) is not the glide's.
inline void TestTreeReorderGlideDeclaresItsFrames(GraphicsFixture& gpu)
{
    uint64_t undeclared = 0u, wholeBuilds = 0u, publications = 0u, causeUndeclared = 0u, causeWhole = 0u;
    size_t frames = 0u;
    bool glided   = true;
    bool landed   = true;
    for (int round = 0; round < 3; ++round)
    {
        Model model;
        TreeView view(gpu, model);
        AccessibilityBuildCost::Client client(view.view, 0x5C2B57u + static_cast<uint64_t>(round), view.width, view.height);
        static_cast<void>(client.Publish());
        bool afterCause     = false;
        const auto measured = [&](bool cause, auto&& step)
        {
            const DxUi::Detail::WorkCounterScope work;
            step();
            static_cast<void>(client.Publish());
            const DxUi::Detail::WorkCounters delta = work.Delta();
            // The step after a cause publishes the cause's own undeclared change (the enabled state, the hover exit): its whole
            // build is the cause's, so it is counted apart too.
            const bool causes = cause || afterCause;
            (cause ? causeUndeclared : undeclared) += delta.accessibility.undeclaredInvalidations;
            (causes ? causeWhole : wholeBuilds) += delta.accessibility.snapshotBuilds;
            afterCause = cause;
            publications += delta.accessibility.incrementalPublications;
            if (delta.accessibility.undeclaredInvalidations != 0u || delta.accessibility.snapshotBuilds != 0u)
                std::cout << "W5.5 Tree reorder test 10: round " << round << (cause ? " cause step" : " step") << ": undeclared "
                          << delta.accessibility.undeclaredInvalidations << ", whole builds " << delta.accessibility.snapshotBuilds << "\n";
        };
        // 1. A glide to its landing. 2. The Tree disabled in flight. 3. The host resets its interaction state in flight.
        static_cast<void>(view.Drag(6u, 12u, 0.1f));
        view.Frame(); // the drop's own paint: the data changed
        static_cast<void>(client.Publish());
        glided = glided && view.Gliding();
        if (round == 0)
        {
            for (; frames < 300u && view.TickRequested(); ++frames)
                measured(false, [&] { view.Advance(16u); });
        }
        else
        {
            measured(false, [&] { view.Advance(16u); });
            measured(true,
                     [&]
            {
                if (round == 1)
                    view.tree->SetEnabled(false);
                else
                    view.view.Controls().ResetInteractionState();
            });
            landed = landed && ! view.Gliding();
            measured(false, [&] { view.Advance(16u); });
        }
    }
    std::cout << "W5.5 Tree reorder test 10: " << frames << " glide frames and two landings in flight: undeclared invalidations " << undeclared
              << ", whole publications built " << wholeBuilds << ", incremental publications " << publications
              << "; the causes' own steps and the publication after each: undeclared " << causeUndeclared << ", whole " << causeWhole << "; glided " << glided
              << ", landed " << landed << "\n";
    Check(glided && landed && frames >= 8u && undeclared == 0u && wholeBuilds == 0u,
          "W5.5 Tree reorder test 10: the glide's frames and landings make no undeclared invalidation and no whole publication");
}

// ---- 11. The application drops the Tree in a repaint request --------------------------------------------------------------
// The view has the application's requestPreparation, which takes the Tree out of its parent and destroys it (the header lets the
// application retire controls there). Each cause runs during a glide: the library reads nothing of the destroyed Tree after
// the request (the sanitizer build reports any such read); a Tree that survives the cause glides no more.
inline void TestTreeReorderGlideApplicationDropsTheTree(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    using Cause = std::function<void(TreeView&)>;
    const std::vector<std::pair<const char*, Cause>> causes{
        {"disabled", [](TreeView& view) { view.tree->SetEnabled(false); }},
        {"new model", [](TreeView& view) { view.tree->SetModel(&view.model); }},
        {"a change with no drop", [](TreeView& view) { view.tree->NotifyDataChanged(); }},
        {"collapse", [](TreeView& view) { static_cast<void>(view.tree->RequestExpandedState(*view.model.IndexOf(112u), false)); }},
        {"expand", [](TreeView& view) { static_cast<void>(view.tree->RequestExpandedState(*view.model.IndexOf(108u), true)); }},
        {"ResetInteractionState", [](TreeView& view) { view.view.Controls().ResetInteractionState(); }},
        {"hidden", [](TreeView& view) { view.tree->SetVisible(false); }},
        {"a glide frame",
         [](TreeView& view)
    {
        view.clockMs += 16u;
        static_cast<void>(view.view.AdvanceAnimation(view.clockMs));
    }},
    };
    for (const auto& [what, cause] : causes)
    {
        Model model;
        TreeView view(gpu, model, 400u, 480u, 0.0f, 96.0f, true);
        static_cast<void>(view.Drag(6u, 12u, 0.1f));
        view.Frame();
        view.Advance(16u);
        view.Advance(16u);
        const bool before = view.Gliding();
        std::cout << "W5.5 Tree reorder test 11 (" << what << "): gliding before " << before << std::endl;
        const size_t requestsBefore = view.requests;
        view.dropOnRequest          = true;
        cause(view);
        view.dropOnRequest  = false;
        const bool survived = view.tree != nullptr;
        const bool after    = survived && view.Gliding();
        view.Frame();
        std::cout << "W5.5 Tree reorder test 11 (" << what << "): " << (view.requests - requestsBefore) << " requests in the call, the Tree destroyed in it "
                  << view.dropped << ", gliding after " << after << "\n";
        if (! before || ! view.dropped || after)
            failures.push_back(std::format("{}: the glide is not in flight before, the application was not asked, or the glide goes on after", what));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 11: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 11: an application that destroys the Tree in a landing's repaint request leaves nothing read of it");
}

// ---- 12. The drop's mark ------------------------------------------------------------------------------------------------
// A delegate that publishes its move as two notifications in its call (the row taken out, then put back) glides as one that
// publishes once. A delegate that publishes after the drop's own paint (here: after the next frame, once the view has settled) is
// drawn at once: nothing glides, no frame is asked, nothing is held.
inline void TestTreeReorderGlideDropMark(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    {
        Model model;
        model.publishTwo = true;
        TreeView view(gpu, model);
        const auto before                        = view.RestTops();
        const std::optional<DxUi::TreeDrop> drop = view.Drag(6u, 12u, 0.1f); // 104 before 110
        const auto after                         = view.RestTops();
        view.Frame();
        size_t moved                     = 0u;
        std::vector<std::string> started = CheckStartedGlide(view, before, after, moved);
        const size_t gliding             = DxUi::TreeTransitionAccess::ReorderMovingRows(*view.tree);
        const size_t frames              = view.Settle();
        std::cout << "W5.5 Tree reorder test 12 (two notifications in the call): drop " << drop.has_value() << ", " << moved << " rows move, " << gliding
                  << " glide; " << started.size() << " rows not drawn where they were; settled after " << frames << " frames, block " << view.Held()
                  << " bytes\n";
        for (const std::string& failure : started)
            failures.push_back(std::format("two notifications: {}", failure));
        if (! drop || moved == 0u || gliding != moved || frames < 8u || view.Gliding() || view.Held() != 0u)
            failures.push_back("a drop published as two notifications in the call does not glide");
    }
    {
        Model model;
        model.publish = false;
        TreeView view(gpu, model);
        const std::optional<DxUi::TreeDrop> drop = view.Drag(6u, 12u, 0.1f);
        view.Frame(); // the drop's own paint: nothing published yet
        view.Settle();
        if (drop)
            model.Move(*drop);
        view.tree->NotifyDataChanged();
        view.Frame();
        const bool gliding = view.Gliding();
        const bool asked   = view.TickRequested();
        const size_t held  = view.Held();
        const bool equal   = view.Pixels() == view.WholePixels();
        std::cout << "W5.5 Tree reorder test 12 (published after the drop's paint): drop " << drop.has_value() << ", gliding " << gliding << ", tick asked "
                  << asked << ", block " << held << " bytes, pixels equal a whole paint " << equal << "\n";
        if (! drop || gliding || asked || held != 0u || ! equal)
            failures.push_back("a move published after the drop's own paint is not drawn at once");
    }
    for (const std::string& failure : failures)
        std::cerr << "  W5.5 Tree reorder test 12: " << failure << '\n';
    Check(failures.empty(), "W5.5 Tree reorder test 12: the drop glides for the change its delegate publishes in its call, in one or two notifications");
}

// ---- 13. A second drop under a glide on a Tree smaller than half its view -------------------------------------------------
// Test 6 on a Tree 220 DIP tall in a 400 x 480 view, whose glide frames alone are region paints (test 7). The second drag is
// held, the pointer still, until its press's selection look has settled (a look that moves repaints the whole Tree during a
// glide): the last frames before the drop are region paints. At the second drop's first frame each row in view is drawn where
// the frame before drew it. A second drag that no frame painted (press, move and release between two frames) has no record:
// its change is drawn at once, never from the places of the first drag.
inline void TestTreeReorderGlideSecondDropOnASmallTree(GraphicsFixture& gpu)
{
    constexpr float kTallDip = 220.0f;
    const uint64_t treePx    = static_cast<uint64_t>(400.0f * kTallDip);
    size_t kept = 0u, jumped = 0u, regionRun = 0u, frames = 0u;
    float most = 0.0f;
    bool held  = false;
    {
        Model model;
        TreeView view(gpu, model, 400u, 480u, kTallDip);
        static_cast<void>(view.Drag(1u, 5u, 0.9f)); // 101 after 103
        view.Frame();
        view.Advance(16u);
        const D2D1_POINT_2F press   = view.RowPoint(6u);
        const D2D1_POINT_2F release = view.RowPoint(2u, 0.1f);
        view.Pointer(DxUi::PointerAction::Move, press);
        view.Pointer(DxUi::PointerAction::Down, press);
        view.Advance(16u);
        view.Pointer(DxUi::PointerAction::Move, release);
        view.Advance(16u);
        // Until three frames in a row repaint the rows' area alone.
        for (; frames < 60u && regionRun < 3u && view.Gliding(); ++frames)
        {
            const DxUi::Detail::WorkCounterScope scope;
            view.Advance(16u);
            const DxUi::Detail::WorkCounters delta = scope.Delta();
            const bool region                      = delta.frame.paintRegionFull == 0u && delta.frame.pixelsPainted != 0u && delta.frame.pixelsPainted < treePx;
            regionRun                              = region ? regionRun + 1u : 0u;
        }
        const bool glidingAtDrop = view.Gliding();
        std::vector<std::pair<uint64_t, float>> drawn;
        size_t offset = 0u;
        for (const auto& [id, top] : view.RestTops())
        {
            drawn.emplace_back(id, top + view.Offset(id));
            offset += view.Offset(id) != 0.0f ? 1u : 0u;
        }
        view.Pointer(DxUi::PointerAction::Up, release);
        view.Frame();
        for (const auto& [id, top] : view.RestTops())
        {
            if (const std::optional<float> was = TopOf(drawn, id))
            {
                const float off = std::fabs(top + view.Offset(id) - *was);
                most            = (std::max)(most, off);
                (off <= 0.01f ? kept : jumped) += 1u;
            }
        }
        const bool started  = view.Gliding();
        const size_t settle = view.Settle();
        held                = glidingAtDrop && started && regionRun == 3u && ! view.Gliding() && view.Held() == 0u;
        std::cout << "W5.5 Tree reorder test 13 (second drop, a Tree smaller than half its view): the last " << regionRun << " of " << frames
                  << " still drag frames are region paints; gliding at the drop " << glidingAtDrop << " (" << offset << " rows off their places); " << kept
                  << " rows drawn where they were, " << jumped << " jumped (at most " << most << " DIP); the second glide started " << started
                  << ", settled after " << settle << " frames\n";
    }
    bool atOnce = false;
    {
        Model model;
        TreeView view(gpu, model, 400u, 480u, kTallDip);
        static_cast<void>(view.Drag(1u, 5u, 0.9f));
        view.Frame();
        for (size_t step = 0u; step < 10u; ++step)
            view.Advance(16u);
        const bool gliding          = view.Gliding();
        const size_t drops          = model.drops;
        const D2D1_POINT_2F press   = view.RowPoint(6u);
        const D2D1_POINT_2F release = view.RowPoint(2u, 0.1f);
        view.Pointer(DxUi::PointerAction::Move, press);
        view.Pointer(DxUi::PointerAction::Down, press);
        view.Pointer(DxUi::PointerAction::Move, release);
        view.Pointer(DxUi::PointerAction::Up, release);
        view.Frame();
        size_t off = 0u;
        for (const auto& [id, top] : view.RestTops())
            off += view.Offset(id) != 0.0f ? 1u : 0u;
        atOnce = gliding && model.drops == drops + 1u && off == 0u && ! view.Gliding();
        std::cout << "W5.5 Tree reorder test 13 (a second drag no frame painted): gliding before " << gliding << ", drops " << (model.drops - drops) << ", "
                  << off << " rows drawn off their places after it\n";
    }
    Check(held && kept >= 5u && jumped == 0u,
          "W5.5 Tree reorder test 13: a second drop on a Tree smaller than half its view starts every row from where the frame before drew it");
    Check(atOnce, "W5.5 Tree reorder test 13: a second drop whose drag painted no frame is drawn at once");
}

// ---- 14. The application drops the Tree in the landing of a hover fill or a selection look ----------------------------------
// As test 11, with no glide: a hover fill in flight that the host's reset lands, and selection looks in flight on rows out of view
// (the view is idle, so the landing's request for the tick that frees the motion block is the first the application hears of).
// The library reads nothing of the destroyed Tree after the request (the sanitizer build reports any such read).
inline void CheckLookLandingDropsTheTree(GraphicsFixture& gpu, const char* what, bool hover, void (*cause)(TreeView&))
{
    Model model;
    TreeView view(gpu, model, 400u, 480u, hover ? 0.0f : 200.0f, 96.0f, true);
    size_t moving = 0u;
    if (hover)
    {
        view.Pointer(DxUi::PointerAction::Move, view.RowPoint(3u));
        view.Frame();
        view.Advance(16u);
        moving = view.tree->DebugGetFadingHoverRowCount();
    }
    else
    {
        view.tree->SetMultiSelectEnabled(true);
        view.tree->SetSelectedItemId(model.rows[0].id);
        view.Frame();
        view.Advance(16u);
        view.tree->DebugSetVerticalScrollOffset(200.0);
        view.view.MarkDirty();
        view.Frame();
        view.Advance(16u);
        moving = view.tree->DebugGetFadingSelectionRowCount();
    }
    std::cout << "Tree landing drop (" << what << "): looks in flight before " << moving << std::endl;
    view.dropOnRequest = true;
    cause(view);
    view.dropOnRequest = false;
    view.Frame();
    std::cout << "Tree landing drop (" << what << "): the Tree destroyed in the call " << view.dropped << std::endl;
    Check(moving != 0u && view.dropped, "an application that destroys the Tree in the landing of a look leaves nothing read of it");
}
inline void TestTreeHoverLandingApplicationDropsTheTree(GraphicsFixture& gpu)
{
    CheckLookLandingDropsTheTree(gpu, "hover, ResetInteractionState", true, [](TreeView& view) { view.view.Controls().ResetInteractionState(); });
}
inline void TestTreeLookLandingDropsTheTreeAtADataChange(GraphicsFixture& gpu)
{
    CheckLookLandingDropsTheTree(gpu, "a data change", false, [](TreeView& view) { view.tree->NotifyDataChanged(); });
}
inline void TestTreeLookLandingDropsTheTreeAtANewModel(GraphicsFixture& gpu)
{
    CheckLookLandingDropsTheTree(gpu, "a new model", false, [](TreeView& view) { view.tree->SetModel(nullptr); });
}
inline void TestTreeLookLandingDropsTheTreeAtASelectionMode(GraphicsFixture& gpu)
{
    CheckLookLandingDropsTheTree(gpu, "the selection mode", false, [](TreeView& view) { view.tree->SetMultiSelectEnabled(false); });
}
// More rows in view change at once than looks can move: every look lands.
inline void TestTreeLookLandingDropsTheTreeAtASelection(GraphicsFixture& gpu)
{
    CheckLookLandingDropsTheTree(gpu,
                                 "a selection of every item",
                                 false,
                                 [](TreeView& view)
    {
        std::vector<uint64_t> ids;
        for (const Row& row : view.model.rows)
            ids.push_back(row.id);
        // The last item given is one in view, so the Tree does not scroll (a scroll's request would come before the landing's).
        const size_t last = view.tree->GetFirstVisibleItemIndex() + 2u;
        std::swap(ids.at(last), ids.back());
        view.tree->SetSelectedItemIds(ids);
    });
}
// ---- 15. A hover fill or selection look scrolled out of view lands at its settle, unseen, and its block goes ---------------
// The live bytes a call leaves behind on this thread.
template <typename Action> [[nodiscard]] ptrdiff_t KeptBytes(const Action& action)
{
    liveBytes      = 0;
    countLiveBytes = true;
    action();
    countLiveBytes = false;
    return liveBytes;
}
inline void CheckFadeOutOfViewLandsAndFreesItsBlock(GraphicsFixture& gpu, const char* what, bool hover)
{
    const bool previousRegions = DxUi::Detail::PaintRegionsEnabled();
    DxUi::Detail::SetPaintRegionsEnabledForTest(true);
    const auto restoreRegions = wil::scope_exit([previousRegions]() noexcept { DxUi::Detail::SetPaintRegionsEnabledForTest(previousRegions); });
    Model model;
    TreeView view(gpu, model);
    const auto fading = [&] { return hover ? view.tree->DebugGetFadingHoverRowCount() : view.tree->DebugGetFadingSelectionRowCount(); };
    const auto start  = [&]
    {
        if (hover)
            view.Pointer(DxUi::PointerAction::Move, view.RowPoint(3u));
        else
            view.tree->SetSelectedItemId(model.rows[3].id);
    };
    const auto rest = [&]
    {
        view.tree->DebugSetVerticalScrollOffset(0.0);
        view.view.MarkDirty();
        view.Frame();
        if (hover)
            view.Pointer(DxUi::PointerAction::Leave, D2D1::Point2F(0.0f, 0.0f));
        else
            view.tree->SetSelectedItemId(std::nullopt);
        view.Frame();
        static_cast<void>(view.Settle());
    };
    const auto scrollTo = [&](double offset)
    {
        view.tree->DebugSetVerticalScrollOffset(offset);
        view.view.MarkDirty();
        view.Frame();
    };
    struct Round
    {
        ptrdiff_t block    = 0;
        ptrdiff_t unseen   = 0;
        uint64_t ticks     = 0u;
        uint64_t painted   = 0u;
        uint64_t landedMs  = 0u; // after the scroll; 0: not within two seconds
        size_t fading      = 0u;
        size_t fadingAfter = 0u;
        bool scheduled     = false;
    };
    const auto run = [&]
    {
        Round round;
        round.block = KeptBytes(start);
        view.Frame();
        view.Advance(16u);
        scrollTo(600.0);
        round.fading = fading();
        const DxUi::Detail::WorkCounterScope work;
        const uint64_t startMs = view.clockMs;
        for (int frame = 0; frame < 125; ++frame)
        {
            view.clockMs += 16u;
            if (view.TickRequested())
                round.unseen += KeptBytes([&] { static_cast<void>(view.view.AdvanceAnimation(view.clockMs)); });
            if (round.landedMs == 0u && fading() == 0u)
                round.landedMs = view.clockMs - startMs;
            view.Frame();
        }
        const auto counted = work.Delta().frame;
        round.ticks        = counted.tickCalls;
        round.painted      = counted.pixelsPainted;
        round.fadingAfter  = fading();
        round.scheduled    = view.TickRequested();
        rest();
        return round;
    };
    static_cast<void>(run()); // warm
    const Round round = run();
    std::cout << std::format("Tree fade out of view ({}): the change keeps {} live byte(s); {} fading; in the two seconds after the scroll {} tick(s), "
                             "{} pixel(s) painted, {} live byte(s) kept by the ticks, landed after {} ms (0: not), {} fading, scheduled {}\n",
                             what,
                             round.block,
                             round.fading,
                             round.ticks,
                             round.painted,
                             round.unseen,
                             round.landedMs,
                             round.fadingAfter,
                             round.scheduled)
              << std::flush;
    Check(round.fading != 0u, "the Tree's fade is in flight while its row is out of view");
    Check(round.fadingAfter == 0u && round.landedMs != 0u && round.landedMs <= 500u && ! round.scheduled,
          "a Tree's fade out of view lands at its settle, unseen");
    Check(round.ticks <= 2u && round.painted == 0u, "it asks one tick (after the frame asked before the scroll) and paints nothing");
    Check(round.unseen <= -500 && round.unseen >= -round.block, "the tick that lands it frees the Tree's motion block");

    // Shown again before its settle, the fade goes on: frames are asked, and it lands with its row drawn.
    start();
    view.Frame();
    view.Advance(16u);
    scrollTo(600.0);
    view.Advance(16u);
    scrollTo(0.0);
    Check(fading() != 0u && view.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous,
          "a Tree's fade scrolled back into view before its settle asks its frames again");
    static_cast<void>(view.Settle());
    Check(fading() == 0u && ! view.TickRequested(), "and lands");
}
inline void TestTreeHoverFadeOutOfViewLandsAndFreesItsBlock(GraphicsFixture& gpu)
{
    CheckFadeOutOfViewLandsAndFreesItsBlock(gpu, "hover fill", true);
}
inline void TestTreeSelectionFadeOutOfViewLandsAndFreesItsBlock(GraphicsFixture& gpu)
{
    CheckFadeOutOfViewLandsAndFreesItsBlock(gpu, "selection look", false);
}

// ---- 16. A turning chevron scrolled out of view lands at its settle, unseen, and its block goes -----------------------------
// The cases: the chevron alone (the delegate applies the edit later, so no rows move), and beside the rows' expansion slide
// for an expand and for a collapse. Whether the block is still held after two seconds is read from the next motion: a hover
// fill allocates the block anew only when the Tree holds none.
struct ChevronCase
{
    const char* what;
    uint64_t item;
    bool expand;
    bool apply;
};
inline bool CheckChevronOutOfViewLands(GraphicsFixture& gpu, const ChevronCase& scenario)
{
    const bool previousRegions = DxUi::Detail::PaintRegionsEnabled();
    DxUi::Detail::SetPaintRegionsEnabledForTest(true);
    const auto restoreRegions = wil::scope_exit([previousRegions]() noexcept { DxUi::Detail::SetPaintRegionsEnabledForTest(previousRegions); });
    Model model;
    model.applyToggle = scenario.apply;
    TreeView view(gpu, model);
    const auto toggle   = [&](bool expand) { static_cast<void>(view.tree->RequestExpandedState(*model.IndexOf(scenario.item), expand)); };
    const auto scrollTo = [&](double offset)
    {
        view.tree->DebugSetVerticalScrollOffset(offset);
        view.view.MarkDirty();
        view.Frame();
    };
    const auto rest = [&]
    {
        scrollTo(0.0);
        static_cast<void>(view.Settle());
        toggle(! scenario.expand);
        view.Frame();
        static_cast<void>(view.Settle());
    };
    struct Round
    {
        ptrdiff_t unseen = 0;
        ptrdiff_t probe  = 0;
        uint64_t ticks   = 0u;
        uint64_t painted = 0u;
        uint64_t lastMs  = 0u; // the last tick that freed memory, after the scroll
        bool scheduled   = false;
    };
    const auto run = [&]
    {
        Round round;
        toggle(scenario.expand);
        view.Frame();
        view.Advance(16u);
        scrollTo(600.0);
        {
            const DxUi::Detail::WorkCounterScope work;
            const uint64_t startMs = view.clockMs;
            for (int frame = 0; frame < 125; ++frame)
            {
                view.clockMs += 16u;
                if (view.TickRequested())
                {
                    const ptrdiff_t kept = KeptBytes([&] { static_cast<void>(view.view.AdvanceAnimation(view.clockMs)); });
                    round.unseen += kept;
                    if (kept < 0)
                        round.lastMs = view.clockMs - startMs;
                }
                view.Frame();
            }
            const auto counted = work.Delta().frame;
            round.ticks        = counted.tickCalls;
            round.painted      = counted.pixelsPainted;
        }
        round.scheduled = view.TickRequested();
        round.probe     = KeptBytes([&] { view.Pointer(DxUi::PointerAction::Move, view.RowPoint(view.tree->GetFirstVisibleItemIndex() + 3u)); });
        view.Pointer(DxUi::PointerAction::Leave, D2D1::Point2F(0.0f, 0.0f));
        view.Frame();
        static_cast<void>(view.Settle());
        rest();
        return round;
    };
    static_cast<void>(run()); // warm
    const Round round = run();
    std::cout << std::format("Tree chevron out of view ({}): in the two seconds after the scroll {} tick(s), {} pixel(s) painted, {} live byte(s) "
                             "kept by the ticks, last freed after {} ms (0: never), scheduled {}; the next motion then keeps {} live byte(s)\n",
                             scenario.what,
                             round.ticks,
                             round.painted,
                             round.unseen,
                             round.lastMs,
                             round.scheduled,
                             round.probe)
              << std::flush;
    bool landed = round.probe >= 500 && ! round.scheduled;
    if (! scenario.apply)
        landed = landed && round.ticks <= 2u && round.painted == 0u && round.unseen <= -500 && round.lastMs != 0u && round.lastMs <= 700u;

    // Shown again before its settle, the chevron goes on turning: frames are asked, and it lands.
    toggle(scenario.expand);
    view.Frame();
    view.Advance(16u);
    scrollTo(600.0);
    view.Advance(16u);
    scrollTo(0.0);
    Check(view.view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous,
          "a turning chevron scrolled back into view before its settle asks its frames again");
    static_cast<void>(view.Settle());
    Check(! view.TickRequested(), "and lands");
    return landed;
}
inline void TestTreeChevronOutOfViewLandsAndFreesItsBlock(GraphicsFixture& gpu)
{
    const ChevronCase cases[]{
        {"chevron alone", 108u, true, false}, {"expand with sliding rows", 108u, true, true}, {"collapse with sliding rows", 112u, false, true}};
    bool landed = true;
    for (const ChevronCase& scenario : cases)
        landed = CheckChevronOutOfViewLands(gpu, scenario) && landed;
    Check(landed, "a Tree's turning chevron out of view lands at its settle, unseen, and its block goes");
}
// ---- 17. The glide in High Contrast -------------------------------------------------------------------------------------------
// A movement mixes no color, so High Contrast keeps it: the drop's rows start where they were drawn, are on whole device pixels at
// every frame, and the view at the end is that of a Tree that the same drop put in its final order at once. At 100 and 150%.
inline void TestTreeReorderGlideInHighContrast(GraphicsFixture& gpu)
{
    using ControlMotionCatalog::CatalogTheme;
    using ControlMotionCatalog::MakeCatalogTheme;
    for (const float dpi : {96.0f, 144.0f})
    {
        const auto check  = [dpi](bool ok, const char* text) { Check(ok, std::format("Tree reorder glide in High Contrast ({} DPI): {}", dpi, text).c_str()); };
        const float scale = dpi / 96.0f;
        const UINT side   = static_cast<UINT>(std::lround(400.0f * scale));
        const UINT tall   = static_cast<UINT>(std::lround(480.0f * scale));
        Model model;
        Model stillModel;
        TreeView view(gpu, model, side, tall, 0.0f, dpi);
        TreeView still(gpu, stillModel, side, tall, 0.0f, dpi);
        view.view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::HighContrast, false));
        still.view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::HighContrast, true));
        for (TreeView* const each : {&view, &still})
        {
            each->Frame();
            static_cast<void>(each->Settle());
        }
        const auto before = view.RestTops();
        check(view.Drag(6u, 12u, 0.1f).has_value() && still.Drag(6u, 12u, 0.1f).has_value(), "the drag drops 104 before 110");
        const auto after = view.RestTops();
        view.Frame();
        still.Frame();
        size_t moved                          = 0u;
        const std::vector<std::string> starts = CheckStartedGlide(view, before, after, moved, scale);
        for (const std::string& failure : starts)
            std::cerr << "  Tree reorder glide in High Contrast: " << failure << '\n';
        check(moved != 0u && starts.empty() && view.Gliding() && view.TickRequested(), "it starts from where the rows were drawn");
        check(! still.Gliding(), "the other Tree has its final order at once");
        size_t frames = 0u, between = 0u, offPixel = 0u;
        for (; frames < 300u && view.Gliding(); ++frames)
        {
            view.Advance(16u);
            bool away = false;
            for (const auto& [id, top] : after)
            {
                const float pixels = view.Offset(id) * scale;
                offPixel += std::fabs(pixels - std::round(pixels)) > 0.01f ? 1u : 0u;
                const std::optional<float> old = TopOf(before, id);
                away                           = away || (old && std::fabs(view.Offset(id)) >= 1.0f && std::fabs(view.Offset(id) - (*old - top)) >= 1.0f);
            }
            between += away ? 1u : 0u;
        }
        static_cast<void>(view.Settle());
        static_cast<void>(still.Settle());
        const bool equal = view.Pixels() == still.Pixels();
        std::cout << "Tree reorder glide in High Contrast (" << dpi << " DPI): " << moved << " rows, " << frames << " frames, " << between << " between, "
                  << offPixel << " rows off the device pixels, end as at once " << equal << '\n';
        check(between >= 3u, "it is seen on its way");
        check(offPixel == 0u, "every frame is on whole device pixels");
        check(frames < 300u && ! view.TickRequested() && view.Held() == 0u, "it lands and holds nothing");
        check(equal, "its end is the Tree given the final order at once");
    }
}

// ---- 18. A drop while a chevron turns, and while a row is loading -----------------------------------------------------------------
// On a Tree smaller than half its view, whose glide frames are region paints: every frame from the drop to the landing equals a
// whole paint (the frame verifier reports nothing), and the view at the end is that of a Tree the same drop did not glide.

// A model that has not got one of its rows yet: the Tree draws that row's placeholder, whose bars pulse until the row arrives.
class LoadingModel final : public Model, public DxUi::ITreeRowAvailability
{
public:
    std::optional<uint64_t> loading;

    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t firstVisibleIndex, size_t maxCount) const noexcept override
    {
        const auto stateOf = [this](size_t index) { return rows[index].id == loading ? DxUi::ModelRowState::Pending : DxUi::ModelRowState::Ready; };
        const DxUi::ModelRowState state = stateOf(firstVisibleIndex);
        size_t count                    = 1u;
        while (count < maxCount && firstVisibleIndex + count < rows.size() && stateOf(firstVisibleIndex + count) == state)
            ++count;
        return DxUi::ModelRowRun{state, count};
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
    }
};

// Drops 101 after 103 in `view` and paints until `done` says so (at most 100 frames).
template <class Done> inline void DropAndPaint(TreeView& view, Done&& done)
{
    const std::optional<size_t> source = view.model.IndexOf(101u);
    const std::optional<size_t> target = view.model.IndexOf(103u);
    Check(source && target && view.Drag(*source, *target, 0.9f).has_value(), "the drag drops 101 after 103");
    view.Frame();
    for (size_t frame = 0u; frame < 100u && ! done(); ++frame)
        view.Advance(16u);
}

// The frames `work` paints under the frame verifier: how many it compared, and how many reports it made.
template <class Work> [[nodiscard]] inline std::pair<uint64_t, size_t> Verified(Work&& work)
{
    uint64_t before = 0u, after = 0u, mismatches = 0u;
    DxUi::Detail::GetPaintRegionVerificationTotalsForTest(before, mismatches);
    const FrameVerifier::Collecting collecting;
    work();
    DxUi::Detail::GetPaintRegionVerificationTotalsForTest(after, mismatches);
    const size_t reports = FrameVerifier::Collecting::Reports().size() + FrameVerifier::Collecting::Transients().size();
    for (const std::string& report : FrameVerifier::Collecting::Reports())
        std::cerr << "  frame verifier: " << report << '\n';
    return {after - before, reports};
}

inline void TestTreeReorderGlideWhileAChevronTurns(GraphicsFixture& gpu)
{
    Model model;
    Model stillModel;
    // The delegate applies the collapse later, so the chevron alone turns (rows that slide for a collapse would land the drop).
    model.applyToggle      = false;
    stillModel.applyToggle = false;
    TreeView view(gpu, model, 400u, 480u, 220.0f);
    TreeView still(gpu, stillModel, 400u, 480u, 220.0f);
    still.SetReducedMotion(true);
    still.Frame();
    static_cast<void>(still.Settle());
    size_t together  = 0u;
    const auto turns = [&view]
    {
        const float progress = view.tree->DebugGetExpanderProgress(102u, true, view.view.Controls().GetAnimationTickMs());
        return progress > 0.01f && progress < 0.99f;
    };
    const auto collapse = [](TreeView& each)
    {
        static_cast<void>(each.tree->RequestExpandedState(*each.model.IndexOf(102u), false));
        each.Frame();
    };
    const auto [verified, reports] = Verified([&]
    {
        collapse(view);
        DropAndPaint(view,
                     [&]
        {
            together += view.Gliding() && turns() ? 1u : 0u;
            return ! view.TickRequested();
        });
    });
    collapse(still);
    DropAndPaint(still, [&still] { return ! still.TickRequested(); });
    const bool equal = view.Pixels() == still.Pixels();
    std::cout << "Tree reorder glide with a turning chevron: " << together << " frames with both, " << verified << " region frames verified, " << reports
              << " reports, end as never glided " << equal << '\n';
    Check(together >= 3u, "Tree reorder glide with a turning chevron: the rows glide while the chevron turns");
    Check(verified >= 8u && reports == 0u, "Tree reorder glide with a turning chevron: every region frame equals a whole paint");
    Check(! view.Gliding() && ! view.TickRequested() && equal, "Tree reorder glide with a turning chevron: its end is the Tree that never glided");
}

inline void TestTreeReorderGlideWhileARowLoads(GraphicsFixture& gpu)
{
    LoadingModel model;
    LoadingModel stillModel;
    model.loading      = 103u;
    stillModel.loading = 103u;
    TreeView view(gpu, model, 400u, 480u, 220.0f);
    TreeView still(gpu, stillModel, 400u, 480u, 220.0f);
    still.SetReducedMotion(true);
    still.Frame();
    static_cast<void>(still.Settle());
    // The placeholder's bars pulse: they ask frames and change with the clock.
    const std::vector<uint8_t> bars = view.Pixels();
    for (size_t frame = 0u; frame < 20u; ++frame)
        view.Advance(16u);
    Check(view.TickRequested() && view.Pixels() != bars, "Tree reorder glide with a loading row: its bars pulse before the drop");
    size_t gliding                 = 0u;
    const auto [verified, reports] = Verified([&]
    {
        DropAndPaint(view,
                     [&]
        {
            gliding += view.Gliding() ? 1u : 0u;
            return ! view.Gliding();
        });
        for (size_t frame = 0u; frame < 10u; ++frame)
            view.Advance(16u);
    });
    Check(view.TickRequested(), "Tree reorder glide with a loading row: its bars go on after the landing");
    DropAndPaint(still, [&still] { return ! still.TickRequested(); });
    // The row arrives in both: nothing pulses any more, and the two can be compared.
    for (const auto& [each, source] : {std::pair{&view, &model}, std::pair{&still, &stillModel}})
    {
        source->loading.reset();
        static_cast<void>(each->tree->NotifyRowStatesChanged(0u, source->rows.size(), each->tree->GetRowRequestGeneration()));
        each->Frame();
        static_cast<void>(each->Settle());
    }
    const bool equal = view.Pixels() == still.Pixels();
    std::cout << "Tree reorder glide with a loading row: " << gliding << " glide frames, " << verified << " region frames verified, " << reports
              << " reports, end as never glided " << equal << '\n';
    Check(gliding >= 8u, "Tree reorder glide with a loading row: the rows glide");
    Check(verified >= 8u && reports == 0u, "Tree reorder glide with a loading row: every region frame equals a whole paint");
    Check(! view.TickRequested() && equal, "Tree reorder glide with a loading row: its end is the Tree that never glided");
}

// ---- 19. A drop keeps the view where it is when the first row in view is one of the dragged rows ---------------------------
// The scroll anchor of a data change is the first row the last paint drew (W10.1). A drop moves the dragged rows: an anchor
// among them would take the view to the place they are dropped at. The offset stays instead: the rows after the dragged rows
// close the gap, as at a drop of another row in view, and the dropped row is in view at the drop line. An anchor the drag does
// not carry is kept, with what it is for: rows taken from above the view leave the rows in view where they were (the last two
// cases; in the last the anchor is a selected row, and the pressed row has left the selection, so the delegate moves it alone).
inline void TestTreeReorderDropKeepsTheView(GraphicsFixture& gpu)
{
    std::vector<std::string> failures;
    struct Case
    {
        const char* name;
        double offset;                  // the scroll offset the press is made under
        size_t source;                  // the pressed row
        std::optional<double> scrolled; // the offset the view is given during the drag
        size_t first;                   // the first row in view at the release
        size_t target;                  // dropped After this row
        uint64_t still;                 // a row in view the drop must leave where it is drawn
        std::vector<uint64_t> selected; // multiple selection: the selected rows (the delegate moves them all)
        std::vector<uint64_t> during;   // multiple selection: the selection the application sets during the drag
        double expected;                // the scroll offset after the drop
    };
    // Rows 0 to 16 are 100, 101, 102 (2001, 2002), 103 to 111, 112 (2201, 2202); row 17 on is item 96 + row. A row is 28 DIP.
    const Case cases[]{
        {"the first row in view", 252.0, 9u, std::nullopt, 9u, 19u, 116u, {}, {}, 252.0},
        {"the first row in view, with its children", 392.0, 14u, std::nullopt, 14u, 22u, 119u, {}, {}, 392.0},
        {"a child of the dragged row, the view scrolled during the drag", 392.0, 14u, 420.0, 15u, 22u, 119u, {}, {}, 420.0},
        {"another selected row, carried by the drag", 252.0, 12u, std::nullopt, 9u, 19u, 116u, {107u, 110u}, {}, 252.0},
        {"a row the drag does not carry, the dragged row scrolled out above", 252.0, 9u, 560.0, 20u, 30u, 116u, {}, {}, 532.0},
        {"a selected row the drag does not carry, the pressed row out of the selection", 252.0, 9u, 560.0, 20u, 30u, 116u, {}, {116u, 118u}, 532.0},
    };
    for (const Case& test : cases)
    {
        Model model;
        TreeView view(gpu, model);
        if (! test.selected.empty() || ! test.during.empty())
        {
            view.tree->SetMultiSelectEnabled(true);
            view.tree->SetSelectedItemIds(test.selected);
            for (const uint64_t id : test.selected)
                if (id != model.rows[test.source].id)
                    model.carried.push_back(id);
        }
        const auto show = [&](double offset)
        {
            view.tree->DebugSetVerticalScrollOffset(offset);
            view.view.MarkDirty();
            view.Frame();
        };
        show(test.offset);
        view.Settle();
        const uint64_t sourceId   = model.rows[test.source].id;
        const D2D1_POINT_2F press = view.RowPoint(test.source);
        view.Pointer(DxUi::PointerAction::Move, press);
        view.Pointer(DxUi::PointerAction::Down, press);
        view.Advance(16u);
        if (! test.during.empty())
            view.tree->SetSelectedItemIds(test.during);
        if (test.scrolled)
            show(*test.scrolled);
        const D2D1_POINT_2F release = view.RowPoint(test.target, 0.9f);
        view.Pointer(DxUi::PointerAction::Move, release);
        view.Advance(16u);
        const size_t first      = view.tree->DebugGetFirstVisibleIndex();
        const auto before       = view.RestTops();
        const size_t dropsSoFar = model.drops;
        view.Pointer(DxUi::PointerAction::Up, release);
        const double offset = view.tree->DebugGetVerticalScrollOffsetDip();
        const auto after    = view.RestTops();
        view.Frame();
        // The first frame after the drop draws every row where it was drawn (checked where the view was not scrolled during the
        // drag: a row that scroll brought out of view was not drawn, and appears at its place).
        size_t moved                           = 0u;
        const std::vector<std::string> started = CheckStartedGlide(view, before, after, moved);
        const size_t gliding                   = DxUi::TreeTransitionAccess::ReorderMovingRows(*view.tree);
        const size_t frames                    = view.Settle();
        const bool equal                       = view.Pixels() == view.WholePixels();
        const std::optional<float> stillWas    = TopOf(before, test.still);
        const std::optional<float> stillIs     = TopOf(after, test.still);
        const std::optional<float> dropped     = TopOf(after, sourceId);
        std::cout << std::format("W10.1 Tree drop keeps the view ({}): first row in view {}, {} drop(s), offset {} after the drop (expected {}); row {} "
                                 "drawn at {} then {}; the dropped row at {}; {} row(s) move, {} glide; settled after {} frames, pixels equal a whole "
                                 "paint {}\n",
                                 test.name,
                                 first,
                                 model.drops - dropsSoFar,
                                 offset,
                                 test.expected,
                                 test.still,
                                 stillWas.value_or(-1.0f),
                                 stillIs.value_or(-1.0f),
                                 dropped.value_or(-1.0f),
                                 moved,
                                 gliding,
                                 frames,
                                 equal);
        if (first != test.first || model.drops != dropsSoFar + 1u || model.last.place != DxUi::TreeDropPlace::After)
        {
            failures.push_back(std::format("{}: the drag did not end in an After drop with row {} first in view", test.name, test.first));
            continue;
        }
        if (offset != test.expected)
            failures.push_back(std::format("{}: the scroll offset is {} after the drop, expected {}", test.name, offset, test.expected));
        if (! stillWas || ! stillIs || *stillWas != *stillIs)
            failures.push_back(std::format("{}: row {} is not drawn where it was", test.name, test.still));
        if (! dropped)
            failures.push_back(std::format("{}: the dropped row is not in view", test.name));
        if (! test.scrolled)
        {
            for (const std::string& failure : started)
                failures.push_back(std::format("{}: {}", test.name, failure));
            if (moved == 0u || gliding != moved)
                failures.push_back(std::format("{}: the first frame does not start the glide of the {} rows that moved", test.name, moved));
        }
        if (! equal || view.Gliding() || view.TickRequested())
            failures.push_back(std::format("{}: the drop does not come to rest on a whole paint", test.name));
    }
    for (const std::string& failure : failures)
        std::cerr << "  W10.1 Tree drop keeps the view: " << failure << '\n';
    Check(failures.empty(), "W10.1: a drop keeps the view where it is when the first row in view is one of the dragged rows");
}

inline const std::pair<std::wstring_view, void (*)(GraphicsFixture&)> kTests[]{
    {L"TestTreeReorderGlideDrops", &TestTreeReorderGlideDrops},
    {L"TestTreeReorderGlideChildrenTravel", &TestTreeReorderGlideChildrenTravel},
    {L"TestTreeReorderGlideOnlyForADrop", &TestTreeReorderGlideOnlyForADrop},
    {L"TestTreeReorderGlideLandings", &TestTreeReorderGlideLandings},
    {L"TestTreeReorderGlideStateAtOnce", &TestTreeReorderGlideStateAtOnce},
    {L"TestTreeReorderGlideSecondDropKeepsPlaces", &TestTreeReorderGlideSecondDropKeepsPlaces},
    {L"TestTreeReorderGlideRegionFramesEqualWholeFrames", &TestTreeReorderGlideRegionFramesEqualWholeFrames},
    {L"TestTreeReorderGlideAllocatesNothing", &TestTreeReorderGlideAllocatesNothing},
    {L"TestTreeReorderGlideCost", &TestTreeReorderGlideCost},
    {L"TestTreeReorderGlideDeclaresItsFrames", &TestTreeReorderGlideDeclaresItsFrames},
    {L"TestTreeReorderGlideApplicationDropsTheTree", &TestTreeReorderGlideApplicationDropsTheTree},
    {L"TestTreeReorderGlideDropMark", &TestTreeReorderGlideDropMark},
    {L"TestTreeReorderGlideSecondDropOnASmallTree", &TestTreeReorderGlideSecondDropOnASmallTree},
    {L"TestTreeHoverLandingApplicationDropsTheTree", &TestTreeHoverLandingApplicationDropsTheTree},
    {L"TestTreeLookLandingDropsTheTreeAtADataChange", &TestTreeLookLandingDropsTheTreeAtADataChange},
    {L"TestTreeLookLandingDropsTheTreeAtANewModel", &TestTreeLookLandingDropsTheTreeAtANewModel},
    {L"TestTreeLookLandingDropsTheTreeAtASelectionMode", &TestTreeLookLandingDropsTheTreeAtASelectionMode},
    {L"TestTreeLookLandingDropsTheTreeAtASelection", &TestTreeLookLandingDropsTheTreeAtASelection},
    {L"TestTreeHoverFadeOutOfViewLandsAndFreesItsBlock", &TestTreeHoverFadeOutOfViewLandsAndFreesItsBlock},
    {L"TestTreeSelectionFadeOutOfViewLandsAndFreesItsBlock", &TestTreeSelectionFadeOutOfViewLandsAndFreesItsBlock},
    {L"TestTreeChevronOutOfViewLandsAndFreesItsBlock", &TestTreeChevronOutOfViewLandsAndFreesItsBlock},
    {L"TestTreeReorderGlideInHighContrast", &TestTreeReorderGlideInHighContrast},
    {L"TestTreeReorderGlideWhileAChevronTurns", &TestTreeReorderGlideWhileAChevronTurns},
    {L"TestTreeReorderGlideWhileARowLoads", &TestTreeReorderGlideWhileARowLoads},
    {L"TestTreeReorderDropKeepsTheView", &TestTreeReorderDropKeepsTheView},
};

inline void RunAll(GraphicsFixture& gpu)
{
    for (const auto& [name, test] : kTests)
        test(gpu);
}

// --test-tree-reorder-glide <name|all>: returns 1 for an unknown name.
inline int Run(GraphicsFixture& gpu, std::wstring_view name)
{
    bool ran = false;
    for (const auto& [testName, test] : kTests)
    {
        if (name == L"all" || name == testName)
        {
            test(gpu);
            ran = true;
        }
    }
    if (! ran)
        std::wcerr << L"unknown Tree reorder glide test: " << name << L"\n";
    return ran ? 0 : 1;
}
} // namespace TreeReorderGlideTests
