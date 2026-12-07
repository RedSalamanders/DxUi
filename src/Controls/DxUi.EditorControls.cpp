#include <DxUi/Failure.h>

#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cwctype>
#include <format>
#include <string>
#include <utility>

#include "Support/Diagnostics.h"

// Editor consumer controls: Splitter, NumericStepper, ColorPicker. See UI_ControlsAndLayout.md.

namespace DxUi
{
namespace
{
constexpr wchar_t kChevronUpGlyph   = L'\xE70E';
constexpr wchar_t kChevronDownGlyph = L'\xE70D';
constexpr float kGripDotRadiusDip   = 1.5f;
constexpr float kGripDotSpacingDip  = 5.0f;
constexpr float kFieldMarkerRadius  = 5.0f;
constexpr double kValueEpsilon      = 1e-9;

[[nodiscard]] float Width(const D2D1_RECT_F& rect) noexcept
{
    return (std::max)(0.0f, rect.right - rect.left);
}

[[nodiscard]] float Height(const D2D1_RECT_F& rect) noexcept
{
    return (std::max)(0.0f, rect.bottom - rect.top);
}

[[nodiscard]] D2D1_RECT_F MirrorRect(const D2D1_RECT_F& rect, const D2D1_RECT_F& within) noexcept
{
    const float left = within.left + (within.right - rect.right);
    return D2D1::RectF(left, rect.top, left + Width(rect), rect.bottom);
}

// GetSolidBrush returns null after a brush failure or device loss; like the shared helpers, skip the draw
// instead of handing Direct2D a null brush.
[[nodiscard]] ID2D1SolidColorBrush* ResolveBrush(ControlHost& host, const D2D1_COLOR_F& color) noexcept
{
    return host.GetDeviceContext() ? host.GetSolidBrush(color) : nullptr;
}

void FillRect(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) noexcept
{
    if (auto* brush = ResolveBrush(host, color))
    {
        host.GetDeviceContext()->FillRectangle(rect, brush);
    }
}

void StrokeRect(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    if (auto* brush = ResolveBrush(host, color))
    {
        host.GetDeviceContext()->DrawRectangle(rect, brush, strokeWidth);
    }
}

void FillCircle(ControlHost& host, D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& color) noexcept
{
    if (auto* brush = ResolveBrush(host, color))
    {
        host.GetDeviceContext()->FillEllipse(D2D1::Ellipse(center, radius, radius), brush);
    }
}

void StrokeCircle(ControlHost& host, D2D1_POINT_2F center, float radius, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    if (auto* brush = ResolveBrush(host, color))
    {
        host.GetDeviceContext()->DrawEllipse(D2D1::Ellipse(center, radius, radius), brush, strokeWidth);
    }
}

void StrokeLine(ControlHost& host, D2D1_POINT_2F from, D2D1_POINT_2F to, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    if (auto* brush = ResolveBrush(host, color))
    {
        host.GetDeviceContext()->DrawLine(from, to, brush, strokeWidth);
    }
}

[[nodiscard]] wil::com_ptr<ID2D1LinearGradientBrush> MakeGradientBrush(
    ID2D1DeviceContext* dc, D2D1_POINT_2F start, D2D1_POINT_2F end, const D2D1_GRADIENT_STOP* stops, UINT32 stopCount) noexcept
{
    wil::com_ptr<ID2D1GradientStopCollection> collection;
    if (! dc || FAILED(CountedCreateGradientStopCollection(dc, stops, stopCount, collection.put())))
    {
        return {};
    }
    wil::com_ptr<ID2D1LinearGradientBrush> brush;
    if (FAILED(CountedCreateLinearGradientBrush(dc, D2D1::LinearGradientBrushProperties(start, end), collection.get(), brush.put())))
    {
        return {};
    }
    return brush;
}

[[nodiscard]] uint8_t Channel(double value) noexcept
{
    return static_cast<uint8_t>((std::clamp)(static_cast<int>(std::lround(value)), 0, 255));
}

[[nodiscard]] uint32_t PackRgb(uint8_t red, uint8_t green, uint8_t blue, uint8_t alpha) noexcept
{
    return (static_cast<uint32_t>(alpha) << 24) | (static_cast<uint32_t>(red) << 16) | (static_cast<uint32_t>(green) << 8) | blue;
}

[[nodiscard]] int HexDigit(wchar_t ch) noexcept
{
    if (ch >= L'0' && ch <= L'9')
    {
        return ch - L'0';
    }
    if (ch >= L'a' && ch <= L'f')
    {
        return 10 + (ch - L'a');
    }
    if (ch >= L'A' && ch <= L'F')
    {
        return 10 + (ch - L'A');
    }
    return -1;
}

// The same number as an IME or a locale keyboard types it: full-width forms, Arabic-Indic and extended
// Arabic-Indic digits, the Arabic decimal separator and the Unicode minus sign read as their ASCII equivalents.
[[nodiscard]] wchar_t NormalizeNumericCharacter(wchar_t ch) noexcept
{
    if (ch >= L'\xFF10' && ch <= L'\xFF19')
    {
        return static_cast<wchar_t>(L'0' + (ch - L'\xFF10'));
    }
    if (ch >= L'\x0660' && ch <= L'\x0669')
    {
        return static_cast<wchar_t>(L'0' + (ch - L'\x0660'));
    }
    if (ch >= L'\x06F0' && ch <= L'\x06F9')
    {
        return static_cast<wchar_t>(L'0' + (ch - L'\x06F0'));
    }
    switch (ch)
    {
        case L'\xFF0B': return L'+';
        case L'\xFF0D':
        case L'\x2212': return L'-';
        case L'\xFF0E':
        case L'\x066B': return L'.';
        case L'\xFF0C': return L',';
        default: return ch;
    }
}

[[nodiscard]] size_t HexDigitCount(std::wstring_view text) noexcept
{
    size_t count = 0;
    for (const wchar_t ch : text)
    {
        if (HexDigit(ch) >= 0)
        {
            ++count;
        }
    }
    return count;
}
} // namespace

// ── Color helpers ────────────────────────────────────────────────────────

HsvColor HsvFromArgb(uint32_t argb, const HsvColor* previous) noexcept
{
    const float red   = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
    const float green = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
    const float blue  = static_cast<float>(argb & 0xFFu) / 255.0f;
    const float high  = (std::max)({red, green, blue});
    const float low   = (std::min)({red, green, blue});
    const float delta = high - low;
    HsvColor result{};
    result.value = high;
    if (high <= 0.0f)
    {
        // Black keeps the previous hue and saturation so the field marker does not jump to the corner.
        result.hue        = previous ? previous->hue : 0.0f;
        result.saturation = previous ? previous->saturation : 0.0f;
        return result;
    }
    result.saturation = delta / high;
    if (delta <= 0.0f)
    {
        result.hue = previous ? previous->hue : 0.0f;
        return result;
    }
    float hue = 0.0f;
    if (high == red)
    {
        hue = 60.0f * std::fmod((green - blue) / delta, 6.0f);
    }
    else if (high == green)
    {
        hue = 60.0f * (((blue - red) / delta) + 2.0f);
    }
    else
    {
        hue = 60.0f * (((red - green) / delta) + 4.0f);
    }
    if (hue < 0.0f)
    {
        hue += 360.0f;
    }
    result.hue = hue >= 360.0f ? 0.0f : hue;
    return result;
}

uint32_t ArgbFromHsv(const HsvColor& hsv, uint8_t alpha) noexcept
{
    const float hue        = std::isfinite(hsv.hue) ? std::fmod(std::fmod(hsv.hue, 360.0f) + 360.0f, 360.0f) : 0.0f;
    const float saturation = std::isfinite(hsv.saturation) ? (std::clamp)(hsv.saturation, 0.0f, 1.0f) : 0.0f;
    const float value      = std::isfinite(hsv.value) ? (std::clamp)(hsv.value, 0.0f, 1.0f) : 0.0f;
    const float chroma     = value * saturation;
    const float sector     = hue / 60.0f;
    const float second     = chroma * (1.0f - std::fabs(std::fmod(sector, 2.0f) - 1.0f));
    float red              = 0.0f;
    float green            = 0.0f;
    float blue             = 0.0f;
    if (sector < 1.0f)
    {
        red   = chroma;
        green = second;
    }
    else if (sector < 2.0f)
    {
        red   = second;
        green = chroma;
    }
    else if (sector < 3.0f)
    {
        green = chroma;
        blue  = second;
    }
    else if (sector < 4.0f)
    {
        green = second;
        blue  = chroma;
    }
    else if (sector < 5.0f)
    {
        red  = second;
        blue = chroma;
    }
    else
    {
        red  = chroma;
        blue = second;
    }
    const float lift = value - chroma;
    return PackRgb(Channel((red + lift) * 255.0), Channel((green + lift) * 255.0), Channel((blue + lift) * 255.0), alpha);
}

std::optional<uint32_t> ParseHexColor(std::wstring_view text) noexcept
{
    while (! text.empty() && std::iswspace(text.front()))
    {
        text.remove_prefix(1);
    }
    while (! text.empty() && std::iswspace(text.back()))
    {
        text.remove_suffix(1);
    }
    if (! text.empty() && text.front() == L'#')
    {
        text.remove_prefix(1);
    }
    if (text.size() != 3 && text.size() != 6)
    {
        return std::nullopt;
    }
    int digits[6]{};
    for (size_t index = 0; index < text.size(); ++index)
    {
        const int digit = HexDigit(text[index]);
        if (digit < 0)
        {
            return std::nullopt;
        }
        digits[index] = digit;
    }
    if (text.size() == 3)
    {
        return PackRgb(static_cast<uint8_t>(digits[0] * 17), static_cast<uint8_t>(digits[1] * 17), static_cast<uint8_t>(digits[2] * 17), 255u);
    }
    return PackRgb(static_cast<uint8_t>(digits[0] * 16 + digits[1]),
                   static_cast<uint8_t>(digits[2] * 16 + digits[3]),
                   static_cast<uint8_t>(digits[4] * 16 + digits[5]),
                   255u);
}

std::wstring FormatHexColor(uint32_t argb)
{
    return std::format(L"#{:02X}{:02X}{:02X}", (argb >> 16) & 0xFFu, (argb >> 8) & 0xFFu, argb & 0xFFu);
}

// ── Splitter ─────────────────────────────────────────────────────────────

namespace
{
// The Splitter's bar as it paints in one state (W5.4): the 1 DIP idle line of a subtle separator, the bar's fill and the
// grip's dots. A part that is not drawn in that state is its color made transparent, so a motion fades it in or out.
struct SplitterLook final
{
    D2D1_COLOR_F line{};
    D2D1_COLOR_F fill{};
    D2D1_COLOR_F grip{};
};

[[nodiscard]] SplitterLook MixSplitterLook(
    const SplitterLook& from, const SplitterLook& to, float t, const SplitterLook& restFrom, const SplitterLook& restTo) noexcept
{
    return SplitterLook{Detail::MixMotionColor(from.line, to.line, t, restFrom.line, restTo.line),
                        Detail::MixMotionColor(from.fill, to.fill, t, restFrom.fill, restTo.fill),
                        Detail::MixMotionColor(from.grip, to.grip, t, restFrom.grip, restTo.grip)};
}
} // namespace

// The Splitter's motion (W5.4): one spring.micro progress per Splitter::MotionField (hover, drag, focus ring).
struct Splitter::Motion final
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

void Splitter::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

Splitter::Splitter()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Splitter);
    SetFocusable(true);
}

