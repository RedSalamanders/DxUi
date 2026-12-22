#include <DxUi/Failure.h>

#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"

#include <algorithm>
#include <cmath>
#include <utility>

// The Expander (performance and motion plan W5.15; Specs/UI/UI_ControlsAndLayout.md, "Expander"): a header row above one
// content child. The layout commits once at a toggle; the reveal moves the picture alone, through a clip and an opacity of the
// content on spring.spatial, and the disclosure chevron turns with it.

namespace DxUi
{
namespace
{
constexpr float kHeaderPaddingDip  = 12.0f;
constexpr float kChevronBoxDip     = 16.0f;
constexpr float kIconBoxDip        = 16.0f;
constexpr float kHeaderGapDip      = 8.0f;
constexpr float kSummaryMaxShare   = 0.4f; // the summary takes at most this share of the header's text width
constexpr float kHeaderCornerDip   = kButtonCornerRadiusDip;
constexpr float kFocusRingReachDip = 3.0f; // PaintFocusRing's outer stroke: 2 DIP out, 2 DIP wide

[[nodiscard]] float RectWidth(const D2D1_RECT_F& rect) noexcept
{
    return (std::max)(0.0f, rect.right - rect.left);
}

#if DXUI_ENABLE_DIAGNOSTICS
// Detail::SetExpanderRevealFrozenForTest: the one Expander whose reveal paints at a frozen progress, and that progress.
thread_local const Expander* t_revealFrozenExpander = nullptr;
thread_local float t_revealFrozenProgress           = 0.0f;
#endif
} // namespace

#if DXUI_ENABLE_DIAGNOSTICS
void Detail::SetExpanderRevealFrozenForTest(const Expander* expander, std::optional<float> progress) noexcept
{
    t_revealFrozenExpander = progress ? expander : nullptr;
    t_revealFrozenProgress = progress ? std::clamp(*progress, 0.0f, 1.0f) : 0.0f;
}
#endif

void PaintExtentAccess::InvalidateOwnInk(ControlHost& host, const Control& control, const D2D1_RECT_F& inkDip) noexcept
{
    D2D1_RECT_F own{};
    if (! Detail::PaintRegionsEnabled() || control._host != &host || ! OwnExtent(host, control, own))
    {
        Invalidate(host, control);
        return;
    }
    D2D1_RECT_F rect = D2D1::RectF(
        (std::max)(inkDip.left, own.left), (std::max)(inkDip.top, own.top), (std::min)(inkDip.right, own.right), (std::min)(inkDip.bottom, own.bottom));
    if (! (rect.right > rect.left) || ! (rect.bottom > rect.top))
        return;
    RenderEffectsAccess::Apply(control, false, rect); // W5.3
    if (! MapToView(host, control._parent, false, rect))
    {
        Invalidate(host, control);
        return;
    }
    if (! (rect.right > rect.left) || ! (rect.bottom > rect.top))
        return;
    if (! host._paintRegion.full)
        AddDip(host, rect);
    host.RequestRegionFrame();
}

// A change of the header alone (its hover, press or focus ring) repaints the header, with the focus ring's reach when the ring
// changes (`ring`): never the content below it. Declared: none of these is in the Expander's accessibility record.
void Expander::InvalidateHeader(ControlHost& host, bool ring) const noexcept
{
    D2D1_RECT_F ink = HeaderRect();
    if (ring)
        ink = D2D1::RectF(ink.left - kFocusRingReachDip, ink.top - kFocusRingReachDip, ink.right + kFocusRingReachDip, ink.bottom + kFocusRingReachDip);
    const AttestedInvalidation declared(&host);
    PaintExtentAccess::InvalidateOwnInk(host, *this, ink);
}

// The panel's walks (host, flow direction, density, hiding, DPI) visit the logical children: the content while expanded,
// nothing while collapsed. Every child the walk did not visit (the collapsed content, a child added through the Panel base) is
// reached here after it, as a PageHost reaches its pages, so each keeps the Expander's host, flow direction, density and DPI.
// It ends with the Expander on another host than it began: what moved it there has walked every child itself.
template <typename Function> void Expander::ReachUnwalkedChildren(size_t walked, Function&& function) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const ControlHost* const host     = GetHost();
    for (size_t index = walked; ! lifetime.expired() && GetHost() == host && index < AccessChildren().size(); ++index)
    {
        if (Control* const child = AccessChildren()[index].get())
            function(*child);
    }
}

