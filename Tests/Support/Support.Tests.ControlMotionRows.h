#pragma once
// W5.4 (performance and motion plan, "Motion in every control"): the control motion catalog's rows and the checks that do
// not depend on the host, shared by the embedded catalog (Embedded.Tests.ControlMotionCatalog.h, which adds the pictures, the
// transition brushes and the other embedded checks) and the window-host catalog (Controls.Tests.AnimatedAssignment.cpp).
// Embedded and native run the same rows: each binary gives a Scene a CatalogPort over its host.
// - the state change makes exactly one MotionValue start on the control per field it moves, under the row's token;
// - G14: at every frame of FX11's 30, 60, 144 and 240 Hz the field is where its token puts it at that instant, so the motion
//   does not depend on the frame rate;
// - its frames allocate nothing once the row is warm (where the host's binary counts C++ allocations);
// - once it lands, the control is ticked no more and releases its motion block;
// - under reduced motion the change makes no start and one landing per field, and asks for no tick;
// - under the Reduce form (RunRowUnderReduce) a fade starts on its token and lands at its settle time, a movement lands at once
//   and a loop rests, by the class of the row's token.
#include "Controls/DxUi.ControlMotion.h"
#include "Embedded.Tests.PerformanceFixtureCatalog.h" // FX11's rates and step clock (the fixtures as the catalog includes them)
#include "Support/Motion.h"
#include "Support/WorkCounters.h"

#include <DxUi/DxUi.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>

namespace ControlMotionCatalog
{
using DxUi::Detail::MotionToken;

// The theme a row runs in (W5.4 review M3 and M6).
enum class CatalogTheme : uint8_t
{
    Light,
    Dark,
    HighContrast,
};

[[nodiscard]] inline DxUi::ThemePalette MakeCatalogTheme(CatalogTheme theme, bool reducedMotion, DxUi::MotionMode form = DxUi::MotionMode::Remove)
{
    DxUi::ThemePalette palette = DxUi::MakeDefaultThemePalette(theme == CatalogTheme::Dark);
    palette.highContrast       = theme == CatalogTheme::HighContrast;
    palette.reducedMotion      = reducedMotion;
    palette.reducedMotionForm  = form;
    return palette;
}

// What a row does to its host: its control tree, input, and one frame at a clock time. Each binary implements it over its
// host (an EmbeddedHost view, a WindowHost on a non-activating test window).
class CatalogPort
{
public:
    CatalogPort()                              = default;
    CatalogPort(const CatalogPort&)            = delete;
    CatalogPort& operator=(const CatalogPort&) = delete;
    CatalogPort(CatalogPort&&)                 = delete;
    CatalogPort& operator=(CatalogPort&&)      = delete;
    virtual ~CatalogPort()                     = default;

    [[nodiscard]] virtual DxUi::ControlHost& Controls() noexcept  = 0;
    virtual void DispatchPointer(const DxUi::PointerEvent& event) = 0;
    virtual void DispatchKey(UINT virtualKey, bool down)          = 0;
    // One frame at `clockMs`: the animation tick at that time, then the paint. The port reports a failure, named by `what`.
    virtual void Frame(uint64_t clockMs, const char* what) = 0;
    // C++ allocations counted between BeginCounting and EndCounting, where the binary counts them.
    [[nodiscard]] virtual bool CountsAllocations() const noexcept
    {
        return false;
    }
    virtual void BeginCounting() noexcept
    {
    }
    [[nodiscard]] virtual size_t EndCounting() noexcept
    {
        return 0u;
    }
    // Whether the release of a press ends the hover too: a window gives up its mouse capture then, and its WM_CAPTURECHANGED
    // ends the hover until the next move. An embedded view has no capture of its own to lose.
    [[nodiscard]] virtual bool ReleaseEndsHover() const noexcept
    {
        return false;
    }
};

struct Scene final
{
    Scene()                        = default;
    Scene(const Scene&)            = delete;
    Scene& operator=(const Scene&) = delete;
    Scene(Scene&&)                 = delete;
    Scene& operator=(Scene&&)      = delete;
    ~Scene()                       = default;