float Splitter::MotionRestProgress(MotionField field) const noexcept
{
    return (_motionRest >> static_cast<size_t>(field)) & 1u ? 1.0f : 0.0f;
}

float Splitter::MotionProgress(const ControlHost& host, MotionField field) const noexcept
{
    if (_motion)
        return _motion->fields[static_cast<size_t>(field)].Value(host);
    return MotionRestProgress(field);
}

void Splitter::MoveMotion(MotionField field, bool on) noexcept
{
    constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
    const auto index                    = static_cast<size_t>(field);
    const auto bit                      = static_cast<uint8_t>(1u << index);
    const bool wasOn                    = (_motionRest & bit) != 0u;
    ControlHost* const host             = GetHost();
    // Focus lands in High Contrast, where the ring does not fade (Paint draws it at its target there).
    const bool land = Detail::StateChangeLandsAtOnce(host, *this) || (field == MotionField::Focus && host->GetTheme().highContrast);
    _motionRest     = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
    if (! _motion)
    {
        // No block: every field shows its target already. A change that lands needs none; the first motion allocates it,
        // each other field at rest on its target and this one where it was.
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
            _motion->fields[other] = Detail::AnimatedFloat(other == index ? (wasOn ? 1.0f : 0.0f) : (((_motionRest >> other) & 1u) ? 1.0f : 0.0f), token);
    }
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fields[index], on ? 1.0f : 0.0f, token, land, Affects::Paint));
}

bool Splitter::Tick(ControlHost& host, uint64_t nowTickMs)
{
    if (! _motion)
        return false;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // Once every field has landed the block is released: _motionRest holds each field's target.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void Splitter::OnFocusChanged(ControlHost& host, bool focused)
{
    Control::OnFocusChanged(host, focused);
    MoveMotion(MotionField::Focus, focused);
}

void Splitter::OnHoverChanged(ControlHost& host, bool hovered)
{
    Control::OnHoverChanged(host, hovered);
    MoveMotion(MotionField::Hover, hovered);
}

void Splitter::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps ticking on a disabled separator: its fields land on their targets.
    if (! enabled)
    {
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    }
}

void Splitter::SetOrientation(SplitterOrientation orientation) noexcept
{
    // The separator's hit band moves (GetHitBounds), and the position's limits are along the other axis (RangeValue).
    AssignAccess::Assign(
        *this, HitRevisionSite::SplitterGeometry, _orientation, orientation, Affects::Paint | Affects::Hit | Affects::SemanticValue, [this]() noexcept {
        _positionDip = ClampPosition(_positionDip);
    });
}

SplitterOrientation Splitter::GetOrientation() const noexcept
{
    return _orientation;
}

void Splitter::SetThickness(float thicknessDip) noexcept
{
    if (! std::isfinite(thicknessDip) || thicknessDip < 1.0f)
    {
        return;
    }
    AssignAccess::Assign(
        *this, HitRevisionSite::SplitterGeometry, _thicknessDip, thicknessDip, Affects::Paint | Affects::Hit | Affects::SemanticValue, [this]() noexcept {
        _positionDip = ClampPosition(_positionDip);
    });
}

float Splitter::GetThickness() const noexcept
{
    return _thicknessDip;
}

void Splitter::SetMinimumFirstPane(float minimumDip) noexcept
{
    if (! std::isfinite(minimumDip) || minimumDip < 0.0f)
    {
        return;
    }
    AssignAccess::Assign(
        *this, HitRevisionSite::SplitterGeometry, _minimumFirstDip, minimumDip, Affects::Paint | Affects::Hit | Affects::SemanticValue, [this]() noexcept {
        _positionDip = ClampPosition(_positionDip);
    });
}

float Splitter::GetMinimumFirstPane() const noexcept
{
    return _minimumFirstDip;
}

void Splitter::SetMinimumSecondPane(float minimumDip) noexcept
{
    if (! std::isfinite(minimumDip) || minimumDip < 0.0f)
    {
        return;
    }
    AssignAccess::Assign(
        *this, HitRevisionSite::SplitterGeometry, _minimumSecondDip, minimumDip, Affects::Paint | Affects::Hit | Affects::SemanticValue, [this]() noexcept {
        _positionDip = ClampPosition(_positionDip);
    });
}

float Splitter::GetMinimumSecondPane() const noexcept
{
    return _minimumSecondDip;
}

float Splitter::Extent() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    return _orientation == SplitterOrientation::Vertical ? Width(bounds) : Height(bounds);
}

float Splitter::ClampPosition(float positionDip) const noexcept
{
    if (! std::isfinite(positionDip))
    {
        return _positionDip;
    }
    const float extent = Extent();
    if (extent <= 0.0f)
    {
        // No bounds yet: keep the requested position so a persisted value survives until the first layout.
        return (std::max)(_minimumFirstDip, positionDip);
    }
    const float maximum = (std::max)(_minimumFirstDip, extent - _thicknessDip - _minimumSecondDip);
    // An extent too small for both minimums still keeps the separator inside the control: the first pane gives way
    // rather than overflowing and inverting the separator rectangle.
    return (std::min)((std::clamp)(positionDip, _minimumFirstDip, maximum), (std::max)(0.0f, extent - _thicknessDip));
}

void Splitter::SetPosition(float positionDip) noexcept
{
    const Failure::Scope outerFailureScope;
    AssignAccess::Assign(*this,
                         HitRevisionSite::SplitterPosition,
                         _positionDip,
                         ClampPosition(positionDip),
                         Affects::Paint | Affects::Hit | Affects::SemanticValue,
                         []() noexcept {});
}

float Splitter::GetPosition() const noexcept
{
    return _positionDip;
}

bool Splitter::RequestPosition(ControlHost& host, float positionDip) noexcept
{
    if (! IsEnabled() || _dragging || ! std::isfinite(positionDip))
    {
        return false;
    }
    const float clamped = ClampPosition(positionDip);
    if (clamped == _positionDip)
    {
        return true;
    }
    _positionDip = clamped;
    NoteHitTestChange(*this, HitRevisionSite::SplitterPosition);
    Invalidate(host);
    NotifyChange(SplitterChangePhase::Commit);
    return true;
}

void Splitter::SetOnChange(std::function<void(SplitterChange)> onChange)
{
    ReplaceControlCallback(_onChange, std::move(onChange));
}

bool Splitter::IsDragging() const noexcept
{
    return _dragging;
}

D2D1_RECT_F Splitter::GetSeparatorBounds() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    if (_orientation == SplitterOrientation::Horizontal)
    {
        const float top = bounds.top + _positionDip;
        return D2D1::RectF(bounds.left, top, bounds.right, (std::min)(bounds.bottom, top + _thicknessDip));
    }
    if (IsRightToLeft())
    {
        const float right = bounds.right - _positionDip;
        return D2D1::RectF((std::max)(bounds.left, right - _thicknessDip), bounds.top, right, bounds.bottom);
    }
    const float left = bounds.left + _positionDip;
    return D2D1::RectF(left, bounds.top, (std::min)(bounds.right, left + _thicknessDip), bounds.bottom);
}

D2D1_RECT_F Splitter::GetFirstPaneBounds() const noexcept
{
    const D2D1_RECT_F bounds    = GetBounds();
    const D2D1_RECT_F separator = GetSeparatorBounds();
    if (_orientation == SplitterOrientation::Horizontal)
    {
        return D2D1::RectF(bounds.left, bounds.top, bounds.right, separator.top);
    }
    if (IsRightToLeft())
    {
        return D2D1::RectF(separator.right, bounds.top, bounds.right, bounds.bottom);
    }
    return D2D1::RectF(bounds.left, bounds.top, separator.left, bounds.bottom);
}

D2D1_RECT_F Splitter::GetSecondPaneBounds() const noexcept
{
    const D2D1_RECT_F bounds    = GetBounds();
    const D2D1_RECT_F separator = GetSeparatorBounds();
    if (_orientation == SplitterOrientation::Horizontal)
    {
        return D2D1::RectF(bounds.left, separator.bottom, bounds.right, bounds.bottom);
    }
    if (IsRightToLeft())
    {
        return D2D1::RectF(bounds.left, bounds.top, separator.left, bounds.bottom);
    }
    return D2D1::RectF(separator.right, bounds.top, bounds.right, bounds.bottom);
}