void Expander::MeasureContentHeight() const noexcept
{
    // A content with no set height is measured at the Expander's width when it expands and when its layout height is asked: a
    // StackPanel measures no child, so nothing else would measure it before the application reads GetLayoutHeight.
    if (_contentHeightDip || ! _expanded)
        return;
    const Control* const content  = GetContent();
    const ControlHost* const host = GetHost();
    if (! content || ! host)
        return;
    const float width = RectWidth(GetBounds());
    DesiredSize desired{};
    if (SUCCEEDED(content->Measure(MeasureContext{*host}, LayoutConstraints::AtMost(width > 0.0f ? std::optional<float>(width) : std::nullopt), desired)))
        _measuredContentHeightDip = desired.sizeDip.height;
}

// The Expander's motion: one animated scalar per Expander::MotionField (hover tint, focus ring, reveal progress).
struct Expander::Motion final
{
    std::array<Detail::AnimatedFloat, static_cast<size_t>(MotionField::Count)> fields{};

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(fields[0], fields[1], fields[2]);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(fields[0], fields[1], fields[2]);
    }
    static_assert(static_cast<size_t>(MotionField::Count) == 3u, "Apply passes three fields");
};

void Expander::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

Expander::Expander(std::wstring title) : _title(std::move(title))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Expander);
    SetFocusable(true);
}

Control* Expander::GetContent() noexcept
{
    for (const auto& child : AccessChildren())
    {
        if (child)
            return child.get();
    }
    return nullptr;
}

const Control* Expander::GetContent() const noexcept
{
    for (const auto& child : AccessChildren())
    {
        if (child)
            return child.get();
    }
    return nullptr;
}

void Expander::AdoptContent() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // A content set while a collapse moves replaces the one whose picture moved: the collapse lands, and its place repaints.
    if (! _expanded && _motion && ! _motion->fields[static_cast<size_t>(MotionField::Reveal)].IsAtRest())
    {
        Detail::LandAnimated(_motion->fields[static_cast<size_t>(MotionField::Reveal)]);
        Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringSpatial);
        RouteAffects(Affects::Paint);
        if (lifetime.expired())
            return;
    }
    HideOtherChildren();
    if (lifetime.expired())
        return;
    ArrangeContent();
    if (lifetime.expired())
        return;
    // A content added while collapsed is hidden at once: it is not in the tree until expanded.
    if (Control* const content = GetContent(); content && ! _expanded)
        content->SetVisible(false);
}

void Expander::HideOtherChildren() noexcept
{
    // One content: a child added beside it through the Panel base is never shown, so never ticked, painted or in the painted
    // extent. Nothing tells the Expander of such a child: it is hidden here, when the Expander takes a content, joins a host or
    // toggles (a child added between those shows until the next of them).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const Control* const content      = GetContent();
    for (size_t index = 0u; ! lifetime.expired() && index < AccessChildren().size(); ++index)
    {
        Control* const child = AccessChildren()[index].get();
        if (child && child != content && child->IsVisible())
            child->SetVisible(false);
    }
}

void Expander::SetTitle(std::wstring title)
{
    Assign(_title, std::move(title), Affects::Paint | Affects::Layout | Affects::SemanticName);
}

std::wstring_view Expander::GetTitle() const noexcept
{
    return _title;
}

void Expander::SetLeadingIcon(std::wstring glyph)
{
    Assign(_leadingIcon, std::move(glyph), Affects::Paint | Affects::Layout);
}

std::wstring_view Expander::GetLeadingIcon() const noexcept
{
    return _leadingIcon;
}

void Expander::SetSummary(std::wstring summary)
{
    Assign(_summary, std::move(summary), Affects::Paint | Affects::Layout);
}

std::wstring_view Expander::GetSummary() const noexcept
{
    return _summary;
}

HRESULT Expander::SetContentHeight(std::optional<float> heightDip) noexcept
{
    if (heightDip && (! std::isfinite(*heightDip) || *heightDip < 0.0f))
        return E_INVALIDARG;
    if (! Assign(_contentHeightDip, heightDip, Affects::Layout | Affects::Paint, [this]() noexcept { ArrangeContent(); }))
        return S_FALSE;
    return S_OK;
}

std::optional<float> Expander::GetContentHeight() const noexcept
{
    return _contentHeightDip;
}

float Expander::ContentHeight() const noexcept
{
    return _contentHeightDip.value_or(_measuredContentHeightDip);
}