    std::unique_ptr<CatalogPort> port;
    DxUi::Control* control = nullptr;
    D2D1_POINT_2F centre{};
    uint64_t clockMs   = PerformanceFixtures::kClockOriginMs;
    CatalogTheme theme = CatalogTheme::Light;
};

struct Row final
{
    const char* name;
    MotionToken token;
    DxUi::Control* (*make)(DxUi::Panel& parent);
    void (*prepare)(Scene& scene); // the state before the change (settled before the row runs)
    void (*apply)(Scene& scene, bool on);
    // The starts the change makes: one per field whose target it changes (W5.4: a field's target is the final visual quantity
    // it draws, so a change that moves two quantities, a Checkbox's fill and mark, starts two fields). 0: the change lands at
    // once by rule (one landing, no tick), as focus does in High Contrast.
    size_t starts      = 1u;
    CatalogTheme theme = CatalogTheme::Light;
    // Pixels the pictures frozen at 0 and 1 may differ from the pictures before and after the change by (FrozenPicturesFollow);
    // 0 for every row whose in-flight drawing is its drawing at rest. A row that sets it says why.
    size_t frozenEndSlack = 0u;
    // The row's control constructs standard containers on every paint, so a Debug or sanitizer build (checked-iterator proxy per
    // container) counts allocations a Release build does not: the Grid's cell loan and row style. Its allocation clause is
    // required only where the library adds no proxies (the convention of Embedded.Tests.PerformanceGridDataPaths.h).
    bool paintConstructsStandardContainers = false;
    // The change starts a loop (curve.loop), which never lands: the row runs RunRow's loop check (its phase is the clock's at
    // every rate, it stops and is ticked no more once nothing shows it) and has no frozen pictures. A stepped loop (its picture
    // changes at `loopSteps` instants per loop) is ticked once per step, never on the frames between.
    bool loops         = false;
    uint32_t loopSteps = 0u;
    // The change opens a popup, which shows at once and makes its retained surface at its first paint after each opening (W2.4,
    // released when it closes): the first frame after the change is the popup's, not the motion's, and is left out of the
    // allocation clause; every later frame of the motion still allocates nothing.
    bool firstFrameShowsPopup = false;
    // Where in the catalog's picture (its pixels, kWidth by kHeight from the top left) the pictures frozen at 0 and 1 may differ
    // from the pictures before and after the change, beyond frozenEndSlack's count: the popup a change opens or closes, which
    // shows and goes at once. Empty (the default): nowhere. A row that sets it says why.
    D2D1_RECT_U frozenEndArea{};
    // Which of the change's starts (in the order they are recorded, 0 the first) is the row's field, under the row's token, that
    // G14, the landing and the release follow: 0 for every row whose field starts first. A change that moves two fields of
    // which the row's starts second (the TabControl's page area, after its chrome) says so.
    size_t followedStart = 0u;
    // The change fades colors that High Contrast does not have (the Slider's thumb): under the Reduce form it lands there.
    bool landsInHighContrast = false;
    // One of the change's starts is a TabControl page's, which under the Reduce form is a cross-fade on curve.fade.
    bool pageCrossFades = false;
    // One of the change's starts is a checked look's (the first), which under the Reduce form fades its colors on spring.micro.
    bool checkedColorsFade = false;
    // The landings of a change that lands at once by rule (starts 0): one per field it moves, or one for the whole change.
    size_t landings = 1u;
    // The starts undoing such a change makes: releasing a press checks a Toggle, a Checkbox or a RadioButton, whose travel moves
    // in High Contrast too (one start per field that travels).
    size_t releaseStarts = 0u;
    // Undoing such a change is a release that changes the control's hover as well where the host ends it
    // (CatalogPort::ReleaseEndsHover): one more landing there.
    bool releaseChangesHover = false;
    // The change's travel carries colors: in High Contrast they are at their end from its first frame.
    bool travelCarriesColors = false;
};
// A row whose change also changes a checked look's colors.
[[nodiscard]] constexpr Row WithCheckedFade(Row row) noexcept
{
    row.checkedColorsFade   = true;
    row.travelCarriesColors = true;
    return row;
}
// A row whose release checks the control, starting `starts` travels.
[[nodiscard]] constexpr Row WithReleaseCheck(Row row, size_t starts) noexcept
{
    row.releaseStarts = starts;
    return row;
}
// A row whose travel carries colors.
[[nodiscard]] constexpr Row WithTravelColors(Row row) noexcept
{
    row.travelCarriesColors = true;
    return row;
}
// A row whose change fades no color in High Contrast.
[[nodiscard]] constexpr Row LandsInHighContrast(Row row) noexcept
{
    row.landsInHighContrast = true;
    return row;
}
// A row whose change also changes a TabControl's page.
[[nodiscard]] constexpr Row WithPageCrossFade(Row row) noexcept
{
    row.pageCrossFades = true;
    return row;
}

// The `index`th start (not a landing) recorded for `control`, 0 the first; null when there are fewer.
[[nodiscard]] inline const DxUi::Detail::MotionProbe::Start* NthStartFor(const DxUi::Detail::MotionProbe& probe,
                                                                         const DxUi::Control& control,
                                                                         size_t index) noexcept
{
    for (size_t record = 0u; record < (std::min)(probe.count, DxUi::Detail::MotionProbe::kCapacity); ++record)
        if (probe.starts[record].control == &control && ! probe.starts[record].landed && index-- == 0u)
            return &probe.starts[record];
    return nullptr;
}

template <typename T> [[nodiscard]] T& As(Scene& scene) noexcept
{
    return static_cast<T&>(*scene.control);
}

inline void Pointer(Scene& scene, DxUi::PointerAction action)
{
    static_cast<void>(scene.port->DispatchPointer({action, scene.centre.x, scene.centre.y}));
}

inline void None(Scene&)
{
}

inline void Hover(Scene& scene, bool on)
{
    Pointer(scene, on ? DxUi::PointerAction::Move : DxUi::PointerAction::Leave);
}

inline void Focus(Scene& scene, bool on)
{
    scene.port->Controls().SetFocusControl(on ? scene.control : nullptr, false);
}

// A press from a focused, hovered control: the press alone changes.
inline void FocusAndHover(Scene& scene)
{
    Focus(scene, true);
    Hover(scene, true);
}

// The view's input modality set to the keyboard (a key on the focused control, if any, that changes nothing), so focus shows
// its chrome (W5.4 review M3: the focus rows paint the ring and tint they test).
inline void KeyboardModality(Scene& scene)
{
    static_cast<void>(scene.port->DispatchKey(VK_SHIFT, true));
    static_cast<void>(scene.port->DispatchKey(VK_SHIFT, false));
}

inline void Press(Scene& scene, bool on)
{
    Pointer(scene, on ? DxUi::PointerAction::Down : DxUi::PointerAction::Up);
}

template <typename T> DxUi::Control* Make(DxUi::Panel& parent)
{
    return parent.AddChild<T>(L"Motion");
}

template <DxUi::ButtonVariant Variant> DxUi::Control* MakeButton(DxUi::Panel& parent)
{
    auto* const button = parent.AddChild<DxUi::Button>(L"Motion");
    button->SetVariant(Variant);
    return button;
}

template <DxUi::ButtonAppearance Appearance> DxUi::Control* MakeAppearanceButton(DxUi::Panel& parent)
{
    auto* const button = parent.AddChild<DxUi::Button>(L"Motion");
    button->SetAppearance(Appearance);
    return button;
}

inline DxUi::Control* MakeToggledButton(DxUi::Panel& parent)
{
    auto* const button = parent.AddChild<DxUi::Button>(L"Motion");
    button->SetToggleState(true);
    return button;
}

// The small controls' rows (W5.4): a separator under the scene's centre, a stepper's step button, a focusable swatch.
template <bool Subtle> DxUi::Control* MakeSplitter(DxUi::Panel& parent)
{
    auto* const splitter = parent.AddChild<DxUi::Splitter>();
    splitter->SetPosition(77.0f);
    splitter->SetSubtle(Subtle);
    return splitter;
}

template <bool Increase> DxUi::Control* MakeStepperButton(DxUi::Panel& parent)
{
    auto* const stepper = parent.AddChild<DxUi::NumericStepper>();
    stepper->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
    stepper->SetMinimum(0.0);
    stepper->SetMaximum(0.0);
    return Increase ? static_cast<DxUi::Control*>(&stepper->IncrementButton()) : static_cast<DxUi::Control*>(&stepper->DecrementButton());
}

// The MenuBar's rows (W5.4, third slice): one item under the scene's centre, whose menu the application opens (here: nothing).
inline DxUi::Control* MakeCatalogMenuBar(DxUi::Panel& parent)
{
    auto* const bar = parent.AddChild<DxUi::MenuBar>();
    bar->SetItems({DxUi::MenuBarItem{.text = L"Motion catalog menu item", .mnemonic = L'M', .enabled = true}});
    bar->SetOnOpenItem([](size_t, POINT, bool) {});
    return bar;
}

// The item's menu opens (the bar shows the item highlighted), then the bar's state is cleared (the highlight goes).
inline void OpenMenuBarItem(Scene& scene, bool on)
{
    auto& bar = As<DxUi::MenuBar>(scene);
    if (on)
        static_cast<void>(bar.ActivateItem(scene.port->Controls(), 0u, true));
    else
        bar.ClearInteractionState();
}

// The menu popup's rows (W5.4): a popup's content control with two commands (no window: Detail::AddMenuPopupContentForTest),
// its highlight moved as the popup's pointer and key handlers move it.
inline DxUi::Control* MakeCatalogMenuPopup(DxUi::Panel& parent)
{
    const std::array<DxUi::MenuFlyoutItem, 2u> items{
        DxUi::MenuFlyoutItem{.text = L"Motion catalog command", .acceleratorText = L"Ctrl+M", .iconGlyph = L"\uE70F"},
        DxUi::MenuFlyoutItem{.text = L"Motion catalog submenu", .children = {DxUi::MenuFlyoutItem{.text = L"Inner"}}},
    };
    return DxUi::Detail::AddMenuPopupContentForTest(parent, items, DxUi::MakeDefaultThemePalette(false), 160.0f); // it follows its host's theme
}

// The pointer reaches the first row from none (the highlight fades in), then leaves the popup (it fades out).
inline void PointMenuPopupRow(Scene& scene, bool on)
{
    DxUi::Detail::SetMenuPopupHighlightForTest(*scene.control, on ? std::optional<size_t>{0u} : std::nullopt, std::nullopt);
}

// The keys move the highlight from the first row to the second (it fades out of one and into the other), then back.
inline void PrepareMenuPopupKeys(Scene& scene)
{
    DxUi::Detail::SetMenuPopupHighlightForTest(*scene.control, std::nullopt, 0u);
}
inline void MoveMenuPopupKeys(Scene& scene, bool on)
{
    DxUi::Detail::SetMenuPopupHighlightForTest(*scene.control, std::nullopt, on ? 1u : 0u);
}

// The Grid's rows (W5.4, second slice): one column whose header the row's change marks, over one text row. The model lives
// for the whole program (the catalog builds a Grid per row and theme).
class CatalogGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Name";
        column.widthDip = 140.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        outCell.kind = DxUi::GridCellKind::Text;
        outCell.text = L"Motion";
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId == 0u ? std::optional<size_t>(0u) : std::nullopt;
    }
};

inline DxUi::Control* MakeCatalogGrid(DxUi::Panel& parent)
{
    static CatalogGridModel model;
    auto* const grid = parent.AddChild<DxUi::Grid>();
    grid->SetModel(&model);
    return grid;
}

// The loop rows' first frames (W5.4): the paint that shows a spinner or a marquee asks for the tick that starts the loop.
inline void FramesThatStartTheLoop(Scene& scene);

// The busy header's spinner (the loop in steps): the column's header shows the busy glyph.
inline void BusyHeader(Scene& scene, bool on)
{
    As<DxUi::Grid>(scene).SetHeaderBusy(on);
    FramesThatStartTheLoop(scene);
}

// One row whose cell is an indeterminate marquee while the row's change is on (a text cell otherwise).
class CatalogMarqueeGridModel final : public DxUi::IGridModel
{
public:
    bool marquee = false;

    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Name";
        column.widthDip = 140.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        outCell.kind     = marquee ? DxUi::GridCellKind::Marquee : DxUi::GridCellKind::Text;
        outCell.text     = L"Motion";
        outCell.progress = 0.0f;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId == 0u ? std::optional<size_t>(0u) : std::nullopt;
    }
};

[[nodiscard]] inline CatalogMarqueeGridModel& CatalogMarqueeModel() noexcept
{
    static CatalogMarqueeGridModel model;
    return model;
}

inline DxUi::Control* MakeCatalogMarqueeGrid(DxUi::Panel& parent)
{
    CatalogMarqueeModel().marquee = false;
    auto* const grid              = parent.AddChild<DxUi::Grid>();
    grid->SetModel(&CatalogMarqueeModel());
    return grid;
}

inline void IndeterminateMarquee(Scene& scene, bool on)
{
    CatalogMarqueeModel().marquee = on;
    As<DxUi::Grid>(scene).NotifyDataChanged();
    FramesThatStartTheLoop(scene);
}

// The sort glyph's cross-fade: the column sorted ascending, then no longer sorted (the glyph fades in, then out).
inline void SortColumn(Scene& scene, bool on)
{
    As<DxUi::Grid>(scene).SetSortSpec({0u, on ? DxUi::SortDirection::Ascending : DxUi::SortDirection::None});
}

// The Grid's row hover (W5.4, third slice): the one text row with no header, so the body shows the row and, under it, part of
// the body that holds no row.
inline DxUi::Control* MakeCatalogRowGrid(DxUi::Panel& parent)
{
    auto* const grid = static_cast<DxUi::Grid*>(MakeCatalogGrid(parent));
    grid->SetHeaderHeightDip(0.0f);
    grid->SetRowHeightDip(20.0f);
    return grid;
}

// The pointer on the row's cell (its fill fades in), then off the Grid (it fades out).
inline void HoverGridRow(Scene& scene, bool on)
{
    if (! on)
    {
        Pointer(scene, DxUi::PointerAction::Leave);
        return;
    }
    const std::optional<D2D1_RECT_F> cell = As<DxUi::Grid>(scene).GetVisibleCellRect(0u, 0u);
    const D2D1_POINT_2F at                = cell ? D2D1::Point2F((cell->left + cell->right) * 0.5f, (cell->top + cell->bottom) * 0.5f) : scene.centre;
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
}

// The pointer moved off the row onto the body under it, over the Grid and over no row (the row's fill fades out), then back
// onto the row (it fades in).
inline void HoverGridRowAway(Scene& scene, bool on)
{
    if (! on)
    {
        HoverGridRow(scene, true);
        return;
    }
    const D2D1_RECT_F bounds = scene.control->GetBounds();
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, (bounds.left + bounds.right) * 0.5f, bounds.bottom - 4.0f}));
}

