// Consumer compile fixture for API revision 6. No private headers or test flags.
// Revision 6 is unreleased: each of its source breaks adds one numbered section below, in the order of the list in
// docs/upgrade.md ("API 6") and Specs/Build/Build_ToolchainAndConsumption.md, and the fixture is frozen at release.
// Each section asserts the new surface and that the revision-5 form it replaces no longer compiles.
#include <DxUi/DxUi.h>
#include <DxUi/Embedded.h>
#include <DxUi/MarkdownSyntax.h>

#include <concepts>
#include <cstdint>
#include <iterator>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// 1. Embedded animation request (W3.5): GetAnimationRequest and AdvanceAnimation return an EmbeddedAnimationRequest on the
// application's own clock; NeedsAnimation() and the bool AdvanceAnimation are gone.
namespace Revision6AnimationRequest
{
static_assert(DXUI_HAS_EMBEDDED_ANIMATION_REQUEST == 1);
static_assert(std::is_same_v<decltype(&DxUi::EmbeddedHost::GetAnimationRequest), DxUi::EmbeddedAnimationRequest (DxUi::EmbeddedHost::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::EmbeddedHost::AdvanceAnimation), DxUi::EmbeddedAnimationRequest (DxUi::EmbeddedHost::*)(uint64_t) noexcept>);
static_assert(std::is_same_v<decltype(DxUi::EmbeddedAnimationRequest{}.kind), DxUi::EmbeddedAnimationRequest::Kind>);
static_assert(std::is_same_v<decltype(DxUi::EmbeddedAnimationRequest{}.dueTickMs), uint64_t>);
static_assert(DxUi::EmbeddedAnimationRequest{}.kind == DxUi::EmbeddedAnimationRequest::Kind::None);
// The application's clock, required at Attach: the clock it passes to AdvanceAnimation, read where a stamp is taken.
static_assert(DXUI_HAS_EMBEDDED_APPLICATION_CLOCK == 1);
static_assert(std::is_same_v<decltype(DxUi::EmbeddedCallbacks{}.nowTickMs), uint64_t (*)(void*) noexcept>);
[[maybe_unused]] inline constexpr DxUi::EmbeddedCallbacks kCallbacks{.context = nullptr, .requestPreparation = nullptr, .nowTickMs = nullptr};

template <class Host>
concept HasNeedsAnimation = requires(const Host& host) { host.NeedsAnimation(); };
template <class Host>
concept AdvanceReturnsBool = requires(Host& host) {
    { host.AdvanceAnimation(uint64_t{}) } -> std::convertible_to<bool>;
};
static_assert(! HasNeedsAnimation<DxUi::EmbeddedHost>);
static_assert(! AdvanceReturnsBool<DxUi::EmbeddedHost>);

// The smallest correct loop of an application that sleeps until the request (docs/hosting.md): returns how long to sleep,
// in milliseconds of the clock passed to AdvanceAnimation, or UINT64_MAX to sleep until the next requestPreparation.
inline uint64_t AdvanceAndPlanSleep(DxUi::EmbeddedHost& view, uint64_t nowTickMs, uint64_t frameMs) noexcept
{
    DxUi::EmbeddedAnimationRequest request = view.GetAnimationRequest();
    if (request.kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous ||
        (request.kind == DxUi::EmbeddedAnimationRequest::Kind::Deadline && request.dueTickMs <= nowTickMs))
        request = view.AdvanceAnimation(nowTickMs);
    switch (request.kind)
    {
        case DxUi::EmbeddedAnimationRequest::Kind::None: return UINT64_MAX;
        case DxUi::EmbeddedAnimationRequest::Kind::Continuous: return frameMs;
        case DxUi::EmbeddedAnimationRequest::Kind::Deadline: return request.dueTickMs > nowTickMs ? request.dueTickMs - nowTickMs : 0u;
    }
    return UINT64_MAX;
}
} // namespace Revision6AnimationRequest

