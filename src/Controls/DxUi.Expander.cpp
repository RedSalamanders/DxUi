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
constexpr float kHeaderPaddingDip = 12.0f;
constexpr float kChevronBoxDip    = 16.0f;
constexpr float kIconBoxDip       = 16.0f;
constexpr float kHeaderGapDip     = 8.0f;
constexpr float kSummaryMaxShare  = 0.4f; // the summary takes at most this share of the header's text width
constexpr float kHeaderCornerDip  = kButtonCornerRadiusDip;

[[nodiscard]] float RectWidth(const D2D1_RECT_F& rect) noexcept
{
    return (std::max)(0.0f, rect.right - rect.left);
}

// The panel's walks (host, flow direction, density, hiding, DPI, paint) visit the logical children, and a collapsed Expander
// has none: its content is reached here then, as a PageHost reaches its pages, so it keeps the Expander's host, flow direction,
// density and DPI whatever the state. Taken before the panel's walk, reached after it while the content is still the one taken.
struct UnwalkedContent final
{
    Control* content = nullptr;
    std::weak_ptr<int> lifetime;

    explicit UnwalkedContent(Expander& expander) noexcept : content(expander.IsExpanded() ? nullptr : expander.GetContent())
    {
        if (content)
            lifetime = GetControlLifetimeToken(*content);
    }
    template <typename Function> void Reach(Expander& expander, const std::weak_ptr<int>& expanderLifetime, Function&& function) const noexcept
    {
        if (content && ! expanderLifetime.expired() && ! lifetime.expired() && expander.GetContent() == content)
            function(*content);
    }
};
} // namespace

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
    ArrangeContent();
    // A content added while collapsed (or while its hide lands) is hidden at once: it is not in the tree until expanded.
    if (Control* const content = GetContent(); content && ! _expanded)
        content->SetVisible(false);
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
    return kHeaderHeightDip + (_expanded ? ContentHeight() : 0.0f);
}

bool Expander::IsExpanded() const noexcept
{
    return _expanded;
}

void Expander::SetCallerAcknowledged(bool acknowledged) noexcept
{
    _callerAcknowledged = acknowledged;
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
    if (_motion)
        return Detail::ShownValue(&host, _motion->fields[static_cast<size_t>(field)]);
    return MotionRestProgress(field);
}

void Expander::MoveMotion(MotionField field, bool on) noexcept
{
    const Detail::MotionToken token = field == MotionField::Reveal ? Detail::MotionToken::SpringSpatial : Detail::MotionToken::SpringMicro;
    const auto index                = static_cast<size_t>(field);
    const auto bit                  = static_cast<uint8_t>(1u << index);
    const bool wasOn                = (_motionRest & bit) != 0u;
    ControlHost* const host         = GetHost();
    // The focus ring lands in High Contrast, where it does not fade (Paint draws it at its target there). The reveal is a
    // spatial motion: it moves in High Contrast too.
    const bool land = Detail::StateChangeLandsAtOnce(host, *this) || (field == MotionField::Focus && host->GetTheme().highContrast);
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
    }
    _expanded = expanded;
    if (expanded)
    {
        ArrangeContent();
        SyncContentVisibility();
        if (! current())
            return;
    }
    // The state is final now: the measured height, the hit test and the UI Automation state. Only the picture moves.
    RouteAffects(Affects::Layout | Affects::Hit | Affects::Paint | Affects::SemanticState);
    if (! current())
        return;
    MoveMotion(MotionField::Reveal, expanded);
    if (! current())
        return;
    // A hide that landed at once (reduced motion, before the first paint, no host) hides the content now.
    SyncContentVisibility();
    if (! current())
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
    if (! IsEnabled() || ! IsVisible())
        return false;
    if (expanded == _expanded)
        return true;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! _callerAcknowledged)
    {
        SetExpanded(expanded);
        if (lifetime.expired())
            return true;
    }
    static_cast<void>(host);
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