// The Grid's selection (W5.4, third slice): the application selects the row (stable id 0), or clears the selection.
inline void SelectGridRow(Scene& scene, bool on)
{
    const std::array<uint64_t, 1u> row{0u};
    As<DxUi::Grid>(scene).SetSelectedRowIds(on ? std::span<const uint64_t>(row) : std::span<const uint64_t>());
}
inline void UnselectGridRow(Scene& scene, bool on)
{
    SelectGridRow(scene, ! on);
}

// The scrollbars' hot colour (W5.4, second slice): a Grid whose one column is wider than the scene, over the whole scene, and a
// Tree with more rows than it shows. The change puts the pointer on the scrollbar's thumb (its track and its thumb warm: two
// fields), then takes it away.
class CatalogWideGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 20u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        DxUi::GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"Name";
        column.widthDip = 600.0f;
        return column;
    }
    void GetCellData(size_t /*rowIndex*/, size_t /*columnIndex*/, DxUi::GridCellData& outCell) const override
    {
        outCell.kind = DxUi::GridCellKind::Text;
        outCell.text = L"Motion";
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 20u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};

inline DxUi::Control* MakeCatalogWideGrid(DxUi::Panel& parent)
{
    static CatalogWideGridModel model;
    auto* const grid = parent.AddChild<DxUi::Grid>();
    grid->SetModel(&model);
    return grid;
}

// The whole scene (200 x 60 DIP): the header (32 DIP) leaves room for the horizontal scrollbar under one row.
inline void FillScene(Scene& scene)
{
    scene.control->SetBounds(D2D1::RectF(0.0f, 0.0f, 200.0f, 60.0f));
}

class CatalogTreeModel final : public DxUi::ITreeModel
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 10u;
    }
    void GetVisibleItem(size_t visibleIndex, DxUi::TreeItemData& outItem) const override
    {
        outItem.id   = visibleIndex + 1u;
        outItem.text = L"Motion";
    }
};

inline DxUi::Control* MakeCatalogTree(DxUi::Panel& parent)
{
    static CatalogTreeModel model;
    auto* const tree = parent.AddChild<DxUi::Tree>();
    tree->SetModel(&model);
    return tree;
}

[[nodiscard]] inline D2D1_POINT_2F CentreOf(const D2D1_RECT_F& rect) noexcept
{
    return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
}

// The pointer on the Grid's horizontal scrollbar thumb, then away.
inline void HoverGridScrollbarThumb(Scene& scene, bool on)
{
    if (! on)
    {
        Pointer(scene, DxUi::PointerAction::Leave);
        return;
    }
    const D2D1_RECT_F thumb = As<DxUi::Grid>(scene).DebugGetScrollbarVisualState(scene.port->Controls().GetTheme()).horizontalThumbRect;
    const D2D1_POINT_2F at  = CentreOf(thumb);
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
}

// The pointer on the Tree's scrollbar thumb, then away.
inline void HoverTreeScrollbarThumb(Scene& scene, bool on)
{
    if (! on)
    {
        Pointer(scene, DxUi::PointerAction::Leave);
        return;
    }
    const D2D1_RECT_F thumb = As<DxUi::Tree>(scene).DebugGetScrollbarVisualState(scene.port->Controls().GetTheme()).verticalThumbRect;
    const D2D1_POINT_2F at  = CentreOf(thumb);
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
}

// The Tree's row hover (W5.4, third slice): the pointer on the first row (under the scene's centre), then moved to the Tree's
// top inset, over the Tree and over no row (the row's fill fades out), then back onto the row (it fades in).
inline void HoverTreeRowAway(Scene& scene, bool on)
{
    const D2D1_POINT_2F at = on ? D2D1::Point2F(scene.centre.x, 11.0f) : scene.centre;
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
}

// The Tree's selection (W5.4, third slice): the application selects the first row, or clears the selection.
inline void SelectTreeFirstRow(Scene& scene, bool on)
{
    As<DxUi::Tree>(scene).SetSelectedItemId(on ? std::optional<uint64_t>(1u) : std::nullopt);
}
inline void UnselectTreeFirstRow(Scene& scene, bool on)
{
    SelectTreeFirstRow(scene, ! on);
}

// The Tree's expander chevron (W5.4, second slice): a folder with no children, so its expand turns its chevron alone (no row
// glides); its delegate applies the toggle at once.
class CatalogFolderTreeModel final : public DxUi::ITreeModel, public DxUi::ITreeDelegate
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 1u;
    }
    void GetVisibleItem(size_t /*visibleIndex*/, DxUi::TreeItemData& outItem) const override
    {
        outItem.id          = 1u;
        outItem.text        = L"Motion";
        outItem.hasChildren = true;
        outItem.expanded    = expanded;
    }
    void OnTreeToggleExpanded(uint64_t /*itemId*/, bool expand) override
    {
        expanded = expand;
        if (tree)
            tree->NotifyDataChanged();
    }
    bool expanded    = false;
    DxUi::Tree* tree = nullptr;
};

inline DxUi::Control* MakeCatalogFolderTree(DxUi::Panel& parent)
{
    static CatalogFolderTreeModel model;
    auto* const tree = parent.AddChild<DxUi::Tree>();
    model.expanded   = false;
    model.tree       = tree;
    tree->SetModel(&model);
    tree->SetDelegate(&model);
    return tree;
}

// The folder expands, then collapses.
inline void ExpandFolder(Scene& scene, bool on)
{
    static_cast<void>(As<DxUi::Tree>(scene).RequestExpandedState(0u, on));
}

inline DxUi::Control* MakeFocusableSwatch(DxUi::Panel& parent)
{
    auto* const swatch = parent.AddChild<DxUi::ColorSwatch>(0xFF3080C0u);
    swatch->SetFocusable(true);
    return swatch;
}

// The input controls' rows (W5.4, third slice). A focused TextField's caret is not the row's: it keeps its own clock (a blinking
// caret ticks the field once its motion has landed), so the row's field is read-only, its caret steady and scheduling nothing,
// and transparent, so the pictures show the frame alone.
inline DxUi::Control* MakeQuietCaretTextField(DxUi::Panel& parent)
{
    auto* const field = parent.AddChild<DxUi::TextField>(L"Motion");
    field->SetReadOnly(true);
    field->SetCaretColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    return field;
}

// A ComboBox of the variant, with items so its popup opens. The field's frame is the row's: the box is selection-only (an
// editable box's caret keeps its own clock and shows at once with focus, as the TextField rows' caret) and shows no text (a
// Modern box's text moves to its focus accent's inset at once, which is not a frame color).
template <DxUi::ComboBoxVariant Variant> DxUi::Control* MakeCatalogComboBox(DxUi::Panel& parent)
{
    auto* const comboBox = parent.AddChild<DxUi::ComboBox>();
    comboBox->SetVariant(Variant);
    comboBox->SetEditable(false);
    comboBox->SetItems({DxUi::ComboBox::Item{L"one", L"One"}, DxUi::ComboBox::Item{L"two", L"Two"}});
    comboBox->SetSelectedIndex(std::nullopt);
    return comboBox;
}

// The box focused under keyboard modality before its popup opens, so the key changes the open look alone.
inline void FocusUnderKeyboardModality(Scene& scene)
{
    Focus(scene, true);
    KeyboardModality(scene);
}

// The popup's rectangle in the open rows' pictures, its shadow included (see the rows).
constexpr D2D1_RECT_U kComboBoxPopupArea{3u, 34u, 177u, 60u};

// The focused box's popup opened and closed by F4 (the field shows its open look while the popup is open).
inline void TogglePopupByKey(Scene& scene, bool on)
{
    if (As<DxUi::ComboBox>(scene).IsPopupOpen() == on)
        return;
    static_cast<void>(scene.port->DispatchKey(VK_F4, true));
    static_cast<void>(scene.port->DispatchKey(VK_F4, false));
}

// The popup item highlight's rows (W5.4): the pointer on the open popup's first row (`on`), else on the popup's top padding,
// over the popup and over no row (the highlight then shows on the selected item).
inline void PointComboBoxPopupFirstRow(Scene& scene, bool on)
{
    auto& comboBox          = As<DxUi::ComboBox>(scene);
    const D2D1_RECT_F row   = comboBox.DebugGetPopupItemRect(0u, &scene.port->Controls());
    const D2D1_RECT_F popup = comboBox.DebugGetPopupBounds();
    const D2D1_POINT_2F at  = D2D1::Point2F((row.left + row.right) * 0.5f, on ? (row.top + row.bottom) * 0.5f : (popup.top + row.top) * 0.5f);
    static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
}

// The box at the scene's top with its second item selected, focused, its popup opened by F4 (one row shows in the scene) and
// scrolled back to its first item, the pointer on that row (`onRow`) or on the popup's top padding.
inline void OpenComboBoxPopupOnItsFirstRow(Scene& scene, bool onRow)
{
    auto& comboBox = As<DxUi::ComboBox>(scene);
    comboBox.SetBounds(D2D1::RectF(10.0f, 2.0f, 170.0f, 14.0f));
    comboBox.SetSelectedIndex(1u);
    Focus(scene, true);
    TogglePopupByKey(scene, true);
    scene.clockMs += 16u;
    scene.port->Frame(scene.clockMs, "W5.4 catalog popup first frame");
    const D2D1_RECT_F popup = comboBox.DebugGetPopupBounds();
    static_cast<void>(
        comboBox.OnMouseWheel(scene.port->Controls(), D2D1::Point2F((popup.left + popup.right) * 0.5f, (popup.top + popup.bottom) * 0.5f), 120.0f, 0u));
    scene.clockMs += 16u;
    scene.port->Frame(scene.clockMs, "W5.4 catalog popup scrolled frame");
    PointComboBoxPopupFirstRow(scene, onRow);
}