D2D1_RECT_F Splitter::GetHitBounds() const noexcept
{
    const D2D1_RECT_F bounds    = GetBounds();
    const D2D1_RECT_F separator = GetSeparatorBounds();
    if (Extent() <= 0.0f)
    {
        return D2D1::RectF();
    }
    const D2D1_RECT_F inflated =
        _orientation == SplitterOrientation::Horizontal ? InflateRect(separator, 0.0f, kHitSlopDip) : InflateRect(separator, kHitSlopDip, 0.0f);
    return D2D1::RectF((std::max)(bounds.left, inflated.left),
                       (std::max)(bounds.top, inflated.top),
                       (std::min)(bounds.right, inflated.right),
                       (std::min)(bounds.bottom, inflated.bottom));
}

float Splitter::PointerAxis(D2D1_POINT_2F point) const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    if (_orientation == SplitterOrientation::Horizontal)
    {
        return point.y - bounds.top;
    }
    return IsRightToLeft() ? (bounds.right - point.x) : (point.x - bounds.left);
}

void Splitter::SetSubtle(bool subtle) noexcept
{
    Assign(_subtle, subtle, Affects::Paint);
}

bool Splitter::IsSubtle() const noexcept
{
    return _subtle;
}

void Splitter::Paint(ControlHost& host) const
{
    const ThemePalette& theme   = host.GetTheme();
    const D2D1_RECT_F separator = GetSeparatorBounds();
    if (Width(separator) <= 0.0f || Height(separator) <= 0.0f)
    {
        return;
    }
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes.
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const bool keyboardFocus = host.IsKeyboardFocusVisible();
    const bool subtle        = _subtle && ! theme.highContrast;
    // The bar in one state: hovered, dragged, focused. A subtle separator shows only its idle line until it is hovered,
    // dragged or keyboard-focused.
    const auto resolve = [&](bool hovered, bool dragging, bool focused) noexcept
    {
        SplitterLook look{};
        look.fill = theme.border;
        if (! IsEnabled())
            look.fill = BlendColor(theme.windowBackground, theme.border, theme.dark ? 0.6f : 0.5f);
        else if (dragging)
            look.fill = theme.accent;
        else if (hovered)
            look.fill = BlendColor(theme.border, theme.accent, 0.5f);
        look.grip                = dragging ? theme.selectionText : (IsEnabled() ? theme.subduedText : theme.disabledText);
        const bool handleShown   = ! subtle || hovered || dragging || (focused && keyboardFocus);
        look.line                = Detail::ShownColor(theme.border, subtle && ! handleShown);
        look.fill                = Detail::ShownColor(look.fill, handleShown);
        look.grip                = Detail::ShownColor(look.grip, handleShown);
        return look;
    };
    // Each field's progress mixes the bar resolved at its two ends, each color in the space of its ends at rest (W5.4).
    // In High Contrast the focus ring does not fade: it is drawn at its target.
    const float hover        = MotionProgress(host, MotionField::Hover);
    const float press        = MotionProgress(host, MotionField::Press);
    const float focus        = theme.highContrast ? MotionRestProgress(MotionField::Focus) : Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
    const bool hoverRest     = MotionRestProgress(MotionField::Hover) > 0.0f;
    const bool pressRest     = MotionRestProgress(MotionField::Press) > 0.0f;
    const bool focusRest     = MotionRestProgress(MotionField::Focus) > 0.0f;
    const auto atFocusEnd    = [&](bool focused)
    {
        return Detail::ResolveMixed([&](bool hovered, bool dragging) noexcept { return resolve(hovered, dragging, focused); },
                                    [&](bool hovered, bool dragging) noexcept { return resolve(hovered, dragging, focusRest); },
                                    MixSplitterLook,
                                    hover,
                                    MotionRestProgress(MotionField::Hover),
                                    press);
    };
    const SplitterLook look = focus <= 0.0f   ? atFocusEnd(false)
                              : focus >= 1.0f ? atFocusEnd(true)
                                              : MixSplitterLook(atFocusEnd(false),
                                                                atFocusEnd(true),
                                                                focus,
                                                                resolve(hoverRest, pressRest, false),
                                                                resolve(hoverRest, pressRest, true));
    if (look.line.a > 0.0f)
    {
        if (_orientation == SplitterOrientation::Horizontal)
            FillRect(host, D2D1::RectF(separator.left, separator.top, separator.right, separator.top + 1.f), look.line);
        else
            FillRect(host, D2D1::RectF(separator.left, separator.top, separator.left + 1.f, separator.bottom), look.line);
    }
    if (look.fill.a > 0.0f)
        FillRect(host, separator, look.fill);
    if (look.grip.a > 0.0f)
    {
        const D2D1_POINT_2F center = D2D1::Point2F((separator.left + separator.right) * 0.5f, (separator.top + separator.bottom) * 0.5f);
        const bool horizontalGrip  = _orientation == SplitterOrientation::Horizontal;
        for (int index = -1; index <= 1; ++index)
        {
            const float offset       = static_cast<float>(index) * kGripDotSpacingDip;
            const D2D1_POINT_2F spot = horizontalGrip ? D2D1::Point2F(center.x + offset, center.y) : D2D1::Point2F(center.x, center.y + offset);
            FillCircle(host, spot, kGripDotRadiusDip, look.grip);
        }
    }
    // The ring fades in and out with the focus progress (W5.4: spring.micro opacity), while the keyboard cue shows.
    if ((HasFocus() || focus > 0.0f) && keyboardFocus)
    {
        PaintFocusRing(host, separator, 2.0f, focus);
    }
}

bool Splitter::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (! IsEnabled() || rightButton || ! PointInRect(GetHitBounds(), point))
    {
        return false;
    }
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    _dragging             = true;
    _dragStartPositionDip = _positionDip;
    _dragPointerOffsetDip = PointerAxis(point) - _positionDip;
    MoveMotion(MotionField::Press, true);
    host.CaptureMouse(this);
    Invalidate(host);
    return true;
}

bool Splitter::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    if (! _dragging)
    {
        return false;
    }
    const float next = ClampPosition(PointerAxis(point) - _dragPointerOffsetDip);
    if (next != _positionDip)
    {
        _positionDip = next;
        Invalidate(host);
        NotifyChange(SplitterChangePhase::Preview);
    }
    return true;
}

bool Splitter::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    if (rightButton || ! _dragging)
    {
        return false;
    }
    const auto life = GetLifetimeToken();
    OnMouseMove(host, point, modifiers);
    if (life.expired())
    {
        return true;
    }
    _dragging = false;
    MoveMotion(MotionField::Press, false);
    host.ReleaseMouseCapture();
    Invalidate(host);
    NotifyChange(SplitterChangePhase::Commit);
    return true;
}

bool Splitter::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    if (! IsEnabled())
    {
        return false;
    }
    if (virtualKey == VK_ESCAPE && _dragging)
    {
        const auto releaseCapture = ReleaseUnchangedCaptureOnExit(host, *this);
        OnCaptureLost(host);
        return true;
    }
    if (_dragging)
    {
        return false;
    }
    const float step      = ModifiersContainShift(modifiers) ? kKeyboardLargeStepDip : kKeyboardStepDip;
    const bool horizontal = _orientation == SplitterOrientation::Vertical;
    const bool rtl        = IsRightToLeft();
    float target          = _positionDip;
    switch (virtualKey)
    {
        case VK_LEFT:
            if (! horizontal)
            {
                return false;
            }
            target += rtl ? step : -step;
            break;
        case VK_RIGHT:
            if (! horizontal)
            {
                return false;
            }
            target += rtl ? -step : step;
            break;
        case VK_UP:
            if (horizontal)
            {
                return false;
            }
            target -= step;
            break;
        case VK_DOWN:
            if (horizontal)
            {
                return false;
            }
            target += step;
            break;
        case VK_HOME: target = _minimumFirstDip; break;
        case VK_END: target = Extent(); break;
        default: return false;
    }
    const float clamped = ClampPosition(target);
    if (clamped != _positionDip)
    {
        _positionDip = clamped;
        Invalidate(host);
        NotifyChange(SplitterChangePhase::Commit);
    }
    return true;
}

void Splitter::OnCaptureLost(ControlHost& host)
{
    if (! _dragging)
    {
        return;
    }
    _dragging    = false;
    _positionDip = ClampPosition(_dragStartPositionDip);
    MoveMotion(MotionField::Press, false);
    Invalidate(host);
    NotifyChange(SplitterChangePhase::Cancel);
}

void Splitter::OnBoundsChanged() noexcept
{
    Control::OnBoundsChanged();
    _positionDip = ClampPosition(_positionDip);
    // Its range follows its extent and the clamp may move its position: what UI Automation reads of its value changed with
    // its bounds, so the record is marked here (W8.2), as any control whose record follows its bounds declares it.
    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
}

WindowHostCursorKind Splitter::ResolveCursorKind(ControlHost& /*host*/, D2D1_POINT_2F pointDip) const noexcept
{
    if (! IsEnabled() || (! _dragging && ! PointInRect(GetHitBounds(), pointDip)))
    {
        return WindowHostCursorKind::Default;
    }
    return _orientation == SplitterOrientation::Vertical ? WindowHostCursorKind::HorizontalResize : WindowHostCursorKind::VerticalResize;
}

