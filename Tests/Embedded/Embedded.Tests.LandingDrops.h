#pragma once
// The application destroys a Grid or a ComboBox inside the request its landing makes (W5.4; Specs/UI/UI_ControlsAndLayout.md).
// Included once from Embedded.Tests.Embedded.cpp after the Grid rows glide and the ComboBox popup layout tests; uses their
// GridView, Model, GridDropper, GroupToggles and FadingListScene.
//
// An embedded host calls the application's requestPreparation at once from a direct call. A landing that leaves every motion at
// rest asks the tick that frees the motion block: on an idle view (what fades is scrolled out of view, so the application sleeps
// until its settle) that request is the first one the application hears of, and it may destroy the control there. The library
// reads nothing of the control after it, which the sanitizer build proves. Each case runs in the Embedded suite, and alone with
// --test-landing-drops <case|all|grid|gesture|combo> (a sanitizer report ends the process, so a case is read alone).
// The "gesture" cases are the same for the request made when a Grid's pointer gesture ends without its left release (W5.9).
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace LandingDropTests
{
enum class GridScene : uint8_t
{
    HoverInView,
    HoverOutOfView,
    SelectionInView,
    SelectionOutOfView,
};

struct GridCase
{
    std::string name;
    std::function<void(GridRowGlideTests::GridView&)> cause;
    bool hover     = true;
    bool selection = true;
    bool grouped   = false;
    bool reduced   = false; // the cause under reduced motion, turned on while the look still moves
    bool outOfView = true;
};

inline void GridPointer(GridRowGlideTests::GridView& view, DxUi::PointerAction action, float y)
{
    DxUi::PointerEvent event{};
    event.xPixels = 200.0f;
    event.yPixels = y;
    event.action  = action;
    static_cast<void>(view.view.DispatchPointer(event));
}

inline const std::vector<GridCase>& GridCases()
{
    using View = GridRowGlideTests::GridView;
    static const std::vector<GridCase> cases{
        {.name = "data-change", .cause = [](View& view) { view.grid->NotifyDataChanged(); }},
        {.name = "new-model", .cause = [](View& view) { view.grid->SetModel(nullptr); }},
        {.name = "disabled", .cause = [](View& view) { view.grid->SetEnabled(false); }},
        {.name = "hidden", .cause = [](View& view) { view.grid->SetVisible(false); }},
        {.name = "host-reset", .cause = [](View& view) { view.view.Controls().ResetInteractionState(); }},
        {.name = "group-layout",
         .cause =
             [](View& view)
    {
        const DxUi::GridGroupLayoutEntry collapse[]{{7u, true}};
        view.grid->ApplyGroupLayout(collapse);
    },
         .grouped = true},
        {.name = "group-key", .cause = [](View& view) { static_cast<void>(view.grid->OnKeyDown(view.view.Controls(), VK_LEFT, 0u)); }, .grouped = true},
        {.name      = "group-press",
         .cause     = [](View& view) { static_cast<void>(view.grid->OnMouseDown(view.view.Controls(), D2D1::Point2F(200.0f, 44.0f), false, 0u)); },
         .grouped   = true,
         .outOfView = false},
        {.name = "leave", .cause = [](View& view) { static_cast<void>(view.grid->OnMouseLeave(view.view.Controls())); }, .selection = false, .reduced = true},
        {.name = "selection-mode", .cause = [](View& view) { view.grid->SetSelectionMode(DxUi::GridSelectionMode::Single); }, .hover = false},
        {.name = "select-all", .cause = [](View& view) { static_cast<void>(view.grid->OnSelectAll(view.view.Controls())); }, .hover = false},
        {.name = "select-ids",
         .cause =
             [](View& view)
    {
        // Every row, the last one given being in view, so the Grid does not scroll (whose request would come first).
        std::vector<uint64_t> ids = view.model.ids;
        std::swap(ids.at(view.model.ids.size() - 28u), ids.back());
        view.grid->SetSelectedRowIds(ids);
    },
         .hover = false},
        {.name = "select-row", .cause = [](View& view) { static_cast<void>(view.grid->RequestSelectRow(12u, 0u)); }, .hover = false, .reduced = true},
        {.name = "add-row", .cause = [](View& view) { static_cast<void>(view.grid->RequestAddRowSelection(12u)); }, .hover = false, .reduced = true},
        {.name = "remove-row", .cause = [](View& view) { static_cast<void>(view.grid->RequestRemoveRowSelection(1u)); }, .hover = false, .reduced = true},
    };
    return cases;
}

inline void RunGridCase(GraphicsFixture& gpu, const GridCase& test, GridScene scene, const std::string& name)
{
    using namespace GridRowGlideTests;
    std::cout << name << ": " << std::flush;
    const bool hover     = scene == GridScene::HoverInView || scene == GridScene::HoverOutOfView;
    const bool outOfView = scene == GridScene::HoverOutOfView || scene == GridScene::SelectionOutOfView;
    Model model(40u);
    model.groups = test.grouped ? 1u : 0u;
    GroupToggles toggles;
    toggles.model = &model;
    GridDropper dropper;
    DxUi::EmbeddedCallbacks callbacks{};
    callbacks.requestPreparation = &GridDropper::Request;
    callbacks.context            = &dropper;
    GridView view(gpu, model, false, 640u, 480u, true, callbacks);
    dropper.root = view.root;
    dropper.grid = &view.grid;
    if (test.grouped)
        view.grid->SetDelegate(&toggles);
    view.grid->SetSelectionMode(DxUi::GridSelectionMode::Extended);
    if (hover)
    {
        view.Frame();
        view.Settle();
        GridPointer(view, DxUi::PointerAction::Move, 32.0f + 28.0f * 2.5f);
    }
    else
    {
        const uint64_t selected[]{model.ids[0], model.ids[1]};
        view.grid->SetSelectedRowIds(selected);
    }
    view.Frame();
    view.Advance(16u);
    if (outOfView)
    {
        view.grid->DebugSetVerticalScrollOffset(280.0);
        view.view.MarkDirty();
        view.Frame();
        view.Advance(16u);
    }
    if (test.reduced)
        view.SetReducedMotion(true);
    view.Frame();
    static_cast<void>(view.TickRequested()); // the application sleeps on what the view asks now
    const size_t moving = hover ? view.grid->DebugGetFadingHoverRowCount() : view.grid->DebugGetFadingSelectionRowCount();
    dropper.armed       = true;
    test.cause(view);
    const bool inCause = dropper.dropped;
    dropper.armed      = false;
    static_cast<void>(view.root->CompactChildren());
    view.Frame();
    std::cout << "moving " << moving << ", destroyed in the call " << inCause << std::endl;
    Check(moving != 0u && inCause, "an application that destroys the Grid in the request of a landing leaves nothing read of it");
}

enum class ComboScene : uint8_t
{
    AtRest,     // the list open, nothing moving
    OpenMoves,  // the field's open look moving
    FadeInView, // a row highlight fading in view
    FadeOutOfView,
    Count,
};
constexpr std::string_view kComboScenes[]{"rest", "opening", "fade-in-view", "fade-out-of-view"};

struct ComboCase
{
    std::string name;
    std::function<void(ComboBoxPopupLayoutTests::FadingListScene&)> cause;
    bool editable = false;
    bool reduced  = false;
    bool hovered  = false; // only the scenes in which the pointer is on another row than the keyboard's
};

inline const std::vector<ComboCase>& ComboCases()
{
    using Scene = ComboBoxPopupLayoutTests::FadingListScene;
    static const std::vector<ComboCase> cases{
        {"escape", [](Scene& scene) { static_cast<void>(scene.combo->OnKeyDown(scene.view.Controls(), VK_ESCAPE, 0u)); }},
        {"f4", [](Scene& scene) { static_cast<void>(scene.combo->OnKeyDown(scene.view.Controls(), VK_F4, 0u)); }},
        {"down-key", [](Scene& scene) { static_cast<void>(scene.combo->OnKeyDown(scene.view.Controls(), VK_DOWN, 0u)); }, false, true},
        {"press-box", [](Scene& scene) { static_cast<void>(scene.combo->OnMouseDown(scene.view.Controls(), D2D1::Point2F(60.0f, 24.0f), false, 0u)); }},
        {"press-item",
         [](Scene& scene)
    {
        const D2D1_RECT_F popup = scene.combo->DebugGetPopupBounds();
        static_cast<void>(scene.combo->OnMouseDown(scene.view.Controls(), D2D1::Point2F(popup.left + 40.0f, popup.top + 60.0f), false, 0u));
    }},
        {"press-outside", [](Scene& scene) { static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 600.0f, 460.0f})); }},
        {"focus-away", [](Scene& scene) { scene.view.Controls().SetFocusControl(nullptr, false); }},
        {"disabled", [](Scene& scene) { scene.combo->SetEnabled(false); }},
        {"hidden", [](Scene& scene) { scene.combo->SetVisible(false); }},
        {"host-reset", [](Scene& scene) { scene.view.Controls().ResetInteractionState(); }},
        {"bounds", [](Scene& scene) { scene.combo->SetBounds(D2D1::RectF(8.0f, 8.0f, 228.0f, 40.0f)); }, true},
        {"items", [](Scene& scene) { scene.combo->SetItems({DxUi::ComboBox::Item{L"a", L"A"}, DxUi::ComboBox::Item{L"b", L"B"}}); }},
        {"max-visible", [](Scene& scene) { scene.combo->SetMaxVisibleItems(5u); }},
        {"row-height", [](Scene& scene) { scene.combo->SetMinimumPopupItemHeight(48.0f); }},
        {"text", [](Scene& scene) { scene.combo->SetText(L"Item 1"); }, true},
        {"char", [](Scene& scene) { static_cast<void>(scene.combo->OnChar(scene.view.Controls(), L'1', 0u)); }, true},
        {"leave", [](Scene& scene) { static_cast<void>(scene.combo->OnMouseLeave(scene.view.Controls())); }, false, true, true},
    };
    return cases;
}