float Expander::GetLayoutHeight() const noexcept
{
    MeasureContentHeight();
    return kHeaderHeightDip + (_expanded ? ContentHeight() : 0.0f);
}

bool Expander::IsExpanded() const noexcept
{
    return _expanded;
}

void Expander::SetCallerAcknowledged(bool acknowledged) noexcept
{
    // Read only by RequestExpanded: nothing paints, measures, hits or describes it.
    Assign(_callerAcknowledged, acknowledged, Affects::None);
}

bool Expander::IsCallerAcknowledged() const noexcept
{
    return _callerAcknowledged;
}

void Expander::SetOnExpandedChanged(std::function<void(bool expanded)> onExpandedChanged)
{
    ReplaceControlCallback(_onExpandedChanged, std::move(onExpandedChanged));
}

D2D1_RECT_F Expander::HeaderRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    // Never below the Expander's own bounds: a header given less than its height draws inside what it was given.
    return D2D1::RectF(bounds.left, bounds.top, bounds.right, (std::min)(bounds.bottom, bounds.top + kHeaderHeightDip));
}

void Expander::ArrangeContent() noexcept
{
    Control* const content = GetContent();
    if (! content)
        return;
    // The content keeps its expanded place whatever the state: a hide in flight draws it there, clipped.
    const D2D1_RECT_F bounds = GetBounds();
    const float top          = bounds.top + kHeaderHeightDip;
    content->SetBounds(D2D1::RectF(bounds.left, top, bounds.right, top + ContentHeight()));
}

void Expander::OnBoundsChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Panel::OnBoundsChanged();
    if (! lifetime.expired())
        ArrangeContent();
}

HRESULT Expander::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    float contentHeight = _contentHeightDip.value_or(0.0f);
    // A collapsed content is not measured: it takes no place.
    if (_expanded && ! _contentHeightDip)
    {
        if (const Control* const content = GetContent())
        {
            DesiredSize desired{};
            if (SUCCEEDED(content->Measure(context, LayoutConstraints::AtMost(constraints.maximumWidthDip), desired)))
                contentHeight = desired.sizeDip.height;
        }
        _measuredContentHeightDip = contentHeight;
    }
    const float width = constraints.maximumWidthDip.value_or(RectWidth(GetBounds()));
    result.sizeDip    = D2D1::SizeF((std::max)(constraints.minimumDip.width, width),
                                    (std::max)(constraints.minimumDip.height, kHeaderHeightDip + (_expanded ? contentHeight : 0.0f)));
    result.overflow   = false;
    return S_OK;
}

float Expander::MotionRestProgress(MotionField field) const noexcept
{
    return (_motionRest >> static_cast<size_t>(field)) & 1u ? 1.0f : 0.0f;
}

float Expander::MotionProgress(const ControlHost& host, MotionField field) const noexcept
{
    const float rest = MotionRestProgress(field);
    if (! _motion)
        return rest;
    const float shown = Detail::ShownValue(&host, _motion->fields[static_cast<size_t>(field)]);
    return field == MotionField::Reveal ? shown : Detail::PaintedColorProgress(host.GetTheme(), shown, rest);
}

// The one rule of a collapse's motion: a collapse moves only in a direct parent whose layout transition is on (a StackPanel,
// FlexPanel or FormPanel that glides the siblings below into the place the content leaves). In any other parent, and with
// none, the siblings move up at once over that place, so the collapse lands at the toggle (the content is hidden then and no
// frame is asked). An expand moves in every parent: the place below the header is the Expander's own by then. Only the
// direct parent is read: a panel further up that moves what lies below it without a glide is not seen.
bool Expander::CollapseMoves() const noexcept
{
    const Control* const parent = ControlModelQueryAccess::LogicalParent(*this);
    if (const auto* const stack = dynamic_cast<const StackPanel*>(parent))
        return stack->IsLayoutTransitionEnabled();
    if (const auto* const flex = dynamic_cast<const FlexPanel*>(parent))
        return flex->IsLayoutTransitionEnabled();
    if (const auto* const form = dynamic_cast<const FormPanel*>(parent))
        return form->IsLayoutTransitionEnabled();
    return false;
}