void Expander::Paint(ControlHost& host) const
{
    const ThemePalette& theme = host.GetTheme();
    // A state change in flight draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const D2D1_RECT_F header = HeaderRect();
    const bool rtl           = IsRightToLeft();
    const float hover        = MotionProgress(host, MotionField::Hover);
    const float focus        = theme.highContrast ? MotionRestProgress(MotionField::Focus) : Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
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

    // The header row, start to end: the icon, the title, the summary, the chevron (mirrored in right-to-left flow).
    const float reveal  = MotionProgress(host, MotionField::Reveal);
    const float centerY = (header.top + header.bottom) * 0.5f;
    const auto box      = [&](float fromStart, float width) noexcept
    {
        const float left = rtl ? header.right - fromStart - width : header.left + fromStart;
        return D2D1::RectF(left, header.top, left + width, header.bottom);
    };
    const float chevronStart     = RectWidth(header) - kHeaderPaddingDip - kChevronBoxDip;
    const D2D1_RECT_F chevronBox = box(chevronStart, kChevronBoxDip);
    DrawDisclosureChevron(host,
                          D2D1::RectF(chevronBox.left, centerY - kChevronBoxDip * 0.5f, chevronBox.right, centerY + kChevronBoxDip * 0.5f),
                          Detail::ClampProgress(reveal),
                          style.text,
                          rtl ? ChevronDirection::Left : ChevronDirection::Right);
    float textStart = kHeaderPaddingDip;
    if (! _leadingIcon.empty())
    {
        const D2D1_RECT_F icon = box(textStart, kIconBoxDip);
        DrawCenteredText(host,
                         _leadingIcon,
                         D2D1::RectF(icon.left, centerY - kIconBoxDip * 0.5f, icon.right, centerY + kIconBoxDip * 0.5f),
                         host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body,
                         style.text,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         GetFlowDirection());
        textStart += kIconBoxDip + kHeaderGapDip;
    }
    float textEnd = chevronStart - kHeaderGapDip;
    if (! _summary.empty() && textEnd > textStart)
    {
        const float summaryWidth = (textEnd - textStart) * kSummaryMaxShare;
        DrawCenteredText(host,
                         _summary,
                         box(textEnd - summaryWidth, summaryWidth),
                         FontRole::Small,
                         IsEnabled() ? theme.subduedText : style.text,
                         DWRITE_TEXT_ALIGNMENT_TRAILING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         GetFlowDirection());
        textEnd -= summaryWidth + kHeaderGapDip;
    }
    if (textEnd > textStart && ! _title.empty())
    {
        DrawCenteredText(host,
                         _title,
                         box(textStart, textEnd - textStart),
                         FontRole::Body,
                         style.text,
                         DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         GetFlowDirection());
    }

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
    dc->PushAxisAlignedClip(clip, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    {
        const CountedPaintLayer layer(
            host, *dc, D2D1::LayerParameters1(D2D1::InfiniteRect(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), shown), nullptr);
        paintContent();
    }
    dc->PopAxisAlignedClip();
}

bool Expander::Tick(ControlHost& host, uint64_t nowTickMs)
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    bool more                         = Panel::Tick(host, nowTickMs);
    if (lifetime.expired())
        return false;
    if (_motion)
    {
        // A frame of the reveal repaints the content's place too: a hide draws the content below the header's bounds.
        const auto repaint = [this]() noexcept
        {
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

size_t Expander::GetLogicalChildCount() const noexcept
{
    return _expanded ? Panel::GetLogicalChildCount() : 0u;
}

Control* Expander::GetLogicalChild(size_t index) noexcept
{
    return _expanded ? Panel::GetLogicalChild(index) : nullptr;
}

const Control* Expander::GetLogicalChild(size_t index) const noexcept
{
    return _expanded ? Panel::GetLogicalChild(index) : nullptr;
}

bool Expander::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! IsEnabled() || ! PointInRect(HeaderRect(), point))
        return false;
    if (! FocusControlAndSurvive(host, *this))
        return true;
    _pressed = true;
    host.CaptureMouse(this);
    Invalidate(host);
    return true;
}

bool Expander::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! _pressed)
        return false;
    _pressed = false;
    host.ReleaseMouseCapture();
    Invalidate(host);
    if (PointInRect(HeaderRect(), point))
        static_cast<void>(RequestExpanded(host, ! _expanded));
    return true;
}

void Expander::OnCaptureLost(ControlHost& host)
{
    Panel::OnCaptureLost(host);
    if (std::exchange(_pressed, false))
        RequestInvalidate();
}

bool Expander::OnKeyDown(ControlHost& host, UINT virtualKey, UINT /*modifiers*/)
{
    if (! IsEnabled() || ! HasFocus())
        return false;
    if (virtualKey == VK_RETURN)
    {
        static_cast<void>(RequestExpanded(host, ! _expanded));
        return true;
    }
    if (virtualKey == VK_SPACE)
    {
        // Space toggles at its release, as a button does: a held key repeats no toggle.
        _spacePressed = true;
        return true;
    }
    return false;
}

bool Expander::OnKeyUp(ControlHost& host, UINT virtualKey, UINT /*modifiers*/)
{
    if (virtualKey != VK_SPACE || ! std::exchange(_spacePressed, false))
        return false;
    if (IsEnabled() && HasFocus())
        static_cast<void>(RequestExpanded(host, ! _expanded));
    return true;
}

void Expander::OnFocusChanged(ControlHost& host, bool focused)
{
    Panel::OnFocusChanged(host, focused);
    if (! focused)
        _spacePressed = false;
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
    const UnwalkedContent unwalked(*this);
    Panel::OnHidden();
    unwalked.Reach(*this, lifetime, [](Control& content) noexcept { ControlModelQueryAccess::ChildOnHidden(content); });
    if (! lifetime.expired())
        LandMotion();
}

void Expander::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const UnwalkedContent unwalked(*this);
    Panel::OnFlowDirectionChanged();
    unwalked.Reach(*this, lifetime, [](Control& content) noexcept { ControlModelQueryAccess::ChildOnFlowDirectionChanged(content); });
}

void Expander::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const UnwalkedContent unwalked(*this);
    Panel::OnDensityChanged();
    unwalked.Reach(*this,
                   lifetime,
                   [](Control& content) noexcept
    {
        if (! content.HasExplicitDensity())
            ControlModelQueryAccess::ChildOnDensityChanged(content);
    });
}

void Expander::OnHostDpiChanged(ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const UnwalkedContent unwalked(*this);
    Panel::OnHostDpiChanged(host);
    unwalked.Reach(*this, lifetime, [&host](Control& content) noexcept { ControlModelQueryAccess::ChildOnHostDpiChanged(content, host); });
}

void Expander::PropagateHost(ControlHost* host) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool changed                = host != GetHost();
    const UnwalkedContent unwalked(*this);
    Panel::PropagateHost(host);
    // A collapsed content leaves a host and joins the next one with its Expander: it never keeps a host it is not in.
    unwalked.Reach(*this, lifetime, [host](Control& content) noexcept { ControlModelQueryAccess::ChildPropagateHost(content, host); });
    if (lifetime.expired() || ! changed)
        return;
    // Leaving a host lands the motion; a content whose hide landed is hidden at once there, or at the new host's first tick.
    _pressed      = false;
    _spacePressed = false;
    LandMotion();
    if (! host && ! lifetime.expired())
        SyncContentVisibility();
}
} // namespace DxUi