void Splitter::NotifyChange(SplitterChangePhase phase) noexcept
{
    const Failure::Scope outerFailureScope;
    // Every drag, key and cancel that moved the separator announces it here: its hit band moved with it.
    NoteHitTestChange(*this, HitRevisionSite::SplitterPosition); // marks the separator's rectangle (InvalidateHitTest)
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // A preview publishes the position and the moved separator's rectangle for this control alone (W8.2): no whole-window build
    // runs while the separator follows the pointer. The commit, a key step and a cancellation publish the whole window once,
    // after the application has laid its panes out for the final position.
    if (phase == SplitterChangePhase::Preview)
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
    try
    {
        const auto changed = _onChange;
        const float value  = _positionDip;
        if (changed)
        {
            (*changed)({phase, value});
        }
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    if (phase != SplitterChangePhase::Preview && ! lifetime.expired())
        if (ControlHost* const host = GetHost())
            RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
}

// ── NumericStepper ───────────────────────────────────────────────────────

NumericStepper::NumericStepper()
{
    _field     = AddChild<TextField>();
    _increment = AddChild<Button>(std::wstring(1, kChevronUpGlyph));
    _decrement = AddChild<Button>(std::wstring(1, kChevronDownGlyph));
    _field->SetInputScope(TextInputScope::Number);
    _increment->SetVariant(ButtonVariant::IconOnly);
    _decrement->SetVariant(ButtonVariant::IconOnly);
    _increment->SetFocusable(false);
    _decrement->SetFocusable(false);
    SetStepButtonNames(L"Increase", L"Decrease");
    _increment->SetOnClick([this]
    {
        if (ControlHost* host = GetHost())
        {
            Nudge(*host, +1, false);
        }
        else
        {
            ApplyValue(nullptr, _value + _step, NumericStepperChangePhase::Commit);
        }
    });
    _decrement->SetOnClick([this]
    {
        if (ControlHost* host = GetHost())
        {
            Nudge(*host, -1, false);
        }
        else
        {
            ApplyValue(nullptr, _value - _step, NumericStepperChangePhase::Commit);
        }
    });
    _field->SetOnTextChanged([this](std::wstring_view text)
    {
        if (_syncing)
        {
            return;
        }
        // Typing needs focus. A change without it (UI Automation's ValuePattern, SetTextAndNotify) gets no later
        // Enter or focus loss, so it is committed (or reverted) at once instead of leaving an edit open.
        const bool typing                  = _field->HasFocus();
        const std::optional<double> parsed = ParseValue(text);
        if (! parsed.has_value())
        {
            if (! typing)
            {
                static_cast<void>(CommitEdit(GetHost()));
            }
            return;
        }
        if (! _editing)
        {
            _editing       = true;
            _editPreviewed = false;
            _editStart     = _value;
        }
        const double clamped = ClampValue(parsed.value());
        if (std::fabs(clamped - _value) > kValueEpsilon)
        {
            _value          = clamped;
            _editPreviewed  = true;
            const auto life = GetLifetimeToken();
            NotifyChange(NumericStepperChangePhase::Preview);
            if (life.expired())
            {
                return;
            }
        }
        if (! typing)
        {
            static_cast<void>(CommitEdit(GetHost()));
        }
    });
    _field->SetOnPreviewKeyDown([this](ControlHost& host, UINT virtualKey, UINT modifiers) -> bool
    {
        switch (virtualKey)
        {
            case VK_UP: Nudge(host, +1, ModifiersContainShift(modifiers)); return true;
            case VK_DOWN: Nudge(host, -1, ModifiersContainShift(modifiers)); return true;
            case VK_ESCAPE:
                if (! _editing)
                {
                    return false;
                }
                CancelEdit(&host);
                return true;
            default: return false;
        }
    });
    _field->SetOnSubmitted([this] { static_cast<void>(CommitEdit(GetHost())); });
    _field->SetOnBlur([this] { static_cast<void>(CommitEdit(GetHost())); });
    SyncText();
}

void NumericStepper::SetStepButtonNames(std::wstring increaseName, std::wstring decreaseName)
{
    const auto lifetime = GetLifetimeToken();
    _increment->SetAccessibleName(std::move(increaseName));
    if (! lifetime.expired())
        _decrement->SetAccessibleName(std::move(decreaseName));
}

void NumericStepper::SetLabel(std::wstring label, float widthDip)
{
    // The label names the field part, which publishes its own name. Naming the part and arranging the parts run their own
    // routing (an embedded host's callbacks can retire this stepper), so they follow Assign, each behind a lifetime check.
    const auto lifetime = GetLifetimeToken();
    if (! Assign(std::tie(_label, _labelWidthDip),
                 std::tuple<std::wstring, float>(std::move(label), std::isfinite(widthDip) ? (std::max)(0.0f, widthDip) : 0.0f),
                 Affects::Layout | Affects::Paint) ||
        lifetime.expired())
        return;
    _field->SetAccessibleName(_label);
    if (! lifetime.expired())
        Arrange();
}

std::wstring_view NumericStepper::GetLabel() const noexcept
{
    return _label;
}

void NumericStepper::SetUnit(std::wstring unit, float widthDip)
{
    // Arranging moves the parts, whose bounds changes can run an embedded host's callbacks: it follows Assign's routing,
    // behind a lifetime check, as before Assign.
    const auto lifetime = GetLifetimeToken();
    if (Assign(std::tie(_unit, _unitWidthDip),
               std::tuple<std::wstring, float>(std::move(unit), std::isfinite(widthDip) ? (std::max)(0.0f, widthDip) : 0.0f),
               Affects::Layout | Affects::Paint) &&
        ! lifetime.expired())
        Arrange();
}

std::wstring_view NumericStepper::GetUnit() const noexcept
{
    return _unit;
}

void NumericStepper::SetMinimum(double minimum) noexcept
{
    if (! std::isfinite(minimum))
    {
        return;
    }
    // The value is clamped into the new range as SetValue does (which keeps an edit in progress, ExplicitStateMachines 1.15).
    Assign(std::tie(_minimum, _maximum), std::tuple<double, double>(minimum, (std::max)(_maximum, minimum)), Affects::Paint, [this]() noexcept {
        SetValue(_value);
    });
}

double NumericStepper::GetMinimum() const noexcept
{
    return _minimum;
}

void NumericStepper::SetMaximum(double maximum) noexcept
{
    if (! std::isfinite(maximum))
    {
        return;
    }
    Assign(std::tie(_maximum, _minimum), std::tuple<double, double>(maximum, (std::min)(_minimum, maximum)), Affects::Paint, [this]() noexcept {
        SetValue(_value);
    });
}

double NumericStepper::GetMaximum() const noexcept
{
    return _maximum;
}

void NumericStepper::SetStep(double step) noexcept
{
    if (std::isfinite(step) && step > 0.0)
    {
        // Read by the next arrow key or wheel step.
        Assign(_step, step, Affects::None);
    }
}

double NumericStepper::GetStep() const noexcept
{
    return _step;
}

void NumericStepper::SetLargeStep(double step) noexcept
{
    if (std::isfinite(step) && step > 0.0)
    {
        // Read by the next page key.
        Assign(_largeStep, step, Affects::None);
    }
}

double NumericStepper::GetLargeStep() const noexcept
{
    return _largeStep;
}

void NumericStepper::SetDecimals(uint8_t decimals) noexcept
{
    // The value is what the text shows: re-round it to the new precision, silently like SetValue.
    Assign(_decimals, (std::min)(decimals, static_cast<uint8_t>(6)), Affects::Paint, [this]() noexcept { SetValue(_value); });
}

uint8_t NumericStepper::GetDecimals() const noexcept
{
    return _decimals;
}

double NumericStepper::ClampValue(double value) const noexcept
{
    if (! std::isfinite(value))
    {
        return _value;
    }
    // The value is what the text shows: round to the displayed decimals before clamping.
    const double unit    = std::pow(10.0, static_cast<double>(_decimals));
    const double rounded = std::round(value * unit) / unit;
    return (std::clamp)(rounded, _minimum, _maximum);
}

void NumericStepper::SetValue(double value) noexcept
{
    const double target = ClampValue(value);
    if (_editing)
    {
        // Two-way bindings echo Preview. Preserve that edit, including its spelling, caret and terminal event.
        if (std::fabs(target - _value) <= kValueEpsilon)
        {
            return;
        }
        const auto lifetime   = GetLifetimeToken();
        const double restored = ClampValue(_editStart);
        const bool previewed  = _editPreviewed;
        _value                = restored;
        _editing              = false;
        _editPreviewed        = false;
        SyncText();
        if (lifetime.expired())
        {
            return;
        }
        if (previewed)
        {
            NotifyChange(NumericStepperChangePhase::Cancel);
            if (lifetime.expired() || _editing || std::fabs(_value - restored) > kValueEpsilon)
            {
                // A cancellation observer may retire this control or publish a newer value/draft.
                return;
            }
        }
    }
    _value              = ClampValue(target);
    _editing            = false;
    _editPreviewed      = false;
    const auto lifetime = GetLifetimeToken();
    SyncText();
    if (! lifetime.expired())
    {
        RequestInvalidate();
    }
}

double NumericStepper::GetValue() const noexcept
{
    return _value;
}

bool NumericStepper::RequestValue(ControlHost& host, double value) noexcept
{
    if (! IsEnabled() || ! std::isfinite(value))
    {
        return false;
    }
    ApplyValue(&host, value, NumericStepperChangePhase::Commit);
    return true;
}

bool NumericStepper::Nudge(ControlHost& host, int direction, bool large) noexcept
{
    if (! IsEnabled() || direction == 0)
    {
        return false;
    }
    const double amount = (large ? _largeStep : _step) * (direction > 0 ? 1.0 : -1.0);
    double target       = ClampValue(_value + amount);
    if (std::fabs(target - _value) <= kValueEpsilon)
    {
        // A step finer than the shown decimals rounds back to the current value; move one shown unit instead
        // of refusing in one direction only. The limits still refuse.
        const double unit = std::pow(10.0, -static_cast<double>(_decimals));
        target            = ClampValue(_value + (direction > 0 ? unit : -unit));
    }
    if (std::fabs(target - _value) <= kValueEpsilon)
    {
        return false;
    }
    ApplyValue(&host, target, NumericStepperChangePhase::Commit);
    return true;
}

void NumericStepper::ApplyValue(ControlHost* host, double value, NumericStepperChangePhase phase) noexcept
{
    const double clamped = ClampValue(value);
    const bool changed   = std::fabs(clamped - _value) > kValueEpsilon;
    // An open edit that already previewed this value still needs its terminal Commit.
    const bool previewed = _editing && _editPreviewed;
    _value               = clamped;
    _editing             = false;
    _editPreviewed       = false;
    SyncText();
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }
    if (changed || previewed || phase != NumericStepperChangePhase::Commit)
    {
        NotifyChange(phase);
    }
}