// 2. One user-settings call (W3.5): ControlHost::RefreshUserSettings re-reads every user setting a host keeps; the
// per-setting refresh calls of earlier development builds are not public.
namespace Revision6UserSettings
{
static_assert(std::is_same_v<decltype(&DxUi::ControlHost::RefreshUserSettings), void (DxUi::ControlHost::*)() noexcept>);
template <class Host>
concept HasPublicPerSettingRefresh = requires(Host& host) { host.RefreshCaretBlinkSettings(); } || requires(Host& host) { host.RefreshTooltipHoverTime(); };
static_assert(! HasPublicPerSettingRefresh<DxUi::ControlHost>);
} // namespace Revision6UserSettings
// 3. Markdown syntax records read on demand (W7.1): a parse's source is a TextSequence and its records are RecordSequence
// values computed on read; inline and footnote strings are views borrowed from the parse; FootnoteReferenceFor returns an
// optional; the one-argument Slice is replaced by SliceInBlock(range) and Slice(range, buffer).
namespace Revision6MarkdownRecords
{
using namespace DxUi::RichText;
static_assert(DXUI_HAS_BLOCK_SHARED_SEMANTICS == 1);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Source()), TextSequence>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Blocks()), RecordSequence<MarkdownBlock>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Nodes()), RecordSequence<MarkdownNode>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().EmptyLines()), RecordSequence<MarkdownEmptyLine>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Lexemes()), RecordSequence<MarkdownLexeme>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Inlines()), RecordSequence<MarkdownInline>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Diagnostics()), RecordSequence<MarkdownDiagnostic>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().Footnotes()), RecordSequence<MarkdownFootnote>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().FootnoteReferences()), RecordSequence<MarkdownFootnoteReference>>);
static_assert(std::is_same_v<decltype(std::declval<const MarkdownSyntax&>().FootnoteReferenceFor(0u)), std::optional<MarkdownFootnoteReference>>);
static_assert(std::is_same_v<decltype(MarkdownNode{}.lines), RecordSequence<MarkdownContentLine>>);
static_assert(std::is_same_v<decltype(MarkdownInline{}.value), std::wstring_view> &&
              std::is_same_v<decltype(MarkdownInline{}.destination), std::wstring_view> && std::is_same_v<decltype(MarkdownInline{}.title), std::wstring_view>);
static_assert(std::is_same_v<decltype(MarkdownInline{}.filteredHtmlOpeners), RecordSequence<std::size_t>>);
static_assert(std::is_same_v<decltype(MarkdownFootnote{}.label), std::wstring_view> &&
              std::is_same_v<decltype(MarkdownFootnote{}.references), RecordSequence<std::size_t>>);
static_assert(std::is_same_v<decltype(&MarkdownSyntax::SliceInBlock), std::wstring_view (MarkdownSyntax::*)(MarkdownRange) const>);
static_assert(std::is_same_v<decltype(&MarkdownSyntax::Slice), std::wstring_view (MarkdownSyntax::*)(MarkdownRange, std::wstring&) const>);
static_assert(std::random_access_iterator<RecordSequence<MarkdownNode>::iterator> && std::ranges::borrowed_range<RecordSequence<MarkdownNode>>);

// The revision-5 forms no longer compile.
template <class Syntax>
concept SourceIsView = requires(const Syntax& syntax) { std::wstring_view(syntax.Source()); } || requires(const Syntax& syntax) { syntax.Source().substr(0u); };
template <class Syntax>
concept NodesBindToVector = requires(const Syntax& syntax) { [](const std::vector<MarkdownNode>&) {}(syntax.Nodes()); };
template <class Syntax>
concept SlicesWithOneArgument = requires(const Syntax& syntax) { syntax.Slice(MarkdownRange{}); };
template <class Syntax>
concept FootnoteReferenceIsPointer = requires(const Syntax& syntax) {
    { syntax.FootnoteReferenceFor(0u) } -> std::convertible_to<const MarkdownFootnoteReference*>;
};
template <class Sequence>
concept RecordAddressable = requires(const Sequence& records) { &records[0u]; };
static_assert(! SourceIsView<MarkdownSyntax>);
static_assert(! NodesBindToVector<MarkdownSyntax>);
static_assert(! SlicesWithOneArgument<MarkdownSyntax>);
static_assert(! FootnoteReferenceIsPointer<MarkdownSyntax>);
static_assert(! RecordAddressable<RecordSequence<MarkdownNode>>);
// A sequence returns each record as exactly T, by value: the address of an element read by index does not compile (a
// prvalue). The address of a range-for element compiles but is valid only inside that iteration: keep a copy or the index
// (docs/upgrade.md).
static_assert(std::is_same_v<std::ranges::range_reference_t<RecordSequence<MarkdownNode>>, MarkdownNode> &&
              std::is_same_v<decltype(std::declval<const RecordSequence<MarkdownNode>&>()[0u]), MarkdownNode>);