void Expander::MoveMotion(MotionField field, bool on, bool landAtOnce) noexcept
{
    const Detail::MotionToken token = field == MotionField::Reveal ? Detail::MotionToken::SpringSpatial : Detail::MotionToken::SpringMicro;
    const auto index                = static_cast<size_t>(field);
    const auto bit                  = static_cast<uint8_t>(1u << index);
    const bool wasOn                = (_motionRest & bit) != 0u;
    ControlHost* const host         = GetHost();
    // The hover and the focus ring are colors. The reveal is a spatial motion: it moves in High Contrast too.
    const bool land = landAtOnce || (field == MotionField::Reveal ? Detail::StateChangeLandsAtOnce(host, *this, Detail::ClassOf(token))
                                                                  : Detail::ColorChangeLandsAtOnce(host, *this));
    _motionRest     = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
    if (! _motion)
    {
        if (wasOn == on)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, token);
            RouteAffects(Affects::Paint);
            return;
        }
        static_cast<void>(Detail::EnsureMotionBlock(_motion));
        for (size_t other = 0u; other < _motion->fields.size(); ++other)
        {
            const Detail::MotionToken otherToken =
                other == static_cast<size_t>(MotionField::Reveal) ? Detail::MotionToken::SpringSpatial : Detail::MotionToken::SpringMicro;
            _motion->fields[other] = Detail::AnimatedFloat(other == index ? (wasOn ? 1.0f : 0.0f) : (((_motionRest >> other) & 1u) ? 1.0f : 0.0f), otherToken);
        }
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fields[index], on ? 1.0f : 0.0f, token, land, Affects::Paint));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void Expander::LandMotion() noexcept
{
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Expander::SyncContentVisibility() noexcept
{
    Control* const content = GetContent();
    if (! content)
        return;
    const bool moving = _motion && ! _motion->fields[static_cast<size_t>(MotionField::Reveal)].IsAtRest();
    const bool shown  = _expanded || moving;
    if (content->IsVisible() != shown)
        content->SetVisible(shown);
}

bool Expander::ContentHoldsFocus(const ControlHost& host) const noexcept
{
    const Control* const content = GetContent();
    if (! content)
        return false;
    for (const Control* walk = host.GetFocusControl(); walk; walk = ControlModelQueryAccess::LogicalParent(*walk))
    {
        if (walk == content)
            return true;
        if (walk == this)
            return false;
    }
    return false;
}

void Expander::SetExpanded(bool expanded) noexcept
{
    if (_expanded == expanded)
        return;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ControlHost* const host           = GetHost();
    const auto current                = [&]() noexcept { return ! lifetime.expired() && GetHost() == host; };
    // Focus inside a content that collapses moves to the header first, while the content is still in the tree.
    if (! expanded && host && ContentHoldsFocus(*host))
    {
        NoteAccessibilityWholeChange(*host); // The focus move publishes before the content leaves: build it whole too.
        if (! FocusControlAndSurvive(*host, *this) || ! current())
            return;
        // A header the application made not focusable cannot take it: the focus leaves the content now, as a host prunes a
        // focus whose control left the tree (no control keeps it), rather than at the host's next message.
        if (ContentHoldsFocus(*host))
        {
            host->SetFocusControl(nullptr, false);
            if (! current())
                return;
        }
        // The focus move ran application code, which may have toggled the section itself: that toggle reached its state whole.
        if (_expanded == expanded)
            return;
    }
    // The state and the reveal's rest are written together, before any call that can run application code (an invalidation
    // callback, a focus or state handler): whatever that code does next, the reveal rests where the state is.
    _expanded = expanded;
    MoveMotion(MotionField::Reveal, expanded, ! expanded && ! CollapseMoves());
    // The rest of the work holds while this toggle's state does (a toggle made from inside it finished its own) and the
    // Expander lives; the parts that need the host also while it stays on it.
    const auto mine = [&]() noexcept { return ! lifetime.expired() && _expanded == expanded; };
    if (! mine())
        return;
    HideOtherChildren();
    if (! mine())
        return;
    if (expanded)
    {
        MeasureContentHeight();
        ArrangeContent();
        if (! mine())
            return;
    }
    // A hide that landed at once (reduced motion, before the first paint, no host, a parent that does not glide) hides the
    // content now; an expand shows it.
    SyncContentVisibility();
    if (! mine())
        return;
    // The state is final now: the measured height, the hit test and the UI Automation state. Only the picture moves.
    RouteAffects(Affects::Layout | Affects::Hit | Affects::Paint | Affects::SemanticState);
    if (! mine() || ! current())
        return;
    if (host)
    {
        // The content enters or leaves the tree: a structure the record marks cannot follow.
        NoteAccessibilityWholeChange(*host);
        host->RefreshAccessibilitySnapshot();
        if (! current())
            return;
        RaiseWindowHostDisclosureChanged(host->GetHwnd(), this, expanded);
    }
}

bool Expander::RequestExpanded(ControlHost& host, bool expanded)
{
    // The request comes through the host the user acts in: one through a host the Expander is not in is stale.
    if (! IsEnabled() || ! IsVisible() || GetHost() != &host)
        return false;
    if (expanded == _expanded)
        return true;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! _callerAcknowledged)
    {
        SetExpanded(expanded);
        if (lifetime.expired())
            return true;
        // The application moved the Expander during the toggle (from the focus move of a collapse): the state did not change,
        // and the callback tells only a state the Expander has.
        if (_expanded != expanded)
            return false;
    }
    // The callback is application code: it may lay the tree out again, refuse the request or destroy this Expander.
    if (const auto callback = _onExpandedChanged)
        (*callback)(expanded);
    return true;
}