void NumericStepper::SetOnChange(std::function<void(NumericStepperChange)> onChange)
{
    ReplaceControlCallback(_onChange, std::move(onChange));
}

bool NumericStepper::IsEditing() const noexcept
{
    return _editing;
}

TextField& NumericStepper::Field() noexcept
{
    return *_field;
}

const TextField& NumericStepper::Field() const noexcept
{
    return *_field;
}

std::unique_ptr<Control> NumericStepper::TakeChild(size_t /*index*/) noexcept
{
    // The parts' pointers are used for the stepper's whole life; one taken out would leave Field() dangling.
    return {};
}

void NumericStepper::ClearChildren() noexcept
{
}

Button& NumericStepper::IncrementButton() noexcept
{
    return *_increment;
}

Button& NumericStepper::DecrementButton() noexcept
{
    return *_decrement;
}

std::wstring NumericStepper::FormatValue(double value) const
{
    double rounded    = value;
    const double unit = std::pow(10.0, static_cast<double>(_decimals));
    rounded           = std::round(value * unit) / unit;
    if (std::fabs(rounded) < 0.5 / unit)
    {
        rounded = 0.0; // never "-0"
    }
    return std::format(L"{:.{}f}", rounded, static_cast<int>(_decimals));
}

std::optional<double> NumericStepper::ParseValue(std::wstring_view text) noexcept
{
    while (! text.empty() && std::iswspace(text.front()))
    {
        text.remove_prefix(1);
    }
    while (! text.empty() && std::iswspace(text.back()))
    {
        text.remove_suffix(1);
    }
    if (text.empty() || text.size() > 32)
    {
        return std::nullopt;
    }
    char narrow[33]{};
    size_t length = 0;
    bool sawDigit = false;
    bool sawPoint = false;
    for (size_t index = 0; index < text.size(); ++index)
    {
        wchar_t ch = NormalizeNumericCharacter(text[index]);
        if (ch == L',')
        {
            ch = L'.';
        }
        if ((ch == L'+' || ch == L'-') && index == 0)
        {
            if (ch == L'-')
            {
                narrow[length++] = '-'; // from_chars accepts no leading '+'
            }
            continue;
        }
        if (ch == L'.')
        {
            if (sawPoint)
            {
                return std::nullopt;
            }
            sawPoint         = true;
            narrow[length++] = '.';
            continue;
        }
        if (ch < L'0' || ch > L'9')
        {
            return std::nullopt;
        }
        sawDigit         = true;
        narrow[length++] = static_cast<char>(ch);
    }
    if (! sawDigit)
    {
        return std::nullopt;
    }
    double value                        = 0.0;
    const std::from_chars_result result = std::from_chars(narrow, narrow + length, value);
    if (result.ec != std::errc{} || result.ptr != narrow + length || ! std::isfinite(value))
    {
        return std::nullopt;
    }
    return value;
}

void NumericStepper::SyncText()
{
    const Failure::Scope outerFailureScope;
    // SetText resets the caret and undo history and republishes the host's accessibility snapshot; an unchanged
    // text (the common case while a picker drag moves another channel) needs none of that.
    std::wstring text = FormatValue(_value);
    if (_field->GetText() == text)
    {
        return;
    }
    _syncing = true;
    _field->SetText(std::move(text));
    _syncing = false;
}

bool NumericStepper::CommitEdit(ControlHost* host) noexcept
{
    const Failure::Scope outerFailureScope;
    const std::optional<double> parsed = ParseValue(_field->GetText());
    if (! _editing)
    {
        if (! parsed.has_value() || std::fabs(ClampValue(parsed.value()) - _value) > kValueEpsilon)
        {
            SyncText();
        }
        return false;
    }
    if (! parsed.has_value())
    {
        // Text that does not parse reverts to the committed value. Ending the edit as a cancel tells a consumer
        // that applied the earlier preview to restore it, rather than committing a value the field no longer shows.
        CancelEdit(host);
        return false;
    }
    const double start   = _editStart;
    const double value   = ClampValue(parsed.value());
    const bool previewed = _editPreviewed;
    _value               = value;
    _editing             = false;
    _editPreviewed       = false;
    SyncText();
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }
    // An edit that previewed and came back to its start value still ends with a Commit, so every preview is
    // followed by a terminal Commit or Cancel.
    if (std::fabs(value - start) > kValueEpsilon || previewed)
    {
        NotifyChange(NumericStepperChangePhase::Commit);
        return true;
    }
    return false;
}

void NumericStepper::CancelEdit(ControlHost* host) noexcept
{
    if (! _editing)
    {
        SyncText();
        return;
    }
    _value         = ClampValue(_editStart);
    _editing       = false;
    _editPreviewed = false;
    SyncText();
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }
    NotifyChange(NumericStepperChangePhase::Cancel);
}

void NumericStepper::NotifyChange(NumericStepperChangePhase phase) noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        const auto changed = _onChange;
        const double value = _value;
        if (changed)
        {
            (*changed)({phase, value});
        }
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}

void NumericStepper::Arrange() noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    const float width        = Width(bounds);
    const float height       = Height(bounds);
    if (! _field || ! _increment || ! _decrement)
    {
        return;
    }
    float left      = bounds.left;
    float right     = bounds.right;
    const float mid = bounds.top + height * 0.5f;
    if (_labelWidthDip > 0.0f)
    {
        left += _labelWidthDip + kGapDip;
    }
    const float buttonWidth = (std::min)(kButtonWidthDip, width);
    D2D1_RECT_F increment   = D2D1::RectF(right - buttonWidth, bounds.top, right, mid);
    D2D1_RECT_F decrement   = D2D1::RectF(right - buttonWidth, mid, right, bounds.bottom);
    right                   = increment.left - kGapDip;
    if (_unitWidthDip > 0.0f)
    {
        right -= _unitWidthDip + kGapDip;
    }
    D2D1_RECT_F field = D2D1::RectF(left, bounds.top, (std::max)(left, right), bounds.bottom);
    if (IsRightToLeft())
    {
        field     = MirrorRect(field, bounds);
        increment = MirrorRect(increment, bounds);
        decrement = MirrorRect(decrement, bounds);
    }
    _field->SetBounds(field);
    _increment->SetBounds(increment);
    _decrement->SetBounds(decrement);
}

void NumericStepper::Paint(ControlHost& host) const
{
    const Failure::Scope outerFailureScope;
    const ThemePalette& theme = host.GetTheme();
    const D2D1_RECT_F bounds  = GetBounds();
    const D2D1_COLOR_F text   = IsEnabled() ? theme.text : theme.disabledText;
    const D2D1_COLOR_F subtle = IsEnabled() ? theme.subduedText : theme.disabledText;
    const bool rtl            = IsRightToLeft();
    if (_labelWidthDip > 0.0f && ! _label.empty())
    {
        D2D1_RECT_F label = D2D1::RectF(bounds.left, bounds.top, bounds.left + _labelWidthDip, bounds.bottom);
        if (rtl)
        {
            label = MirrorRect(label, bounds);
        }
        // The format reads in the flow direction, so leading is the start side.
        DrawCenteredText(
            host, _label, label, FontRole::Body, text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, GetFlowDirection());
    }
    if (_unitWidthDip > 0.0f && ! _unit.empty() && _field)
    {
        const D2D1_RECT_F field = _field->GetBounds();
        D2D1_RECT_F unit        = rtl ? D2D1::RectF(field.left - kGapDip - _unitWidthDip, bounds.top, field.left - kGapDip, bounds.bottom)
                                      : D2D1::RectF(field.right + kGapDip, bounds.top, field.right + kGapDip + _unitWidthDip, bounds.bottom);
        DrawCenteredText(
            host, _unit, unit, FontRole::Small, subtle, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, GetFlowDirection());
    }
    Panel::Paint(host);
}

void NumericStepper::OnBoundsChanged() noexcept
{
    Panel::OnBoundsChanged();
    Arrange();
}

void NumericStepper::OnEnabledChanged(bool enabled) noexcept
{
    Panel::OnEnabledChanged(enabled);
    if (_field)
    {
        _field->SetEnabled(enabled);
    }
    if (_increment)
    {
        _increment->SetEnabled(enabled);
    }
    if (_decrement)
    {
        _decrement->SetEnabled(enabled);
    }
}

void NumericStepper::OnFlowDirectionChanged() noexcept
{
    Panel::OnFlowDirectionChanged();
    Arrange();
}

// ── ColorPicker ──────────────────────────────────────────────────────────