inline void RunComboCase(GraphicsFixture& gpu, const ComboCase& test, ComboScene kind, const std::string& name)
{
    std::cout << name << ": " << std::flush;
    ComboBoxPopupLayoutTests::FadingListScene scene(gpu);
    // An editable box in focus keeps its caret clock scheduled, so rest is a time, longer than any of the looks here.
    const auto rest = [&scene]
    {
        for (int frame = 0; frame < 60; ++frame)
        {
            scene.Paint();
            scene.Tick();
        }
        scene.Paint();
    };
    if (test.editable)
    {
        scene.combo->SetEditable(true);
        scene.combo->SetText(L"Item");
        scene.Paint();
        if (! scene.combo->IsPopupOpen())
            scene.Key(VK_F4);
        rest();
    }
    if (kind == ComboScene::OpenMoves)
    {
        scene.Key(VK_F4);
        rest();
        scene.Key(VK_F4);
    }
    else if (kind != ComboScene::AtRest)
    {
        scene.PointAt(1u);
        scene.PointAt(2u);
    }
    scene.Paint();
    scene.Tick();
    scene.Paint();
    if (kind == ComboScene::FadeOutOfView)
    {
        for (int notch = 0; notch < 4; ++notch)
            scene.Wheel(-120.0f);
        scene.Paint();
        scene.Tick();
        scene.Paint();
    }
    if (test.reduced)
    {
        DxUi::ThemePalette theme = DxUi::MakeDefaultThemePalette(false);
        theme.reducedMotion      = true;
        scene.view.Controls().SetTheme(theme);
        scene.Paint();
    }
    static_cast<void>(scene.view.GetAnimationRequest()); // the application sleeps on what the view asks now
    const size_t fading = scene.combo->DebugGetFadingPopupHighlightCount();
    const bool open     = scene.combo->IsPopupOpen();
    scene.dropOnRequest = true;
    test.cause(scene);
    const bool inCause  = scene.dropped;
    scene.dropOnRequest = false;
    scene.Paint();
    std::cout << "open " << open << ", highlights fading " << fading << ", destroyed in the call " << inCause << std::endl;
    Check(open && (kind < ComboScene::FadeInView || fading != 0u) && inCause,
          "an application that destroys the ComboBox in the request of a landing leaves nothing read of it");
}