inline std::vector<MarkdownNode> KeepFencedCode(const MarkdownSyntax& syntax)
{
    std::vector<MarkdownNode> kept;
    for (const auto& node : syntax.Nodes())
        if (node.block.kind == MarkdownBlockKind::FencedCode)
            kept.push_back(node); // a copy, where revision 5 kept &node
    return kept;
}

// The smallest revision-6 reader: the document's top-level headings, by value, and the source of each one's content.
inline std::size_t CountHeadingUnits(const MarkdownSyntax& syntax)
{
    const auto nodes = syntax.Nodes();
    std::size_t units{};
    for (auto child = nodes[0u].firstChild; child != MarkdownNoNode; child = nodes[child].nextSibling)
        if (const auto& node = nodes[child]; node.block.kind == MarkdownBlockKind::AtxHeading)
            units += syntax.SliceInBlock(node.block.content).size();
    return units;
}
} // namespace Revision6MarkdownRecords
// 4. Semantic document records and display map read on demand (W7.1): a semantic publication's records are RecordSequence
// values computed on read; element and heading strings are views borrowed from the publication; Map() is a
// SemanticDisplayMap whose display text is a TextSequence and whose spans are a sequence.
namespace Revision6SemanticRecords
{
using namespace DxUi::RichText;
using Document = SemanticDocument;
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Elements()), RecordSequence<SemanticElement>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Paragraphs()), RecordSequence<SemanticParagraph>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Headings()), RecordSequence<SemanticHeading>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Navigation()), RecordSequence<SemanticNavigation>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Diagnostics()), RecordSequence<SemanticDiagnostic>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Runs()), RecordSequence<StyleRun>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().SourceRuns()), RecordSequence<StyleRun>>);
static_assert(std::is_same_v<decltype(std::declval<const Document&>().Map()), const SemanticDisplayMap&>);
static_assert(std::is_same_v<decltype(SemanticElement{}.name), std::wstring_view> &&
              std::is_same_v<decltype(SemanticElement{}.destination), std::wstring_view> &&
              std::is_same_v<decltype(SemanticElement{}.title), std::wstring_view>);
static_assert(std::is_same_v<decltype(SemanticHeading{}.name), std::wstring_view> && std::is_same_v<decltype(SemanticHeading{}.slug), std::wstring_view>);
static_assert(std::is_aggregate_v<SemanticElement> && std::is_aggregate_v<SemanticHeading>);
static_assert(std::is_same_v<decltype(std::declval<const SemanticDisplayMap&>().Display()), TextSequence>);
static_assert(std::is_same_v<decltype(std::declval<const SemanticDisplayMap&>().Spans()), RecordSequence<DisplaySpan>>);
static_assert(std::is_same_v<decltype(&SemanticDisplayMap::SourceLength), std::size_t (SemanticDisplayMap::*)() const noexcept> &&
              std::is_same_v<decltype(&SemanticDisplayMap::DisplayLength), std::size_t (SemanticDisplayMap::*)() const noexcept> &&
              std::is_same_v<decltype(&SemanticDisplayMap::DisplayUnitAt), wchar_t (SemanticDisplayMap::*)(std::size_t) const noexcept>);
static_assert(std::is_same_v<decltype(&SemanticDisplayMap::DisplayText), std::wstring_view (SemanticDisplayMap::*)(MarkdownRange, std::wstring&) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::TryDisplayText),
                             SourceResult (SemanticDisplayMap::*)(MarkdownRange, std::wstring&, std::wstring_view&) const>);