ColorPicker::ColorPicker()
{
    const Failure::Scope outerFailureScope;
    SetFocusable(true);
    _red    = AddChild<NumericStepper>();
    _green  = AddChild<NumericStepper>();
    _blue   = AddChild<NumericStepper>();
    _hex    = AddChild<TextField>();
    _ok     = AddChild<Button>(_labels.ok);
    _cancel = AddChild<Button>(_labels.cancel);
    _ok->SetPrimary(true);
    for (NumericStepper* stepper : {_red, _green, _blue})
    {
        stepper->SetMinimum(0.0);
        stepper->SetMaximum(255.0);
        stepper->SetStep(1.0);
        stepper->SetLargeStep(10.0);
        stepper->SetDecimals(0);
        stepper->SetOnChange([this, stepper](NumericStepperChange)
        {
            if (_syncing)
            {
                return;
            }
            // Previews, commits and cancels all re-derive the color: a canceled component has restored its start
            // value, so the picker follows it instead of keeping the abandoned preview.
            const uint32_t argb = PackRgb(Channel(_red->GetValue()), Channel(_green->GetValue()), Channel(_blue->GetValue()), 255u);
            ApplyArgb(GetHost(), argb, true, stepper);
        });
    }
    _red->SetLabel(_labels.red, _labels.channelLabelWidthDip);
    _green->SetLabel(_labels.green, _labels.channelLabelWidthDip);
    _blue->SetLabel(_labels.blue, _labels.channelLabelWidthDip);
    _red->SetStepButtonNames(_labels.increaseRed, _labels.decreaseRed);
    _green->SetStepButtonNames(_labels.increaseGreen, _labels.decreaseGreen);
    _blue->SetStepButtonNames(_labels.increaseBlue, _labels.decreaseBlue);
    _hex->SetOnTextChanged([this](std::wstring_view text)
    {
        if (_syncing)
        {
            return;
        }
        // Live preview waits for all six digits; "#abc" would otherwise flash a short-form color mid-typing.
        // The typed text is left alone (no "#"/case rewrite under the caret); focus loss or Enter normalizes it.
        if (const std::optional<uint32_t> parsed = ParseHexColor(text); parsed.has_value() && HexDigitCount(text) == 6u)
        {
            ApplyArgb(GetHost(), parsed.value(), true, _hex);
        }
    });
    // The preview callback may destroy the picker (a consumer closing its popup), so nothing touches it afterwards.
    _hex->SetOnSubmitted([this]
    {
        ControlHost* host = GetHost();
        const auto life   = GetLifetimeToken();
        if (const std::optional<uint32_t> parsed = ParseHexColor(_hex->GetText()); parsed.has_value())
        {
            ApplyArgb(host, parsed.value(), true, _hex);
        }
        if (host && ! life.expired())
        {
            Commit(*host);
        }
    });
    _hex->SetOnBlur([this]
    {
        const auto life = GetLifetimeToken();
        if (const std::optional<uint32_t> parsed = ParseHexColor(_hex->GetText()); parsed.has_value())
        {
            ApplyArgb(GetHost(), parsed.value(), true, _hex);
        }
        if (! life.expired())
        {
            SyncChildren();
        }
    });
    // Escape cancels from the hex field too, as from the picker itself.
    _hex->SetOnPreviewKeyDown([this](ControlHost& host, UINT virtualKey, UINT) -> bool
    {
        if (virtualKey != VK_ESCAPE)
        {
            return false;
        }
        Cancel(host);
        return true;
    });
    _hex->SetAccessibleName(_labels.hex);
    _ok->SetOnClick([this]
    {
        if (ControlHost* host = GetHost())
        {
            Commit(*host);
        }
    });
    _cancel->SetOnClick([this]
    {
        if (ControlHost* host = GetHost())
        {
            Cancel(*host);
        }
    });
    _hsv = HsvFromArgb(_argb, nullptr);
    SyncChildren();
}

void ColorPicker::SetLabels(Labels labels)
{
    // W4.10: swatch and caption widths move what Paint draws (GetPaintOverhang): what is drawn now leaves the view.
    if (ControlHost* const host = GetHost())
    {
        PaintExtentAccess::AddToRegion(*host, *this, false);
        PaintExtentAccess::ExtentChanged(*this);
    }
    _labels          = std::move(labels);
    const auto width = [](float value, float fallback) noexcept { return std::isfinite(value) ? std::clamp(value, 0.0f, kMaxLabelWidthDip) : fallback; };
    _labels.channelLabelWidthDip = width(_labels.channelLabelWidthDip, 14.0f);
    _labels.hexLabelWidthDip     = width(_labels.hexLabelWidthDip, 26.0f);
    _labels.swatchWidthDip       = width(_labels.swatchWidthDip, kSwatchWidthDip);
    _red->SetLabel(_labels.red, _labels.channelLabelWidthDip);
    _green->SetLabel(_labels.green, _labels.channelLabelWidthDip);
    _blue->SetLabel(_labels.blue, _labels.channelLabelWidthDip);
    _red->SetStepButtonNames(_labels.increaseRed, _labels.decreaseRed);
    _green->SetStepButtonNames(_labels.increaseGreen, _labels.decreaseGreen);
    _blue->SetStepButtonNames(_labels.increaseBlue, _labels.decreaseBlue);
    _hex->SetAccessibleName(_labels.hex);
    _ok->SetText(_labels.ok);
    _cancel->SetText(_labels.cancel);
    Arrange();
    RequestInvalidate();
}

const ColorPicker::Labels& ColorPicker::GetLabels() const noexcept
{
    return _labels;
}

void ColorPicker::SetColor(uint32_t argb) noexcept
{
    // The colour and the hue, saturation and value it resolves to from the current ones (a gray keeps the hue): the same
    // colour after a drag left another hue still re-derives it.
    const uint32_t opaque = argb | 0xFF000000u;
    Assign(std::tie(_argb, _current, _hsv),
           std::tuple<uint32_t, uint32_t, HsvColor>(opaque, opaque, HsvFromArgb(opaque, &_hsv)),
           Affects::Paint,
           [this]() noexcept
    {
        _drag = Drag::None;
        SyncChildren();
    });
}

uint32_t ColorPicker::GetColor() const noexcept
{
    return _argb;
}

void ColorPicker::SetCurrentColor(uint32_t argb) noexcept
{
    Assign(_current, argb | 0xFF000000u, Affects::Paint);
}

uint32_t ColorPicker::GetCurrentColor() const noexcept
{
    return _current;
}

HsvColor ColorPicker::GetHsv() const noexcept
{
    return _hsv;
}

void ColorPicker::SampleColor(ControlHost& host, uint32_t argb) noexcept
{
    ApplyArgb(&host, argb | 0xFF000000u, true);
}

void ColorPicker::Commit(ControlHost& host) noexcept
{
    _drag    = Drag::None;
    _current = _argb;
    SyncChildren();
    Invalidate(host);
    NotifyChange(ColorPickerChangePhase::Commit);
}

void ColorPicker::Cancel(ControlHost& host) noexcept
{
    _drag = Drag::None;
    _argb = _current;
    _hsv  = HsvFromArgb(_argb, &_hsv);
    SyncChildren();
    Invalidate(host);
    NotifyChange(ColorPickerChangePhase::Cancel);
}

void ColorPicker::SetOnChange(std::function<void(ColorPickerChange)> onChange)
{
    ReplaceControlCallback(_onChange, std::move(onChange));
}

bool ColorPicker::IsDragging() const noexcept
{
    return _drag != Drag::None;
}

D2D1_RECT_F ColorPicker::GetFieldRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    const float side         = (std::min)(kFieldDip, (std::max)(0.0f, (std::min)(Width(bounds), Height(bounds)) - 2.0f * kGapDip));
    D2D1_RECT_F field        = D2D1::RectF(bounds.left + kGapDip, bounds.top + kGapDip, bounds.left + kGapDip + side, bounds.top + kGapDip + side);
    return IsRightToLeft() ? MirrorRect(field, bounds) : field;
}

D2D1_RECT_F ColorPicker::GetHueStripRect() const noexcept
{
    const D2D1_RECT_F field = GetFieldRect();
    return IsRightToLeft() ? D2D1::RectF(field.left - kGapDip - kHueStripWidthDip, field.top, field.left - kGapDip, field.bottom)
                           : D2D1::RectF(field.right + kGapDip, field.top, field.right + kGapDip + kHueStripWidthDip, field.bottom);
}

D2D1_RECT_F ColorPicker::GetNewSwatchRect() const noexcept
{
    const D2D1_RECT_F strip = GetHueStripRect();
    const float swatchWidth = _labels.swatchWidthDip;
    const float left        = IsRightToLeft() ? (strip.left - kGapDip - 2.0f * swatchWidth - kGapDip) : (strip.right + kGapDip);
    return D2D1::RectF(left, strip.top, left + swatchWidth, strip.top + kSwatchDip);
}

D2D1_RECT_F ColorPicker::GetCurrentSwatchRect() const noexcept
{
    const D2D1_RECT_F fresh = GetNewSwatchRect();
    return D2D1::RectF(fresh.right + kGapDip, fresh.top, fresh.right + kGapDip + _labels.swatchWidthDip, fresh.bottom);
}

PaintOverhang ColorPicker::GetPaintOverhang(const ControlHost& host) const noexcept
{
    // What Paint draws itself: the field, the hue strip, both swatches with the 16 DIP captions beneath them and the hex
    // caption, in this flow direction and mirrored (a flow change then needs no earlier extent). Around them: the hue
    // marker's ends (2 DIP past the strip, stroke 3) and the focus ring, kLibraryPaintReachDip + 1.
    PaintOverhang reach      = Control::GetPaintOverhang(host);
    const D2D1_RECT_F bounds = GetBounds();
    const D2D1_RECT_F fresh  = GetNewSwatchRect();
    D2D1_RECT_F drawn        = GetFieldRect();
    const auto unite         = [&drawn](const D2D1_RECT_F& rect) noexcept
    {
        drawn = D2D1::RectF(
            (std::min)(drawn.left, rect.left), (std::min)(drawn.top, rect.top), (std::max)(drawn.right, rect.right), (std::max)(drawn.bottom, rect.bottom));
    };
    unite(GetHueStripRect());
    unite(D2D1::RectF(fresh.left, fresh.top, fresh.right, fresh.bottom + 16.0f));
    const D2D1_RECT_F current = GetCurrentSwatchRect();
    unite(D2D1::RectF(current.left, current.top, current.right, current.bottom + 16.0f));
    if (_hexCaptionRect.right > _hexCaptionRect.left && _hexCaptionRect.bottom > _hexCaptionRect.top)
        unite(_hexCaptionRect);
    unite(MirrorRect(drawn, bounds));
    constexpr float kAround = kLibraryPaintReachDip + 1.0f;
    reach.left              = (std::max)(reach.left, bounds.left - drawn.left + kAround);
    reach.top               = (std::max)(reach.top, bounds.top - drawn.top + kAround);
    reach.right             = (std::max)(reach.right, drawn.right - bounds.right + kAround);
    reach.bottom            = (std::max)(reach.bottom, drawn.bottom - bounds.bottom + kAround);
    return reach;
}