// A TagPicker with no tag at the catalog's bounds: its inner box lies inside the frame's padding, [14,16)-(166,40). The box is
// selection-only here, as the ComboBox rows' box: an editable box's caret keeps its own clock and shows at once with focus, and
// an editable box's own paint allocates at each repaint (the frame's frames repaint it), which the frame's rows do not measure.
inline DxUi::Control* MakeCatalogTagPicker(DxUi::Panel& parent)
{
    auto* const picker = parent.AddChild<DxUi::TagPicker>();
    picker->SetOptions(L"All", {L"One", L"Two"});
    picker->DebugGetEmbeddedCombo()->SetEditable(false);
    return picker;
}

// The picker's inner box, the picker around it: the catalog places the box at its bounds.
inline DxUi::Control* MakeCatalogTagPickerBox(DxUi::Panel& parent)
{
    auto& picker = static_cast<DxUi::TagPicker&>(*MakeCatalogTagPicker(parent));
    picker.SetBounds(D2D1::RectF(6.0f, 6.0f, 174.0f, 50.0f));
    return picker.DebugGetEmbeddedCombo();
}

// The pointer onto the picker's padding, left of its inner box (`on`), else out of the view. A hover leaving the picker is the
// frame's at its next tick (it may be the pointer moving onto the inner box): the change includes that frame, 1 ms later.
inline void HoverTagPickerPadding(Scene& scene, bool on)
{
    if (on)
    {
        static_cast<void>(scene.port->DispatchPointer({DxUi::PointerAction::Move, 12.0f, 28.0f}));
        return;
    }
    Pointer(scene, DxUi::PointerAction::Leave);
    scene.clockMs += 1u;
    scene.port->Frame(scene.clockMs, "W5.4 catalog TagPicker hover resolved");
}

// W5.4 review L2: the Selector and Hyperlink variants move as the other variants do.
constexpr std::array kVariantRows{
    Row{"Selector press", MotionToken::SpringMicro, MakeButton<DxUi::ButtonVariant::Selector>, FocusAndHover, Press},
    Row{"Selector focus tint and ring", MotionToken::SpringMicro, MakeButton<DxUi::ButtonVariant::Selector>, KeyboardModality, Focus},
    Row{"Hyperlink underline on hover", MotionToken::SpringMicro, MakeButton<DxUi::ButtonVariant::Hyperlink>, None, Hover},
    // W5.4 review A, L-A6 and L-A7: a caption button paints its hover from the moving value, and a toggled, non-primary
    // button's border fades with the hover value instead of showing whole at the first frame.
    Row{"Caption button hover", MotionToken::SpringMicro, MakeAppearanceButton<DxUi::ButtonAppearance::Caption>, None, Hover},
    Row{"Toggled button border on hover", MotionToken::SpringMicro, MakeToggledButton, None, Hover},
};