// The coordinate queries keep SourceDisplayMap's signatures.
static_assert(std::is_same_v<decltype(&SemanticDisplayMap::ToDisplay), std::size_t (SemanticDisplayMap::*)(std::size_t, MappingAffinity) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::ToSource), std::size_t (SemanticDisplayMap::*)(std::size_t, MappingAffinity) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::DisplayRanges), std::vector<MarkdownRange> (SemanticDisplayMap::*)(MarkdownRange) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::SourceRanges), std::vector<MarkdownRange> (SemanticDisplayMap::*)(MarkdownRange) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::SnapDisplayBoundary), std::size_t (SemanticDisplayMap::*)(std::size_t, MappingAffinity) const> &&
              std::is_same_v<decltype(&SemanticDisplayMap::TryToDisplay),
                             SourceResult (SemanticDisplayMap::*)(std::size_t, MappingAffinity, std::size_t&) const noexcept>);
// The standalone map is unchanged.
static_assert(std::is_same_v<decltype(std::declval<const SourceDisplayMap&>().Display()), std::wstring_view> &&
              std::is_same_v<decltype(std::declval<const SourceDisplayMap&>().Spans()), std::span<const DisplaySpan>>);

// The revision-5 forms no longer compile.
template <class D>
concept ElementsAreSpan = requires(const D& document) { [](std::span<const SemanticElement>) {}(document.Elements()); };
template <class D>
concept MapIsSourceDisplayMap = requires(const D& document) { [](const SourceDisplayMap&) {}(document.Map()); };
template <class D>
concept MapHasSource = requires(const D& document) { document.Map().Source(); };
template <class D>
concept DisplayIsView =
    requires(const D& document) { std::wstring_view(document.Map().Display()); } || requires(const D& document) { document.Map().Display().substr(0u); };
template <class D>
concept SpansAreSpan = requires(const D& document) { [](std::span<const DisplaySpan>) {}(document.Map().Spans()); };
template <class D>
concept NameIsOwned = requires(const D& document) { [](const std::wstring&) {}(document.Elements()[0u].name); };
static_assert(! ElementsAreSpan<Document> && ! MapIsSourceDisplayMap<Document> && ! MapHasSource<Document> && ! DisplayIsView<Document> &&
              ! SpansAreSpan<Document> && ! NameIsOwned<Document>);
template <class Sequence>
concept RecordAddressable = requires(const Sequence& records) { &records[0u]; } || requires(const Sequence& records) { &records.front(); };
static_assert(! RecordAddressable<RecordSequence<SemanticElement>> && ! RecordAddressable<RecordSequence<SemanticHeading>> &&
              ! RecordAddressable<RecordSequence<DisplaySpan>>);
static_assert(std::is_same_v<std::ranges::range_reference_t<RecordSequence<SemanticElement>>, SemanticElement>);