#if DXUI_ENABLE_DIAGNOSTICS
float Expander::DebugGetRevealProgress(const ControlHost& host) const noexcept
{
    return MotionProgress(host, MotionField::Reveal);
}

bool Expander::DebugIsRevealMoving() const noexcept
{
    return _motion && ! _motion->fields[static_cast<size_t>(MotionField::Reveal)].IsAtRest();
}
#endif

struct Expander::HeaderTexts final
{
    std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter> title;
    std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter> summary;

    HeaderTexts()                              = default;
    ~HeaderTexts()                             = default;
    HeaderTexts(const HeaderTexts&)            = delete;
    HeaderTexts& operator=(const HeaderTexts&) = delete;
    HeaderTexts(HeaderTexts&&)                 = delete;
    HeaderTexts& operator=(HeaderTexts&&)      = delete;
};

void Expander::HeaderTextsDeleter::operator()(HeaderTexts* texts) const noexcept
{
    delete texts;
}

void Expander::PaintHeaderRow(ControlHost& host, const D2D1_RECT_F& header, const ButtonVisualStyle& style, float reveal) const noexcept
{
    auto* const dc     = host.GetDeviceContext();
    const float width  = RectWidth(header);
    const float height = header.bottom - header.top;
    if (! dc || ! (width > 0.0f) || ! (height > 0.0f))
        return;
    if (! _headerTexts)
    {
        _headerTexts.reset(new (std::nothrow) HeaderTexts());
        if (! _headerTexts)
            return;
    }
    // Nothing of the row leaves the bounds it is given: the boxes shrink to a lower header, a part with no room is not drawn,
    // and the row is clipped to the header (a glyph's ink may reach past its box).
    dc->PushAxisAlignedClip(header, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto popClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); });

    // The header row, start to end: the icon, the title, the summary, the chevron (mirrored in right-to-left flow).
    const bool rtl           = IsRightToLeft();
    const FlowDirection flow = GetFlowDirection();
    const float centerY      = (header.top + header.bottom) * 0.5f;
    const float chevronSide  = (std::min)(kChevronBoxDip, height);
    const float iconSide     = (std::min)(kIconBoxDip, height);
    const auto box           = [&](float fromStart, float boxWidth) noexcept
    {
        const float left = rtl ? header.right - fromStart - boxWidth : header.left + fromStart;
        return D2D1::RectF(left, header.top, left + boxWidth, header.bottom);
    };
    const auto square = [&](const D2D1_RECT_F& column, float side) noexcept
    { return D2D1::RectF(column.left, centerY - side * 0.5f, column.right, centerY + side * 0.5f); };
    float textEnd = width;
    if (const float chevronStart = width - kHeaderPaddingDip - chevronSide; chevronStart >= 0.0f)
    {
        DrawDisclosureChevron(host,
                              square(box(chevronStart, chevronSide), chevronSide),
                              Detail::ClampProgress(reveal),
                              style.text,
                              rtl ? ChevronDirection::Left : ChevronDirection::Right);
        textEnd = chevronStart - kHeaderGapDip;
    }
    float textStart = (std::min)(kHeaderPaddingDip, width);
    if (! _leadingIcon.empty() && textStart + iconSide <= textEnd)
    {
        DrawCenteredText(host,
                         _leadingIcon,
                         square(box(textStart, iconSide), iconSide),
                         host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body,
                         style.text,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         flow);
        textStart += iconSide + kHeaderGapDip;
    }
    if (! (textEnd > textStart))
        return;
    // The summary takes its own width up to 40 % of the text room, the title the rest; both end in an ellipsis when cut. In
    // High Contrast the summary takes the header's text colour (a subdued colour is not a system colour).
    const ThemePalette& theme = host.GetTheme();
    if (! _summary.empty())
    {
        const float room   = (textEnd - textStart) * kSummaryMaxShare;
        const auto& cached = _headerTexts->summary;
        // The cached width holds while the layout's whole key holds, its format included (DrawFailedRowText's own key): a font
        // the host changed for the role measures again.
        const bool cacheHolds =
            cached && cached->text == _summary && cached->dpi == host.GetDpi() && cached->heightDip == height &&
            cached->format.get() ==
                host.GetTextFormat(FontRole::Small, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(flow));
        const float natural =
            cacheHolds ? cached->naturalWidthDip : MeasureSingleLineTextWidthDip(&host, _summary, FontRole::Small, height, ResolveReadingDirection(flow));
        const float summaryWidth = (std::min)(std::ceil(natural), room);
        if (summaryWidth > 0.0f)
        {
            DrawFailedRowText(host,
                              _headerTexts->summary,
                              _summary,
                              FontRole::Small,
                              box(textEnd - summaryWidth, summaryWidth),
                              IsEnabled() && ! theme.highContrast ? theme.subduedText : style.text,
                              flow);
            textEnd -= summaryWidth + kHeaderGapDip;
        }
    }
    if (textEnd > textStart && ! _title.empty())
        DrawFailedRowText(host, _headerTexts->title, _title, FontRole::Body, box(textStart, textEnd - textStart), style.text, flow);
}