NumericStepper& ColorPicker::RedField() noexcept
{
    return *_red;
}

NumericStepper& ColorPicker::GreenField() noexcept
{
    return *_green;
}

NumericStepper& ColorPicker::BlueField() noexcept
{
    return *_blue;
}

TextField& ColorPicker::HexField() noexcept
{
    return *_hex;
}

Button& ColorPicker::OkButton() noexcept
{
    return *_ok;
}

Button& ColorPicker::CancelButton() noexcept
{
    return *_cancel;
}

#if DXUI_ENABLE_DIAGNOSTICS
bool ColorPicker::DebugHasCachedBrushes() const noexcept
{
    return _brushDevice || _saturationBrush || _valueBrush || _hueBrush;
}
#endif

void ColorPicker::Arrange() noexcept
{
    if (! _red || ! _green || ! _blue || ! _hex || ! _ok || ! _cancel)
    {
        return;
    }
    const D2D1_RECT_F bounds = GetBounds();
    const D2D1_RECT_F strip  = GetHueStripRect();
    const bool rtl           = IsRightToLeft();
    const float columnLeft   = rtl ? bounds.left + kGapDip : strip.right + kGapDip;
    const float columnRight  = rtl ? strip.left - kGapDip : bounds.right - kGapDip;
    const float columnWidth  = (std::max)(0.0f, columnRight - columnLeft);
    float y                  = strip.top + kSwatchDip + 16.0f + kGapDip;
    const float rowStep      = kRowDip + kGapDip;
    const auto row           = [&](float top) { return D2D1::RectF(columnLeft, top, columnLeft + columnWidth, top + kRowDip); };
    _red->SetBounds(row(y));
    _green->SetBounds(row(y + rowStep));
    _blue->SetBounds(row(y + 2.0f * rowStep));
    // The hex caption takes its slot at the row's start, and the field the rest; Paint draws the caption in this slot.
    const D2D1_RECT_F hexRow = row(y + 3.0f * rowStep);
    const float hexLabel     = (std::min)(_labels.hexLabelWidthDip, Width(hexRow));
    _hexCaptionRect          = rtl ? D2D1::RectF(hexRow.right - hexLabel, hexRow.top, hexRow.right, hexRow.bottom)
                                   : D2D1::RectF(hexRow.left, hexRow.top, hexRow.left + hexLabel, hexRow.bottom);
    _hex->SetBounds(rtl ? D2D1::RectF(hexRow.left, hexRow.top, (std::max)(hexRow.left, _hexCaptionRect.left - kGapDip), hexRow.bottom)
                        : D2D1::RectF((std::min)(hexRow.right, _hexCaptionRect.right + kGapDip), hexRow.top, hexRow.right, hexRow.bottom));
    const float buttonTop   = bounds.bottom - kGapDip - kRowDip;
    const float buttonWidth = (std::min)(kButtonWidthDip, (std::max)(0.0f, (Width(bounds) - 3.0f * kGapDip) * 0.5f));
    D2D1_RECT_F ok =
        D2D1::RectF(bounds.right - kGapDip - 2.0f * buttonWidth - kGapDip, buttonTop, bounds.right - 2.0f * kGapDip - buttonWidth, buttonTop + kRowDip);
    D2D1_RECT_F cancel = D2D1::RectF(bounds.right - kGapDip - buttonWidth, buttonTop, bounds.right - kGapDip, buttonTop + kRowDip);
    if (rtl)
    {
        ok     = MirrorRect(ok, bounds);
        cancel = MirrorRect(cancel, bounds);
    }
    _ok->SetBounds(ok);
    _cancel->SetBounds(cancel);
}

void ColorPicker::SyncChildren(const Control* source) noexcept
{
    const Failure::Scope outerFailureScope;
    // Rewriting a field resets its caret, selection and undo history, so the one being edited is skipped.
    _syncing = true;
    if (source != _red)
    {
        _red->SetValue(static_cast<double>((_argb >> 16) & 0xFFu));
    }
    if (source != _green)
    {
        _green->SetValue(static_cast<double>((_argb >> 8) & 0xFFu));
    }
    if (source != _blue)
    {
        _blue->SetValue(static_cast<double>(_argb & 0xFFu));
    }
    if (source != _hex)
    {
        if (std::wstring hex = FormatHexColor(_argb); _hex->GetText() != hex)
        {
            _hex->SetText(std::move(hex));
        }
    }
    _syncing = false;
}

void ColorPicker::ApplyArgb(ControlHost* host, uint32_t argb, bool notify, const Control* source) noexcept
{
    const uint32_t opaque = argb | 0xFF000000u;
    if (opaque == _argb)
    {
        return;
    }
    _argb = opaque;
    _hsv  = HsvFromArgb(opaque, &_hsv);
    SyncChildren(source);
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }
    if (notify)
    {
        NotifyChange(ColorPickerChangePhase::Preview);
    }
}

void ColorPicker::ApplyHsv(ControlHost* host, HsvColor hsv, bool notify) noexcept
{
    hsv.hue             = std::isfinite(hsv.hue) ? std::fmod(std::fmod(hsv.hue, 360.0f) + 360.0f, 360.0f) : _hsv.hue;
    hsv.saturation      = std::isfinite(hsv.saturation) ? (std::clamp)(hsv.saturation, 0.0f, 1.0f) : _hsv.saturation;
    hsv.value           = std::isfinite(hsv.value) ? (std::clamp)(hsv.value, 0.0f, 1.0f) : _hsv.value;
    const uint32_t argb = ArgbFromHsv(hsv, 255u);
    const bool same     = argb == _argb;
    _hsv                = hsv; // keep the exact hue/saturation even where the 8-bit color cannot express it
    if (same)
    {
        if (host)
        {
            Invalidate(*host);
        }
        return;
    }
    _argb = argb;
    SyncChildren();
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }
    if (notify)
    {
        NotifyChange(ColorPickerChangePhase::Preview);
    }
}

void ColorPicker::UpdateFromPoint(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    HsvColor hsv = _hsv;
    if (_drag == Drag::Field)
    {
        const D2D1_RECT_F field = GetFieldRect();
        const float width       = (std::max)(1.0f, Width(field));
        const float height      = (std::max)(1.0f, Height(field));
        const float along       = IsRightToLeft() ? field.right - point.x : point.x - field.left;
        hsv.saturation          = (std::clamp)(along / width, 0.0f, 1.0f);
        hsv.value               = 1.0f - (std::clamp)((point.y - field.top) / height, 0.0f, 1.0f);
    }
    else if (_drag == Drag::Hue)
    {
        const D2D1_RECT_F strip = GetHueStripRect();
        const float height      = (std::max)(1.0f, Height(strip));
        hsv.hue                 = (std::clamp)((point.y - strip.top) / height, 0.0f, 0.99999f) * 360.0f;
    }
    else
    {
        return;
    }
    ApplyHsv(&host, hsv, true);
}

void ColorPicker::EnsureBrushes(ControlHost& host) const noexcept
{
    const Failure::Scope outerFailureScope;
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }
    wil::com_ptr<ID2D1Device> device;
    dc->GetDevice(device.put());
    if (device && device == _brushDevice && _saturationBrush && _valueBrush && _hueBrush)
    {
        return;
    }
    // Unit-space gradients: Paint places them with a transform. The field is the pure hue under white that fades
    // out to the right (saturation) and black that fades in downwards (value), so no stop depends on the hue.
    const D2D1_GRADIENT_STOP saturationStops[2] = {
        D2D1::GradientStop(0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f)),
        D2D1::GradientStop(1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.0f)),
    };
    const D2D1_GRADIENT_STOP valueStops[2] = {
        D2D1::GradientStop(0.0f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f)),
        D2D1::GradientStop(1.0f, D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f)),
    };
    const D2D1_GRADIENT_STOP hueStops[7] = {
        D2D1::GradientStop(0.0f, D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f)),
        D2D1::GradientStop(1.0f / 6.0f, D2D1::ColorF(1.0f, 1.0f, 0.0f, 1.0f)),
        D2D1::GradientStop(2.0f / 6.0f, D2D1::ColorF(0.0f, 1.0f, 0.0f, 1.0f)),
        D2D1::GradientStop(3.0f / 6.0f, D2D1::ColorF(0.0f, 1.0f, 1.0f, 1.0f)),
        D2D1::GradientStop(4.0f / 6.0f, D2D1::ColorF(0.0f, 0.0f, 1.0f, 1.0f)),
        D2D1::GradientStop(5.0f / 6.0f, D2D1::ColorF(1.0f, 0.0f, 1.0f, 1.0f)),
        D2D1::GradientStop(1.0f, D2D1::ColorF(1.0f, 0.0f, 0.0f, 1.0f)),
    };
    _saturationBrush = MakeGradientBrush(dc, D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(1.0f, 0.0f), saturationStops, 2u);
    _valueBrush      = MakeGradientBrush(dc, D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(0.0f, 1.0f), valueStops, 2u);
    _hueBrush        = MakeGradientBrush(dc, D2D1::Point2F(0.0f, 0.0f), D2D1::Point2F(0.0f, 1.0f), hueStops, 7u);
    _brushDevice     = (_saturationBrush && _valueBrush && _hueBrush) ? std::move(device) : nullptr;
}

// The ColorPicker's motion (W5.4): the focus ring's opacity (spring.micro).
struct ColorPicker::Motion final
{
    Detail::AnimatedFloat focus;

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(focus);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(focus);
    }
};