// The smallest revision-6 reader: each link's destination, kept as an owned string, and the display text it covers.
inline std::vector<std::pair<std::wstring, std::wstring>> Links(const SemanticDocument& document)
{
    std::vector<std::pair<std::wstring, std::wstring>> links;
    std::wstring buffer;
    for (const auto& element : document.Elements())
        if (element.role == SemanticRole::Link)
            links.emplace_back(std::wstring(element.destination), std::wstring(document.Map().DisplayText(element.display, buffer)));
    return links;
}
} // namespace Revision6SemanticRecords
// 5. Pointer identity in embedded dispatch (W5.8): PointerEvent::pointer is a PointerDetails (device, contact id, pen
// pressure and tilt, confidence, barrel, inverted), the shape controls read from ControlHost::GetPointerDetails in both
// hosts; PointerEvent::device is gone.
namespace Revision6PointerDetails
{
static_assert(DXUI_HAS_POINTER_DETAILS == 1);
static_assert(std::is_same_v<decltype(DxUi::PointerEvent{}.pointer), DxUi::PointerDetails>);
static_assert(std::is_same_v<decltype(DxUi::PointerDetails{}.device), DxUi::PointerDevice> && std::is_same_v<decltype(DxUi::PointerDetails{}.id), uint32_t> &&
              std::is_same_v<decltype(DxUi::PointerDetails{}.pressure), float> && std::is_same_v<decltype(DxUi::PointerDetails{}.tiltXDegrees), float> &&
              std::is_same_v<decltype(DxUi::PointerDetails{}.tiltYDegrees), float> && std::is_same_v<decltype(DxUi::PointerDetails{}.confident), bool> &&
              std::is_same_v<decltype(DxUi::PointerDetails{}.barrel), bool> && std::is_same_v<decltype(DxUi::PointerDetails{}.inverted), bool>);
static_assert(DxUi::PointerDetails{}.device == DxUi::PointerDevice::Mouse && DxUi::PointerDetails{}.id == 0u && DxUi::PointerDetails{}.confident);
static_assert(std::is_same_v<decltype(&DxUi::ControlHost::GetPointerDetails), const DxUi::PointerDetails& (DxUi::ControlHost::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::ControlHost::GetPointerDevice), DxUi::PointerDevice (DxUi::ControlHost::*)() const noexcept>);
// The revision-5 form no longer compiles.
template <class Event>
concept HasDeviceMember = requires(Event& event) { event.device; };
static_assert(! HasDeviceMember<DxUi::PointerEvent>);

// The smallest revision-6 dispatch of one pen contact: its id, pressure and tilt reach the control that handles it.
inline bool DispatchPen(DxUi::EmbeddedHost& view, float x, float y, uint32_t pointerId, uint32_t pressure1024)
{
    DxUi::PointerEvent event{DxUi::PointerAction::Down, x, y};
    event.pointer = DxUi::PointerDetails{.device = DxUi::PointerDevice::Pen, .id = pointerId, .pressure = static_cast<float>(pressure1024) / 1024.0f};
    return view.DispatchPointer(event);
}
} // namespace Revision6PointerDetails
// Additive in revision 6, no source break (and so no number in the list above): the painted extent (W4.10). A control
// outside the library declares how far its Paint draws outside its bounds, so a host repaints only its region and may skip
// it when it lies outside the area being painted. Revision-5 controls compile unchanged and stay undeclared.
namespace Revision6PaintedExtent
{
static_assert(DXUI_HAS_PAINT_OVERHANG == 1);
static_assert(std::is_same_v<decltype(DxUi::PaintOverhang{}.left), float> && std::is_same_v<decltype(DxUi::PaintOverhang{}.bottom), float>);

class Gauge final : public DxUi::Control
{
public:
    Gauge()
    {
        DeclarePaintOverhang();
    }
    void Paint(DxUi::ControlHost&) const override
    {
    }

protected:
    [[nodiscard]] DxUi::PaintOverhang GetPaintOverhang(const DxUi::ControlHost&) const noexcept override
    {
        return {4.0f, 4.0f, 4.0f, 4.0f};
    }
};
static_assert(std::is_base_of_v<DxUi::Control, Gauge>);

// A revision-5 control that does not declare still compiles: it is repainted with the whole view, as before.
class Revision5Control final : public DxUi::Control
{
public:
    void Paint(DxUi::ControlHost&) const override
    {
    }
};
static_assert(std::is_base_of_v<DxUi::Control, Revision5Control>);
} // namespace Revision6PaintedExtent
// Additive in revision 6, no source break: the borrowed scheduler (W10.2). An application that owns a thread pool lends it to
// a host exactly as it lends the device; without one, preparation stays on the owner thread as before.
namespace Revision6BorrowedScheduler
{
static_assert(DXUI_HAS_WORK_SCHEDULER == 1);

class InlineScheduler final : public DxUi::IWorkScheduler
{
public:
    [[nodiscard]] HRESULT Submit(std::shared_ptr<DxUi::WorkItem> item) noexcept override
    {
        item->Execute();  // any thread
        item->Complete(); // the host's owner thread, exactly once
        return S_OK;
    }
};
inline void Lend(DxUi::ControlHost& host)
{
    host.SetWorkScheduler(std::make_shared<InlineScheduler>());
    static_cast<void>(host.GetWorkScheduler());
    host.SetWorkScheduler(nullptr);
}
static_assert(std::is_abstract_v<DxUi::WorkItem> && std::is_abstract_v<DxUi::IWorkScheduler>);
} // namespace Revision6BorrowedScheduler
// Additive in revision 6, no source break: motion, scrolling and asynchronous rows (W5.3, W5.5, W5.6, W5.7, W5.13, W10.3).
// Render effects on every control, the paint scale, the StackPanel glide, the pointer sample time, the page snapshot
// statistic, the edge fade and the Grid's asynchronous rows. Revision-5 code compiles unchanged and never meets them.
namespace Revision6MotionAndAsyncRows
{
static_assert(DXUI_HAS_RENDER_EFFECTS == 1);
static_assert(std::is_same_v<std::underlying_type_t<DxUi::PropertyMotion>, uint8_t>);
static_assert(DxUi::PropertyMotion{} == DxUi::PropertyMotion::Immediate);
static_assert(DxUi::PropertyMotion::SpringMicro != DxUi::PropertyMotion::Immediate && DxUi::PropertyMotion::SpringControl != DxUi::PropertyMotion::Immediate &&
              DxUi::PropertyMotion::SpringSpatial != DxUi::PropertyMotion::Immediate && DxUi::PropertyMotion::CurveFade != DxUi::PropertyMotion::Immediate &&
              DxUi::PropertyMotion::CurvePage != DxUi::PropertyMotion::Immediate);
static_assert(std::is_same_v<decltype(&DxUi::Control::SetRenderTransform), void (DxUi::Control::*)(const D2D1_MATRIX_3X2_F&, DxUi::PropertyMotion) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Control::GetRenderTransform), D2D1_MATRIX_3X2_F (DxUi::Control::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Control::SetOpacity), void (DxUi::Control::*)(float, DxUi::PropertyMotion) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Control::GetOpacity), float (DxUi::Control::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Control::ClearClip), void (DxUi::Control::*)() noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Control::GetClip), std::optional<D2D1_ROUNDED_RECT> (DxUi::Control::*)() const noexcept>);
// A braced SetClip is the rectangle; a D2D1_ROUNDED_RECT takes the rounded overload.
inline void ClipCard(DxUi::Control& card)
{
    card.SetClip({0.0f, 0.0f, 240.0f, 160.0f});
    card.SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 240.0f, 160.0f), 12.0f, 12.0f), DxUi::PropertyMotion::SpringControl);
    card.SetOpacity(0.5f, DxUi::PropertyMotion::CurveFade);
    card.ClearClip();
}