void Expander::Paint(ControlHost& host) const
{
    const ThemePalette& theme = host.GetTheme();
    // A state change in flight draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const D2D1_RECT_F header = HeaderRect();
    const float hover        = MotionProgress(host, MotionField::Hover);
    const float focus        = Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
    const bool focusShown    = HasFocus() || focus > 0.0f;
    const bool keyboardFocus = focusShown && host.IsKeyboardFocusVisible();
    // The header's looks follow the Button's rules (a Subtle button): a hover wash, a focus ring while the keyboard cue shows.
    const auto resolve = [&](float hoverAt, float focusAt)
    {
        const ButtonVisualStyle style =
            ResolveButtonVisualStyle(theme, IsEnabled(), IsHovered(), _pressed, focusShown, keyboardFocus, false, hoverAt, focusAt, false);
        return ResolveButtonAppearanceVisualStyle(theme, style, ButtonAppearance::Subtle, IsEnabled(), _pressed, false, false, hoverAt);
    };
    const ButtonVisualStyle style = resolve(hover, focus);
    if (IsColorTransitionProgress(hover) || IsColorTransitionProgress(focus))
        Detail::NoteMovingStyle(style, resolve(MotionRestProgress(MotionField::Hover), MotionRestProgress(MotionField::Focus)));
    const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    DrawRoundedRect(host, header, style.fill, style.showBorder ? style.border : transparent, kHeaderCornerDip);
    if (style.showFocus && keyboardFocus)
        PaintFocusRing(host, header, kHeaderCornerDip, focus);

    float reveal = MotionProgress(host, MotionField::Reveal);
#if DXUI_ENABLE_DIAGNOSTICS
    if (t_revealFrozenExpander == this)
        reveal = t_revealFrozenProgress; // a harness capture at a chosen progress (Detail::SetExpanderRevealFrozenForTest)
#endif
    PaintHeaderRow(host, header, style, reveal);

    // The content: at rest expanded it paints as a panel's child; while the reveal moves, clipped to the height shown and faded
    // by the same progress; collapsed and landed, not at all (it is hidden).
    const Control* const content = GetContent();
    if (! content || ! content->IsVisible())
        return;
    const float shown = Detail::ClampProgress(reveal);
    if (shown <= 0.0f)
        return;
    // Expanded, the content is a logical child and the panel's walk paints it. While a collapse moves it is not (it left the
    // tree at the toggle): it is painted here, under its own painting scope as a panel's child is.
    const auto paintContent = [&]()
    {
        if (_expanded)
        {
            Panel::Paint(host);
            return;
        }
        Detail::NotePaintDispatch();
        const PaintExtentAccess::PaintingScope painting(host, *content);
        if (! painting.SkipsPaint())
            content->Paint(host);
    };
    auto* const dc = host.GetDeviceContext();
    if (shown >= 1.0f || ! dc)
    {
        paintContent();
        return;
    }
    const D2D1_RECT_F place = content->GetBounds();
    const D2D1_RECT_F clip  = D2D1::RectF(place.left, place.top, place.right, place.top + (place.bottom - place.top) * shown);
    Detail::NoteMotionOffsetPaint(shown < 1.0f);
    dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto popClip = wil::scope_exit([dc]() noexcept { dc->PopAxisAlignedClip(); }); // a content's paint that throws pops it too
    const CountedPaintLayer layer(
        host, *dc, D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), shown), nullptr);
    paintContent();
}