// ---- The end of a Grid's pointer gesture (W5.9) ------------------------------------------------------------------------------
// A gesture of an idle view ends without its left release, and the application destroys the Grid in the request that makes.
struct GestureEnd
{
    GridRowGlideTests::GridDropper dropper;
    size_t requests = 0u; // while the dropper is armed, or after it dropped the Grid
    bool counting   = false;
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<GestureEnd*>(context);
        if (self.counting)
            ++self.requests;
        GridRowGlideTests::GridDropper::Request(&self.dropper);
    }
};

struct GestureCase
{
    std::string name;
    std::function<bool(GridRowGlideTests::GridView&)> begin; // whether the gesture is active
    bool pan      = false;                                   // a touch contact: only the lost capture ends it
    bool reduced  = false;                                   // reduced motion turned on before the end
    bool requests = true;                                    // its end asks the application for something
};

struct GestureRoute
{
    std::string_view name;
    void (*prepare)(GridRowGlideTests::GridView&); // before the watched call
    void (*end)(GridRowGlideTests::GridView&);
};
inline constexpr D2D1_POINT_2F kGestureEndPoint{200.0f, 200.0f};
inline constexpr GestureRoute kGestureRoutes[]{
    {"capture-lost", [](GridRowGlideTests::GridView&) {}, [](GridRowGlideTests::GridView& view) { view.grid->OnCaptureLost(view.view.Controls()); }},
    {"right-release",
     [](GridRowGlideTests::GridView&) {},
     [](GridRowGlideTests::GridView& view) { static_cast<void>(view.grid->OnMouseUp(view.view.Controls(), kGestureEndPoint, true, 0u)); }},
    {"move-without-capture",
     [](GridRowGlideTests::GridView& view) { view.view.Controls().ReleaseMouseCapture(); },
     [](GridRowGlideTests::GridView& view) { static_cast<void>(view.grid->OnMouseMove(view.view.Controls(), kGestureEndPoint, 0u)); }},
};