static_assert(std::is_same_v<decltype(&DxUi::ControlHost::GetPaintScale), float (DxUi::ControlHost::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::StackPanel::SetLayoutTransitionEnabled), void (DxUi::StackPanel::*)(bool) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::StackPanel::IsLayoutTransitionEnabled), bool (DxUi::StackPanel::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::FlexPanel::SetLayoutTransitionEnabled), void (DxUi::FlexPanel::*)(bool) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::FlexPanel::IsLayoutTransitionEnabled), bool (DxUi::FlexPanel::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::FormPanel::SetLayoutTransitionEnabled), void (DxUi::FormPanel::*)(bool) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::FormPanel::IsLayoutTransitionEnabled), bool (DxUi::FormPanel::*)() const noexcept>);
static_assert(std::is_same_v<decltype(DxUi::PointerDetails{}.timeUs), uint64_t> && DxUi::PointerDetails{}.timeUs == 0u);
static_assert(DXUI_HAS_PAGE_SNAPSHOT_STATISTICS == 1);
static_assert(std::is_same_v<decltype(DxUi::EmbeddedStatistics{}.pageSnapshotBytes), uint64_t>);
static_assert(std::is_same_v<decltype(DxUi::ThemePalette{}.scrollEdgeFadeDip), float>);
static_assert(DXUI_HAS_MOTION_MODES == 1);
static_assert(std::is_same_v<decltype(DxUi::ThemePalette{}.reducedMotionForm), DxUi::MotionMode>);
static_assert(std::is_same_v<decltype(DxUi::MotionPolicy{}.reducedForm), DxUi::MotionMode> && DxUi::MotionPolicy{true}.reducedForm == DxUi::MotionMode::Remove);
static_assert(std::is_same_v<decltype(&DxUi::MotionPolicy::Allows), bool (DxUi::MotionPolicy::*)(DxUi::MotionClass) const noexcept>);
static_assert(std::is_same_v<decltype(DxUi::GridVisibleWorkMetrics{}.verticalScrollOffsetDip), double> &&
              std::is_same_v<decltype(DxUi::GridVisibleWorkMetrics{}.visiblePendingCellCount), uint64_t>);