constexpr std::array kRows{
    Row{"Button hover tint", MotionToken::SpringMicro, Make<DxUi::Button>, None, Hover},
    Row{"Button focus tint and ring", MotionToken::SpringMicro, Make<DxUi::Button>, KeyboardModality, Focus},
    Row{"Button press", MotionToken::SpringMicro, Make<DxUi::Button>, FocusAndHover, Press},
    Row{"Button disclosure chevron",
        MotionToken::SpringControl,
        Make<DxUi::Button>,
        [](Scene& scene) { As<DxUi::Button>(scene).SetDisclosureExpanded(false); },
        [](Scene& scene, bool on) { As<DxUi::Button>(scene).SetDisclosureExpanded(on); }},
    WithCheckedFade(Row{"Toggle knob, track fill and border",
                        MotionToken::SpringControl,
                        Make<DxUi::Toggle>,
                        None,
                        [](Scene& scene, bool on) { As<DxUi::Toggle>(scene).SetChecked(on); }}),
    Row{"Toggle hover tint and knob diameter", MotionToken::SpringMicro, Make<DxUi::Toggle>, None, Hover},
    WithReleaseCheck(Row{"Toggle press knob diameter", MotionToken::SpringMicro, Make<DxUi::Toggle>, FocusAndHover, Press}, 1u),
    Row{"Toggle focus ring", MotionToken::SpringMicro, Make<DxUi::Toggle>, KeyboardModality, Focus},
    WithCheckedFade(Row{"Checkbox mark and indicator fill",
                        MotionToken::SpringControl,
                        Make<DxUi::Checkbox>,
                        None,
                        [](Scene& scene, bool on) { As<DxUi::Checkbox>(scene).SetChecked(on); },
                        2u}),
    WithCheckedFade(Row{"Checkbox indeterminate dash",
                        MotionToken::SpringControl,
                        Make<DxUi::Checkbox>,
                        None,
                        [](Scene& scene, bool on) { As<DxUi::Checkbox>(scene).SetIndeterminate(on); },
                        2u}),
    // W5.4 review M3: an indeterminate box checked (the dash leaves, the mark comes; the fill stays).
    Row{"Checkbox indeterminate to checked",
        MotionToken::SpringControl,
        Make<DxUi::Checkbox>,
        [](Scene& scene) { As<DxUi::Checkbox>(scene).SetIndeterminate(true); },
        [](Scene& scene, bool on)
{
    // In this order the fill's target ("checked or indeterminate") never changes on the way.
    auto& box = As<DxUi::Checkbox>(scene);
    if (on)
    {
        box.SetChecked(true);
        box.SetIndeterminate(false);
    }
    else
    {
        box.SetIndeterminate(true);
        box.SetChecked(false);
    }
},
        2u},
    Row{"Checkbox hover tint", MotionToken::SpringMicro, Make<DxUi::Checkbox>, None, Hover},
    Row{"Checkbox focus ring", MotionToken::SpringMicro, Make<DxUi::Checkbox>, KeyboardModality, Focus},
    WithReleaseCheck(Row{"Checkbox press", MotionToken::SpringMicro, Make<DxUi::Checkbox>, FocusAndHover, Press}, 2u),
    WithCheckedFade(Row{"RadioButton selected dot",
                        MotionToken::SpringControl,
                        Make<DxUi::RadioButton>,
                        None,
                        [](Scene& scene, bool on) { As<DxUi::RadioButton>(scene).SetChecked(on); }}),
    Row{"RadioButton hover tint", MotionToken::SpringMicro, Make<DxUi::RadioButton>, None, Hover},
    Row{"RadioButton focus ring", MotionToken::SpringMicro, Make<DxUi::RadioButton>, KeyboardModality, Focus},
    WithReleaseCheck(Row{"RadioButton press", MotionToken::SpringMicro, Make<DxUi::RadioButton>, FocusAndHover, Press}, 1u),
    kVariantRows[0],
    kVariantRows[1],
    kVariantRows[2],
    // W5.4 review M6: in High Contrast the focus ring and tint do not fade; they show and leave at once.
    Row{"Button focus ring and tint in High Contrast (no fade)",
        MotionToken::SpringMicro,
        Make<DxUi::Button>,
        KeyboardModality,
        Focus,
        0u,
        CatalogTheme::HighContrast},
    // W5.4 rows of Slider, ProgressBar and ThroughputGraph (the indeterminate sweep never lands: TestProgressBarSweepLoop in
    // Embedded.Tests.ControlMotionCatalog.h checks it). The slider's thumb is put under the pointer (at 50), so a press grabs it and changes
    // no value; the keyboard row moves the value alone.
    LandsInHighContrast(Row{"Slider thumb hover",
                            MotionToken::SpringMicro,
                            [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
                            [](Scene& scene) { As<DxUi::Slider>(scene).SetValue(50.0); },
                            Hover}),
    LandsInHighContrast(Row{"Slider thumb press",
                            MotionToken::SpringMicro,
                            [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
                            [](Scene& scene)
{
    As<DxUi::Slider>(scene).SetValue(50.0);
    FocusAndHover(scene);
},
                            Press}),
    LandsInHighContrast(Row{"Slider touch halo",
                            MotionToken::SpringMicro,
                            [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
                            [](Scene& scene)
{
    As<DxUi::Slider>(scene).SetValue(50.0);
    FocusAndHover(scene);
},
                            [](Scene& scene, bool on)
{
    DxUi::PointerEvent event{on ? DxUi::PointerAction::Down : DxUi::PointerAction::Up, scene.centre.x, scene.centre.y};
    event.pointer.device = DxUi::PointerDevice::Touch;
    event.pointer.id     = 7u;
    static_cast<void>(scene.port->DispatchPointer(event));
}}),
    Row{"Slider keyboard value",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
        // Focused under keyboard modality before the change, so the key moves the value alone (not the focus chrome).
        [](Scene& scene)
{
    Focus(scene, true);
    KeyboardModality(scene);
},
        [](Scene& scene, bool on)
{
    static_cast<void>(scene.port->DispatchKey(on ? VK_END : VK_HOME, true));
    static_cast<void>(scene.port->DispatchKey(on ? VK_END : VK_HOME, false));
}},
    Row{"ProgressBar determinate value",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ProgressBar>(); },
        None,
        [](Scene& scene, bool on) { As<DxUi::ProgressBar>(scene).SetValue(on ? 80.0 : 20.0); }},
    Row{"ThroughputGraph newest value",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ThroughputGraph>(); },
        // The low samples first, so the change moves the newest value alone (the older sample showing would not move).
        [](Scene& scene)
{
    static const std::array<DxUi::ThroughputGraphSample, 2u> low{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 20.0}};
    As<DxUi::ThroughputGraph>(scene).SetSamples(low);
},
        [](Scene& scene, bool on)
{
    static const std::array<DxUi::ThroughputGraphSample, 2u> high{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 80.0}};
    static const std::array<DxUi::ThroughputGraphSample, 2u> low{DxUi::ThroughputGraphSample{.value = 10.0}, DxUi::ThroughputGraphSample{.value = 20.0}};
    As<DxUi::ThroughputGraph>(scene).SetSamples(on ? high : low);
}},
    Row{"ThroughputGraph current-value marker",
        MotionToken::SpringControl,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ThroughputGraph>(); },
        // A shown marker over samples that fix the scale (their peak, 100, is above both marker values), so the change moves
        // the marker alone: the marker appearing, or a scale set by the marker itself, would hide the move.
        [](Scene& scene)
{
    static const std::array<DxUi::ThroughputGraphSample, 2u> samples{DxUi::ThroughputGraphSample{.value = 100.0}, DxUi::ThroughputGraphSample{.value = 10.0}};
    As<DxUi::ThroughputGraph>(scene).SetSamples(samples);
    As<DxUi::ThroughputGraph>(scene).SetCurrentValueMarker(20.0, std::wstring());
},
        [](Scene& scene, bool on) { As<DxUi::ThroughputGraph>(scene).SetCurrentValueMarker(on ? 80.0 : 20.0, std::wstring()); }},
    // The selection position of PageIndicator and TabControl (item units; Embedded.Tests.SelectionMotion.h tests the rest).
    WithTravelColors(Row{"PageIndicator selected dot",
                         MotionToken::SpringSpatial,
                         [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const indicator = parent.AddChild<DxUi::PageIndicator>();
    indicator->SetPageCount(5u);
    return indicator;
},
                         None,
                         [](Scene& scene, bool on) { As<DxUi::PageIndicator>(scene).SetSelectedIndex(on ? 3u : 0u); }}),
    WithPageCrossFade(Row{"TabControl selected tab chrome",
                          MotionToken::SpringSpatial,
                          [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const tabs = parent.AddChild<DxUi::TabControl>();
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
    return tabs;
},
                          None,
                          [](Scene& scene, bool on) { As<DxUi::TabControl>(scene).SetSelectedIndex(on ? 1u : 0u); },
                          2u}), // the chrome's spring.spatial, then the page area's curve.page (the row "TabControl page change")
    // The focus ring's opacity (spring.micro) of Slider, PageIndicator and TabControl, under keyboard modality (the plan's row
    // "Focus ring (PaintFocusRing)"). A PageIndicator is made focusable, as an application that lets it take focus does.
    Row{"Slider focus ring",
        MotionToken::SpringMicro,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Slider>(); },
        [](Scene& scene)
{
    As<DxUi::Slider>(scene).SetValue(50.0);
    KeyboardModality(scene);
},
        Focus},
    Row{"PageIndicator focus ring",
        MotionToken::SpringMicro,
        [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const indicator = parent.AddChild<DxUi::PageIndicator>();
    indicator->SetPageCount(5u);
    indicator->SetFocusable(true);
    return indicator;
},
        KeyboardModality,
        Focus},
    Row{"TabControl focus ring",
        MotionToken::SpringMicro,
        [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const tabs = parent.AddChild<DxUi::TabControl>();
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
    return tabs;
},
        KeyboardModality,
        Focus},
    // W5.4, the third slice: the same change cross-fades the page area under curve.page (its second start, after the chrome's).
    WithPageCrossFade(Row{"TabControl page change",
                          MotionToken::CurvePage,
                          [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const tabs = parent.AddChild<DxUi::TabControl>();
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"One"));
    static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
    return tabs;
},
                          None,
                          [](Scene& scene, bool on) { As<DxUi::TabControl>(scene).SetSelectedIndex(on ? 1u : 0u); },
                          2u,
                          CatalogTheme::Light,
                          0u,
                          false,
                          false,
                          0u,
                          false,
                          {},
                          1u}),
    // W5.4, the third slice: the MenuBar's item highlight under spring.micro (it snapped before). The pointer onto the item
    // fades its highlight in (and away out); a press moves its tint from the hover fill to the pressed fill; the item whose menu
    // opens shows the highlight, which the cleared state takes away.
    Row{"MenuBar item hover", MotionToken::SpringMicro, MakeCatalogMenuBar, None, Hover},
    Row{"MenuBar item press", MotionToken::SpringMicro, MakeCatalogMenuBar, FocusAndHover, Press},
    Row{"MenuBar open item", MotionToken::SpringMicro, MakeCatalogMenuBar, None, OpenMenuBarItem},
    // W5.4: a menu popup's row highlight under spring.micro (it snapped before): the pointer onto a row from none (one start),
    // the keys from one row to the next (two starts: out of one, into the other); in High Contrast both land by rule (RowInTheme).
    Row{"MenuPopup row highlight in", MotionToken::SpringMicro, MakeCatalogMenuPopup, None, PointMenuPopupRow},
    Row{"MenuPopup row highlight out", MotionToken::SpringMicro, MakeCatalogMenuPopup, PrepareMenuPopupKeys, MoveMenuPopupKeys, 2u},
    // W5.15: the Expander's reveal under spring.spatial (one field: its chevron turns with it, and a content's clip and fade
    // follow it), and its header's hover under spring.micro. The row's Expander has no content (the catalog's bounds hold
    // only its header), so the reveal draws the chevron alone. A collapse moves only in a parent whose layout transition is on:
    // the reveal rows' Expander is in a StackPanel that glides.
    Row{"Expander reveal",
        MotionToken::SpringSpatial,
        [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const stack = parent.AddChild<DxUi::StackPanel>();
    stack->SetLayoutTransitionEnabled(true);
    return stack->AddChild<DxUi::Expander>(L"Section");
},
        None,
        [](Scene& scene, bool on) { As<DxUi::Expander>(scene).SetExpanded(on); }},
    Row{"Expander hover",
        MotionToken::SpringMicro,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::Expander>(L"Section"); },
        None,
        Hover},
    // The reveal with a content (an expand, then a collapse): the frames of a content clipped and faded below the header.
    Row{"Expander reveal with content",
        MotionToken::SpringSpatial,
        [](DxUi::Panel& parent) -> DxUi::Control*
{
    auto* const stack = parent.AddChild<DxUi::StackPanel>();
    stack->SetLayoutTransitionEnabled(true);
    auto* const expander = stack->AddChild<DxUi::Expander>(L"Section");
    static_cast<void>(expander->SetContentHeight(40.0f));
    static_cast<void>(expander->SetContent<DxUi::Button>(L"Inside"));
    return expander;
},
        None,
        [](Scene& scene, bool on) { As<DxUi::Expander>(scene).SetExpanded(on); }},
    // W5.4, the second slice: the Grid's sort glyph cross-fades under spring.micro (it ran its own 140 ms linear fade before).
    Row{"Grid sort glyph", MotionToken::SpringMicro, MakeCatalogGrid, None, SortColumn, 1u, CatalogTheme::Light, 0u, true},
    // The scrollbars' track and thumb hot colour under spring.micro (a linear 140 ms transition of their own before): the pointer
    // on the thumb warms the track and the thumb, two fields.
    Row{"Grid scrollbar hot colour", MotionToken::SpringMicro, MakeCatalogWideGrid, FillScene, HoverGridScrollbarThumb, 2u, CatalogTheme::Light, 0u, true},
    Row{"Tree scrollbar hot colour", MotionToken::SpringMicro, MakeCatalogTree, None, HoverTreeScrollbarThumb, 2u},
    // The Tree's row hover fill under spring.micro (it snapped before): the pointer onto a row fades its fill in (and, leaving
    // the Tree, out); the pointer off the row onto no row of the Tree fades it out (and back on, in).
    Row{"Tree row hover in", MotionToken::SpringMicro, MakeCatalogTree, None, Hover},
    Row{"Tree row hover out", MotionToken::SpringMicro, MakeCatalogTree, [](Scene& scene) { Hover(scene, true); }, HoverTreeRowAway},
    // The Tree's selection look under spring.micro (it snapped before): the application selects the first row (its look moves
    // in, every colour the selection changes with it) and clears the selection (it moves out).
    Row{"Tree selection in", MotionToken::SpringMicro, MakeCatalogTree, None, SelectTreeFirstRow},
    Row{"Tree selection out", MotionToken::SpringMicro, MakeCatalogTree, [](Scene& scene) { SelectTreeFirstRow(scene, true); }, UnselectTreeFirstRow},
    // The Tree's expander chevron turns under spring.control (a 240 ms cubic-bezier(0.55, 0.55, 0, 1) of its own before).
    Row{"Tree expander chevron", MotionToken::SpringControl, MakeCatalogFolderTree, None, ExpandFolder},
    // The Grid's busy header spinner and its indeterminate marquee loop on curve.loop (2,000 ms; they ran on 120 ms glyph steps
    // and a 1,400 ms cycle of their own before): the spinner in 16 steps of 125 ms, one tick per step, the marquee every frame.
    Row{"Grid busy header spinner", MotionToken::CurveLoop, MakeCatalogGrid, None, BusyHeader, 1u, CatalogTheme::Light, 0u, true, true, 16u},
    Row{"Grid indeterminate marquee", MotionToken::CurveLoop, MakeCatalogMarqueeGrid, None, IndeterminateMarquee, 1u, CatalogTheme::Light, 0u, true, true},
    // The Grid's row hover fill under spring.micro (it snapped before): the pointer onto the row fades its fill in (and, leaving
    // the Grid, out); the pointer off the row onto the body under it fades it out (and back on, in).
    Row{"Grid row hover in", MotionToken::SpringMicro, MakeCatalogRowGrid, None, HoverGridRow, 1u, CatalogTheme::Light, 0u, true},
    Row{"Grid row hover out",
        MotionToken::SpringMicro,
        MakeCatalogRowGrid,
        [](Scene& scene) { HoverGridRow(scene, true); },
        HoverGridRowAway,
        1u,
        CatalogTheme::Light,
        0u,
        true},
    // The Grid's selection look under spring.micro (it snapped before): the application selects the row (its look moves in,
    // every colour the selection changes with it) and clears the selection (it moves out).
    Row{"Grid selection in", MotionToken::SpringMicro, MakeCatalogRowGrid, None, SelectGridRow, 1u, CatalogTheme::Light, 0u, true},
    Row{"Grid selection out",
        MotionToken::SpringMicro,
        MakeCatalogRowGrid,
        [](Scene& scene) { SelectGridRow(scene, true); },
        UnselectGridRow,
        1u,
        CatalogTheme::Light,
        0u,
        true},
    // W5.4, the small controls (Splitter, NumericStepper, ColorSwatch, ColorPicker): hover, press and selection on
    // spring.micro, and each one's focus ring by its opacity (spring.micro). The Splitter's separator is placed under the
    // scene's centre. The TagPicker's rows follow the ComboBox field's rows.
    Row{"Splitter hover", MotionToken::SpringMicro, MakeSplitter<false>, None, Hover},
    Row{"Splitter press (drag grip)", MotionToken::SpringMicro, MakeSplitter<false>, FocusAndHover, Press},
    Row{"Splitter focus ring", MotionToken::SpringMicro, MakeSplitter<false>, KeyboardModality, Focus},
    // A subtle separator: its handle fades in over its idle line on hover (in High Contrast it is never subtle).
    Row{"Splitter subtle handle on hover", MotionToken::SpringMicro, MakeSplitter<true>, None, Hover},
    // A NumericStepper's step buttons are its own Buttons (icon only): each one's hover and press move on the Button family's
    // fields. The row's control is the step button; the stepper's range is one value, so a click changes nothing else.
    Row{"NumericStepper increase button hover", MotionToken::SpringMicro, MakeStepperButton<true>, None, Hover},
    Row{"NumericStepper increase button press", MotionToken::SpringMicro, MakeStepperButton<true>, FocusAndHover, Press},
    Row{"NumericStepper decrease button hover", MotionToken::SpringMicro, MakeStepperButton<false>, None, Hover},
    Row{"NumericStepper decrease button press", MotionToken::SpringMicro, MakeStepperButton<false>, FocusAndHover, Press},
    // A ColorSwatch has no selected state of its own (its selection is focus, which moves its border and shows the ring); the
    // application makes it focusable.
    Row{"ColorSwatch hover", MotionToken::SpringMicro, MakeFocusableSwatch, None, Hover},
    Row{"ColorSwatch press", MotionToken::SpringMicro, MakeFocusableSwatch, FocusAndHover, Press},
    Row{"ColorSwatch focus (selection) border and ring", MotionToken::SpringMicro, MakeFocusableSwatch, KeyboardModality, Focus},
    // A ColorPicker paints no hover, press or selection of its own (its swatches are not interactive, its selection is the
    // markers' position; its buttons and channel steppers are Buttons and NumericSteppers): its focus ring alone moves.
    Row{"ColorPicker focus ring",
        MotionToken::SpringMicro,
        [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::ColorPicker>(); },
        KeyboardModality,
        Focus},
    // W5.4, the third slice (the input controls' state changes that snapped): a TextField's frame, its border and fill, moves
    // between its resting looks on hover and on focus under spring.micro, and the accent bar at its bottom fades with focus.
    Row{"TextField hover border and fill", MotionToken::SpringMicro, MakeQuietCaretTextField, None, Hover},
    Row{"TextField focus border and accent bar", MotionToken::SpringMicro, MakeQuietCaretTextField, KeyboardModality, Focus},
    // A ComboBox's field moves between its resting looks on hover, on the popup opening and closing and on focus under
    // spring.micro, for each variant: the field's fill and border, the drop button's fill and border, the split line and (Modern)
    // the left focus accent; the Modern drop button's background fades in and out. The Edit variant draws no open look: its
    // open lands (no row). The popup shows and goes at once: in the catalog's 60 DIP scene it opens over the field's lower part
    // ([3,34)-(177,60) in the three themes), so the open rows' frozen ends may differ from the pictures before and after the
    // change inside the popup's rectangle alone (kComboBoxPopupArea): a wrong field colour outside it fails the row. Frozen 0.5
    // still differs from both ends.
    Row{"ComboBox Window hover", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>, None, Hover},
    Row{"ComboBox Window open",
        MotionToken::SpringMicro,
        MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>,
        FocusUnderKeyboardModality,
        TogglePopupByKey,
        1u,
        CatalogTheme::Light,
        0u,
        false,
        false,
        0u,
        true,
        kComboBoxPopupArea},
    Row{"ComboBox Window focus border", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>, KeyboardModality, Focus},
    Row{"ComboBox Edit hover", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Edit>, None, Hover},
    Row{"ComboBox Edit focus border", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Edit>, KeyboardModality, Focus},
    Row{"ComboBox Modern hover", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Modern>, None, Hover},
    Row{"ComboBox Modern open",
        MotionToken::SpringMicro,
        MakeCatalogComboBox<DxUi::ComboBoxVariant::Modern>,
        FocusUnderKeyboardModality,
        TogglePopupByKey,
        1u,
        CatalogTheme::Light,
        0u,
        false,
        false,
        0u,
        true,
        kComboBoxPopupArea},
    Row{"ComboBox Modern focus accent", MotionToken::SpringMicro, MakeCatalogComboBox<DxUi::ComboBoxVariant::Modern>, KeyboardModality, Focus},
    // The open popup's item highlight fades out of the item it leaves and into the item it reaches under spring.micro (it snapped
    // before): two starts. The catalog's 60 DIP scene shows one row of the list: the box at the scene's top, its second item
    // selected (the highlight's resting item, scrolled out of view) and the list scrolled back to its first item, with the
    // pointer on the popup's top padding. The pointer onto that row highlights it (it fades in, the hidden item fades out); back
    // onto the padding, the highlight returns to the selected item. The second row starts from the pointer on the row. The rows
    // run in Dark; in High Contrast the highlight is two system colours (the fill and the text it turns) and lands at once (no
    // start); Light runs in TestFrameScheduleEmbeddedComboBoxPopupHighlightFadesFromRowToRow.
    Row{"ComboBox popup item highlight in",
        MotionToken::SpringMicro,
        MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>,
        [](Scene& scene) { OpenComboBoxPopupOnItsFirstRow(scene, false); },
        PointComboBoxPopupFirstRow,
        2u,
        CatalogTheme::Dark},
    Row{"ComboBox popup item highlight out",
        MotionToken::SpringMicro,
        MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>,
        [](Scene& scene) { OpenComboBoxPopupOnItsFirstRow(scene, true); },
        [](Scene& scene, bool on) { PointComboBoxPopupFirstRow(scene, ! on); },
        2u,
        CatalogTheme::Dark},
    Row{"ComboBox popup item highlight in High Contrast (no fade)",
        MotionToken::SpringMicro,
        MakeCatalogComboBox<DxUi::ComboBoxVariant::Window>,
        [](Scene& scene) { OpenComboBoxPopupOnItsFirstRow(scene, false); },
        PointComboBoxPopupFirstRow,
        0u,
        CatalogTheme::HighContrast},
    // A TagPicker's frame (its fill and border) moves between its resting looks under spring.micro. Its hover is the picker's
    // own progress (the pointer over a tag, the padding or the inner box): the row's control is the picker, the pointer on its
    // padding. Its focus is the inner box's own focus field, which the frame reads: the row's control is the box, the pictures
    // the picker's frame (the box hides its chrome). The Edit variant the picker draws has no open look: no row, as the
    // ComboBox Edit field. The out rows run in Dark.
    Row{"TagPicker frame hover in", MotionToken::SpringMicro, MakeCatalogTagPicker, None, HoverTagPickerPadding},
    Row{"TagPicker frame hover out",
        MotionToken::SpringMicro,
        MakeCatalogTagPicker,
        [](Scene& scene) { HoverTagPickerPadding(scene, true); },
        [](Scene& scene, bool on) { HoverTagPickerPadding(scene, ! on); },
        1u,
        CatalogTheme::Dark},
    Row{"TagPicker frame focus in", MotionToken::SpringMicro, MakeCatalogTagPickerBox, None, Focus},
    Row{"TagPicker frame focus out",
        MotionToken::SpringMicro,
        MakeCatalogTagPickerBox,
        [](Scene& scene) { Focus(scene, true); },
        [](Scene& scene, bool on) { Focus(scene, ! on); },
        1u,
        CatalogTheme::Dark},
};