bool Expander::Tick(ControlHost& host, uint64_t nowTickMs)
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    bool more                         = Panel::Tick(host, nowTickMs);
    if (lifetime.expired())
        return false;
    if (_motion)
        Detail::LandColorsThatNeverMix(
            host.GetTheme(), _motion->fields[static_cast<size_t>(MotionField::Hover)], _motion->fields[static_cast<size_t>(MotionField::Focus)]);
    if (_motion && ! _expanded && ! _motion->fields[static_cast<size_t>(MotionField::Reveal)].IsAtRest() && ! CollapseMoves())
    {
        // The parent stopped gliding (its transition turned off, or the Expander moved to another parent) while the collapse
        // moves: the collapse lands, as the parent's glide does, and its place repaints.
        Detail::LandAnimated(_motion->fields[static_cast<size_t>(MotionField::Reveal)]);
        Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringSpatial);
        AssignAccess::InvalidateFrame(*this);
        if (Control* const content = GetContent(); content && ! lifetime.expired())
            AssignAccess::InvalidateFrame(*content);
        if (lifetime.expired())
            return false;
    }
    if (_motion)
    {
        // A frame of the reveal (its landing included) repaints the content's place too: a hide draws the content below the
        // header's bounds. A frame in which only the hover or the focus ring moved repaints the header alone.
        const bool revealMoves = ! _motion->fields[static_cast<size_t>(MotionField::Reveal)].IsAtRest();
        const bool ringMoves   = ! _motion->fields[static_cast<size_t>(MotionField::Focus)].IsAtRest();
        const auto repaint     = [this, &host, revealMoves, ringMoves]() noexcept
        {
            if (! revealMoves && GetHost() == &host)
            {
                InvalidateHeader(host, ringMoves);
                return;
            }
            AssignAccess::InvalidateFrame(*this);
            if (Control* const content = GetContent())
                AssignAccess::InvalidateFrame(*content);
        };
        more = _motion->Apply([&](auto&... fields) noexcept {
            return Detail::AnimatedAssignmentDetail::AdvanceAndRepaint(*this, host, nowTickMs, repaint, fields...);
        }) || more;
        if (lifetime.expired())
            return false;
    }
    // A hide that landed hides the content: from now on it is not ticked, painted or measured.
    SyncContentVisibility();
    if (lifetime.expired())
        return false;
    static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

Control* Expander::HitTest(D2D1_POINT_2F point)
{
    if (! IsVisible())
        return nullptr;
    // The content takes input only while expanded: a hide in flight is a picture. (Panel's const HitTest calls the non-const
    // one, so this one holds the work.)
    if (_expanded)
    {
        if (Control* const hit = Panel::HitTest(point); hit && hit != this)
            return hit;
    }
    return PointInRect(HeaderRect(), point) ? this : nullptr;
}

const Control* Expander::HitTest(D2D1_POINT_2F point) const
{
    return const_cast<Expander*>(this)->HitTest(point);
}

// One logical child at most: the first child (the content) while expanded. Another child added through the Panel base is owned
// and follows the Expander's host and inherited settings (ReachUnwalkedChildren), and is never painted, hit, ticked or focused.
size_t Expander::GetLogicalChildCount() const noexcept
{
    return _expanded ? (std::min)(Panel::GetLogicalChildCount(), size_t{1u}) : 0u;
}

Control* Expander::GetLogicalChild(size_t index) noexcept
{
    return _expanded && index == 0u ? Panel::GetLogicalChild(0u) : nullptr;
}