static_assert(DXUI_HAS_ASYNC_MODELS == 1);
static_assert(std::is_same_v<std::underlying_type_t<DxUi::ModelRowState>, uint8_t> && DxUi::ModelRowState{} == DxUi::ModelRowState::Ready);
static_assert(DxUi::ModelRowRun{}.state == DxUi::ModelRowState::Ready && DxUi::ModelRowRun{}.count == 0u);
static_assert(std::is_abstract_v<DxUi::IGridRowAvailability>);
static_assert(
    std::is_same_v<decltype(&DxUi::IGridRowAvailability::GetRowRun), DxUi::ModelRowRun (DxUi::IGridRowAvailability::*)(size_t, size_t) const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::IGridRowAvailability::RequestRows), void (DxUi::IGridRowAvailability::*)(size_t, size_t, uint64_t) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Grid::NotifyRowStatesChanged), bool (DxUi::Grid::*)(size_t, size_t, uint64_t) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Grid::GetRowRequestGeneration), uint64_t (DxUi::Grid::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Grid::SetPendingStateText), void (DxUi::Grid::*)(std::wstring)>);
static_assert(std::is_same_v<decltype(&DxUi::Grid::SetFailedStateText), void (DxUi::Grid::*)(std::wstring)>);

// The smallest availability: every row pending until the application's loader answers through NotifyRowStatesChanged.
class PendingRows final : public DxUi::IGridRowAvailability
{
public:
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t, size_t maxCount) const noexcept override
    {
        return {DxUi::ModelRowState::Pending, maxCount};
    }
    void RequestRows(size_t firstRow, size_t count, uint64_t generation) noexcept override
    {
        _first      = firstRow;
        _count      = count;
        _generation = generation;
    }

private:
    size_t _first        = 0u;
    size_t _count        = 0u;
    uint64_t _generation = 0u;
};
static_assert(! std::is_abstract_v<PendingRows>);

static_assert(DXUI_HAS_ASYNC_TREE_ROWS == 1);
static_assert(std::is_abstract_v<DxUi::ITreeRowAvailability>);
static_assert(
    std::is_same_v<decltype(&DxUi::ITreeRowAvailability::GetRowRun), DxUi::ModelRowRun (DxUi::ITreeRowAvailability::*)(size_t, size_t) const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::ITreeRowAvailability::RequestRows), void (DxUi::ITreeRowAvailability::*)(size_t, size_t, uint64_t) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Tree::NotifyRowStatesChanged), bool (DxUi::Tree::*)(size_t, size_t, uint64_t) noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Tree::GetRowRequestGeneration), uint64_t (DxUi::Tree::*)() const noexcept>);
static_assert(std::is_same_v<decltype(&DxUi::Tree::SetPendingStateText), void (DxUi::Tree::*)(std::wstring)>);
static_assert(std::is_same_v<decltype(&DxUi::Tree::SetFailedStateText), void (DxUi::Tree::*)(std::wstring)>);

// The smallest Tree availability: every visible row pending until the loader answers through Tree::NotifyRowStatesChanged.
class PendingTreeRows final : public DxUi::ITreeRowAvailability
{
public:
    [[nodiscard]] DxUi::ModelRowRun GetRowRun(size_t, size_t maxCount) const noexcept override
    {
        return {DxUi::ModelRowState::Pending, maxCount};
    }
    void RequestRows(size_t firstVisibleIndex, size_t count, uint64_t generation) noexcept override
    {
        _first      = firstVisibleIndex;
        _count      = count;
        _generation = generation;
    }

private:
    size_t _first        = 0u;
    size_t _count        = 0u;
    uint64_t _generation = 0u;
};
static_assert(! std::is_abstract_v<PendingTreeRows>);
} // namespace Revision6MotionAndAsyncRows