constexpr uint32_t kWidth  = 200u;
constexpr uint32_t kHeight = 60u;

// The row as it runs in `theme` (W5.4 review M3); false if it does not run there. A row set to a theme of its own runs once, in
// it; every other row runs in Light, Dark and High Contrast, where a focus change lands at once by rule (M6), and so does a
// Tree's or a Grid's selection (a selected row's system colours have no in-between, W5.4).
[[nodiscard]] inline bool RowInTheme(const Row& row, CatalogTheme theme, Row& themed) noexcept
{
    themed = row;
    if (row.theme != CatalogTheme::Light)
        return theme == CatalogTheme::Light;
    themed.theme = theme;
    if (theme == CatalogTheme::HighContrast &&
        (row.apply == &Focus || row.apply == &SelectTreeFirstRow || row.apply == &UnselectTreeFirstRow || row.apply == &SelectGridRow ||
         row.apply == &UnselectGridRow || row.apply == &PointMenuPopupRow || row.apply == &MoveMenuPopupKeys))
        themed.starts = 0u;
    // Every other color change lands there too (Detail::ColorsNeverMix), one landing per field. The Slider's thumb moves a size
    // there and no color, and the sort glyph is a whole picture that appears or goes.
    else if (theme == CatalogTheme::HighContrast && row.token == MotionToken::SpringMicro && ! row.landsInHighContrast && row.apply != &SortColumn)
    {
        themed.landings = row.starts;
        themed.starts   = 0u;
        // The MenuBar's item keeps its look when the hover ends: the bar has the focus.
        themed.releaseChangesHover = row.apply == &Press && row.make != &MakeCatalogMenuBar;
    }
    return true;
}