inline void GesturePointer(GridRowGlideTests::GridView& view, DxUi::PointerAction action, D2D1_POINT_2F at, bool touch = false)
{
    DxUi::PointerEvent event{};
    event.xPixels   = at.x;
    event.yPixels   = at.y;
    event.action    = action;
    event.modifiers = MK_LBUTTON;
    if (touch)
        event.pointer = DxUi::PointerDetails{.device = DxUi::PointerDevice::Touch, .id = 1u};
    static_cast<void>(view.view.DispatchPointer(event));
}

// A point in the thumb at the right (`vertical`) or bottom edge of the 640 x 480 Grid, found by its own hit test.
[[nodiscard]] inline D2D1_POINT_2F FindGridThumb(const DxUi::Grid& grid, bool vertical)
{
    for (float along = 40.0f; along < 460.0f; along += 2.0f)
    {
        const D2D1_POINT_2F point = vertical ? D2D1::Point2F(634.0f, along) : D2D1::Point2F(along, 474.0f);
        DxUi::Grid::GridDebugHitInfo hit{};
        if (grid.DebugHitTestPoint(DxUi::PointDip{point.x, point.y}, hit) && hit.onScrollbarThumb)
            return vertical ? D2D1::Point2F(point.x, along + 4.0f) : D2D1::Point2F(along + 4.0f, point.y);
    }
    Check(false, "gesture end: the Grid shows no scroll thumb");
    return {};
}

inline const std::vector<GestureCase>& GestureCases()
{
    using View               = GridRowGlideTests::GridView;
    using Action             = DxUi::PointerAction;
    static const auto header = [](View& view, float from, float to)
    {
        GesturePointer(view, Action::Down, D2D1::Point2F(from, 14.0f));
        if (to != from)
            GesturePointer(view, Action::Move, D2D1::Point2F(to, 14.0f));
        return view.grid->DebugGetPointerState();
    };
    static const auto thumb = [](View& view, bool vertical)
    {
        const D2D1_POINT_2F at = FindGridThumb(*view.grid, vertical);
        GesturePointer(view, Action::Down, at);
        GesturePointer(view, Action::Move, vertical ? D2D1::Point2F(at.x, at.y + 80.0f) : D2D1::Point2F(at.x + 80.0f, at.y));
        const D2D1_POINT_2F after = FindGridThumb(*view.grid, vertical); // the thumb followed the pointer: the drag is active
        return vertical ? after.y > at.y : after.x > at.x;
    };
    static const auto pan = [](View& view, float from, float to)
    {
        GesturePointer(view, Action::Down, D2D1::Point2F(200.0f, from), true);
        GesturePointer(view, Action::Move, D2D1::Point2F(200.0f, (from + to) * 0.5f), true);
        GesturePointer(view, Action::Move, D2D1::Point2F(200.0f, to), true);
        const double offset = view.grid->DebugGetVerticalScrollOffsetDip();
        return to > from ? offset < 0.0 : offset > 0.0;
    };
    static const std::vector<GestureCase> cases{
        {.name = "column-resize", .begin = [](View& view) { return header(view, 298.0f, 338.0f).resizeActive; }},
        {.name = "header-press", .begin = [](View& view) { return header(view, 150.0f, 150.0f).pressedHeaderActive; }},
        {.name = "header-reorder", .begin = [](View& view) { return header(view, 150.0f, 500.0f).reorderActive; }},
        {.name = "vertical-thumb", .begin = [](View& view) { return thumb(view, true); }},
        {.name = "horizontal-thumb", .begin = [](View& view) { return thumb(view, false); }},
        {.name = "vertical-thumb-reduced", .begin = [](View& view) { return thumb(view, true); }, .reduced = true},
        {.name = "pan-in-range", .begin = [](View& view) { return pan(view, 300.0f, 200.0f); }, .pan = true, .requests = false},
        {.name = "pan-past-the-end", .begin = [](View& view) { return pan(view, 200.0f, 320.0f); }, .pan = true},
        {.name = "pan-past-the-end-reduced", .begin = [](View& view) { return pan(view, 200.0f, 320.0f); }, .pan = true, .reduced = true},
    };
    return cases;
}