const Control* Expander::GetLogicalChild(size_t index) const noexcept
{
    return _expanded && index == 0u ? Panel::GetLogicalChild(0u) : nullptr;
}

bool Expander::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! IsEnabled() || ! PointInRect(HeaderRect(), point))
        return false;
    if (! FocusControlAndSurvive(host, *this))
        return true;
    _pressed = true;
    host.CaptureMouse(this);
    InvalidateHeader(host, false);
    return true;
}

bool Expander::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! _pressed)
        return false;
    _pressed = false;
    host.ReleaseMouseCapture();
    InvalidateHeader(host, false);
    if (PointInRect(HeaderRect(), point))
        static_cast<void>(RequestExpanded(host, ! _expanded));
    return true;
}

void Expander::OnCaptureLost(ControlHost& host)
{
    Panel::OnCaptureLost(host);
    if (! std::exchange(_pressed, false))
        return;
    if (GetHost() == &host)
        InvalidateHeader(host, false);
    else
        RequestInvalidate();
}

bool Expander::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    // A press with Alt is the system's (Alt+Space opens the window menu): left unhandled, it reaches DefWindowProc.
    if (! IsEnabled() || ! HasFocus() || ModifiersContainAlt(modifiers))
        return false;
    // Enter and Space toggle at the key press, a held key at each repeat, as a Toggle does (the library's control whose state
    // flips; no control of the library filters a key's repeats).
    if (virtualKey == VK_RETURN || virtualKey == VK_SPACE)
    {
        static_cast<void>(RequestExpanded(host, ! _expanded));
        return true;
    }
    return false;
}

void Expander::OnFocusChanged(ControlHost& host, bool focused)
{
    Panel::OnFocusChanged(host, focused);
    MoveMotion(MotionField::Focus, focused);
}

void Expander::OnHoverChanged(ControlHost& host, bool hovered)
{
    Panel::OnHoverChanged(host, hovered);
    MoveMotion(MotionField::Hover, hovered);
}

void Expander::OnEnabledChanged(bool enabled) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Panel::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled Expander: its fields land, and the next tick hides a content whose hide landed.
    if (! enabled && ! lifetime.expired())
        LandMotion();
}

void Expander::OnHidden() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const size_t walked               = GetLogicalChildCount();
    Panel::OnHidden();
    if (! lifetime.expired())
        ReachUnwalkedChildren(walked, [](Control& child) noexcept { ControlModelQueryAccess::ChildOnHidden(child); });
    if (! lifetime.expired())
        LandMotion();
}

void Expander::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const size_t walked               = GetLogicalChildCount();
    Panel::OnFlowDirectionChanged();
    if (! lifetime.expired())
        ReachUnwalkedChildren(walked, [](Control& child) noexcept { ControlModelQueryAccess::ChildOnFlowDirectionChanged(child); });
}

void Expander::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const size_t walked               = GetLogicalChildCount();
    Panel::OnDensityChanged();
    if (! lifetime.expired())
        ReachUnwalkedChildren(walked,
                              [](Control& child) noexcept
        {
            if (! child.HasExplicitDensity())
                ControlModelQueryAccess::ChildOnDensityChanged(child);
        });
}

void Expander::OnHostDpiChanged(ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const size_t walked               = GetLogicalChildCount();
    Panel::OnHostDpiChanged(host);
    if (! lifetime.expired())
        ReachUnwalkedChildren(walked, [&host](Control& child) noexcept { ControlModelQueryAccess::ChildOnHostDpiChanged(child, host); });
}

void Expander::PropagateHost(ControlHost* host) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool changed                = host != GetHost();
    const size_t walked               = GetLogicalChildCount();
    const Detail::HostChange walk(Detail::g_hostWalks, *this, lifetime, GetHost(), host);
    Panel::PropagateHost(host);
    // A collapsed content leaves a host and joins the next one with its Expander: it never keeps a host it is not in.
    if (! lifetime.expired() && GetHost() == host)
        ReachUnwalkedChildren(walked, [host](Control& child) noexcept { ControlModelQueryAccess::ChildPropagateHost(child, host); });
    if (lifetime.expired() || ! changed || GetHost() != host)
        return;
    // Leaving a host lands the motion; a content whose hide landed is hidden at once there, or at the new host's first tick.
    _pressed = false;
    LandMotion();
    if (! host && ! lifetime.expired())
        SyncContentVisibility();
    if (host && ! lifetime.expired())
        HideOtherChildren();
}
} // namespace DxUi