void ColorPicker::Paint(ControlHost& host) const
{
    const ThemePalette& theme = host.GetTheme();
    auto* dc                  = host.GetDeviceContext();
    const D2D1_RECT_F field   = GetFieldRect();
    const D2D1_RECT_F strip   = GetHueStripRect();
    EnsureBrushes(host);
    const auto toRect = [](const D2D1_RECT_F& rect) noexcept
    { return D2D1::Matrix3x2F::Scale(Width(rect), Height(rect)) * D2D1::Matrix3x2F::Translation(rect.left, rect.top); };
    if (dc && _saturationBrush && _valueBrush && Width(field) > 0.0f && Height(field) > 0.0f)
    {
        FillRect(host, field, ColorFromArgb(ArgbFromHsv(HsvColor{_hsv.hue, 1.0f, 1.0f}, 255u)));
        // Right-to-left flow mirrors the saturation axis: white at the trailing (right) edge.
        const D2D1_MATRIX_3X2_F mirror = IsRightToLeft() ? D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(0.5f, 0.0f)) : D2D1::Matrix3x2F::Identity();
        _saturationBrush->SetTransform(mirror * toRect(field));
        _valueBrush->SetTransform(toRect(field));
        dc->FillRectangle(field, _saturationBrush.get());
        dc->FillRectangle(field, _valueBrush.get());
    }
    else
    {
        FillRect(host, field, ColorFromArgb(_argb));
    }
    if (dc && _hueBrush && Width(strip) > 0.0f && Height(strip) > 0.0f)
    {
        _hueBrush->SetTransform(toRect(strip));
        dc->FillRectangle(strip, _hueBrush.get());
    }
    StrokeRect(host, field, theme.border, 1.0f);
    StrokeRect(host, strip, theme.border, 1.0f);

    // Markers: a two-ring circle in the field, a two-line bar on the strip, both visible on any color. Saturation
    // grows away from the leading edge, mirrored in right-to-left flow like the keys that step it.
    const float markerX        = IsRightToLeft() ? field.right - _hsv.saturation * Width(field) : field.left + _hsv.saturation * Width(field);
    const D2D1_POINT_2F marker = D2D1::Point2F(markerX, field.top + (1.0f - _hsv.value) * Height(field));
    StrokeCircle(host, marker, kFieldMarkerRadius, D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f), 1.0f);
    StrokeCircle(host, marker, kFieldMarkerRadius - 1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), 1.0f);
    const float hueY = strip.top + (_hsv.hue / 360.0f) * Height(strip);
    StrokeLine(host, D2D1::Point2F(strip.left - 2.0f, hueY), D2D1::Point2F(strip.right + 2.0f, hueY), D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f), 3.0f);
    StrokeLine(host, D2D1::Point2F(strip.left - 2.0f, hueY), D2D1::Point2F(strip.right + 2.0f, hueY), D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f), 1.0f);

    const D2D1_RECT_F fresh   = GetNewSwatchRect();
    const D2D1_RECT_F current = GetCurrentSwatchRect();
    DrawRoundedRect(host, fresh, ColorFromArgb(_argb), theme.border, 4.0f);
    DrawRoundedRect(host, current, ColorFromArgb(_current), theme.border, 4.0f);
    const D2D1_COLOR_F caption = IsEnabled() ? theme.subduedText : theme.disabledText;
    DrawCenteredText(host, _labels.newColor, D2D1::RectF(fresh.left, fresh.bottom, fresh.right, fresh.bottom + 16.0f), FontRole::Small, caption);
    DrawCenteredText(host, _labels.currentColor, D2D1::RectF(current.left, current.bottom, current.right, current.bottom + 16.0f), FontRole::Small, caption);
    if (_hex)
    {
        // The format reads in the flow direction, so leading is the start side.
        DrawCenteredText(host,
                         _labels.hex,
                         _hexCaptionRect,
                         FontRole::Body,
                         IsEnabled() ? theme.text : theme.disabledText,
                         DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         GetFlowDirection());
    }
    // The ring fades in and out with the focus progress (W5.4: spring.micro opacity), while the keyboard cue shows.
    if (const float focus = FocusRingProgress(host); (HasFocus() || focus > 0.0f) && host.IsKeyboardFocusVisible())
    {
        const TransitionBrushScope transition(host, _motion && ! _motion->focus.IsAtRest(), TransitionBrushScope::NotedColors{});
        PaintFocusRing(host, _drag == Drag::Hue ? strip : field, 2.0f, focus);
    }
    Panel::Paint(host);
}

void ColorPicker::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

float ColorPicker::FocusRingProgress(const ControlHost& host) const noexcept
{
    // In High Contrast the ring does not fade: drawn at its target.
    if (! _motion || host.GetTheme().highContrast)
        return _focusShown ? 1.0f : 0.0f;
    return Detail::ClampProgress(_motion->focus.Value(host));
}

void ColorPicker::OnFocusChanged(ControlHost& host, bool focused)
{
    Panel::OnFocusChanged(host, focused);
    constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
    const bool wasShown                 = _focusShown;
    _focusShown                         = focused;
    if (wasShown == focused)
        return;
    // Lands at once without a host, before the first paint on it, when hidden or disabled, under reduced motion, and in High
    // Contrast, where the ring does not fade.
    ControlHost* const current = GetHost();
    const bool land            = Detail::StateChangeLandsAtOnce(current, *this) || current->GetTheme().highContrast;
    if (! _motion)
    {
        if (land)
        {
            Detail::NoteMotionLanding(*this, token);
            RouteAffects(Affects::Paint);
            return;
        }
        static_cast<void>(Detail::EnsureMotionBlock(_motion));
        _motion->focus = Detail::AnimatedFloat(wasShown ? 1.0f : 0.0f, token);
    }
    static_cast<void>(Detail::MoveAnimated(*this, _motion->focus, focused ? 1.0f : 0.0f, token, land, Affects::Paint));
}

bool ColorPicker::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // The ring's field, then the panel's own walk of its children (which a frame-schedule tick skips).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    bool more                         = false;
    if (_motion)
    {
        more = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
        if (lifetime.expired())
            return false;
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    }
    const bool children = Panel::Tick(host, nowTickMs);
    return more || children;
}

bool ColorPicker::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (! IsEnabled() || rightButton)
    {
        return false;
    }
    if (PointInRect(GetFieldRect(), point))
    {
        _drag = Drag::Field;
    }
    else if (PointInRect(GetHueStripRect(), point))
    {
        _drag = Drag::Hue;
    }
    else
    {
        return false;
    }
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    host.CaptureMouse(this);
    UpdateFromPoint(host, point);
    return true;
}

bool ColorPicker::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    if (_drag == Drag::None)
    {
        return false;
    }
    UpdateFromPoint(host, point);
    return true;
}

bool ColorPicker::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    if (rightButton || _drag == Drag::None)
    {
        return false;
    }
    const auto life = GetLifetimeToken();
    OnMouseMove(host, point, modifiers);
    if (life.expired())
    {
        return true;
    }
    _drag = Drag::None;
    host.ReleaseMouseCapture();
    Invalidate(host);
    return true;
}

bool ColorPicker::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    if (! IsEnabled())
    {
        return false;
    }
    const float fine = 1.0f / 255.0f;
    const float step = ModifiersContainShift(modifiers) ? 10.0f * fine : fine;
    HsvColor hsv     = _hsv;
    switch (virtualKey)
    {
        case VK_ESCAPE:
            if (_drag != Drag::None)
            {
                const auto releaseCapture = ReleaseUnchangedCaptureOnExit(host, *this);
                OnCaptureLost(host);
            }
            else
            {
                Cancel(host);
            }
            return true;
        case VK_RETURN: Commit(host); return true;
        case VK_LEFT: hsv.saturation -= IsRightToLeft() ? -step : step; break;
        case VK_RIGHT: hsv.saturation += IsRightToLeft() ? -step : step; break;
        case VK_UP: hsv.value += step; break;
        case VK_DOWN: hsv.value -= step; break;
        case VK_PRIOR: hsv.hue -= ModifiersContainShift(modifiers) ? 10.0f : 1.0f; break;
        case VK_NEXT: hsv.hue += ModifiersContainShift(modifiers) ? 10.0f : 1.0f; break;
        default: return false;
    }
    ApplyHsv(&host, hsv, true);
    return true;
}

void ColorPicker::OnCaptureLost(ControlHost& host)
{
    if (_drag == Drag::None)
    {
        return;
    }
    _drag = Drag::None;
    Cancel(host);
}

std::unique_ptr<Control> ColorPicker::TakeChild(size_t /*index*/) noexcept
{
    // The parts' pointers are used for the picker's whole life; one taken out would leave them dangling.
    return {};
}

void ColorPicker::ClearChildren() noexcept
{
}

void ColorPicker::PropagateHost(ControlHost* host) noexcept
{
    const bool hostChanged = GetHost() != host;
    Panel::PropagateHost(host);
    if (hostChanged)
    {
        // The gradients, and the device reference that keys them, belong to the host being left; the next paint
        // makes them for the new host's device.
        _brushDevice.reset();
        _saturationBrush.reset();
        _valueBrush.reset();
        _hueBrush.reset();
    }
}

void ColorPicker::OnBoundsChanged() noexcept
{
    Panel::OnBoundsChanged();
    Arrange();
}

void ColorPicker::OnFlowDirectionChanged() noexcept
{
    Panel::OnFlowDirectionChanged();
    // The field, strip and swatches mirror as they are computed; the child fields must be placed again.
    Arrange();
}

void ColorPicker::OnEnabledChanged(bool enabled) noexcept
{
    Panel::OnEnabledChanged(enabled);
    // Nothing keeps ticking on a disabled picker (W5.4): the ring lands on its target.
    if (! enabled)
    {
        if (_motion)
            _motion->focus.Land();
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    }
    for (Control* child : {static_cast<Control*>(_red),
                           static_cast<Control*>(_green),
                           static_cast<Control*>(_blue),
                           static_cast<Control*>(_hex),
                           static_cast<Control*>(_ok),
                           static_cast<Control*>(_cancel)})
    {
        if (child)
        {
            child->SetEnabled(enabled);
        }
    }
}

void ColorPicker::NotifyChange(ColorPickerChangePhase phase) noexcept
{
    const Failure::Scope outerFailureScope;
    try
    {
        const auto changed  = _onChange;
        const uint32_t argb = _argb;
        if (changed)
        {
            (*changed)({phase, argb});
        }
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
}
} // namespace DxUi
