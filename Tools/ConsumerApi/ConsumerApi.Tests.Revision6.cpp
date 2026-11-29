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