// One frame of the host at `clockMs`: the animation tick and the paint.
inline void Frame(Scene& scene, const char* what)
{
    scene.port->Frame(scene.clockMs, what);
}

// Frames at 60 Hz for `ms`: a settle with nothing counted.
inline void Settle(Scene& scene, uint64_t ms)
{
    for (uint64_t elapsed = 0u; elapsed < ms; elapsed += 16u)
    {
        scene.clockMs += 16u;
        Frame(scene, "W5.4 catalog settle frame");
    }
}

// The frame whose paint shows the loop's cells and asks for a tick, then the frame of that tick (which starts the loop).
inline void FramesThatStartTheLoop(Scene& scene)
{
    for (size_t frame = 0u; frame < 2u; ++frame)
    {
        scene.clockMs += 16u;
        Frame(scene, "W5.4 catalog loop start frame");
    }
}

inline void SetReducedMotion(Scene& scene, bool reduced, DxUi::MotionMode form = DxUi::MotionMode::Remove)
{
    scene.port->Controls().SetTheme(MakeCatalogTheme(scene.theme, reduced, form));
}

// The row's control on the scene's port (attached, its first frame not yet rendered), in the row's theme, at the catalog's
// bounds: rendered, prepared and settled.
inline void BuildOnPort(Scene& scene, const Row& row)
{
    scene.theme = row.theme;
    SetReducedMotion(scene, false);
    auto root     = std::make_unique<DxUi::Panel>();
    scene.control = row.make(*root);
    scene.control->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
    scene.centre = D2D1::Point2F(90.0f, 28.0f);
    scene.port->Controls().SetRoot(std::move(root));
    Frame(scene, "W5.4 catalog first frame"); // its tick is the new root's discovery tick
    row.prepare(scene);
    Settle(scene, 1'000u);
}

// What the rows did under the Reduce form, for the catalog's report.
struct ReduceTally final
{
    size_t fades      = 0u; // rows whose fade ran and landed at its settle time
    size_t lands      = 0u; // rows whose movement landed at once
    size_t rests      = 0u; // loops that never started
    size_t landByRule = 0u; // rows that land at once in every mode (High Contrast)
};
inline ReduceTally g_reduceTally{};

// One row under MotionMode::Reduce: what its change moves in place (a colour, an opacity) starts on its token and lands at its
// settle time, ticked until then and no more; what it moves in space lands at once, one landing per field and no tick; a loop
// never starts. Returns whether the row held.
inline bool RunRowUnderReduce(const Row& row, Scene& scene)
{
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    const auto require                        = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  row \"" << row.name << "\" under Reduce: " << what << '\n';
            held = false;
        }
    };
    const bool landsHere          = row.landsInHighContrast && scene.theme == CatalogTheme::HighContrast;
    const DxUi::MotionClass moved = landsHere ? DxUi::MotionClass::Spatial : DxUi::Detail::ClassOf(row.token);
    // High Contrast's checked colors land under the Reduce form too.
    const bool checkedFades  = row.checkedColorsFade && scene.theme != CatalogTheme::HighContrast;
    const size_t fades       = row.pageCrossFades || checkedFades ? 1u : moved == DxUi::MotionClass::Fade ? row.starts : 0u;
    const MotionToken token  = row.pageCrossFades ? MotionToken::CurveFade : checkedFades ? MotionToken::SpringMicro : row.token;
    const size_t landings    = row.starts == 0u ? row.landings : row.starts - fades;
    const auto restsUnticked = [&](const char* what)
    {
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.14 catalog frame at rest under Reduce");
        }
        require(DxUi::Detail::Work().frame.tickCalls == ticks, what);
    };

    SetReducedMotion(scene, true, DxUi::MotionMode::Reduce);
    Settle(scene, 1'000u);
    probe.Clear();
    row.apply(scene, true);
    require(probe.CountFor(*scene.control) == fades, "a fade starts, one per field; a movement and a loop make no start");
    if (! row.loops)
        require(probe.CountFor(*scene.control, true) == landings, "one landing per field that moves in space");
    if (fades == 0u)
    {
        restsUnticked("a movement that landed and a loop at rest ask for no tick");
        ++(row.starts == 0u ? g_reduceTally.landByRule : row.loops ? g_reduceTally.rests : g_reduceTally.lands);
    }
    else
    {
        uint64_t settleUs = 0u;
        for (size_t index = 0u; index < fades; ++index)
        {
            const DxUi::Detail::MotionProbe::Start* const start = NthStartFor(probe, *scene.control, index);
            require(start && start->scalar && start->token == token, "the fade runs on its own token");
            if (start && start->scalar)
                settleUs = (std::max)(settleUs, start->scalar->SettleUs());
        }
        const auto moving = [&]
        {
            for (size_t index = 0u; index < fades; ++index)
                if (const auto* const start = NthStartFor(probe, *scene.control, index); start && start->scalar && ! start->scalar->IsAtRest())
                    return true;
            return false;
        };
        uint64_t nowUs = 0u;
        size_t frames  = 0u;
        for (; moving() && frames < 200u; ++frames)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.14 catalog fade frame under Reduce");
            nowUs = DxUi::Detail::AnimationClockUs(scene.port->Controls().GetAnimationTickMs());
        }
        require(frames >= 2u && ! moving(), "the fade spans frames and lands");
        require(nowUs >= settleUs && nowUs < settleUs + 17'000u, "it lands at its settle time");
        restsUnticked("no tick once the last fade has landed");
        ++g_reduceTally.fades;
    }
    row.apply(scene, false);
    Settle(scene, 1'000u);
    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// One row at every FX11 rate and under reduced motion that removes every motion; returns whether the row held.
inline bool RunRowWithMotionAndRemoved(const Row& row, Scene& scene)
{
    namespace Fx11 = PerformanceFixtures::Fx11;
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* const previous = DxUi::Detail::InstallMotionProbe(&probe);
    bool held                                 = true;
    const auto require                        = [&](bool condition, const char* what)
    {
        if (! condition)
        {
            std::cout << "  row \"" << row.name << "\": " << what << '\n';
            held = false;
        }
    };

    if (row.starts == 0u)
    {
        // A change that lands at once by rule (focus in High Contrast): one landing, no start and no tick, both ways.
        for (const bool on : {true, false})
        {
            const size_t starts   = on ? 0u : row.releaseStarts;
            const size_t landings = row.landings + (! on && row.releaseChangesHover && scene.port->ReleaseEndsHover() ? 1u : 0u);
            probe.Clear();
            row.apply(scene, on);
            const size_t started = probe.CountFor(*scene.control);
            const size_t landed  = probe.CountFor(*scene.control, true);
            if (started != starts || landed != landings)
                std::cout << "  row \"" << row.name << (on ? "\" on: " : "\" off: ") << started << " starts, not " << starts << "; " << landed
                          << " landings, not " << landings << '\n';
            require(started == starts, "lands at once by rule: no start, but the travels a release starts");
            require(landed == landings, "lands at once by rule: one landing per field, or one for the change");
            if (starts != 0u)
                Settle(scene, 1'000u);
            const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
            for (size_t step = 0u; step < 10u; ++step)
            {
                scene.clockMs += 16u;
                Frame(scene, "W5.4 catalog landing frame");
            }
            require(DxUi::Detail::Work().frame.tickCalls == ticks, "lands at once by rule: 0 ticks");
        }
        std::cout << "  " << row.name << ": lands at once by rule\n";
        DxUi::Detail::InstallMotionProbe(previous);
        return held;
    }

#if _ITERATOR_DEBUG_LEVEL == 0 && ! defined(__SANITIZE_ADDRESS__)
    constexpr bool kLibraryAddsNoProxies = true;
#else
    constexpr bool kLibraryAddsNoProxies = false;
#endif
    if (row.loops)
    {
        // A loop (W5.4: the ProgressBar sweep's check, TestProgressBarSweepLoop, on a catalog row): one start under curve.loop;
        // at every frame of each FX11 rate its phase is the clock's alone (the time since its start over the loop, whole loops
        // dropped); a stepped loop is ticked once per step; its frames allocate nothing; once nothing shows it, it stops, the
        // control releases its block and is ticked no more; under reduced motion it never starts.
        const uint64_t loopUs = DxUi::Detail::GetMotionSpec(row.token).durationUs;
        row.apply(scene, true);
        Settle(scene, 500u);
        row.apply(scene, false);
        Settle(scene, 100u);
        size_t allocated = 0u;
        for (const unsigned rate : Fx11::kRates)
        {
            probe.Clear();
            row.apply(scene, true);
            const DxUi::Detail::MotionProbe::Start* const started = probe.FirstFor(*scene.control);
            require(probe.CountFor(*scene.control) == row.starts, "the loop makes exactly the row's starts on the control");
            require(started && started->token == row.token, "under the row's token");
            require(started && started->scalar, "of an animated scalar");
            if (! started || ! started->scalar)
                break;
            const uint64_t startUs = started->nowUs;
            const uint64_t startMs = scene.clockMs;
            const uint64_t ticks   = DxUi::Detail::Work().frame.tickCalls;
            float worst            = 0.0f;
            size_t frames          = 0u;
            // Frames of the rate over 2.1 s, past one whole loop (its wrap included).
            for (size_t step = 1u; Fx11::FrameTimeMs(rate, step) <= 2'100u; ++step)
            {
                scene.clockMs = startMs + Fx11::FrameTimeMs(rate, step);
                scene.port->BeginCounting();
                Frame(scene, "W5.4 catalog loop frame");
                allocated += scene.port->EndCounting();
                const uint64_t nowUs = DxUi::Detail::AnimationClockUs(scene.port->Controls().GetAnimationTickMs());
                const float expected = static_cast<float>((nowUs - startUs) % loopUs) / static_cast<float>(loopUs);
                const float value    = started->scalar ? started->scalar->Sample(nowUs).value : -1.0f;
                const float phase    = value - std::floor(value);
                worst                = (std::max)(worst, (std::min)(std::fabs(phase - expected), 1.0f - std::fabs(phase - expected)));
                ++frames;
            }
            const uint64_t ticked = DxUi::Detail::Work().frame.tickCalls - ticks;
            require(started->scalar && ! started->scalar->IsAtRest(), "the loop keeps running while it shows (it never lands)");
            require(frames >= 2u, "the loop spans frames");
            require(worst <= 1e-4f, "every frame's phase is the clock's alone, whatever the rate");
            // 2.1 s of a loop in `loopSteps` steps crosses at most loopSteps * 2.1 / 2 + 1 step instants.
            if (row.loopSteps != 0u)
                require(ticked <= (row.loopSteps * 2'100'000u) / loopUs + 2u, "a stepped loop is ticked once per step, not on the frames between");
            std::cout << "  " << row.name << " @" << rate << " Hz: " << frames << " frames, " << ticked << " ticks, |phase - clock| <= " << worst << '\n';

            row.apply(scene, false);
            require(started->scalar == nullptr, "M4: the control releases its motion block once nothing shows the loop");
            const uint64_t stoppedTicks = DxUi::Detail::Work().frame.tickCalls;
            for (size_t step = 0u; step < 10u; ++step)
            {
                scene.clockMs += 16u;
                Frame(scene, "W5.4 catalog loop stopped frame");
            }
            require(DxUi::Detail::Work().frame.tickCalls == stoppedTicks, "0 ticks once nothing shows the loop");
            Settle(scene, 100u);
        }
        if (row.paintConstructsStandardContainers && ! kLibraryAddsNoProxies)
            std::cout << "  " << row.name << ": allocation clause not checked here (checked-iterator proxies of the paint's containers), counted " << allocated
                      << '\n';
        else
            require(! scene.port->CountsAllocations() || allocated == 0u, "0 allocations over the loop's frames");

        // Reduced motion: the loop never starts and nothing ticks.
        SetReducedMotion(scene, true);
        Settle(scene, 100u);
        probe.Clear();
        row.apply(scene, true);
        require(probe.CountFor(*scene.control) == 0u, "reduced motion: no start");
        const uint64_t reducedTicks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.4 catalog reduced frame");
        }
        require(DxUi::Detail::Work().frame.tickCalls == reducedTicks, "reduced motion: 0 ticks");
        row.apply(scene, false);
        DxUi::Detail::InstallMotionProbe(previous);
        return held;
    }

    // Warm: the change and its return once, each left to land (the block, the keyed brushes of both ends).
    row.apply(scene, true);
    Settle(scene, 1'000u);
    row.apply(scene, false);
    Settle(scene, 1'000u);

    size_t allocated = 0u;
    for (const unsigned rate : Fx11::kRates)
    {
        probe.Clear();
        row.apply(scene, true);
        const size_t starts                                   = probe.CountFor(*scene.control);
        const DxUi::Detail::MotionProbe::Start* const started = NthStartFor(probe, *scene.control, row.followedStart);
        require(starts == row.starts, "the change makes exactly the row's starts on the control (one per field it moves)");
        require(started && started->token == row.token, "under the row's token");
        require(started && started->scalar, "of an animated scalar");
        if (! started || ! started->scalar)
            break;
        // The reference: the token's motion from the same value at the same instant. It shares the spring code with the field,
        // so this proves that the field is sampled from the host's clock (not integrated per tick), not the spring maths, which
        // the motion core's own tests prove (W5.1).
        DxUi::Detail::MotionValue reference(started->scalar->Sample(started->nowUs).value, row.token);
        reference.Retarget(started->scalar->Target(), started->nowUs, DxUi::MotionPolicy{false});
        // The field lives in the control's motion block, which the control releases once every field has landed (W5.4); the
        // probe then forgets it (started->scalar becomes null), so the field is read only while it exists.
        const auto moving = [&]() noexcept { return started->scalar && ! started->scalar->IsAtRest(); };

        const uint64_t startMs = scene.clockMs;
        float worst            = 0.0f;
        size_t frames          = 0u;
        for (size_t step = 1u; moving() && step < 4u * Fx11::WindowSteps(rate); ++step)
        {
            scene.clockMs = startMs + Fx11::FrameTimeMs(rate, step);
            scene.port->BeginCounting();
            Frame(scene, "W5.4 catalog frame");
            const size_t frameAllocated = scene.port->EndCounting();
            allocated += row.firstFrameShowsPopup && step == 1u ? 0u : frameAllocated;
            // The field is sampled on the host's animation clock (the view's, which need not equal the application's).
            const uint64_t nowUs = DxUi::Detail::AnimationClockUs(scene.port->Controls().GetAnimationTickMs());
            const float value    = started->scalar ? started->scalar->Sample(nowUs).value : reference.Target();
            worst                = (std::max)(worst, std::fabs(value - reference.SampleAt(nowUs).value));
            ++frames;
        }
        require(! moving() && (! started->scalar || started->scalar->Target() == reference.Target()), "the field lands on its target");
        // A row that follows a later start: the fields that started before it may land after it; the frames go on until they have.
        const DxUi::Detail::MotionProbe::Start* const firstStarted = NthStartFor(probe, *scene.control, 0u);
        for (size_t step = 0u; row.followedStart != 0u && firstStarted && firstStarted->scalar && step < 4u * Fx11::WindowSteps(rate); ++step)
        {
            scene.clockMs += Fx11::FrameTimeMs(rate, 1u);
            Frame(scene, "W5.4 catalog frame of the fields started before the row's");
        }
        require(started->scalar == nullptr, "M4: the control releases its motion block once every field has landed");
        require(probe.count <= DxUi::Detail::MotionProbe::kCapacity, "the probe kept every record (count <= capacity)");
        require(frames >= 2u, "the motion spans frames");
        require(worst <= 1e-5f, "G14: every frame is where the token puts it, whatever the rate");

        // Settled: nothing ticks it any more.
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t step = 0u; step < 10u; ++step)
        {
            scene.clockMs += 16u;
            Frame(scene, "W5.4 catalog rest frame");
        }
        require(DxUi::Detail::Work().frame.tickCalls == ticks, "0 ticks once the motion has landed");
        std::cout << "  " << row.name << " @" << rate << " Hz: " << frames << " frames, |field - token| <= " << worst << '\n';

        row.apply(scene, false);
        Settle(scene, 1'000u);
    }
    if (row.paintConstructsStandardContainers && ! kLibraryAddsNoProxies)
        std::cout << "  " << row.name << ": allocation clause not checked here (checked-iterator proxies of the paint's containers), counted " << allocated
                  << '\n';
    else
        require(! scene.port->CountsAllocations() || allocated == 0u, "0 allocations over the row's frames");

    // Reduced motion: the change lands at once, with no start and no tick.
    SetReducedMotion(scene, true);
    Settle(scene, 100u);
    probe.Clear();
    row.apply(scene, true);
    require(probe.CountFor(*scene.control) == 0u, "reduced motion: no start");
    require(probe.CountFor(*scene.control, true) == row.starts, "reduced motion: one landing per field the change moves");
    const uint64_t reducedTicks = DxUi::Detail::Work().frame.tickCalls;
    for (size_t step = 0u; step < 10u; ++step)
    {
        scene.clockMs += 16u;
        Frame(scene, "W5.4 catalog reduced frame");
    }
    require(DxUi::Detail::Work().frame.tickCalls == reducedTicks, "reduced motion: 0 ticks");
    row.apply(scene, false);

    DxUi::Detail::InstallMotionProbe(previous);
    return held;
}

// One row in every mode: with motion, with it removed and reduced to its fades.
inline bool RunRow(const Row& row, Scene& scene)
{
    const bool held = RunRowWithMotionAndRemoved(row, scene);
    return RunRowUnderReduce(row, scene) && held;
}
} // namespace ControlMotionCatalog