inline void RunGestureCase(GraphicsFixture& gpu, const GestureCase& test, const GestureRoute& route, const std::string& name)
{
    using namespace GridRowGlideTests;
    std::cout << name << ": " << std::flush;
    Model model(40u);
    model.columnWidth = 300.0f; // wider than the view: both scroll bars
    GestureEnd watch;
    DxUi::EmbeddedCallbacks callbacks{};
    callbacks.requestPreparation = &GestureEnd::Request;
    callbacks.context            = &watch;
    GridView view(gpu, model, false, 640u, 480u, true, callbacks);
    watch.dropper.root = view.root;
    watch.dropper.grid = &view.grid;
    const bool active  = test.begin(view);
    if (test.reduced)
        view.SetReducedMotion(true);
    route.prepare(view);
    view.Frame();
    view.Settle();
    const bool idle     = ! view.TickRequested(); // the application sleeps: the next request calls it at once
    watch.counting      = true;
    watch.dropper.armed = true;
    route.end(view);
    const bool inCall     = watch.dropper.dropped;
    const size_t requests = watch.requests;
    watch.counting        = false;
    watch.dropper.armed   = false;
    static_cast<void>(view.root->CompactChildren());
    view.Frame();
    std::cout << "active " << active << ", idle " << idle << ", requests " << requests << ", destroyed in the call " << inCall << std::endl;
    Check(active && idle, "gesture end: the gesture is active on an idle view");
    Check(inCall == test.requests && (requests != 0u) == test.requests,
          "an application that destroys the Grid in the request of a gesture's end leaves nothing read of it");
}

// `name`: a case ("grid/hover-out/data-change"), "grid", "gesture", "combo", "all", or "list" (the names alone). Returns 1 for none.
inline int Run(GraphicsFixture& gpu, std::string_view name)
{
    constexpr std::string_view kGridScenes[]{"hover-in", "hover-out", "selection-in", "selection-out"};
    bool ran        = false;
    const auto each = [&](const std::string& id, std::string_view family, const auto& run)
    {
        if (name == "list")
            std::cout << id << '\n';
        else if (name != "all" && name != family && name != id)
            return;
        else
            run(id);
        ran = true;
    };
    for (const GridCase& test : GridCases())
        for (size_t scene = 0u; scene < std::size(kGridScenes); ++scene)
        {
            const bool hover = scene < 2u;
            if ((hover ? ! test.hover : ! test.selection) || (scene % 2u == 1u && ! test.outOfView))
                continue;
            each(std::string("grid/") + std::string(kGridScenes[scene]) + "/" + test.name, "grid", [&](const std::string& id) {
                RunGridCase(gpu, test, static_cast<GridScene>(scene), id);
            });
        }
    for (const GestureCase& test : GestureCases())
        for (const GestureRoute& route : kGestureRoutes)
            if (! test.pan || route.name == "capture-lost")
                each("gesture/" + test.name + "/" + std::string(route.name), "gesture", [&](const std::string& id) { RunGestureCase(gpu, test, route, id); });
    for (const ComboCase& test : ComboCases())
        for (size_t scene = 0u; scene < std::size(kComboScenes); ++scene)
            if (! test.hovered || static_cast<ComboScene>(scene) >= ComboScene::FadeInView)
                each(std::string("combo/") + std::string(kComboScenes[scene]) + "/" + test.name, "combo", [&](const std::string& id) {
                    RunComboCase(gpu, test, static_cast<ComboScene>(scene), id);
                });
    return ran ? 0 : 1;
}
} // namespace LandingDropTests
