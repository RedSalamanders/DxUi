#include "DxUi.CompositionLayers.h"
#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"
#include "DxUi.PageTransition.h"
#include "DxUi.PanelLayoutGlide.h"
#include "DxUi.RetainedCaches.h"
#include "DxUi.ScrollMotion.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <dwrite_1.h>
#include <format>
#include <limits>
#include <memory>
#include <new>
#include <string>
#include <utility>

#include "Support/Diagnostics.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/MeasureCache.Tests.Hooks.h"
#include "Support/Motion.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

namespace DxUi
{
#if DXUI_ENABLE_DIAGNOSTICS
thread_local uint64_t testMnemonicLayoutCreations{};
#endif
std::weak_ptr<int> GetControlLifetimeToken(const Control& control) noexcept
{
    return control.GetLifetimeToken();
}

namespace
{
[[nodiscard]] bool CaptureSingleUnicodeScalar(std::wstring_view text, wchar_t (&buffer)[2], UINT32& length) noexcept
{
    length = 0u;
    if (text.empty())
        return false;
    const Utf16CodePoint scalar = ReadCodePointAt(text, 0u);
    if (scalar.end != text.size() || (scalar.value >= 0xD800u && scalar.value <= 0xDFFFu))
        return false;
    buffer[0] = text[0];
    length    = static_cast<UINT32>(scalar.end);
    if (length == 2u)
        buffer[1] = text[1];
    return true;
}

template <typename TCallback> [[nodiscard]] Control* FindPanelChildHit(Panel& panel, const std::weak_ptr<int>& ownerLifetime, TCallback&& callback)
{
    size_t index             = panel.GetLogicalChildCount();
    const size_t visitBudget = index;
    for (size_t visits = 0u; visits < visitBudget && index > 0u; ++visits)
    {
        if (ownerLifetime.expired())
            return nullptr;
        auto children = panel.GetChildren();
        index         = (std::min)(index, children.size());
        if (index == 0u)
            return nullptr;
        Control* const child = children[--index].get();
        if (! child)
            continue;
        const auto childLifetime = GetControlLifetimeToken(*child);
        Control* const hit       = callback(*child);
        if (ownerLifetime.expired())
            return nullptr;
        children = panel.GetChildren();
        if (! childLifetime.expired() && index < children.size() && children[index].get() == child && hit && IsControlEffectivelyInteractive(child, hit))
            return hit;
    }
    return nullptr;
}

struct NoopPanelChildCallback final
{
    void operator()(Control&) const noexcept
    {
    }
};

struct AlwaysContinuePanelChildCallback final
{
    [[nodiscard]] bool operator()() const noexcept
    {
        return true;
    }
};

template <typename TPanel, typename TCallback, typename TAfterCallback = NoopPanelChildCallback, typename TShouldContinue = AlwaysContinuePanelChildCallback>
void ForEachPanelChildCallback(TPanel& panel,
                               const std::weak_ptr<int>& ownerLifetime,
                               TCallback&& callback,
                               TAfterCallback afterCallback   = {},
                               TShouldContinue shouldContinue = {}) noexcept(noexcept(std::declval<TCallback&>()(std::declval<Control&>())) &&
                                                                             noexcept(std::declval<TAfterCallback&>()(std::declval<Control&>())) &&
                                                                             noexcept(std::declval<TShouldContinue&>()()))
{
    const size_t visitBudget = panel.GetLogicalChildCount();
    size_t index             = 0u;
    size_t visits            = 0u;
    while (visits < visitBudget)
    {
        if (ownerLifetime.expired() || ! shouldContinue())
        {
            return;
        }

        auto children = panel.GetChildren();
        if (index >= children.size())
        {
            return;
        }

        Control* child = children[index].get();
        if (! child)
        {
            ++index;
            ++visits;
            continue;
        }

        const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(*child);
        callback(*child);
        if (ownerLifetime.expired() || ! shouldContinue())
        {
            return;
        }

        ++visits;
        children = panel.GetChildren();
        if (! childLifetime.expired() && index < children.size() && children[index].get() == child)
        {
            afterCallback(*child);
            if (ownerLifetime.expired() || ! shouldContinue())
            {
                return;
            }
            ++index;
        }
        else if (! childLifetime.expired())
        {
            const auto moved = std::find_if(children.begin(), children.end(), [child](const auto& candidate) { return candidate.get() == child; });
            if (moved != children.end())
            {
                index = static_cast<size_t>(moved - children.begin()) + 1u;
            }
        }
    }
}
} // namespace

namespace
{
constexpr GUID kD2DShadowEffectId = {0xC67EA361, 0x1863, 0x4e69, {0x89, 0xDB, 0x69, 0x5D, 0x3E, 0x9A, 0x5B, 0x6B}};

[[nodiscard]] std::wstring TraceLimitedText(std::wstring_view value)
{
    constexpr size_t kMaxTraceTextChars = 80u;
    std::wstring text;
    text.reserve((std::min)(value.size(), kMaxTraceTextChars + 3u));
    for (const wchar_t ch : value)
    {
        if (text.size() >= kMaxTraceTextChars)
        {
            text.append(L"...");
            break;
        }
        text.push_back((ch == L'\r' || ch == L'\n' || ch == L'\t') ? L' ' : ch);
    }
    return text;
}

[[nodiscard]] std::wstring TraceRect(const D2D1_RECT_F& rect)
{
    return std::format(L"({:.1f},{:.1f},{:.1f},{:.1f})", rect.left, rect.top, rect.right, rect.bottom);
}

[[nodiscard]] const wchar_t* TraceButtonVariantName(ButtonVariant variant) noexcept
{
    switch (variant)
    {
        case ButtonVariant::Standard: return L"Standard";
        case ButtonVariant::DropDown: return L"DropDown";
        case ButtonVariant::Selector: return L"Selector";
        case ButtonVariant::Split: return L"Split";
        case ButtonVariant::Hyperlink: return L"Hyperlink";
        case ButtonVariant::IconOnly: return L"IconOnly";
        case ButtonVariant::Disclosure: return L"Disclosure";
        case ButtonVariant::Repeat: return L"Repeat";
        default: return L"Unknown";
    }
}

template <typename... Args> void TraceButtonDiagnostics(std::wstring_view eventName, std::wformat_string<Args...> format, Args&&... args) noexcept
{
    if (! IsContextMenuDiagnosticsEnabled())
    {
        return;
    }

    try
    {
        const Failure::Scope failureScope;
        TraceContextMenuDiagnostics(eventName, std::format(format, std::forward<Args>(args)...));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::format_error&)
    {
        Failure::FailUnexpected();
    }
}

[[nodiscard]] int TraceOptionalIndex(std::optional<size_t> value) noexcept
{
    return value.has_value() && value.value() <= static_cast<size_t>(std::numeric_limits<int>::max()) ? static_cast<int>(value.value()) : -1;
}

void TraceMenuBarPointerEvent(std::wstring_view eventName,
                              const ControlHost& host,
                              D2D1_POINT_2F point,
                              std::optional<size_t> hit,
                              std::optional<size_t> pressed,
                              std::optional<size_t> selected,
                              size_t itemCount) noexcept
{
    Debug::Info(L"DxUi::MenuTrace MenuBar {} hwnd={:#x} capture={:#x} pointDip=({:.1f},{:.1f}) hit={} pressed={} selected={} itemCount={}",
                eventName,
                reinterpret_cast<uintptr_t>(host.GetHwnd()),
                reinterpret_cast<uintptr_t>(GetCapture()),
                point.x,
                point.y,
                TraceOptionalIndex(hit),
                TraceOptionalIndex(pressed),
                TraceOptionalIndex(selected),
                itemCount);
}

void DrawFallbackShadowRoundedRects(
    ControlHost& host, const D2D1_RECT_F& targetRect, float cornerRadiusDip, float yOffsetDip, float spreadDip, float outerOpacity, float innerOpacity) noexcept
{
    const float outerRadius     = cornerRadiusDip + spreadDip;
    const float innerRadius     = cornerRadiusDip + 1.0f;
    const D2D1_RECT_F outerRect = D2D1::RectF(
        targetRect.left - spreadDip, targetRect.top - spreadDip + yOffsetDip, targetRect.right + spreadDip, targetRect.bottom + spreadDip + yOffsetDip);
    const D2D1_RECT_F innerRect =
        D2D1::RectF(targetRect.left - 1.0f, targetRect.top - 1.0f + yOffsetDip, targetRect.right + 1.0f, targetRect.bottom + 1.0f + yOffsetDip);
    const D2D1_ROUNDED_RECT outerRr = D2D1::RoundedRect(outerRect, outerRadius, outerRadius);
    const D2D1_ROUNDED_RECT innerRr = D2D1::RoundedRect(innerRect, innerRadius, innerRadius);
    auto* const dc                  = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* const outerBrush = host.GetSolidBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, outerOpacity)))
    {
        dc->FillRoundedRectangle(outerRr, outerBrush);
    }
    if (auto* const innerBrush = host.GetSolidBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, innerOpacity)))
    {
        dc->FillRoundedRectangle(innerRr, innerBrush);
    }
}

bool DrawShadowEffectPass(ControlHost& host, const D2D1_RECT_F& targetRect, float cornerRadiusDip, float yOffsetDip, float blurDip, float opacity) noexcept
{
    auto* const dc = host.GetDeviceContext();
    if (! dc || blurDip <= 0.0f || opacity <= 0.0f)
    {
        return false;
    }

    wil::com_ptr<ID2D1Image> previousTarget;
    dc->GetTarget(previousTarget.put());

    wil::com_ptr<ID2D1CommandList> mask;
    if (FAILED(CountedCreateCommandList(dc, mask.put())) || ! mask)
    {
        return false;
    }

    {
        // W5.9 round 2d: the mask is recorded in the shape's own space (identity): a command list keeps the world it was recorded
        // under, and DrawImage below applies the world again (a translated world, as a layer's, put the shadow off by it twice).
        D2D1_MATRIX_3X2_F world{};
        dc->GetTransform(&world);
        dc->SetTarget(mask.get());
        dc->SetTransform(D2D1::Matrix3x2F::Identity());
        const auto restoreTarget = wil::scope_exit([&]() noexcept
        {
            dc->SetTarget(previousTarget.get());
            dc->SetTransform(world);
        });

        dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
        if (auto* const maskBrush = host.GetSolidBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f)))
        {
            dc->FillRoundedRectangle(D2D1::RoundedRect(targetRect, cornerRadiusDip, cornerRadiusDip), maskBrush);
        }
        else
        {
            return false;
        }
    }

    if (FAILED(mask->Close()))
    {
        return false;
    }

    wil::com_ptr<ID2D1Effect> shadowEffect;
    if (FAILED(CountedCreateEffect(dc, kD2DShadowEffectId, shadowEffect.put())) || ! shadowEffect)
    {
        return false;
    }

    shadowEffect->SetInput(0u, mask.get());
    shadowEffect->SetValue(D2D1_SHADOW_PROP_BLUR_STANDARD_DEVIATION, blurDip);
    shadowEffect->SetValue(D2D1_SHADOW_PROP_COLOR, D2D1::Vector4F(0.0f, 0.0f, 0.0f, opacity));
    shadowEffect->SetValue(D2D1_SHADOW_PROP_OPTIMIZATION, D2D1_SHADOW_OPTIMIZATION_QUALITY);

    const D2D1_POINT_2F shadowOffset = D2D1::Point2F(0.0f, yOffsetDip);
    // A shadow drawn for each paint depends on the paint clip (W4.9): the region grows to it.
    NoteClipDependentEffectDraw(host, *dc, *shadowEffect.get(), shadowOffset);
    dc->DrawImage(shadowEffect.get(), &shadowOffset, nullptr, D2D1_INTERPOLATION_MODE_LINEAR, D2D1_COMPOSITE_MODE_SOURCE_OVER);
    ++Detail::Work().frame.shadowPasses;
    return true;
}

constexpr std::wstring_view kFluentCheckGlyph    = L"\uE73E";
constexpr std::wstring_view kFallbackCheckGlyph  = L"\u2713";
constexpr float kTooltipOffsetXDip               = 14.0f;
constexpr float kTooltipOffsetYDip               = 18.0f;
constexpr float kTooltipViewportMarginDip        = 8.0f;
constexpr float kTooltipPaddingXDip              = 10.0f;
constexpr float kTooltipPaddingYDip              = 6.0f;
constexpr float kTooltipMinWidthDip              = 96.0f;
constexpr float kTooltipMaxWidthDip              = 280.0f;
constexpr float kTooltipMinHeightDip             = 28.0f;
constexpr float kTooltipCornerRadiusDip          = 4.0f;
constexpr float kTooltipFallbackLineHeightDip    = 18.0f;
constexpr float kTooltipPreferredTextHeightDip   = 256.0f;
constexpr float kMenuBarItemCornerRadiusDip      = 4.0f;
constexpr float kSliderTrackThicknessDip         = 6.0f;
constexpr float kSliderThumbDiameterDip          = 14.0f;
constexpr float kSliderThumbHoverDiameterDip     = 20.0f;
constexpr float kSliderThumbPressedDiameterDip   = 16.0f;
constexpr float kSliderChromeDiameterDip         = 24.0f;
constexpr float kSliderTrackInsetDip             = 12.0f;
constexpr float kSliderHitExtentDip              = 48.0f;
constexpr float kSliderTickLengthDip             = 6.0f;
constexpr float kTabStripHeightDip               = 32.0f;
constexpr float kTabCornerRadiusDip              = 5.0f;
constexpr float kTabAttachFillExtensionDip       = 1.0f;
constexpr float kTabAttachStrokeInsetDip         = 1.0f;
constexpr float kTabHeaderPaddingXDip            = 12.0f;
constexpr float kTabHeaderGapDip                 = 4.0f;
constexpr float kTabHeaderMinWidthDip            = 72.0f;
constexpr float kTabHeaderCloseButtonSizeDip     = 16.0f;
constexpr float kTabHeaderOverflowButtonWidthDip = 24.0f;

// A touch drag shows the 48 DIP grab area as a translucent accent halo, so feedback shows around the finger that covers
// the thumb. High contrast keeps system colors opaque and draws it as a ring.
constexpr float kSliderTouchHaloDiameterDip  = kSliderHitExtentDip;
constexpr float kSliderTouchHaloOpacity      = 0.24f;
constexpr float kSliderTouchHaloRingWidthDip = 2.0f;

[[nodiscard]] wchar_t NormalizeMnemonicChar(wchar_t ch) noexcept
{
    return static_cast<wchar_t>(std::towupper(static_cast<wint_t>(ch)));
}

[[nodiscard]] Control* RevalidateScrollPanelChild(const std::weak_ptr<int>& lifetime, const Control* root, Control* child) noexcept
{
    if (! child || lifetime.expired() || ! IsControlInTree(root, child))
    {
        return nullptr;
    }

    return child;
}

[[nodiscard]] float ClampUnit(float value) noexcept
{
    return (std::clamp)(value, 0.0f, 1.0f);
}

// The motion core's solver (W5.1): Newton with a bisection fallback, to within 1e-9 of the input progress.
[[nodiscard]] float EvaluateCubicBezier(float x1, float y1, float x2, float y2, float t) noexcept
{
    return Detail::SolveCubicBezier(x1, y1, x2, y2, t);
}

[[nodiscard]] const Control* FindConnectedAnimationControl(const Control* root, std::wstring_view key) noexcept
{
    if (! root || key.empty())
    {
        return nullptr;
    }

    if (root->GetConnectedAnimationKey() == key)
    {
        return root;
    }

    for (size_t childIndex = 0u; childIndex < root->GetLogicalChildCount(); ++childIndex)
    {
        if (const Control* const child = root->GetLogicalChild(childIndex))
        {
            if (const Control* const match = FindConnectedAnimationControl(child, key))
            {
                return match;
            }
        }
    }

    return nullptr;
}

[[nodiscard]] wil::com_ptr<IDWriteTextLayout> CreateTooltipTextLayout(
    const ControlHost& host, std::wstring_view text, float widthDip, float heightDip, DWRITE_READING_DIRECTION readingDirection) noexcept
{
    auto* factory = host.GetWriteFactory();
    auto* format  = host.GetTextFormat(FontRole::Small, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, readingDirection);
    if (! factory || ! format)
    {
        return {};
    }

    wil::com_ptr<IDWriteTextLayout> layout;
    if (FAILED(CountedCreateTextLayout(
            factory, text.data(), static_cast<UINT32>(text.size()), format, (std::max)(1.0f, widthDip), (std::max)(1.0f, heightDip), layout.addressof())) ||
        ! layout)
    {
        return {};
    }

    return layout;
}

[[nodiscard]] bool TooltipPointsMatch(const D2D1_POINT_2F& lhs, const D2D1_POINT_2F& rhs) noexcept
{
    return std::fabs(lhs.x - rhs.x) <= 0.0001f && std::fabs(lhs.y - rhs.y) <= 0.0001f;
}

[[nodiscard]] bool TooltipRectsMatch(const D2D1_RECT_F& lhs, const D2D1_RECT_F& rhs) noexcept
{
    return std::fabs(lhs.left - rhs.left) <= 0.0001f && std::fabs(lhs.top - rhs.top) <= 0.0001f && std::fabs(lhs.right - rhs.right) <= 0.0001f &&
           std::fabs(lhs.bottom - rhs.bottom) <= 0.0001f;
}
} // namespace

float EvaluateEasing(EasingCurve curve, float t) noexcept
{
    switch (curve)
    {
        case EasingCurve::Linear: return ClampUnit(t);
        case EasingCurve::FastDecelerate: return EvaluateCubicBezier(0.0f, 0.0f, 0.0f, 1.0f, t);
        case EasingCurve::PointToPoint: return EvaluateCubicBezier(0.55f, 0.55f, 0.0f, 1.0f, t);
    }

    return ClampUnit(t);
}

std::optional<size_t> FindMnemonicTextIndex(std::wstring_view text, wchar_t mnemonic) noexcept
{
    const wchar_t normalizedMnemonic = NormalizeMnemonicChar(mnemonic);
    if (normalizedMnemonic == L'\0')
    {
        return std::nullopt;
    }

    std::optional<size_t> fallbackIndex;
    size_t displayIndex      = 0u;
    bool hasExplicitMnemonic = false;

    for (size_t index = 0u; index < text.size(); ++index)
    {
        const wchar_t ch = text[index];
        if (ch == L'&')
        {
            if ((index + 1u) < text.size())
            {
                const wchar_t escaped = text[index + 1u];
                if (escaped == L'&')
                {
                    if (! hasExplicitMnemonic && ! fallbackIndex && NormalizeMnemonicChar(escaped) == normalizedMnemonic)
                    {
                        fallbackIndex = displayIndex;
                    }

                    ++displayIndex;
                    ++index;
                    continue;
                }

                hasExplicitMnemonic = true;
                if (NormalizeMnemonicChar(escaped) == normalizedMnemonic)
                {
                    return displayIndex;
                }

                ++displayIndex;
                ++index;
                continue;
            }

            if (! hasExplicitMnemonic && ! fallbackIndex && NormalizeMnemonicChar(ch) == normalizedMnemonic)
            {
                fallbackIndex = displayIndex;
            }

            ++displayIndex;
            continue;
        }

        if (! hasExplicitMnemonic && ! fallbackIndex && NormalizeMnemonicChar(ch) == normalizedMnemonic)
        {
            fallbackIndex = displayIndex;
        }

        ++displayIndex;
    }

    return hasExplicitMnemonic ? std::nullopt : fallbackIndex;
}

bool PointInRect(const D2D1_RECT_F& rect, const D2D1_POINT_2F& point) noexcept
{
    return point.x >= rect.left && point.x < rect.right && point.y >= rect.top && point.y < rect.bottom;
}

D2D1_RECT_F InflateRect(const D2D1_RECT_F& rect, float amountX, float amountY) noexcept
{
    return D2D1::RectF(rect.left - amountX, rect.top - amountY, rect.right + amountX, rect.bottom + amountY);
}

// W5.13: the snapping helpers, the hairline width and the translation snap (RenderEffectsAccess::SampleAt) read one scale,
// PaintExtentAccess::PixelScale: the DPI the surface is painted at (an embedded view's float DPI, which GetDpi() truncates), the
// host's DPI otherwise. One non-virtual call reading two host fields, as GetDpi() was.
namespace
{
// The helpers below at a given scale (device pixels per DIP), for a caller that has a host (PaintExtentAccess::PixelScale) or
// only a render target (DrawButtonChrome without a host: the target's DPI).
[[nodiscard]] float SnapDipAt(float scale, float dip) noexcept
{
    return std::round(dip * scale) / scale;
}

[[nodiscard]] float BorderWidthPxAt(float scale, float borderDip) noexcept
{
    return (std::max)(1.0f, std::round(borderDip * scale));
}

[[nodiscard]] HairlineBorder ResolveBorderAt(float scale, const D2D1_RECT_F& rect, float radiusDip, float borderDip) noexcept
{
    HairlineBorder border;
    border.outer       = D2D1::RectF(SnapDipAt(scale, rect.left), SnapDipAt(scale, rect.top), SnapDipAt(scale, rect.right), SnapDipAt(scale, rect.bottom));
    border.widthDip    = BorderWidthPxAt(scale, borderDip) / scale;
    const float half   = border.widthDip * 0.5f;
    D2D1_RECT_F centre = D2D1::RectF(border.outer.left + half, border.outer.top + half, border.outer.right - half, border.outer.bottom - half);
    // A rectangle narrower than the stroke keeps its centre line on its own centre.
    if (centre.right < centre.left)
        centre.left = centre.right = (border.outer.left + border.outer.right) * 0.5f;
    if (centre.bottom < centre.top)
        centre.top = centre.bottom = (border.outer.top + border.outer.bottom) * 0.5f;
    const float radius = (std::max)(0.0f, radiusDip - half);
    border.stroke      = D2D1::RoundedRect(centre, radius, radius);
    // Thinner or lower than two widths (a small tolerance for float error): a stroke would spill outside the rectangle.
    const float twoWidths = 2.0f * border.widthDip - 0.01f / scale;
    border.solid          = border.outer.right - border.outer.left < twoWidths || border.outer.bottom - border.outer.top < twoWidths;
    return border;
}

// The centre line of a line `widthPx` device pixels wide drawn as close as whole device pixels allow to `centerDip`.
[[nodiscard]] float LineCenterDipAt(float scale, float centerDip, float widthPx) noexcept
{
    const float startPx = std::round(centerDip * scale - widthPx * 0.5f);
    return (startPx + widthPx * 0.5f) / scale;
}

[[nodiscard]] float HairlineWidthPx(const ControlHost& host) noexcept
{
    return BorderWidthPxAt(PaintExtentAccess::PixelScale(host), 1.0f);
}
} // namespace

float SnapDipToPixel(const ControlHost& host, float dip) noexcept
{
    return SnapDipAt(PaintExtentAccess::PixelScale(host), dip);
}

D2D1_RECT_F SnapRectToPixel(const ControlHost& host, const D2D1_RECT_F& rect) noexcept
{
    return D2D1::RectF(SnapDipToPixel(host, rect.left), SnapDipToPixel(host, rect.top), SnapDipToPixel(host, rect.right), SnapDipToPixel(host, rect.bottom));
}

float HairlineWidthDip(const ControlHost& host) noexcept
{
    return HairlineWidthPx(host) / PaintExtentAccess::PixelScale(host);
}

HairlineBorder ResolveBorder(const ControlHost& host, const D2D1_RECT_F& rect, float radiusDip, float borderDip) noexcept
{
    return ResolveBorderAt(PaintExtentAccess::PixelScale(host), rect, radiusDip, borderDip);
}

HairlineBorder ResolveHairlineBorder(const ControlHost& host, const D2D1_RECT_F& rect, float radiusDip) noexcept
{
    return ResolveBorder(host, rect, radiusDip, 1.0f);
}

float HairlineEdgeCenterDip(const ControlHost& host, float edgeDip, float inward) noexcept
{
    return SnapDipToPixel(host, edgeDip) + (inward < 0.0f ? -0.5f : 0.5f) * HairlineWidthDip(host);
}

float HairlineCenterDip(const ControlHost& host, float centerDip) noexcept
{
    return LineCenterDipAt(PaintExtentAccess::PixelScale(host), centerDip, HairlineWidthPx(host));
}

#if defined(_DEBUG)
namespace
{
// Debug builds only: a shape about to be drawn, for the report of a control that paints outside its bounds. Its box is grown by
// a stroke's half width; a shape with no alpha or an empty box is nothing.
void NoteShapeDrawn(ControlHost& host, const D2D1_RECT_F& box, const D2D1_COLOR_F& color, float growX = 0.0f, float growY = 0.0f) noexcept
{
    const D2D1_RECT_F grown = D2D1::RectF(box.left - growX, box.top - growY, box.right + growX, box.bottom + growY);
    if (color.a > 0.0f && grown.right > grown.left && grown.bottom > grown.top)
        PaintExtentAccess::NoteShape(host, grown);
}

[[nodiscard]] D2D1_RECT_F EllipseBox(const D2D1_ELLIPSE& ellipse) noexcept
{
    return D2D1::RectF(
        ellipse.point.x - ellipse.radiusX, ellipse.point.y - ellipse.radiusY, ellipse.point.x + ellipse.radiusX, ellipse.point.y + ellipse.radiusY);
}
} // namespace
#endif

void FillRoundedRectWithColor(ControlHost& host, const D2D1_ROUNDED_RECT& rounded, const D2D1_COLOR_F& color) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        NoteShapeDrawn(host, rounded.rect, color);
#endif
        dc->FillRoundedRectangle(&rounded, brush);
    }
}

void DrawRoundedRectWithColor(ControlHost& host, const D2D1_ROUNDED_RECT& rounded, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        NoteShapeDrawn(host, rounded.rect, color, strokeWidth * 0.5f, strokeWidth * 0.5f);
#endif
        dc->DrawRoundedRectangle(&rounded, brush, strokeWidth);
    }
}

void FillRectangleWithColor(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        NoteShapeDrawn(host, rect, color);
#endif
        dc->FillRectangle(rect, brush);
    }
}

void DrawLineWithColor(ControlHost& host, D2D1_POINT_2F from, D2D1_POINT_2F to, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        // Flat ends: the stroke grows the line only across its direction.
        if (const float length = std::hypot(to.x - from.x, to.y - from.y); length > 0.0f)
            NoteShapeDrawn(host,
                           D2D1::RectF((std::min)(from.x, to.x), (std::min)(from.y, to.y), (std::max)(from.x, to.x), (std::max)(from.y, to.y)),
                           color,
                           strokeWidth * 0.5f * std::abs(to.y - from.y) / length,
                           strokeWidth * 0.5f * std::abs(to.x - from.x) / length);
#endif
        dc->DrawLine(from, to, brush, strokeWidth);
    }
}

void FillEllipseWithColor(ControlHost& host, const D2D1_ELLIPSE& ellipse, const D2D1_COLOR_F& color) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        NoteShapeDrawn(host, EllipseBox(ellipse), color);
#endif
        dc->FillEllipse(&ellipse, brush);
    }
}

void DrawEllipseWithColor(ControlHost& host, const D2D1_ELLIPSE& ellipse, const D2D1_COLOR_F& color, float strokeWidth) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
#if defined(_DEBUG)
        NoteShapeDrawn(host, EllipseBox(ellipse), color, strokeWidth * 0.5f, strokeWidth * 0.5f);
#endif
        dc->DrawEllipse(&ellipse, brush, strokeWidth);
    }
}

void DrawRoundedRect(ControlHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& stroke, float radiusDip)
{
    // W5.13: the border is a hairline inside the snapped rectangle (whole device pixels at full coverage). An opaque fill under
    // an opaque border stops at the stroke's centre line, so it cannot show through the border's anti-aliased outer corner
    // pixels; a translucent fill or border keeps the whole rectangle, so the border reads as one blend over the fill everywhere.
    // A border in the fill's own color is the fill alone.
    const HairlineBorder border = ResolveHairlineBorder(host, rect, radiusDip);
    const D2D1_ROUNDED_RECT rounded{border.outer, radiusDip, radiusDip};
    const bool sameColor = stroke.r == fill.r && stroke.g == fill.g && stroke.b == fill.b && stroke.a == fill.a;
    if (stroke.a <= 0.0f || sameColor)
    {
        FillRoundedRectWithColor(host, rounded, fill);
        return;
    }
    const bool opaque = fill.a >= 1.0f && stroke.a >= 1.0f;
    if (border.solid)
    {
        // Thinner or lower than two border widths: the border covers it all, drawn as a fill so that nothing spills outside.
        if (fill.a > 0.0f && ! opaque)
            FillRoundedRectWithColor(host, rounded, fill);
        FillRoundedRectWithColor(host, rounded, stroke);
        return;
    }
    if (fill.a > 0.0f)
        FillRoundedRectWithColor(host, opaque ? border.stroke : rounded, fill);
    DrawRoundedRectWithColor(host, border.stroke, stroke, border.widthDip);
}

template <typename Geometry>
void PrepareTopRoundedAttachedRect(ControlHost& host,
                                   const D2D1_RECT_F& rect,
                                   bool stroke,
                                   float radiusDip,
                                   float fillBottomExtensionDip,
                                   float strokeBottomInsetDip,
                                   Geometry& result,
                                   uint64_t* creationCount)
{
    result                       = {};
    const D2D1_RECT_F fillRect   = SnapRectToPixel(host, D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom + (std::max)(0.0f, fillBottomExtensionDip)));
    const D2D1_RECT_F strokeRect = SnapRectToPixel(host, rect);
    result.fillRect              = fillRect;
    auto* dc                     = host.GetDeviceContext();
    if (! dc)
        return;
    const float width  = (std::max)(0.0f, fillRect.right - fillRect.left);
    const float height = (std::max)(0.0f, fillRect.bottom - fillRect.top);
    const float radius = std::clamp(radiusDip, 0.0f, (std::min)(width * 0.5f, height));
    if (width <= 0.0f || height <= 0.0f)
    {
        return;
    }

    wil::com_ptr<ID2D1Factory> factory;
    dc->GetFactory(factory.addressof());
    if (! factory)
    {
        return;
    }

    wil::com_ptr<ID2D1PathGeometry> fillGeometry;
    if (creationCount)
        ++*creationCount;
    if (FAILED(CountedCreatePathGeometry(factory, fillGeometry.addressof())) || ! fillGeometry)
    {
        return;
    }

    wil::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(fillGeometry->Open(sink.addressof())) || ! sink)
    {
        return;
    }

    sink->BeginFigure(D2D1::Point2F(fillRect.left, fillRect.bottom), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(fillRect.left, fillRect.top + radius));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(fillRect.left + radius, fillRect.top), D2D1::SizeF(radius, radius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(fillRect.right - radius, fillRect.top));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(fillRect.right, fillRect.top + radius), D2D1::SizeF(radius, radius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(fillRect.right, fillRect.bottom));
    sink->AddLine(D2D1::Point2F(fillRect.left, fillRect.bottom));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close()))
    {
        return;
    }

    result.fill = std::move(fillGeometry);

    if (! stroke)
    {
        return;
    }

    wil::com_ptr<ID2D1PathGeometry> strokeGeometry;
    if (creationCount)
        ++*creationCount;
    if (FAILED(CountedCreatePathGeometry(factory, strokeGeometry.addressof())) || ! strokeGeometry)
    {
        return;
    }

    wil::com_ptr<ID2D1GeometrySink> strokeSink;
    if (FAILED(strokeGeometry->Open(strokeSink.addressof())) || ! strokeSink)
    {
        return;
    }

    const float strokeBottom = std::clamp(SnapDipToPixel(host, rect.bottom - (std::max)(0.0f, strokeBottomInsetDip)), strokeRect.top + radius, fillRect.bottom);
    // W5.13: the hairline's centre line, half its width inside the snapped edges (whole device pixels).
    const HairlineBorder hairline = ResolveHairlineBorder(host, rect, radius);
    const D2D1_RECT_F line        = hairline.stroke.rect;
    const float lineRadius        = hairline.stroke.radiusX;
    strokeSink->BeginFigure(D2D1::Point2F(line.left, strokeBottom), D2D1_FIGURE_BEGIN_HOLLOW);
    strokeSink->AddLine(D2D1::Point2F(line.left, line.top + lineRadius));
    strokeSink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(line.left + lineRadius, line.top), D2D1::SizeF(lineRadius, lineRadius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    strokeSink->AddLine(D2D1::Point2F(line.right - lineRadius, line.top));
    strokeSink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(line.right, line.top + lineRadius), D2D1::SizeF(lineRadius, lineRadius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    strokeSink->AddLine(D2D1::Point2F(line.right, strokeBottom));
    strokeSink->EndFigure(D2D1_FIGURE_END_OPEN);
    if (FAILED(strokeSink->Close()))
    {
        return;
    }

    result.stroke = std::move(strokeGeometry);
}

template <typename Geometry>
void DrawPreparedTopRoundedAttachedRect(ControlHost& host, const Geometry& geometry, const D2D1_COLOR_F& fill, const D2D1_COLOR_F& stroke)
{
    auto* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    if (geometry.fill)
    {
        if (auto* brush = host.GetSolidBrush(fill))
            dc->FillGeometry(geometry.fill.get(), brush);
    }
    else
        FillRectangleWithColor(host, geometry.fillRect, fill);
    if (geometry.stroke && stroke.a > 0.f)
        if (auto* brush = host.GetSolidBrush(stroke))
            dc->DrawGeometry(geometry.stroke.get(), brush, HairlineWidthDip(host));
}
void PaintFocusRing(ControlHost& host, const D2D1_RECT_F& controlBounds, float controlCornerRadiusDip, float opacity) noexcept
{
    const auto& palette = host.GetTheme();
    const float alpha   = Detail::ClampProgress(opacity);
    if (alpha <= 0.0f)
        return;
    // A ring fading in or out (W5.4) draws its faded colors through the paint's transition brushes.
    const auto faded = [alpha](const D2D1_COLOR_F& color) noexcept
    {
        const D2D1_COLOR_F shown{color.r, color.g, color.b, color.a * alpha};
        if (alpha < 1.0f)
            TransitionBrushScope::Note(shown);
        return shown;
    };

    // Outer ring: 2 DIP outside control bounds, 2 DIP stroke width
    constexpr float outerOffset   = 2.0f;
    constexpr float outerStroke   = 2.0f;
    const float outerRadius       = controlCornerRadiusDip + outerOffset;
    const D2D1_RECT_F outerRect   = InflateRect(controlBounds, outerOffset, outerOffset);
    const D2D1_ROUNDED_RECT outer = D2D1::RoundedRect(outerRect, outerRadius, outerRadius);
    DrawRoundedRectWithColor(host, outer, faded(palette.focusStrokeOuter), outerStroke);

    // Inner ring: 1 DIP outside control bounds, 1 DIP stroke width
    constexpr float innerOffset   = 1.0f;
    constexpr float innerStroke   = 1.0f;
    const float innerRadius       = controlCornerRadiusDip + innerOffset;
    const D2D1_RECT_F innerRect   = InflateRect(controlBounds, innerOffset, innerOffset);
    const D2D1_ROUNDED_RECT inner = D2D1::RoundedRect(innerRect, innerRadius, innerRadius);
    DrawRoundedRectWithColor(host, inner, faded(palette.focusStrokeInner), innerStroke);
}

void DrawDropShadow(
    ControlHost& host, const D2D1_RECT_F& targetRect, float cornerRadiusDip, float yOffsetDip, float spreadDip, float outerOpacity, float innerOpacity) noexcept
{
    const D2D1_RECT_F innerTargetRect = D2D1::RectF(targetRect.left - 0.5f, targetRect.top - 0.5f, targetRect.right + 0.5f, targetRect.bottom + 0.5f);
    const float innerBlurDip          = (std::max)(1.0f, spreadDip * 0.4f);
    const float innerCornerRadiusDip  = cornerRadiusDip + 0.5f;

    const bool drewOuter = DrawShadowEffectPass(host, targetRect, cornerRadiusDip, yOffsetDip, spreadDip, outerOpacity);
    const bool drewInner = DrawShadowEffectPass(host, innerTargetRect, innerCornerRadiusDip, yOffsetDip, innerBlurDip, innerOpacity);
    if (! drewOuter || ! drewInner)
    {
        DrawFallbackShadowRoundedRects(host, targetRect, cornerRadiusDip, yOffsetDip, spreadDip, outerOpacity, innerOpacity);
    }
}

namespace
{
[[nodiscard]] float ResolveButtonChromeScale(float scale) noexcept
{
    return std::isfinite(scale) && scale > 0.0f ? scale : 1.0f;
}

[[nodiscard]] D2D1_RECT_F OffsetButtonChromeRect(const D2D1_RECT_F& rect, float dx, float dy) noexcept
{
    return D2D1::RectF(rect.left + dx, rect.top + dy, rect.right + dx, rect.bottom + dy);
}

[[nodiscard]] bool HasPaintableArea(const D2D1_RECT_F& rect) noexcept
{
    return rect.right > rect.left && rect.bottom > rect.top;
}

// The Standard two-stroke focus ring in the given stroke colors (the palette's focus strokes, faded with a ring in flight).
void DrawRawFocusRingStrokes(ID2D1RenderTarget* target,
                             ID2D1SolidColorBrush* brush,
                             const D2D1_COLOR_F& outerColor,
                             const D2D1_COLOR_F& innerColor,
                             const D2D1_RECT_F& bounds,
                             float cornerRadius) noexcept
{
    if (! target || ! brush || ! HasPaintableArea(bounds))
    {
        return;
    }

    const float scale = (std::max)(0.01f, cornerRadius / kButtonCornerRadiusDip);

    const float outerOffset     = 2.0f * scale;
    const float outerStroke     = 2.0f * scale;
    const D2D1_RECT_F outerRect = D2D1::RectF(bounds.left - outerOffset, bounds.top - outerOffset, bounds.right + outerOffset, bounds.bottom + outerOffset);
    const float outerRadius     = cornerRadius + outerOffset;
    brush->SetColor(outerColor);
    target->DrawRoundedRectangle(D2D1::RoundedRect(outerRect, outerRadius, outerRadius), brush, outerStroke);

    const float innerOffset     = 1.0f * scale;
    const float innerStroke     = 1.0f * scale;
    const D2D1_RECT_F innerRect = D2D1::RectF(bounds.left - innerOffset, bounds.top - innerOffset, bounds.right + innerOffset, bounds.bottom + innerOffset);
    const float innerRadius     = cornerRadius + innerOffset;
    brush->SetColor(innerColor);
    target->DrawRoundedRectangle(D2D1::RoundedRect(innerRect, innerRadius, innerRadius), brush, innerStroke);
}

void DrawSingleFocusRing(ID2D1RenderTarget* target,
                         ID2D1SolidColorBrush* brush,
                         const D2D1_RECT_F& bounds,
                         const D2D1_COLOR_F& color,
                         float cornerRadius,
                         float focusOutset,
                         float focusStroke) noexcept
{
    if (! target || ! brush || ! HasPaintableArea(bounds) || focusStroke <= 0.0f)
    {
        return;
    }

    const D2D1_RECT_F focusRect = D2D1::RectF(bounds.left - focusOutset, bounds.top - focusOutset, bounds.right + focusOutset, bounds.bottom + focusOutset);
    brush->SetColor(color);
    target->DrawRoundedRectangle(D2D1::RoundedRect(focusRect, cornerRadius + focusOutset, cornerRadius + focusOutset), brush, focusStroke);
}

// With a host (Button's own chrome), through the host's retained layouts; the public DrawButtonChrome has none.
void DrawRawCenteredText(ControlHost* host,
                         ID2D1RenderTarget* target,
                         ID2D1SolidColorBrush* brush,
                         IDWriteTextFormat* format,
                         std::wstring_view text,
                         const D2D1_RECT_F& rect,
                         const D2D1_COLOR_F& color) noexcept
{
    if (! target || ! brush || ! format || text.empty() || ! HasPaintableArea(rect))
    {
        return;
    }

    brush->SetColor(color);
    if (host)
        DrawHostText(*host, target, text, format, rect, brush, kTextDrawOptions);
    else
        CountedDrawText(target, text.data(), static_cast<UINT32>(text.size()), format, rect, brush, kTextDrawOptions, DWRITE_MEASURING_MODE_NATURAL);
}

} // namespace

float GetButtonChromeDropDownSegmentWidthDip(ButtonVariant variant) noexcept
{
    switch (variant)
    {
        case ButtonVariant::DropDown: return kButtonDropDownChevronWidthDip;
        case ButtonVariant::Selector: return kButtonSelectorChevronWidthDip;
        case ButtonVariant::Split: return kButtonSplitDropDownSegmentDip;
        case ButtonVariant::Standard:
        case ButtonVariant::Hyperlink:
        case ButtonVariant::IconOnly:
        case ButtonVariant::Disclosure:
        case ButtonVariant::Repeat: return 0.0f;
    }

    return 0.0f;
}

ButtonChromeLayout ComputeButtonChromeLayout(const D2D1_RECT_F& bounds, ButtonVariant variant, float scale) noexcept
{
    ButtonChromeLayout layout{};
    layout.textRect = bounds;

    const float segmentWidth = GetButtonChromeDropDownSegmentWidthDip(variant) * ResolveButtonChromeScale(scale);
    if (segmentWidth <= 0.0f)
    {
        return layout;
    }

    const float segmentLeft = (std::max)(bounds.left, bounds.right - segmentWidth);
    layout.hasChevron       = true;
    layout.chevronRect      = D2D1::RectF(segmentLeft, bounds.top, bounds.right, bounds.bottom);
    layout.textRect.right   = segmentLeft;

    if (variant == ButtonVariant::Selector)
    {
        // Balance the trailing chevron with an empty leading lane so the current
        // value remains optically centered across the complete selector.
        layout.textRect.left = (std::min)(segmentLeft, bounds.left + segmentWidth);
    }

    if (variant == ButtonVariant::Split)
    {
        layout.hasDivider = true;
        layout.dividerX   = segmentLeft;
    }

    return layout;
}

ButtonChromeResolvedStyle ResolveButtonChromeResolvedStyle(const ThemePalette& theme, const ButtonChromeDrawSpec& spec) noexcept
{
    const float hoverStrength = spec.hoverStrength >= 0.0f ? spec.hoverStrength : (spec.hovered ? 1.0f : 0.0f);
    const float focusStrength = spec.focusStrength >= 0.0f ? spec.focusStrength : (spec.focused ? 1.0f : 0.0f);

    if (spec.customStyle.has_value())
    {
        const ButtonChromeCustomStyle& custom = spec.customStyle.value();
        ButtonChromeResolvedStyle resolved{};
        resolved.fill            = custom.fill;
        resolved.border          = custom.border;
        resolved.focus           = custom.focus;
        resolved.text            = custom.text;
        resolved.chevron         = custom.text;
        resolved.showFill        = custom.showFill && custom.fill.a > 0.0f;
        resolved.showBorder      = custom.showBorder && custom.border.a > 0.0f;
        resolved.showFocus       = custom.showFocus && custom.focus.a > 0.0f;
        resolved.cornerRadiusDip = (std::max)(0.0f, custom.cornerRadiusDip);
        resolved.borderStrokeDip = (std::max)(0.0f, custom.borderStrokeDip);
        resolved.focusOutsetDip  = (std::max)(0.0f, custom.focusOutsetDip);
        resolved.focusStrokeDip  = (std::max)(0.0f, custom.focusStrokeDip);
        resolved.textOffsetXDip  = custom.textOffsetXDip;
        resolved.textOffsetYDip  = custom.textOffsetYDip;
        resolved.focusRing       = custom.focusRing;
        return resolved;
    }

    const ButtonVisualStyle style = ResolveButtonVisualStyle(
        theme, spec.enabled, spec.hovered, spec.pressed, spec.focused, spec.keyboardFocused, spec.primary, hoverStrength, focusStrength);
    ButtonChromeResolvedStyle resolved{};
    resolved.fill            = style.fill;
    resolved.border          = style.border;
    resolved.focus           = style.focus;
    resolved.text            = style.text;
    resolved.chevron         = style.text;
    resolved.showFill        = true;
    resolved.showBorder      = style.showBorder && style.border.a > 0.0f;
    resolved.showFocus       = style.showFocus;
    resolved.cornerRadiusDip = kButtonCornerRadiusDip;
    resolved.borderStrokeDip = 1.0f;
    resolved.focusOutsetDip  = 2.0f;
    resolved.focusStrokeDip  = 2.0f;
    resolved.textOffsetXDip  = style.textOffsetXDip;
    resolved.textOffsetYDip  = style.textOffsetYDip;
    resolved.focusRing       = ButtonChromeFocusRing::Standard;

    if (spec.variant == ButtonVariant::Selector)
    {
        const float chevronEmphasis = spec.pressed ? 1.0f : (std::clamp)(hoverStrength, 0.0f, 1.0f);
        resolved.chevron            = BlendColor(spec.enabled ? theme.subduedText : theme.disabledText, resolved.text, chevronEmphasis);
        resolved.cornerRadiusDip    = 6.0f;
        resolved.textOffsetXDip     = 0.0f;
        resolved.textOffsetYDip     = 0.0f;
    }
    return resolved;
}

namespace
{
void DrawButtonChromeText(ControlHost* host,
                          ID2D1RenderTarget* target,
                          ID2D1SolidColorBrush* brush,
                          IDWriteTextFormat* textFormat,
                          IDWriteTextFormat* iconFormat,
                          const ThemePalette& theme,
                          const ButtonChromeDrawSpec& spec) noexcept;
} // namespace

void DrawButtonChrome(ID2D1RenderTarget* target,
                      ID2D1SolidColorBrush* brush,
                      IDWriteTextFormat* textFormat,
                      IDWriteTextFormat* iconFormat,
                      const ThemePalette& theme,
                      const ButtonChromeDrawSpec& spec) noexcept
{
    DrawButtonChromeText(nullptr, target, brush, textFormat, iconFormat, theme, spec);
}

namespace
{
// DrawButtonChrome with its style already resolved (`style`) and its focus ring drawn at `focusOpacity` (W5.4: a Selector's
// focus ring fading in or out); with a host, its text draws through the host's retained layouts. Every color goes through
// `brush`, whose color it sets before each draw.
void DrawResolvedButtonChrome(ControlHost* host,
                              ID2D1RenderTarget* target,
                              ID2D1SolidColorBrush* brush,
                              IDWriteTextFormat* textFormat,
                              IDWriteTextFormat* iconFormat,
                              const ThemePalette& theme,
                              const ButtonChromeDrawSpec& spec,
                              const ButtonChromeResolvedStyle& style,
                              float focusOpacity) noexcept;

// DrawButtonChrome; with a host, its text draws through the host's retained layouts.
void DrawButtonChromeText(ControlHost* host,
                          ID2D1RenderTarget* target,
                          ID2D1SolidColorBrush* brush,
                          IDWriteTextFormat* textFormat,
                          IDWriteTextFormat* iconFormat,
                          const ThemePalette& theme,
                          const ButtonChromeDrawSpec& spec) noexcept
{
    if (! target || ! brush || ! HasPaintableArea(spec.bounds))
    {
        return;
    }
    DrawResolvedButtonChrome(host, target, brush, textFormat, iconFormat, theme, spec, ResolveButtonChromeResolvedStyle(theme, spec), 1.0f);
}

void DrawResolvedButtonChrome(ControlHost* host,
                              ID2D1RenderTarget* target,
                              ID2D1SolidColorBrush* brush,
                              IDWriteTextFormat* textFormat,
                              IDWriteTextFormat* iconFormat,
                              const ThemePalette& theme,
                              const ButtonChromeDrawSpec& spec,
                              const ButtonChromeResolvedStyle& style,
                              float focusOpacity) noexcept
{
    if (! target || ! brush || ! HasPaintableArea(spec.bounds))
    {
        return;
    }

    const float scale               = ResolveButtonChromeScale(spec.scale);
    const float cornerRadius        = style.cornerRadiusDip * scale;
    const ButtonChromeLayout layout = ComputeButtonChromeLayout(spec.bounds, spec.variant, scale);
    const float offsetX             = style.textOffsetXDip * scale;
    const float offsetY             = style.textOffsetYDip * scale;
    const float borderStroke        = style.borderStrokeDip * scale;
    const bool drawBorder           = style.showBorder && borderStroke > 0.0f && style.border.a > 0.0f;
    // W5.13: the border is whole device pixels inside the snapped bounds (DrawRoundedRect's rule): the surface's scale with a
    // host, the target's DPI without one, unless the target is a host's context painted at device scale (96 DPI with the pixel
    // scale in the world: round 4a), whose surface's scale it takes.
    float pixelScale = 1.0f;
    if (host)
        pixelScale = PaintExtentAccess::PixelScale(*host);
    else if (const float kept = PaintExtentAccess::TargetPixelScale(*target); kept > 0.0f)
        pixelScale = kept;
    else
    {
        float dpiX = 0.0f;
        float dpiY = 0.0f;
        target->GetDpi(&dpiX, &dpiY);
        pixelScale = dpiX > 0.0f ? dpiX / 96.0f : 1.0f;
    }
    const HairlineBorder border = ResolveBorderAt(pixelScale, spec.bounds, cornerRadius, drawBorder ? borderStroke : 1.0f);
    const D2D1_ROUNDED_RECT snappedButton{border.outer, cornerRadius, cornerRadius};
    const bool fillShown = style.showFill && style.fill.a > 0.0f;
    const bool opaque    = style.fill.a >= 1.0f && style.border.a >= 1.0f;

    if (fillShown && ! (drawBorder && border.solid && opaque))
    {
        brush->SetColor(style.fill);
        target->FillRoundedRectangle(drawBorder && opaque && ! border.solid ? border.stroke : snappedButton, brush);
    }

    if (drawBorder)
    {
        brush->SetColor(style.border);
        if (border.solid)
            target->FillRoundedRectangle(snappedButton, brush);
        else
            target->DrawRoundedRectangle(border.stroke, brush, border.widthDip);
    }

    const float ringOpacity = Detail::ClampProgress(focusOpacity);
    if (style.showFocus && ringOpacity > 0.0f)
    {
        if (style.focusRing == ButtonChromeFocusRing::Standard)
        {
            // The Standard two-stroke ring is painted from the palette's focus
            // strokes; callers passing a transparent/default-constructed palette
            // would get an invisible or wrong-theme ring.
            if (theme.focusStrokeOuter.a <= 0.0f && theme.focusStrokeInner.a <= 0.0f)
            {
                Debug::Error(L"DrawButtonChrome: a Standard focus ring requires a palette with visible focus strokes.");
            }
            // A ring fading in or out: the palette's strokes at the ring's opacity.
            const auto faded = [ringOpacity](const D2D1_COLOR_F& color) noexcept { return D2D1_COLOR_F{color.r, color.g, color.b, color.a * ringOpacity}; };
            DrawRawFocusRingStrokes(target, brush, faded(theme.focusStrokeOuter), faded(theme.focusStrokeInner), spec.bounds, cornerRadius);
        }
        else
        {
            DrawSingleFocusRing(target, brush, spec.bounds, style.focus, cornerRadius, style.focusOutsetDip * scale, style.focusStrokeDip * scale);
        }
    }

    if (spec.variant == ButtonVariant::IconOnly)
    {
        DrawRawCenteredText(
            host, target, brush, iconFormat ? iconFormat : textFormat, spec.text, OffsetButtonChromeRect(spec.bounds, offsetX, offsetY), style.text);
        return;
    }

    if (layout.hasDivider)
    {
        brush->SetColor(style.border);
        const float lineInset = 6.0f * scale;
        // W5.13: a 1 DIP (times the chrome's scale) line on whole device pixels.
        const float dividerPx = BorderWidthPxAt(pixelScale, 1.0f * scale);
        const float dividerX  = LineCenterDipAt(pixelScale, layout.dividerX, dividerPx);
        target->DrawLine(
            D2D1::Point2F(dividerX, spec.bounds.top + lineInset), D2D1::Point2F(dividerX, spec.bounds.bottom - lineInset), brush, dividerPx / pixelScale);
    }

    const D2D1_RECT_F textRect = OffsetButtonChromeRect(layout.textRect, offsetX, offsetY);
    DrawRawCenteredText(host, target, brush, textFormat, spec.text, textRect, style.text);

    if (layout.hasChevron)
    {
        const wchar_t chevronText[2]{spec.chevronGlyph != L'\0' ? spec.chevronGlyph : kButtonDropDownChevronGlyph, L'\0'};
        DrawRawCenteredText(host, target, brush, iconFormat ? iconFormat : textFormat, std::wstring_view(chevronText, 1u), layout.chevronRect, style.chevron);
    }
}
} // namespace

void DrawCenteredText(ControlHost& host,
                      std::wstring_view text,
                      const D2D1_RECT_F& rect,
                      FontRole fontRole,
                      const D2D1_COLOR_F& color,
                      DWRITE_TEXT_ALIGNMENT alignment,
                      DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                      bool wrap,
                      FlowDirection flowDirection,
                      IDWriteTextFormat* configuredFormat)
{
    auto* dc = host.GetDeviceContext();
    auto* format =
        configuredFormat ? configuredFormat : host.GetTextFormat(fontRole, alignment, paragraphAlignment, wrap, ResolveReadingDirection(flowDirection));
    if (! dc || ! format)
    {
        return;
    }

    if (auto* brush = host.GetSolidBrush(color))
    {
        DrawHostText(host, dc, text, format, rect, brush, kTextDrawOptions);
    }
}

void DrawCenteredTextBox(ControlHost& host,
                         std::wstring_view text,
                         D2D1_POINT_2F origin,
                         D2D1_SIZE_F size,
                         FontRole fontRole,
                         const D2D1_COLOR_F& color,
                         DWRITE_TEXT_ALIGNMENT alignment,
                         DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                         bool wrap,
                         FlowDirection flowDirection) noexcept
{
    auto* dc     = host.GetDeviceContext();
    auto* format = host.GetTextFormat(fontRole, alignment, paragraphAlignment, wrap, ResolveReadingDirection(flowDirection));
    if (! dc || ! format)
        return;
    if (auto* brush = host.GetSolidBrush(color))
        DrawHostText(host, dc, text, format, origin, size, brush, kTextDrawOptions);
}

void Detail::FailedRowTextDeleter::operator()(FailedRowText* text) const noexcept
{
    delete text;
}

void DrawFailedRowText(ControlHost& host,
                       std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter>& slot,
                       std::wstring_view text,
                       FontRole role,
                       const D2D1_RECT_F& box,
                       const D2D1_COLOR_F& color,
                       FlowDirection flowDirection) noexcept
{
    const float width  = box.right - box.left;
    const float height = box.bottom - box.top;
    auto* const dc     = host.GetDeviceContext();
    if (text.empty() || ! (width > 0.0f) || ! (height > 0.0f) || ! dc)
        return;
    auto* const format =
        host.GetTextFormat(role, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(flowDirection));
    auto* const factory = host.GetWriteFactory();
    if (! format || ! factory)
        return;
    const float dpi                = host.GetDpi();
    Detail::FailedRowText* current = slot.get();
    if (! current || ! current->layout || current->format.get() != format || current->dpi != dpi || current->heightDip != height || current->text != text)
    {
        if (! current)
        {
            slot.reset(new (std::nothrow) Detail::FailedRowText());
            current = slot.get();
            if (! current)
                return;
        }
        current->layout.reset();
        wil::com_ptr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS metrics{};
        if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, height, layout.put())) ||
            FAILED(layout->GetMetrics(&metrics)))
            return;
        if (! current->ellipsis || current->format.get() != format)
        {
            current->ellipsis.reset();
            if (FAILED(factory->CreateEllipsisTrimmingSign(format, current->ellipsis.put())))
                return;
        }
        const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0u, 0u};
        if (FAILED(layout->SetTrimming(&trimming, current->ellipsis.get())))
            return;
        try
        {
            current->text.assign(text);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        current->layout          = std::move(layout);
        current->format          = format;
        current->dpi             = dpi;
        current->widthDip        = width;
        current->heightDip       = height;
        current->naturalWidthDip = metrics.widthIncludingTrailingWhitespace;
    }
    else if (width != current->widthDip && (current->naturalWidthDip > width || current->naturalWidthDip > current->widthDip))
    {
        // The whole text does not fit one of the two widths: the line ends where this box ends.
        if (FAILED(current->layout->SetMaxWidth(width)))
            return;
        current->widthDip = width;
    }
    auto* const brush = host.GetSolidBrush(color);
    if (! brush)
        return;
    // Leading alignment: right to left, the layout's box ends at this box's right edge, wherever the reused layout is wider.
    const float left = flowDirection == FlowDirection::RightToLeft ? box.right - current->widthDip : box.left;
    dc->DrawTextLayout(D2D1::Point2F(left, box.top), current->layout.get(), brush, kTextDrawOptions);
    ++Detail::Work().lists.failedRowTexts;
}

namespace
{
// The chevron glyph centered in `rect`, drawn with `options` (DrawCenteredText's format and options when they are kTextDrawOptions);
// with `glyphBox`, its layout box has that size at `rect`'s origin instead of `rect`'s own size.
void DrawChevronGlyphWithOptions(ControlHost& host,
                                 const D2D1_RECT_F& rect,
                                 ChevronDirection direction,
                                 const D2D1_COLOR_F& color,
                                 D2D1_DRAW_TEXT_OPTIONS options,
                                 const D2D1_SIZE_F* glyphBox = nullptr) noexcept
{
    auto* dc = host.GetDeviceContext();
    if (! dc || rect.right <= rect.left || rect.bottom <= rect.top)
    {
        return;
    }

    constexpr wchar_t kFluentChevronLeft    = L'\uE76B';
    constexpr wchar_t kFluentChevronUp      = L'\uE70E';
    constexpr wchar_t kFluentChevronRight   = L'\uE76C';
    constexpr wchar_t kFluentChevronDown    = L'\uE70D';
    constexpr wchar_t kFallbackChevronLeft  = L'\u2039';
    constexpr wchar_t kFallbackChevronUp    = L'\u25B4';
    constexpr wchar_t kFallbackChevronRight = L'\u203A';
    constexpr wchar_t kFallbackChevronDown  = L'\u25BE';

    const bool useFluent = host.HasFluentIconFont();
    wchar_t glyph        = useFluent ? kFluentChevronDown : kFallbackChevronDown;
    switch (direction)
    {
        case ChevronDirection::Left: glyph = useFluent ? kFluentChevronLeft : kFallbackChevronLeft; break;
        case ChevronDirection::Up: glyph = useFluent ? kFluentChevronUp : kFallbackChevronUp; break;
        case ChevronDirection::Right: glyph = useFluent ? kFluentChevronRight : kFallbackChevronRight; break;
        case ChevronDirection::Down: break;
        default: break;
    }

    auto* format = host.GetTextFormat(useFluent ? FontRole::Icon : FontRole::Small,
                                      DWRITE_TEXT_ALIGNMENT_CENTER,
                                      DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                      false,
                                      ResolveReadingDirection(FlowDirection::LeftToRight));
    if (! format)
    {
        return;
    }
    if (auto* brush = host.GetSolidBrush(color))
    {
        if (glyphBox)
            DrawHostText(host, dc, std::wstring_view(&glyph, 1u), format, D2D1::Point2F(rect.left, rect.top), *glyphBox, brush, options);
        else
            DrawHostText(host, dc, std::wstring_view(&glyph, 1u), format, rect, brush, options);
    }
}

void DrawDisclosureChevronBox(ControlHost& host,
                              const D2D1_RECT_F& rect,
                              const D2D1_SIZE_F* glyphBox,
                              float expandedProgress,
                              const D2D1_COLOR_F& color,
                              ChevronDirection collapsedDirection) noexcept;
} // namespace

void DrawChevronGlyph(ControlHost& host, const D2D1_RECT_F& rect, ChevronDirection direction, const D2D1_COLOR_F& color) noexcept
{
    DrawChevronGlyphWithOptions(host, rect, direction, color, kTextDrawOptions);
}

void DrawDisclosureChevron(
    ControlHost& host, const D2D1_RECT_F& rect, float expandedProgress, const D2D1_COLOR_F& color, ChevronDirection collapsedDirection) noexcept
{
    DrawDisclosureChevronBox(host, rect, nullptr, expandedProgress, color, collapsedDirection);
}

void DrawDisclosureChevron(ControlHost& host,
                           const D2D1_RECT_F& rect,
                           D2D1_SIZE_F glyphBox,
                           float expandedProgress,
                           const D2D1_COLOR_F& color,
                           ChevronDirection collapsedDirection) noexcept
{
    DrawDisclosureChevronBox(host, rect, &glyphBox, expandedProgress, color, collapsedDirection);
}

namespace
{
void DrawDisclosureChevronBox(ControlHost& host,
                              const D2D1_RECT_F& rect,
                              const D2D1_SIZE_F* glyphBox,
                              float expandedProgress,
                              const D2D1_COLOR_F& color,
                              ChevronDirection collapsedDirection) noexcept
{
    auto* context = host.GetDeviceContext();
    if (! context || rect.right <= rect.left || rect.bottom <= rect.top)
    {
        return;
    }

    const DisclosureChevronVisualState visual = ResolveDisclosureChevronVisualState(expandedProgress, collapsedDirection);
    Detail::NoteMotionOffsetPaint(visual.rotationDegrees != 0.0f); // drawn turned: the Button's, the Expander's and the Tree's
    if (visual.rotationDegrees == 0.0f)
    {
        DrawChevronGlyphWithOptions(host, rect, visual.direction, color, kTextDrawOptions, glyphBox);
        return;
    }

    D2D1_MATRIX_3X2_F previousTransform{};
    context->GetTransform(&previousTransform);
    const D2D1_POINT_2F center = D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
    context->SetTransform(D2D1::Matrix3x2F::Rotation(visual.rotationDegrees, center) * previousTransform);
    auto restoreTransform = wil::scope_exit([&] { context->SetTransform(previousTransform); });

    // Drawn without the clip option: a text draw clipped to its box under a rotation changes pixels the glyph does not ink, by
    // one level, anywhere in the rotated box (TestDirect2DRotatedClippedTextChangesPixelsItDoesNotInk shows it), and a rotated
    // box reaches outside `rect` (a 180 x 32 Button's by up to 91 DIP from its center), outside the control's declared reach.
    // The glyph's ink is centered and small, so without the clip only its ink is drawn, where it was.
    DrawChevronGlyphWithOptions(
        host, rect, visual.direction, color, static_cast<D2D1_DRAW_TEXT_OPTIONS>(kTextDrawOptions & ~D2D1_DRAW_TEXT_OPTIONS_CLIP), glyphBox);
}
} // namespace

DisclosureChevronVisualState ResolveDisclosureChevronVisualState(float expandedProgress, ChevronDirection collapsedDirection) noexcept
{
    collapsedDirection   = collapsedDirection == ChevronDirection::Left ? ChevronDirection::Left : ChevronDirection::Right;
    const float progress = std::clamp(expandedProgress, 0.0f, 1.0f);
    if (progress <= 0.0f)
    {
        return {.direction = collapsedDirection};
    }
    if (progress >= 1.0f)
    {
        return {.direction = ChevronDirection::Down};
    }

    const float rotationDegrees = collapsedDirection == ChevronDirection::Left ? -90.0f * progress : 90.0f * progress;
    return {.direction = collapsedDirection, .rotationDegrees = rotationDegrees};
}

void DrawTextWithMnemonic(ControlHost& host,
                          std::wstring_view text,
                          const D2D1_RECT_F& rect,
                          FontRole fontRole,
                          const D2D1_COLOR_F& color,
                          wchar_t mnemonic,
                          DWRITE_TEXT_ALIGNMENT alignment,
                          DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                          bool wrap,
                          FlowDirection flowDirection)
{
    const std::optional<size_t> mnemonicIndex = FindMnemonicTextIndex(text, mnemonic);
    if (! mnemonicIndex)
    {
        DrawCenteredText(host, text, rect, fontRole, color, alignment, paragraphAlignment, wrap, flowDirection);
        return;
    }

    auto* dc      = host.GetDeviceContext();
    auto* format  = host.GetTextFormat(fontRole, alignment, paragraphAlignment, wrap, ResolveReadingDirection(flowDirection));
    auto* factory = host.GetWriteFactory();
    auto* brush   = host.GetSolidBrush(color);
    if (! dc || ! format || ! factory || ! brush)
    {
        DrawCenteredText(host, text, rect, fontRole, color, alignment, paragraphAlignment, wrap, flowDirection);
        return;
    }

    const float width  = (std::max)(1.0f, rect.right - rect.left);
    const float height = (std::max)(1.0f, rect.bottom - rect.top);
    wil::com_ptr<IDWriteTextLayout> layout;
#if DXUI_ENABLE_DIAGNOSTICS
    ++testMnemonicLayoutCreations;
#endif
    if (FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, height, layout.addressof())) || ! layout)
    {
        DrawCenteredText(host, text, rect, fontRole, color, alignment, paragraphAlignment, wrap, flowDirection);
        return;
    }

    const DWRITE_TEXT_RANGE range{static_cast<UINT32>(*mnemonicIndex), 1u};
    static_cast<void>(layout->SetUnderline(TRUE, range));
    PaintExtentAccess::NoteTextInk(host, layout.get(), D2D1::Point2F(rect.left, rect.top));
    dc->DrawTextLayout(D2D1::Point2F(rect.left, rect.top), layout.get(), brush, kTextDrawOptions);
}

std::wstring_view GetCheckboxCheckGlyph(const ControlHost& host) noexcept
{
    return host.HasFluentIconFont() ? kFluentCheckGlyph : kFallbackCheckGlyph;
}

FontRole GetCheckboxCheckFontRole(const ControlHost& host) noexcept
{
    return host.HasFluentIconFont() ? FontRole::Icon : FontRole::Small;
}

DWRITE_READING_DIRECTION ResolveReadingDirection(FlowDirection flowDirection) noexcept
{
    return flowDirection == FlowDirection::RightToLeft ? DWRITE_READING_DIRECTION_RIGHT_TO_LEFT : DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
}

float ResolveConstrainedExtent(const LayoutConstraint& constraint, float availableExtent) noexcept
{
    const float available = (std::max)(0.0f, availableExtent);
    const float minExtent = (std::max)(0.0f, constraint.minExtent);
    const float maxExtent = (std::max)(minExtent, constraint.maxExtent);
    if (available <= minExtent)
    {
        return available;
    }

    const float preferredExtent = (std::clamp)(constraint.preferredExtent, minExtent, maxExtent);
    return (std::clamp)(preferredExtent, minExtent, (std::min)(available, maxExtent));
}

[[nodiscard]] ToggleLayoutMetrics BuildToggleLayoutMetrics(const D2D1_RECT_F& bounds, bool checked, bool compactSwitchOnly) noexcept
{
    ToggleLayoutMetrics metrics{};
    metrics.compactSwitchOnly = compactSwitchOnly;

    const D2D1_RECT_F rowRect = D2D1::RectF(bounds.left + 1.0f, bounds.top + 1.0f, bounds.right - 1.0f, bounds.bottom - 1.0f);
    metrics.backgroundRect    = rowRect;

    const float trackTop  = rowRect.top + ((rowRect.bottom - rowRect.top - kToggleTrackHeightDip) * 0.5f);
    const float trackLeft = compactSwitchOnly ? (rowRect.left + ((rowRect.right - rowRect.left - kToggleTrackWidthDip) * 0.5f))
                                              : (rowRect.right - kToggleTrackWidthDip - kToggleTrackTrailingPaddingDip);
    metrics.trackRect     = D2D1::RectF(trackLeft, trackTop, trackLeft + kToggleTrackWidthDip, trackTop + kToggleTrackHeightDip);

    if (compactSwitchOnly)
    {
        const D2D1_RECT_F compactBackground =
            D2D1::RectF(metrics.trackRect.left - 8.0f, metrics.trackRect.top - 6.0f, metrics.trackRect.right + 8.0f, metrics.trackRect.bottom + 6.0f);
        metrics.backgroundRect = D2D1::RectF((std::max)(rowRect.left, compactBackground.left),
                                             (std::max)(rowRect.top, compactBackground.top),
                                             (std::min)(rowRect.right, compactBackground.right),
                                             (std::min)(rowRect.bottom, compactBackground.bottom));
        metrics.textRect       = D2D1::RectF(metrics.backgroundRect.left, metrics.backgroundRect.top, metrics.backgroundRect.left, metrics.backgroundRect.top);
    }
    else
    {
        const float textLeft  = rowRect.left + kToggleRowPaddingXDip;
        const float textRight = (std::max)(textLeft, metrics.trackRect.left - kToggleTextTrackGapDip);
        metrics.textRect      = D2D1::RectF(textLeft, rowRect.top + 2.0f, textRight, rowRect.bottom - 2.0f);
    }

    metrics.focusRect    = InflateRect(metrics.backgroundRect, -1.5f, -1.5f);
    const float knobLeft = checked ? (metrics.trackRect.right - kToggleKnobInsetDip - kToggleKnobDiameterDip) : (metrics.trackRect.left + kToggleKnobInsetDip);
    metrics.knobRect     = D2D1::RectF(knobLeft,
                                       metrics.trackRect.top + kToggleKnobInsetDip,
                                       knobLeft + kToggleKnobDiameterDip,
                                       metrics.trackRect.top + kToggleKnobInsetDip + kToggleKnobDiameterDip);
    return metrics;
}

void Panel::DetachChildPreservingInheritance(Control& child) noexcept
{
    child._detachedFlowDirection = child.GetFlowDirection();
    child._detachedDensity       = child.GetDensity();
    child._parent                = nullptr;
    child.PropagateHost(nullptr);
}

void Panel::OnDescendantDetaching(Control& /*subtree*/) noexcept
{
}

void Panel::OnDescendantDetached(Control& /*subtree*/) noexcept
{
}

void Panel::NotifyContainersOfDetaching(Control& subtree, DescendantDetachPhase phase) noexcept
{
    const std::weak_ptr<int> subtreeLifetime = subtree.GetLifetimeToken();
    const std::weak_ptr<int> ownerLifetime   = GetLifetimeToken();
    ControlHost* const ownerHost             = GetHost();
    Control* const ownerParent               = _parent;
    for (Control* ancestor = this; ancestor && ! subtreeLifetime.expired();)
    {
        const std::weak_ptr<int> ancestorLifetime = ancestor->GetLifetimeToken();
        if (auto* const container = dynamic_cast<Panel*>(ancestor))
        {
            if (phase == DescendantDetachPhase::Detaching)
                container->OnDescendantDetaching(subtree);
            else
                container->OnDescendantDetached(subtree);
        }
        if (ownerLifetime.expired() || ancestorLifetime.expired() || subtreeLifetime.expired() || GetHost() != ownerHost || _parent != ownerParent ||
            (phase == DescendantDetachPhase::Detaching ? subtree._parent != this : subtree._parent != nullptr))
            return;
        ancestor = ancestor->_parent;
    }
}

std::unique_ptr<Control> Panel::TakeChild(size_t index) noexcept
{
    if (index >= _children.size() || ! _children[index])
        return {};

    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Control* const requested               = _children[index].get();
    const std::weak_ptr<int> childLifetime = requested->GetLifetimeToken();
    ControlHost* const initialHost         = GetHost();
    const uint64_t focusBeforeObservers    = initialHost ? initialHost->_focusRequestRevision : 0u;
    // Capture callbacks run while the child is still attached.
    NotifyContainersOfDetaching(*requested, DescendantDetachPhase::Detaching);
    if (ownerLifetime.expired() || childLifetime.expired())
        return {};
    ControlHost* const host = GetHost();
    if (host != initialHost)
        return {};
    if (host)
    {
        if (Control* focused = host->GetFocusControl(); host->_focusRequestRevision != focusBeforeObservers && focused && IsControlInTree(requested, focused))
            return {};
        const uint64_t focusBeforeCancellation = host->_focusRequestRevision;
        // The host's own capture (the mouse, the primary contact), whatever capture scope a pointer callback opened, and every
        // touch or pen contact's capture slot inside the subtree (W5.8).
        if (Control* captured = host->_capturedControl; captured && IsControlInTree(requested, captured))
            host->CancelCapturedControlInteraction();
        if (ownerLifetime.expired() || childLifetime.expired() || GetHost() != host)
            return {};
        ControlCaptureAccess::CancelContactCapturesIn(*host, *requested);
        if (ownerLifetime.expired() || childLifetime.expired() || GetHost() != host)
            return {};
        // Cancellation can choose newer focus (including reaffirming it) or start another gesture.
        if (Control* focused = host->GetFocusControl();
            host->_focusRequestRevision != focusBeforeCancellation && focused && IsControlInTree(requested, focused))
            return {};
        if (Control* captured = host->_capturedControl; captured && IsControlInTree(requested, captured))
            return {};
        if (Control* focused = host->GetFocusControl(); focused && IsControlInTree(requested, focused))
            host->SetFocusControl(nullptr);
        if (ownerLifetime.expired() || childLifetime.expired() || GetHost() != host)
            return {};
        // W5.5: with the layout transition on, the child's picture is made now, while it is still this panel's and drawn; the
        // next layout pass fades it out where it was drawn. Its paint is application code: it may retire this panel or the
        // child, or put the focus or a capture back into the child. It runs before the guards below, which then keep such a
        // child in place (the picture of a child that stays is released by the next pass).
        if (_sideState && _sideState->layoutGlide) [[unlikely]]
        {
            PaintExtentAccess::CaptureRemovedChild(*this, *requested);
            if (ownerLifetime.expired() || childLifetime.expired() || GetHost() != host)
                return {};
        }
        // Preserve focus/capture restored by the callback instead of detaching its live target.
        if (Control* focused = host->GetFocusControl(); focused && IsControlInTree(requested, focused))
            return {};
        if (Control* captured = host->_capturedControl; captured && IsControlInTree(requested, captured))
            return {};
    }

    // Focus/capture callbacks can shift or remove the requested slot. Resolve its identity after those callbacks.
    for (auto& slot : _children)
    {
        if (slot.get() != requested)
            continue;
        auto child = std::move(slot);
        // Detach before callbacks so they cannot restore focus to a departing subtree.
        DetachChildPreservingInheritance(*child);
        if (childLifetime.expired())
        {
            static_cast<void>(child.release());
            return {};
        }
        if (ownerLifetime.expired())
            return child;
        NotifyContainersOfDetaching(*child, DescendantDetachPhase::Detached);
        if (childLifetime.expired())
        {
            static_cast<void>(child.release());
            return {};
        }
        if (! ownerLifetime.expired())
        {
            InvalidateMeasure();
            if (ownerLifetime.expired())
                return child;
            if (host && GetHost() == host)
                host->RefreshAccessibilitySnapshot();
            if (! ownerLifetime.expired())
                RequestInvalidate();
        }
        return child;
    }
    return {};
}

void Panel::NotifyChildTreeChanged() noexcept
{
    if (ControlHost* const host = GetHost())
        host->NotifyRetainedTreeMutation();
}

size_t Panel::CompactChildren() noexcept
{
    const size_t removed = std::erase_if(_children, [](const std::unique_ptr<Control>& child) noexcept { return ! child; });
    if (removed == 0u)
        return 0u;
    NotifyChildTreeChanged();
    // The children's indices, and the accessibility paths built from them, changed.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    InvalidateMeasure();
    if (lifetime.expired())
        return removed;
    if (ControlHost* const host = GetHost())
        host->RefreshAccessibilitySnapshot();
    if (! lifetime.expired())
        RequestInvalidate();
    return removed;
}

void Panel::ClearChildren() noexcept
{
    // Dispatch against the entry snapshot. Reentrant additions stay in the live panel while the original owners are
    // detached from it, so recursive ClearChildren calls cannot invalidate this pass.
    auto children = std::exchange(_children, std::vector<std::unique_ptr<Control>>{});
    // Every child leaves the panel before the first callback, which may destroy it: the children outlive it here.
    for (const auto& child : children)
    {
        if (child)
            child->_parent = nullptr;
    }
    // The request below, or the detach of one child, may destroy the host: it takes the others off itself.
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Detail::HostChange walk(Detail::g_hostWalks, *this, ownerLifetime, GetHost(), nullptr);
    walk.held = &children;
    InvalidateMeasure();
    for (auto& child : children)
    {
        if (child)
        {
            const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(*child);
            walk.leaving                           = child.get();
            walk.leavingLifetime                   = &childLifetime;
            child->PropagateHost(nullptr);
            walk.leaving         = nullptr;
            walk.leavingLifetime = nullptr;
            if (childLifetime.expired())
            {
                static_cast<void>(child.release());
            }
        }
    }
}

std::span<std::unique_ptr<Control>> Panel::GetChildren() noexcept
{
    return _children;
}

std::span<const std::unique_ptr<Control>> Panel::GetChildren() const noexcept
{
    return _children;
}

size_t Panel::GetLogicalChildCount() const noexcept
{
    return _children.size();
}

Control* Panel::GetLogicalChild(size_t index) noexcept
{
    return index < _children.size() ? _children[index].get() : nullptr;
}

const Control* Panel::GetLogicalChild(size_t index) const noexcept
{
    return index < _children.size() ? _children[index].get() : nullptr;
}

void Panel::PropagateHost(ControlHost* host) noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const Detail::HostChange walk(Detail::g_hostWalks, *this, ownerLifetime, GetHost(), host);
    if (_sideState && _sideState->layoutGlide && host != GetHost()) [[unlikely]]
        PaintExtentAccess::LandLayoutGlide(*this, true); // W5.5: leaving or changing host lands and releases the glide
    Control::PropagateHost(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    // A child's attach or detach is application code. Where it moves the panel, that change walks every child itself: this one stops.
    ForEachPanelChildCallback(
        *this, ownerLifetime, [host](Control& child) { child.PropagateHost(host); }, NoopPanelChildCallback{}, [this, host] { return GetHost() == host; });
}

void Panel::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Control::OnFlowDirectionChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    ForEachPanelChildCallback(*this, ownerLifetime, [](Control& child) { child.OnFlowDirectionChanged(); });
}

void Panel::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Control::OnDensityChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    ForEachPanelChildCallback(*this,
                              ownerLifetime,
                              [](Control& child)
    {
        if (! child.HasExplicitDensity())
        {
            child.OnDensityChanged();
        }
    });
}

void Panel::OnHidden() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (_sideState && _sideState->layoutGlide) [[unlikely]]
        PaintExtentAccess::LandLayoutGlide(*this, true); // W5.5: a hidden panel's glide lands and its block is released
    Control::OnHidden();
    if (ownerLifetime.expired())
    {
        return;
    }
    ForEachPanelChildCallback(*this, ownerLifetime, [](Control& child) { child.OnHidden(); });
}

void Panel::OnHostDpiChanged(ControlHost& host) noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (_sideState && _sideState->layoutGlide) [[unlikely]]
        PaintExtentAccess::LandLayoutGlide(*this, false); // W5.5: the glide lands at a DPI change
    Control::OnHostDpiChanged(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    ForEachPanelChildCallback(*this, ownerLifetime, [&host](Control& child) { child.OnHostDpiChanged(host); });
}

void Panel::Paint(ControlHost& host) const
{
    // Culling (W4.10): a visible child whose painted extent (bounds plus reach, a panel's with its descendants) misses the paint
    // clip is not painted. The extent maps through the world transform as drawn, so a transform set by any ancestor counts.
    D2D1_MATRIX_3X2_F transform = D2D1::Matrix3x2F::Identity();
    const bool cull             = host._paintClipBounded;
    if (cull)
    {
        if (auto* dc = host.GetDeviceContext())
            dc->GetTransform(&transform);
    }
    // W5.5: a panel whose children glide draws each moving child where the glide puts it (one test per paint without it), and
    // first, under them, the pictures of the children it removed while they fade out.
    if (_sideState && _sideState->layoutGlide) [[unlikely]]
        PaintExtentAccess::PaintLayoutGlidePictures(host, *this);
    const Control::SideState::LayoutGlide* const glide = _sideState ? PaintExtentAccess::PaintedLayoutGlide(host, *this) : nullptr;
    const auto paintChild                              = [&host, cull, &transform, glide](const Control& child)
    {
        ++Detail::Work().frame.treeVisitsPaint;
        if (child.IsVisible() && ! Detail::IsExcludedByPageTransition(child)) // W5.6: a connected element a PageHost draws itself
        {
            if (CompositionLayersAccess::Divert(host, child)) [[unlikely]]
                return; // W5.9: the child is painted into its compositor layer, not into this surface
            RenderEffectsAccess::Sample drawn{};
            const bool glides = glide && glide->Visual(host, child, glide->shownUs, drawn);
            D2D1_RECT_F extent{};
            if (cull && PaintExtentAccess::Extent(host, child, extent))
            {
                if (glides) [[unlikely]]
                    extent = RenderEffectsAccess::BoxOf(extent, drawn.matrix);
                if (PaintExtentAccess::MissesClip(host, transform, extent))
                {
                    ++Detail::Work().frame.paintCulled;
                    return;
                }
            }
            const PaintExtentAccess::PaintingScope painting(host, child, glides ? &drawn : nullptr);
            if (painting.SkipsPaint())
                return; // W5.3: opacity 0 or a non-invertible transform
            ++Detail::Work().frame.paintExecutions;
            void* observerContext = nullptr;
            if (const Detail::PaintObserverForTest observer = Detail::GetPaintObserverForTest(observerContext)) [[unlikely]]
                observer(child, observerContext);
            Detail::NoteMotionOffsetPaint(glides && drawn.transformed);
            child.Paint(host);
        }
    };
    const auto shouldContinue = [&host]() noexcept { return PaintTreeAccess::IsCurrent(host); };
    if (! host.IsInitialRootChildBatchActive(*this))
    {
        ForEachPanelChildCallback(*this, GetLifetimeToken(), paintChild, NoopPanelChildCallback{}, shouldContinue);
        return;
    }

    ForEachPanelChildCallback(*this,
                              GetLifetimeToken(),
                              paintChild,
                              [this, &host](Control& child)
    {
        if (child.IsVisible())
            host.FlushInitialRootChildBatch(*this);
    },
                              shouldContinue);
}

void Panel::PaintOverlay(ControlHost& host) const
{
    const Control::SideState::LayoutGlide* const glide = _sideState ? PaintExtentAccess::PaintedLayoutGlide(host, *this) : nullptr;
    ForEachPanelChildCallback(*this,
                              GetLifetimeToken(),
                              [&host, glide](const Control& child)
    {
        if (child.IsVisible() && ! Detail::IsExcludedByPageTransition(child)) // W5.6: a connected element a PageHost draws itself
        {
            if (CompositionLayersAccess::DivertOverlay(host, child)) [[unlikely]]
                return; // W5.9: the child's layer holds its overlay pass
            // W5.5: a gliding child's overlay content moves with it.
            RenderEffectsAccess::Sample drawn{};
            const bool glides = glide && glide->Visual(host, child, glide->shownUs, drawn);
            // W4.10: below an undeclared control the overlay pass culls nothing either (it may draw its overlay anywhere).
            const PaintExtentAccess::OverlayScope overlay(host, child, glides ? &drawn : nullptr);
            child.PaintOverlay(host);
        }
    },
                              NoopPanelChildCallback{},
                              [&host]() noexcept { return PaintTreeAccess::IsCurrent(host); });
}

bool Panel::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // W5.7: a ScrollPanel's scroll motion advances here, whichever Tick override of a subclass chains to this one.
    bool keepTicking = false;
    if (ControlModelQueryAccess::AccessibilityKind(*this) == Detail::AccessibilityControlKind::ScrollPanel)
    {
        const auto lifetime = GetLifetimeToken();
        keepTicking         = Detail::ScrollFeelAccess::AdvanceScrollPanel(static_cast<ScrollPanel&>(*this), host, nowTickMs);
        if (lifetime.expired())
            return false;
    }
    // W5.5: the children's layout glide advances here, whichever panel class adopted it.
    if (_sideState && _sideState->layoutGlide) [[unlikely]]
        keepTicking = PaintExtentAccess::TickLayoutGlide(*this, host, nowTickMs) || keepTicking;
    // The host's frame schedule ticks each requesting child itself; only a direct call walks the children.
    if (host._tickWakeFrame)
        return keepTicking;
    const auto ownerLifetime = GetLifetimeToken();
    ForEachPanelChildCallback(*this,
                              ownerLifetime,
                              [&host, nowTickMs, &keepTicking](Control& child)
    {
        ++Detail::Work().frame.treeVisitsTick;
        if (child.IsVisible())
        {
            keepTicking = RenderEffectsAccess::Tick(child, host, nowTickMs) || keepTicking;
        }
    });
    return ! ownerLifetime.expired() && keepTicking;
}

Control* Panel::HitTest(D2D1_POINT_2F point)
{
    // W5.3: a child its render effects draw outside the panel is hit there (a tree without effects keeps the pre-test alone).
    const bool inside = Control::HitTest(point) != nullptr;
    if (! inside && ! PaintExtentAccess::ChildrenMayHitOutside(*this, point))
    {
        return nullptr;
    }

    const auto ownerLifetime = GetLifetimeToken();
    if (Control* const hit = FindPanelChildHit(*this,
                                               ownerLifetime,
                                               [point](Control& child)
    {
        ++Detail::Work().frame.treeVisitsHitTest;
        return RenderEffectsAccess::HitTest(child, point);
    }))
        return hit;
    return ownerLifetime.expired() || ! inside ? nullptr : this;
}

const Control* Panel::HitTest(D2D1_POINT_2F point) const
{
    return const_cast<Panel*>(this)->HitTest(point);
}

Control* Panel::HitTestOverlay(D2D1_POINT_2F point)
{
    if (! IsVisible() || ! IsEnabled())
    {
        return nullptr;
    }

    return FindPanelChildHit(*this, GetLifetimeToken(), [point](Control& child) { return RenderEffectsAccess::HitTestOverlay(child, point); });
}

const Control* Panel::HitTestOverlay(D2D1_POINT_2F point) const
{
    return const_cast<Panel*>(this)->HitTestOverlay(point);
}

void PageHost::SetPage(std::unique_ptr<Control> page, std::wstring connectedAnimationKey)
{
    const auto invalidateGeometry               = ControlModelQueryAccess::InvalidateGeometry(*this);
    const std::weak_ptr<int> ownerLifetime      = GetLifetimeToken();
    Control* expectedCurrent                    = _currentPage.get();
    Control* expectedOutgoing                   = _outgoingPage.get();
    std::weak_ptr<int> expectedCurrentLifetime  = expectedCurrent ? GetControlLifetimeToken(*expectedCurrent) : std::weak_ptr<int>{};
    std::weak_ptr<int> expectedOutgoingLifetime = expectedOutgoing ? GetControlLifetimeToken(*expectedOutgoing) : std::weak_ptr<int>{};
    const auto rolesUnchanged                   = [this, &expectedCurrent, &expectedOutgoing, &expectedCurrentLifetime, &expectedOutgoingLifetime]() noexcept
    {
        return _currentPage.get() == expectedCurrent && _outgoingPage.get() == expectedOutgoing &&
               (expectedCurrent == nullptr || ! expectedCurrentLifetime.expired()) && (expectedOutgoing == nullptr || ! expectedOutgoingLifetime.expired());
    };

    const std::weak_ptr<int> incomingLifetime = page ? GetControlLifetimeToken(*page) : std::weak_ptr<int>{};
    // A page of the PageHost was asked to leave and is still its page. If the call ends so, the page may stand elsewhere than the
    // PageHost: its detach is over, or stopped where a child of it moved the PageHost. It joins the PageHost's host again. Runs last,
    // once the page the call brought is detached.
    bool keptLeaves      = false;
    const auto keepWhole = wil::scope_exit([this, &keptLeaves, &ownerLifetime]() noexcept
    {
        if (keptLeaves && ! ownerLifetime.expired())
            AttachPagesWhole();
    });
    Detail::PageInHand incoming(*this, nullptr);
    // A page this call does not install is refused: detached from the host it was attached to, then destroyed.
    const auto refuse = wil::scope_exit([&page, &incomingLifetime, &incoming]() noexcept
    {
        if (! page)
            return;
        if (! incomingLifetime.expired())
        {
            page->_parent     = nullptr; // the page outlives a PageHost that application code destroyed
            incoming.page     = page.get();
            incoming.lifetime = incomingLifetime;
            page->PropagateHost(nullptr);
        }
        if (incomingLifetime.expired())
            static_cast<void>(page.release());
    });
    if (page)
    {
        if (IsRenderStageActive())
        {
            // The next explicit preparation applies the new page bounds; paint never performs layout.
            _childBoundsPending = true;
            LayoutScopeAccess::MarkPending(*this);
            if (auto* const host = GetHost())
                host->_pendingStages.page = true;
        }
        else
        {
            page->SetBounds(GetBounds());
        }
        if (incomingLifetime.expired())
        {
            static_cast<void>(page.release());
            return;
        }
        if (ownerLifetime.expired())
        {
            return;
        }
        if (! rolesUnchanged())
        {
            return;
        }
        page->ReparentWithPreviousInheritance(this, GetHost(), page->GetFlowDirection(), page->GetDensity());
        if (incomingLifetime.expired())
        {
            static_cast<void>(page.release());
            return;
        }
        if (ownerLifetime.expired())
        {
            return;
        }
        if (! rolesUnchanged())
        {
            return;
        }
    }

    // In hand only now: the attach follows a PageHost taken out during it by itself, with the whole subtree. Detached inside its own
    // attach, the page would be on no host while the attach goes on to put its other children on the host that was left.
    // A PageHost taken out until now has the page with it.
    incoming.page     = page.get();
    incoming.lifetime = incomingLifetime;
    incoming.left     = false;

    ControlHost* const host = GetHost();
    // Asked after each step that runs application code (a page's detach, a page's destructor, a focus or capture callback): whether
    // the call goes on. A PageHost that left its host there, even if it came back, has detached the page that arrives, and attached
    // again the page that leaves, which must not be destroyed on that host: the call ends, also one that brings no page, and the
    // PageHost stays as its own detach left it.
    const auto goesOn = [&ownerLifetime, &rolesUnchanged, &page, &incomingLifetime, &incoming, host]() noexcept
    { return ! ownerLifetime.expired() && rolesUnchanged() && ! incoming.left && (! page || (! incomingLifetime.expired() && page->_host == host)); };
    // A page whose class keeps the host from it is refused before anything of the PageHost's own pages is touched.
    if (page && ! goesOn())
        return;
    // W5.6: "remove" lands at once and makes no snapshot; "reduce" and "full" animate (DxUi.PageTransition.h), unless the PageHost
    // is not shown: nothing would tick or paint the transition, which would keep the page that leaves until the next show.
    const bool animate = host && _currentPage && page && Detail::ResolvePageTransitionMode(*host) != Detail::PageTransitionMode::Remove &&
                         ! PageTransitionAccess::IsNotShown(*host, *this);
    if (! animate)
    {
        // W5.4 slice two: a page change that does not animate lands at once: one landing, no start.
        const bool landsAtOnce = host && _currentPage && page;
        if (_outgoingPage)
        {
            keptLeaves = true;
            _outgoingPage->PropagateHost(nullptr);
            if (! goesOn())
            {
                return;
            }
            keptLeaves = false;
            _outgoingPage.reset();
            expectedOutgoing = nullptr;
            expectedOutgoingLifetime.reset();
            // Its destructor is application code: a page change made there won, and its page is not this call's to detach.
            if (! goesOn())
            {
                return;
            }
        }
        if (_currentPage)
        {
            keptLeaves = true;
            _currentPage->PropagateHost(nullptr);
        }
        if (! goesOn())
        {
            return;
        }
        keptLeaves    = false;
        incoming.page = nullptr;
        _currentPage  = std::move(page); // destroys the page it replaces
        if (ownerLifetime.expired() || ! FinishTransition())
        {
            return;
        }
        if (ControlHost* const landedOn = GetHost(); landsAtOnce && landedOn)
            Detail::NoteMotion(*this,
                               nullptr,
                               nullptr,
                               Detail::PageChangeToken(Detail::ResolvePageTransitionMode(*landedOn)),
                               Detail::AnimationClockUs(landedOn->GetAnimationTickMs()),
                               true,
                               Detail::MotionFieldKind::Value);
        RequestInvalidate();
        return;
    }

    // W5.14: a slide the theme no longer allows (it turned to Reduce since the last tick) lands now, not at the next tick, so the
    // cross-fade that starts here pictures its page at rest.
    if (PageTransitionAccess::EndsAtPageChange(*this, *host))
    {
        if (! FinishTransition())
            return;
        expectedOutgoing = nullptr;
        expectedOutgoingLifetime.reset();
        if (! goesOn())
            return;
    }

    // W5.6: a SetPage during a transition that has painted starts from what it shows (the next paint renders it into the
    // outgoing snapshot); one before any of it was painted replaces only the incoming page, which was never shown.
    const bool interrupted     = HasActiveTransition() && _outgoingPage;
    const bool retarget        = interrupted && TransitionPainted();
    const bool replaceIncoming = interrupted && ! retarget;
    if (replaceIncoming)
    {
        keptLeaves = true;
        _currentPage->PropagateHost(nullptr);
        if (! goesOn())
        {
            return;
        }
        keptLeaves = false;
        _currentPage.reset();
        expectedCurrent = nullptr;
        expectedCurrentLifetime.reset();
    }
    else if (retarget && ! PageTransitionAccess::OutgoingFromSnapshot(*this))
    {
        // W5.6: the outgoing page shown live goes into the composite of the next paint: kept until then (rule 6).
        if (_retiredPage && (! ReleaseRetiredPage() || ! rolesUnchanged()))
        {
            return;
        }
        _retiredPage     = std::move(_outgoingPage);
        expectedOutgoing = nullptr;
        expectedOutgoingLifetime.reset();
    }
    else if (_outgoingPage)
    {
        keptLeaves = true;
        _outgoingPage->PropagateHost(nullptr);
        if (! goesOn())
        {
            return;
        }
        keptLeaves = false;
        _outgoingPage.reset();
        expectedOutgoing = nullptr;
        expectedOutgoingLifetime.reset();
    }

    // Review 3, finding 3: the callbacks above (PropagateHost, ReleaseRetiredPage) may have detached the PageHost and destroyed
    // `host`, which the block below reads.
    if (! goesOn())
    {
        return;
    }

    // Review 4: the page that goes out ends its input now, before anything is snapshotted, as a page taken out of a Panel
    // does (Panel::TakeChild): the capture or a touch or pen contact held inside it is cancelled and a focus inside it is
    // cleared (a ComboBox closes its list when it loses the focus). Only its pixels stay until landing. A focus the
    // application moves into the incoming page after SetPage is left alone.
    if (Control* const leaving = replaceIncoming ? nullptr : _currentPage.get())
    {
        if (Control* const captured = host->_capturedControl; captured && IsControlInTree(leaving, captured))
            host->CancelCapturedControlInteraction();
        if (! goesOn())
            return;
        ControlCaptureAccess::CancelContactCapturesIn(*host, *leaving);
        if (! goesOn())
            return;
        if (Control* const focused = host->GetFocusControl(); focused && IsControlInTree(leaving, focused))
            host->SetFocusControl(nullptr);
        if (! goesOn())
            return;
        // Review 3, finding 2: a callback above may have put the focus or the capture back inside the page (a focus-lost
        // handler that focuses its control again). SetPage cannot refuse as Panel::TakeChild does: it ends them once more,
        // with their notifications (the control was told it had them again). What a callback restores after that is
        // dropped by the next message's prune, the page being no logical child by then.
        if (Control* const captured = host->_capturedControl; captured && IsControlInTree(leaving, captured))
            host->CancelCapturedControlInteraction();
        if (! goesOn())
            return;
        if (Control* const focused = host->GetFocusControl(); focused && IsControlInTree(leaving, focused))
            host->SetFocusControl(nullptr);
        if (! goesOn())
            return;
        // Review 3, finding 4: the page stays hosted until landing, so what ends when a control leaves its host
        // (Control::PropagateHost) is ended here: its scrollers' pans, flings and wheel springs stop where they are drawn, and
        // a tooltip shown or pending for one of its controls is resolved again at the next frame (the PageHost in transition
        // hits nothing, so it ends).
        Detail::ScrollFeelAccess::EndGesturesIn(*leaving, *host, Detail::ScrollFeelAccess::EndScope::EveryMotion);
        if (! goesOn())
            return;
        if (host->MarkTooltipTargetStale())
        {
            host->OnTooltipScheduleChanged();
            if (! goesOn())
                return;
        }
    }

    NoteHitTestChange(*this, HitRevisionSite::PageTransitionStart); // a PageHost in transition hits nothing
    // W5.6: what the page at rest drew (its reach included) is repainted; from now on the PageHost draws inside its bounds
    // alone, so every cached extent of the host is stale.
    if (! HasActiveTransition())
        RequestInvalidate();
    if (! goesOn())
    {
        return;
    }
    ++host->_paintTopologyRevision;
    if (! replaceIncoming)
        _outgoingPage = std::move(_currentPage);
    incoming.page = nullptr;
    _currentPage  = std::move(page);

    const Control* source = nullptr;
    const Control* target = nullptr;
    if (! connectedAnimationKey.empty() && _outgoingPage && _currentPage)
    {
        source = FindConnectedAnimationControl(_outgoingPage.get(), connectedAnimationKey);
        target = source ? FindConnectedAnimationControl(_currentPage.get(), connectedAnimationKey) : nullptr;
    }
    StartTransitionMotion(*host, source, target, retarget, replaceIncoming);

    host->RequestAnimation(*this);
    if (! ownerLifetime.expired() && GetHost() == host)
        RequestInvalidate();
}

Control* PageHost::GetPage() noexcept
{
    return _currentPage.get();
}

const Control* PageHost::GetPage() const noexcept
{
    return _currentPage.get();
}

void PageHost::Paint(ControlHost& host) const
{
    Control* const current = _currentPage.get();
    if (! current)
    {
        return;
    }

    if (! HasActiveTransition())
    {
        // W5.12: a hidden page paints nothing, as a panel's hidden child. Hidden, it is not arranged at the page host's
        // bounds either, so what it would draw stands where it was, outside this control's extent.
        if (! current->IsVisible())
            return;
        Detail::NotePaintDispatch();
        // W4.10: a page paints under its own painting scope, as a panel's child does: below an undeclared page nothing is culled.
        const PaintExtentAccess::PaintingScope painting(host, *current);
        if (! painting.SkipsPaint())
            current->Paint(host);
        return;
    }
    // A page change made while not shown lands and a hidden page host lands its transition, so neither is resumed here. A transition
    // whose ticks nobody asks for any more (its request was cancelled, or the diagnostics freeze that held it was lifted) resumes
    // when it paints, instead of holding the incoming page part way and refusing input until some other animation runs.
#if DXUI_ENABLE_DIAGNOSTICS
    if (! PageTransitionAccess::ProgressFrozen(*this))
#endif
    {
        host.RequestAnimation(*this);
    }

    // W5.6: the outgoing page from its snapshot, the incoming page live, the connected element at its moving rectangle (its
    // performance scope, dxui.animation.page_transition.paint, reads the motion core's progress there).
    PaintTransition(host);
}

void PageHost::PaintOverlay(ControlHost& host) const
{
    Control* const current = _currentPage.get();
    if (! current)
    {
        return;
    }

    if (! HasActiveTransition())
    {
        if (! current->IsVisible()) // W5.12: as Paint
            return;
        const PaintExtentAccess::OverlayScope overlay(host, *current);
        current->PaintOverlay(host);
        return;
    }
    // W5.6: the overlay content of the pages painted live, at their offsets and opacities (a snapshot holds its page's).
    PaintTransitionOverlay(host);
}

bool PageHost::Tick(ControlHost& host, uint64_t nowTickMs)
{
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    const ControlHost* const hostAtEntry      = GetHost();
    bool keepTicking                          = false;
    // The host's frame schedule ticks each requesting page control itself; only a direct call walks the pages.
    const bool walkPages = host._tickWakeFrame == nullptr;
    if (walkPages && current && ! currentLifetime.expired() && current->IsVisible())
    {
        ++Detail::Work().frame.treeVisitsTick;
        keepTicking = RenderEffectsAccess::Tick(*current, host, nowTickMs) || keepTicking;
        if (ownerLifetime.expired() || GetHost() != hostAtEntry) // a page's tick is application code: host may be gone
        {
            return false;
        }
    }
    // W5.6: an outgoing page drawn from its snapshot is not walked (a control in it that requested frames is still ticked
    // through the host's schedule until the page is detached at landing).
    if (walkPages && outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing) &&
        outgoing->IsVisible() && ! PageTransitionAccess::OutgoingFromSnapshot(*this))
    {
        ++Detail::Work().frame.treeVisitsTick;
        keepTicking = RenderEffectsAccess::Tick(*outgoing, host, nowTickMs) || keepTicking;
        if (ownerLifetime.expired() || GetHost() != hostAtEntry) // a page's tick is application code: host may be gone
        {
            return false;
        }
    }

    if (ownerLifetime.expired())
    {
        return false;
    }
    // W5.6: the page a retarget kept is detached once its composite exists (outside paint, its callbacks run once).
    // Here and below: a page that leaves runs application code, which may have taken the PageHost out of `host` and destroyed it.
    if (RetiredPageReleasable() && (! ReleaseRetiredPage() || GetHost() != &host))
    {
        return false;
    }
    if (! HasActiveTransition())
    {
        return keepTicking;
    }
    if (PageTransitionAccess::EndsUnderTheme(*this, host))
    {
        if (! FinishTransition() || GetHost() != &host)
        {
            return false;
        }
        const bool again = keepTicking || HasActiveTransition(); // as at the landing below
        Invalidate(host);
        return again;
    }

    // W5.9: held at its start while a compositor layer is left under the pages; repainted the tick the last one goes.
    switch (PageTransitionAccess::HoldForLayers(*this, host, Detail::AnimationClockUs(nowTickMs)))
    {
        case PageTransitionAccess::LayerHold::Held: Invalidate(host); return true;
        // Runs no application code: only a native window has compositor layers, and its invalidation calls nothing back.
        case PageTransitionAccess::LayerHold::Released: Invalidate(host); break;
        case PageTransitionAccess::LayerHold::None: break;
    }

#if DXUI_ENABLE_DIAGNOSTICS
    // The diagnostics seam's frozen progress: the frame stays where the seam put it (DebugFreezeTransitionProgress).
    if (PageTransitionAccess::ProgressFrozen(*this))
        return keepTicking;
#endif

    // W5.6: the transition ends when its last motion lands (the pages' own curve, spring.spatial and curve.fade for the
    // connected element), or at once when its snapshots no longer match (size, DPI, device).
    if (! AdvanceTransitionMotion(host, nowTickMs))
    {
        if (! FinishTransition() || GetHost() != &host)
        {
            return false;
        }
        // Nothing is left for a tick once it landed: only the pages ticked above ask for one (by a direct call also the page that
        // left, whose answer costs one needless tick), or the transition of a page change that it has just made here. Read before the repaint is asked, which
        // may run application code.
        const bool again = keepTicking || HasActiveTransition();
        Invalidate(host);
        return again;
    }
    // Every transition tick moves the pages; the tick that lands them asks for its repaint above.
    Invalidate(host);
    return true;
}

size_t PageHost::GetLogicalChildCount() const noexcept
{
    return _currentPage ? 1u : 0u;
}

Control* PageHost::GetLogicalChild(size_t index) noexcept
{
    return index == 0u ? _currentPage.get() : nullptr;
}

const Control* PageHost::GetLogicalChild(size_t index) const noexcept
{
    return index == 0u ? _currentPage.get() : nullptr;
}

#if DXUI_ENABLE_DIAGNOSTICS
PageHostDebugState PageHost::DebugGetTransitionState(uint64_t nowTickMs) const noexcept
{
    const ThemePalette theme = GetHost() ? GetHost()->GetTheme() : MakeDefaultThemePalette(false);
    return ResolveDebugState(theme, nowTickMs);
}
#endif

Control* PageHost::HitTest(D2D1_POINT_2F point)
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (! Control::HitTest(point))
    {
        return nullptr;
    }

    // Point 8: in transition a pointer inside the PageHost reaches nothing: the PageHost itself is the hit result, and it
    // ignores the input (nothing beneath receives it either).
    if (HasActiveTransition())
    {
        return this;
    }

    Control* const page = _currentPage.get();
    if (page)
    {
        const std::weak_ptr<int> pageLifetime = GetControlLifetimeToken(*page);
        ++Detail::Work().frame.treeVisitsHitTest;
        Control* const hit = RenderEffectsAccess::HitTest(*page, point);
        if (ownerLifetime.expired())
            return nullptr;
        if (pageLifetime.expired() || _currentPage.get() != page || HasActiveTransition())
        {
            return this;
        }
        if (hit && IsControlInTree(page, hit) && IsControlEffectivelyInteractive(page, hit))
        {
            return hit;
        }
    }

    return this;
}

const Control* PageHost::HitTest(D2D1_POINT_2F point) const
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (! Control::HitTest(point))
    {
        return nullptr;
    }

    if (HasActiveTransition())
    {
        return this; // point 8: the PageHost itself, which ignores the input
    }

    const Control* const page = _currentPage.get();
    if (page)
    {
        const std::weak_ptr<int> pageLifetime = GetControlLifetimeToken(*page);
        ++Detail::Work().frame.treeVisitsHitTest;
        const Control* const hit = RenderEffectsAccess::HitTest(const_cast<Control&>(*page), point);
        if (ownerLifetime.expired())
            return nullptr;
        if (pageLifetime.expired() || _currentPage.get() != page || HasActiveTransition())
        {
            return this;
        }
        if (hit && IsControlInTree(page, hit) && IsControlEffectivelyInteractive(page, hit))
        {
            return hit;
        }
    }

    return this;
}

Control* PageHost::HitTestOverlay(D2D1_POINT_2F point)
{
    if (HasActiveTransition() || ! IsVisible() || ! IsEnabled() || ! _currentPage)
    {
        return nullptr;
    }

    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Control* const page                    = _currentPage.get();
    const std::weak_ptr<int> pageLifetime  = GetControlLifetimeToken(*page);
    Control* const hit                     = RenderEffectsAccess::HitTestOverlay(*page, point);
    if (ownerLifetime.expired() || pageLifetime.expired() || _currentPage.get() != page || ! hit || ! IsControlInTree(page, hit) ||
        ! IsControlEffectivelyInteractive(page, hit))
    {
        return nullptr;
    }
    return hit;
}

const Control* PageHost::HitTestOverlay(D2D1_POINT_2F point) const
{
    if (HasActiveTransition() || ! IsVisible() || ! IsEnabled() || ! _currentPage)
    {
        return nullptr;
    }

    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const Control* const page              = _currentPage.get();
    const std::weak_ptr<int> pageLifetime  = GetControlLifetimeToken(*page);
    const Control* const hit               = RenderEffectsAccess::HitTestOverlay(const_cast<Control&>(*page), point);
    if (ownerLifetime.expired() || pageLifetime.expired() || _currentPage.get() != page || ! hit || ! IsControlInTree(page, hit) ||
        ! IsControlEffectivelyInteractive(page, hit))
    {
        return nullptr;
    }
    return hit;
}

void PageHost::PropagateHost(ControlHost* host) noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const bool leaves                      = GetHost() != host;
    const Detail::HostChange walk(Detail::g_hostWalks, *this, ownerLifetime, GetHost(), host);
    Control::PropagateHost(host);
    // Whether this change goes on, here and after each page: application code that moved the PageHost had that move walk every page,
    // those in hand included.
    const auto standsOnHost = [this, host, &ownerLifetime]() noexcept { return ! ownerLifetime.expired() && GetHost() == host; };
    // The pages only a running call holds stay behind: this PageHost's own pages may join the next host, these do not. The page's
    // own host is not asked: a page this walk was called from has left the host itself while children of it are still there.
    for (Detail::PageInHand* held = leaves && (ownerLifetime.expired() || standsOnHost()) ? Detail::g_pagesInHand : nullptr; held; held = held->outer)
        [[unlikely]]
    {
        if (held->owner != this)
            continue;
        held->left = true;
        if (held->page && ! held->lifetime.expired())
            held->page->PropagateHost(nullptr);
    }
    // W5.6: a transition ends with the host it runs on (its snapshots and their context belong to that host's device).
    const auto endTransition = [this]() noexcept
    {
        if (HasActiveTransition() && ! FinishTransition())
            return false;
        // The destructor of a page that left may have started another, on the host the PageHost stands on by then.
        if (! HasActiveTransition())
            _transitionState.reset();
        return true;
    };
    // Before a page joins the next host: the pages that leave go off the host they are still on, and join no other. The PageHost may
    // have reached that host before them, in a change that is still running: the host they are on is then being destroyed.
    const auto standsElsewhere = [host](const Control* page) noexcept { return page && page->_host && page->_host != host; };
    if (host && standsOnHost() && (leaves || standsElsewhere(_outgoingPage.get()) || standsElsewhere(_retiredPage.get())) && ! endTransition())
        return;
    if (standsOnHost())
    {
        if (host && _childBoundsPending)
        {
            host->_pendingStages.page = true;
            LayoutScopeAccess::MarkPending(*this);
        }

        Control* const current                    = _currentPage.get();
        Control* const outgoing                   = _outgoingPage.get();
        const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
        const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
        if (current && ! currentLifetime.expired())
            current->PropagateHost(host);
        if (standsOnHost() && outgoing && outgoing != current && ! outgoingLifetime.expired() &&
            (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing))
            outgoing->PropagateHost(host);
    }
    // Detached mid-flight: the current page has left first. Where a page's detach has put the PageHost on a host again, that change has
    // ended the transition already.
    if (! host && standsOnHost())
        static_cast<void>(endTransition());
}
// A page or a child that is on the host already is passed over. What joins it runs application code, which may take the PageHost out
// of the host, or put it in another, while the walk of the page goes on for the children after it: a second pass follows the PageHost
// (to no host as well). There is no third: code that moves the PageHost at every attach and detach would never let the call return.
void PageHost::AttachPagesWhole() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    if (! GetHost())
        return; // its own detach took every page out whole
    for (int pass = 0; pass < 2; ++pass)
    {
        ControlHost* const host = GetHost();
        for (std::unique_ptr<Control> PageHost::* const kept : {&PageHost::_currentPage, &PageHost::_outgoingPage, &PageHost::_retiredPage})
        {
            if (Control* const page = (this->*kept).get())
                page->PropagateHost(host);
            if (ownerLifetime.expired())
                return;
            if (GetHost() != host)
                break;
        }
        if (GetHost() == host)
            return;
    }
}

void PageHost::OnBoundsChanged() noexcept
{
    // W5.6: a size change makes the snapshots wrong: the transition lands at once. A move does too (review J): the snapshots'
    // rectangles, the connected rectangles and the pictures' sub-pixel phase are in the coordinates the PageHost is drawn in
    // (its parent's), not relative to the PageHost, so they would be drawn at its old place.
    RequestTransitionLanding();
    SyncChildBounds();
}

void PageHost::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    RequestTransitionLanding(); // F7: snapshots (and a pending composite's retired page) laid out in the old direction
    Control::OnFlowDirectionChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    if (current && ! currentLifetime.expired() && (_currentPage.get() == current || _outgoingPage.get() == current))
    {
        current->OnFlowDirectionChanged();
        if (ownerLifetime.expired())
        {
            return;
        }
    }
    if (outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing))
    {
        outgoing->OnFlowDirectionChanged();
    }
}

void PageHost::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    Control::OnDensityChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    if (current && ! currentLifetime.expired() && (_currentPage.get() == current || _outgoingPage.get() == current) && ! current->HasExplicitDensity())
    {
        current->OnDensityChanged();
        if (ownerLifetime.expired())
        {
            return;
        }
    }
    if (outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing) &&
        ! outgoing->HasExplicitDensity())
    {
        outgoing->OnDensityChanged();
    }
}

void PageHost::OnHidden() noexcept
{
    // F6: a hidden PageHost is not ticked; its transition lands now and releases its snapshots, its context and its outgoing
    // page, so nothing of it is held while hidden. Shown again, it shows its page at rest.
    if (HasActiveTransition() && ! FinishTransition())
        return;
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    Control::OnHidden();
    if (ownerLifetime.expired())
    {
        return;
    }
    if (current && ! currentLifetime.expired() && (_currentPage.get() == current || _outgoingPage.get() == current))
    {
        current->OnHidden();
        if (ownerLifetime.expired())
        {
            return;
        }
    }
    if (outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing))
    {
        outgoing->OnHidden();
    }
}

void PageHost::OnHostDpiChanged(ControlHost& host) noexcept
{
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    RequestTransitionLanding(); // W5.6: snapshots made at the old DPI no longer match
    Control::OnHostDpiChanged(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    if (current && ! currentLifetime.expired() && (_currentPage.get() == current || _outgoingPage.get() == current))
    {
        current->OnHostDpiChanged(host);
        if (ownerLifetime.expired())
        {
            return;
        }
    }
    if (outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing))
    {
        outgoing->OnHostDpiChanged(host);
    }
}

void PageHost::SyncChildBounds() noexcept
{
    const std::weak_ptr<int> ownerLifetime    = GetLifetimeToken();
    const D2D1_RECT_F bounds                  = GetBounds();
    Control* const current                    = _currentPage.get();
    Control* const outgoing                   = _outgoingPage.get();
    const std::weak_ptr<int> currentLifetime  = current ? GetControlLifetimeToken(*current) : std::weak_ptr<int>{};
    const std::weak_ptr<int> outgoingLifetime = outgoing ? GetControlLifetimeToken(*outgoing) : std::weak_ptr<int>{};
    if (current && ! currentLifetime.expired())
    {
        current->SetBounds(bounds);
        if (ownerLifetime.expired())
        {
            return;
        }
    }
    if (outgoing && outgoing != current && ! outgoingLifetime.expired() && (_currentPage.get() == outgoing || _outgoingPage.get() == outgoing))
    {
        outgoing->SetBounds(bounds);
    }
}

namespace
{
#if defined(_DEBUG)
// W6.3: set on this thread while the Debug verification's whole layout runs (ControlHost::VerifyLayoutScopesForTest).
thread_local bool g_verifyingLayoutScopes = false;
#endif
[[nodiscard]] bool VerifyingLayoutScopes() noexcept
{
#if defined(_DEBUG)
    return g_verifyingLayoutScopes;
#else
    return false;
#endif
}
} // namespace

bool ControlHost::PreparePendingPageLayout() noexcept
{
    // Embedded Prepare owns the checked HRESULT contract. A native frame can
    // still publish healthy siblings while one control keeps unavailable ink.
    const bool isolateContentFailures = ! _embedded;
    const bool prepareAllContent      = _preparedContentResources != GetResourceGeneration() || _preparedContentTypography != GetTypographyRevision();
    // A theme change or a whole-tree cancellation marks every control pending instead; a format or brush eviction prepares
    // nothing, because no retained key borrows a format pointer (W2.8).
    const bool prepareAllVisual  = _preparedVisualResources != GetResourceGeneration() || _preparedVisualTypography != GetTypographyRevision();
    _contentPreparationContinues = false;
    _contentPreparationFailure   = S_OK;
    // W6.3: queued measure invalidations reach the ancestors they concern, or stop where a size held, before the pass.
    LayoutScopeAccess::Resolve(*this);
    // W10.2: a waiting control keeps the pass unprepared; the walk below finds whether one still waits.
    if (! _pendingStages.page && ! _pendingStages.intrinsic && ! _pendingStages.content && ! prepareAllContent && ! _pendingStages.visual &&
        ! prepareAllVisual && ! _contentPreparationWaiting)
        return true;
    _pendingStages.page      = false;
    _pendingStages.intrinsic = false;
    _pendingStages.content   = false;
    _pendingStages.visual    = false;
    ++g_hostPreparationDepth;
    const auto endPreparationDepth = wil::scope_exit([]() noexcept { --g_hostPreparationDepth; });
    if (prepareAllVisual)
        ++Detail::Work().frame.fullVisualPreparations;
    bool contentPending     = false;
    bool contentWaiting     = false;
    bool contentFailed      = false;
    bool visualPending      = false;
    bool intrinsicPending   = false;
    bool complete           = true;
    bool preparedIntrinsic  = false;
    Control* const root     = _root.get();
    const auto rootLifetime = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const auto rootCurrent  = [&]() noexcept { return root && ! rootLifetime.expired() && _root.get() == root; };
    // A resource or typography broadcast prepares every visible control: the walk enters every child.
    const bool wholeTree = prepareAllContent || prepareAllVisual || ! Detail::LayoutScopePruningEnabled();
    const auto prepare   = [&](auto&& self, Control& control, bool ancestorsVisible) noexcept -> void
    {
        ++Detail::Work().frame.treeVisitsPreparation;
        const auto lifetime = GetControlLifetimeToken(control);
        // W6.3: every call below that can run application code (an owner's layout, a content or visual preparation, a page's
        // bounds, the resolution of deferred assignments, a child's visit) may destroy this control, its children or the root,
        // or move them: after each one the lifetime is checked first, then the root and the host, and only then is anything
        // of the control read again. No child pointer is kept across such a call.
        const auto current = [&]() noexcept { return ! lifetime.expired() && rootCurrent() && control.GetHost() == this; };
        const bool visible = ancestorsVisible && control.IsVisible();
        if (visible && control._intrinsicLayoutEnabled && control._intrinsicLayoutPending)
        {
            ++Detail::Work().layout.intrinsicArrangements;
            preparedIntrinsic               = true;
            control._intrinsicLayoutPending = false;
            const HRESULT hr                = control.PrepareIntrinsicLayout({*this});
            if (lifetime.expired() || ! rootCurrent() || control.GetHost() != this)
            {
                complete = false;
                return;
            }
            // W6.3: nothing below an owner whose layout did not succeed is a cutoff point until one does (LayoutScopeAccess).
            LayoutScopeAccess::SetArrangementIncomplete(control, FAILED(hr));
            if (FAILED(hr))
            {
                // Layout fails before it commits geometry: the control keeps what it last arranged, this frame paints
                // that, and the control is laid out again once its content, constraints or bounds change. Content the
                // layout cannot take (an oversized paste, an unsupported child) never blanks the window.
                // Retry one transient allocation failure on a later preparation turn. A new explicit
                // layout request resets the allowance; repeated OOM must not keep the host busy.
                if (hr == E_OUTOFMEMORY && ! control._intrinsicLayoutPending && ! control._intrinsicAllocationRetryUsed)
                {
                    control._intrinsicAllocationRetryUsed = true;
                    control._intrinsicLayoutPending       = true;
                }
                ++_intrinsicLayoutFailureCount;
                if (! VerifyingLayoutScopes() && (_reportedLayoutFailureControl != &control || _reportedLayoutFailure != hr))
                {
                    _reportedLayoutFailureControl = &control;
                    _reportedLayoutFailure        = hr;
                    Debug::Warning(L"DxUi: intrinsic layout failed ({:08X}); the previous geometry is kept", static_cast<uint32_t>(hr));
                }
            }
        }
        // The paint kind (W4.10) tells a PageHost apart: no type test per visit (W6.3).
        if (auto* const page = PaintExtentAccess::Kind(control) == PaintKind::PageHost ? static_cast<PageHost*>(&control) : nullptr;
            page && page->_childBoundsPending)
        {
            page->_childBoundsPending = false;
            page->SyncChildBounds();
            if (! current())
                return;
        }
        // Resource/typography retirement rearms through CancelPreparedContent,
        // and first resource creation precedes this native preparation pass.
        // An unfinished intrinsic pass leaves prepareAllContent true; that
        // broadcast alone must not retry an unchanged failed control.
        if (visible && control._contentPreparationEnabled && control._contentPreparationState != Control::ContentPreparationState::Failed &&
            (prepareAllContent || control._contentPreparationState == Control::ContentPreparationState::Pending))
        {
            control._contentPreparationState = Control::ContentPreparationState::Ready;
            const HRESULT content            = control.PrepareContent(*this);
            if (lifetime.expired() || ! rootCurrent() || control.GetHost() != this)
            {
                complete = false;
                return;
            }
            // W10.2: a work item holds the preparation; a reentrant explicit request (Pending) is newer work and stays. The
            // private waiting code is honoured only while a scheduler is lent, whose item's completion wakes the control: from
            // any other PrepareContent (an override returning it without one) it means pending, so the view never stalls.
            const bool waiting = content == Detail::kContentPreparationWaiting && _workScheduler;
            if (content == S_FALSE || (content == Detail::kContentPreparationWaiting && ! waiting))
                control._contentPreparationState = Control::ContentPreparationState::Pending;
            else if (waiting && control._contentPreparationState == Control::ContentPreparationState::Ready)
                control._contentPreparationState = Control::ContentPreparationState::Waiting;
            if (FAILED(content))
            {
                if (SUCCEEDED(_contentPreparationFailure))
                    _contentPreparationFailure = content == E_ABORT ? E_FAIL : content;
                if (isolateContentFailures)
                {
                    // A reentrant explicit request is newer work. Otherwise,
                    // cache this failed episode until content/bounds/epochs
                    // change; an error never schedules its own retry.
                    if (control._contentPreparationState != Control::ContentPreparationState::Pending)
                        control._contentPreparationState = Control::ContentPreparationState::Failed;
                    if (! VerifyingLayoutScopes())
                        Debug::Warning(L"DxUi: native control content preparation failed ({:08X}); healthy siblings remain available",
                                       static_cast<uint32_t>(content));
                }
                else
                {
                    control._contentPreparationState = Control::ContentPreparationState::Pending;
                    complete                         = false;
                }
            }
            if (content == S_OK)
            {
                _contentGeometryChanged = true;
                // W4.10: prepared content is what the control paints next (an adopted rich document, a parsed snapshot): its
                // painted extent joins the region, which an embedded preparation takes after this pass.
                PaintExtentAccess::AddToRegion(*this, control, true);
            }
        }
        if (visible && control._visualPreparationEnabled && (prepareAllVisual || control._visualPreparationPending))
        {
            control._visualPreparationPending = false;
            control.PrepareVisualContent(*this);
            // Visual preparation is optional and cannot reject the current geometry or input pass.
            if (lifetime.expired() || ! rootCurrent() || control.GetHost() != this)
                return;
            // W4.10: so is what it prepares to paint.
            PaintExtentAccess::AddToRegion(*this, control, true);
        }
        if (! current())
            return;
        const size_t visitBudget = control.GetLogicalChildCount();
        // Reacquire each child after virtual callbacks. New additions wait for the next real preparation.
        size_t index = 0u;
        for (size_t visits = 0u; visits < visitBudget; ++visits)
        {
            // W6.3: an assignment a callback of this pass queued reaches the owners it concerns before the walk decides where
            // to go, so a branch not yet visited is laid out in this pass, as the eager invalidation's mark would have it. The
            // checks run application code: the lifetime is checked before the control is read again.
            if (! wholeTree && LayoutScopeAccess::HasQueued(*this))
            {
                LayoutScopeAccess::Resolve(*this);
                if (! current())
                    return;
            }
            const size_t count = control.GetLogicalChildCount();
            if (index >= count)
                return;
            Control* const child = control.GetLogicalChild(index);
            // W6.3: a child with no work marked in or below it is not entered (every child under a whole-tree broadcast).
            if (child && ! wholeTree && ! LayoutScopeAccess::IsPending(*child))
            {
                ++index;
                continue;
            }
            const auto childLifetime = child ? GetControlLifetimeToken(*child) : std::weak_ptr<int>{};
            if (child)
                self(self, *child, visible);
            if (! current())
                return;
            // The child pointer is only compared, and only while its lifetime holds.
            Control* const now = control.GetLogicalChild(index);
            if (! child || (! childLifetime.expired() && now == child))
                ++index;
        }
        const size_t remaining = control.GetLogicalChildCount();
        if (index < remaining)
        {
            _pendingStages.page = true;
            intrinsicPending    = true;
        }
        // Transition pages still paint even though only the current page belongs to logical navigation.
        auto* const pageHost = PaintExtentAccess::Kind(control) == PaintKind::PageHost ? static_cast<PageHost*>(&control) : nullptr;
        if (pageHost && pageHost->_outgoingPage && pageHost->_outgoingPage != pageHost->_currentPage &&
            (wholeTree || LayoutScopeAccess::IsPending(*pageHost->_outgoingPage)))
        {
            self(self, *pageHost->_outgoingPage, visible);
        }
        if (! current())
            return;
        // W6.3: the mark stays while the control or one below it still holds work (hidden, unfinished, or added during the
        // pass); a pass that ended early above keeps it as it was. A control whose content preparation failed keeps it too:
        // every pass visits it until it succeeds, as every pass did before the walk was pruned, so a gesture under it is still
        // cancelled while its content is not ready (pendingOnPath below).
        bool below = index < remaining || (pageHost && pageHost->_childBoundsPending) || (control._intrinsicLayoutEnabled && control._intrinsicLayoutPending) ||
                     (control._contentPreparationEnabled && control._contentPreparationState != Control::ContentPreparationState::Ready) ||
                     (control._visualPreparationEnabled && control._visualPreparationPending);
        for (size_t child = 0u, children = control.GetLogicalChildCount(); child < children && ! below; ++child)
            if (const Control* const logical = control.GetLogicalChild(child))
                below = LayoutScopeAccess::IsPending(*logical);
        if (! below && pageHost && pageHost->_outgoingPage)
            below = LayoutScopeAccess::IsPending(*pageHost->_outgoingPage);
        if (lifetime.expired() || ! rootCurrent())
            return;
        if (! below)
            LayoutScopeAccess::ClearPending(control);
        intrinsicPending = intrinsicPending || (visible && control._intrinsicLayoutEnabled && control._intrinsicLayoutPending);
        contentPending =
            contentPending || (visible && control._contentPreparationEnabled && control._contentPreparationState == Control::ContentPreparationState::Pending);
        contentWaiting =
            contentWaiting || (visible && control._contentPreparationEnabled && control._contentPreparationState == Control::ContentPreparationState::Waiting);
        contentFailed =
            contentFailed || (visible && control._contentPreparationEnabled && control._contentPreparationState == Control::ContentPreparationState::Failed);
        visualPending = visualPending || (visible && control._visualPreparationEnabled && control._visualPreparationPending);
    };
    if (root)
        prepare(prepare, *root, true);
    // W6.3: assignments still queued when the walk ends (made after its last resolution) are resolved now, before the walk's
    // record replaces the request: an owner they leave pending is found below, a hidden one asks for nothing. The checks run
    // application code; nothing is held across them.
    if (root && rootCurrent() && LayoutScopeAccess::HasQueued(*this))
        LayoutScopeAccess::Resolve(*this);
    if (! root || rootCurrent())
    {
        _pendingStages.intrinsic = intrinsicPending;
        // A later callback may dirty an owner already visited in this pass.
        // Keep that request; an extra no-work traversal is safer than losing it.
        _pendingStages.content     = _pendingStages.content || contentPending;
        _pendingStages.visual      = _pendingStages.visual || visualPending;
        _contentPreparationWaiting = contentWaiting;
    }
    // The Debug verification's whole layout (VerifyLayoutScopesForTest) is not input: the pass it checks already compared and
    // kept or cancelled the capture, as a pass without the verification does, and as every pass did before W6.3 (a pass that
    // arranged no intrinsic owner never compared the captured bounds).
    const bool verifying = VerifyingLayoutScopes();
    if (! verifying && complete && preparedIntrinsic && rootCurrent() && _capturedControl)
    {
        Control* const captured     = _capturedControl;
        const auto capturedLifetime = GetControlLifetimeToken(*captured);
        if (IsControlInTree(root, captured) && rootCurrent() && ! capturedLifetime.expired() && _capturedControl == captured)
        {
            const auto bounds = _capturedControl->GetBounds();
            if (bounds.left != _capturedBounds.left || bounds.top != _capturedBounds.top || bounds.right != _capturedBounds.right ||
                bounds.bottom != _capturedBounds.bottom)
            {
                // Pending intrinsic layout can move the press after the host's entry capture check. Preserve a
                // splitter whose own bounds stayed put, but never commit a press against newly arranged geometry.
                CancelCapturedControlInteraction();
                ClearPendingPointerDoubleClick();
            }
        }
    }
    // Reentrant replacement requests another preparation; never publish its deferred geometry as complete.
    // Content waiting for a borrowed scheduler's work item is pending content here (W10.2).
    Control* const pendingCapture     = ! verifying && (contentPending || contentFailed || contentWaiting) && rootCurrent() ? _capturedControl : nullptr;
    Control* const pendingGesture     = pendingCapture ? ControlCaptureAccess::GestureOwner(*this) : nullptr;
    const auto pendingCaptureLifetime = pendingCapture ? GetControlLifetimeToken(*pendingCapture) : std::weak_ptr<int>{};
    const auto pendingGestureLifetime = pendingGesture ? GetControlLifetimeToken(*pendingGesture) : std::weak_ptr<int>{};
    // Inspect the current gesture's ancestor path once, after all preparation
    // callbacks. Resolving capture for every prepared control made this pass
    // quadratic for a deeply nested ScrollPanel chain.
    const auto pendingOnPath = [&](auto&& self, Control& control, bool ancestorsVisible) noexcept -> std::optional<bool>
    {
        const auto lifetime = GetControlLifetimeToken(control);
        const bool visible  = ancestorsVisible && control.IsVisible();
        const bool pending  = visible && control._contentPreparationEnabled && control._contentPreparationState != Control::ContentPreparationState::Ready;
        if (&control == pendingGesture)
            return pending;
        const auto count = control.GetLogicalChildCount();
        for (size_t index = 0u; index < count && ! lifetime.expired() && rootCurrent(); ++index)
        {
            auto* const child = control.GetLogicalChild(index);
            if (lifetime.expired() || ! rootCurrent())
                return std::nullopt;
            if (child)
                if (const auto found = self(self, *child, visible); found.has_value())
                    return pending || found.value();
        }
        return std::nullopt;
    };
    if (pendingGesture && pendingOnPath(pendingOnPath, *root, true).value_or(false) && rootCurrent() && ! pendingCaptureLifetime.expired() &&
        _capturedControl == pendingCapture && ! pendingGestureLifetime.expired() && ControlCaptureAccess::GestureOwner(*this) == pendingGesture)
    {
        // Pending geometry cannot receive the matching Up. Cancel the logical
        // gesture rather than leave capture/drafts active across reflow.
        CancelCapturedControlInteraction();
        ClearPendingPointerDoubleClick();
    }
    // A measure invalidation raised during this pass is never lost, with layout scopes on or off. The walk's own record above
    // (intrinsicPending) sees only owners still pending when it leaves them; a callback of the pass (a content preparation, a
    // size or layout callback, a measurement, a capture check above) may invalidate an owner in a branch the walk had already
    // left, below a root that is no intrinsic owner (a plain Panel). The marked branches are searched for a visible intrinsic
    // owner still pending: if one is left, the pass ends not prepared and the host takes another turn, which lays it out. An
    // owner the walk reached after the invalidation was laid out by it, and one in a hidden branch needs no layout: neither adds
    // a turn. Nothing here runs application code.
    if (root && rootCurrent())
    {
        if (LayoutScopeAccess::IsPending(*root))
        {
            const auto leftPending = [](auto&& self, const Control& control) noexcept -> bool
            {
                if (! control.IsVisible())
                    return false;
                if (control._intrinsicLayoutEnabled && control._intrinsicLayoutPending)
                    return true;
                for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count; ++index)
                    if (const Control* const child = control.GetLogicalChild(index); child && LayoutScopeAccess::IsPending(*child) && self(self, *child))
                        return true;
                if (PaintExtentAccess::Kind(control) == PaintKind::PageHost)
                    if (const auto& page = static_cast<const PageHost&>(control);
                        page._outgoingPage && page._outgoingPage != page._currentPage && LayoutScopeAccess::IsPending(*page._outgoingPage))
                        return self(self, *page._outgoingPage);
                return false;
            };
            if (leftPending(leftPending, *root))
                _pendingStages.intrinsic = true;
        }
    }
    const bool layoutComplete    = complete && (! root || rootCurrent()) && ! _pendingStages.page && ! _pendingStages.intrinsic;
    _contentPreparationContinues = _pendingStages.intrinsic || (layoutComplete && _pendingStages.content);
    if (layoutComplete)
    {
        _preparedContentResources  = GetResourceGeneration();
        _preparedContentTypography = GetTypographyRevision();
        _preparedVisualResources   = GetResourceGeneration();
        _preparedVisualTypography  = GetTypographyRevision();
    }
    if (layoutComplete && preparedIntrinsic)
        _contentGeometryChanged = true; // Publish deferred geometry only after the frame completes.
    // W10.2: a waiting control's content is not ready either, but its work item's completion asks for the next turn.
    const bool prepared = layoutComplete && ! _pendingStages.content && ! _contentPreparationWaiting;
#if defined(_DEBUG)
    if (prepared && g_hostPreparationDepth == 1u && root && rootCurrent() && Detail::LayoutScopeVerificationEnabled())
        VerifyLayoutScopesForTest(*root);
#endif
    return prepared;
}

#if defined(_DEBUG)
// W6.3 verification (Detail::SetLayoutScopeVerificationForTest): the pass just prepared only the marked subtrees. Lay the
// whole tree out again from empty measure caches, with every owner's derived layout memo set aside (FormPanel's column width),
// and compare every control's bounds, every FlexPanel's content size and overflow, and every measure-cache slot the pruned
// pass left servable (a slot nobody re-verified must not answer: it is measured again against the fresh caches). Then the
// pruned pass's caches, memos, counters, probe observer and geometry flag are restored, and a control whose bounds differ is
// put back at the pruned pass's bounds, so the staleness stays visible to the test (a pixel oracle) instead of being repaired.
// Not neutral, by construction: the fresh pass runs every MeasureOverride and PrepareIntrinsicLayout again, so an application
// callback a measurement makes (a tokenizer, an allocation-failure injection) runs a second time in that preparation turn.
// A test that counts such calls turns the verification off for itself (Specs/UI/UI_ControlsAndLayout.md lists them).
// The whole layout is not input and not a layout the host reports: it compares no captured bounds and cancels no gesture,
// and its failures add nothing to the host's layout-failure count and emit no diagnostic of their own. An owner whose layout
// failed, in the checked pass or in the whole layout, excludes what it places (its descendants and its own derived layout)
// from the comparison, and so does a control whose servable slot cannot be measured again; the rest of the tree is compared.
// When the whole layout does not complete, or nothing is left to compare, the pass counts as not verified (a total of its
// own), never as one without mismatches. The pending flags it changes, of the host and of every control, are put back.
void ControlHost::VerifyLayoutScopesForTest(Control& root) noexcept
{
    try
    {
        // Holds a moved-out cache: moved, never copied. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
        struct Saved
        {
            Control* control = nullptr;
            std::weak_ptr<int> lifetime;
            D2D1_RECT_F bounds{};
            decltype(Control::_measureCache) cache;
            uint64_t* measureCount = nullptr;
            uint64_t measures      = 0u;
            LayoutScopeAccess::DebugDerivedLayout derived;
            uint8_t layoutFlags                      = 0u;
            bool intrinsicPending                    = false;
            bool allocationRetryUsed                 = false;
            Control::ContentPreparationState content = Control::ContentPreparationState::Ready;
            bool visualPending                       = false;
            size_t subtreeEnd                        = 0u; // one past the control's last descendant (collection order)
        };
#pragma warning(pop)
        std::vector<Saved> saved;
        const auto collect = [&](const auto& self, Control& control) -> void
        {
            uint64_t* const measureCount = LayoutScopeAccess::DebugMeasureCount(control);
            const size_t at              = saved.size();
            saved.push_back({&control,
                             GetControlLifetimeToken(control),
                             control.GetBounds(),
                             std::move(control._measureCache),
                             measureCount,
                             measureCount ? *measureCount : 0u,
                             {},
                             control._layoutFlags,
                             control._intrinsicLayoutPending,
                             control._intrinsicAllocationRetryUsed,
                             control._contentPreparationState,
                             control._visualPreparationPending});
            LayoutScopeAccess::DebugSetDerivedLayoutAside(control, saved.back().derived);
            if (control._intrinsicLayoutEnabled)
            {
                control._intrinsicLayoutPending = true;
                LayoutScopeAccess::MarkPending(control);
            }
            for (size_t index = 0u; index < control.GetLogicalChildCount(); ++index)
                if (Control* const child = control.GetLogicalChild(index))
                    self(self, *child);
            if (PaintExtentAccess::Kind(control) == PaintKind::PageHost)
                if (auto& page = static_cast<PageHost&>(control); page._outgoingPage && page._outgoingPage != page._currentPage)
                    self(self, *page._outgoingPage);
            saved[at].subtreeEnd = saved.size();
        };
        collect(collect, root);
        const Detail::WorkCounters work = Detail::Work();
        void* observerContext           = nullptr;
        const auto observer             = Detail::SetMeasureProbeObserverForTest(nullptr, nullptr, &observerContext);
        const bool geometryChanged      = _contentGeometryChanged;
        // The host's own state the whole layout may change: put back below, so the next pass sees what the checked pass left.
        const bool pendingPage          = _pendingStages.page;
        const bool pendingIntrinsic     = _pendingStages.intrinsic;
        const bool pendingContent       = _pendingStages.content;
        const bool pendingVisual        = _pendingStages.visual;
        const bool contentContinues     = _contentPreparationContinues;
        const bool contentWaiting       = _contentPreparationWaiting;
        const HRESULT contentFailure    = _contentPreparationFailure;
        const uint64_t contentResources = _preparedContentResources;
        const uint64_t contentType      = _preparedContentTypography;
        const uint64_t visualResources  = _preparedVisualResources;
        const uint64_t visualType       = _preparedVisualTypography;
        const uint64_t failures         = _intrinsicLayoutFailureCount;
        const Control* reportedControl  = _reportedLayoutFailureControl;
        const HRESULT reportedFailure   = _reportedLayoutFailure;
        _pendingStages.intrinsic        = true;
        g_verifyingLayoutScopes         = true;
        const bool completed            = PreparePendingPageLayout();
        g_verifyingLayoutScopes         = false;
        // A whole layout that did not complete is no reference for the pruned pass: not verified.
        bool verified = completed;
        // An owner whose layout failed, in the pruned pass (it keeps its previous geometry until a change reaches it, as the
        // contract says) or in the whole layout (which then kept the pruned pass's geometry), is no reference for what it
        // places: its descendants' bounds, slots and its own derived layout are not compared. Its own bounds are: its parent
        // placed it, and that parent's layout succeeded in both, from the failed owner's measured size like any child's (a
        // measurement that failed fails the parent's layout too, which then is the excluded owner). A control whose servable slot
        // cannot be measured again is excluded the same way. Everything else is compared; with nothing left to compare the pass
        // is not verified. 0: compared; 1: inside an excluded subtree; 2: an excluded owner.
        std::vector<uint8_t> exclusion(saved.size(), uint8_t{0u});
        uint64_t excludedOwners = 0u;
        const auto exclude      = [&](size_t index) noexcept
        {
            if (exclusion[index] != 0u)
                return;
            exclusion[index] = 2u;
            ++excludedOwners;
            for (size_t below = index + 1u; below < saved[index].subtreeEnd; ++below)
                exclusion[below] = 1u;
        };
        // Inside an excluded subtree, an intrinsic owner whose own layout succeeded in both passes and whose bounds the whole
        // layout left where the pruned pass had them (its failed ancestor placed nothing new) is a reference again for what it
        // places: the whole layout arranged it from the same bounds with fresh caches. Its own bounds stay excluded; what it places
        // is compared, down to the next failed owner. What a failed owner places itself (and a control below it that is no such
        // owner) has no reference: the randomized twin scenes, which compare with the eager pass, are the check there.
        const auto failedOwner = [&](size_t index) noexcept
        {
            return ! saved[index].lifetime.expired() && ((saved[index].layoutFlags & LayoutScopeAccess::kArrangementIncomplete) != 0u ||
                                                         LayoutScopeAccess::IsArrangementIncomplete(*saved[index].control));
        };
        const auto placesAgain = [&](size_t index) noexcept
        {
            if (saved[index].lifetime.expired() || ! saved[index].control->_intrinsicLayoutEnabled)
                return false;
            const D2D1_RECT_F now = saved[index].control->GetBounds();
            const D2D1_RECT_F was = saved[index].bounds;
            return now.left == was.left && now.top == was.top && now.right == was.right && now.bottom == was.bottom;
        };
        const auto assign = [&](const auto& self, size_t index, bool inside) -> void
        {
            const bool failed = failedOwner(index);
            if (failed && ! inside)
            {
                exclusion[index] = 2u;
                ++excludedOwners;
            }
            else
                exclusion[index] = inside ? uint8_t{1u} : uint8_t{0u};
            const bool below = failed || (inside && ! placesAgain(index));
            for (size_t child = index + 1u; child < saved[index].subtreeEnd; child = saved[child].subtreeEnd)
                self(self, child, below);
        };
        if (! saved.empty())
            assign(assign, 0u, false);
        uint64_t mismatches = 0u;
        // The servable slots first, quietly; then the differences are measured again (cache hits now) to report them.
        if (verified)
        {
            uint64_t stale = 0u;
            for (size_t index = 0u; index < saved.size(); ++index)
            {
                if (saved[index].lifetime.expired() || exclusion[index] == 1u)
                    continue;
                bool unmeasurable = false;
                stale += LayoutScopeAccess::DebugStaleSlots(*saved[index].control, saved[index].cache.get(), *this, false, unmeasurable);
                if (unmeasurable)
                    exclude(index);
            }
            if (stale != 0u)
                for (size_t index = 0u; index < saved.size(); ++index)
                    if (! saved[index].lifetime.expired() && exclusion[index] != 1u)
                    {
                        bool unmeasurable = false;
                        static_cast<void>(LayoutScopeAccess::DebugStaleSlots(*saved[index].control, saved[index].cache.get(), *this, true, unmeasurable));
                    }
            mismatches = stale;
        }
        verified = verified && std::ranges::count(exclusion, uint8_t{0u}) != 0;
        if (! verified)
            mismatches = 0u;
        std::vector<size_t> moved;
        for (size_t index = 0u; index < saved.size(); ++index)
        {
            Saved& entry = saved[index];
            if (entry.lifetime.expired())
                continue;
            const D2D1_RECT_F now = entry.control->GetBounds();
            if (now.left != entry.bounds.left || now.top != entry.bounds.top || now.right != entry.bounds.right || now.bottom != entry.bounds.bottom)
            {
                moved.push_back(index);
                if (verified && exclusion[index] != 1u)
                {
                    ++mismatches;
                    Debug::Warning(L"DxUi: layout scope verification: a control's bounds differ from a whole layout ({}, {}, {}, {} against {}, {}, {}, {})",
                                   entry.bounds.left,
                                   entry.bounds.top,
                                   entry.bounds.right,
                                   entry.bounds.bottom,
                                   now.left,
                                   now.top,
                                   now.right,
                                   now.bottom);
                }
            }
        }
        for (size_t index = 0u; index < saved.size(); ++index)
        {
            Saved& entry = saved[index];
            if (entry.lifetime.expired())
                continue;
            if (LayoutScopeAccess::DebugRestoreDerivedLayout(*entry.control, entry.derived) && verified && exclusion[index] == 0u)
            {
                ++mismatches;
                Debug::Warning(L"DxUi: layout scope verification: a FlexPanel's content size or overflow differs from a whole layout");
            }
            entry.control->_measureCache = std::move(entry.cache);
            if (entry.measureCount)
                *entry.measureCount = entry.measures;
        }
        // Parents first (collection order): the pruned pass's geometry, stale or not, is what the test goes on to see.
        for (const size_t index : moved)
            if (! saved[index].lifetime.expired())
                saved[index].control->SetBounds(saved[index].bounds);
        // Then every pending flag as the checked pass left it (including the requests those SetBounds calls made).
        constexpr uint8_t kRestoredFlags = LayoutScopeAccess::kSubtreePending | LayoutScopeAccess::kArrangementIncomplete;
        for (Saved& entry : saved)
        {
            if (entry.lifetime.expired())
                continue;
            Control& control                      = *entry.control;
            control._layoutFlags                  = static_cast<uint8_t>((control._layoutFlags & ~kRestoredFlags) | (entry.layoutFlags & kRestoredFlags));
            control._intrinsicLayoutPending       = entry.intrinsicPending;
            control._intrinsicAllocationRetryUsed = entry.allocationRetryUsed;
            control._contentPreparationState      = entry.content;
            control._visualPreparationPending     = entry.visualPending;
        }
        _pendingStages.page           = pendingPage;
        _pendingStages.intrinsic      = pendingIntrinsic;
        _pendingStages.content        = pendingContent;
        _pendingStages.visual         = pendingVisual;
        _contentPreparationContinues  = contentContinues;
        _contentPreparationWaiting    = contentWaiting;
        _contentPreparationFailure    = contentFailure;
        _preparedContentResources     = contentResources;
        _preparedContentTypography    = contentType;
        _preparedVisualResources      = visualResources;
        _preparedVisualTypography     = visualType;
        _intrinsicLayoutFailureCount  = failures;
        _reportedLayoutFailureControl = reportedControl;
        _reportedLayoutFailure        = reportedFailure;
        static_cast<void>(Detail::SetMeasureProbeObserverForTest(observer, observerContext, nullptr));
        _contentGeometryChanged = geometryChanged;
        Detail::Work()          = work;
        Detail::Work().layout.scopeVerifyMismatches += mismatches;
        // A negative control's intended mismatches stay out of the program's totals.
        if (! Detail::LayoutCutoffUncheckedForTest())
            Detail::NoteLayoutScopeVerification(verified, mismatches, excludedOwners);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
#endif

void ControlHost::CancelPreparedVisualContent(Control* subtree) noexcept
{
    _pendingStages.visual    = true;
    Control* const root      = _root.get();
    const auto rootLifetime  = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const auto rootCurrent   = [&]() noexcept { return root && ! rootLifetime.expired() && _root.get() == root; };
    Control* const start     = subtree ? subtree : root;
    const auto startLifetime = start ? GetControlLifetimeToken(*start) : std::weak_ptr<int>{};
    if (subtree && (! rootCurrent() || subtree->GetHost() != this || ! IsControlInTree(root, subtree)))
        return;
    const auto cancel = [&](auto&& self, Control& control) noexcept -> void
    {
        const auto lifetime = GetControlLifetimeToken(control);
        if (control._visualPreparationEnabled)
        {
            control.CancelVisualContentPreparation();
            if (lifetime.expired() || ! rootCurrent() || control.GetHost() != this)
                return;
            control._visualPreparationPending = true;
            LayoutScopeAccess::MarkPending(control);
        }
        const size_t budget = control.GetLogicalChildCount();
        if (lifetime.expired() || ! rootCurrent())
            return;
        size_t index = 0u;
        for (size_t visits = 0u; visits < budget; ++visits)
        {
            const size_t count = control.GetLogicalChildCount();
            if (lifetime.expired() || ! rootCurrent() || index >= count)
                return;
            Control* const child = control.GetLogicalChild(index);
            if (lifetime.expired() || ! rootCurrent())
                return;
            const auto childLifetime = child ? GetControlLifetimeToken(*child) : std::weak_ptr<int>{};
            if (child)
                self(self, *child);
            if (lifetime.expired() || ! rootCurrent())
                return;
            Control* const current = control.GetLogicalChild(index);
            if (lifetime.expired() || ! rootCurrent())
                return;
            if (! child || (! childLifetime.expired() && current == child))
                ++index;
        }
        if (auto* const page = dynamic_cast<PageHost*>(&control); page && page->_outgoingPage && page->_outgoingPage != page->_currentPage)
            self(self, *page->_outgoingPage);
    };
    if (start && ! startLifetime.expired() && rootCurrent())
        cancel(cancel, *start);
}
void ControlHost::CancelPreparedContent() noexcept
{
    _contentGeometryChanged      = false;
    _pendingStages.content       = true;
    _contentPreparationContinues = false;
    Control* const root          = _root.get();
    const auto rootLifetime      = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const auto current           = [&]() noexcept { return root && ! rootLifetime.expired() && _root.get() == root; };
    const auto cancel            = [&](auto&& self, Control& control) noexcept -> void
    {
        const auto lifetime = GetControlLifetimeToken(control);
        if (control._contentPreparationEnabled)
        {
            control.CancelContentPreparation();
            if (lifetime.expired() || ! current() || control.GetHost() != this)
                return;
            control._contentPreparationState = Control::ContentPreparationState::Pending;
            LayoutScopeAccess::MarkPending(control);
        }
        const auto budget = control.GetLogicalChildCount();
        if (lifetime.expired() || ! current())
            return;
        size_t index = 0u;
        for (size_t visits = 0u; visits < budget; ++visits)
        {
            const auto count = control.GetLogicalChildCount();
            if (lifetime.expired() || ! current() || index >= count)
                return;
            auto* child = control.GetLogicalChild(index);
            if (lifetime.expired() || ! current())
                return;
            const auto childLifetime = child ? GetControlLifetimeToken(*child) : std::weak_ptr<int>{};
            if (child)
                self(self, *child);
            if (lifetime.expired() || ! current())
                return;
            auto* after = control.GetLogicalChild(index);
            if (lifetime.expired() || ! current())
                return;
            if (! child || (! childLifetime.expired() && child == after))
                ++index;
        }
        if (auto* page = dynamic_cast<PageHost*>(&control); page && page->_outgoingPage && page->_outgoingPage != page->_currentPage)
            self(self, *page->_outgoingPage);
    };
    if (root)
        cancel(cancel, *root);
}
void ControlHost::SetWorkScheduler(std::shared_ptr<IWorkScheduler> scheduler) noexcept
{
    // The scheduler is read by the owner thread's preparation; a call from another thread would race it.
    if (_attachmentOwnerThreadId != 0u && _attachmentOwnerThreadId != GetCurrentThreadId())
    {
        Debug::Error(L"DxUi::ControlHost: refusing foreign-thread SetWorkScheduler owner={} current={}.", _attachmentOwnerThreadId, GetCurrentThreadId());
        return;
    }
    if (scheduler == _workScheduler)
        return;
    // The previous scheduler is released last: its destructor is application code, which may complete items inline.
    const std::shared_ptr<IWorkScheduler> previous = std::exchange(_workScheduler, std::move(scheduler));
    // Every waiting control prepares again: it finds that its outstanding item belongs to another scheduler and takes the work
    // back (Core_PerformanceAndResources.md, "Borrowed scheduler"). The walk reads only the tree; it calls no preparation.
    Control* const root     = _root.get();
    const auto rootLifetime = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const auto current      = [&]() noexcept { return root && ! rootLifetime.expired() && _root.get() == root; };
    bool woke               = false;
    const auto wake         = [&](auto&& self, Control& control) noexcept -> void
    {
        const auto lifetime = GetControlLifetimeToken(control);
        if (control._contentPreparationEnabled && control._contentPreparationState == Control::ContentPreparationState::Waiting)
        {
            control._contentPreparationState = Control::ContentPreparationState::Pending;
            LayoutScopeAccess::MarkPending(control);
            woke = true;
        }
        // The Source view of a rich text editor parses in its visual preparation, which has no waiting state of its own: it
        // prepares again too.
        if (control._visualPreparationEnabled)
            if (const auto* const editor = dynamic_cast<const RichTextEditor*>(&control); editor && editor->GetViewMode() == RichText::ViewMode::Source)
            {
                control.RequestVisualContentPreparation(false);
                woke = true;
            }
        for (size_t index = 0u, count = control.GetLogicalChildCount(); index < count && ! lifetime.expired() && current(); ++index)
            if (Control* const child = control.GetLogicalChild(index))
                self(self, *child);
        if (! lifetime.expired() && current() && PaintExtentAccess::Kind(control) == PaintKind::PageHost)
            if (auto& page = static_cast<PageHost&>(control); page._outgoingPage && page._outgoingPage != page._currentPage)
                self(self, *page._outgoingPage);
    };
    if (root)
        wake(wake, *root);
    if (woke)
    {
        _pendingStages.content = true;
        Invalidate();
    }
}
const std::shared_ptr<IWorkScheduler>& ControlHost::GetWorkScheduler() const noexcept
{
    return _workScheduler;
}
void ControlHost::PublishPreparedContent() noexcept
{
    if (! _contentGeometryChanged || HasPendingContentPreparation())
        return;
    _contentGeometryChanged = false;
    // Pixels have completed before text services/UIA learn the new extents.
    // Both callbacks may replace controls; no borrowed control is used afterward.
    if (auto* focused = GetFocusControl())
        SyncTextInput(focused);
    RefreshAccessibilitySnapshot();
    NotifyTextInputLayoutChanged(_nativeTextInputControl);
}

// A page's destructor is application code, as its detach is: after one has run, `this` is read only once the lifetime token said
// that the PageHost still exists. So both pages are destroyed before the answer is read, which says exactly that to the callers.
bool PageHost::FinishTransition() noexcept
{
    const bool wasActive = HasActiveTransition();
    if (wasActive)
    {
        NoteHitTestChange(*this, HitRevisionSite::PageTransitionEnd); // the current page is hit again
    }
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    DeactivateTransition();
    auto outgoing = std::move(_outgoingPage);
    auto retired  = std::move(_retiredPage); // W5.6: a retarget's page kept for its composite
    // Both pages outlive a PageHost their leaving destroys (application code): neither reads its ancestors through it.
    if (outgoing)
        outgoing->_parent = nullptr;
    if (retired)
        retired->_parent = nullptr;
    // The request below, the detach of the first, or of a child of either, may take the PageHost out and destroy the host: the
    // PageHost's own detach has taken both pages out of it by then, with every child still there.
    Detail::PageInHand outgoingInHand(*this, outgoing.get());
    Detail::PageInHand retiredInHand(*this, retired.get());
    if (ControlHost* const host = GetHost(); host && wasActive)
    {
        // W5.6: the transition drew inside the PageHost's bounds alone; the page at rest reaches as far as it does: every cached
        // extent of the host is stale, and the page's extent repaints.
        ++host->_paintTopologyRevision;
        RequestInvalidate();
    }
    if (! ownerLifetime.expired())
        ReleaseTransitionSnapshots(); // W5.6: the snapshots end with their transition
    if (outgoing)
    {
        outgoing->PropagateHost(nullptr);
    }
    if (retired && retired->_host)
    {
        retired->PropagateHost(nullptr);
    }
    // Both have left the host whole. Their destructors are application code too: no record names a page being destroyed.
    retiredInHand.page  = nullptr;
    outgoingInHand.page = nullptr;
    retired.reset();
    outgoing.reset();
    return ! ownerLifetime.expired();
}

void CardPanel::SetCornerRadius(float cornerRadiusDip) noexcept
{
    if (! std::isfinite(cornerRadiusDip))
    {
        return;
    }
    Assign(_cornerRadiusDip, (std::max)(0.0f, cornerRadiusDip), Affects::Paint);
}

float CardPanel::GetCornerRadius() const noexcept
{
    return _cornerRadiusDip;
}

void CardPanel::Paint(ControlHost& host) const
{
    const CardPanelVisualStyle style = ResolveCardPanelVisualStyle(host.GetTheme());
    DrawRoundedRect(host, GetBounds(), style.fill, style.border, _cornerRadiusDip);
    Panel::Paint(host);
}

Separator::Separator() noexcept
{
    SetFocusable(false);
    SetAccessibilityRole(AccessibilityRole::Separator);
}

void Separator::SetOrientation(SeparatorOrientation orientation) noexcept
{
    Assign(_orientation,
           orientation == SeparatorOrientation::Horizontal ? SeparatorOrientation::Horizontal : SeparatorOrientation::Vertical,
           Affects::Layout | Affects::Paint);
}

SeparatorOrientation Separator::GetOrientation() const noexcept
{
    return _orientation;
}

void Separator::Paint(ControlHost& host) const
{
    const auto bounds = GetBounds();
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
        return;
    const float inset = host.GetTheme().density == Density::Compact ? 4.0f : 6.0f;
    const auto color  = host.GetTheme().highContrast ? host.GetTheme().border
                                                     : (_toolbarStyle ? ResolveToolbarVisualStyle(host.GetTheme()).separatorLine : host.GetTheme().gridLine);
    if (_orientation == SeparatorOrientation::Vertical)
    {
        const float centerX = HairlineCenterDip(host, (bounds.left + bounds.right) * 0.5f);
        DrawLineWithColor(host, D2D1::Point2F(centerX, bounds.top + inset), D2D1::Point2F(centerX, bounds.bottom - inset), color, HairlineWidthDip(host));
    }
    else
    {
        const float centerY = HairlineCenterDip(host, (bounds.top + bounds.bottom) * 0.5f);
        DrawLineWithColor(host, D2D1::Point2F(bounds.left + inset, centerY), D2D1::Point2F(bounds.right - inset, centerY), color, HairlineWidthDip(host));
    }
}

Control* Separator::HitTest(D2D1_POINT_2F /*point*/)
{
    return nullptr;
}

const Control* Separator::HitTest(D2D1_POINT_2F /*point*/) const
{
    return nullptr;
}

// A plain label (no typography override, no mnemonic, exactly class Label) paints with DrawCenteredText and has nothing to
// prepare, so it is not prepared: SetTypographyOverride and Control::SetMnemonic enable preparation when they make it
// non-plain and disable it when it is plain again; a subclass keeps it from attachment (RefreshLabelVisualPreparation).
Label::Label(std::wstring text) : _text(std::move(text))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Label);
}
void Label::InvalidateTypographyPreparation() noexcept
{
    ++_typographyInputRevision;
    RequestVisualContentPreparation(false);
}
void Label::CancelVisualContentPreparation() noexcept
{
    _typographyLayoutHost = nullptr;
    _typographyLayout.reset();
}
void Label::OnBoundsChanged() noexcept
{
    // A move keeps the prepared layout, which is drawn at the bounds' origin (UI_ThemeAndTypography.md: position-only movement
    // does not rebuild); only a size other than the prepared one prepares again (W6.3).
    const auto bounds = GetBounds();
    if (! _typographyLayout || _typographyLayoutSize.width != (std::max)(1.0f, bounds.right - bounds.left) ||
        _typographyLayoutSize.height != (std::max)(1.0f, bounds.bottom - bounds.top))
        InvalidateTypographyPreparation();
    Control::OnBoundsChanged();
}
void Label::OnFlowDirectionChanged() noexcept
{
    InvalidateTypographyPreparation();
    Control::OnFlowDirectionChanged();
}
void Label::OnDensityChanged() noexcept
{
    InvalidateTypographyPreparation();
    Control::OnDensityChanged();
}
void Label::OnHostDpiChanged(ControlHost& host) noexcept
{
    InvalidateTypographyPreparation();
    Control::OnHostDpiChanged(host);
}

void Label::SetText(std::wstring text)
{
    // The text names the label, and through a mnemonic target that control too.
    Assign(_text,
           std::move(text),
           Affects::Layout | Affects::Paint | Affects::SemanticName,
           [this]() noexcept
    {
        // Test seam: the oracle's negative control leaves the retained layout current, as a forgotten invalidation would.
        if (! IsStaleLabelLayoutInjectedForTest())
            InvalidateTypographyPreparation();
    });
}

std::wstring_view Label::GetText() const noexcept
{
    return _text;
}

Control* Label::GetMnemonicTarget() const noexcept
{
    return _mnemonicTarget;
}

void Label::SetFontRole(FontRole fontRole) noexcept
{
    Assign(_fontRole, fontRole, Affects::Layout | Affects::Paint, [this]() noexcept { InvalidateTypographyPreparation(); });
}

void Label::SetAlignment(DWRITE_TEXT_ALIGNMENT alignment) noexcept
{
    Assign(_alignment, alignment, Affects::Paint, [this]() noexcept { InvalidateTypographyPreparation(); });
}

void Label::SetMultiline(bool multiline) noexcept
{
    Assign(_multiline, multiline, Affects::Layout | Affects::Paint, [this]() noexcept { InvalidateTypographyPreparation(); });
}

void Label::SetTextColor(std::optional<D2D1_COLOR_F> color) noexcept
{
    Assign(_textColor, color, Affects::Paint);
}

HRESULT Label::SetTypographyOverride(std::optional<LabelTypography> typography) noexcept
{
    if (typography && (! std::isfinite(typography->fontSizeDip) || typography->fontSizeDip < 6.0f || typography->fontSizeDip > 96.0f ||
                       typography->fontWeight < 100 || typography->fontWeight > 900 || ! std::isfinite(typography->characterSpacingDip) ||
                       typography->characterSpacingDip < -4.0f || typography->characterSpacingDip > 16.0f))
        return E_INVALIDARG;
    if (typography)
    {
        typography->fontSizeDip         = static_cast<float>(std::lround(typography->fontSizeDip * 64.0f)) / 64.0f;
        typography->characterSpacingDip = static_cast<float>(std::lround(typography->characterSpacingDip * 64.0f)) / 64.0f;
    }
    return Assign(_typographyOverride,
                  typography,
                  Affects::Layout | Affects::Paint,
                  [this]() noexcept
    {
        InvalidateTypographyPreparation();
        RefreshLabelVisualPreparation(); // an override enables preparation, clearing it on a plain label disables it again
    })
               ? S_OK
               : S_FALSE;
}

std::optional<LabelTypography> Label::GetTypographyOverride() const noexcept
{
    return _typographyOverride;
}

void Label::SetMnemonicTarget(Control* target) noexcept
{
    // The label's text names its target (UI Automation): nothing of the label itself is painted differently.
    // The old target loses the name and the new one gains it: a whole-window publication, since a mark names only this label.
    Assign(_mnemonicTarget,
           target,
           Affects::SemanticName,
           [this]() noexcept
    {
        if (ControlHost* const host = GetHost())
            NoteAccessibilityWholeChange(*host);
    });
}

void Label::PrepareVisualContent(ControlHost& host) noexcept
{
    const auto lifetime     = GetLifetimeToken();
    Control* const root     = host.GetRoot();
    const auto rootLifetime = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const auto interaction  = host.GetInteractionRevision();
    const auto current      = [&]() noexcept
    {
        return ! lifetime.expired() && ! rootLifetime.expired() && GetHost() == &host && host.GetRoot() == root && host.GetInteractionRevision() == interaction;
    };
    // The host's preparation pass reached this label from its root; GetHost() == &host (in current()) refuses a label
    // that is not attached to this host. The depth-first membership walk this used to run cost O(tree) per label.
    if (! root || ! current())
        return;
    if (! _typographyOverride && ! GetMnemonic())
    {
        ++Detail::Work().frame.plainLabelPreparations;
        CancelVisualContentPreparation();
        return;
    }
    try
    {
        const Failure::Scope failureScope;
        const auto bounds = GetBounds();
        const float width = (std::max)(1.0f, bounds.right - bounds.left), height = (std::max)(1.0f, bounds.bottom - bounds.top);
        const auto revision  = _typographyInputRevision;
        const auto resources = host.GetResourceGeneration(), typographyRevision = host.GetTypographyRevision();
        const auto mnemonic = GetMnemonic();
        if (_typographyLayout && _typographyLayoutHost == &host && _typographyPreparedInputRevision == revision && _typographyLayoutGeneration == resources &&
            _typographyLayoutRevision == typographyRevision && _typographyLayoutMnemonic == mnemonic && _typographyLayoutSize.width == width &&
            _typographyLayoutSize.height == height)
            return;
        std::wstring text(_text);
        const auto typography = _typographyOverride;
        auto* format =
            typography ? host.GetTextFormat(_fontRole,
                                            typography->fontSizeDip,
                                            typography->fontWeight,
                                            _alignment,
                                            DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                            _multiline,
                                            ResolveReadingDirection(GetFlowDirection()))
                       : host.GetTextFormat(_fontRole, _alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, _multiline, ResolveReadingDirection(GetFlowDirection()));
        if (! current() || ! format || host.GetResourceGeneration() != resources || host.GetTypographyRevision() != typographyRevision ||
            ! host.GetWriteFactory())
            return;
        wil::com_ptr<IDWriteTextLayout> layout;
#if DXUI_ENABLE_DIAGNOSTICS
        ++testMnemonicLayoutCreations;
#endif
        if (FAILED(CountedCreateTextLayout(host.GetWriteFactory(), text.data(), static_cast<UINT32>(text.size()), format, width, height, layout.put())) ||
            ! layout)
            return;
        const DWRITE_TEXT_RANGE range{0u, static_cast<UINT32>(text.size())};
        const float spacing = typography ? typography->characterSpacingDip * .5f : 0.f;
        if (spacing != 0.f)
        {
            wil::com_ptr<IDWriteTextLayout1> layout1;
            if (FAILED(layout->QueryInterface(IID_PPV_ARGS(layout1.put()))) || FAILED(layout1->SetCharacterSpacing(spacing, spacing, 0.f, range)))
                return;
        }
        if (const auto index = FindMnemonicTextIndex(text, mnemonic); index)
            static_cast<void>(layout->SetUnderline(TRUE, DWRITE_TEXT_RANGE{static_cast<UINT32>(*index), 1u}));
        if (! current() || _typographyInputRevision != revision || GetMnemonic() != mnemonic || _text != text || host.GetResourceGeneration() != resources ||
            host.GetTypographyRevision() != typographyRevision)
            return;
        const auto now = GetBounds();
        if ((std::max)(1.0f, now.right - now.left) != width || (std::max)(1.0f, now.bottom - now.top) != height)
            return;
        auto retired                     = std::move(_typographyLayout);
        _typographyLayout                = std::move(layout);
        _typographyLayoutSize            = D2D1::SizeF(width, height);
        _typographyLayoutGeneration      = resources;
        _typographyLayoutRevision        = typographyRevision;
        _typographyLayoutHost            = &host;
        _typographyPreparedInputRevision = revision;
        _typographyLayoutMnemonic        = mnemonic;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void Label::Paint(ControlHost& host) const
{
    const LabelVisualStyle style = ResolveLabelVisualStyle(host.GetTheme(), _textColor);
    if (_typographyOverride || GetMnemonic())
    {
        const auto bounds = GetBounds();
        const float width = (std::max)(1.0f, bounds.right - bounds.left), height = (std::max)(1.0f, bounds.bottom - bounds.top);
        if (_typographyLayout && _typographyLayoutHost == &host && _typographyPreparedInputRevision == _typographyInputRevision &&
            _typographyLayoutGeneration == host.GetResourceGeneration() && _typographyLayoutRevision == host.GetTypographyRevision() &&
            _typographyLayoutMnemonic == GetMnemonic() && _typographyLayoutSize.width == width && _typographyLayoutSize.height == height)
        {
            if (auto* dc = host.GetDeviceContext())
                if (auto* brush = host.GetSolidBrush(style.text))
                {
                    PaintExtentAccess::NoteTextInk(host, _typographyLayout.get(), D2D1::Point2F(bounds.left, bounds.top));
                    dc->DrawTextLayout(D2D1::Point2F(bounds.left, bounds.top), _typographyLayout.get(), brush, kTextDrawOptions);
                }
            return;
        }
        // An unavailable optional prepared layout uses ordinary text without
        // creating a replacement layout in the paint path.
        DrawCenteredText(host, _text, bounds, _fontRole, style.text, _alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, _multiline, GetFlowDirection());
        return;
    }
    DrawCenteredText(host, _text, GetBounds(), _fontRole, style.text, _alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, _multiline, GetFlowDirection());
}
Control* Label::HitTest(D2D1_POINT_2F /*point*/)
{
    // Labels are text/mnemonic surfaces; pointer-interactive label-like UI should use a button/link control.
    return nullptr;
}

const Control* Label::HitTest(D2D1_POINT_2F /*point*/) const
{
    return nullptr;
}

bool Label::OnMnemonic(ControlHost& host)
{
    if (_mnemonicTarget && IsControlInTree(host.GetRoot(), _mnemonicTarget))
    {
        return _mnemonicTarget->OnMnemonic(host);
    }

    return Control::OnMnemonic(host);
}

Button::Button(std::wstring text) : _text(std::move(text))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Button);
    SetFocusable(true);
}

void Button::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

namespace
{
// The design-system token of each Button::MotionField (W5.4 motion table): washes on spring.micro, the chevron, knob, mark,
// dot, dash and mark on spring.control. Under MotionMode::Reduce Checked runs on spring.micro (Button::MoveMotion).
constexpr std::array kButtonMotionTokens{Detail::MotionToken::SpringMicro,
                                         Detail::MotionToken::SpringMicro,
                                         Detail::MotionToken::SpringMicro,
                                         Detail::MotionToken::SpringControl,
                                         Detail::MotionToken::SpringControl,
                                         Detail::MotionToken::SpringControl,
                                         Detail::MotionToken::SpringControl};
} // namespace

float Button::MotionRestProgress(MotionField field) const noexcept
{
    return (_motionRest >> static_cast<size_t>(field)) & 1u ? 1.0f : 0.0f;
}

float Button::MotionProgress(const ControlHost& host, MotionField field) const noexcept
{
    const float rest = MotionRestProgress(field);
    if (! _motion)
        return rest;
    // The washes are colors (with the small size each carries); the other fields travel.
    const float shown = _motion->fields[static_cast<size_t>(field)].Value(host);
    return field == MotionField::Hover || field == MotionField::Focus || field == MotionField::Press
               ? Detail::PaintedColorProgress(host.GetTheme(), shown, rest)
               : shown;
}

bool Button::CheckedFades() const noexcept
{
    if (! _motion)
        return false;
    const Detail::AnimatedFloat& checked = _motion->fields[static_cast<size_t>(MotionField::Checked)];
    return ! checked.IsAtRest() && checked.Motion().Token() == Detail::MotionToken::SpringMicro;
}

float Button::CheckedPlaceProgress(const ControlHost& host) const noexcept
{
    return CheckedFades() ? MotionRestProgress(MotionField::Checked) : MotionProgress(host, MotionField::Checked);
}

void Button::MoveMotion(MotionField field, bool on, Affects affects) noexcept
{
    static_assert(kButtonMotionTokens.size() == static_cast<size_t>(MotionField::Count));
    const auto index        = static_cast<size_t>(field);
    const auto bit          = static_cast<uint8_t>(1u << index);
    const bool wasOn        = (_motionRest & bit) != 0u;
    ControlHost* const host = GetHost();
    // A checked change moves a place or a size (the knob, the dot) and mixes colors. Under MotionMode::Reduce it is the fade of
    // those colors, on the washes' token, as a page change takes curve.fade there; the token then tells the paint that the place
    // is at its end (CheckedPlaceProgress), whatever the theme becomes meanwhile. A change made while such a fade is in flight is
    // one more fade also under full motion, so no knob starts from part way.
    const MotionMode mode           = host ? Detail::HostMotionPolicy(*host).Mode() : MotionMode::Remove;
    const bool fadesChecked         = field == MotionField::Checked && (mode == MotionMode::Reduce || (mode == MotionMode::Full && CheckedFades()));
    const Detail::MotionToken token = fadesChecked ? Detail::MotionToken::SpringMicro : kButtonMotionTokens[index];
    // Lands at once: no host, a control not yet painted on it (a state set up before the first frame), a hidden or disabled
    // control (nothing ticks unseen), or the host's motion policy (reduced motion): the shared rule,
    // Detail::StateChangeLandsAtOnce, and for a fade of colors Detail::ColorChangeLandsAtOnce.
    const MotionClass moved = Detail::ClassOf(token);
    const bool land         = moved == MotionClass::Fade ? Detail::ColorChangeLandsAtOnce(host, *this) : Detail::StateChangeLandsAtOnce(host, *this, moved);
    _motionRest             = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
    const float target      = on ? 1.0f : 0.0f;
    if (! _motion)
    {
        // No block: every field shows its target already. A change that lands needs none; the first motion allocates it, each
        // other field at rest on its target and this one where it was.
        if (wasOn == on)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, token);
            RouteAffects(affects);
            return;
        }
        static_cast<void>(Detail::EnsureMotionBlock(_motion));
        for (size_t other = 0u; other < _motion->fields.size(); ++other)
            _motion->fields[other] =
                Detail::AnimatedFloat(other == index ? (wasOn ? 1.0f : 0.0f) : (((_motionRest >> other) & 1u) ? 1.0f : 0.0f), kButtonMotionTokens[other]);
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fields[index], target, token, land, affects));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void Button::SnapMotion(MotionField field, bool on) noexcept
{
    const auto index = static_cast<size_t>(field);
    const auto bit   = static_cast<uint8_t>(1u << index);
    _motionRest      = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
    if (_motion)
        _motion->fields[index].Snap(on ? 1.0f : 0.0f);
}

void Button::SyncPressMotion() noexcept
{
    // The pressed look (W5.4: a field's target is what it draws): a press, or a Selector's or DropDown's open list.
    MoveMotion(MotionField::Press, IsPressed(), Affects::None);
}

void Button::RetirePreparedIconTextLayout() noexcept
{
    wil::com_ptr<IDWriteTextLayout> retiredLayout = std::move(_preparedIconTextLayout);
    wil::com_ptr<IDWriteTextFormat> retiredFormat = std::move(_preparedIconTextFormat);
    _preparedIconTextHost                         = nullptr;
    _preparedIconTextRevision                     = 0u;
    _preparedIconTextResources                    = 0u;
    _preparedIconTextTypography                   = 0u;
    _preparedIconTextWidthDip                     = 0.0f;
    _preparedIconTextHeightDip                    = 0.0f;
    _preparedIconText[0]                          = L'\0';
    _preparedIconText[1]                          = L'\0';
    _preparedIconTextLength                       = 0u;
    _preparedIconTextFlow                         = FlowDirection::LeftToRight;
    _preparedIconTextKeyValid                     = false;
    _preparedIconTextFailed                       = false;
    _preparedHyperlinkValid                       = false;
    _preparedHyperlinkHost                        = nullptr;
    ++_iconTextInputRevision;
}

void Button::SetMultiline(bool multiline) noexcept
{
    Assign(_multiline, multiline, Affects::Layout | Affects::Paint);
}

bool Button::IsMultiline() const noexcept
{
    return _multiline;
}

HRESULT Button::SetContentFontSizeDip(std::optional<float> fontSizeDip) noexcept
{
    if (fontSizeDip && (! std::isfinite(fontSizeDip.value()) || fontSizeDip.value() < 6.0f || fontSizeDip.value() > 96.0f))
        return E_INVALIDARG;
    if (fontSizeDip)
        fontSizeDip = static_cast<float>(std::lround(fontSizeDip.value() * 64.0f)) / 64.0f;
    return Assign(_contentFontSizeDip,
                  fontSizeDip,
                  Affects::Layout | Affects::Paint,
                  [this]() noexcept
    {
        RetirePreparedIconTextLayout();
        RequestVisualContentPreparation(false);
    })
               ? S_OK
               : S_FALSE;
}

std::optional<float> Button::GetContentFontSizeDip() const noexcept
{
    return _contentFontSizeDip;
}

IDWriteTextFormat* Button::ResolveContentTextFormat(const ControlHost& host, FontRole role, bool wrap) const noexcept
{
    const auto reading = ResolveReadingDirection(GetFlowDirection());
    auto* const base   = host.GetTextFormat(role, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, wrap, reading);
    if (! _contentFontSizeDip || ! base)
        return base;
    // Retain the actual role/fallback family and weight; only the caller's content size changes.
    if (role == FontRole::Icon && ! host.HasFluentIconFont())
        role = FontRole::Small;
    return host.GetTextFormat(
        role, _contentFontSizeDip.value(), base->GetFontWeight(), DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, wrap, reading);
}

bool Button::HasCurrentPreparedIconTextLayout(const ControlHost& host, const D2D1_RECT_F& bounds, FlowDirection flowDirection) const noexcept
{
    const float widthDip  = bounds.right - bounds.left;
    const float heightDip = bounds.bottom - bounds.top;
    wchar_t text[2]{};
    UINT32 length = 0u;
    return _variant == ButtonVariant::IconOnly && _preparedIconTextKeyValid && _preparedIconTextLayout && _preparedIconTextHost == &host &&
           _preparedIconTextRevision == _iconTextInputRevision && _preparedIconTextResources == host.GetResourceGeneration() &&
           _preparedIconTextTypography == host.GetTypographyRevision() && _preparedIconTextFlow == flowDirection && std::isfinite(widthDip) &&
           std::isfinite(heightDip) && widthDip > 0.0f && heightDip > 0.0f && _preparedIconTextWidthDip == widthDip &&
           _preparedIconTextHeightDip == heightDip && CaptureSingleUnicodeScalar(_text, text, length) && length == _preparedIconTextLength &&
           text[0] == _preparedIconText[0] && text[1] == _preparedIconText[1];
}

void Button::PrepareVisualContent(ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime     = GetLifetimeToken();
    Control* const root                   = host.GetRoot();
    const std::weak_ptr<int> rootLifetime = root ? GetControlLifetimeToken(*root) : std::weak_ptr<int>{};
    const uint64_t interactionRevision    = host.GetInteractionRevision();
    const auto hostStillCurrent           = [&]() noexcept
    {
        return ! lifetime.expired() && ! rootLifetime.expired() && GetHost() == &host && host.GetRoot() == root &&
               host.GetInteractionRevision() == interactionRevision;
    };
    // Reached from the host's root by its preparation pass; GetHost() != &host refuses a button attached elsewhere or nowhere.
    if (! root || rootLifetime.expired() || GetHost() != &host)
        return;
    if (_variant == ButtonVariant::Hyperlink && ! dynamic_cast<const Toggle*>(this) && ! dynamic_cast<const RadioButton*>(this))
    {
        try
        {
            const Failure::Scope failureScope;
            const auto bounds     = GetBounds();
            const float width     = (std::max)(0.0f, bounds.right - bounds.left);
            const float height    = (std::max)(1.0f, bounds.bottom - bounds.top);
            const auto flow       = GetFlowDirection();
            const auto revision   = _iconTextInputRevision;
            const auto resources  = host.GetResourceGeneration();
            const auto typography = host.GetTypographyRevision();
            if (! _preparedHyperlinkValid || _preparedHyperlinkHost != &host || _preparedHyperlinkRevision != revision ||
                _preparedHyperlinkResources != resources || _preparedHyperlinkTypography != typography || _preparedHyperlinkFlow != flow ||
                _preparedHyperlinkBoundsWidth != width || _preparedHyperlinkBoundsHeight != height)
            {
                const std::wstring text(_text);
#if DXUI_ENABLE_DIAGNOSTICS
                ++_debugHyperlinkMeasureCount;
#endif
                const float measured = MeasureSingleLineTextWidthDip(
                    &host, text, FontRole::Body, height, ResolveReadingDirection(flow), ResolveContentTextFormat(host, FontRole::Body));
                if (! hostStillCurrent() || _iconTextInputRevision != revision || _text != text || GetFlowDirection() != flow ||
                    host.GetResourceGeneration() != resources || host.GetTypographyRevision() != typography)
                    return;
                const auto current = GetBounds();
                if ((std::max)(0.0f, current.right - current.left) != width || (std::max)(1.0f, current.bottom - current.top) != height)
                    return;
                _preparedHyperlinkWidthDip     = measured;
                _preparedHyperlinkBoundsWidth  = width;
                _preparedHyperlinkBoundsHeight = height;
                _preparedHyperlinkHost         = &host;
                _preparedHyperlinkRevision     = revision;
                _preparedHyperlinkResources    = resources;
                _preparedHyperlinkTypography   = typography;
                _preparedHyperlinkFlow         = flow;
                _preparedHyperlinkValid        = true;
            }
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    if (! _shortcutText.empty())
    {
        try
        {
            const Failure::Scope failureScope;
            const auto flow       = GetFlowDirection();
            const auto resources  = host.GetResourceGeneration();
            const auto typography = host.GetTypographyRevision();
            if (! _preparedShortcutValid || _preparedShortcutHost != &host || _preparedShortcutResources != resources ||
                _preparedShortcutTypography != typography || _preparedShortcutFlow != flow)
            {
                const std::wstring shortcut = _shortcutText;
#if DXUI_ENABLE_DIAGNOSTICS
                ++_debugShortcutMeasureCount;
#endif
                const float width = MeasureSingleLineTextWidthDip(&host, shortcut, FontRole::Small, 20.0f, ResolveReadingDirection(flow));
                if (! hostStillCurrent() || _shortcutText != shortcut || GetFlowDirection() != flow || host.GetResourceGeneration() != resources ||
                    host.GetTypographyRevision() != typography)
                    return;
                _preparedShortcutWidthDip   = width;
                _preparedShortcutHost       = &host;
                _preparedShortcutResources  = resources;
                _preparedShortcutTypography = typography;
                _preparedShortcutFlow       = flow;
                _preparedShortcutValid      = true;
            }
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    // Toggle and radio-button descendants have distinct Paint implementations; preparing a base-button layout
    // for them would retain a resource that can never be consumed.
    if (_variant != ButtonVariant::IconOnly || dynamic_cast<const Toggle*>(this) || dynamic_cast<const RadioButton*>(this))
    {
        if (_variant != ButtonVariant::Hyperlink || dynamic_cast<const Toggle*>(this) || dynamic_cast<const RadioButton*>(this))
            RetirePreparedIconTextLayout();
        return;
    }

    wchar_t text[2]{};
    UINT32 length = 0u;
    if (! CaptureSingleUnicodeScalar(_text, text, length))
    {
        RetirePreparedIconTextLayout();
        return;
    }
    const D2D1_RECT_F bounds = GetBounds();
    const float widthDip     = bounds.right - bounds.left;
    const float heightDip    = bounds.bottom - bounds.top;
    if (! std::isfinite(widthDip) || ! std::isfinite(heightDip) || widthDip <= 0.0f || heightDip <= 0.0f)
    {
        RetirePreparedIconTextLayout();
        return;
    }

    const FlowDirection flow  = GetFlowDirection();
    const uint64_t revision   = _iconTextInputRevision;
    const uint64_t resources  = host.GetResourceGeneration();
    const uint64_t typography = host.GetTypographyRevision();
    const FontRole role       = host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body;
    if (! hostStillCurrent())
        return;
    const auto contentFontSize  = _contentFontSizeDip;
    const auto readingDirection = ResolveReadingDirection(flow);
    auto* rawFormat             = host.GetTextFormat(role, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, readingDirection);
    if (! hostStillCurrent())
        return;
    wil::com_ptr<IDWriteTextFormat> format = rawFormat;
    if (! hostStillCurrent())
        return;
    if (format && contentFontSize)
    {
        FontRole sizedRole = role;
        if (sizedRole == FontRole::Icon && ! host.HasFluentIconFont())
            sizedRole = FontRole::Small;
        if (! hostStillCurrent())
            return;
        const DWRITE_FONT_WEIGHT weight = format->GetFontWeight();
        if (! hostStillCurrent())
            return;
        rawFormat = host.GetTextFormat(
            sizedRole, contentFontSize.value(), weight, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, readingDirection);
        if (! hostStillCurrent())
            return;
        format = rawFormat;
        if (! hostStillCurrent())
            return;
    }
    const auto stillCurrent = [&]() noexcept
    {
        if (lifetime.expired() || rootLifetime.expired())
            return false;
        const auto currentBounds = GetBounds();
        return GetHost() == &host && host.GetRoot() == root && host.GetInteractionRevision() == interactionRevision && _variant == ButtonVariant::IconOnly &&
               _iconTextInputRevision == revision && _text.size() == length && _text[0] == text[0] && (length == 1u || _text[1] == text[1]) &&
               GetFlowDirection() == flow && currentBounds.left == bounds.left && currentBounds.top == bounds.top && currentBounds.right == bounds.right &&
               currentBounds.bottom == bounds.bottom && host.GetResourceGeneration() == resources && host.GetTypographyRevision() == typography;
    };
    if (! stillCurrent())
        return;

    const bool sameKey = _preparedIconTextKeyValid && _preparedIconTextHost == &host && _preparedIconTextRevision == revision &&
                         _preparedIconTextResources == resources && _preparedIconTextTypography == typography && _preparedIconTextFlow == flow &&
                         _preparedIconTextWidthDip == widthDip && _preparedIconTextHeightDip == heightDip && _preparedIconTextLength == length &&
                         _preparedIconText[0] == text[0] && _preparedIconText[1] == text[1] && _preparedIconTextFormat.get() == format.get();
    if (sameKey && (_preparedIconTextLayout || _preparedIconTextFailed))
        return;

    // The exact configured format pointer is part of the key. After current inputs are revalidated, a warm pass needs
    // neither the factory accessor nor another tree-membership walk after that COM boundary.

#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugPreparedIconTextLayoutFactoryLookupCount;
#endif
    auto* rawFactory = host.GetWriteFactory();
    if (! hostStillCurrent())
        return;
    wil::com_ptr<IDWriteFactory> factory = rawFactory;
    if (! hostStillCurrent())
        return;
    if (! format || ! factory || GetHost() != &host || rootLifetime.expired() || host.GetRoot() != root)
    {
        RetirePreparedIconTextLayout();
        return;
    }
    if (! stillCurrent())
        return;

    wil::com_ptr<IDWriteTextLayout> layout;
    HRESULT createResult = E_FAIL;
    bool forcedFailure   = false;
#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugPreparedIconTextLayoutAttemptCount;
    if (_debugFailNextPreparedIconTextLayout)
    {
        _debugFailNextPreparedIconTextLayout = false;
        forcedFailure                        = true;
    }
    else
#endif
    {
        createResult = CountedCreateTextLayout(factory, text, length, format.get(), widthDip, heightDip, layout.put());
    }
    if (FAILED(createResult))
        layout.reset();
    if (! stillCurrent())
        return;

    wil::com_ptr<IDWriteTextLayout> retiredLayout = std::move(_preparedIconTextLayout);
    wil::com_ptr<IDWriteTextFormat> retiredFormat = std::move(_preparedIconTextFormat);
    _preparedIconTextHost                         = &host;
    _preparedIconTextRevision                     = revision;
    _preparedIconTextResources                    = resources;
    _preparedIconTextTypography                   = typography;
    _preparedIconTextWidthDip                     = widthDip;
    _preparedIconTextHeightDip                    = heightDip;
    _preparedIconText[0]                          = text[0];
    _preparedIconText[1]                          = text[1];
    _preparedIconTextLength                       = length;
    _preparedIconTextFlow                         = flow;
    _preparedIconTextFormat                       = std::move(format);
    _preparedIconTextLayout                       = std::move(layout);
    _preparedIconTextKeyValid                     = true;
    _preparedIconTextFailed                       = FAILED(createResult) || ! _preparedIconTextLayout;
#if DXUI_ENABLE_DIAGNOSTICS
    if (! _preparedIconTextFailed)
        ++_debugPreparedIconTextLayoutBuildCount;
#endif
    if (_preparedIconTextFailed && ! forcedFailure)
        Debug::Warning(L"DxUi::Button: CreateTextLayout failed; using DrawTextW fallback (0x{:08X})", static_cast<uint32_t>(createResult));
}

void Button::CancelVisualContentPreparation() noexcept
{
    _preparedShortcutValid = false;
    _preparedShortcutHost  = nullptr;
    RetirePreparedIconTextLayout();
}

void Button::OnBoundsChanged() noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    const float widthDip     = bounds.right - bounds.left;
    const float heightDip    = bounds.bottom - bounds.top;
    if (_preparedIconTextKeyValid && _preparedIconTextWidthDip == widthDip && _preparedIconTextHeightDip == heightDip)
    {
        Control::OnBoundsChanged();
        return;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RetirePreparedIconTextLayout();
    if (lifetime.expired())
        return;
    RequestVisualContentPreparation(false);
    Control::OnBoundsChanged();
}

void Button::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RetirePreparedIconTextLayout();
    if (lifetime.expired())
        return;
    RequestVisualContentPreparation(false);
    Control::OnFlowDirectionChanged();
    if (! lifetime.expired())
        RequestVisualContentPreparation(false);
}

void Button::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RetirePreparedIconTextLayout();
    if (lifetime.expired())
        return;
    RequestVisualContentPreparation(false);
    Control::OnDensityChanged();
    if (! lifetime.expired())
        RequestVisualContentPreparation(false);
}

void Button::OnHostDpiChanged(ControlHost& host) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RetirePreparedIconTextLayout();
    if (lifetime.expired())
        return;
    RequestVisualContentPreparation(false);
    Control::OnHostDpiChanged(host);
    if (! lifetime.expired())
        RequestVisualContentPreparation(false);
}

void Button::SetText(std::wstring text)
{
    Assign(_text,
           std::move(text),
           Affects::Layout | Affects::Paint | Affects::SemanticName,
           [this]() noexcept
    {
        RetirePreparedIconTextLayout();
        RequestVisualContentPreparation(false);
    });
}

void Button::SetPrimary(bool primary) noexcept
{
    Assign(_primary, primary, Affects::Paint);
}

bool Button::IsPrimary() const noexcept
{
    return _primary;
}

void Button::SetThemePreview(std::optional<ButtonThemePreview> preview) noexcept
{
    const auto validColor = [](const D2D1_COLOR_F& color) noexcept
    {
        return std::isfinite(color.r) && std::isfinite(color.g) && std::isfinite(color.b) && std::isfinite(color.a) && color.r >= 0.0f && color.r <= 1.0f &&
               color.g >= 0.0f && color.g <= 1.0f && color.b >= 0.0f && color.b <= 1.0f && color.a >= 0.0f && color.a <= 1.0f;
    };
    if (preview && ! std::ranges::all_of(preview->swatches, validColor))
        return;
    Assign(_themePreview, std::move(preview), Affects::Paint);
}

std::optional<ButtonThemePreview> Button::GetThemePreview() const noexcept
{
    return _themePreview;
}

void Button::SetToggleState(std::optional<bool> checked) noexcept
{
    // The toggle state UI Automation reads, published as content: a mutation that cannot move focus (as before Assign).
    Assign(_toggleState, checked, Affects::Paint | Affects::SemanticValue);
}

std::optional<bool> Button::GetToggleState() const noexcept
{
    return _toggleState;
}

void Button::SetVariant(ButtonVariant variant) noexcept
{
    // W4.10: a Selector's focus ring reaches farther (GetPaintOverhang); the button as drawn now leaves the view with the change.
    if (ControlHost* const host = GetHost(); host && variant != _variant)
    {
        PaintExtentAccess::AddToRegion(*host, *this, false);
        PaintExtentAccess::ExtentChanged(*this);
    }
    Assign(_variant,
           variant,
           Affects::Layout | Affects::Paint,
           [this, variant]() noexcept
    {
        RetirePreparedIconTextLayout();
        if ((variant == ButtonVariant::IconOnly || variant == ButtonVariant::Hyperlink) && ! dynamic_cast<Toggle*>(this) && ! dynamic_cast<RadioButton*>(this))
            EnableVisualContentPreparation();
        else
            RequestVisualContentPreparation(false);
    });
}

ButtonVariant Button::GetVariant() const noexcept
{
    return _variant;
}

void Button::SetAppearance(ButtonAppearance appearance) noexcept
{
    Assign(_appearance, appearance, Affects::Paint);
}

ButtonAppearance Button::GetAppearance() const noexcept
{
    return _appearance;
}

void Button::SetLeadingIcon(std::wstring glyph)
{
    Assign(_leadingIcon, std::move(glyph), Affects::Layout | Affects::Paint);
}

std::wstring_view Button::GetLeadingIcon() const noexcept
{
    return _leadingIcon;
}

void Button::SetShortcutText(std::wstring text)
{
    Assign(_shortcutText,
           std::move(text),
           Affects::Layout | Affects::Paint,
           [this]() noexcept
    {
        _preparedShortcutWidthDip = 0.0f;
        _preparedShortcutValid    = false;
        EnableVisualContentPreparation();
    });
}

std::wstring_view Button::GetShortcutText() const noexcept
{
    return _shortcutText;
}

void Button::SetDisclosureCollapsedDirection(ChevronDirection direction) noexcept
{
    Assign(_disclosureCollapsedDirection, direction == ChevronDirection::Left ? ChevronDirection::Left : ChevronDirection::Right, Affects::Paint);
}

void Button::SetDisclosureExpanded(bool expanded) noexcept
{
    if (! _disclosureExpanded.has_value())
    {
        _disclosureExpanded = expanded;
        SnapMotion(MotionField::Disclosure, expanded);
        const auto lifetime = GetLifetimeToken();
        // Measure reads whether a disclosure state exists when a content font size is set.
        if (_contentFontSizeDip)
        {
            InvalidateMeasure();
            if (lifetime.expired())
                return;
        }
        RequestInvalidate();
        if (lifetime.expired())
            return;
        if (ControlHost* const host = GetHost())
        {
            host->RefreshAccessibilitySnapshot();
        }
        return;
    }

    if (_disclosureExpanded.value() == expanded)
    {
        return;
    }

    const auto lifetime     = GetLifetimeToken();
    ControlHost* const host = GetHost();
    // The rotation (W5.4: spring.control) runs on the host's animation clock from now (W3.4): hidden, unseen or not ticked
    // meanwhile, it shows where the clock puts it when it is seen again; a rotation still running turns back from where the
    // clock puts it, with its velocity.
    _disclosureExpanded = expanded;
    MoveMotion(MotionField::Disclosure, expanded, Affects::None);
    if (lifetime.expired() || GetHost() != host)
        return;
    RequestInvalidate();
    if (lifetime.expired() || GetHost() != host)
        return;
    if (host)
    {
        host->RefreshAccessibilitySnapshot();
        if (lifetime.expired() || GetHost() != host)
            return;
        RaiseWindowHostDisclosureChanged(host->GetHwnd(), this, expanded);
    }
}

std::optional<bool> Button::GetDisclosureExpanded() const noexcept
{
    return _disclosureExpanded;
}

void Button::ClearDisclosureState() noexcept
{
    if (_disclosureExpanded.has_value())
    {
        _disclosureExpanded.reset();
        SnapMotion(MotionField::Disclosure, false);
        const auto lifetime = GetLifetimeToken();
        if (_contentFontSizeDip)
        {
            InvalidateMeasure();
            if (lifetime.expired())
                return;
        }
        RequestInvalidate();
        if (lifetime.expired())
            return;
        if (ControlHost* const host = GetHost())
        {
            host->RefreshAccessibilitySnapshot();
        }
    }
}

void Button::SetOnClick(std::function<void()> onClick)
{
    ReplaceControlCallback(_onClick, std::move(onClick));
}

void Button::SetOnDropDownClick(std::function<void()> onDropDownClick)
{
    ReplaceControlCallback(_onDropDownClick, std::move(onDropDownClick));
}

bool Button::Invoke(ControlHost& host, bool focusSelf)
{
    const Failure::Scope outerFailureScope;
    TraceButtonDiagnostics(L"dxui.button.invoke",
                           L"hwnd={:#x} text=\"{}\" variant={} focusSelf={} enabled={} visible={} hasClick={} hasDropDown={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           focusSelf ? 1 : 0,
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0,
                           _onClick ? 1 : 0,
                           _onDropDownClick ? 1 : 0);
    if (! IsEnabled() || ! IsVisible())
    {
        return false;
    }

    // A button a focus callback destroyed does not run the invocation it was asked for.
    if (focusSelf && ! FocusControlAndSurvive(host, *this, true))
    {
        return false;
    }

    if ((_variant == ButtonVariant::DropDown || _variant == ButtonVariant::Selector) && _onDropDownClick)
    {
        return InvokeDropDown(host);
    }

    Invalidate(host);
    const auto onClick = _onClick;
    if (onClick)
    {
        (*onClick)();
    }
    return true;
}

void Button::Paint(ControlHost& host) const
{
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const FlowDirection flowDirection = GetFlowDirection();
    const bool caption                = _appearance == ButtonAppearance::Caption || _appearance == ButtonAppearance::CaptionClose;
    const float hoverProgress         = ResolveHoverAnimationProgress(host);
    const float focusProgress         = ResolveFocusAnimationProgress(host);
    // The focus wash and ring fade out after focus leaves, while the keyboard cue shows.
    const bool focusShown     = HasFocus() || focusProgress > 0.0f;
    const float pressProgress = MotionProgress(host, MotionField::Press);
    // The press wash (W5.4): the style resolved released and pressed, mixed by the press progress, each color in the space of
    // its ends at rest (hover and focus at their targets: one space per motion).
    const auto resolveWith = [&](float hoverAt, float focusAt)
    {
        return [&, hoverAt, focusAt](bool pressed, bool /*unused*/)
        {
            const ButtonVisualStyle resolved = ResolveButtonVisualStyle(host.GetTheme(),
                                                                        IsEnabled(),
                                                                        IsHovered(),
                                                                        pressed,
                                                                        focusShown,
                                                                        focusShown && host.IsKeyboardFocusVisible(),
                                                                        _primary || host.GetDefaultButton() == this,
                                                                        hoverAt,
                                                                        focusAt,
                                                                        _toggleState.value_or(false));
            return ResolveButtonAppearanceVisualStyle(host.GetTheme(),
                                                      resolved,
                                                      _appearance,
                                                      IsEnabled(),
                                                      pressed,
                                                      _primary || host.GetDefaultButton() == this,
                                                      _toggleState.value_or(false),
                                                      hoverAt); // caption buttons too: their hover wash fades (W5.4 review A, L-A6)
        };
    };
    const float hoverRest = MotionRestProgress(MotionField::Hover);
    const float focusRest = MotionRestProgress(MotionField::Focus);
    const auto resolveAt  = [&](float hover, float focus)
    {
        return Detail::ResolveMixed(resolveWith(hover, focus),
                                    resolveWith(hoverRest, focusRest),
                                    Detail::MixButtonStyleFromRest,
                                    pressProgress,
                                    MotionRestProgress(MotionField::Press),
                                    0.0f);
    };
    ButtonVisualStyle style = resolveAt(hoverProgress, focusProgress);
    // The text's offset is a movement. Wherever the policy refuses movements, a size or a place that a wash carries is at its
    // end: under MotionMode::Reduce while the colors fade, and under Remove in a frame painted between a turn of the theme and the
    // tick that lands the colors. (A size at its end one frame before its color is a landing one frame early; a size that goes
    // back from its end, as it would when the theme turns from Reduce to Remove, is a step back.)
    const float offsetAtEnd = IsEnabled() && MotionRestProgress(MotionField::Press) >= 0.5f ? kButtonPressedTextOffsetDip : 0.0f;
    if ((IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(pressProgress)) && ! Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial))
    {
        style.textOffsetXDip = offsetAtEnd;
        style.textOffsetYDip = offsetAtEnd;
    }
    // The hover and focus blends in flight are in-between colors (TransitionBrushScope): those that differ from the style at
    // their targets.
    if (IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(focusProgress))
        Detail::NoteMovingStyle(style, resolveAt(MotionRestProgress(MotionField::Hover), MotionRestProgress(MotionField::Focus)));
    const float focusRingOpacity   = Detail::ClampProgress(focusProgress);
    const float disclosureProgress = MotionProgress(host, MotionField::Disclosure);
    // Only a press carries the text's offset, the same on both axes. Where the policy refuses movements it does not move.
    Detail::NoteMotionOffsetPaint(pressProgress != MotionRestProgress(MotionField::Press) && style.textOffsetXDip != offsetAtEnd &&
                                  Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial));
    const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    const auto drawContent         = [&](std::wstring_view text, const D2D1_RECT_F& bounds, FontRole role, const D2D1_COLOR_F& color, bool wrap = false)
    {
        DrawCenteredText(host,
                         text,
                         bounds,
                         role,
                         color,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         wrap,
                         flowDirection,
                         ResolveContentTextFormat(host, role, wrap));
    };

    const auto drawDecoratedContent = [&](const D2D1_RECT_F& bounds, bool wrap = false)
    {
        auto textBounds = bounds;
        const bool rtl  = flowDirection == FlowDirection::RightToLeft;
        if (! _leadingIcon.empty())
        {
            const float left = rtl ? bounds.right - 26.0f : bounds.left + 10.0f;
            const float top  = (bounds.top + bounds.bottom - 16.0f) * 0.5f;
            DrawCenteredText(host,
                             _leadingIcon,
                             D2D1::RectF(left, top, left + 16.0f, top + 16.0f),
                             host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body,
                             style.text,
                             DWRITE_TEXT_ALIGNMENT_CENTER,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             false,
                             flowDirection,
                             host.GetTextFormat(host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body,
                                                16.f,
                                                DWRITE_FONT_WEIGHT_NORMAL,
                                                DWRITE_TEXT_ALIGNMENT_CENTER,
                                                DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                                                false,
                                                ResolveReadingDirection(flowDirection)));
            if (rtl)
                textBounds.right -= 28.0f;
            else
                textBounds.left += 28.0f;
        }
        if (! _shortcutText.empty())
        {
            const float width = _preparedShortcutWidthDip + 10.0f;
            const float left  = rtl ? textBounds.left + 6.0f : textBounds.right - width - 6.0f;
            const float top   = (bounds.top + bounds.bottom - 20.0f) * 0.5f;
            const auto hint   = D2D1::RectF(left, top, left + width, top + 20.0f);
            DrawRoundedRect(host, hint, transparent, host.GetTheme().buttonBorder, 4.0f);
            DrawCenteredText(host, _shortcutText, hint, FontRole::Small, IsEnabled() ? host.GetTheme().subduedText : style.text);
            if (rtl)
                textBounds.left = hint.right + 4.0f;
            else
                textBounds.right = hint.left - 4.0f;
        }
        if (textBounds.right > textBounds.left)
            drawContent(_text, textBounds, FontRole::Body, style.text, wrap);
    };

    if (_variant == ButtonVariant::Hyperlink)
    {
        const auto& theme     = host.GetTheme();
        const D2D1_COLOR_F fg = ResolveHyperlinkInk(theme, IsEnabled());
        if (style.showFocus)
        {
            PaintFocusRing(host, GetBounds(), kButtonCornerRadiusDip, focusRingOpacity);
        }
        drawContent(_text, GetBounds(), FontRole::Body, fg);
        // The underline fades in and out with the hover progress (W5.4).
        if (hoverProgress > 0.0f && IsEnabled())
        {
            const D2D1_COLOR_F underline = Detail::MixMotionColor(Detail::ShownColor(fg, false), fg, hoverProgress);
            const D2D1_RECT_F b          = GetBounds();
            const float widthDip         = (std::max)(0.0f, b.right - b.left);
            const float heightDip        = (std::max)(1.0f, b.bottom - b.top);
            const float availableDip     = (std::max)(0.0f, widthDip - 8.0f);
            if (_preparedHyperlinkValid && _preparedHyperlinkHost == &host && _preparedHyperlinkRevision == _iconTextInputRevision &&
                _preparedHyperlinkResources == host.GetResourceGeneration() && _preparedHyperlinkTypography == host.GetTypographyRevision() &&
                _preparedHyperlinkFlow == flowDirection && _preparedHyperlinkBoundsWidth == widthDip && _preparedHyperlinkBoundsHeight == heightDip)
            {
                const float underlineWidthDip = (std::clamp)(_preparedHyperlinkWidthDip, 0.0f, availableDip);
                const float underlineLeftDip  = b.left + ((widthDip - underlineWidthDip) * 0.5f);
                const float underlineRightDip = underlineLeftDip + underlineWidthDip;
                const float underlineYDip     = SnapDipToPixel(host, b.bottom - 3.0f);
                DrawLineWithColor(host, D2D1::Point2F(underlineLeftDip, underlineYDip), D2D1::Point2F(underlineRightDip, underlineYDip), underline, 1.0f);
            }
        }
        return;
    }

    if (_variant == ButtonVariant::Selector)
    {
        ButtonChromeDrawSpec spec{};
        spec.bounds  = GetBounds();
        spec.text    = _text;
        spec.variant = _variant;
        spec.enabled = IsEnabled();
        spec.hovered = IsHovered();
        // Focus shows while its wash and ring fade out (W5.4), as the other variants' do.
        spec.focused         = focusShown;
        spec.keyboardFocused = focusShown && host.IsKeyboardFocusVisible();
        // The chrome resolved released and pressed, at the given hover and focus progress.
        const auto resolveChrome = [&](bool pressed, float hoverAt, float focusAt)
        {
            ButtonChromeDrawSpec at = spec;
            at.pressed              = pressed;
            at.hoverStrength        = hoverAt;
            at.focusStrength        = focusAt;
            return ResolveButtonChromeResolvedStyle(host.GetTheme(), at);
        };
        // The press (W5.4) mixes the two by its progress, each color in the space of its ends at rest (hover and focus at their
        // targets: one space per motion).
        ButtonChromeResolvedStyle chrome = resolveChrome(pressProgress >= 1.0f, hoverProgress, focusProgress);
        if (pressProgress > 0.0f && pressProgress < 1.0f)
        {
            const ButtonChromeResolvedStyle pressed    = resolveChrome(true, hoverProgress, focusProgress);
            const ButtonChromeResolvedStyle releasedAt = resolveChrome(false, hoverRest, focusRest);
            const ButtonChromeResolvedStyle pressedAt  = resolveChrome(true, hoverRest, focusRest);
            const auto mix                             = [&](const D2D1_COLOR_F& from,
                                                             const D2D1_COLOR_F& to,
                                                             bool fromShown,
                                                             bool toShown,
                                                             const D2D1_COLOR_F& restFrom,
                                                             const D2D1_COLOR_F& restTo) noexcept
            {
                return Detail::MixMotionColor(Detail::ShownColor(from, fromShown),
                                              Detail::ShownColor(to, toShown),
                                              pressProgress,
                                              Detail::ShownColor(restFrom, fromShown),
                                              Detail::ShownColor(restTo, toShown));
            };
            chrome.fill       = mix(chrome.fill, pressed.fill, chrome.showFill, pressed.showFill, releasedAt.fill, pressedAt.fill);
            chrome.border     = mix(chrome.border, pressed.border, chrome.showBorder, pressed.showBorder, releasedAt.border, pressedAt.border);
            chrome.text       = mix(chrome.text, pressed.text, true, true, releasedAt.text, pressedAt.text);
            chrome.chevron    = mix(chrome.chevron, pressed.chevron, true, true, releasedAt.chevron, pressedAt.chevron);
            chrome.showFill   = chrome.showFill || pressed.showFill;
            chrome.showBorder = chrome.showBorder || pressed.showBorder;
            chrome.showFocus  = chrome.showFocus || pressed.showFocus;
        }

        IDWriteTextFormat* const textFormat = ResolveContentTextFormat(host, FontRole::Body);
        IDWriteTextFormat* const iconFormat =
            host.GetTextFormat(FontRole::Icon, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(flowDirection));
        // DrawButtonChrome sets the brush's color before each draw: it takes a brush no keyed color owns (W2.8). The focus ring
        // fades with the focus progress.
        DrawResolvedButtonChrome(&host,
                                 host.GetDeviceContext(),
                                 TransitionBrushScope::ScratchBrush(host, style.text),
                                 textFormat,
                                 iconFormat,
                                 host.GetTheme(),
                                 spec,
                                 chrome,
                                 focusRingOpacity);
        return;
    }

    if (_variant == ButtonVariant::Disclosure)
    {
        if (style.showFocus)
        {
            PaintFocusRing(host, GetBounds(), kButtonCornerRadiusDip, focusRingOpacity);
        }
        if (_disclosureExpanded.has_value())
        {
            DrawDisclosureChevron(host, GetBounds(), disclosureProgress, style.text, _disclosureCollapsedDirection);
        }
        else
        {
            drawContent(_text, GetBounds(), FontRole::Icon, style.text);
        }
        return;
    }

    DrawRoundedRect(host,
                    GetBounds(),
                    style.fill,
                    style.showBorder ? style.border : transparent,
                    caption                                   ? 0.0f
                    : _appearance == ButtonAppearance::Filled ? kButtonCornerRadiusDip
                                                              : 6.0f);
    if (style.showSelectionUnderline)
    {
        const auto bounds = GetBounds();
        DrawLineWithColor(host,
                          D2D1::Point2F(bounds.left + 10.0f, bounds.bottom - 1.0f),
                          D2D1::Point2F(bounds.right - 10.0f, bounds.bottom - 1.0f),
                          host.GetTheme().accent,
                          2.0f);
    }
    if (style.showFocus)
    {
        PaintFocusRing(host, GetBounds(), kButtonCornerRadiusDip, focusRingOpacity);
    }

    if (_disclosureExpanded.has_value())
    {
        DrawDisclosureChevron(host, GetBounds(), disclosureProgress, style.text, _disclosureCollapsedDirection);
    }
    else if (_variant == ButtonVariant::DropDown)
    {
        const ButtonChromeLayout layout = ComputeButtonChromeLayout(GetBounds(), _variant);
        const D2D1_RECT_F textRect      = D2D1::RectF(layout.textRect.left + style.textOffsetXDip,
                                                      layout.textRect.top + style.textOffsetYDip,
                                                      layout.textRect.right + style.textOffsetXDip,
                                                      layout.textRect.bottom + style.textOffsetYDip);
        drawDecoratedContent(textRect);
        DrawCenteredText(host, std::wstring_view(&kButtonDropDownChevronGlyph, 1u), layout.chevronRect, FontRole::Icon, style.text);
    }
    else if (_variant == ButtonVariant::Split)
    {
        const ButtonChromeLayout layout = ComputeButtonChromeLayout(GetBounds(), _variant);
        const D2D1_RECT_F textRect      = D2D1::RectF(layout.textRect.left + style.textOffsetXDip,
                                                      layout.textRect.top + style.textOffsetYDip,
                                                      layout.textRect.right + style.textOffsetXDip,
                                                      layout.textRect.bottom + style.textOffsetYDip);
        drawContent(_text, textRect, FontRole::Body, style.text);
        const float dividerX = HairlineCenterDip(host, layout.dividerX);
        DrawLineWithColor(
            host, D2D1::Point2F(dividerX, GetBounds().top + 6.0f), D2D1::Point2F(dividerX, GetBounds().bottom - 6.0f), style.border, HairlineWidthDip(host));
        DrawCenteredText(host, std::wstring_view(&kButtonDropDownChevronGlyph, 1u), layout.chevronRect, FontRole::Icon, style.text);
    }
    else if (_variant == ButtonVariant::IconOnly)
    {
        // Segoe Fluent Icons when that family is installed (the same choice as RedSalamander chrome). A missing
        // family draws the caller's Unicode stand-in in the UI font instead of a private-use box.
        const D2D1_RECT_F bounds        = GetBounds();
        const FontRole role             = host.HasFluentIconFont() ? FontRole::Icon : FontRole::Body;
        IDWriteTextFormat* const format = ResolveContentTextFormat(host, role);
        bool usePreparedLayout          = HasCurrentPreparedIconTextLayout(host, bounds, flowDirection) && format && _preparedIconTextFormat.get() == format;
#if DXUI_ENABLE_DIAGNOSTICS
        usePreparedLayout = usePreparedLayout && ! _debugDisablePreparedIconTextLayout;
#endif
        if (usePreparedLayout)
        {
            if (auto* const dc = host.GetDeviceContext())
            {
                if (auto* const brush = host.GetSolidBrush(style.text))
                {
                    PaintExtentAccess::NoteTextInk(host, _preparedIconTextLayout.get(), D2D1::Point2F(bounds.left, bounds.top));
                    dc->DrawTextLayout(D2D1::Point2F(bounds.left, bounds.top), _preparedIconTextLayout.get(), brush, kTextDrawOptions);
#if DXUI_ENABLE_DIAGNOSTICS
                    ++_debugPreparedIconTextLayoutPaintCount;
#endif
                }
                else
                {
                    DrawCenteredText(
                        host, _text, bounds, role, style.text, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, flowDirection, format);
                }
            }
            else
            {
                DrawCenteredText(
                    host, _text, bounds, role, style.text, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, flowDirection, format);
            }
        }
        else
        {
            DrawCenteredText(
                host, _text, bounds, role, style.text, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, flowDirection, format);
        }
    }
    else
    {
        if (_themePreview)
        {
            const auto bounds        = GetBounds();
            const float width        = std::max(0.0f, bounds.right - bounds.left);
            const float swatchTop    = bounds.top + 5.0f;
            const float swatchBottom = std::min(bounds.bottom - 18.0f, bounds.top + 18.0f);
            const float margin       = std::min(10.0f, width * 0.08f);
            const float gap          = 4.0f;
            const float usableWidth  = std::max(0.0f, width - margin * 2.0f - gap * 2.0f);
            const float swatchWidth  = usableWidth / 3.0f;
            const auto& theme        = host.GetTheme();
            const std::array<D2D1_COLOR_F, 3> highContrastSwatches{theme.windowBackground, theme.selectionFill, theme.selectionText};
            const auto& swatches = theme.highContrast ? highContrastSwatches : _themePreview->swatches;
            for (size_t i = 0u; i < swatches.size(); ++i)
            {
                const float left            = bounds.left + margin + static_cast<float>(i) * (swatchWidth + gap);
                const HairlineBorder swatch = ResolveHairlineBorder(host, D2D1::RectF(left, swatchTop, left + swatchWidth, swatchBottom), 0.0f);
                if (auto* dc = host.GetDeviceContext())
                {
                    if (auto* brush = host.GetSolidBrush(swatches[i]))
                        dc->FillRectangle(swatch.outer, brush);
                    if (auto* border = host.GetSolidBrush(theme.highContrast ? theme.border : theme.buttonBorder))
                        dc->DrawRectangle(swatch.stroke.rect, border, swatch.widthDip);
                }
            }
            const auto textRect = D2D1::RectF(bounds.left + style.textOffsetXDip,
                                              swatchBottom + 1.0f + style.textOffsetYDip,
                                              bounds.right + style.textOffsetXDip,
                                              bounds.bottom + style.textOffsetYDip - 2.0f);
            drawContent(_text, textRect, FontRole::Small, style.text);
        }
        else
        {
            const float padX           = _multiline ? 12.0f : 0.0f;
            const float padY           = _multiline ? 8.0f : 0.0f;
            const D2D1_RECT_F textRect = D2D1::RectF(GetBounds().left + style.textOffsetXDip + padX,
                                                     GetBounds().top + style.textOffsetYDip + padY,
                                                     (std::max)(GetBounds().left + padX, GetBounds().right + style.textOffsetXDip - padX),
                                                     (std::max)(GetBounds().top + padY, GetBounds().bottom + style.textOffsetYDip - padY));
            drawDecoratedContent(textRect, _multiline);
        }
    }
}

bool Button::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const bool dropDownPoint = IsDropDownInvocationPoint(point);
    TraceButtonDiagnostics(L"dxui.button.mouse-down",
                           L"hwnd={:#x} text=\"{}\" variant={} point=({:.1f},{:.1f}) bounds={} hit={} rightButton={} enabled={} visible={} "
                           L"pressedBefore={} pressedDropDownBefore={} dropDownPoint={} hasClick={} hasDropDown={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           point.x,
                           point.y,
                           TraceRect(GetBounds()),
                           TraceRect(GetHitBounds()),
                           rightButton ? 1 : 0,
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0,
                           _pressed ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           dropDownPoint ? 1 : 0,
                           _onClick ? 1 : 0,
                           _onDropDownClick ? 1 : 0);
    if (! IsEnabled())
    {
        return false;
    }

    if (rightButton)
    {
        if (! FocusControlAndSurvive(host, *this, true))
        {
            return true;
        }
        return Control::OnContextMenu(host, false, point);
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    _pressed         = true;
    _pressedDropDown = dropDownPoint;
    SyncPressMotion();
    Invalidate(host);
    return true;
}

bool Button::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    const bool wasPressedBeforeReturn = _pressed;
    const bool hitBeforeReturn        = PointInRect(GetHitBounds(), point);
    TraceButtonDiagnostics(L"dxui.button.mouse-up-enter",
                           L"hwnd={:#x} text=\"{}\" variant={} point=({:.1f},{:.1f}) bounds={} hit={} rightButton={} enabled={} visible={} "
                           L"pressedBefore={} pressedDropDownBefore={} hasClick={} hasDropDown={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           point.x,
                           point.y,
                           TraceRect(GetBounds()),
                           hitBeforeReturn ? 1 : 0,
                           rightButton ? 1 : 0,
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0,
                           wasPressedBeforeReturn ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           _onClick ? 1 : 0,
                           _onDropDownClick ? 1 : 0);
    if (rightButton || ! IsEnabled())
    {
        return false;
    }

    const bool wasPressed     = _pressed;
    const bool hitButton      = PointInRect(GetHitBounds(), point);
    const bool invokeDropDown = _pressedDropDown && hitButton;
    const auto onClick        = _onClick;
    _pressed                  = false;
    _pressedDropDown          = false;
    SyncPressMotion();
    TraceButtonDiagnostics(L"dxui.button.mouse-up-dispatch",
                           L"hwnd={:#x} text=\"{}\" variant={} wasPressed={} hitButton={} invokeDropDown={} hasClick={} hasDropDown={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           wasPressed ? 1 : 0,
                           hitButton ? 1 : 0,
                           invokeDropDown ? 1 : 0,
                           onClick ? 1 : 0,
                           _onDropDownClick ? 1 : 0);
    if (wasPressed)
    {
        Invalidate(host);
        host.ReleaseMouseCapture();
    }
    if (wasPressed && invokeDropDown && InvokeDropDown(host))
    {
        return true;
    }
    if (wasPressed && hitButton && onClick)
    {
        (*onClick)();
    }
    return wasPressed;
}

bool Button::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    if (! IsEnabled())
    {
        return false;
    }

    // A press with Alt held is the system's or the application's (Alt+Space opens the window menu): never an invocation.
    if ((virtualKey == VK_SPACE || virtualKey == VK_RETURN) && ! ModifiersContainAlt(modifiers))
    {
        return Invoke(host, false);
    }
    // F4 opens the drop-down only while Alt is not held (Alt+F4 closes the window); Alt+Down opens it.
    if (((virtualKey == VK_F4 && ! ModifiersContainAlt(modifiers)) || (virtualKey == VK_DOWN && ModifiersContainAlt(modifiers))) && InvokeDropDown(host))
    {
        return true;
    }
    return false;
}

bool Button::OnMnemonic(ControlHost& host)
{
    return Invoke(host, true);
}

float Button::DebugGetHoverAnimationProgress() const noexcept
{
    return DebugMotionProgress(MotionField::Hover);
}

float Button::DebugGetFocusAnimationProgress() const noexcept
{
    return DebugMotionProgress(MotionField::Focus);
}

float Button::DebugGetDisclosureAnimationProgress() const noexcept
{
    return DebugMotionProgress(MotionField::Disclosure);
}

float Button::DebugMotionProgress(MotionField field) const noexcept
{
    // The progress the last Tick showed (the compatibility readers stored it so before W5.4); the start before any Tick.
    const auto index = static_cast<size_t>(field);
    if (! _motion)
        return ((_motionRest >> index) & 1u) ? 1.0f : 0.0f;
    const Detail::AnimatedFloat& value = _motion->fields[index];
    if (value.IsAtRest())
        return value.Target();
    return value.Sample((std::max)(_motion->tickedUs, value.Motion().StartUs())).value;
}

bool Button::DebugIsDisclosureAnimationActive() const noexcept
{
    return _motion && ! _motion->fields[static_cast<size_t>(MotionField::Disclosure)].IsAtRest();
}

bool Button::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // Every animated field of the family (W5.4) advances in one call, which repaints while any moved and asks for its next wake.
    if (! _motion)
        return false;
    _motion->tickedUs    = Detail::AnimationClockUs(nowTickMs);
    const auto landColor = [&](MotionField field) noexcept { Detail::LandColorsThatNeverMix(host.GetTheme(), _motion->fields[static_cast<size_t>(field)]); };
    landColor(MotionField::Hover);
    landColor(MotionField::Focus);
    landColor(MotionField::Press);
    if (CheckedFades())
        landColor(MotionField::Checked);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // Once every field has landed the block is released (W5.4): _motionRest holds each field's target.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void Button::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // The family's animated fields (W5.4): none loops; the motion settles when the last field lands.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
}

bool Button::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    const std::wstring_view tooltipText = GetTooltipText();
    if (! tooltipText.empty() && tooltipText == _text)
    {
        static_cast<void>(host.ClearTooltip());
        return false;
    }
    return Control::OnMouseMove(host, point, modifiers);
}

bool Button::OnMouseLeave(ControlHost& host)
{
    const bool handled = Control::OnMouseLeave(host);
    TraceButtonDiagnostics(L"dxui.button.mouse-leave",
                           L"hwnd={:#x} text=\"{}\" variant={} pressedBefore={} pressedDropDownBefore={} enabled={} visible={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           _pressed ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0);
    // A press a touch or pen contact's capture slot holds (W5.8) is kept too: the mouse's leave is not its end.
    if (_pressed && ! ControlCaptureAccess::HoldsAnyCapture(host, *this))
    {
        _pressed         = false;
        _pressedDropDown = false;
        SyncPressMotion();
        Invalidate(host);
    }
    static_cast<void>(host.ClearTooltip());
    return handled;
}

bool Button::IsPressed() const noexcept
{
    return _pressed || _dropDownOpen;
}

std::wstring_view Button::GetText() const noexcept
{
    return _text;
}

#if DXUI_ENABLE_DIAGNOSTICS
bool Button::DebugIsPressed() const noexcept
{
    return IsPressed();
}
uint64_t Button::DebugGetPreparedIconTextLayoutBuildCount() const noexcept
{
    return _debugPreparedIconTextLayoutBuildCount;
}
uint64_t Button::DebugGetPreparedIconTextLayoutAttemptCount() const noexcept
{
    return _debugPreparedIconTextLayoutAttemptCount;
}
uint64_t Button::DebugGetPreparedIconTextLayoutFactoryLookupCount() const noexcept
{
    return _debugPreparedIconTextLayoutFactoryLookupCount;
}
uint64_t Button::DebugGetPreparedIconTextLayoutPaintCount() const noexcept
{
    return _debugPreparedIconTextLayoutPaintCount;
}
void Button::DebugFailNextPreparedIconTextLayoutForTest() noexcept
{
    _debugFailNextPreparedIconTextLayout = true;
    RequestVisualContentPreparation();
}
void Button::DebugSetPreparedIconTextLayoutDisabledForTest(bool disabled) noexcept
{
    _debugDisablePreparedIconTextLayout = disabled;
    RequestInvalidate();
}
#endif

void Button::SetPressed(bool pressed) noexcept
{
    _pressed = pressed;
    SyncPressMotion();
}

void Button::SetPressedVisual(bool pressed) noexcept
{
    // The pressed look an application drives itself (SetPressed is the press gesture's own store, which repaints with it).
    if (Assign(_pressed, pressed, Affects::Paint))
        SyncPressMotion();
}

void Button::OnCaptureLost(ControlHost& host)
{
    TraceButtonDiagnostics(L"dxui.button.capture-lost",
                           L"hwnd={:#x} text=\"{}\" variant={} pressedBefore={} pressedDropDownBefore={} enabled={} visible={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           _pressed ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0);
    if (_pressed)
    {
        _pressed         = false;
        _pressedDropDown = false;
        SyncPressMotion();
        Invalidate(host);
    }
    static_cast<void>(host.ClearTooltip());
}

bool Button::IsDropDownInvocationPoint(D2D1_POINT_2F point) const noexcept
{
    if (! _onDropDownClick)
    {
        return false;
    }

    const D2D1_RECT_F bounds = GetBounds();
    if (_variant == ButtonVariant::DropDown || _variant == ButtonVariant::Selector)
    {
        return PointInRect(bounds, point);
    }
    if (_variant != ButtonVariant::Split)
    {
        return false;
    }

    const float dividerX = bounds.right - _splitDropDownWidthDip;
    return point.x >= dividerX && PointInRect(bounds, point);
}

bool Button::InvokeDropDown(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    TraceButtonDiagnostics(L"dxui.button.dropdown-invoke",
                           L"hwnd={:#x} text=\"{}\" variant={} enabled={} visible={} hasDropDown={} pressedBefore={} pressedDropDownBefore={} openBefore={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           IsEnabled() ? 1 : 0,
                           IsVisible() ? 1 : 0,
                           _onDropDownClick ? 1 : 0,
                           _pressed ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           _dropDownOpen ? 1 : 0);
    if (! IsEnabled() || ! IsVisible() || ! _onDropDownClick)
    {
        return false;
    }

    _pressed      = true;
    _dropDownOpen = true;
    SyncPressMotion();
    Invalidate(host);
    const auto onDropDownClick        = _onDropDownClick;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    (*onDropDownClick)();
    if (lifetime.expired())
    {
        return true;
    }
    TraceButtonDiagnostics(L"dxui.button.dropdown-return",
                           L"hwnd={:#x} text=\"{}\" variant={} pressed={} pressedDropDown={} open={}",
                           reinterpret_cast<uintptr_t>(host.GetHwnd()),
                           TraceLimitedText(_text),
                           TraceButtonVariantName(_variant),
                           _pressed ? 1 : 0,
                           _pressedDropDown ? 1 : 0,
                           _dropDownOpen ? 1 : 0);
    _dropDownOpen    = false;
    _pressed         = false;
    _pressedDropDown = false;
    SyncPressMotion();
    Invalidate(host);
    return true;
}

void Button::OnFocusChanged(ControlHost& host, bool focused)
{
    Control::OnFocusChanged(host, focused);
    // The focus wash and ring (W5.4: spring.micro); a hidden or disabled button takes its state at once.
    MoveMotion(MotionField::Focus, focused, Affects::Paint);
}

void Button::OnHoverChanged(ControlHost& host, bool hovered)
{
    Control::OnHoverChanged(host, hovered);
    MoveMotion(MotionField::Hover, hovered, Affects::Paint);
}

void Button::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps ticking on a disabled button (W5.4): its fields land on their targets; its next tick frees the block.
    if (! enabled)
    {
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        Detail::ReleaseMotionAtNextTick(*this, _motion);
    }
}

float Button::ResolveHoverAnimationProgress(const ControlHost& host) const noexcept
{
    return Detail::ClampProgress(MotionProgress(host, MotionField::Hover));
}

float Button::ResolveFocusAnimationProgress(const ControlHost& host) const noexcept
{
    return Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
}

Toggle::Toggle(std::wstring text) : Button(std::move(text))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Toggle);
}

void Toggle::SetChecked(bool checked) noexcept
{
    // The knob, track and knob colors move with the checked progress (W5.4: spring.control; under MotionMode::Reduce the colors
    // alone, on spring.micro).
    Assign(_checked, checked, Affects::Paint | Affects::SemanticState, [this]() noexcept { SyncCheckedMotion(); });
}

void Toggle::SyncCheckedMotion() noexcept
{
    if (auto* const checkbox = dynamic_cast<Checkbox*>(this))
        checkbox->SyncIndicatorMotion();
    else
        MoveMotion(MotionField::Checked, _checked, Affects::None);
}

bool Toggle::IsChecked() const noexcept
{
    return _checked;
}

void Toggle::SetStateLabels(std::wstring uncheckedText, std::wstring checkedText)
{
    // Unchanged labels (an application that sets them on every refresh) relay out nothing. A toggle without text is named by
    // the label of its state.
    Assign(std::tie(_uncheckedText, _checkedText),
           std::tuple<std::wstring, std::wstring>(std::move(uncheckedText), std::move(checkedText)),
           Affects::Layout | Affects::Paint | Affects::SemanticName);
}

std::wstring_view Toggle::GetActiveStateLabel() const noexcept
{
    return _checked ? std::wstring_view(_checkedText) : std::wstring_view(_uncheckedText);
}

std::wstring_view Toggle::GetDisplayedText() const noexcept
{
    const std::wstring_view text = GetText();
    if (! text.empty())
    {
        return text;
    }

    return GetActiveStateLabel();
}

void Toggle::SetOnToggled(std::function<void(bool)> onToggled)
{
    ReplaceControlCallback(_onToggled, std::move(onToggled));
}

ToggleLayoutMetrics Toggle::GetLayoutMetrics() const noexcept
{
    return BuildToggleLayoutMetrics(GetBounds(), IsChecked(), GetDisplayedText().empty());
}

void Toggle::Paint(ControlHost& host) const
{
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const FlowDirection flowDirection = GetFlowDirection();
    const float hoverProgress         = ResolveHoverAnimationProgress(host);
    const float focusProgress         = ResolveFocusAnimationProgress(host);
    const float pressProgress         = MotionProgress(host, MotionField::Press);
    // The checked colors; the knob's place is CheckedPlaceProgress.
    const float checkedProgress =
        Detail::PaintedColorProgress(host.GetTheme(), MotionProgress(host, MotionField::Checked), MotionRestProgress(MotionField::Checked));
    const bool focusShown = HasFocus() || focusProgress > 0.0f;
    // The press wash and the checked track and knob colors (W5.4): the style at both ends of each, mixed by its progress.
    // Each color in the space of its ends at rest (hover and focus at their targets: one space per motion, W5.4).
    const auto resolveWith = [&](float hoverAt, float focusAt)
    {
        return [&, hoverAt, focusAt](bool pressed, bool checked)
        {
            return ResolveToggleVisualStyle(
                host.GetTheme(), IsEnabled(), IsHovered(), pressed, focusShown, host.IsKeyboardFocusVisible(), checked, hoverAt, focusAt);
        };
    };
    const float hoverRest = MotionRestProgress(MotionField::Hover);
    const float focusRest = MotionRestProgress(MotionField::Focus);
    const auto resolveAt  = [&](float hover, float focus)
    {
        return Detail::ResolveMixed(resolveWith(hover, focus),
                                    resolveWith(hoverRest, focusRest),
                                    Detail::MixToggleStyleFromRest,
                                    pressProgress,
                                    MotionRestProgress(MotionField::Press),
                                    checkedProgress);
    };
    ToggleVisualStyle style = resolveAt(hoverProgress, focusProgress);
    if (IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(focusProgress))
        Detail::NoteMovingStyle(style, resolveAt(MotionRestProgress(MotionField::Hover), MotionRestProgress(MotionField::Focus)));
    // Knob diameter by state, 12 rest, 14 hover, 10 pressed (spec §3.5), continuous with the hover and press progress (W5.4).
    // A size is a movement: where the policy refuses movements it is at its end (the rule at Button::Paint's text offset).
    bool resized = false; // the hover progress shows in the size only while the press is short of its end
    if (IsEnabled())
    {
        const bool sizeMoves  = Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial);
        const float hoverSize = sizeMoves ? hoverProgress : MotionRestProgress(MotionField::Hover);
        const float pressSize = sizeMoves ? pressProgress : MotionRestProgress(MotionField::Press);
        style.knobDiameter    = std::lerp(12.0f + 2.0f * hoverSize, 10.0f, Detail::ClampProgress(pressSize));
        resized =
            Detail::ClampProgress(pressSize) != MotionRestProgress(MotionField::Press) || (hoverSize != hoverRest && Detail::ClampProgress(pressSize) < 1.0f);
    }
    const ToggleLayoutMetrics metrics = GetLayoutMetrics();
    if (style.showRowFill)
    {
        DrawRoundedRect(host, metrics.backgroundRect, style.rowFill, style.rowFill, metrics.compactSwitchOnly ? 7.0f : 8.0f);
    }
    if (style.showFocus && metrics.focusRect.right > metrics.focusRect.left && metrics.focusRect.bottom > metrics.focusRect.top)
    {
        PaintFocusRing(host, metrics.backgroundRect, metrics.compactSwitchOnly ? 7.0f : 8.0f, focusProgress);
    }

    DrawRoundedRect(host, metrics.trackRect, style.trackFill, style.trackBorder, kToggleTrackHeightDip * 0.5f);
    // The knob slides between its unchecked and checked places with the checked progress, its trace of overshoot included; it is
    // at its end where the checked change is a fade of the colors alone.
    const float knobRadius    = style.knobDiameter * 0.5f;
    const D2D1_RECT_F knobOff = BuildToggleLayoutMetrics(GetBounds(), false, GetDisplayedText().empty()).knobRect;
    const D2D1_RECT_F knobOn  = BuildToggleLayoutMetrics(GetBounds(), true, GetDisplayedText().empty()).knobRect;
    const float knobPlace     = CheckedPlaceProgress(host);
    const float knobCenterX   = std::lerp((knobOff.left + knobOff.right) * 0.5f, (knobOn.left + knobOn.right) * 0.5f, knobPlace);
    Detail::NoteMotionOffsetPaint(knobPlace != MotionRestProgress(MotionField::Checked) || resized);
    const D2D1_ELLIPSE ellipse = D2D1::Ellipse(D2D1::Point2F(knobCenterX, (metrics.knobRect.top + metrics.knobRect.bottom) * 0.5f), knobRadius, knobRadius);
    FillEllipseWithColor(host, ellipse, style.knobFill);
    DrawEllipseWithColor(host, ellipse, style.knobBorder, 1.0f);

    if (! metrics.compactSwitchOnly)
    {
        const bool stateOnlyLabel = GetText().empty() && ! GetActiveStateLabel().empty();
        DrawTextWithMnemonic(host,
                             GetDisplayedText(),
                             metrics.textRect,
                             FontRole::Body,
                             style.text,
                             GetMnemonic(),
                             stateOnlyLabel ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING,
                             DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                             false,
                             flowDirection);
    }
}

bool Toggle::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (rightButton || ! IsEnabled())
    {
        return false;
    }

    const bool wasPressed = IsPressed();
    SetPressed(false);
    const bool activate = wasPressed && PointInRect(GetHitBounds(), point);
    if (! activate)
    {
        Invalidate(host);
        return wasPressed;
    }

    ApplyCheckedState(host, ! _checked, true);
    return true;
}

bool Toggle::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // A press with Alt held is the system's or the application's (Alt+Space opens the window menu, Alt+Left is an application's
    // "back"): the Toggle changes nothing for it. Button::OnKeyDown keeps the drop-down keys.
    if (ModifiersContainAlt(modifiers))
    {
        return Button::OnKeyDown(host, virtualKey, modifiers);
    }
    if (virtualKey == VK_LEFT)
    {
        ApplyCheckedState(host, false, true);
        return true;
    }
    if (virtualKey == VK_RIGHT)
    {
        ApplyCheckedState(host, true, true);
        return true;
    }
    if (virtualKey == VK_SPACE || virtualKey == VK_RETURN)
    {
        ApplyCheckedState(host, ! _checked, true);
        return true;
    }
    return Button::OnKeyDown(host, virtualKey, modifiers);
}

bool Toggle::OnMnemonic(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    if (! IsEnabled() || ! IsVisible())
    {
        return false;
    }

    if (FocusControlAndSurvive(host, *this, true))
    {
        ApplyCheckedState(host, ! _checked, true);
    }
    return true;
}

void Toggle::ApplyCheckedState(ControlHost& host, bool checked, bool notify)
{
    const Failure::Scope outerFailureScope;
    if (_checked == checked)
    {
        return;
    }

    _checked = checked;
    SyncCheckedMotion();
    Invalidate(host);
    if (notify)
    {
        const auto onToggled = _onToggled;
        if (onToggled)
        {
            (*onToggled)(_checked);
        }
    }
}

Checkbox::Checkbox(std::wstring text) : Toggle(std::move(text))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Checkbox);
}

bool Checkbox::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const bool willToggle = ! rightButton && IsEnabled() && IsPressed() && PointInRect(GetHitBounds(), point);
    if (! willToggle)
        return Toggle::OnMouseUp(host, point, rightButton, modifiers);
    // The indicator's fields move once the checked state is applied too (SyncIndicatorMotion): a toggle of an indeterminate box
    // keeps its fill and moves the dash and the mark only.
    _indeterminate                    = false;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*this);
    const bool handled                = Toggle::OnMouseUp(host, point, rightButton, modifiers);
    if (! lifetime.expired())
        SyncIndicatorMotion();
    return handled;
}

void Checkbox::SyncIndicatorMotion() noexcept
{
    // Each field's target is the final visual quantity it draws (W5.4); Paint reads each field alone. Each motion start's wake
    // can run the application's code, which may destroy the checkbox (W5.4 fixes 2, M1).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    MoveMotion(MotionField::Indeterminate, _indeterminate, Affects::None);
    if (lifetime.expired())
        return;
    MoveMotion(MotionField::Checked, IsChecked() || _indeterminate, Affects::None);
    if (lifetime.expired())
        return;
    MoveMotion(MotionField::Mark, IsChecked() && ! _indeterminate, Affects::None);
}

bool Checkbox::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    if (virtualKey == VK_RETURN)
    {
        return false;
    }

    // With Alt held the key is not the Checkbox's (Toggle::OnKeyDown leaves it): the indeterminate mark stays.
    if (ModifiersContainAlt(modifiers) || (virtualKey != VK_SPACE && virtualKey != VK_LEFT && virtualKey != VK_RIGHT))
        return Toggle::OnKeyDown(host, virtualKey, modifiers);

    // As a click (OnMouseUp): the indicator's fields move with the checked state the key applies.
    const bool wasIndeterminate = _indeterminate;
    _indeterminate              = false;
    if (wasIndeterminate)
    {
        Invalidate(host);
    }
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*this);
    const bool handled                = Toggle::OnKeyDown(host, virtualKey, modifiers);
    if (! lifetime.expired())
        SyncIndicatorMotion();
    return handled;
}

bool Checkbox::OnMnemonic(ControlHost& host)
{
    if (! IsEnabled() || ! IsVisible())
    {
        return false;
    }

    // As a click (OnMouseUp): the indicator's fields move with the checked state the mnemonic applies.
    _indeterminate                    = false;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*this);
    const bool handled                = Toggle::OnMnemonic(host);
    if (! lifetime.expired())
        SyncIndicatorMotion();
    return handled;
}

void Checkbox::SetIndeterminate(bool indeterminate) noexcept
{
    // UI Automation reads the third toggle state, as SetChecked publishes the other two.
    Assign(_indeterminate, indeterminate, Affects::Paint | Affects::SemanticState, [this]() noexcept { SyncIndicatorMotion(); });
}

bool Checkbox::IsIndeterminate() const noexcept
{
    return _indeterminate;
}

void Checkbox::Paint(ControlHost& host) const
{
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const bool rightToLeft    = IsRightToLeft();
    const float hoverProgress = ResolveHoverAnimationProgress(host);
    const float focusProgress = ResolveFocusAnimationProgress(host);
    // Each field draws its own quantity (W5.4): the fill (checked or indeterminate), the dash, the mark (checked and not
    // indeterminate); none is combined with another.
    // The box's colors; the mark and the dash are drawn by their own progress.
    const float fillProgress =
        Detail::PaintedColorProgress(host.GetTheme(), MotionProgress(host, MotionField::Checked), MotionRestProgress(MotionField::Checked));
    const float dashProgress  = MotionProgress(host, MotionField::Indeterminate);
    const float markProgress  = MotionProgress(host, MotionField::Mark);
    const float pressProgress = MotionProgress(host, MotionField::Press);
    const bool focusShown     = HasFocus() || focusProgress > 0.0f;
    // Each color in the space of its ends at rest (hover and focus at their targets: one space per motion, W5.4).
    const auto resolveWith = [&](float hoverAt, float focusAt)
    {
        return [&, hoverAt, focusAt](bool pressed, bool checked)
        {
            return ResolveCheckboxVisualStyle(
                host.GetTheme(), IsEnabled(), IsHovered(), pressed, focusShown, host.IsKeyboardFocusVisible(), checked, hoverAt, focusAt);
        };
    };
    const float hoverRest = MotionRestProgress(MotionField::Hover);
    const float focusRest = MotionRestProgress(MotionField::Focus);
    const auto resolveAt  = [&](float hover, float focus)
    {
        return Detail::ResolveMixed(resolveWith(hover, focus),
                                    resolveWith(hoverRest, focusRest),
                                    Detail::MixCheckboxStyleFromRest,
                                    pressProgress,
                                    MotionRestProgress(MotionField::Press),
                                    fillProgress);
    };
    CheckboxVisualStyle style = resolveAt(hoverProgress, focusProgress);
    // A mark or a dash that appears with a fade of the checked colors, at its place from the first frame, is new ink, not a color
    // that changes in place: it has its final color, and the colors of the box fade. (Mixed from the unchecked look, a dark mark
    // on a light box became a light one on the accent and nearly vanished half way.)
    if (CheckedFades() && MotionRestProgress(MotionField::Checked) >= 0.5f)
        style.check = resolveWith(hoverRest, focusRest)(false, true).check;
    if (IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(focusProgress))
        Detail::NoteMovingStyle(style, resolveAt(MotionRestProgress(MotionField::Hover), MotionRestProgress(MotionField::Focus)));

    const D2D1_RECT_F bounds      = GetBounds();
    const D2D1_RECT_F contentRect = D2D1::RectF(bounds.left + 1.0f, bounds.top + 1.0f, bounds.right - 1.0f, bounds.bottom - 1.0f);
    if (style.showHoverFill)
    {
        DrawRoundedRect(host, contentRect, style.hoverFill, style.hoverFill, 4.0f);
    }
    if (style.showFocus)
    {
        PaintFocusRing(host, contentRect, 4.0f, focusProgress);
    }

    const float indicatorSize   = 16.0f;
    const float indicatorTop    = contentRect.top + ((contentRect.bottom - contentRect.top - indicatorSize) * 0.5f);
    const float indicatorLeft   = rightToLeft ? (contentRect.right - 6.0f - indicatorSize) : (contentRect.left + 6.0f);
    const D2D1_RECT_F indicator = D2D1::RectF(indicatorLeft, indicatorTop, indicatorLeft + indicatorSize, indicatorTop + indicatorSize);
    DrawRoundedRect(host, indicator, style.indicatorFill, style.indicatorBorder, 4.0f);

    if (dashProgress > 0.0f)
    {
        // Horizontal dash (spec §3.6) — 1.5 DIP stroke, centered in indicator; it grows from the centre with its progress (W5.4).
        const float centerY   = (indicator.top + indicator.bottom) * 0.5f;
        const float centerX   = (indicator.left + indicator.right) * 0.5f;
        const float dashInset = 4.0f;
        Detail::NoteMotionOffsetPaint(dashProgress < 1.0f);
        const float halfLength = (indicatorSize * 0.5f - dashInset) * dashProgress;
        const D2D1_POINT_2F p0 = D2D1::Point2F(dashProgress >= 1.0f ? indicator.left + dashInset : centerX - halfLength, centerY);
        const D2D1_POINT_2F p1 = D2D1::Point2F(dashProgress >= 1.0f ? indicator.right - dashInset : centerX + halfLength, centerY);
        DrawLineWithColor(host, p0, p1, style.check, 1.5f);
    }
    if (markProgress > 0.0f)
    {
        const D2D1_RECT_F checkRect       = InflateRect(indicator, -1.0f, -1.0f);
        ID2D1DeviceContext* const context = host.GetDeviceContext();
        if (markProgress == 1.0f || ! context)
        {
            DrawCenteredText(host, GetCheckboxCheckGlyph(host), checkRect, GetCheckboxCheckFontRole(host), style.check);
        }
        else
        {
            // The mark in flight (W5.4): revealed from the leading edge and grown from the indicator's centre by its progress,
            // inside the control's own paint (a part of the control, not a W5.3 effect of the whole control).
            D2D1_MATRIX_3X2_F saved{};
            context->GetTransform(&saved);
            const float scale = 0.5f + 0.5f * markProgress;
            Detail::NoteMotionOffsetPaint(true);
            const D2D1_POINT_2F center((checkRect.left + checkRect.right) * 0.5f, (checkRect.top + checkRect.bottom) * 0.5f);
            context->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale, center) * saved);
            const float revealed     = (checkRect.right - checkRect.left) * Detail::ClampProgress(markProgress);
            const D2D1_RECT_F reveal = rightToLeft ? D2D1::RectF(checkRect.right - revealed, checkRect.top, checkRect.right, checkRect.bottom)
                                                   : D2D1::RectF(checkRect.left, checkRect.top, checkRect.left + revealed, checkRect.bottom);
            context->PushAxisAlignedClip(reveal, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            DrawCenteredText(host, GetCheckboxCheckGlyph(host), checkRect, GetCheckboxCheckFontRole(host), style.check);
            context->PopAxisAlignedClip();
            context->SetTransform(saved);
        }
    }

    DrawTextWithMnemonic(host,
                         GetText(),
                         rightToLeft ? D2D1::RectF(contentRect.left + 4.0f, contentRect.top + 2.0f, indicator.left - 8.0f, contentRect.bottom - 2.0f)
                                     : D2D1::RectF(indicator.right + 8.0f, contentRect.top + 2.0f, contentRect.right - 4.0f, contentRect.bottom - 2.0f),
                         FontRole::Body,
                         style.text,
                         GetMnemonic(),
                         // The text format reads in the flow's direction, so leading hugs the indicator on either side.
                         DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         IsMultiline(),
                         GetFlowDirection());
}

// --- RadioButton ---

RadioButton::RadioButton(std::wstring text) : Button(std::move(text))
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::RadioButton);
}

bool RadioButton::AssignChecked(bool checked) noexcept
{
    if (_checked == checked)
    {
        return false;
    }
    _checked = checked;
    // The motion start's wake can run the application's code, which may destroy the button (W5.4 fixes 2, M1).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    MoveMotion(MotionField::Checked, checked, Affects::None);
    if (! lifetime.expired())
        RequestInvalidate();
    return true;
}

void RadioButton::SetChecked(bool checked) noexcept
{
    // Published as a toggle's state is, so UI Automation reports the choice whoever made it.
    if (AssignChecked(checked))
    {
        if (ControlHost* const host = GetHost())
        {
            RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
        }
    }
}

bool RadioButton::IsChecked() const noexcept
{
    return _checked;
}

void RadioButton::SetOnSelected(std::function<void()> onSelected)
{
    ReplaceControlCallback(_onSelected, std::move(onSelected));
}

void RadioButton::SetGroup(RadioButtons* group) noexcept
{
    // A destroyed group is no group: a new one at the same address is a change.
    if (_groupLifetime.expired())
        _group = nullptr;
    Assign(_group, group, Affects::None, [this, group]() noexcept { _groupLifetime = group ? GetControlLifetimeToken(*group) : std::weak_ptr<int>{}; });
}

void RadioButton::Paint(ControlHost& host) const
{
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes (W2.8).
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const bool rightToLeft    = IsRightToLeft();
    const float hoverProgress = ResolveHoverAnimationProgress(host);
    const float focusProgress = ResolveFocusAnimationProgress(host);
    // The checked colors; the dot's growth is CheckedPlaceProgress.
    const float checkedProgress =
        Detail::PaintedColorProgress(host.GetTheme(), MotionProgress(host, MotionField::Checked), MotionRestProgress(MotionField::Checked));
    const float pressProgress = MotionProgress(host, MotionField::Press);
    const bool focusShown     = HasFocus() || focusProgress > 0.0f;
    // Each color in the space of its ends at rest (hover and focus at their targets: one space per motion, W5.4).
    const auto resolveWith = [&](float hoverAt, float focusAt)
    {
        return [&, hoverAt, focusAt](bool pressed, bool checked)
        {
            return ResolveRadioButtonVisualStyle(
                host.GetTheme(), IsEnabled(), IsHovered(), pressed, focusShown, host.IsKeyboardFocusVisible(), checked, hoverAt, focusAt);
        };
    };
    const float hoverRest = MotionRestProgress(MotionField::Hover);
    const float focusRest = MotionRestProgress(MotionField::Focus);
    const auto resolveAt  = [&](float hover, float focus)
    {
        return Detail::ResolveMixed(resolveWith(hover, focus),
                                    resolveWith(hoverRest, focusRest),
                                    Detail::MixRadioButtonStyleFromRest,
                                    pressProgress,
                                    MotionRestProgress(MotionField::Press),
                                    checkedProgress);
    };
    RadioButtonVisualStyle style = resolveAt(hoverProgress, focusProgress);
    // The dot's size is a movement: where the policy refuses movements it is at its end (the rule at Button::Paint's text
    // offset), and so it is while the checked change is a fade of the colors alone.
    const float dotPlace = CheckedPlaceProgress(host);
    const bool reduced   = ! Detail::HostMotionPolicy(host).Allows(MotionClass::Spatial);
    if ((reduced && (IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(pressProgress))) || CheckedFades())
    {
        const auto sized      = resolveWith(reduced ? hoverRest : hoverProgress, focusRest);
        const float pressSize = reduced ? MotionRestProgress(MotionField::Press) : Detail::ClampProgress(pressProgress);
        // Of the look the change goes to: half way of a dot that still grows, the size of the look it leaves is the smaller one.
        const bool dotShown  = MotionRestProgress(MotionField::Checked) >= 0.5f;
        style.dotDiameterDip = std::lerp(sized(false, dotShown).dotDiameterDip, sized(true, dotShown).dotDiameterDip, pressSize);
        // A dot that appears so is new ink: it has its final color, as the Checkbox's mark.
        if (dotShown && CheckedFades())
            style.dotFill = sized(false, true).dotFill;
    }
    if (IsColorTransitionProgress(hoverProgress) || IsColorTransitionProgress(focusProgress))
        Detail::NoteMovingStyle(style, resolveAt(MotionRestProgress(MotionField::Hover), MotionRestProgress(MotionField::Focus)));

    const D2D1_RECT_F bounds      = GetBounds();
    const D2D1_RECT_F contentRect = D2D1::RectF(bounds.left + 1.0f, bounds.top + 1.0f, bounds.right - 1.0f, bounds.bottom - 1.0f);
    if (style.showHoverFill)
    {
        DrawRoundedRect(host, contentRect, style.hoverFill, style.hoverFill, 4.0f);
    }
    if (style.showFocus)
    {
        PaintFocusRing(host, contentRect, 4.0f, focusProgress);
    }

    // 20 DIP outer circle (spec §3.3)
    constexpr float circleSize   = 20.0f;
    const float circleTop        = contentRect.top + ((contentRect.bottom - contentRect.top - circleSize) * 0.5f);
    const float circleCenterX    = rightToLeft ? (contentRect.right - 6.0f - (circleSize * 0.5f)) : (contentRect.left + 6.0f + circleSize * 0.5f);
    const float circleCenterY    = circleTop + circleSize * 0.5f;
    const D2D1_ELLIPSE outerRing = D2D1::Ellipse(D2D1::Point2F(circleCenterX, circleCenterY), circleSize * 0.5f, circleSize * 0.5f);

    FillEllipseWithColor(host, outerRing, style.circleFill);
    DrawEllipseWithColor(host, outerRing, style.circleBorder, 1.0f);

    if (dotPlace > 0.0f)
    {
        // The dot grows with the checked progress (W5.4: spring.control, its trace of overshoot included).
        const float dotRadius = style.dotDiameterDip * 0.5f * dotPlace;
        const float pressRest = MotionRestProgress(MotionField::Press);
        // Its size once every wash in flight has landed. The resolver sets no size for the unselected look: the style's own default.
        const bool restChecked      = MotionRestProgress(MotionField::Checked) >= 0.5f;
        const float restDiameterDip = restChecked ? RadioButtonDotDiameterDip(pressRest >= 0.5f, hoverRest) : RadioButtonVisualStyle{}.dotDiameterDip;
        const bool resized          = (hoverProgress != hoverRest || pressProgress != pressRest) && std::fabs(style.dotDiameterDip - restDiameterDip) > 0.001f;
        Detail::NoteMotionOffsetPaint(dotPlace != 1.0f || resized);
        const D2D1_ELLIPSE innerDot = D2D1::Ellipse(D2D1::Point2F(circleCenterX, circleCenterY), dotRadius, dotRadius);
        // The unselected look has no dot color: where colors never mix, a dot that shrinks away is ink, as the Checkbox's mark.
        const bool leavingInk = Detail::ColorsNeverMix(host.GetTheme()) && MotionRestProgress(MotionField::Checked) < 0.5f;
        FillEllipseWithColor(host, innerDot, leavingInk ? style.text : style.dotFill);
    }

    DrawTextWithMnemonic(
        host,
        GetText(),
        rightToLeft ? D2D1::RectF(contentRect.left + 4.0f, contentRect.top + 2.0f, circleCenterX - (circleSize * 0.5f) - 8.0f, contentRect.bottom - 2.0f)
                    : D2D1::RectF(contentRect.left + 6.0f + circleSize + 8.0f, contentRect.top + 2.0f, contentRect.right - 4.0f, contentRect.bottom - 2.0f),
        FontRole::Body,
        style.text,
        GetMnemonic(),
        // The text format reads in the flow's direction, so leading hugs the circle on either side.
        DWRITE_TEXT_ALIGNMENT_LEADING,
        DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
        false,
        GetFlowDirection());
}

bool RadioButton::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (rightButton || ! IsEnabled())
    {
        return false;
    }

    const bool wasPressed = IsPressed();
    SetPressed(false);
    const bool activate = wasPressed && PointInRect(GetHitBounds(), point);
    if (! activate)
    {
        Invalidate(host);
        return wasPressed;
    }

    SelectSelf(host);
    return true;
}

bool RadioButton::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    // A press with Alt held is the system's or the application's: never a selection.
    if ((virtualKey == VK_SPACE || virtualKey == VK_RETURN) && ! ModifiersContainAlt(modifiers))
    {
        SelectSelf(host);
        return true;
    }
    return Button::OnKeyDown(host, virtualKey, modifiers);
}

bool RadioButton::OnMnemonic(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    if (! IsEnabled() || ! IsVisible())
    {
        return false;
    }

    if (FocusControlAndSurvive(host, *this, true))
    {
        SelectSelf(host);
    }
    return true;
}

void RadioButton::SelectSelf(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    if (! _checked)
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        const auto onSelected                 = _onSelected;
        if (_group && ! _groupLifetime.expired() && GetParent() == _group)
        {
            _group->SelectItem(this);
        }
        else
        {
            _group = nullptr;
            _groupLifetime.reset();
            SetChecked(true);
            if (selfLifetime.expired())
            {
                return;
            }
            Invalidate(host);
        }
        if (selfLifetime.expired())
        {
            return;
        }
        if (onSelected)
        {
            (*onSelected)();
        }
    }
}

// --- RadioButtons group ---

RadioButton* RadioButtons::AddItem(std::wstring text)
{
    auto* item = AddChild<RadioButton>(std::move(text));
    if (item)
        item->SetGroup(this);
    return item;
}

void RadioButtons::SetSelectedIndex(int index) noexcept
{
    const auto children = GetChildren();
    const int count     = static_cast<int>(children.size());
    _selectedIndex      = index >= 0 && index < count ? index : -1;
    // Every item's state first and one publication after: publishing can run application code, which must not meet the
    // group half changed nor change its children under this loop.
    bool changed = false;
    for (int i = 0; i < count; ++i)
    {
        if (auto* rb = dynamic_cast<RadioButton*>(children[static_cast<size_t>(i)].get()))
        {
            changed = rb->AssignChecked(i == _selectedIndex) || changed;
        }
    }
    if (ControlHost* const host = changed ? GetHost() : nullptr)
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

size_t RadioButtons::CompactChildren() noexcept
{
    const auto before = GetChildren();
    const Control* const was =
        _selectedIndex >= 0 && static_cast<size_t>(_selectedIndex) < before.size() ? before[static_cast<size_t>(_selectedIndex)].get() : nullptr;
    const bool hadSelection           = _selectedIndex >= 0;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const size_t removed              = Panel::CompactChildren();
    if (removed == 0u || lifetime.expired() || ! hadSelection)
        return removed;
    _selectedIndex   = -1;
    const auto after = GetChildren();
    for (size_t index = 0u; was && index < after.size(); ++index)
    {
        if (after[index].get() == was)
        {
            _selectedIndex = static_cast<int>(index);
            break;
        }
    }
    return removed;
}

int RadioButtons::GetSelectedIndex() const noexcept
{
    return _selectedIndex;
}

void RadioButtons::SetOnSelectionChanged(std::function<void(int)> onSelectionChanged)
{
    ReplaceControlCallback(_onSelectionChanged, std::move(onSelectionChanged));
}

void RadioButtons::SetHeader(std::wstring text)
{
    const Failure::Scope outerFailureScope;
    Assign(_header, std::move(text), Affects::Paint | Affects::SemanticName);
}

void RadioButtons::SelectItem(RadioButton* item)
{
    const Failure::Scope outerFailureScope;
    const auto children = GetChildren();
    const int count     = static_cast<int>(children.size());
    bool changed        = false;
    for (int i = 0; i < count; ++i)
    {
        Control* const child = children[static_cast<size_t>(i)].get();
        if (child == item)
        {
            _selectedIndex = i;
        }
        if (auto* rb = dynamic_cast<RadioButton*>(child))
        {
            changed = rb->AssignChecked(rb == item) || changed;
        }
    }
    // One publication for the whole change, before the application hears of it.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (ControlHost* const host = changed ? GetHost() : nullptr)
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
    if (lifetime.expired())
    {
        return;
    }
    const auto onSelectionChanged = _onSelectionChanged;
    if (onSelectionChanged)
    {
        (*onSelectionChanged)(_selectedIndex);
    }
}

void RadioButtons::Paint(ControlHost& host) const
{
    if (! _header.empty())
    {
        const D2D1_RECT_F bounds = GetBounds();
        DrawCenteredText(
            host, _header, D2D1::RectF(bounds.left + 4.0f, bounds.top, bounds.right - 4.0f, bounds.top + 20.0f), FontRole::BodyStrong, host.GetTheme().text);
    }
    Panel::Paint(host);
}

// --- ProgressBar ---

namespace
{
// One indeterminate sweep (spec §3.8) is the curve.loop token (W5.4). Reduced motion rests the segment at the phase that
// centers it.
constexpr float kReducedMotionIndeterminatePhase = 0.5f;

struct ProgressTrack
{
    D2D1_RECT_F rect{};
    float height = 0.0f;
};

[[nodiscard]] ProgressTrack ComputeProgressTrack(const D2D1_RECT_F& bounds, bool indeterminate, float trackHeightDip) noexcept
{
    // Track: 2 DIP rest, 4 DIP indeterminate (spec §3.8)
    const float availableHeight    = std::max(0.0f, bounds.bottom - bounds.top);
    const float defaultTrackHeight = indeterminate ? 4.0f : 2.0f;
    const float trackHeight        = std::min(availableHeight, trackHeightDip > 0.0f ? trackHeightDip : defaultTrackHeight);
    const float trackTop           = bounds.top + ((bounds.bottom - bounds.top - trackHeight) * 0.5f);
    return ProgressTrack{D2D1::RectF(bounds.left, trackTop, bounds.right, trackTop + trackHeight), trackHeight};
}

[[nodiscard]] float ResolveIndeterminatePhase(const MotionPolicy& policy, float animationPhase) noexcept
{
    return policy.Allows(MotionClass::Loop) ? animationPhase : kReducedMotionIndeterminatePhase;
}

[[nodiscard]] D2D1_RECT_F ComputeIndeterminateSegmentRect(const D2D1_RECT_F& track, float phase) noexcept
{
    // 40% segment across the track (spec §3.8). Phase 0..1 moves it from off-screen left to off-screen right.
    const float trackWidth   = track.right - track.left;
    const float segmentWidth = trackWidth * 0.4f;
    const float leading      = track.left + (trackWidth + segmentWidth) * phase - segmentWidth;
    const float segLeft      = (std::max)(leading, track.left);
    const float segRight     = (std::min)(leading + segmentWidth, track.right);
    return D2D1::RectF(segLeft, track.top, (std::max)(segLeft, segRight), track.bottom);
}
} // namespace

// ProgressBar's motion (W5.4): the determinate fill's fraction of the range (spring.control) and the indeterminate sweep's
// loop, 0 to 1 repeated (curve.loop), which runs while the sweep shows and is at rest on 0 when it stops (_sweepPhase keeps
// where it stopped). The block is released once both are at rest.
struct ProgressBar::Motion final
{
    Detail::AnimatedFloat fraction;
    Detail::AnimatedFloat sweep;
    uint64_t tickedUs = 0u; // the instant of the last Tick (a clock reset restarts the sweep from the phase it showed)

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(fraction, sweep);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(fraction, sweep);
    }
};

void ProgressBar::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

ProgressBar::Motion& ProgressBar::EnsureMotion() noexcept
{
    // The first motion allocates the block, each field at rest on what the bar shows (allocation failure is fatal).
    if (Detail::EnsureMotionBlock(_motion))
    {
        _motion->fraction = Detail::AnimatedFloat(static_cast<float>(GetRestFraction()), Detail::MotionToken::SpringControl);
        _motion->sweep    = Detail::AnimatedFloat(0.0f, Detail::MotionToken::CurveLoop);
    }
    return *_motion;
}

double ProgressBar::GetRestFraction() const noexcept
{
    const double range = (_maximum > _minimum) ? (_maximum - _minimum) : 1.0;
    return std::clamp((_value - _minimum) / range, 0.0, 1.0);
}

double ProgressBar::GetShownFraction() const noexcept
{
    // At rest exactly the value's fraction; while the fill moves (W5.4, spring.control) its sample, held inside the track.
    if (! _motion || _motion->fraction.IsAtRest())
        return GetRestFraction();
    return std::clamp(static_cast<double>(Detail::ShownValue(GetHost(), _motion->fraction)), 0.0, 1.0);
}

float ProgressBar::GetShownSweepPhase() const noexcept
{
    if (! _motion || _motion->sweep.IsAtRest())
        return _sweepPhase;
    const float phase = _sweepPhase + Detail::ShownValue(GetHost(), _motion->sweep);
    return phase - std::floor(phase);
}

bool ProgressBar::ShouldSweep() const noexcept
{
    // An empty bar has nothing to sweep: it asks for no frames until it has bounds again.
    const D2D1_RECT_F bounds = GetBounds();
    return _indeterminate && ! _animationPaused && ! Detail::MotionLandsAtOnce(GetHost(), *this, MotionClass::Loop) && bounds.right > bounds.left &&
           bounds.bottom > bounds.top;
}

void ProgressBar::SyncSweep() noexcept
{
    const bool run     = ShouldSweep();
    const bool running = _motion && ! _motion->sweep.IsAtRest();
    if (run == running)
        return;
    if (run)
    {
        // The loop (curve.loop) runs from now on the host's clock, seen or not (W3.4), from the phase the bar shows; also when
        // started before the bar's first paint (AssignAnimated lands state changes there, never a loop).
        Motion& motion = EnsureMotion();
        motion.sweep.Snap(0.0f);
        static_cast<void>(Detail::AssignAnimated(*this, motion.sweep, 1.0f, Detail::MotionToken::CurveLoop));
        return;
    }
    // A sweep that stops (paused, disabled, hidden, out of motion or of size) keeps the phase the clock gives it now.
    // Its caller frees the block: Tick after its advance, any other caller at the next tick (ReleaseMotionAtNextTick).
    _sweepPhase = GetShownSweepPhase();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->sweep, 0.0f, Detail::MotionToken::CurveLoop, true));
}

void ProgressBar::MoveFraction(double from) noexcept
{
    const auto target = static_cast<float>(GetRestFraction());
    const bool land   = Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial);
    if (! _motion)
    {
        // No block: the bar shows its fraction already. A change that lands needs none.
        if (static_cast<float>(from) == target)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringControl);
            return;
        }
        EnsureMotion().fraction.Snap(static_cast<float>(from));
    }
    // Retargeted in flight from its value and velocity (W5.4); the block goes once both fields rest.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fraction, target, Detail::MotionToken::SpringControl, land, Affects::None));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void ProgressBar::SetValue(double value) noexcept
{
    // Like Slider, a non-finite value is rejected: NaN would reach UI Automation.
    if (! std::isfinite(value))
        return;
    // The fill moves to the new value under spring.control (W5.4), from where it shows.
    const double from                 = GetShownFraction();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (Assign(_value, value, Affects::Paint | Affects::SemanticValue) && ! lifetime.expired())
        MoveFraction(from);
}

double ProgressBar::GetValue() const noexcept
{
    return _value;
}

void ProgressBar::SetMinimum(double minimum) noexcept
{
    if (! std::isfinite(minimum))
        return;
    // A range change shows its fraction at once.
    Assign(_minimum,
           minimum,
           Affects::Paint | Affects::SemanticValue,
           [this]() noexcept
    {
        if (_motion)
            _motion->fraction.Snap(static_cast<float>(GetRestFraction()));
        Detail::ReleaseMotionAtNextTick(*this, _motion);
    });
}

double ProgressBar::GetMinimum() const noexcept
{
    return _minimum;
}

void ProgressBar::SetMaximum(double maximum) noexcept
{
    if (! std::isfinite(maximum))
        return;
    Assign(_maximum,
           maximum,
           Affects::Paint | Affects::SemanticValue,
           [this]() noexcept
    {
        if (_motion)
            _motion->fraction.Snap(static_cast<float>(GetRestFraction()));
        Detail::ReleaseMotionAtNextTick(*this, _motion);
    });
}

double ProgressBar::GetMaximum() const noexcept
{
    return _maximum;
}

void ProgressBar::SetIndeterminate(bool indeterminate) noexcept
{
    Assign(_indeterminate,
           indeterminate,
           Affects::Paint,
           [this, indeterminate]() noexcept
    {
        // A new sweep starts at phase 0; under reduced motion (or with no host, disabled or hidden) it lands at once.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SyncSweep();
        if (lifetime.expired())
            return;
        _sweepPhase = 0.0f;
        if (indeterminate && ! ShouldSweep())
            Detail::NoteMotionLanding(*this, Detail::MotionToken::CurveLoop);
        Detail::ReleaseMotionAtNextTick(*this, _motion);
    });
}

void ProgressBar::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Its animated fields (W5.4); a sweep that should run and has not started yet (its first Tick starts it) loops too.
    loop         = ShouldSweep();
    settleTickMs = 0u;
    if (_motion)
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
}

void ProgressBar::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled bar (W5.4): the fill lands and the sweep stops where it shows.
    if (! enabled && _motion)
        _motion->fraction.Land();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    SyncSweep();
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

bool ProgressBar::IsIndeterminate() const noexcept
{
    return _indeterminate;
}

void ProgressBar::SetAnimationPaused(bool paused) noexcept
{
    // A pause keeps the phase the clock gives it at the pause; the sweep resumes from it.
    Assign(_animationPaused,
           paused,
           Affects::Paint,
           [this]() noexcept
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SyncSweep();
        Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
    });
}

bool ProgressBar::IsAnimationPaused() const noexcept
{
    return _animationPaused;
}

void ProgressBar::SetTrackHeightDip(float heightDip) noexcept
{
    if (! std::isfinite(heightDip))
    {
        return;
    }
    Assign(_trackHeightDip, std::max(0.0f, heightDip), Affects::Paint);
}

float ProgressBar::GetTrackHeightDip() const noexcept
{
    return _trackHeightDip;
}

void ProgressBar::SetSegmentedValues(double primaryValue, double secondaryValue, D2D1_COLOR_F secondaryColor) noexcept
{
    if (! std::isfinite(primaryValue) || ! std::isfinite(secondaryValue))
    {
        return;
    }
    Assign(std::tie(_primarySegmentValue, _secondarySegmentValue, _secondarySegmentColor, _segmented),
           std::tuple<double, double, D2D1_COLOR_F, bool>(primaryValue, secondaryValue, secondaryColor, true),
           Affects::Paint);
}

void ProgressBar::ClearSegmentedValues() noexcept
{
    if (! _segmented)
    {
        return;
    }
    _segmented = false;
    RequestInvalidate();
}

bool ProgressBar::HasSegmentedValues() const noexcept
{
    return _segmented;
}

void ProgressBar::Paint(ControlHost& host) const
{
    const ThemePalette& theme          = host.GetTheme();
    const ProgressBarVisualStyle style = ResolveProgressBarVisualStyle(theme);
    const D2D1_RECT_F bounds           = GetBounds();
    const auto oriented                = [&](D2D1_RECT_F rect) noexcept
    {
        if (IsRightToLeft())
        {
            const float left = bounds.left + bounds.right - rect.right;
            rect.right       = bounds.left + bounds.right - rect.left;
            rect.left        = left;
        }
        return rect;
    };

    // Reduced motion paints a resting segment and requests no ticks. A sweep that should run and has not started (shown again,
    // or out of reduced motion) asks for the Tick that starts it; a host, a size or an enabled state starts it at once.
    if (ShouldSweep() && (! _motion || _motion->sweep.IsAtRest()))
        MotionScheduleAccess::Request(host, *this, kMotionLoop);

    const ProgressTrack progressTrack = ComputeProgressTrack(bounds, _indeterminate, _trackHeightDip);
    const D2D1_RECT_F track           = progressTrack.rect;
    const float trackTop              = track.top;
    const float trackHeight           = progressTrack.height;
    const float radius                = trackHeight * 0.5f;

    DrawRoundedRect(host, track, style.trackFill, style.trackFill, radius);

    if (_indeterminate)
    {
        const float phase     = ResolveIndeterminatePhase(Detail::HostMotionPolicy(host), GetShownSweepPhase());
        const D2D1_RECT_F seg = oriented(ComputeIndeterminateSegmentRect(track, phase));
        if (seg.right > seg.left)
        {
            Detail::NoteMotionOffsetPaint(_motion && ! _motion->sweep.IsAtRest() && phase != kReducedMotionIndeterminatePhase);
            DrawRoundedRect(host, seg, style.progressFill, style.progressFill, radius);
        }
    }
    else if (_segmented)
    {
        const double range             = (_maximum > _minimum) ? (_maximum - _minimum) : 1.0;
        const double primaryFraction   = std::clamp((_primarySegmentValue - _minimum) / range, 0.0, 1.0);
        const double secondaryFraction = std::clamp((_secondarySegmentValue - _minimum) / range, 0.0, 1.0);
        const float midpoint           = bounds.left + (bounds.right - bounds.left) * 0.5f;
        const float primaryWidth       = static_cast<float>(primaryFraction) * (midpoint - bounds.left);
        if (primaryWidth > 0.5f)
        {
            const D2D1_RECT_F primaryFill = oriented(D2D1::RectF(bounds.left, trackTop, bounds.left + primaryWidth, trackTop + trackHeight));
            DrawRoundedRect(host, primaryFill, style.progressFill, style.progressFill, radius);
        }

        const float secondaryWidth = static_cast<float>(secondaryFraction) * (bounds.right - midpoint);
        if (secondaryWidth > 0.5f)
        {
            const D2D1_RECT_F secondaryFill = oriented(D2D1::RectF(midpoint, trackTop, midpoint + secondaryWidth, trackTop + trackHeight));
            const auto secondaryColor       = theme.highContrast ? style.trackFill : _secondarySegmentColor;
            DrawRoundedRect(host, secondaryFill, secondaryColor, secondaryColor, radius);

            auto* const context    = host.GetDeviceContext();
            auto* const hatchBrush = host.GetSolidBrush(style.progressFill);
            if (context && hatchBrush)
            {
                context->PushAxisAlignedClip(secondaryFill, D2D1_ANTIALIAS_MODE_ALIASED);
                constexpr float hatchStep = 5.0f;
                for (float x = secondaryFill.left - trackHeight; x < secondaryFill.right; x += hatchStep)
                {
                    context->DrawLine(D2D1::Point2F(x, secondaryFill.bottom), D2D1::Point2F(x + trackHeight, secondaryFill.top), hatchBrush, 1.0f);
                }
                context->PopAxisAlignedClip();
            }
        }

        if (auto* dividerBrush = host.GetSolidBrush(style.trackFill); dividerBrush && host.GetDeviceContext())
        {
            const float dividerX = HairlineCenterDip(host, midpoint);
            host.GetDeviceContext()->DrawLine(
                D2D1::Point2F(dividerX, trackTop), D2D1::Point2F(dividerX, trackTop + trackHeight), dividerBrush, HairlineWidthDip(host));
        }
    }
    else
    {
        const double fraction = GetShownFraction(); // W5.4: the fill moves under spring.control
        Detail::NoteMotionOffsetPaint(fraction != GetRestFraction());
        const float fillWidth = static_cast<float>(fraction) * (bounds.right - bounds.left);
        if (fillWidth > 0.5f)
        {
            const D2D1_RECT_F fill = oriented(D2D1::RectF(bounds.left, trackTop, bounds.left + fillWidth, trackTop + trackHeight));
            DrawRoundedRect(host, fill, style.progressFill, style.progressFill, radius);
        }
    }
}

bool ProgressBar::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // A sweep that should run starts (shown again, out of reduced motion) and one that should not stops where it shows (an
    // empty bar asks for no frames until it has bounds again). The phase comes from the clock, not from the ticks it received
    // (W3.4): a loop held while unseen resumes in phase. Then every animated field (W5.4) advances in one call.
    // A clock that went back behind the sweep's start (a reset) restarts it from the phase its last tick showed.
    const uint64_t nowUs = Detail::AnimationClockUs(nowTickMs);
    if (_motion && ! _motion->sweep.IsAtRest() && _motion->sweep.StartsAfter(nowUs))
    {
        const float phase = _sweepPhase + _motion->sweep.Sample(_motion->tickedUs).value;
        _sweepPhase       = phase - std::floor(phase);
        _motion->sweep.Snap(0.0f);
    }
    // SyncSweep's start or stop routes a repaint, which can run the application's code (W5.4 fixes 2, M1).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    SyncSweep();
    if (lifetime.expired() || ! _motion)
        return false;
    _motion->tickedUs = nowUs;
    const bool more   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // A looping sweep keeps the block; once both fields rest it is released (_value and _sweepPhase hold what they show).
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void ProgressBar::PropagateHost(ControlHost* host) noexcept
{
    // A sweep that leaves its host keeps the phase that host's clock gives it; one started before the bar had a host starts
    // when it gets one, on that host's clock (W3.4).
    if (_motion && host != GetHost() && ! _motion->sweep.IsAtRest())
    {
        _sweepPhase = GetShownSweepPhase();
        _motion->sweep.Snap(0.0f);
    }
    Control::PropagateHost(host);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    SyncSweep();
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void ProgressBar::OnBoundsChanged() noexcept
{
    Control::OnBoundsChanged();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    SyncSweep();
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

#if DXUI_ENABLE_DIAGNOSTICS
D2D1_RECT_F ProgressBar::DebugGetIndeterminateSegmentRect(const ThemePalette& theme) const noexcept
{
    const ProgressTrack progressTrack = ComputeProgressTrack(GetBounds(), true, _trackHeightDip);
    auto rect = ComputeIndeterminateSegmentRect(progressTrack.rect, ResolveIndeterminatePhase(Detail::ThemeMotionPolicy(theme), GetShownSweepPhase()));
    if (IsRightToLeft())
    {
        const auto bounds = GetBounds();
        const float left  = bounds.left + bounds.right - rect.right;
        rect.right        = bounds.left + bounds.right - rect.left;
        rect.left         = left;
    }
    return rect;
}
#endif

// PageIndicator's motion (W5.4): the selection position in page units under spring.spatial, and the focus ring's opacity under
// spring.micro. The block is released once both are at rest (_selectedIndex and the focus hold where they rest).
struct PageIndicator::Motion final
{
    Detail::AnimatedFloat position;
    Detail::AnimatedFloat focus;

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(position, focus);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(position, focus);
    }
};

namespace
{
// A selection control's motion block allocated with every field at rest (W5.4): the position on `position` (spring.spatial),
// the focus ring on `focused` (spring.micro).
template <typename Block, typename Deleter> void EnsureSelectionMotionBlock(std::unique_ptr<Block, Deleter>& block, float position, bool focused) noexcept
{
    if (! Detail::EnsureMotionBlock(block))
        return;
    block->position = Detail::AnimatedFloat(position, Detail::MotionToken::SpringSpatial);
    block->focus    = Detail::AnimatedFloat(focused ? 1.0f : 0.0f, Detail::MotionToken::SpringMicro);
}
} // namespace

void PageIndicator::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

float PageIndicator::GetShownSelectionPosition() const noexcept
{
    if (! _motion)
        return static_cast<float>(_selectedIndex);
    return Detail::ShownValue(GetHost(), _motion->position);
}

void PageIndicator::MoveSelectionPosition(float from) noexcept
{
    const auto target = static_cast<float>(_selectedIndex);
    const bool land   = Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial);
    if (! _motion)
    {
        // No block: the dots show _selectedIndex already. A change that lands needs none; the first motion allocates it, the
        // position where the dots were.
        if (from == target)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringSpatial);
            return;
        }
        EnsureSelectionMotionBlock(_motion, from, HasFocus());
    }
    // Retargeted in flight from its value and velocity; the selection's own change routed the repaint.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->position, target, Detail::MotionToken::SpringSpatial, land, Affects::None));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void PageIndicator::LandSelectionPosition() noexcept
{
    if (! _motion)
        return;
    // The focus ring around the selected dot lands with it (its place jumps). A landing routes no code before the last one.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->focus, HasFocus() ? 1.0f : 0.0f, Detail::MotionToken::SpringMicro, true, Affects::None));
    static_cast<void>(
        Detail::MoveAnimated(*this, _motion->position, static_cast<float>(_selectedIndex), Detail::MotionToken::SpringSpatial, true, Affects::Paint));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

float PageIndicator::GetShownFocusRing(const ControlHost& host) const noexcept
{
    const float rest = HasFocus() ? 1.0f : 0.0f;
    return _motion ? Detail::PaintedColorProgress(host.GetTheme(), Detail::ClampProgress(Detail::ShownValue(&host, _motion->focus)), rest) : rest;
}

void PageIndicator::OnFocusChanged(ControlHost& host, bool focused)
{
    // The ring fades in or out (W5.4, spring.micro), from the focus before the change: at once by the shared rules and in High
    // Contrast.
    const bool was = HasFocus();
    Control::OnFocusChanged(host, focused);
    if (was == focused)
        return;
    ControlHost* const current = GetHost();
    const bool land            = Detail::ColorChangeLandsAtOnce(current, *this);
    if (! _motion)
    {
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            RouteAffects(Affects::Paint);
            return;
        }
        EnsureSelectionMotionBlock(_motion, static_cast<float>(_selectedIndex), was);
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->focus, focused ? 1.0f : 0.0f, Detail::MotionToken::SpringMicro, land, Affects::Paint));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

bool PageIndicator::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // The position advances in one call, which repaints the indicator (its dots are its whole extent) while it moves and asks
    // for its next wake; once it lands the block is released.
    if (! _motion)
        return false;
    Detail::LandColorsThatNeverMix(host.GetTheme(), _motion->focus);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void PageIndicator::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Its animated field (W5.4): it never loops; the motion settles when the position lands.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
}

#if DXUI_ENABLE_DIAGNOSTICS
float PageIndicator::DebugGetShownSelectionPosition() const noexcept
{
    return GetShownSelectionPosition();
}
#endif

void PageIndicator::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled indicator (W5.4): the position and the focus ring land, and the block is released.
    if (! enabled)
        LandSelectionPosition();
}

PageIndicator::PageIndicator()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::PageIndicator);
    SetFocusable(false);
}

void PageIndicator::SetPageCount(uint32_t count) noexcept
{
    // W4.10: the reach follows the count (GetPaintOverhang); the row as drawn now leaves the view with the change.
    if (ControlHost* const host = GetHost(); host && (std::min)(count, kMaximumPages) != _pageCount)
    {
        PaintExtentAccess::AddToRegion(*host, *this, false);
        PaintExtentAccess::ExtentChanged(*this);
    }
    // Fewer than two pages leave no hit bounds (GetHitBounds); the count is the range maximum UI Automation reads.
    AssignAccess::Assign(*this,
                         HitRevisionSite::PageIndicatorCount,
                         _pageCount,
                         (std::min)(count, kMaximumPages),
                         Affects::Paint | Affects::Hit | Affects::SemanticValue,
                         [this]() noexcept
    {
        if (_pageCount == 0)
        {
            _selectedIndex = 0;
        }
        else if (_selectedIndex >= _pageCount)
        {
            _selectedIndex = _pageCount - 1;
        }
        // Losing focusability can drop the focus and run application code: the landing goes on only while the control lives.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SetFocusable(_pageCount >= 2);
        if (lifetime.expired())
            return;
        // A structural change lands the moving selection on the selected page (W5.4).
        LandSelectionPosition();
    });
}

uint32_t PageIndicator::GetPageCount() const noexcept
{
    return _pageCount;
}

void PageIndicator::SetSelectedIndex(uint32_t index) noexcept
{
    if (_pageCount == 0)
    {
        return;
    }
    // The page changes at once (UI Automation reads it); the selected dot moves there from where it shows (W5.4).
    const float from                  = GetShownSelectionPosition();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Assign(_selectedIndex, (std::min)(index, _pageCount - 1), Affects::Paint | Affects::SemanticValue);
    if (! lifetime.expired())
        MoveSelectionPosition(from);
}

uint32_t PageIndicator::GetSelectedIndex() const noexcept
{
    return _selectedIndex;
}

void PageIndicator::SetOnSelected(std::function<void(uint32_t)> onSelected)
{
    ReplaceControlCallback(_onSelected, std::move(onSelected));
}

uint32_t PageIndicator::HitPageIndex(D2D1_POINT_2F point) const noexcept
{
    if (_pageCount < 2 || ! PointInRect(GetBounds(), point))
    {
        return UINT32_MAX;
    }

    float best        = (std::numeric_limits<float>::max)();
    uint32_t hit      = UINT32_MAX;
    const float limit = kDotGapDip * 0.5f;
    for (uint32_t index = 0; index < _pageCount; ++index)
    {
        const D2D1_POINT_2F center = DotCenter(index);
        const float dx             = point.x - center.x;
        const float dy             = point.y - center.y;
        const float distance       = std::sqrt(dx * dx + dy * dy);
        if (distance <= limit && distance < best)
        {
            best = distance;
            hit  = index;
        }
    }
    return hit;
}

D2D1_POINT_2F PageIndicator::DotCenter(uint32_t index) const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    const float width        = std::max(0.0f, bounds.right - bounds.left);
    const float total        = _pageCount > 1 ? kDotGapDip * static_cast<float>(_pageCount - 1) : 0.0f;
    const float originX      = bounds.left + (width - total) * 0.5f;
    const float originY      = (bounds.top + bounds.bottom) * 0.5f;
    return D2D1::Point2F(originX + kDotGapDip * static_cast<float>(index), originY);
}

PaintOverhang PageIndicator::GetPaintOverhang(const ControlHost& host) const noexcept
{
    PaintOverhang reach = Control::GetPaintOverhang(host);
    if (_pageCount < 2)
        return reach;
    // The row of dots is centred on the bounds whatever their width (DotCenter); the selected dot's focus ring is a square
    // `pad` from its centre, its stroke reaching kLibraryPaintReachDip beyond that.
    const D2D1_RECT_F bounds = GetBounds();
    const float width        = (std::max)(0.0f, bounds.right - bounds.left);
    const float total        = kDotGapDip * static_cast<float>(_pageCount - 1u);
    const float half         = kSelectedDotRadiusDip + 3.0f + kLibraryPaintReachDip;
    const float rowLeft      = bounds.left + (width - total) * 0.5f - half;
    const float rowRight     = bounds.left + (width + total) * 0.5f + half;
    const float centerY      = (bounds.top + bounds.bottom) * 0.5f;
    reach.left               = (std::max)(reach.left, bounds.left - rowLeft);
    reach.right              = (std::max)(reach.right, rowRight - bounds.right);
    reach.top                = (std::max)(reach.top, bounds.top - (centerY - half));
    reach.bottom             = (std::max)(reach.bottom, (centerY + half) - bounds.bottom);
    return reach;
}

D2D1_RECT_F PageIndicator::GetHitBounds() const noexcept
{
    if (_pageCount < 2)
    {
        return D2D1::RectF();
    }
    return Control::GetHitBounds();
}

void PageIndicator::Paint(ControlHost& host) const
{
    if (_pageCount < 2)
    {
        return;
    }

    // The selection position (W5.4, page units; held on the row so the reach covers it): a dot's emphasis is 1 at its own page
    // and falls to 0 one page away; it sizes the dot and mixes its color. At rest exactly the selected dot is emphasized.
    const float position      = std::clamp(GetShownSelectionPosition(), 0.0f, static_cast<float>(_pageCount - 1u));
    const ThemePalette& theme = host.GetTheme();
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    for (uint32_t index = 0; index < _pageCount; ++index)
    {
        const float emphasis       = Detail::ClampProgress(1.0f - std::fabs(static_cast<float>(index) - position));
        const float radius         = std::lerp(kDotRadiusDip, kSelectedDotRadiusDip, emphasis);
        const D2D1_POINT_2F center = DotCenter(index);
        const D2D1_ELLIPSE ellipse = D2D1::Ellipse(center, radius, radius);
        const D2D1_COLOR_F fill =
            Detail::MixMotionColor(theme.subduedText, theme.accent, Detail::PaintedColorProgress(theme, emphasis, index == _selectedIndex ? 1.0f : 0.0f));
        FillEllipseWithColor(host, ellipse, fill);
    }
    // The dots' sizes and the focus ring travel with the position, away from the selected dot until it lands.
    const bool traveling = position != static_cast<float>((std::min)(_selectedIndex, _pageCount - 1u));
    Detail::NoteMotionOffsetPaint(traveling);

    // The ring fades in and out with its field (W5.4: spring.micro opacity) while the keyboard cue shows.
    if (const float focus = GetShownFocusRing(host); (HasFocus() || focus > 0.0f) && host.IsKeyboardFocusVisible())
    {
        // The ring follows the moving dot: the first dot's centre plus the position's share of the row.
        const D2D1_POINT_2F first  = DotCenter(0u);
        const D2D1_POINT_2F center = D2D1::Point2F(first.x + kDotGapDip * position, first.y);
        const float pad            = kSelectedDotRadiusDip + 3.0f;
        Detail::NoteMotionOffsetPaint(traveling);
        PaintFocusRing(host, D2D1::RectF(center.x - pad, center.y - pad, center.x + pad, center.y + pad), pad, focus);
    }
}

bool PageIndicator::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! IsEnabled() || _pageCount < 2)
    {
        return false;
    }
    const uint32_t hit = HitPageIndex(point);
    if (hit == UINT32_MAX)
    {
        return false;
    }
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    _pressed      = true;
    _pressedIndex = hit;
    Invalidate(host);
    return true;
}

bool PageIndicator::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (rightButton || ! _pressed)
    {
        return false;
    }
    const uint32_t pressed = _pressedIndex;
    _pressed               = false;
    _pressedIndex          = UINT32_MAX;
    Invalidate(host);
    if (HitPageIndex(point) == pressed)
    {
        SelectIndex(host, pressed);
    }
    return true;
}

bool PageIndicator::OnKeyDown(ControlHost& host, UINT virtualKey, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (! IsEnabled() || _pageCount < 2)
    {
        return false;
    }
    switch (virtualKey)
    {
        case VK_LEFT: SelectIndex(host, IsRightToLeft() ? _selectedIndex + 1 : (_selectedIndex == 0 ? 0 : _selectedIndex - 1)); return true;
        case VK_RIGHT: SelectIndex(host, IsRightToLeft() ? (_selectedIndex == 0 ? 0 : _selectedIndex - 1) : _selectedIndex + 1); return true;
        case VK_HOME: SelectIndex(host, IsRightToLeft() ? _pageCount - 1 : 0); return true;
        case VK_END: SelectIndex(host, IsRightToLeft() ? 0 : _pageCount - 1); return true;
        default: return false;
    }
}

void PageIndicator::OnCaptureLost(ControlHost& host)
{
    if (! _pressed)
    {
        return;
    }
    _pressed      = false;
    _pressedIndex = UINT32_MAX;
    Invalidate(host);
}

void PageIndicator::SelectIndex(ControlHost& host, uint32_t index)
{
    const Failure::Scope outerFailureScope;
    if (_pageCount < 2 || index >= _pageCount || index == _selectedIndex)
    {
        return;
    }
    // The page, its publication and the callback change at once; the selected dot moves there from where it shows (W5.4).
    const float from                  = GetShownSelectionPosition();
    _selectedIndex                    = index;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    MoveSelectionPosition(from);
    if (lifetime.expired())
    {
        return;
    }
    PublishAccessibility();
    if (lifetime.expired())
    {
        return;
    }
    Invalidate(host);
    if (_onSelected)
    {
        const auto onSelected = _onSelected;
        (*onSelected)(index);
    }
}

void PageIndicator::PublishAccessibility() const noexcept
{
    // The page is a slider's value, which needs no text: the accessible name stays the application's, where an English
    // "Page 2 of 5" used to replace it (and, the indicator being no element then, never reached a client).
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

// --- Slider ---

Slider::Slider()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::Slider);
    SetFocusable(true);
}

D2D1_COLOR_F ThroughputGraphColorFromHue(float hueDegrees, bool dark) noexcept
{
    float hue = std::fmod(hueDegrees, 360.0f);
    if (hue < 0.0f)
    {
        hue += 360.0f;
    }
    const float saturation = dark ? 0.78f : 0.86f;
    const float value      = dark ? 0.92f : 0.76f;
    const float chroma     = value * saturation;
    const float section    = hue / 60.0f;
    const float x          = chroma * (1.0f - std::abs(std::fmod(section, 2.0f) - 1.0f));
    float red              = 0.0f;
    float green            = 0.0f;
    float blue             = 0.0f;
    if (section < 1.0f)
    {
        red   = chroma;
        green = x;
    }
    else if (section < 2.0f)
    {
        red   = x;
        green = chroma;
    }
    else if (section < 3.0f)
    {
        green = chroma;
        blue  = x;
    }
    else if (section < 4.0f)
    {
        green = x;
        blue  = chroma;
    }
    else if (section < 5.0f)
    {
        red  = x;
        blue = chroma;
    }
    else
    {
        red  = chroma;
        blue = x;
    }
    const float match = value - chroma;
    return D2D1::ColorF(red + match, green + match, blue + match, 1.0f);
}

namespace
{
// The secondary series as SetSecondarySamples stores it, negative samples at zero: a range Control::Assign compares with the
// retained series and copies into it, read in place.
struct NonNegativeSamples final
{
    std::span<const double> samples;
    struct Iterator final
    {
        using iterator_category = std::forward_iterator_tag;
        using value_type        = double;
        using difference_type   = std::ptrdiff_t;
        using pointer           = const double*;
        using reference         = double;
        const double* at        = nullptr;
        [[nodiscard]] double operator*() const noexcept
        {
            return std::max(0.0, *at);
        }
        Iterator& operator++() noexcept
        {
            ++at;
            return *this;
        }
        Iterator operator++(int) noexcept
        {
            Iterator previous = *this;
            ++at;
            return previous;
        }
        [[nodiscard]] bool operator==(const Iterator&) const noexcept = default;
    };
    [[nodiscard]] Iterator begin() const noexcept
    {
        return Iterator{.at = samples.data()};
    }
    [[nodiscard]] Iterator end() const noexcept
    {
        return Iterator{.at = samples.data() + samples.size()};
    }
};
} // namespace
namespace
{
[[nodiscard]] wil::com_ptr<ID2D1PathGeometry> CreateThroughputGraphAreaGeometry(
    ID2D1RenderTarget* context, const D2D1_RECT_F& bounds, std::span<const ThroughputGraphSample> samples, double displayedLatestValue, double maximum) noexcept
{
    wil::com_ptr<ID2D1PathGeometry> geometry;
    if (! context || samples.size() < 2u || maximum <= 0.0)
    {
        return geometry;
    }

    wil::com_ptr<ID2D1Factory> factory;
    context->GetFactory(factory.addressof());
    if (! factory || FAILED(CountedCreatePathGeometry(factory, geometry.addressof())) || ! geometry)
    {
        geometry.reset();
        return geometry;
    }

    wil::com_ptr<ID2D1GeometrySink> sink;
    if (FAILED(geometry->Open(sink.addressof())) || ! sink)
    {
        geometry.reset();
        return geometry;
    }

    const float width  = bounds.right - bounds.left;
    const float height = bounds.bottom - bounds.top;
    const float step   = width / static_cast<float>(samples.size() - 1u);

    sink->BeginFigure(D2D1::Point2F(bounds.left, bounds.bottom), D2D1_FIGURE_BEGIN_FILLED);
    for (size_t index = 0u; index < samples.size(); ++index)
    {
        const double value       = index + 1u == samples.size() ? displayedLatestValue : samples[index].value;
        const double finiteValue = std::isfinite(value) ? std::max(0.0, value) : 0.0;
        const float x            = bounds.left + step * static_cast<float>(index);
        const float y            = bounds.bottom - static_cast<float>(finiteValue / maximum) * height;
        sink->AddLine(D2D1::Point2F(x, std::clamp(y, bounds.top, bounds.bottom)));
    }
    sink->AddLine(D2D1::Point2F(bounds.right, bounds.bottom));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    if (FAILED(sink->Close()))
    {
        geometry.reset();
    }
    return geometry;
}

[[nodiscard]] size_t MaximumConcurrentThroughputGraphColorSlots(std::span<const ThroughputGraphSample> samples) noexcept
{
    size_t maximum = 0u;
    for (const auto& sample : samples)
    {
        std::array<bool, ThroughputGraphSample::kMaxHueWeights> present{};
        size_t count             = 0u;
        const size_t weightCount = std::min(sample.hueWeightCount, sample.hueWeights.size());
        for (size_t weightIndex = 0u; weightIndex < weightCount; ++weightIndex)
        {
            const auto& weight = sample.hueWeights[weightIndex];
            if (weight.weight <= 0.0 || weight.colorSlot >= present.size() || present[weight.colorSlot])
            {
                continue;
            }
            present[weight.colorSlot] = true;
            ++count;
        }
        maximum = std::max(maximum, count);
    }
    return maximum;
}
} // namespace

bool ShouldRenderThroughputGraphBands(bool rainbowMode, bool perStreamBands, bool highContrast, size_t maximumConcurrentColorSlots) noexcept
{
    if (highContrast || maximumConcurrentColorSlots == 0u)
    {
        return false;
    }
    return rainbowMode || (perStreamBands && maximumConcurrentColorSlots >= 2u);
}

namespace
{
// PaintThroughputGraphBands; `host`: the host whose controls are painting (ThroughputGraph::Paint), its layer counted (W5.12,
// review N2), or null (an application's own call: its layer is the application's).
ThroughputGraphBandPaintMetrics PaintThroughputGraphBandsFor(ControlHost* host,
                                                             ID2D1RenderTarget* target,
                                                             const D2D1_RECT_F& bounds,
                                                             std::span<const ThroughputGraphSample> samples,
                                                             double displayedLatestValue,
                                                             double maximum,
                                                             const ThroughputGraphBandPaintOptions& options) noexcept;
} // namespace

ThroughputGraphBandPaintMetrics PaintThroughputGraphBands(ID2D1RenderTarget* target,
                                                          const D2D1_RECT_F& bounds,
                                                          std::span<const ThroughputGraphSample> samples,
                                                          double displayedLatestValue,
                                                          double maximum,
                                                          const ThroughputGraphBandPaintOptions& options) noexcept
{
    return PaintThroughputGraphBandsFor(nullptr, target, bounds, samples, displayedLatestValue, maximum, options);
}

namespace
{
ThroughputGraphBandPaintMetrics PaintThroughputGraphBandsFor(ControlHost* host,
                                                             ID2D1RenderTarget* target,
                                                             const D2D1_RECT_F& bounds,
                                                             std::span<const ThroughputGraphSample> samples,
                                                             double displayedLatestValue,
                                                             double maximum,
                                                             const ThroughputGraphBandPaintOptions& options) noexcept
{
    ThroughputGraphBandPaintMetrics metrics{};
    metrics.sampleCount  = samples.size();
    metrics.fillAlpha    = std::clamp(options.baseFillColor.a, 0.0f, 1.0f);
    const auto startedAt = std::chrono::steady_clock::now();
    const auto finish    = [&]() noexcept
    {
        metrics.renderDurationUs = Debug::Perf::ElapsedUs(startedAt);
        return metrics;
    };

    if (! target || samples.size() < 2u || bounds.right <= bounds.left || bounds.bottom <= bounds.top || ! std::isfinite(maximum) || maximum <= 0.0)
    {
        return finish();
    }

    const size_t maximumConcurrentColorSlots = MaximumConcurrentThroughputGraphColorSlots(samples);
    metrics.bandsActive = ShouldRenderThroughputGraphBands(options.rainbowMode, options.perStreamBands, options.highContrast, maximumConcurrentColorSlots);

    wil::com_ptr<ID2D1SolidColorBrush> brush;
    if (FAILED(CountedCreateSolidColorBrush(target, options.baseFillColor, brush.addressof())) || ! brush)
    {
        return finish();
    }

    if (! metrics.bandsActive)
    {
        const wil::com_ptr<ID2D1PathGeometry> areaGeometry = CreateThroughputGraphAreaGeometry(target, bounds, samples, displayedLatestValue, maximum);
        if (areaGeometry)
        {
            target->FillGeometry(areaGeometry.get(), brush.get());
            metrics.geometryCount = 1u;
        }
        return finish();
    }

    constexpr size_t kFallbackBatch = ThroughputGraphSample::kMaxHueWeights;
    constexpr size_t kBatchCount    = kFallbackBatch + 1u;
    struct BandBatch final
    {
        std::array<float, ThroughputGraphSample::kMaxSamples> lowerShares{};
        std::array<float, ThroughputGraphSample::kMaxSamples> upperShares{};
        float hueDegrees = -1.0f;
        bool active      = false;
    };
    std::array<BandBatch, kBatchCount> batches{};
    std::array<bool, ThroughputGraphSample::kMaxHueWeights> activeSlots{};

    const size_t sampleCount = std::min(samples.size(), ThroughputGraphSample::kMaxSamples);
    for (size_t index = 0u; index < sampleCount; ++index)
    {
        const auto& sample = samples[index];
        std::array<double, ThroughputGraphSample::kMaxHueWeights> weightsBySlot{};
        std::array<float, ThroughputGraphSample::kMaxHueWeights> huesBySlot{};
        huesBySlot.fill(-1.0f);
        double totalWeight       = 0.0;
        const size_t weightCount = std::min(sample.hueWeightCount, sample.hueWeights.size());
        for (size_t weightIndex = 0u; weightIndex < weightCount; ++weightIndex)
        {
            const auto& weight = sample.hueWeights[weightIndex];
            if (weight.weight <= 0.0 || weight.colorSlot >= weightsBySlot.size())
            {
                continue;
            }
            weightsBySlot[weight.colorSlot] += weight.weight;
            totalWeight += weight.weight;
            if (huesBySlot[weight.colorSlot] < 0.0f && weight.hueDegrees >= 0.0f)
            {
                huesBySlot[weight.colorSlot] = weight.hueDegrees;
            }
        }

        double lowerShare = 0.0;

        const auto setBandColumn = [&](size_t batchIndex, float hueDegrees, double requestedUpperShare, bool active) noexcept
        {
            const float lower = std::clamp(static_cast<float>(lowerShare), 0.0f, 1.0f);
            const float upper = std::clamp(static_cast<float>(requestedUpperShare), 0.0f, 1.0f);
            lowerShare        = requestedUpperShare;
            BandBatch& batch  = batches[batchIndex];
            if (batch.hueDegrees < 0.0f && hueDegrees >= 0.0f)
            {
                batch.hueDegrees = hueDegrees;
            }
            batch.lowerShares[index] = lower;
            batch.upperShares[index] = upper;
            batch.active             = batch.active || active;
        };

        if (totalWeight <= 0.0)
        {
            for (size_t colorSlot = 0u; colorSlot < weightsBySlot.size(); ++colorSlot)
            {
                setBandColumn(colorSlot, -1.0f, 0.0, false);
            }
            setBandColumn(kFallbackBatch, -1.0f, 1.0, true);
            continue;
        }

        for (size_t colorSlot = 0u; colorSlot < weightsBySlot.size(); ++colorSlot)
        {
            const bool active       = weightsBySlot[colorSlot] > 0.0;
            activeSlots[colorSlot]  = activeSlots[colorSlot] || active;
            const double upperShare = lowerShare + weightsBySlot[colorSlot] / totalWeight;
            setBandColumn(colorSlot, huesBySlot[colorSlot], upperShare, active);
        }
        setBandColumn(kFallbackBatch, -1.0f, lowerShare, false);
    }

    metrics.activeColorSlotCount = static_cast<size_t>(std::ranges::count(activeSlots, true));
    constexpr size_t kRasterRows = ThroughputGraphSample::kMaxHueWeights * 4u;
    std::array<uint32_t, ThroughputGraphSample::kMaxSamples * kRasterRows> pixels{};
    const auto packPremultipliedBgra = [](D2D1_COLOR_F color) noexcept
    {
        const float alpha  = std::clamp(color.a, 0.0f, 1.0f);
        const auto channel = [alpha](float value) noexcept { return static_cast<uint32_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * alpha * 255.0f)); };
        const uint32_t a   = static_cast<uint32_t>(std::lround(alpha * 255.0f));
        return channel(color.b) | (channel(color.g) << 8u) | (channel(color.r) << 16u) | (a << 24u);
    };
    const uint32_t basePixel = packPremultipliedBgra(options.baseFillColor);
    std::fill_n(pixels.begin(), sampleCount * kRasterRows, basePixel);
    for (size_t batchIndex = 0u; batchIndex < batches.size(); ++batchIndex)
    {
        const BandBatch& batch = batches[batchIndex];
        if (! batch.active)
        {
            continue;
        }
        D2D1_COLOR_F color = options.baseFillColor;
        if (batchIndex < ThroughputGraphSample::kMaxHueWeights && batch.hueDegrees >= 0.0f)
        {
            color   = ThroughputGraphColorFromHue(batch.hueDegrees, options.dark);
            color.a = metrics.fillAlpha;
        }
        const uint32_t colorPixel = packPremultipliedBgra(color);
        for (size_t sampleIndex = 0u; sampleIndex < sampleCount; ++sampleIndex)
        {
            const float lower = batch.lowerShares[sampleIndex];
            const float upper = batch.upperShares[sampleIndex];
            if (upper <= lower)
            {
                continue;
            }
            const size_t topRow    = std::min(kRasterRows, static_cast<size_t>(std::floor((1.0f - std::clamp(upper, 0.0f, 1.0f)) * kRasterRows)));
            const size_t bottomRow = std::min(kRasterRows, static_cast<size_t>(std::ceil((1.0f - std::clamp(lower, 0.0f, 1.0f)) * kRasterRows)));
            for (size_t row = topRow; row < bottomRow; ++row)
            {
                pixels[row * sampleCount + sampleIndex] = colorPixel;
            }
        }
        metrics.quadCount += sampleCount - 1u;
    }

    const D2D1_BITMAP_PROPERTIES bitmapProperties =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96.0f, 96.0f);
    wil::com_ptr<ID2D1Bitmap> bandBitmap;
    if (FAILED(CountedCreateBitmap(target,
                                   D2D1::SizeU(static_cast<UINT32>(sampleCount), static_cast<UINT32>(kRasterRows)),
                                   pixels.data(),
                                   static_cast<UINT32>(sampleCount * sizeof(uint32_t)),
                                   &bitmapProperties,
                                   bandBitmap.addressof())) ||
        ! bandBitmap)
    {
        return finish();
    }
    const wil::com_ptr<ID2D1PathGeometry> areaGeometry =
        CreateThroughputGraphAreaGeometry(target, bounds, samples.first(sampleCount), displayedLatestValue, maximum);
    if (! areaGeometry)
    {
        return finish();
    }
    wil::com_ptr<ID2D1Layer> layer;
    if (FAILED(CountedCreateLayer(target, layer.addressof())) || ! layer)
    {
        return finish();
    }
    const D2D1_LAYER_PARAMETERS layerParameters = D2D1::LayerParameters(bounds, areaGeometry.get());
    if (host)
    {
        const CountedPaintLayer pushed(*host, *target, layerParameters, layer.get());
        target->DrawBitmap(bandBitmap.get(), bounds, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
    }
    else
    {
        target->PushLayer(layerParameters, layer.get());
        target->DrawBitmap(bandBitmap.get(), bounds, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_NEAREST_NEIGHBOR);
        target->PopLayer();
    }
    metrics.geometryCount = 1u;
    return finish();
}
} // namespace

// ThroughputGraph's motion (W5.4): the newest sample's value and the current-value marker, each the value itself, moving to its
// target under spring.control. The block is released once both rest.
struct ThroughputGraph::Motion final
{
    Detail::AnimatedFloat latest;
    Detail::AnimatedFloat current;
    uint64_t tickedUs = 0u; // the instant of the last Tick (GetDebugState samples there)

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(latest, current);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(latest, current);
    }
};

void ThroughputGraph::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

double ThroughputGraph::GetShownValue(bool latest) const noexcept
{
    const double target = latest ? _targetLatestValue : _targetCurrentValue;
    if (! _motion)
        return target;
    const Detail::AnimatedFloat& field = latest ? _motion->latest : _motion->current;
    if (field.IsAtRest())
        return target;
    return static_cast<double>(Detail::ShownValue(GetHost(), field));
}

double ThroughputGraph::GetDebugShownValue(bool latest) const noexcept
{
    const double target = latest ? _targetLatestValue : _targetCurrentValue;
    if (! _motion)
        return target;
    const Detail::AnimatedFloat& field = latest ? _motion->latest : _motion->current;
    if (field.IsAtRest())
        return target;
    return static_cast<double>(field.Sample((std::max)(_motion->tickedUs, field.Motion().StartUs())).value);
}

void ThroughputGraph::MoveValue(bool latest, double previousTarget, bool land) noexcept
{
    const double target = latest ? _targetLatestValue : _targetCurrentValue;
    land                = land || Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial);
    if (! _motion)
    {
        // No block: the graph shows its targets already. A change that lands needs none.
        if (previousTarget == target)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringControl);
            return;
        }
        // The first motion allocates the block, each field at rest on what the graph shows (allocation failure is fatal).
        static_cast<void>(Detail::EnsureMotionBlock(_motion));
        _motion->latest  = Detail::AnimatedFloat(static_cast<float>(_targetLatestValue), Detail::MotionToken::SpringControl);
        _motion->current = Detail::AnimatedFloat(static_cast<float>(_targetCurrentValue), Detail::MotionToken::SpringControl);
        (latest ? _motion->latest : _motion->current).Snap(static_cast<float>(previousTarget));
    }
    // From where it shows, its velocity kept in flight (W5.4); Assign has routed the paint.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(
        *this, latest ? _motion->latest : _motion->current, static_cast<float>(target), Detail::MotionToken::SpringControl, land, Affects::None));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void ThroughputGraph::SetSamples(std::span<const ThroughputGraphSample> samples)
{
    const double previousTarget = _targetLatestValue;
    // The newest kMaxSamples, copied into the retained storage only when they differ from it.
    Assign(_samples,
           samples.last(std::min(samples.size(), ThroughputGraphSample::kMaxSamples)),
           Affects::Paint,
           [this, previousTarget]() noexcept
    {
        _targetLatestValue = _samples.empty() ? 0.0 : std::max(0.0, _samples.back().value);
        // The newest value moves under spring.control (W5.4); an emptied graph shows its empty state at once.
        MoveValue(true, previousTarget, _samples.empty());
    });
}

void ThroughputGraph::SetSecondarySamples(std::span<const double> samples)
{
    // The newest kMaxSamples, negative values at zero, copied into the retained storage only when they differ from it.
    Assign(_secondarySamples, NonNegativeSamples{samples.last(std::min(samples.size(), ThroughputGraphSample::kMaxSamples))}, Affects::Paint);
}

void ThroughputGraph::SetSecondarySeriesColor(D2D1_COLOR_F color) noexcept
{
    Assign(_secondarySeriesColor, color, Affects::Paint);
}

void ThroughputGraph::SetLimit(double value) noexcept
{
    Assign(_limit, std::max(0.0, value), Affects::Paint);
}

void ThroughputGraph::SetCurrentValueMarker(double value, std::wstring label, std::wstring trailingLabel)
{
    const double previousTarget = _targetCurrentValue;
    Assign(std::tie(_targetCurrentValue, _currentValueLabel, _currentValueTrailingLabel),
           std::tuple<double, std::wstring, std::wstring>(std::max(0.0, value), std::move(label), std::move(trailingLabel)),
           Affects::Paint,
           [this, previousTarget]() noexcept
    {
        // The marker moves under spring.control (W5.4); a label change alone moves nothing.
        MoveValue(false, previousTarget, false);
    });
}

void ThroughputGraph::SetOverlayText(std::wstring text)
{
    Assign(_overlayText, std::move(text), Affects::Paint);
}

void ThroughputGraph::SetRainbowMode(bool enabled) noexcept
{
    Assign(_rainbowMode, enabled, Affects::Paint);
}

void ThroughputGraph::SetPerStreamBands(bool enabled) noexcept
{
    Assign(_perStreamBands, enabled, Affects::Paint);
}

void ThroughputGraph::SetTransitionDuration(uint64_t durationMs) noexcept
{
    // W5.4: the values move under the spring.control token, which has no duration; kept for source compatibility.
    static_cast<void>(durationMs);
}

ThroughputGraphDebugState ThroughputGraph::GetDebugState() const noexcept
{
    ThroughputGraphDebugState state{};
    state.sampleCount                      = _samples.size();
    state.usesRainbowStroke                = _rainbowMode && ! _lastHighContrast;
    state.renderedQuadCount                = _lastBandPaintMetrics.quadCount;
    state.renderedGeometryCount            = _lastBandPaintMetrics.geometryCount;
    state.activeColorSlotCount             = _lastBandPaintMetrics.activeColorSlotCount;
    state.bandsActive                      = _lastBandPaintMetrics.bandsActive;
    state.transitionActive                 = _motion && ! _motion->latest.IsAtRest();
    state.reducedMotion                    = _lastReducedMotion;
    state.highContrast                     = _lastHighContrast;
    state.bandRenderDurationUs             = _lastBandPaintMetrics.renderDurationUs;
    state.bandFillAlpha                    = _lastBandPaintMetrics.fillAlpha;
    state.displayedLatestValue             = GetDebugShownValue(true);
    state.targetLatestValue                = _targetLatestValue;
    state.currentValueMarkerVisible        = GetDebugShownValue(false) > 0.0 || _targetCurrentValue > 0.0;
    state.secondarySeriesVisible           = std::ranges::any_of(_secondarySamples, [](double value) noexcept { return value > 0.0; });
    state.secondarySeriesColorCustomized   = _secondarySeriesColor.has_value();
    state.currentValueTrailingLabelVisible = ! _currentValueTrailingLabel.empty();
    state.displayedCurrentValue            = GetDebugShownValue(false);
    state.targetCurrentValue               = _targetCurrentValue;
    for (const auto& sample : _samples)
    {
        state.hueBandCount += std::min(sample.hueWeightCount, sample.hueWeights.size());
    }
    return state;
}

void ThroughputGraph::Paint(ControlHost& host) const
{
    const ThemePalette& palette = host.GetTheme();
    _lastReducedMotion          = ! Detail::ThemeMotionPolicy(palette).ShouldAnimate(); // reported: whether any class of motion is reduced
    _lastHighContrast           = palette.highContrast;
    _lastBandPaintMetrics       = {};

    auto* context = host.GetDeviceContext();
    if (! context)
    {
        return;
    }

    const D2D1_RECT_F bounds = GetBounds();
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
    {
        return;
    }

    if (auto* background = host.GetSolidBrush(palette.surfaceBackground))
    {
        context->FillRectangle(bounds, background);
    }
    if (auto* grid = host.GetSolidBrush(palette.gridLine))
    {
        for (int line = 1; line < 4; ++line)
        {
            const float y = bounds.top + (bounds.bottom - bounds.top) * static_cast<float>(line) / 4.0f;
            context->DrawLine(D2D1::Point2F(bounds.left, y), D2D1::Point2F(bounds.right, y), grid, 0.75f);
        }
    }

    // W5.4: the newest value and the marker as they move (spring.control), sampled once on the host's clock.
    const double displayedLatestValue  = GetShownValue(true);
    const double displayedCurrentValue = GetShownValue(false);
    // The scale follows what is drawn: the newest sample and the marker by their shown values, so a moving value moves the scale
    // with it and nothing jumps to its target first (W5.4).
    double observedMaximum = 0.0;
    for (size_t index = 0u; index + 1u < _samples.size(); ++index)
    {
        observedMaximum = std::max(observedMaximum, std::max(0.0, _samples[index].value));
    }
    for (const double sample : _secondarySamples)
    {
        observedMaximum = std::max(observedMaximum, sample);
    }
    observedMaximum                      = std::max(observedMaximum, displayedLatestValue);
    observedMaximum                      = std::max(observedMaximum, displayedCurrentValue);
    const bool currentValueMarkerVisible = displayedCurrentValue > 0.0 || _targetCurrentValue > 0.0;
    const double graphMaximum            = currentValueMarkerVisible ? observedMaximum * 1.10 : observedMaximum;
    const double maximum                 = std::max({1.0, _limit, graphMaximum});
    // A moving value moves the scale of everything drawn by it: counted once, where a line, the bands or the marker are drawn.
    const bool valuesDrawn = _samples.size() > 1u || _secondarySamples.size() > 1u || currentValueMarkerVisible;
    Detail::NoteMotionOffsetPaint(valuesDrawn && (displayedLatestValue != _targetLatestValue || displayedCurrentValue != _targetCurrentValue));

    if (_limit > 0.0 && _limit <= maximum)
    {
        const float y = bounds.bottom - static_cast<float>(_limit / maximum) * (bounds.bottom - bounds.top);
        if (auto* limitBrush = host.GetSolidBrush(palette.warningText))
        {
            context->DrawLine(D2D1::Point2F(bounds.left, y), D2D1::Point2F(bounds.right, y), limitBrush, 1.0f);
        }
    }

    if (! _samples.empty())
    {
        const float step = _samples.size() > 1u ? (bounds.right - bounds.left) / static_cast<float>(_samples.size() - 1u) : 0.0f;
        if (_perStreamBands || _rainbowMode)
        {
            D2D1_COLOR_F bandFillColor = palette.accent;
            bandFillColor.a            = palette.highContrast ? 0.32f : (palette.dark ? 0.22f : 0.18f);
            _lastBandPaintMetrics      = PaintThroughputGraphBandsFor(&host,
                                                                      context,
                                                                      bounds,
                                                                      _samples,
                                                                      displayedLatestValue,
                                                                      maximum,
                                                                      ThroughputGraphBandPaintOptions{
                                                                          .baseFillColor  = bandFillColor,
                                                                          .rainbowMode    = _rainbowMode,
                                                                          .perStreamBands = _perStreamBands,
                                                                          .highContrast   = palette.highContrast,
                                                                          .dark           = palette.dark,
                                                                      });
        }

        if (_samples.size() > 1u)
        {
            for (size_t index = 1u; index < _samples.size(); ++index)
            {
                const auto& previous       = _samples[index - 1u];
                const auto& current        = _samples[index];
                const double previousValue = std::max(0.0, previous.value);
                const double currentValue  = index + 1u == _samples.size() ? displayedLatestValue : std::max(0.0, current.value);
                const D2D1_POINT_2F from   = D2D1::Point2F(bounds.left + step * static_cast<float>(index - 1u),
                                                           bounds.bottom - static_cast<float>(previousValue / maximum) * (bounds.bottom - bounds.top));
                const D2D1_POINT_2F to     = D2D1::Point2F(bounds.left + step * static_cast<float>(index),
                                                           bounds.bottom - static_cast<float>(currentValue / maximum) * (bounds.bottom - bounds.top));
                const bool useRainbow      = _rainbowMode && ! palette.highContrast && current.hueDegrees >= 0.0f;
                const D2D1_COLOR_F color   = useRainbow ? ThroughputGraphColorFromHue(current.hueDegrees, palette.dark) : palette.accent;
                if (auto* brush = host.GetSolidBrush(color))
                {
                    context->DrawLine(from, to, brush, 2.0f);
                }
            }
        }
    }

    if (_secondarySamples.size() > 1u)
    {
        const float secondaryStep         = (bounds.right - bounds.left) / static_cast<float>(_secondarySamples.size() - 1u);
        const D2D1_COLOR_F secondaryColor = _secondarySeriesColor.value_or(palette.warningText);
        if (auto* secondaryBrush = host.GetSolidBrush(secondaryColor))
        {
            for (size_t index = 1u; index < _secondarySamples.size(); ++index)
            {
                const double previousValue = _secondarySamples[index - 1u];
                const double currentValue  = _secondarySamples[index];
                const D2D1_POINT_2F from   = D2D1::Point2F(bounds.left + secondaryStep * static_cast<float>(index - 1u),
                                                           bounds.bottom - static_cast<float>(previousValue / maximum) * (bounds.bottom - bounds.top));
                const D2D1_POINT_2F to     = D2D1::Point2F(bounds.left + secondaryStep * static_cast<float>(index),
                                                           bounds.bottom - static_cast<float>(currentValue / maximum) * (bounds.bottom - bounds.top));
                context->DrawLine(from, to, secondaryBrush, 1.5f);
            }
        }
    }

    if (currentValueMarkerVisible && maximum > 0.0)
    {
        const float y = bounds.bottom - static_cast<float>(displayedCurrentValue / maximum) * (bounds.bottom - bounds.top);
        if (auto* markerBrush = host.GetSolidBrush(palette.disabledText))
        {
            context->DrawLine(D2D1::Point2F(bounds.left, y), D2D1::Point2F(bounds.right, y), markerBrush, 1.0f);
        }

        if (! _currentValueLabel.empty())
        {
            constexpr float kLabelInsetDip  = 6.0f;
            constexpr float kLabelGapDip    = 8.0f;
            const float labelCenter         = (bounds.left + bounds.right) * 0.5f;
            const bool hasTrailingLabel     = ! _currentValueTrailingLabel.empty();
            const D2D1_RECT_F leadingBounds = D2D1::RectF(bounds.left + kLabelInsetDip,
                                                          bounds.top + 3.0f,
                                                          hasTrailingLabel ? labelCenter - kLabelGapDip * 0.5f : bounds.right - kLabelInsetDip,
                                                          bounds.bottom);
            if (auto* format = host.GetTextFormat(FontRole::Small, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false))
            {
                if (auto* textBrush = host.GetSolidBrush(palette.text))
                {
                    DrawHostText(host, context, _currentValueLabel, format, leadingBounds, textBrush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                }
            }

            if (hasTrailingLabel)
            {
                if (auto* format = host.GetTextFormat(FontRole::Small, DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false))
                {
                    if (auto* textBrush = host.GetSolidBrush(palette.text))
                    {
                        const D2D1_RECT_F trailingBounds =
                            D2D1::RectF(labelCenter + kLabelGapDip * 0.5f, bounds.top + 3.0f, bounds.right - kLabelInsetDip, bounds.bottom);
                        DrawHostText(host, context, _currentValueTrailingLabel, format, trailingBounds, textBrush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    }
                }
            }
        }
    }

    if (! _overlayText.empty())
    {
        if (auto* format = host.GetTextFormat(FontRole::Small, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false))
        {
            if (auto* textBrush = host.GetSolidBrush(palette.text))
            {
                DrawHostText(host, context, _overlayText, format, bounds, textBrush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }
        }
    }
}

void ThroughputGraph::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Its animated fields (W5.4): none loops; the motion settles when the last field lands.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
}

bool ThroughputGraph::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // Both fields (W5.4) advance in one call, which repaints while either moved and asks for its next wake.
    if (! _motion)
        return false;
    _motion->tickedUs                 = Detail::AnimationClockUs(nowTickMs);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // Once both have landed the block is released: the targets hold what they show.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void ThroughputGraph::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled graph (W5.4): its values land on their targets.
    if (! enabled && _motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

// Slider's motion (W5.4): the thumb's state as one level (Thumb, spring.micro), the touch halo inside it, the thumb's place
// (Position, spring.control) and the focus ring's opacity (Focus, spring.micro). Each field's target is what the slider shows,
// so a state change moves one field and Paint reads one field per quantity.
struct Slider::Motion final
{
    std::array<Detail::AnimatedFloat, static_cast<size_t>(MotionField::Count)> fields{};
    uint64_t tickedUs = 0u; // the instant of the last Tick (the Debug… readers sample there)
    // The Thumb level goes between rest and touch-pressed without the hover segment (review B, L-4: touch has no hover), set
    // when a touch press starts from rest and kept by its release (SliderThumbDirect).
    bool direct = false;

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

void Slider::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

namespace
{
// The Thumb level of each look: at rest, hovered, pressed by the mouse or a pen, pressed by a touch contact (the touch halo).
constexpr float kSliderThumbRest    = 0.0f;
constexpr float kSliderThumbHovered = 1.0f;
constexpr float kSliderThumbPressed = 2.0f;
constexpr float kSliderThumbTouched = 3.0f;

// The look a Thumb level shows, piecewise: from rest to hovered, hovered to pressed, pressed to touch-pressed (the halo grows).
// A direct look (review B, L-4: a touch press from rest and its release) skips the hover segment: from rest to pressed in one
// stretch (`press` from 0 to 1 over levels 0 to 2, the thumb's size and fill mixed from the rest look), then the halo. At the
// levels 0, 2 and 3 both forms show the same look, so a field switches form only there.
struct SliderThumbLook final
{
    float hover = 0.0f;
    float press = 0.0f;
    float halo  = 0.0f;
    bool direct = false;
};

[[nodiscard]] constexpr SliderThumbLook ResolveSliderThumbLook(float level, bool direct = false) noexcept
{
    if (direct)
    {
        const float press = Detail::ClampProgress((level - kSliderThumbRest) / (kSliderThumbPressed - kSliderThumbRest));
        return SliderThumbLook{press, press, Detail::ClampProgress(level - kSliderThumbPressed), true};
    }
    return SliderThumbLook{Detail::ClampProgress(level - kSliderThumbRest),
                           Detail::ClampProgress(level - kSliderThumbHovered),
                           Detail::ClampProgress(level - kSliderThumbPressed)};
}
// The thumb shows the hover look for a mouse or a pen over the slider, never for a touch contact (review B, L-4: touch has no
// hover, and a host keeps the control hovered after the contact lifts, until the next pointer event moves elsewhere).
[[nodiscard]] bool SliderShowsHover(const Control& slider, const ControlHost* host) noexcept
{
    return slider.IsHovered() && (! host || host->GetPointerDevice() != PointerDevice::Touch);
}
// Whether a move of the Thumb level from `shown` toward `target` (the previous target `was`) takes the direct form: a touch
// press from rest, or the release of a touch press. The form changes only at a level where both forms look the same.
[[nodiscard]] constexpr bool SliderThumbDirect(bool current, float shown, float was, float target) noexcept
{
    if (shown > kSliderThumbRest && shown < kSliderThumbPressed)
        return current;
    if (target == kSliderThumbTouched)
        return shown <= kSliderThumbRest || current;
    return target == kSliderThumbRest && was == kSliderThumbTouched;
}
// The class the Thumb level lands and advances as (W5.14): the fade of the thumb's and the chrome's color, whose size
// Slider::ThumbSizeLevel puts at its end under MotionMode::Reduce. High Contrast draws one color at every level, so there the
// level moves a size alone.
[[nodiscard]] constexpr MotionClass SliderThumbMotionClass(const ThemePalette& theme) noexcept
{
    return theme.highContrast ? MotionClass::Spatial : MotionClass::Fade;
}
// The plain Thumb level that shows the inner thumb at the size a direct `level` shows (W5.4 fixes 2, L1): a direct level
// between rest and pressed shows a size between the rest and pressed sizes, which the plain form shows between rest and
// hovered. Other levels look the same in both forms.
[[nodiscard]] constexpr float SliderThumbPlainLevel(float level) noexcept
{
    if (level <= kSliderThumbRest || level >= kSliderThumbPressed)
        return level;
    const float size = kSliderThumbDiameterDip + ((kSliderThumbPressedDiameterDip - kSliderThumbDiameterDip) * (level / kSliderThumbPressed));
    return (size - kSliderThumbDiameterDip) / (kSliderThumbHoverDiameterDip - kSliderThumbDiameterDip);
}
} // namespace

void Slider::SetOrientation(SliderOrientation orientation) noexcept
{
    // W4.10: the reach follows the orientation (GetPaintOverhang); the slider as drawn now leaves the view with the change.
    if (ControlHost* const host = GetHost(); host && orientation != _orientation)
    {
        PaintExtentAccess::AddToRegion(*host, *this, false);
        PaintExtentAccess::ExtentChanged(*this);
    }
    // The hit band follows the orientation (GetHitBounds).
    AssignAccess::Assign(*this, HitRevisionSite::SliderOrientation, _orientation, orientation, Affects::Paint | Affects::Hit, []() noexcept {});
}

SliderOrientation Slider::GetOrientation() const noexcept
{
    return _orientation;
}

void Slider::SetMinimum(double minimum) noexcept
{
    if (! std::isfinite(minimum) || ! std::isfinite((std::max)(_maximum, minimum) - minimum))
        return;
    Assign(_minimum,
           minimum,
           Affects::Paint | Affects::SemanticValue,
           [this]() noexcept
    {
        if (_maximum < _minimum)
        {
            _maximum = _minimum;
        }
        for (double& tick : _tickMarks)
        {
            tick = ClampValue(tick);
        }
        std::ranges::sort(_tickMarks);
        _value = ClampValue(_value);
        SnapDisplayedValue();
    });
}

double Slider::GetMinimum() const noexcept
{
    return _minimum;
}

void Slider::SetMaximum(double maximum) noexcept
{
    if (! std::isfinite(maximum) || ! std::isfinite((std::max)(maximum, _minimum) - _minimum))
        return;
    Assign(_maximum,
           (std::max)(maximum, _minimum),
           Affects::Paint | Affects::SemanticValue,
           [this]() noexcept
    {
        for (double& tick : _tickMarks)
        {
            tick = ClampValue(tick);
        }
        std::ranges::sort(_tickMarks);
        _value = ClampValue(_value);
        SnapDisplayedValue();
    });
}

double Slider::GetMaximum() const noexcept
{
    return _maximum;
}

void Slider::SetValue(double value) noexcept
{
    if (! std::isfinite(value))
        return;
    const double clamped = ClampValue(value);
    // The value the slider has changes nothing (W5.4): an application that echoes the value back from its change handler
    // (two-way binding) keeps the thumb's motion toward it. A different value snaps, by contract.
    if (IsSameValueTarget(clamped))
        return;
    Assign(_value, clamped, Affects::Paint | Affects::SemanticValue, [this]() noexcept { SnapDisplayedValue(); });
}

bool Slider::RequestValue(ControlHost& host, double value) noexcept
{
    if (! IsEnabled() || _dragging || ! std::isfinite(value) || value < _minimum || value > _maximum)
        return false;
    SetValueInternal(&host, value, true, true);
    return true;
}

double Slider::GetValue() const noexcept
{
    return _value;
}

void Slider::SetStep(double step) noexcept
{
    if (! std::isfinite(step))
        return;
    const double next = (std::max)(step, 0.0001);
    // UI Automation's small and large changes; neither is painted.
    Assign(std::tie(_step, _largeStep), std::tuple<double, double>(next, (std::max)(_largeStep, next)), Affects::SemanticValue);
}

double Slider::GetStep() const noexcept
{
    return _step;
}

void Slider::SetLargeStep(double step) noexcept
{
    if (! std::isfinite(step))
        return;
    Assign(_largeStep, (std::max)(step, _step), Affects::SemanticValue);
}

double Slider::GetLargeStep() const noexcept
{
    return _largeStep;
}

void Slider::PublishRangeState() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RequestInvalidate();
    if (! lifetime.expired())
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
}

void Slider::SetTickMarks(std::vector<double> tickMarks)
{
    for (double& tick : tickMarks)
    {
        tick = ClampValue(tick);
    }
    std::ranges::sort(tickMarks);
    Assign(_tickMarks, std::move(tickMarks), Affects::Paint);
}

std::span<const double> Slider::GetTickMarks() const noexcept
{
    return _tickMarks;
}

void Slider::SetOnChange(std::function<void(SliderChange)> onChange)
{
    ReplaceControlCallback(_onChange, std::move(onChange));
}
void Slider::NotifyChange(SliderChangePhase phase, bool notifyLegacy) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    try
    {
        const Failure::Scope failureScope;
        const auto life    = GetLifetimeToken();
        const auto legacy  = _onValueChanged;
        const auto changed = _onChange;
        const double value = _value;
        if (notifyLegacy && legacy)
            (*legacy)(value);
        if (! life.expired() && changed)
            (*changed)({phase, value});
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    // The value is the slider's own record (W8.2): a mark, not a whole-window build.
    if (! lifetime.expired())
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
}

void Slider::SetOnValueChanged(std::function<void(double)> onValueChanged)
{
    ReplaceControlCallback(_onValueChanged, std::move(onValueChanged));
}

double Slider::ClampValue(double value) const noexcept
{
    if (_maximum <= _minimum)
    {
        return _minimum;
    }
    if (! std::isfinite(value))
        return _value;
    return (std::clamp)(value, _minimum, _maximum);
}

Slider::Motion& Slider::EnsureMotion() noexcept
{
    if (Detail::EnsureMotionBlock(_motion))
    {
        _motion->fields[static_cast<size_t>(MotionField::Thumb)] = Detail::AnimatedFloat(MotionRest(MotionField::Thumb), Detail::MotionToken::SpringMicro);
        _motion->fields[static_cast<size_t>(MotionField::Position)] =
            Detail::AnimatedFloat(MotionRest(MotionField::Position), Detail::MotionToken::SpringControl);
        _motion->fields[static_cast<size_t>(MotionField::Focus)] = Detail::AnimatedFloat(MotionRest(MotionField::Focus), Detail::MotionToken::SpringMicro);
    }
    return *_motion;
}

float Slider::MotionRest(MotionField field) const noexcept
{
    if (field == MotionField::Thumb)
        return static_cast<float>(_motionRest);
    if (field == MotionField::Focus)
        return HasFocus() ? 1.0f : 0.0f;
    return static_cast<float>(GetRestNormalizedValue());
}

float Slider::MotionValueOf(MotionField field) const noexcept
{
    if (! _motion)
        return MotionRest(field);
    const Detail::AnimatedFloat& value = _motion->fields[static_cast<size_t>(field)];
    if (value.IsAtRest())
        return MotionRest(field);
    const ControlHost* const host = GetHost();
    return host ? value.Value(*host) : value.Target();
}

float Slider::DebugMotionValueOf(MotionField field) const noexcept
{
    if (! _motion)
        return MotionRest(field);
    const Detail::AnimatedFloat& value = _motion->fields[static_cast<size_t>(field)];
    if (value.IsAtRest())
        return MotionRest(field);
    return value.Sample((std::max)(_motion->tickedUs, value.Motion().StartUs())).value;
}

float Slider::ThumbSizeLevel() const noexcept
{
    // Where the policy refuses movements a size is at its end (the rule at Button::Paint's text offset).
    const ControlHost* const host = GetHost();
    return host && ! Detail::HostMotionPolicy(*host).Allows(MotionClass::Spatial) ? MotionRest(MotionField::Thumb) : MotionValueOf(MotionField::Thumb);
}

void Slider::MoveMotion(MotionField field, float target) noexcept
{
    // The Thumb level and the Focus ring move here; Position moves in SetValueInternal. Focus is moved before the control's focus
    // changes (OnFocusChanged), so its rest is still the focus before the change.
    ControlHost* const host = GetHost();
    const bool land         = field == MotionField::Thumb && host ? Detail::StateChangeLandsAtOnce(host, *this, SliderThumbMotionClass(host->GetTheme()))
                                                                  : Detail::ColorChangeLandsAtOnce(host, *this);
    const float rest        = MotionRest(field);
    const float shown       = MotionValueOf(field);
    if (field == MotionField::Thumb)
        _motionRest = static_cast<uint8_t>(target);
    if (! _motion)
    {
        // No block: the slider shows its targets already. A change that lands needs none.
        if (rest == target)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            RequestInvalidate();
            return;
        }
        static_cast<void>(EnsureMotion());
        _motion->fields[static_cast<size_t>(field)].Snap(rest);
    }
    // The direct (touch) form is for a touch target only (W5.4 fixes 2, L1): a mouse or pen target (hovered, pressed) drops it
    // and the motion goes on from the size shown, from the plain level that shows it, so nothing jumps then or when the block
    // is freed.
    if (field == MotionField::Thumb && _motion->direct && (target == kSliderThumbHovered || target == kSliderThumbPressed))
    {
        _motion->direct = false;
        if (const float plain = SliderThumbPlainLevel(shown); plain != shown)
            _motion->fields[static_cast<size_t>(field)].Snap(plain);
    }
    else if (field == MotionField::Thumb)
        _motion->direct = SliderThumbDirect(_motion->direct, shown, rest, target);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fields[static_cast<size_t>(field)], target, Detail::MotionToken::SpringMicro, land));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void Slider::ReleaseMotionAtNextTick() noexcept
{
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void Slider::SnapMotion() noexcept
{
    _motionRest = static_cast<uint8_t>(_dragging ? (_touchDragging ? kSliderThumbTouched : kSliderThumbPressed)
                                                 : (SliderShowsHover(*this, GetHost()) ? kSliderThumbHovered : kSliderThumbRest));
    if (! _motion)
        return;
    _motion->fields[static_cast<size_t>(MotionField::Thumb)].Snap(MotionRest(MotionField::Thumb));
    _motion->fields[static_cast<size_t>(MotionField::Focus)].Snap(MotionRest(MotionField::Focus));
    SnapDisplayedValue();
}

void Slider::OnFocusChanged(ControlHost& host, bool focused)
{
    // The ring fades in or out (W5.4): moved from the focus before the change, which Control::OnFocusChanged then records. The
    // move can run the application's code, which may destroy the slider (W5.4 fixes 2, M1).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (focused != HasFocus())
        MoveMotion(MotionField::Focus, focused ? 1.0f : 0.0f);
    if (lifetime.expired())
        return;
    Control::OnFocusChanged(host, focused);
}

double Slider::GetRestNormalizedValue() const noexcept
{
    if (_maximum <= _minimum)
    {
        return 0.0;
    }
    return (std::clamp)((_value - _minimum) / (_maximum - _minimum), 0.0, 1.0);
}

double Slider::GetDisplayedNormalizedValue() const noexcept
{
    // At rest exactly the value's place; while the position moves (W5.4, spring.control) its sample at the host's clock, its
    // trace of overshoot held inside the track.
    if (_maximum <= _minimum)
        return 0.0;
    return (std::clamp)(static_cast<double>(MotionValueOf(MotionField::Position)), 0.0, 1.0);
}

void Slider::SnapDisplayedValue() noexcept
{
    if (! _motion)
        return;
    _motion->fields[static_cast<size_t>(MotionField::Position)].Snap(MotionRest(MotionField::Position));
    ReleaseMotionAtNextTick();
}

void Slider::SyncInteractionVisuals(ControlHost& host) noexcept
{
    const auto lifetime             = GetLifetimeToken();
    ControlHost* const originalHost = GetHost();
    MoveMotion(MotionField::Thumb,
               _dragging ? (_touchDragging ? kSliderThumbTouched : kSliderThumbPressed)
                         : (SliderShowsHover(*this, GetHost()) ? kSliderThumbHovered : kSliderThumbRest));
    if (lifetime.expired() || GetHost() != originalHost)
        return;
    Invalidate(host);
}

// "Same target" absorbs floating noise, well below the smallest step (0.0001), so a minimum step still moves.
bool Slider::IsSameValueTarget(double clamped) const noexcept
{
    return std::fabs(clamped - _value) <= (std::min)(0.0001, _step * 1.0e-3);
}
void Slider::SetValueInternal(ControlHost* host, double value, bool notifyChanged, bool animatePosition) noexcept
{
    if (! std::isfinite(value))
        return;
    const double clamped = ClampValue(value);
    const auto position  = static_cast<size_t>(MotionField::Position);
    if (IsSameValueTarget(clamped))
    {
        // The same target while the thumb still moves. SetValue never gets here with it (the same value changes nothing and
        // keeps the motion); a drag that follows the pointer exactly (no animation) lands a jump still in flight here.
        if (! animatePosition && _motion && ! _motion->fields[position].IsAtRest())
        {
            SnapDisplayedValue();
            RequestInvalidate();
        }
        return;
    }

    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // The position moves (W5.4, spring.control) from where it shows now, its velocity kept, for a keyboard or UI Automation
    // edit and a pointer press that jumps the thumb. A drag follows the pointer exactly from its first move on (review B, M-2:
    // a retarget per move would trail the pointer for the whole drag), as SetValue does (by contract) and any change that lands
    // (no host, reduced motion, a hidden or disabled slider): a jump still in flight lands there.
    const bool travelling = _motion && ! _motion->fields[position].IsAtRest();
    const bool lands      = ! host || Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial);
    const bool animate    = ! lands && animatePosition;
    if (animate)
        static_cast<void>(EnsureMotion()); // before the value changes: the position starts where the thumb shows
    _value = clamped;
    if (animate)
    {
        static_cast<void>(Detail::MoveAnimated(
            *this, _motion->fields[position], MotionRest(MotionField::Position), Detail::MotionToken::SpringControl, false, Affects::None));
    }
    else
    {
        SnapDisplayedValue();
        if (animatePosition || travelling)
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringControl);
    }
    if (lifetime.expired())
        return;
    if (host)
    {
        Invalidate(*host);
    }
    else
    {
        RequestInvalidate();
    }

    if (lifetime.expired())
        return;
    if (notifyChanged)
        NotifyChange(_dragging ? SliderChangePhase::Preview : SliderChangePhase::Commit, true);
    if (! notifyChanged && ! lifetime.expired())
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Value);
}

D2D1_POINT_2F Slider::GetThumbCenter() const noexcept
{
    const D2D1_RECT_F track = GetTrackRect();
    const double normalized = GetDisplayedNormalizedValue();
    if (_orientation == SliderOrientation::Vertical)
    {
        const float available = (std::max)(0.0f, track.bottom - track.top);
        return D2D1::Point2F((track.left + track.right) * 0.5f, track.bottom - static_cast<float>(normalized) * available);
    }

    const float available = (std::max)(0.0f, track.right - track.left);
    const float progress  = IsRightToLeft() ? static_cast<float>(1.0 - normalized) : static_cast<float>(normalized);
    return D2D1::Point2F(track.left + (available * progress), (track.top + track.bottom) * 0.5f);
}

float Slider::ResolveInnerThumbDiameter() const noexcept
{
    // Piecewise on the Thumb level (W5.4): rest to hovered, then hovered to pressed; a direct look from rest to pressed.
    const SliderThumbLook look = ResolveSliderThumbLook(ThumbSizeLevel(), _motion && _motion->direct);
    if (look.direct)
        return std::lerp(kSliderThumbDiameterDip, kSliderThumbPressedDiameterDip, look.press);
    if (look.press > 0.0f)
        return std::lerp(kSliderThumbHoverDiameterDip, kSliderThumbPressedDiameterDip, look.press);
    return std::lerp(kSliderThumbDiameterDip, kSliderThumbHoverDiameterDip, look.hover);
}

float Slider::ResolveHaloDiameter(const D2D1_RECT_F& bounds) const noexcept
{
    const float maxDiameter = (std::max)(0.0f, (std::min)(bounds.right - bounds.left, bounds.bottom - bounds.top) - 2.0f);
    return (std::min)(kSliderChromeDiameterDip, maxDiameter);
}

D2D1_COLOR_F Slider::ResolveChromeColor(const ThemePalette& theme) const noexcept
{
    if (theme.highContrast)
    {
        return IsEnabled() ? theme.borderStrong : theme.disabledText;
    }

    // Piecewise on the Thumb level (W5.4): rest to hovered, then hovered to pressed; a direct look from rest to pressed.
    const SliderThumbLook look = ResolveSliderThumbLook(MotionValueOf(MotionField::Thumb), _motion && _motion->direct);
    // The chrome at each level is a fixed blend; between two levels it is a moving color (noted, W5.4 H1).
    const auto at = [&](float mix) noexcept
    {
        D2D1_COLOR_F chrome = BlendColor(theme.surfaceBackground, theme.text, mix);
        if (! IsEnabled())
            chrome = BlendColor(chrome, theme.windowBackground, 0.45f);
        chrome.a = 1.0f;
        return chrome;
    };
    const D2D1_COLOR_F hovered = at(theme.dark ? 0.44f : 0.16f);
    if (look.direct)
        return Detail::MixMotionColor(at(theme.dark ? 0.32f : 0.10f), at(theme.dark ? 0.52f : 0.22f), look.press);
    return look.press > 0.0f ? Detail::MixMotionColor(hovered, at(theme.dark ? 0.52f : 0.22f), look.press)
                             : Detail::MixMotionColor(at(theme.dark ? 0.32f : 0.10f), hovered, look.hover);
}

D2D1_RECT_F Slider::GetTrackRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    if (_orientation == SliderOrientation::Vertical)
    {
        const float centerX = (bounds.left + bounds.right) * 0.5f;
        return D2D1::RectF(centerX - (kSliderTrackThicknessDip * 0.5f),
                           bounds.top + kSliderTrackInsetDip,
                           centerX + (kSliderTrackThicknessDip * 0.5f),
                           bounds.bottom - kSliderTrackInsetDip);
    }

    const float centerY = (bounds.top + bounds.bottom) * 0.5f;
    return D2D1::RectF(bounds.left + kSliderTrackInsetDip,
                       centerY - (kSliderTrackThicknessDip * 0.5f),
                       bounds.right - kSliderTrackInsetDip,
                       centerY + (kSliderTrackThicknessDip * 0.5f));
}

D2D1_RECT_F Slider::GetThumbRect() const noexcept
{
    const D2D1_POINT_2F center = GetThumbCenter();
    const float radius         = ResolveInnerThumbDiameter() * 0.5f;
    return D2D1::RectF(center.x - radius, center.y - radius, center.x + radius, center.y + radius);
}

D2D1_RECT_F Slider::GetInnerThumbRect() const noexcept
{
    return GetThumbRect();
}

D2D1_RECT_F Slider::GetHaloRect() const noexcept
{
    const D2D1_POINT_2F center = GetThumbCenter();
    const float radius         = ResolveHaloDiameter(GetBounds()) * 0.5f;
    return D2D1::RectF(center.x - radius, center.y - radius, center.x + radius, center.y + radius);
}

D2D1_RECT_F Slider::GetTouchHaloRect() const noexcept
{
    // Grows from the chrome disc to the grab area with a touch press, and shrinks back after the drag (W5.4: the Thumb level's
    // last stretch, from pressed to touch-pressed).
    const D2D1_POINT_2F center = GetThumbCenter();
    const float touch          = ResolveSliderThumbLook(ThumbSizeLevel()).halo;
    const float diameter       = std::lerp(ResolveHaloDiameter(GetBounds()), kSliderTouchHaloDiameterDip, touch);
    const float radius         = diameter * 0.5f;
    return D2D1::RectF(center.x - radius, center.y - radius, center.x + radius, center.y + radius);
}

PaintOverhang Slider::GetPaintOverhang(const ControlHost& host) const noexcept
{
    // On a very short axis the inset track endpoints can cross. Include both endpoints and the largest thumb or focus ring.
    // The touch halo is clipped to the bounds, and the cross-axis bound also includes the stroked ticks.
    PaintOverhang reach      = Control::GetPaintOverhang(host);
    const D2D1_RECT_F bounds = GetBounds();
    const D2D1_RECT_F track  = GetTrackRect();
    const float radius       = (std::max)(kSliderThumbHoverDiameterDip * 0.5f, ResolveHaloDiameter(bounds) * 0.5f + 3.0f);
    const float crossRadius  = (std::max)(radius, kSliderTrackThicknessDip * 0.5f + kSliderTickLengthDip + 0.5f);
    if (_orientation == SliderOrientation::Vertical)
    {
        const float crossOverhang = crossRadius - (bounds.right - bounds.left) * 0.5f;
        reach.left                = (std::max)(reach.left, crossOverhang);
        reach.right               = (std::max)(reach.right, crossOverhang);
        reach.top                 = (std::max)(reach.top, bounds.top - (std::min)(track.top, track.bottom) + radius);
        reach.bottom              = (std::max)(reach.bottom, (std::max)(track.top, track.bottom) - bounds.bottom + radius);
    }
    else
    {
        const float crossOverhang = crossRadius - (bounds.bottom - bounds.top) * 0.5f;
        reach.top                 = (std::max)(reach.top, crossOverhang);
        reach.bottom              = (std::max)(reach.bottom, crossOverhang);
        reach.left                = (std::max)(reach.left, bounds.left - (std::min)(track.left, track.right) + radius);
        reach.right               = (std::max)(reach.right, (std::max)(track.left, track.right) - bounds.right + radius);
    }
    return reach;
}

D2D1_RECT_F Slider::GetHitBounds() const noexcept
{
    const D2D1_RECT_F bounds = Control::GetHitBounds();
    const float half         = kSliderHitExtentDip * 0.5f;
    if (_orientation == SliderOrientation::Vertical)
    {
        const float centerX = (bounds.left + bounds.right) * 0.5f;
        return D2D1::RectF((std::max)(bounds.left, centerX - half), bounds.top, (std::min)(bounds.right, centerX + half), bounds.bottom);
    }

    const float centerY = (bounds.top + bounds.bottom) * 0.5f;
    return D2D1::RectF(bounds.left, (std::max)(bounds.top, centerY - half), bounds.right, (std::min)(bounds.bottom, centerY + half));
}

D2D1_RECT_F Slider::GetFillRect() const noexcept
{
    const D2D1_RECT_F track    = GetTrackRect();
    const D2D1_POINT_2F center = GetThumbCenter();
    if (_orientation == SliderOrientation::Vertical)
    {
        return D2D1::RectF(track.left, center.y, track.right, track.bottom);
    }

    return IsRightToLeft() ? D2D1::RectF(center.x, track.top, track.right, track.bottom) : D2D1::RectF(track.left, track.top, center.x, track.bottom);
}

void Slider::UpdateValueFromPoint(ControlHost& host, D2D1_POINT_2F point, bool animate) noexcept
{
    D2D1_POINT_2F mapped = point;
    if (_orientation == SliderOrientation::Vertical)
    {
        mapped.y -= _dragThumbPointerOffsetDip;
    }
    else
    {
        mapped.x -= _dragThumbPointerOffsetDip;
    }

    const D2D1_RECT_F track = GetTrackRect();
    double normalized       = 0.0;
    if (_orientation == SliderOrientation::Vertical)
    {
        const float extent = (std::max)(1.0f, track.bottom - track.top);
        normalized         = (track.bottom - mapped.y) / extent;
    }
    else
    {
        const float extent = (std::max)(1.0f, track.right - track.left);
        const double raw   = (mapped.x - track.left) / extent;
        normalized         = IsRightToLeft() ? (1.0 - raw) : raw;
    }

    const double nextValue = _minimum + ((std::clamp)(normalized, 0.0, 1.0) * (_maximum - _minimum));
    SetValueInternal(&host, nextValue, true, animate);
}

void Slider::Paint(ControlHost& host) const
{
    Debug::Perf::Scope sliderPaintPerf(L"dxui.slider.paint");

    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    // An in-between thumb, chrome or halo color is drawn through the frame's transition brushes, never kept (W5.4); only those
    // are noted (MixMotionColor), so the track, fill and tick colors come from the keyed brushes also while the value moves.
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const auto& theme          = host.GetTheme();
    const bool enabled         = IsEnabled();
    const D2D1_RECT_F track    = GetTrackRect();
    const D2D1_RECT_F fill     = GetFillRect();
    const D2D1_RECT_F thumb    = GetThumbRect();
    const D2D1_POINT_2F center = GetThumbCenter();
    const SliderThumbLook look = ResolveSliderThumbLook(MotionValueOf(MotionField::Thumb), _motion && _motion->direct);
    const D2D1_COLOR_F trackColor =
        theme.highContrast ? theme.borderDefault : D2D1::ColorF(theme.text.r, theme.text.g, theme.text.b, theme.dark ? 0.36f : 0.26f);
    const D2D1_COLOR_F fillColor = enabled ? theme.accent : BlendColor(theme.disabledText, theme.windowBackground, theme.dark ? 0.45f : 0.35f);
    D2D1_COLOR_F thumbFill       = fillColor;
    if (enabled && ! theme.highContrast)
    {
        // Piecewise on the Thumb level (W5.4): rest to hovered, then hovered to pressed; a direct look from rest to pressed.
        if (look.direct)
            thumbFill = Detail::MixMotionColor(theme.accent, theme.accentPressed, look.press);
        else
            thumbFill = look.press > 0.0f ? Detail::MixMotionColor(theme.accentHover, theme.accentPressed, look.press)
                                          : Detail::MixMotionColor(theme.accent, theme.accentHover, look.hover);
    }
    // The halo's opacity fades with the level of a press. (Of a release under MotionMode::Reduce nothing shows: the halo's size is
    // at rest at once, and the opaque chrome disc covers the rest of the fade.) The High Contrast ring has none, only its size.
    const float touch           = theme.highContrast ? ResolveSliderThumbLook(ThumbSizeLevel()).halo : look.halo;
    const float trackRadius     = kSliderTrackThicknessDip * 0.5f;
    const D2D1_COLOR_F noStroke = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    DrawRoundedRect(host, track, trackColor, noStroke, trackRadius);
    if (fill.right > fill.left && fill.bottom > fill.top)
    {
        DrawRoundedRect(host, fill, fillColor, noStroke, trackRadius);
    }

    if (! _tickMarks.empty())
    {
        for (double tick : _tickMarks)
        {
            if (_maximum <= _minimum)
            {
                break;
            }

            const float normalized = static_cast<float>((tick - _minimum) / (_maximum - _minimum));
            if (_orientation == SliderOrientation::Vertical)
            {
                // W5.13: a hairline on whole device pixels across its width.
                const float y = HairlineCenterDip(host, track.bottom - (normalized * (track.bottom - track.top)));
                DrawLineWithColor(host,
                                  D2D1::Point2F(track.left - kSliderTickLengthDip, y),
                                  D2D1::Point2F(track.left - 1.0f, y),
                                  theme.borderDefault,
                                  HairlineWidthDip(host));
            }
            else
            {
                const float progress = IsRightToLeft() ? (1.0f - normalized) : normalized;
                const float x        = HairlineCenterDip(host, track.left + (progress * (track.right - track.left)));
                DrawLineWithColor(host,
                                  D2D1::Point2F(x, track.bottom + 1.0f),
                                  D2D1::Point2F(x, track.bottom + kSliderTickLengthDip),
                                  theme.borderDefault,
                                  HairlineWidthDip(host));
            }
        }
    }

    if (touch > 0.0f)
    {
        // Constrain only the extra touch feedback; ancestor viewport and host clips stay stacked, ScrollPanel's transform included.
        dc->PushAxisAlignedClip(GetBounds(), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
        auto restoreClip = wil::scope_exit([dc] { dc->PopAxisAlignedClip(); });
#if defined(_DEBUG)
        const PaintExtentAccess::ShapeClipScope noteClip(host, GetBounds());
#endif
        const D2D1_RECT_F touchHalo = GetTouchHaloRect();
        const float touchRadius     = (touchHalo.right - touchHalo.left) * 0.5f;
        if (theme.highContrast)
        {
            const float ringRadius = touchRadius - (kSliderTouchHaloRingWidthDip * 0.5f);
            DrawEllipseWithColor(
                host, D2D1::Ellipse(center, ringRadius, ringRadius), ResolveHighContrastMark(theme, theme.selectionFill), kSliderTouchHaloRingWidthDip);
        }
        else
        {
            D2D1_COLOR_F haloColor = theme.accent;
            haloColor.a            = kSliderTouchHaloOpacity * touch;
            if (touch < 1.0f)
                TransitionBrushScope::Note(haloColor); // fading in or out: in between
            FillEllipseWithColor(host, D2D1::Ellipse(center, touchRadius, touchRadius), haloColor);
        }
    }

    const D2D1_RECT_F chrome = GetHaloRect();
    const float chromeRadius = (chrome.right - chrome.left) * 0.5f;
    Detail::NoteMotionOffsetPaint(
        _motion && (! _motion->fields[static_cast<size_t>(MotionField::Position)].IsAtRest() || ThumbSizeLevel() != MotionRest(MotionField::Thumb)));
    const D2D1_ELLIPSE chromeEllipse = D2D1::Ellipse(center, chromeRadius, chromeRadius);
    FillEllipseWithColor(host, chromeEllipse, ResolveChromeColor(theme));

    const float thumbRadius         = (thumb.right - thumb.left) * 0.5f;
    const D2D1_ELLIPSE thumbEllipse = D2D1::Ellipse(center, thumbRadius, thumbRadius);
    FillEllipseWithColor(host, thumbEllipse, thumbFill);
    // The ring fades in and out with the Focus field (W5.4: spring.micro opacity) while the keyboard cue shows; in High
    // Contrast it is drawn at its target.
    const float focus = Detail::PaintedColorProgress(theme, Detail::ClampProgress(MotionValueOf(MotionField::Focus)), MotionRest(MotionField::Focus));
    if ((HasFocus() || focus > 0.0f) && host.IsKeyboardFocusVisible())
    {
        PaintFocusRing(host, chrome, chromeRadius, focus);
    }
}

void Slider::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Its animated fields (W5.4): none loops; the motion settles when the last field lands.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
}

bool Slider::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // Every animated field (W5.4) advances in one call, which repaints while any moved and asks for its next wake.
    if (! _motion)
        return false;
    _motion->tickedUs                 = Detail::AnimationClockUs(nowTickMs);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    auto& fields                      = _motion->fields;
    Detail::LandColorsThatNeverMix(host.GetTheme(), fields[static_cast<size_t>(MotionField::Focus)]);
    Detail::MovedAs thumb(fields[static_cast<size_t>(MotionField::Thumb)], SliderThumbMotionClass(host.GetTheme()));
    const bool more = Detail::AdvanceAnimated(
        *this, host, nowTickMs, thumb, fields[static_cast<size_t>(MotionField::Position)], fields[static_cast<size_t>(MotionField::Focus)]);
    // Once every field has landed the block is released: _motionRest and the value hold each field's target.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

bool Slider::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (! IsEnabled() || rightButton || ! PointInRect(GetHitBounds(), point))
    {
        return false;
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    ++_dragEpoch;
    _dragInitialValue          = _value;
    _dragging                  = true;
    _touchDragging             = host.GetPointerDetails().device == PointerDevice::Touch;
    const D2D1_POINT_2F center = GetThumbCenter();
    // Grab uses the unpainted 48 DIP hit band, not the painted halo or inner thumb.
    const float grabRadius = kSliderHitExtentDip * 0.5f;
    const float deltaX     = point.x - center.x;
    const float deltaY     = point.y - center.y;
    if ((deltaX * deltaX) + (deltaY * deltaY) <= (grabRadius * grabRadius))
    {
        _dragThumbPointerOffsetDip = _orientation == SliderOrientation::Vertical ? deltaY : deltaX;
    }
    else
    {
        _dragThumbPointerOffsetDip = 0.0f;
    }
    const auto lifetime             = GetLifetimeToken();
    ControlHost* const originalHost = GetHost();
    host.CaptureMouse(this);
    if (lifetime.expired() || GetHost() != originalHost || (originalHost && host.GetCapturedControl() != this))
        return true;
    SyncInteractionVisuals(host);
    if (lifetime.expired() || GetHost() != originalHost)
        return true;
    // A press that jumps the thumb moves it under spring.control (W5.4); the drag then follows from where it travels.
    UpdateValueFromPoint(host, point, true);
    return true;
}

bool Slider::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    if (! _dragging)
    {
        // A mouse or pen moving over a slider a touch left hovered shows the hover look now (SliderShowsHover).
        if (_motionRest != static_cast<uint8_t>(SliderShowsHover(*this, &host) ? kSliderThumbHovered : kSliderThumbRest))
            SyncInteractionVisuals(host);
        return false;
    }

    UpdateValueFromPoint(host, point);
    return true;
}

bool Slider::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! _dragging)
    {
        return false;
    }

    const auto life                 = GetLifetimeToken();
    ControlHost* const originalHost = GetHost();
    const auto dragEpoch            = _dragEpoch;
    // A release with no move since a press that jumped the thumb lets that jump finish; after a move the thumb is at rest
    // under the pointer and follows it exactly.
    UpdateValueFromPoint(host, point, _motion && ! _motion->fields[static_cast<size_t>(MotionField::Position)].IsAtRest());
    // The preview callback may cancel, restart, detach or transfer capture.
    // An older release must never end the newer gesture.
    if (life.expired() || GetHost() != originalHost || _dragEpoch != dragEpoch || ! _dragging)
        return true;
    if (ControlCaptureAccess::GestureOwner(host) != this)
    {
        OnCaptureLost(host);
        return true;
    }
    ++_dragEpoch;
    _dragging                  = false;
    _touchDragging             = false;
    _dragThumbPointerOffsetDip = 0.0f;
    host.ReleaseMouseCapture();
    if (life.expired() || GetHost() != originalHost)
        return true;
    SyncInteractionVisuals(host);
    if (life.expired() || GetHost() != originalHost)
        return true;
    Invalidate(host);
    if (life.expired() || GetHost() != originalHost)
        return true;
    NotifyChange(SliderChangePhase::Commit, false);
    return true;
}

bool Slider::OnKeyDown(ControlHost& host, UINT virtualKey, UINT /*modifiers*/)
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

    switch (virtualKey)
    {
        case VK_HOME: SetValueInternal(&host, _minimum, true, true); return true;
        case VK_END: SetValueInternal(&host, _maximum, true, true); return true;
        case VK_PRIOR: SetValueInternal(&host, _value + _largeStep, true, true); return true;
        case VK_NEXT: SetValueInternal(&host, _value - _largeStep, true, true); return true;
        case VK_UP:
            if (_orientation == SliderOrientation::Vertical)
            {
                SetValueInternal(&host, _value + _step, true, true);
                return true;
            }
            break;
        case VK_DOWN:
            if (_orientation == SliderOrientation::Vertical)
            {
                SetValueInternal(&host, _value - _step, true, true);
                return true;
            }
            break;
        case VK_LEFT:
            if (_orientation == SliderOrientation::Horizontal)
            {
                SetValueInternal(&host, _value + (IsRightToLeft() ? _step : -_step), true, true);
                return true;
            }
            break;
        case VK_RIGHT:
            if (_orientation == SliderOrientation::Horizontal)
            {
                SetValueInternal(&host, _value + (IsRightToLeft() ? -_step : _step), true, true);
                return true;
            }
            break;
        default: break;
    }

    return false;
}

void Slider::OnHoverChanged(ControlHost& host, bool hovered)
{
    Control::OnHoverChanged(host, hovered);
    SyncInteractionVisuals(host);
}

void Slider::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps ticking on a disabled slider (W5.4): its fields land on its state.
    SnapMotion();
}

void Slider::OnCaptureLost(ControlHost& host)
{
    if (_dragging)
    {
        ++_dragEpoch;
        _dragging                  = false;
        _touchDragging             = false;
        _dragThumbPointerOffsetDip = 0.0f;
        _value                     = ClampValue(_dragInitialValue);
        SnapMotion();
        Invalidate(host);
        NotifyChange(SliderChangePhase::Cancel, true);
    }
}

#if DXUI_ENABLE_DIAGNOSTICS
D2D1_RECT_F Slider::DebugGetTrackRect() const noexcept
{
    return GetTrackRect();
}

D2D1_RECT_F Slider::DebugGetThumbRect() const noexcept
{
    return GetThumbRect();
}

D2D1_RECT_F Slider::DebugGetInnerThumbRect() const noexcept
{
    return GetInnerThumbRect();
}

D2D1_RECT_F Slider::DebugGetHaloRect() const noexcept
{
    return GetHaloRect();
}

D2D1_RECT_F Slider::DebugGetFillRect() const noexcept
{
    return GetFillRect();
}

// W5.4: the Thumb level's stretches, sampled at the host's animation clock (the shared motion probe observes their motion).
float Slider::DebugGetHoverAnimationProgress() const noexcept
{
    return ResolveSliderThumbLook(DebugMotionValueOf(MotionField::Thumb), _motion && _motion->direct).hover;
}

float Slider::DebugGetPressAnimationProgress() const noexcept
{
    return ResolveSliderThumbLook(DebugMotionValueOf(MotionField::Thumb), _motion && _motion->direct).press;
}

D2D1_RECT_F Slider::DebugGetTouchHaloRect() const noexcept
{
    return GetTouchHaloRect();
}

float Slider::DebugGetTouchHaloProgress() const noexcept
{
    return ResolveSliderThumbLook(DebugMotionValueOf(MotionField::Thumb)).halo;
}

double Slider::DebugGetDisplayedValue() const noexcept
{
    if (_maximum <= _minimum || ! _motion || _motion->fields[static_cast<size_t>(MotionField::Position)].IsAtRest())
        return _value;
    return _minimum + (std::clamp)(static_cast<double>(DebugMotionValueOf(MotionField::Position)), 0.0, 1.0) * (_maximum - _minimum);
}
#endif

// --- TagPicker ---

namespace
{
[[nodiscard]] wchar_t ToLowerTagPickerChar(wchar_t ch) noexcept
{
    return static_cast<wchar_t>(std::towlower(static_cast<wint_t>(ch)));
}

[[nodiscard]] bool TagPickerEqualsIgnoreCase(std::wstring_view lhs, std::wstring_view rhs) noexcept
{
    if (lhs.size() != rhs.size())
    {
        return false;
    }

    for (size_t index = 0u; index < lhs.size(); ++index)
    {
        if (ToLowerTagPickerChar(lhs[index]) != ToLowerTagPickerChar(rhs[index]))
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool TagPickerStartsWithIgnoreCase(std::wstring_view text, std::wstring_view prefix) noexcept
{
    if (prefix.size() > text.size())
    {
        return false;
    }

    for (size_t index = 0u; index < prefix.size(); ++index)
    {
        if (ToLowerTagPickerChar(text[index]) != ToLowerTagPickerChar(prefix[index]))
        {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool TagPickerContainsIgnoreCase(std::wstring_view text, std::wstring_view needle) noexcept
{
    if (needle.empty())
    {
        return true;
    }
    if (needle.size() > text.size())
    {
        return false;
    }

    for (size_t index = 0u; index + needle.size() <= text.size(); ++index)
    {
        if (TagPickerStartsWithIgnoreCase(text.substr(index), needle))
        {
            return true;
        }
    }
    return false;
}

constexpr float kTagPickerMinHeightDip     = 32.0f;
constexpr float kTagPickerFramePaddingDip  = 4.0f;
constexpr float kTagPickerGapDip           = 6.0f;
constexpr float kTagPickerRowGapDip        = 4.0f;
constexpr float kTagPickerRowHeightDip     = 24.0f;
constexpr float kTagPickerRemoveWidthDip   = 18.0f;
constexpr float kTagPickerMinComboWidthDip = 96.0f;
constexpr float kTagPickerMinTagWidthDip   = 48.0f;
constexpr float kTagPickerMaxTagWidthDip   = 172.0f;
} // namespace

TagPicker::TagPicker()
{
    _combo = AddChild<ComboBox>();
    _combo->SetEditable(true);
    _combo->SetChromeVisible(false);
    _combo->SetAutoOpenOnTextInput(true);
    _combo->SetMaxVisibleItems(8u);
    _combo->SetOnSelectionChanged([this](size_t)
    {
        if (_syncingCombo || ! _combo)
        {
            return;
        }
        if (_combo->IsPopupOpen())
        {
            return;
        }

        static_cast<void>(SelectOption(_combo->GetSelectedValue()));
    });
    _combo->SetOnSubmitted([this] { static_cast<void>(CommitInput()); });
}

void TagPicker::SetOptions(std::wstring allLabel, std::vector<std::wstring> options)
{
    // Empty and repeated options (compared as FindOptionIndex compares them) are dropped first.
    std::vector<std::wstring> next;
    next.reserve(options.size());
    for (std::wstring& option : options)
    {
        if (option.empty() || std::ranges::any_of(next, [&option](const std::wstring& kept) noexcept { return TagPickerEqualsIgnoreCase(kept, option); }))
        {
            continue;
        }
        next.push_back(std::move(option));
    }
    Assign(std::tie(_allLabel, _options),
           std::tuple<std::wstring, std::vector<std::wstring>>(std::move(allLabel), std::move(next)),
           Affects::Paint,
           [this]()
    {
        // Refilling the ComboBox part and placing the parts run their routing (an embedded host's callbacks can retire this
        // picker): each later step first checks that it is still alive.
        const auto lifetime = GetLifetimeToken();
        PruneSelectedValues();
        RefreshComboItems();
        if (lifetime.expired())
            return;
        RebuildDisplayTags();
        if (lifetime.expired())
            return;
        LayoutParts();
    });
}

std::span<const std::wstring> TagPicker::GetOptions() const noexcept
{
    return _options;
}

void TagPicker::SetSelectedValues(std::vector<std::wstring> values)
{
    // Each value names an option (its spelling is the option's); unknown and repeated values are dropped first.
    std::vector<std::wstring> next;
    next.reserve(values.size());
    for (const std::wstring& value : values)
    {
        const std::optional<size_t> optionIndex = FindOptionIndex(value);
        if (! optionIndex ||
            std::ranges::any_of(next, [&](const std::wstring& kept) noexcept { return TagPickerEqualsIgnoreCase(kept, _options[optionIndex.value()]); }))
        {
            continue;
        }
        next.push_back(_options[optionIndex.value()]);
    }
    Assign(_selectedValues,
           std::move(next),
           Affects::Paint,
           [this]()
    {
        // Rebuilding the tag parts, refilling the ComboBox part and placing the parts run their routing (an embedded host's
        // callbacks can retire this picker): each later step first checks that it is still alive.
        const auto lifetime = GetLifetimeToken();
        RebuildDisplayTags();
        if (lifetime.expired())
            return;
        RefreshComboItems();
        if (lifetime.expired())
            return;
        LayoutParts();
    });
}

std::span<const std::wstring> TagPicker::GetSelectedValues() const noexcept
{
    return _selectedValues;
}

void TagPicker::SetInputText(std::wstring text)
{
    if (! _combo)
    {
        return;
    }

    _syncingCombo = true;
    _combo->SetText(std::move(text));
    _syncingCombo = false;
}

std::wstring_view TagPicker::GetInputText() const noexcept
{
    return _combo ? _combo->GetText() : std::wstring_view{};
}

bool TagPicker::SelectOption(std::wstring_view value)
{
    const Failure::Scope outerFailureScope;
    if (value.empty())
    {
        return false;
    }

    bool changed = false;
    if (! _allLabel.empty() && TagPickerEqualsIgnoreCase(value, _allLabel))
    {
        changed         = _selectedValues.size() != _options.size();
        _selectedValues = _options;
    }
    else if (const std::optional<size_t> optionIndex = FindOptionIndex(value))
    {
        const std::wstring& option = _options[optionIndex.value()];
        if (IsAllSelectionActive())
        {
            _selectedValues.clear();
        }
        if (! ContainsSelectedValue(option))
        {
            _selectedValues.push_back(option);
            changed = true;
        }
    }
    else
    {
        return false;
    }

    if (_combo)
    {
        _syncingCombo = true;
        _combo->SetText({});
        _combo->SetSelectedIndex(std::nullopt);
        _syncingCombo = false;
    }

    if (changed)
    {
        RebuildDisplayTags();
        RefreshComboItems();
        LayoutParts();
        if (! NotifySelectionChanged())
        {
            return true;
        }
        RequestInvalidate();
    }
    return true;
}

bool TagPicker::CommitInput()
{
    const Failure::Scope outerFailureScope;
    if (! _combo)
    {
        return false;
    }

    const std::wstring input(_combo->GetText());
    if (input.empty())
    {
        return false;
    }

    if (! _allLabel.empty() && TagPickerEqualsIgnoreCase(input, _allLabel))
    {
        return SelectOption(_allLabel);
    }

    if (const std::optional<size_t> optionIndex = FindBestInputMatch(input))
    {
        return SelectOption(_options[optionIndex.value()]);
    }
    return false;
}

bool TagPicker::RemoveDisplayTag(size_t displayTagIndex)
{
    const Failure::Scope outerFailureScope;
    if (displayTagIndex >= _displayTags.size())
    {
        return false;
    }

    if (_displayTags[displayTagIndex].all)
    {
        if (_selectedValues.empty())
        {
            return true;
        }
        _selectedValues.clear();
    }
    else
    {
        const std::wstring value = _displayTags[displayTagIndex].value;
        const auto it            = std::find_if(_selectedValues.begin(), _selectedValues.end(), [&value](const std::wstring& candidate) noexcept {
            return TagPickerEqualsIgnoreCase(candidate, value);
        });
        if (it == _selectedValues.end())
        {
            return false;
        }
        _selectedValues.erase(it);
    }

    RebuildDisplayTags();
    RefreshComboItems();
    LayoutParts();
    if (! NotifySelectionChanged())
    {
        return true;
    }
    RequestInvalidate();
    return true;
}

size_t TagPicker::GetDisplayTagCount() const noexcept
{
    return _displayTags.size();
}

std::wstring_view TagPicker::GetDisplayTagText(size_t displayTagIndex) const noexcept
{
    return displayTagIndex < _displayTags.size() ? std::wstring_view(_displayTags[displayTagIndex].text) : std::wstring_view{};
}

float TagPicker::GetPreferredHeightDip(float widthDip) const noexcept
{
    return ComputePreferredHeightDip(widthDip, GetHost());
}

void TagPicker::SetOnSelectionChanged(std::function<void(std::span<const std::wstring>)> onSelectionChanged)
{
    ReplaceControlCallback(_onSelectionChanged, std::move(onSelectionChanged));
}

// The frame's hover motion (W5.4): one spring.micro progress for the pointer over the picker or its inner box.
struct TagPicker::Motion final
{
    Detail::AnimatedFloat hover{};

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(hover);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(hover);
    }
};

void TagPicker::Paint(ControlHost& host) const
{
    const ThemePalette& theme = host.GetTheme();
    const bool comboOpen      = _combo && _combo->IsPopupOpen();
    // W5.4: the frame's fill and border at the frame hover's progress (the picker's own) and the inner box's focus progress (its
    // own field), each color mixed in the space of its ends at rest; at rest, the Edit style of the frame hover's target and the
    // box's focus, as before. A hover the picker has not taken up yet (the inner box's, which reaches it here unless it landed at
    // once, TagPickerHoverAccess) is resolved at its next tick, and a focus motion of the box asks the picker's frames.
    const ComboBoxMotionAccess::ShownFocus focus = _combo ? ComboBoxMotionAccess::Focus(*_combo, host) : ComboBoxMotionAccess::ShownFocus{};
    const bool hoverPending                      = FrameHoverWanted() != _frameHovered;
    // Only a paint of the picker on its own host asks anything: a picture painted outside it (a removed child's, a page's) and
    // a verifier's reference paint, whose requests the host drops, leave no flag set that no tick would clear.
    if (GetHost() == &host && ! Detail::VerifierPaintDropsRequests())
    {
        if (hoverPending && ! std::exchange(_frameHoverCheck, true))
            MotionScheduleAccess::RequestOnce(host, *this);
        if (focus.moving && ! std::exchange(_frameFollowsFocus, true))
            static_cast<void>(Detail::AnimatedAssignmentDetail::RequestWake(host, *this, Detail::AnimationClockUs(host.GetAnimationTickMs()), *focus.moving));
    }
    // A pending hover that would land (the list open, or a theme that lands it turned in since) is drawn at once; one that moves is
    // drawn from where it was until the tick starts it.
    const bool hoverLands = hoverPending && (! _motion || _motion->hover.IsAtRest()) && (comboOpen || Detail::ColorChangeLandsAtOnce(&host, *this));
    const float hoverRest = (hoverLands ? FrameHoverWanted() : _frameHovered) ? 1.0f : 0.0f;
    const float hover =
        _motion && ! hoverLands ? Detail::PaintedColorProgress(host.GetTheme(), Detail::ClampProgress(_motion->hover.Value(host)), hoverRest) : hoverRest;
    {
        const TransitionBrushScope transition(host, (_motion && ! _motion->hover.IsAtRest()) || focus.moving != nullptr, TransitionBrushScope::NotedColors{});
        const auto resolve = [&](bool hovered, bool focused) noexcept
        { return ResolveComboBoxVisualStyle(theme, ComboBoxVariant::Edit, IsEnabled(), hovered, comboOpen, focused, host.IsKeyboardFocusVisible()); };
        const auto mix = [](const ComboBoxVisualStyle& from,
                            const ComboBoxVisualStyle& to,
                            float t,
                            const ComboBoxVisualStyle& restFrom,
                            const ComboBoxVisualStyle& restTo) noexcept
        {
            ComboBoxVisualStyle mixed = t < 0.5f ? from : to;
            mixed.fieldFill           = Detail::MixMotionColor(from.fieldFill, to.fieldFill, t, restFrom.fieldFill, restTo.fieldFill);
            mixed.fieldBorder         = Detail::MixMotionColor(from.fieldBorder, to.fieldBorder, t, restFrom.fieldBorder, restTo.fieldBorder);
            return mixed;
        };
        const ComboBoxVisualStyle fieldStyle = Detail::ResolveMixed(resolve, resolve, mix, hover, hoverRest, focus.progress);
        const D2D1_RECT_F frameBounds        = SnapRectToPixel(host, GetBounds());
        DrawRoundedRect(host, frameBounds, fieldStyle.fieldFill, fieldStyle.fieldBorder, fieldStyle.cornerRadiusDip);
    }

    const D2D1_COLOR_F tagFill     = theme.highContrast ? theme.headerBackground : BlendColor(theme.accent, theme.cardBackground, theme.dark ? 0.78f : 0.86f);
    const D2D1_COLOR_F tagBorder   = theme.highContrast ? theme.borderStrong : BlendColor(theme.accent, theme.borderDefault, theme.dark ? 0.44f : 0.30f);
    const D2D1_COLOR_F textColor   = theme.highContrast ? theme.text : ChooseContrastingTextColor(tagFill);
    const D2D1_COLOR_F removeColor = BlendColor(textColor, tagFill, 0.18f);

    for (size_t index = 0u; index < _tagRects.size() && index < _displayTags.size(); ++index)
    {
        const D2D1_RECT_F tagRect = _tagRects[index];
        if (tagRect.right <= tagRect.left || tagRect.bottom <= tagRect.top)
        {
            continue;
        }

        DrawRoundedRect(host, tagRect, tagFill, tagBorder, 5.0f);
        const D2D1_RECT_F removeRect = index < _tagRemoveRects.size()
                                           ? _tagRemoveRects[index]
                                           : D2D1::RectF(tagRect.right - kTagPickerRemoveWidthDip, tagRect.top, tagRect.right, tagRect.bottom);
        const D2D1_RECT_F textRect   = D2D1::RectF(tagRect.left + 8.0f, tagRect.top, std::max(tagRect.left + 8.0f, removeRect.left - 2.0f), tagRect.bottom);
        DrawSingleLineTextClipped(host, _displayTags[index].text, textRect, FontRole::Small, textColor, 0.0f, ResolveReadingDirection(GetFlowDirection()));
        DrawCenteredText(host, L"×", removeRect, FontRole::Small, removeColor, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    Panel::Paint(host);
}

std::unique_ptr<Control> TagPicker::TakeChild(size_t index) noexcept
{
    // The input box is used for the picker's whole life; taking it out would leave its pointer dangling.
    if (const auto children = GetChildren(); index < children.size() && children[index].get() == _combo)
        return {};
    return Panel::TakeChild(index);
}

void TagPicker::ClearChildren() noexcept
{
    // Children a derived picker added go; the input box stays. Each removal can run callbacks, so slots are re-read.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    for (size_t index = GetChildren().size(); index-- > 0u && ! lifetime.expired();)
    {
        if (const auto children = GetChildren(); index < children.size() && children[index] && children[index].get() != _combo)
            static_cast<void>(Panel::TakeChild(index));
    }
    if (! lifetime.expired())
        std::erase_if(AccessChildren(), [](const std::unique_ptr<Control>& child) noexcept { return ! child; });
}

bool TagPicker::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    if (rightButton)
    {
        return Panel::OnMouseDown(host, point, rightButton, modifiers);
    }

    for (size_t index = 0u; index < _tagRemoveRects.size(); ++index)
    {
        if (PointInRect(_tagRemoveRects[index], point))
        {
            const std::weak_ptr<int> lifetime = GetLifetimeToken();
            static_cast<void>(RemoveDisplayTag(index));
            if (! lifetime.expired())
            {
                Invalidate(host);
            }
            return true;
        }
    }

    if (_combo && PointInRect(GetBounds(), point) && ! PointInRect(_combo->GetBounds(), point))
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        host.SetFocusControl(_combo);
        if (! lifetime.expired())
        {
            Invalidate(host);
        }
        return true;
    }

    return Panel::OnMouseDown(host, point, rightButton, modifiers);
}

#if DXUI_ENABLE_DIAGNOSTICS
size_t TagPicker::DebugGetLaidOutDisplayTagCount() const noexcept
{
    return _tagRects.size();
}

D2D1_RECT_F TagPicker::DebugGetDisplayTagRect(size_t displayTagIndex) const noexcept
{
    return displayTagIndex < _tagRects.size() ? _tagRects[displayTagIndex] : D2D1::RectF();
}

D2D1_RECT_F TagPicker::DebugGetInputRect() const noexcept
{
    return _combo ? _combo->GetBounds() : D2D1::RectF();
}

ComboBox* TagPicker::DebugGetEmbeddedCombo() noexcept
{
    return _combo;
}

const ComboBox* TagPicker::DebugGetEmbeddedCombo() const noexcept
{
    return _combo;
}
#endif

void TagPicker::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

bool TagPicker::FrameHoverWanted() const noexcept
{
    return IsHovered() || (_combo && _combo->IsHovered());
}

void TagPicker::MoveFrameHover(bool hovered) noexcept
{
    constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
    const bool was                      = std::exchange(_frameHovered, hovered);
    ControlHost* const host             = GetHost();
    // As the ComboBox field's: at once with no motion without a host, before the first paint on it, hidden, disabled or under
    // reduced motion, and while the host resets its interaction state. Also with the inner box's list open: the frame's region
    // meets the open list, so each frame of a motion would repaint the whole view (measured on a 480 x 240 view).
    const bool land =
        Detail::ColorChangeLandsAtOnce(host, *this) || ControlModelQueryAccess::IsResettingInteractionState(*host) || (_combo && _combo->IsPopupOpen());
    if (! _motion)
    {
        if (was == hovered)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, token);
            if (host)
                InvalidateFrameMotion(*host);
            return;
        }
        static_cast<void>(Detail::EnsureMotionBlock(_motion));
        _motion->hover = Detail::AnimatedFloat(was ? 1.0f : 0.0f, token);
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // The frame's start repaints the frame alone (InvalidateFrameMotion), never the open list over the view.
    if (Detail::MoveAnimated(*this, _motion->hover, hovered ? 1.0f : 0.0f, token, land, Affects::None) && ! lifetime.expired())
    {
        if (ControlHost* const current = GetHost())
            InvalidateFrameMotion(*current);
    }
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void TagPicker::LandFrameMotion() noexcept
{
    _frameHoverCheck   = false;
    _frameFollowsFocus = false;
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    // A hover change left to a tick (the check just cleared) lands on the union as it is now: nothing stays pending. No repaint
    // here: an embedded host's request calls the application at once, which may destroy the picker. SetEnabled repaints the whole
    // picker after this, and a hidden one needs none.
    if (const bool hovered = FrameHoverWanted(); hovered != _frameHovered && Detail::ColorChangeLandsAtOnce(GetHost(), *this))
    {
        _frameHovered = hovered;
        if (_motion)
            _motion->hover.Snap(hovered ? 1.0f : 0.0f);
        Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
    }
    // Last: asking the tick that releases the block can run the application's code too.
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void TagPicker::InvalidateFrameMotion(ControlHost& host) const noexcept
{
    if (GetHost() != &host)
    {
        RequestInvalidate();
        return;
    }
    // As ComboBox::InvalidateOverlayRect: the rectangle mapped to the view as an ink rectangle is, whatever the open list makes
    // of the picker's painted reach; what the list draws over it repaints inside it. Drawn, never published.
    const AttestedInvalidation reported(&host);
    const D2D1_RECT_F bounds = GetBounds();
    D2D1_RECT_F rect         = D2D1::RectF(
        bounds.left - kLibraryPaintReachDip, bounds.top - kLibraryPaintReachDip, bounds.right + kLibraryPaintReachDip, bounds.bottom + kLibraryPaintReachDip);
    RenderEffectsAccess::Apply(*this, false, rect);
    if (! Detail::PaintRegionsEnabled() || ! PaintExtentAccess::MapToView(host, GetParent(), false, rect))
    {
        Invalidate(host);
        return;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    PaintExtentAccess::AddDip(host, rect);
    PaintExtentAccess::RequestHoverFrame(host);
}

void TagPicker::OnHoverChanged(ControlHost& host, bool hovered)
{
    Panel::OnHoverChanged(host, hovered);
    // A hover arriving is the frame's at once. One leaving may be the pointer moving onto the inner box, whose hover the host
    // gives it after this call: the next tick resolves it, so that move starts nothing. A change that lands is taken at once (while
    // the host resets, or the picker hidden, disabled or under reduced motion): it asks for no tick, which a hidden picker would
    // not get.
    if (hovered || ControlModelQueryAccess::IsResettingInteractionState(host) || Detail::ColorChangeLandsAtOnce(&host, *this))
    {
        MoveFrameHover(FrameHoverWanted());
        return;
    }
    if (FrameHoverWanted() != _frameHovered && ! std::exchange(_frameHoverCheck, true))
        MotionScheduleAccess::RequestOnce(host, *this);
}

void TagPickerHoverAccess::InnerHoverChanged(Control* parent, const ComboBox& box, ControlHost& host) noexcept
{
    auto* const picker = dynamic_cast<TagPicker*>(parent);
    // A change that lands is taken at once, as the picker's own (OnHoverChanged): while the host resets its interaction state the
    // box's hover lands, and the frame lands with it, where a tick after the reset would start a fade.
    if (picker && picker->_combo == &box && picker->GetHost() == &host &&
        (ControlModelQueryAccess::IsResettingInteractionState(host) || Detail::ColorChangeLandsAtOnce(&host, *picker)))
        picker->MoveFrameHover(picker->FrameHoverWanted());
}

void TagPicker::OnEnabledChanged(bool enabled) noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Panel::OnEnabledChanged(enabled);
    if (! enabled && ! lifetime.expired())
        LandFrameMotion();
}

void TagPicker::OnHidden() noexcept
{
    // A hidden picker is not ticked: its frame's hover lands, and no hover check or focus follow stays asked. It lands at rest:
    // the host takes the hover of a hidden picker and of its box (on a TabControl page that leaves, after this call), which the
    // picker, not ticked, would take up only once shown again, its first frames moving away from a stale hover.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    LandFrameMotion();
    if (lifetime.expired())
        return;
    if (std::exchange(_frameHovered, false) && _motion)
        _motion->hover = Detail::AnimatedFloat(0.0f, Detail::MotionToken::SpringMicro);
    Panel::OnHidden();
}

void TagPicker::PropagateHost(ControlHost* host) noexcept
{
    // A motion in flight lands where it goes (no host ticks it there); its block goes at the next tick on the new host.
    if (GetHost() != host)
    {
        _frameHoverCheck   = false;
        _frameFollowsFocus = false;
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    }
    Panel::PropagateHost(host);
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

bool TagPicker::Tick(ControlHost& host, uint64_t nowTickMs)
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = Panel::Tick(host, nowTickMs);
    if (lifetime.expired() || GetHost() != &host)
        return false;
    // A hover change left to this tick (OnHoverChanged, Paint): the frame moves only if the union of the picker's hover and
    // its inner box's changed.
    if (std::exchange(_frameHoverCheck, false))
    {
        MoveFrameHover(FrameHoverWanted());
        if (lifetime.expired() || GetHost() != &host)
            return false;
    }
    // One repaint of the frame per frame while its hover or the inner box's focus moves, and one at the landing.
    const uint64_t nowUs               = Detail::AnimationClockUs(nowTickMs);
    const Detail::AnimatedFloat* focus = _combo ? ComboBoxMotionAccess::Focus(*_combo, host).moving : nullptr;
    if (focus && focus->SettleUs() <= nowUs)
        focus = nullptr;
    const bool following = std::exchange(_frameFollowsFocus, focus != nullptr);
    if (_motion)
        Detail::LandColorsThatNeverMix(host.GetTheme(), _motion->hover);
    const bool hoverMoves = _motion && ! _motion->hover.IsAtRest();
    if (! hoverMoves && ! following && ! focus)
    {
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
        return more;
    }
    if (hoverMoves)
    {
        // A list opened in flight lands the hover (MoveFrameHover): one repaint, not a whole view per frame.
        if (_motion->hover.StartsAfter(nowUs) || (_combo && _combo->IsPopupOpen()))
            _motion->hover.Land();
        else
            static_cast<void>(_motion->hover.Advance(nowUs, Detail::HostMotionPolicy(host)));
    }
    const Detail::AnimatedFloat resting{};
    const bool frame = Detail::AnimatedAssignmentDetail::WakeThenRoute(
        host, *this, nowUs, [&]() noexcept { InvalidateFrameMotion(host); }, _motion ? _motion->hover : resting, focus ? *focus : resting);
    if (lifetime.expired())
        return false;
    static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return frame || more;
}

void TagPicker::OnBoundsChanged() noexcept
{
    LayoutParts();
}

Control* TagPicker::HitTest(D2D1_POINT_2F point)
{
    return Panel::HitTest(point);
}

const Control* TagPicker::HitTest(D2D1_POINT_2F point) const
{
    return Panel::HitTest(point);
}

void TagPicker::RefreshComboItems()
{
    if (! _combo)
    {
        return;
    }

    std::vector<ComboBox::Item> items;
    items.reserve(_options.size() + (! _allLabel.empty() ? 1u : 0u));
    const bool allSelectionActive = IsAllSelectionActive();
    if (! _allLabel.empty() && _selectedValues.empty())
    {
        items.push_back(ComboBox::Item{.value = _allLabel, .display = _allLabel});
    }
    for (const std::wstring& option : _options)
    {
        if (! allSelectionActive && ContainsSelectedValue(option))
        {
            continue;
        }
        items.push_back(ComboBox::Item{.value = option, .display = option});
    }

    _syncingCombo = true;
    _combo->SetItems(std::move(items));
    _combo->SetSelectedIndex(std::nullopt);
    _syncingCombo = false;
}

void TagPicker::RebuildDisplayTags()
{
    _displayTags.clear();
    if (! _options.empty() && _selectedValues.size() == _options.size() && ! _allLabel.empty())
    {
        _displayTags.push_back(DisplayTag{.text = _allLabel, .value = _allLabel, .all = true});
        return;
    }

    _displayTags.reserve(_selectedValues.size());
    for (const std::wstring& value : _selectedValues)
    {
        _displayTags.push_back(DisplayTag{.text = value, .value = value});
    }
}

void TagPicker::LayoutParts() noexcept
{
    _tagRects.clear();
    _tagRemoveRects.clear();

    if (! _combo)
    {
        return;
    }

    const D2D1_RECT_F bounds = GetBounds();
    const float width        = std::max(0.0f, bounds.right - bounds.left);
    const float height       = std::max(0.0f, bounds.bottom - bounds.top);
    if (width <= 0.0f || height <= 0.0f)
    {
        _combo->SetBounds(D2D1::RectF(bounds.left, bounds.top, bounds.left, bounds.top));
        return;
    }

    const ControlHost* host       = GetHost();
    const float preferredHeight   = ComputePreferredHeightDip(width, host);
    const float preferredContentH = std::max(kTagPickerRowHeightDip, preferredHeight - (kTagPickerFramePaddingDip * 2.0f));
    const float rowTopInset       = std::max(kTagPickerFramePaddingDip, (height - preferredContentH) * 0.5f);
    const float rowLeft           = bounds.left + kTagPickerFramePaddingDip;
    const float rowRight          = std::max(rowLeft, bounds.right - kTagPickerFramePaddingDip);
    float rowTop                  = bounds.top + rowTopInset;
    float x                       = rowLeft;
    const auto moveToNextRow      = [&]() noexcept
    {
        rowTop += kTagPickerRowHeightDip + kTagPickerRowGapDip;
        x = rowLeft;
    };

    for (const DisplayTag& tag : _displayTags)
    {
        const float tagW = MeasureDisplayTagWidthDip(tag, kTagPickerRowHeightDip, host);
        if (x > rowLeft && x + tagW > rowRight)
        {
            moveToNextRow();
        }

        const float tagRight      = std::min(rowRight, x + tagW);
        const D2D1_RECT_F tagRect = D2D1::RectF(x, rowTop, std::max(x + 24.0f, tagRight), rowTop + kTagPickerRowHeightDip);
        _tagRects.push_back(tagRect);
        _tagRemoveRects.push_back(D2D1::RectF(std::max(tagRect.left, tagRect.right - kTagPickerRemoveWidthDip), tagRect.top, tagRect.right, tagRect.bottom));
        x = tagRect.right + kTagPickerGapDip;
    }

    if (x > rowLeft && x + kTagPickerMinComboWidthDip > rowRight)
    {
        moveToNextRow();
    }

    const float comboLeft = std::clamp(x, rowLeft, std::max(rowLeft, rowRight - kTagPickerMinComboWidthDip));
    _combo->SetBounds(D2D1::RectF(comboLeft, rowTop, rowRight, rowTop + kTagPickerRowHeightDip));
}

float TagPicker::ComputePreferredHeightDip(float widthDip, const ControlHost* host) const noexcept
{
    const float availableWidth = std::max(0.0f, widthDip - (kTagPickerFramePaddingDip * 2.0f));
    if (availableWidth <= 0.0f)
    {
        return kTagPickerMinHeightDip;
    }

    size_t rowCount = 1u;
    float x         = 0.0f;
    for (const DisplayTag& tag : _displayTags)
    {
        const float tagW = MeasureDisplayTagWidthDip(tag, kTagPickerRowHeightDip, host);
        if (x > 0.0f && x + tagW > availableWidth)
        {
            ++rowCount;
            x = 0.0f;
        }

        x = std::min(availableWidth, x + tagW) + kTagPickerGapDip;
    }

    if (x > 0.0f && x + kTagPickerMinComboWidthDip > availableWidth)
    {
        ++rowCount;
    }

    const float rowsH = (static_cast<float>(rowCount) * kTagPickerRowHeightDip) + (static_cast<float>(rowCount - 1u) * kTagPickerRowGapDip);
    return std::max(kTagPickerMinHeightDip, rowsH + (kTagPickerFramePaddingDip * 2.0f));
}

float TagPicker::MeasureDisplayTagWidthDip(const DisplayTag& tag, float rowHeightDip, const ControlHost* host) const noexcept
{
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const float measuredTextW                       = MeasureSingleLineTextWidthDip(host, tag.text, FontRole::Small, rowHeightDip, readingDirection);
    const float maxTagWidth                         = std::max(kTagPickerMinTagWidthDip, kTagPickerMaxTagWidthDip);
    return std::clamp(measuredTextW + kTagPickerRemoveWidthDip + 18.0f, kTagPickerMinTagWidthDip, maxTagWidth);
}

bool TagPicker::NotifySelectionChanged()
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_onSelectionChanged)
    {
        const auto onSelectionChanged = _onSelectionChanged;
        const auto selectedValues     = _selectedValues;
        (*onSelectionChanged)(selectedValues);
    }
    return ! lifetime.expired();
}

bool TagPicker::ContainsOption(std::wstring_view value) const noexcept
{
    return FindOptionIndex(value).has_value();
}

bool TagPicker::ContainsSelectedValue(std::wstring_view value) const noexcept
{
    return std::any_of(
        _selectedValues.begin(), _selectedValues.end(), [value](const std::wstring& selected) noexcept { return TagPickerEqualsIgnoreCase(selected, value); });
}

bool TagPicker::IsAllSelectionActive() const noexcept
{
    return ! _allLabel.empty() && ! _options.empty() && _selectedValues.size() == _options.size();
}

std::optional<size_t> TagPicker::FindOptionIndex(std::wstring_view value) const noexcept
{
    for (size_t index = 0u; index < _options.size(); ++index)
    {
        if (TagPickerEqualsIgnoreCase(_options[index], value))
        {
            return index;
        }
    }
    return std::nullopt;
}

std::optional<size_t> TagPicker::FindBestInputMatch(std::wstring_view input) const noexcept
{
    for (size_t index = 0u; index < _options.size(); ++index)
    {
        if (TagPickerEqualsIgnoreCase(_options[index], input))
        {
            return index;
        }
    }

    for (size_t index = 0u; index < _options.size(); ++index)
    {
        if (TagPickerStartsWithIgnoreCase(_options[index], input))
        {
            return index;
        }
    }

    for (size_t index = 0u; index < _options.size(); ++index)
    {
        if (TagPickerContainsIgnoreCase(_options[index], input))
        {
            return index;
        }
    }
    return std::nullopt;
}

void TagPicker::PruneSelectedValues()
{
    std::vector<std::wstring> pruned;
    pruned.reserve(_selectedValues.size());
    for (const std::wstring& selected : _selectedValues)
    {
        const std::optional<size_t> optionIndex = FindOptionIndex(selected);
        if (! optionIndex)
        {
            continue;
        }

        const std::wstring& option = _options[optionIndex.value()];
        const bool alreadyAdded    = std::any_of(
            pruned.begin(), pruned.end(), [&option](const std::wstring& candidate) noexcept { return TagPickerEqualsIgnoreCase(candidate, option); });
        if (! alreadyAdded)
        {
            pruned.push_back(option);
        }
    }
    _selectedValues = std::move(pruned);
}

// --- Toolbar ---

Button* Toolbar::AddButton(std::wstring tooltip, std::wstring iconGlyph)
{
    auto* btn = AddChild<Button>(std::move(iconGlyph));
    if (! btn)
        return nullptr;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*btn);
    btn->SetVariant(ButtonVariant::IconOnly);
    if (lifetime.expired())
        return nullptr;
    btn->SetTooltipText(std::move(tooltip));
    return lifetime.expired() ? nullptr : btn;
}

Toggle* Toolbar::AddToggleButton(std::wstring tooltip, std::wstring iconGlyph)
{
    auto* toggle = AddChild<Toggle>(std::move(iconGlyph));
    if (! toggle)
        return nullptr;
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*toggle);
    toggle->SetVariant(ButtonVariant::IconOnly);
    if (lifetime.expired())
        return nullptr;
    toggle->SetTooltipText(std::move(tooltip));
    return lifetime.expired() ? nullptr : toggle;
}

void Toolbar::AddSeparator()
{
    if (auto* const separator = AddChild<Separator>())
        separator->_toolbarStyle = true;
}

void Toolbar::Paint(ControlHost& host) const
{
    const ToolbarVisualStyle style = ResolveToolbarVisualStyle(host.GetTheme());
    const D2D1_RECT_F bounds       = GetBounds();

    // Background
    if (host.GetDeviceContext())
    {
        FillRectangleWithColor(host, bounds, style.background);
        // Bottom border (1 DIP)
        const D2D1_RECT_F borderLine = D2D1::RectF(bounds.left, bounds.bottom - 1.0f, bounds.right, bounds.bottom);
        FillRectangleWithColor(host, borderLine, style.bottomBorder);
    }

    // Paint children (buttons)
    Panel::Paint(host);
}

// --- MenuBar ---

// The MenuBar's motion (W5.4): the item highlight under spring.micro, as three progresses whatever the number of items. The
// highlighted item (`currentIndex`) shows its highlight by `shown` (0 none, 1 the whole fill) and its pressed tint by `press`
// (0 the header hover fill, 1 the header pressed fill); the item the highlight left last (`leavingIndex`) fades out by
// `leaving` with the tint it left with. A highlight that leaves an item while another one still fades out replaces it: at most
// two items are drawn in between, however fast the pointer sweeps the bar. The block is released once every field rests.
struct MenuBar::Motion final
{
    static constexpr size_t kNoItem = (std::numeric_limits<size_t>::max)();

    Detail::AnimatedFloat shown{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat press{0.0f, Detail::MotionToken::SpringMicro};
    Detail::AnimatedFloat leaving{0.0f, Detail::MotionToken::SpringMicro};
    size_t currentIndex = kNoItem;
    size_t leavingIndex = kNoItem;
    float leavingPress  = 0.0f;

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(shown, press, leaving);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(shown, press, leaving);
    }
};

void MenuBar::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

MenuBar::MenuBar()
{
    SetFocusable(true);
}

void MenuBar::SyncHighlightMotion() noexcept
{
    // W5.4: the highlight moves from the look the last change left to the one the state now asks for, one start per field
    // whose target changes: the item it leaves fades out (`leaving`), the item it reaches fades in (`shown`), the same item's
    // press moves its tint (`press`). With no host, before the first paint, hidden, disabled or under reduced motion it lands
    // at once (one landing per such field, no tick). The callers repaint the bar.
    constexpr Detail::MotionToken token   = Detail::MotionToken::SpringMicro;
    constexpr size_t kNoItem              = Motion::kNoItem;
    const std::optional<size_t> highlight = GetVisualHighlightIndex();
    const size_t index                    = highlight.value_or(kNoItem);
    const bool pressed                    = highlight.has_value() && _pressedIndex == highlight;
    const size_t fromIndex                = _highlightRestIndex;
    const bool fromPressed                = _highlightRestPressed;
    if (index == fromIndex && pressed == fromPressed)
        return;
    _highlightRestIndex     = index;
    _highlightRestPressed   = pressed;
    ControlHost* const host = GetHost();
    const bool land         = Detail::ColorChangeLandsAtOnce(host, *this);
    if (land && ! _motion)
    {
        if (index == fromIndex)
            Detail::NoteMotionLanding(*this, token);
        else
        {
            if (fromIndex != kNoItem)
                Detail::NoteMotionLanding(*this, token);
            if (index != kNoItem)
                Detail::NoteMotionLanding(*this, token);
        }
        return;
    }
    if (Detail::EnsureMotionBlock(_motion))
    {
        // A block made now starts from the look the bar showed (the rest above): that item fully shown, with its tint.
        _motion->currentIndex = fromIndex;
        _motion->shown.Snap(fromIndex != kNoItem ? 1.0f : 0.0f);
        _motion->press.Snap(fromPressed ? 1.0f : 0.0f);
    }
    Motion& motion                    = *_motion;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const auto move                   = [&](Detail::AnimatedFloat& field, float target) noexcept
    {
        // A start asks the host for its wake, which can run the application's code: nothing of the bar is read once it is gone.
        if (! lifetime.expired())
            static_cast<void>(Detail::MoveAnimated(*this, field, target, token, land, Affects::Paint));
    };
    if (index == motion.currentIndex)
    {
        // The same item: its pressed tint moves (and its highlight, if it was still coming in, keeps coming in).
        move(motion.press, pressed ? 1.0f : 0.0f);
    }
    else
    {
        const float shownNow = motion.currentIndex != kNoItem ? Detail::ShownValue(host, motion.shown) : 0.0f;
        const float pressNow = Detail::ShownValue(host, motion.press);
        // An item coming back while it fades out continues from the highlight it shows; any other starts from none.
        const bool returning = index != kNoItem && index == motion.leavingIndex && ! motion.leaving.IsAtRest();
        const float incoming = returning ? Detail::ShownValue(host, motion.leaving) : 0.0f;
        const float tint     = returning ? motion.leavingPress : (pressed ? 1.0f : 0.0f);
        if (motion.currentIndex != kNoItem)
        {
            motion.leavingIndex = motion.currentIndex;
            motion.leavingPress = pressNow;
            motion.leaving.Snap(shownNow);
        }
        else if (returning)
        {
            motion.leavingIndex = kNoItem;
            motion.leaving.Snap(0.0f);
        }
        motion.currentIndex = index;
        motion.shown.Snap(incoming);
        motion.press.Snap(tint);
        if (motion.leavingIndex != kNoItem && motion.leaving.Target() != 0.0f)
            move(motion.leaving, 0.0f);
        if (index != kNoItem)
            move(motion.shown, 1.0f);
        if (! lifetime.expired() && pressed != (tint >= 1.0f))
            move(motion.press, pressed ? 1.0f : 0.0f);
    }
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void MenuBar::LandHighlightMotion() noexcept
{
    // A hidden, disabled or moved bar lands its highlight where it goes; its block goes at the next tick.
    if (_motion)
    {
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        _motion->leavingIndex = Motion::kNoItem;
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

bool MenuBar::Tick(ControlHost& host, uint64_t nowTickMs)
{
    if (! _motion)
        return false;
    _motion->Apply([&](auto&... fields) noexcept { Detail::LandColorsThatNeverMix(host.GetTheme(), fields...); });
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // Once every field has landed the block is released: the rest record holds the highlight's look.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void MenuBar::OnHidden() noexcept
{
    LandHighlightMotion();
    Control::OnHidden();
}

void MenuBar::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    if (! enabled)
        LandHighlightMotion();
}

void MenuBar::SetItems(std::vector<MenuBarItem> items)
{
    Assign(_items,
           std::move(items),
           Affects::Paint,
           [this]() noexcept
    {
        InvalidateMenuBarLayoutCache();
        if (_selectedIndex.has_value() && _selectedIndex.value() >= _items.size())
        {
            _selectedIndex.reset();
        }
        if (_hoveredIndex.has_value() && _hoveredIndex.value() >= _items.size())
        {
            _hoveredIndex.reset();
        }
        if (_pressedIndex.has_value() && _pressedIndex.value() >= _items.size())
        {
            _pressedIndex.reset();
        }
        // W5.4: new items show the highlight they now have at once (an index may name another item).
        LandHighlightMotion();
        const std::optional<size_t> highlight = GetVisualHighlightIndex();
        _highlightRestIndex                   = highlight.value_or(Motion::kNoItem);
        _highlightRestPressed                 = highlight.has_value() && _pressedIndex == highlight;
        if (_motion)
        {
            _motion->currentIndex = _highlightRestIndex;
            _motion->shown.Snap(highlight.has_value() ? 1.0f : 0.0f);
            _motion->press.Snap(_highlightRestPressed ? 1.0f : 0.0f);
        }
    });
}

std::span<const MenuBarItem> MenuBar::GetItems() const noexcept
{
    return _items;
}

void MenuBar::SetOnOpenItem(OpenItemCallback onOpenItem)
{
    ReplaceControlCallback(_onOpenItem, std::move(onOpenItem));
}

void MenuBar::SetOnHoverChanged(HoverChangedCallback onHoverChanged)
{
    ReplaceControlCallback(_onHoverChanged, std::move(onHoverChanged));
}

void MenuBar::SetSelectedIndex(std::optional<size_t> index) noexcept
{
    if (index.has_value() && index.value() >= _items.size())
    {
        index.reset();
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Assign(_selectedIndex, index, Affects::Paint);
    if (! lifetime.expired())
        SyncHighlightMotion(); // W5.4
}

void MenuBar::ClearInteractionState() noexcept
{
    const bool changed = _selectedIndex.has_value() || _hoveredIndex.has_value() || _pressedIndex.has_value();
    _selectedIndex.reset();
    _hoveredIndex.reset();
    _pressedIndex.reset();
    if (changed)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SyncHighlightMotion(); // W5.4
        if (! lifetime.expired())
            RequestInvalidate();
    }
}

void MenuBar::SetRetainSelectedIndexOnFocusLost(bool retain) noexcept
{
    // Read when focus leaves the bar.
    Assign(_retainSelectedIndexOnFocusLost, retain, Affects::None);
}

std::optional<size_t> MenuBar::GetSelectedIndex() const noexcept
{
    return _selectedIndex;
}

std::optional<size_t> MenuBar::GetHoveredIndex() const noexcept
{
    return (_hoveredIndex.has_value() && _hoveredIndex.value() < _items.size() && _items[_hoveredIndex.value()].enabled) ? _hoveredIndex : std::nullopt;
}

size_t MenuBar::GetVisualHighlightCount() const noexcept
{
    return GetVisualHighlightIndex().has_value() ? 1u : 0u;
}

bool MenuBar::ActivateMnemonic(ControlHost& host, wchar_t mnemonic)
{
    const Failure::Scope outerFailureScope;
    if (const std::optional<size_t> match = FindMnemonicItem(mnemonic); match.has_value())
    {
        return ! FocusControlAndSurvive(host, *this) || ActivateItem(host, match.value(), true);
    }
    return false;
}

bool MenuBar::ActivateItem(ControlHost& host, size_t index, bool keyboardInvocation)
{
    const Failure::Scope outerFailureScope;
    if (index >= _items.size() || ! _items[index].enabled || ! _onOpenItem)
    {
        Debug::Info(L"DxUi::MenuTrace MenuBar activate-rejected hwnd={:#x} capture={:#x} index={} itemCount={} enabled={} hasCallback={} keyboard={}",
                    reinterpret_cast<uintptr_t>(host.GetHwnd()),
                    reinterpret_cast<uintptr_t>(GetCapture()),
                    index,
                    _items.size(),
                    index < _items.size() && _items[index].enabled ? L"true" : L"false",
                    _onOpenItem ? L"true" : L"false",
                    keyboardInvocation ? L"true" : L"false");
        return false;
    }

    _selectedIndex             = index;
    _hoveredIndex              = index;
    const D2D1_RECT_F itemRect = RenderEffectsAccess::MapRectOut(*this, GetItemRect(host, index)); // W5.3: as shown
    const POINT screenPoint    = host.DipPointToScreenPoint(D2D1::Point2F(itemRect.left, itemRect.bottom));
    Debug::Info(
        L"DxUi::MenuTrace MenuBar activate hwnd={:#x} capture={:#x} index={} keyboard={} anchor=({}, {}) itemRectDip=({:.1f},{:.1f},{:.1f},{:.1f}) label='{}'",
        reinterpret_cast<uintptr_t>(host.GetHwnd()),
        reinterpret_cast<uintptr_t>(GetCapture()),
        index,
        keyboardInvocation ? L"true" : L"false",
        screenPoint.x,
        screenPoint.y,
        itemRect.left,
        itemRect.top,
        itemRect.right,
        itemRect.bottom,
        std::wstring_view{_items[index].text});
    const auto openItem = _onOpenItem;
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        SyncHighlightMotion(); // W5.4
        if (lifetime.expired())
            return true;
    }
    RequestInvalidate();
    (*openItem)(index, screenPoint, keyboardInvocation);
    return true;
}

bool MenuBar::ActivateSelected(ControlHost& host, bool keyboardInvocation)
{
    const Failure::Scope outerFailureScope;
    if (! _selectedIndex.has_value())
    {
        return false;
    }
    return ActivateItem(host, _selectedIndex.value(), keyboardInvocation);
}

std::optional<size_t> MenuBar::HitTestPoint(const ControlHost& host, PointDip pointDip) const noexcept
{
    return HitTestItem(host, pointDip);
}

bool MenuBar::TryGetItemScreenRect(const ControlHost& host, size_t index, RECT& rectPx) const noexcept
{
    if (index >= _items.size())
    {
        return false;
    }

    const D2D1_RECT_F ownRect = GetItemRect(host, index);
    if (ownRect.right <= ownRect.left || ownRect.bottom <= ownRect.top)
    {
        return false;
    }

    const D2D1_RECT_F itemRect = RenderEffectsAccess::MapRectOut(*this, ownRect); // W5.3: as shown
    const POINT topLeft        = host.DipPointToScreenPoint(D2D1::Point2F(itemRect.left, itemRect.top));
    const POINT bottomRight    = host.DipPointToScreenPoint(D2D1::Point2F(itemRect.right, itemRect.bottom));
    rectPx                     = RECT{topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
    return true;
}

void MenuBar::Paint(ControlHost& host) const
{
    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    const auto& theme                            = host.GetTheme();
    const D2D1_RECT_F bounds                     = GetBounds();
    const D2D1_RECT_F bgRect                     = D2D1::RectF(bounds.left, bounds.top, bounds.right, bounds.bottom);
    const D2D1_RECT_F border                     = D2D1::RectF(bounds.left, bounds.bottom - 1.0f, bounds.right, bounds.bottom);
    const MenuBarLayoutCache& layout             = EnsureMenuBarLayoutCache(host);
    const FontRole fontRole                      = layout.fontRole;
    const std::optional<size_t> highlightedIndex = GetVisualHighlightIndex();
    // W5.4: a highlight in flight draws its in-between fills through the host's transition brushes.
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    FillRectangleWithColor(host, bgRect, theme.windowBackground);
    FillRectangleWithColor(host, border, theme.borderDefault);

    for (size_t index = 0; index < _items.size() && index < layout.itemRects.size(); ++index)
    {
        const MenuBarItem& item    = _items[index];
        const D2D1_RECT_F itemRect = layout.itemRects[index];
        if (itemRect.right <= itemRect.left)
        {
            continue;
        }

        const bool highlighted = highlightedIndex == std::optional<size_t>{index};
        const bool pressed     = _pressedIndex.has_value() && _pressedIndex.value() == index;
        // W5.4: the highlighted item at its resting look, or as its fields show it while they move; the item the highlight
        // left fades out with the tint it left with.
        float shown = highlighted && item.enabled ? 1.0f : 0.0f;
        float press = pressed ? 1.0f : 0.0f;
        if (_motion && highlighted && _motion->currentIndex == index)
        {
            shown = Detail::PaintedColorProgress(theme, Detail::ShownValue(&host, _motion->shown), shown);
            press = Detail::PaintedColorProgress(theme, Detail::ShownValue(&host, _motion->press), press);
        }
        else if (_motion && ! highlighted && _motion->leavingIndex == index && item.enabled)
        {
            shown = Detail::PaintedColorProgress(theme, Detail::ShownValue(&host, _motion->leaving), 0.0f);
            press = _motion->leavingPress;
        }
        if (shown > 0.0f)
        {
            const D2D1_COLOR_F tint = Detail::MixMotionColor(theme.headerHovered, theme.headerPressed, press);
            const D2D1_COLOR_F fill = Detail::MixMotionColor(Detail::ShownColor(tint, false), tint, shown);
            DrawRoundedRect(host, itemRect, fill, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), kMenuBarItemCornerRadiusDip);
        }

        const D2D1_COLOR_F textColor = item.enabled ? theme.text : theme.disabledText;
        DrawCenteredText(
            host, item.text, itemRect, fontRole, textColor, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, GetFlowDirection());
    }
}

bool MenuBar::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    const std::optional<size_t> hit = HitTestItem(host, MakePointDip(point));
    if (_hoveredIndex != hit)
    {
        TraceMenuBarPointerEvent(L"mouse-move-hover-change", host, point, hit, _pressedIndex, _selectedIndex, _items.size());
        _hoveredIndex = hit;
        if (_onHoverChanged)
        {
            const std::weak_ptr<int> lifetime = GetLifetimeToken();
            auto onHoverChanged               = _onHoverChanged;
            (*onHoverChanged)(GetHoveredIndex());
            onHoverChanged.reset();
            if (lifetime.expired())
            {
                return true;
            }
        }
        InvalidateIfInteractive(host);
    }
    return true;
}

bool MenuBar::OnMouseLeave(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    if (_hoveredIndex.has_value())
    {
        _hoveredIndex.reset();
        if (_onHoverChanged)
        {
            const std::weak_ptr<int> lifetime = GetLifetimeToken();
            auto onHoverChanged               = _onHoverChanged;
            (*onHoverChanged)(std::nullopt);
            onHoverChanged.reset();
            if (lifetime.expired())
            {
                return true;
            }
        }
        InvalidateIfInteractive(host);
    }
    return true;
}

void MenuBar::OnCaptureLost(ControlHost& host)
{
    if (_pressedIndex.has_value())
    {
        _pressedIndex.reset();
        InvalidateIfInteractive(host);
    }
}

bool MenuBar::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton)
    {
        return false;
    }

    const std::optional<size_t> hit = HitTestItem(host, MakePointDip(point));
    TraceMenuBarPointerEvent(L"mouse-down", host, point, hit, _pressedIndex, _selectedIndex, _items.size());
    if (! hit.has_value() || ! _items[hit.value()].enabled)
    {
        return false;
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    _selectedIndex = hit;
    _pressedIndex  = hit;
    InvalidateIfInteractive(host);
    return true;
}

bool MenuBar::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton)
    {
        return false;
    }

    const std::optional<size_t> hit     = HitTestItem(host, MakePointDip(point));
    const std::optional<size_t> pressed = _pressedIndex;
    TraceMenuBarPointerEvent(L"mouse-up", host, point, hit, pressed, _selectedIndex, _items.size());
    _pressedIndex = std::nullopt;
    InvalidateIfInteractive(host);

    if (! pressed.has_value() || hit != pressed)
    {
        Debug::Info(L"DxUi::MenuTrace MenuBar mouse-up-rejected hwnd={:#x} capture={:#x} hit={} pressed={} selected={}",
                    reinterpret_cast<uintptr_t>(host.GetHwnd()),
                    reinterpret_cast<uintptr_t>(GetCapture()),
                    TraceOptionalIndex(hit),
                    TraceOptionalIndex(pressed),
                    TraceOptionalIndex(_selectedIndex));
        return false;
    }

    const size_t openIndex = pressed.value();
    Debug::Info(L"DxUi::MenuTrace MenuBar mouse-up-open hwnd={:#x} captureBeforeRelease={:#x} index={}",
                reinterpret_cast<uintptr_t>(host.GetHwnd()),
                reinterpret_cast<uintptr_t>(GetCapture()),
                openIndex);
    host.ReleaseMouseCapture();
    Debug::Info(L"DxUi::MenuTrace MenuBar mouse-up-after-release hwnd={:#x} capture={:#x} index={}",
                reinterpret_cast<uintptr_t>(host.GetHwnd()),
                reinterpret_cast<uintptr_t>(GetCapture()),
                openIndex);
    return ActivateItem(host, openIndex, false);
}

void MenuBar::PropagateHost(ControlHost* host) noexcept
{
    const bool hostChanged = GetHost() != host;
    // W5.4: a highlight in flight lands where it goes (no host ticks it there); its block goes at the next tick.
    if (hostChanged && _motion)
    {
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        _motion->leavingIndex = Motion::kNoItem;
    }
    Control::PropagateHost(host);
    if (hostChanged)
    {
        InvalidateMenuBarLayoutCache();
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void MenuBar::OnBoundsChanged() noexcept
{
    InvalidateMenuBarLayoutCache();
}

void MenuBar::OnFlowDirectionChanged() noexcept
{
    Control::OnFlowDirectionChanged();
    InvalidateMenuBarLayoutCache();
}

void MenuBar::OnDensityChanged() noexcept
{
    Control::OnDensityChanged();
    InvalidateMenuBarLayoutCache();
}

void MenuBar::OnHostDpiChanged(ControlHost& host) noexcept
{
    Control::OnHostDpiChanged(host);
    InvalidateMenuBarLayoutCache();
}

bool MenuBar::OnKeyDown(ControlHost& host, UINT virtualKey, UINT /*modifiers*/)
{
    if (_items.empty())
    {
        return false;
    }
    const bool rightToLeft = IsRightToLeft();

    const auto findDirectionalItem = [this](std::optional<size_t> current, bool forward) -> std::optional<size_t>
    {
        if (_items.empty())
        {
            return std::nullopt;
        }

        if (! current.has_value())
        {
            const auto begin = forward ? size_t{0u} : (_items.size() - 1u);
            const auto end   = forward ? _items.size() : static_cast<size_t>(-1);
            if (forward)
            {
                for (size_t index = begin; index < end; ++index)
                {
                    if (_items[index].enabled)
                    {
                        return index;
                    }
                }
            }
            else
            {
                for (size_t index = begin + 1u; index > 0u; --index)
                {
                    if (_items[index - 1u].enabled)
                    {
                        return index - 1u;
                    }
                }
            }
            return std::nullopt;
        }

        for (size_t step = 1u; step <= _items.size(); ++step)
        {
            const size_t next =
                forward ? ((current.value() + step) % _items.size()) : ((current.value() + _items.size() - (step % _items.size())) % _items.size());
            if (_items[next].enabled)
            {
                return next;
            }
        }
        return std::nullopt;
    };

    switch (virtualKey)
    {
        case VK_LEFT:
            if (const std::optional<size_t> next = findDirectionalItem(_selectedIndex, rightToLeft); next.has_value())
            {
                _selectedIndex = next;
                InvalidateIfInteractive(host);
                return true;
            }
            return false;
        case VK_RIGHT:
            if (const std::optional<size_t> next = findDirectionalItem(_selectedIndex, ! rightToLeft); next.has_value())
            {
                _selectedIndex = next;
                InvalidateIfInteractive(host);
                return true;
            }
            return false;
        case VK_HOME:
            if (const std::optional<size_t> next = findDirectionalItem(std::nullopt, true); next.has_value())
            {
                _selectedIndex = next;
                InvalidateIfInteractive(host);
                return true;
            }
            return false;
        case VK_END:
            if (const std::optional<size_t> next = findDirectionalItem(std::nullopt, false); next.has_value())
            {
                _selectedIndex = next;
                InvalidateIfInteractive(host);
                return true;
            }
            return false;
        case VK_DOWN:
        case VK_RETURN:
        case VK_SPACE: return ActivateSelected(host, true);
        default: return false;
    }
}

bool MenuBar::OnMnemonic(ControlHost& host)
{
    return ActivateSelected(host, true);
}

void MenuBar::OnFocusChanged(ControlHost& host, bool focused)
{
    Control::OnFocusChanged(host, focused);
    if (! focused)
    {
        _pressedIndex.reset();
        _hoveredIndex.reset();
        if (! _retainSelectedIndexOnFocusLost)
        {
            _selectedIndex.reset();
        }
    }
    else if (! _selectedIndex.has_value())
    {
        for (size_t index = 0; index < _items.size(); ++index)
        {
            if (_items[index].enabled)
            {
                _selectedIndex = index;
                break;
            }
        }
    }
    InvalidateIfInteractive(host);
}

std::optional<size_t> MenuBar::GetVisualHighlightIndex() const noexcept
{
    const auto sanitize = [this](std::optional<size_t> index) noexcept -> std::optional<size_t>
    { return (index.has_value() && index.value() < _items.size() && _items[index.value()].enabled) ? index : std::nullopt; };

    if (const std::optional<size_t> pressed = sanitize(_pressedIndex); pressed.has_value())
    {
        return pressed;
    }
    if (const std::optional<size_t> selected = sanitize(_selectedIndex); selected.has_value())
    {
        return selected;
    }
    return sanitize(_hoveredIndex);
}

std::optional<size_t> MenuBar::HitTestItem(const ControlHost& host, PointDip pointDip) const noexcept
{
    const D2D1_POINT_2F point        = pointDip.AsD2D();
    const D2D1_RECT_F bounds         = GetBounds();
    const MenuBarLayoutCache& layout = EnsureMenuBarLayoutCache(host);
    for (size_t index = 0; index < layout.itemRects.size(); ++index)
    {
        D2D1_RECT_F hitRect = layout.itemRects[index];
        hitRect.top         = bounds.top;
        hitRect.bottom      = bounds.bottom;
        if (PointInRect(hitRect, point))
        {
            return index;
        }
    }
    return std::nullopt;
}

void MenuBar::InvalidateMenuBarLayoutCache() const noexcept
{
    _menuBarLayoutCache.valid = false;
}

const MenuBar::MenuBarLayoutCache& MenuBar::EnsureMenuBarLayoutCache(const ControlHost& host) const noexcept
{
    // Layout-cache allocation failure remains fatal by repository policy; noexcept is intentional at this UI boundary.
    const D2D1_RECT_F bounds                        = GetBounds();
    const ThemePalette& theme                       = host.GetTheme();
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const FontRole fontRole                         = ResolveMenuBarFontRole(theme);
    const float menuBarHeightDip                    = ResolveMenuBarHeightDip(theme);
    const float insetDip                            = ResolveMenuBarInsetDip(theme);
    const float itemGapDip                          = ResolveMenuBarItemGapDip(theme);
    const float itemPaddingXDip                     = ResolveMenuBarItemPaddingXDip(theme);
    const float measureHeightDip                    = ResolveMenuBarItemMeasureHeightDip(theme);
    auto* format = host.GetTextFormat(fontRole, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, readingDirection);

    const MenuBarLayoutCache& cached = _menuBarLayoutCache;
    if (cached.valid && cached.host == &host && cached.bounds.left == bounds.left && cached.bounds.top == bounds.top && cached.bounds.right == bounds.right &&
        cached.bounds.bottom == bounds.bottom && cached.readingDirection == readingDirection && cached.textFormat.get() == format &&
        cached.fontRole == fontRole && cached.menuBarHeightDip == menuBarHeightDip && cached.insetDip == insetDip && cached.itemGapDip == itemGapDip &&
        cached.itemPaddingXDip == itemPaddingXDip && cached.measureHeightDip == measureHeightDip && cached.itemRects.size() == _items.size())
    {
        return _menuBarLayoutCache;
    }

    MenuBarLayoutCache& layout = _menuBarLayoutCache;
    layout.valid               = true;
    layout.host                = &host;
    layout.bounds              = bounds;
    layout.readingDirection    = readingDirection;
    layout.textFormat          = format;
    layout.fontRole            = fontRole;
    layout.menuBarHeightDip    = menuBarHeightDip;
    layout.insetDip            = insetDip;
    layout.itemGapDip          = itemGapDip;
    layout.itemPaddingXDip     = itemPaddingXDip;
    layout.measureHeightDip    = measureHeightDip;
    layout.itemWidthsDip.clear();
    layout.itemRects.clear();
    layout.itemWidthsDip.reserve(_items.size());
    layout.itemRects.reserve(_items.size());

    const float top        = bounds.top + insetDip;
    const float bottom     = (std::min)(bounds.bottom, bounds.top + menuBarHeightDip - insetDip);
    const bool rightToLeft = IsRightToLeft();
    float leadingCursor    = rightToLeft ? (bounds.right - insetDip) : (bounds.left + insetDip);
    float trailingCursor   = rightToLeft ? (bounds.left + insetDip) : (bounds.right - insetDip);

    for (size_t itemIndex = 0; itemIndex < _items.size(); ++itemIndex)
    {
        const MenuBarItem& item = _items[itemIndex];
        const float width       = MeasureItemWidth(host, item);
        layout.itemWidthsDip.push_back(width);
        D2D1_RECT_F itemRect{};
        if (item.rightJustified)
        {
            itemRect       = rightToLeft ? D2D1::RectF(trailingCursor, top, trailingCursor + width, bottom)
                                         : D2D1::RectF(trailingCursor - width, top, trailingCursor, bottom);
            trailingCursor = rightToLeft ? (itemRect.right + itemGapDip) : (itemRect.left - itemGapDip);
        }
        else
        {
            itemRect =
                rightToLeft ? D2D1::RectF(leadingCursor - width, top, leadingCursor, bottom) : D2D1::RectF(leadingCursor, top, leadingCursor + width, bottom);
            leadingCursor = rightToLeft ? (itemRect.left - itemGapDip) : (itemRect.right + itemGapDip);
        }

        layout.itemRects.push_back(itemRect);
    }

    if (Debug::Perf::IsCaptureEnabled())
    {
        Debug::Perf::Emit(
            L"dxui.menubar.layout_rebuild_count", L"", 0u, static_cast<uint64_t>(layout.itemRects.size()), static_cast<uint64_t>(_items.size()), S_OK);
    }

    return layout;
}

D2D1_RECT_F MenuBar::GetItemRect(const ControlHost& host, size_t index) const noexcept
{
    const MenuBarLayoutCache& layout = EnsureMenuBarLayoutCache(host);
    if (index >= layout.itemRects.size())
    {
        return D2D1::RectF();
    }

    return layout.itemRects[index];
}

float MenuBar::MeasureItemWidth(const ControlHost& host, const MenuBarItem& item) const noexcept
{
    auto* factory                = host.GetWriteFactory();
    const ThemePalette& theme    = host.GetTheme();
    const float itemPaddingXDip  = ResolveMenuBarItemPaddingXDip(theme);
    const float measureHeightDip = ResolveMenuBarItemMeasureHeightDip(theme);
    const FontRole fontRole      = ResolveMenuBarFontRole(theme);
    auto* format =
        host.GetTextFormat(fontRole, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(GetFlowDirection()));
    if (! factory || ! format || item.text.empty())
    {
        return (itemPaddingXDip * 2.0f) + 24.0f;
    }

    wil::com_ptr<IDWriteTextLayout> layout;
    if (FAILED(
            CountedCreateTextLayout(factory, item.text.data(), static_cast<UINT32>(item.text.size()), format, 512.0f, measureHeightDip, layout.addressof())) ||
        ! layout)
    {
        return (itemPaddingXDip * 2.0f) + 24.0f;
    }

    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout->GetMetrics(&metrics)))
    {
        return (itemPaddingXDip * 2.0f) + 24.0f;
    }

    return (itemPaddingXDip * 2.0f) + metrics.widthIncludingTrailingWhitespace;
}

std::optional<size_t> MenuBar::FindMnemonicItem(wchar_t mnemonic) const noexcept
{
    const wchar_t normalizedMnemonic = NormalizeMnemonicChar(mnemonic);
    if (normalizedMnemonic == L'\0')
    {
        return std::nullopt;
    }

    for (size_t index = 0; index < _items.size(); ++index)
    {
        if (! _items[index].enabled)
        {
            continue;
        }

        if (NormalizeMnemonicChar(_items[index].mnemonic) == normalizedMnemonic)
        {
            return index;
        }
    }

    return std::nullopt;
}

void MenuBar::InvalidateIfInteractive(ControlHost& host) noexcept
{
    // W5.4: the highlight moves to the state just changed (a start's wake can run the application's code).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    SyncHighlightMotion();
    if (lifetime.expired())
        return;
    if (IsVisible())
    {
        Invalidate(host);
    }
}

// --- TabControl ---

TabControl::TabControl()
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::TabControl);
    EnableVisualContentPreparation();
    SetFocusable(true);
}

// TabControl's motion (W5.4): the selection position in tab units under spring.spatial, and the position the last paint drew
// the chrome at (Paint records it; the next motion frame repaints the strip from there). The block is released once the
// position is at rest (_selectedIndex holds it). `fromTab` is the tab the motion started on, when it started exactly on one;
// the preparation pass prepares `from`, that tab's chrome geometry, so a frame that shows the chrome there draws it as at rest.
// `focus` is the focus ring's opacity under spring.micro (W5.4); the block is released once it is at rest too.
// `glide` is the reorder glide (W5.5): one spring.spatial field per tab, in the model's order, whose value is where the strip
// draws the tab's leading edge and whose target is its place at rest, both along the strip's content (a scroll moves neither).
// Sized at a reorder drag's start and kept until the drag ends and every tab has landed; the block is not released before.
// `page` is the page change's cross-fade (W5.4): the incoming page's opacity under curve.page (curve.fade
// under the Reduce form of reduced motion), from 0 to 1, over `pageShot`, the picture of what the page area showed at the change
// (made by the PageHost's snapshot mechanism on `pageContext`, a device context of its own). The picture and the context are
// released when the fade lands, at once or at its end; `pageDpi` and `pageTheme` are what the picture was made under (a frame
// under another DPI, theme or device lands the fade).
// `lifted` is the dragged tab's picture, from a reorder drag's start to its end, or to the end of its travel to the tab's slot
// after a drop or a cancel; the block is not released before.
struct TabControl::LiftedTab final
{
    LiftedTab()                            = default;
    LiftedTab(const LiftedTab&)            = delete;
    LiftedTab& operator=(const LiftedTab&) = delete;
    LiftedTab(LiftedTab&&)                 = delete;
    LiftedTab& operator=(LiftedTab&&)      = delete;
    // It can go long before the block, whose release alone tells a probe to forget its fields: an installed probe forgets the
    // travel's here.
    ~LiftedTab()
    {
        Detail::ForgetMotionField(&travel);
    }

    uint32_t tabId = 0u;       // the tab, by the low 32 bits of its identity, as the gesture names it
    bool wanted    = true;     // a picture may be made; false once one could not be
    bool moved     = false;    // made since the last MoveLiftedTab
    float leftDip  = 0.0f;     // where the tab's left edge is held, before Paint puts it on whole device pixels
    bool travels   = false;    // the drag is over: `travel` holds the place, no longer leftDip
    D2D1_RECT_F tabRect{};     // the tab's rectangle when the picture was made
    Detail::PageSnapshot shot; // the tab and its shadow
    // The travel: the distance along the row from the tab's slot, to 0. A scroll of the strip takes the picture with the slot.
    Detail::AnimatedFloat travel{0.0f, Detail::MotionToken::SpringSpatial};
    float travelSide = 1.0f; // the side of the slot the travel started on: the sign of its first distance
    // A value of the travel as the picture is drawn: the spring passes the slot and comes back, the picture stops where it first
    // reaches it (unlike a gliding tab, which shows its spring's pass). The tick and the paint both read the travel through this.
    [[nodiscard]] float DrawnTravel(float value) const noexcept
    {
        return travelSide < 0.0f ? (std::min)(value, 0.0f) : (std::max)(value, 0.0f);
    }
    // What the picture was made under: a paint under another releases it.
    wil::com_ptr_nothrow<ID2D1Device> device;
    float dpi = 0.0f;
    std::array<D2D1_COLOR_F, 6u> theme{};
    bool highContrast = false;

    void ReleasePicture() noexcept
    {
        shot = Detail::PageSnapshot{};
        device.reset();
        wanted = true;
    }
};

struct TabControl::Motion final
{
    Motion()                         = default;
    Motion(const Motion&)            = delete;
    Motion& operator=(const Motion&) = delete;
    Motion(Motion&&)                 = delete;
    Motion& operator=(Motion&&)      = delete;
    ~Motion()                        = default;
    std::unique_ptr<LiftedTab> lifted;
    Detail::AnimatedFloat position;
    Detail::AnimatedFloat focus;
    Detail::AnimatedFloat page{1.0f, Detail::MotionToken::CurvePage};
    mutable float painted = 0.0f;
    std::optional<size_t> fromTab;
    PreparedAttachedGeometry from;
    std::vector<Detail::AnimatedFloat> glide;
    Detail::PageSnapshot pageShot;
    wil::com_ptr_nothrow<ID2D1DeviceContext> pageContext;
    float pageDpi = 0.0f;
    std::array<D2D1_COLOR_F, 3u> pageTheme{};
    bool pageHighContrast = false;

    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(position, focus, page);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(position, focus, page);
    }
    // Releases the page change's picture and its device context (nothing of a fade outlives it).
    void ReleasePagePicture() noexcept
    {
        pageShot = Detail::PageSnapshot{};
        pageContext.reset();
    }
};

namespace
{
// What a page change's picture holds: `previous` (the picture of a fade the change interrupts) at `previousOpacity`, under the
// page that shows now at `pageOpacity` (under a layer below 1), both inside the content rectangle `clip`.
struct TabPagePicturePaint final
{
    const Control* page                  = nullptr;
    const Detail::PageSnapshot* previous = nullptr;
    float previousOpacity                = 0.0f;
    float pageOpacity                    = 1.0f;
    D2D1_RECT_F clip{};
};

void PaintTabPagePicture(ControlHost& host, const void* context)
{
    const auto& paint      = *static_cast<const TabPagePicturePaint*>(context);
    ID2D1DeviceContext& dc = *host.GetDeviceContext();
    if (paint.previous && paint.previous->bitmap)
        PageTransitionAccess::DrawSnapshot(dc, *paint.previous->bitmap, paint.previous->rectDip, paint.previousOpacity, paint.clip);
    if (paint.pageOpacity <= 0.0f)
        return;
    const bool fades = paint.pageOpacity < 1.0f;
    if (fades)
        SurfaceBackdropAccess::PushLayer(
            host,
            dc,
            D2D1::LayerParameters1(
                paint.clip, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), paint.pageOpacity, nullptr, D2D1_LAYER_OPTIONS1_NONE),
            nullptr);
    const auto pop = wil::scope_exit([&]() noexcept
    {
        if (fades)
            SurfaceBackdropAccess::PopLayer(host, dc);
    });
    {
        Detail::NotePaintDispatch();
        const PaintExtentAccess::PaintingScope painting(host, *paint.page);
        if (! painting.SkipsPaint())
            paint.page->Paint(host);
    }
    const PaintExtentAccess::OverlayScope overlay(host, *paint.page);
    paint.page->PaintOverlay(host);
}

// The theme colours a page change's picture is compared under: the page area's card, the window and the text.
[[nodiscard]] std::array<D2D1_COLOR_F, 3u> TabPageThemeMark(const ThemePalette& theme) noexcept
{
    return {theme.cardBackground, theme.windowBackground, theme.text};
}
// Every color the dragged tab's picture draws with (PaintLiftedTabPicture and the tab's content).
[[nodiscard]] std::array<D2D1_COLOR_F, 6u> LiftedTabThemeMark(const ThemePalette& theme) noexcept
{
    return {theme.cardBackground, theme.windowBackground, theme.text, theme.subduedText, theme.borderDefault, theme.border};
}
template <size_t Count> [[nodiscard]] bool SameTabPageThemeMark(const std::array<D2D1_COLOR_F, Count>& a, const std::array<D2D1_COLOR_F, Count>& b) noexcept
{
    for (size_t index = 0u; index < a.size(); ++index)
        if (a[index].r != b[index].r || a[index].g != b[index].g || a[index].b != b[index].b || a[index].a != b[index].a)
            return false;
    return true;
}
} // namespace

void TabControl::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

std::optional<float> TabControl::GetShownSelectionPosition() const noexcept
{
    if (! _selectedIndex)
        return std::nullopt;
    if (! _motion)
        return static_cast<float>(_selectedIndex.value());
    return Detail::ShownValue(GetHost(), _motion->position);
}

D2D1_RECT_F TabControl::GetSelectionIndicatorRect(float position, float pixelScale) const noexcept
{
    // Between the visible tabs on either side of the position (a hidden tab has no rectangle), by the position's share of the
    // way from one to the other: the left edge, the right edge and so the width move together. Held on the row of tabs. Each of
    // the two is taken where it is drawn, so a selection change while the tabs glide starts from the chrome's drawn place.
    const std::vector<D2D1_RECT_F>& rects = EnsureTabHeaderLayoutCache().tabRects;
    if (rects.empty())
        return D2D1::RectF();
    const auto shown    = [&rects](size_t index) noexcept { return rects[index].right > rects[index].left; };
    const float clamped = std::clamp(position, 0.0f, static_cast<float>(rects.size() - 1u));
    auto lower          = static_cast<size_t>(std::floor(clamped));
    auto upper          = static_cast<size_t>(std::ceil(clamped));
    while (lower > 0u && ! shown(lower))
        --lower;
    while (upper + 1u < rects.size() && ! shown(upper))
        ++upper;
    if (! shown(lower))
        lower = upper;
    if (! shown(upper))
        upper = lower;
    const D2D1_RECT_F from = GetDrawnTabRect(lower, pixelScale);
    if (lower == upper)
        return from;
    const float t        = Detail::ClampProgress((clamped - static_cast<float>(lower)) / static_cast<float>(upper - lower));
    const D2D1_RECT_F to = GetDrawnTabRect(upper, pixelScale);
    return D2D1::RectF(
        std::lerp(from.left, to.left, t), std::lerp(from.top, to.top, t), std::lerp(from.right, to.right, t), std::lerp(from.bottom, to.bottom, t));
}

void TabControl::MoveSelectionPosition(std::optional<float> from) noexcept
{
    // Another tab selected while a dropped tab's picture travels: the picture has the selected look, so it goes at once. The
    // selection's own change repaints the strip.
    if (IsLiftedTabTravelling() && ! GetShownLiftedTab())
        ReleaseLiftedTab();
    if (! _selectedIndex || ! from)
    {
        // From or to no selection: nothing to move between; a changed selection lands at once.
        if (_motion)
            LandSelectionPosition();
        else if (from != GetShownSelectionPosition())
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringSpatial);
        return;
    }
    const auto target = static_cast<float>(_selectedIndex.value());
    const bool land   = Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial);
    if (! _motion)
    {
        // No block: the chrome shows on the selected tab already. A change that lands needs none; the first motion allocates
        // it, the position where the chrome was.
        if (from.value() == target)
            return;
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringSpatial);
            return;
        }
        EnsureSelectionMotionBlock(_motion, from.value(), HasFocus());
        _motion->painted = from.value();
    }
    else if (_motion->position.IsAtRest() && _motion->position.Target() != from.value() && ! land)
    {
        // A block at rest elsewhere than where the chrome showed (review B, M-1: a block the focus ring's change made, at rest
        // on the new selection): the motion starts from where the chrome showed.
        _motion->position.Snap(from.value());
        _motion->painted = from.value();
    }
    // The tab the motion starts on, if it starts exactly on one (the chrome at rest there, or a motion that already reached it).
    const float start = from.value();
    _motion->fromTab  = start == std::floor(start) && start >= 0.0f && static_cast<size_t>(start) < _tabs.size()
                            ? std::optional<size_t>(static_cast<size_t>(start))
                            : std::nullopt;
    // Retargeted in flight from its value and velocity; the selection's own change routed the repaint.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->position, target, Detail::MotionToken::SpringSpatial, land, Affects::None));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void TabControl::LandSelectionPosition() noexcept
{
    if (! _motion)
        return;
    const float target = _selectedIndex ? static_cast<float>(_selectedIndex.value()) : _motion->position.Target();
    // The focus ring around the chrome lands with it (its place jumps with the structure), and a page change's fade with them
    // (its picture is released). A landing routes no code before the last one.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool pageLanded             = LandPageFade();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->focus, HasFocus() ? 1.0f : 0.0f, Detail::MotionToken::SpringMicro, true, Affects::None));
    const bool moved = Detail::MoveAnimated(*this, _motion->position, target, Detail::MotionToken::SpringSpatial, true, Affects::Paint);
    if (pageLanded && ! moved && ! lifetime.expired())
        RouteAffects(Affects::Paint);
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

bool TabControl::LandPageFade() noexcept
{
    if (! _motion || (_motion->page.IsAtRest() && ! _motion->pageShot.bitmap))
        return false;
    _motion->ReleasePagePicture();
    if (_motion->page.IsAtRest())
        return false;
    const Detail::MotionToken token = _motion->page.Motion().Token();
    _motion->page.Snap(1.0f);
    Detail::NoteMotion(*this, &_motion->page, &_motion->page, token, 0u, true, Detail::MotionFieldKind::Scalar);
    return true;
}

TabControl::PageChange TabControl::PreparePageChange(std::optional<size_t> index) noexcept
{
    // The page area changes when a shown page gives way to another one: with no page before or after, no host or no content
    // area there is nothing to fade and nothing is recorded (as a PageHost given its first page).
    ControlHost* const host = GetHost();
    const auto& children    = AccessChildren();
    Control* const leaving  = GetSelectedPage();
    Control* const arriving = index && index.value() < children.size() ? children[index.value()].get() : nullptr;
    const D2D1_RECT_F area  = GetContentRect();
    if (! host || ! leaving || ! arriving || leaving == arriving || ! (area.right > area.left) || ! (area.bottom > area.top))
        return PageChange::None;
    // At once, with no picture (W5.6's Remove form and the shared rules): under Remove, a tab control not yet painted, disabled or
    // not shown (PageTransitionAccess::IsNotShown) or outside the view, a page that was not shown, a last
    // paint whose transform was not a translation, no device context.
    ID2D1DeviceContext* const dc = host->GetDeviceContext();
    if (! IsEnabled() || PageTransitionAccess::IsNotShown(*host, *this) || ! PaintExtentAccess::HasPainted(*this) ||
        Detail::ResolvePageTransitionMode(*host) == Detail::PageTransitionMode::Remove || ! MotionScheduleAccess::IsSeen(*host, *this) ||
        ! leaving->IsVisible() || ! std::isfinite(_paintOrigin.x) || ! std::isfinite(_paintOrigin.y) || ! dc)
        return PageChange::Lands;
    // The picture of what the page area shows now: the page that leaves, over a fade it interrupts at that fade's progress.
    const bool interrupts = _motion && ! _motion->page.IsAtRest() && _motion->pageShot.bitmap;
    const float shown     = interrupts ? Detail::ClampProgress(Detail::ShownValue(host, _motion->page)) : 1.0f;
    const TabPagePicturePaint paint{leaving, interrupts ? &_motion->pageShot : nullptr, 1.0f - shown, shown, area};
    wil::com_ptr_nothrow<ID2D1DeviceContext> context = _motion ? _motion->pageContext : nullptr;
    Detail::PageSnapshot shot;
    bool made                         = false;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    {
        // Outside a frame its text goes through the host's layout table as a paint's does (the Panel's removed-child picture
        // does the same); the picture is drawn on its own context, never on the host's.
        const TextLayoutPaintScope textScope(*host, true);
        static_cast<void>(TryControlCallback([&]
        {
            made = PageTransitionAccess::RenderSnapshot(*this,
                                                        *host,
                                                        *dc,
                                                        D2D1::Matrix3x2F::Translation(_paintOrigin.x, _paintOrigin.y),
                                                        context,
                                                        area,
                                                        0u,
                                                        Detail::PageSnapshotBudget(),
                                                        &PaintTabPagePicture,
                                                        &paint,
                                                        shot,
                                                        true);
        }));
    }
    // The page's paint is application code: it may have retired the tab control or moved it to another host.
    if (lifetime.expired())
        return PageChange::None;
    if (! made || GetHost() != host)
        return PageChange::Lands; // over the budget or not drawable: the page changes at once (a hidden page is never painted live)
    const float position = GetShownSelectionPosition().value_or(0.0f);
    if (! _motion)
    {
        EnsureSelectionMotionBlock(_motion, position, HasFocus());
        _motion->painted = position;
    }
    // The interrupted fade's picture is released here: at most two pictures exist, for the length of this call.
    float dpiY = 96.0f;
    dc->GetDpi(&_motion->pageDpi, &dpiY);
    _motion->pageShot         = std::move(shot);
    _motion->pageContext      = std::move(context);
    _motion->pageTheme        = TabPageThemeMark(host->GetTheme());
    _motion->pageHighContrast = host->GetTheme().highContrast;
    return PageChange::Fades;
}

void TabControl::FinishPageChange(PageChange change) noexcept
{
    if (change == PageChange::None)
        return;
    ControlHost* const host               = GetHost();
    const Detail::PageTransitionMode mode = host ? Detail::ResolvePageTransitionMode(*host) : Detail::PageTransitionMode::Remove;
    const Detail::MotionToken token       = Detail::PageChangeToken(mode);
    const MotionPolicy policy             = Detail::PageChangePolicy(mode);
    if (change == PageChange::Lands)
    {
        // One landing, no start and no tick (a fade it interrupts lands with it and releases its picture).
        if (! LandPageFade())
            Detail::NoteMotionLanding(*this, token);
        return;
    }
    if (! _motion || ! _motion->pageShot.bitmap)
        return;
    // From the picture at full opacity (what the area showed at the change) to the page that arrives; the selection's own
    // change routed the repaint.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    _motion->page.Snap(0.0f);
    static_cast<void>(Detail::AssignAnimated(*this, _motion->page, 1.0f, token, Affects::None, Detail::BeforeFirstPaint::Lands, &policy));
    if (! lifetime.expired() && _motion && _motion->page.IsAtRest())
        _motion->ReleasePagePicture(); // landed by the shared rules after all
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

bool TabControl::PaintPageFade(ControlHost& host) const
{
    Motion* const motion = _motion.get();
    if (! motion || motion->page.IsAtRest() || ! motion->pageShot.bitmap)
        return false;
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return false;
    // A picture made under another DPI, theme or device no longer matches what the page draws: released now, the page drawn at
    // rest, and the next tick lands the fade.
    float dpiX = 96.0f;
    float dpiY = 96.0f;
    dc->GetDpi(&dpiX, &dpiY);
    wil::com_ptr_nothrow<ID2D1Device> device;
    wil::com_ptr_nothrow<ID2D1Device> own;
    dc->GetDevice(device.put());
    if (motion->pageContext)
        motion->pageContext->GetDevice(own.put());
    if (dpiX != motion->pageDpi || device.get() != own.get() || host.GetTheme().highContrast != motion->pageHighContrast ||
        ! SameTabPageThemeMark(motion->pageTheme, TabPageThemeMark(host.GetTheme())))
    {
        motion->ReleasePagePicture();
        host.RequestAnimation(*this);
        return false;
    }
    const D2D1_RECT_F area = GetContentRect();
    const float shown      = Detail::ClampProgress(Detail::ShownValue(&host, motion->page));
    {
        // The picture is at the surface's DPI: drawn at it (W5.13), so a whole-pixel place is not resampled.
        const PaintExtentAccess::HostScaleScope hostScale(host);
        PageTransitionAccess::DrawSnapshot(*dc, *motion->pageShot.bitmap, motion->pageShot.rectDip, 1.0f - shown, area);
    }
    if (shown <= 0.0f)
        return true;
    // The page that arrives, live, under Direct2D's pooled layer while it fades (no layer resource is created), as a PageHost's
    // incoming page: its text is grayscale until the fade lands.
    const bool fades = shown < 1.0f;
    if (fades)
        SurfaceBackdropAccess::PushLayer(
            host,
            *dc,
            D2D1::LayerParameters1(area, nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::Matrix3x2F::Identity(), shown, nullptr, D2D1_LAYER_OPTIONS1_NONE),
            nullptr);
    const auto pop = wil::scope_exit([&]() noexcept
    {
        if (fades)
            SurfaceBackdropAccess::PopLayer(host, *dc);
    });
    Panel::Paint(host);
    return true;
}

bool TabControl::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // The selection indicator and its focus ring (W5.4) advance in one call, whose frames repaint only the strip of the header
    // they change, from where the last frame drew the indicator to where this one draws it with the ring around it, and never
    // the page under it (Detail::AdvanceAnimatedInk). Without a selection there is no ring to draw: it lands. Then the
    // children, as Panel::Tick does.
    // W5.9: a reorder drag resting near the strip's edge scrolls it. W5.5: then the tabs its slot passed glide, from the places
    // the scroll left them at (the glide is held along the strip's content, so the two add up without a jump).
    const std::weak_ptr<int> scrollLifetime = GetLifetimeToken();
    bool more                               = TickDragAutoScroll(host, nowTickMs);
    if (scrollLifetime.expired())
        return false;
    // W5.4: a page change's fade repaints the content rectangle alone, declared (never the header strip, the whole control or
    // the view); a fade whose picture a paint released (another DPI, theme or device) lands. Its picture and device context go
    // when it lands.
    if (_motion && ! _motion->page.IsAtRest())
    {
        if (! _motion->pageShot.bitmap)
            static_cast<void>(LandPageFade()); // the paint that released the picture drew the page at rest; one landing is noted
        else
        {
            const std::weak_ptr<int> pageLifetime = GetLifetimeToken();
            // Judged by the page change's own mode: a fade lands under Remove, one on curve.page under Reduce too.
            const MotionPolicy policy = Detail::PageChangePolicy(Detail::ResolvePageTransitionMode(host));
            more = Detail::AdvanceAnimatedInkUnder(policy, *this, host, nowTickMs, [this]() noexcept { return GetContentRect(); }, _motion->page) || more;
            if (pageLifetime.expired())
                return false;
        }
        if (_motion && _motion->page.IsAtRest())
            _motion->ReleasePagePicture();
    }
    if (_motion)
    {
        const std::weak_ptr<int> glideLifetime = GetLifetimeToken();
        more                                   = TickReorderGlide(host, nowTickMs) || more;
        if (glideLifetime.expired())
            return false;
        more = TickLiftedTab(host, nowTickMs) || more;
        if (glideLifetime.expired())
            return false;
    }
    if (_motion)
    {
        if (! _selectedIndex)
            _motion->focus.Land();
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        const uint64_t nowUs              = Detail::AnimationClockUs(nowTickMs);
        const float glideScale            = PaintExtentAccess::PixelScale(host);
        const auto strip                  = [this, nowUs, glideScale]() noexcept
        {
            const Detail::AnimatedFloat& field = _motion->position;
            const float shown                  = field.IsAtRest() ? field.Target() : field.Sample(nowUs).value;
            const D2D1_RECT_F was              = GetSelectionIndicatorRect(_motion->painted, glideScale);
            const D2D1_RECT_F is               = GetSelectionIndicatorRect(shown, glideScale);
            constexpr float reach              = kLibraryPaintReachDip + 1.0f; // the focus ring around the chrome, and antialiasing
            return D2D1::RectF((std::min)(was.left, is.left) - reach,
                               (std::min)(was.top, is.top) - reach,
                               (std::max)(was.right, is.right) + reach,
                               (std::max)(was.bottom, is.bottom) + kTabAttachFillExtensionDip + reach);
        };
        Detail::LandColorsThatNeverMix(host.GetTheme(), _motion->focus);
        more = Detail::AdvanceAnimatedInk(*this, host, nowTickMs, strip, _motion->position, _motion->focus) || more;
        if (lifetime.expired())
            return false;
        // W5.5: the block holds the reorder glide, and the dragged tab's picture, until they are dropped.
        if (_motion->glide.empty() && ! _motion->lifted)
            static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    }
    return Panel::Tick(host, nowTickMs) || more;
}

void TabControl::StateMotion(const ControlHost& /*host*/, bool& loop, uint64_t& settleTickMs) const noexcept
{
    // Its animated field (W5.4): it never loops; the motion settles when the position lands. Its pages request and state their
    // own motion. W5.5: the reorder glide settles when its last tab lands, a dropped tab's picture when it is at its slot.
    loop         = false;
    settleTickMs = 0u;
    if (_motion)
    {
        _motion->Apply([&](const auto&... fields) noexcept { Detail::StateAnimatedMotion(loop, settleTickMs, fields...); });
        for (const Detail::AnimatedFloat& field : _motion->glide)
            Detail::StateAnimatedMotion(loop, settleTickMs, field);
        if (_motion->lifted)
            Detail::StateAnimatedMotion(loop, settleTickMs, _motion->lifted->travel);
    }
}

void TabControl::OnEnabledChanged(bool enabled) noexcept
{
    // W5.9: a disabled tab control ends its reorder drag.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! enabled && ! CancelTabReorderDrag(GetHost()))
        return;
    Panel::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled tab control (W5.4): the position and the focus ring land, and the block is released.
    if (! enabled && ! lifetime.expired())
        LandSelectionPosition();
}

void TabControl::OnHidden() noexcept
{
    // W5.9: a hidden tab control (or one under a hidden ancestor) ends its reorder drag. W5.4: a page change's fade lands and
    // releases its picture (nothing is held for an unseen fade).
    const bool heldDrag = _motion && (! _motion->glide.empty() || _motion->lifted);
    if (! CancelTabReorderDrag(GetHost()))
        return;
    if (LandPageFade() || heldDrag)
    {
        // The tick asked for the block's release can run the application's code.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        Detail::ReleaseMotionAtNextTick(*this, _motion);
        if (lifetime.expired())
            return;
    }
    Panel::OnHidden();
}

uint64_t PageTransitionAccess::TabPagePictureBytes(const TabControl& tabs) noexcept
{
    return tabs._motion ? tabs._motion->pageShot.Bytes() : 0u;
}

void PageTransitionAccess::LandTabPageFade(TabControl& tabs) noexcept
{
    // A drag goes on without its picture, which the next move of a shown window makes again. A travel ends: the tick it asked
    // for already releases the block.
    if (tabs.IsLiftedTabTravelling())
        tabs.ReleaseLiftedTab();
    else if (tabs._motion && tabs._motion->lifted)
        tabs._motion->lifted->ReleasePicture();
    // W10.1: what OnHidden lands of a page change, for a window hidden or minimized around a shown tab control.
    if (tabs.LandPageFade())
        Detail::ReleaseMotionAtNextTick(tabs, tabs._motion);
}

uint64_t PageTransitionAccess::TabLiftedPictureBytes(const TabControl& tabs) noexcept
{
    return tabs._motion && tabs._motion->lifted ? tabs._motion->lifted->shot.Bytes() : 0u;
}

bool PageTransitionAccess::TabLiftedPictureTravels(const TabControl& tabs) noexcept
{
    return tabs.IsLiftedTabTravelling();
}

bool PageTransitionAccess::TabMotionHeld(const TabControl& tabs) noexcept
{
    return static_cast<bool>(tabs._motion);
}

D2D1_RECT_F PageTransitionAccess::TabLiftedPictureRect(const TabControl& tabs) noexcept
{
    const auto* const lifted      = tabs.GetShownLiftedTab();
    const ControlHost* const host = tabs.GetHost();
    if (! lifted || ! host)
        return D2D1::RectF();
    const float offset = tabs.GetLiftedOffsetDip(*lifted, PaintExtentAccess::PixelScale(*host));
    return D2D1::RectF(lifted->tabRect.left + offset, lifted->tabRect.top, lifted->tabRect.right + offset, lifted->tabRect.bottom);
}

float TabControl::GetShownFocusRing(const ControlHost& host) const noexcept
{
    const float rest = HasFocus() ? 1.0f : 0.0f;
    return _motion ? Detail::PaintedColorProgress(host.GetTheme(), Detail::ClampProgress(Detail::ShownValue(&host, _motion->focus)), rest) : rest;
}

void TabControl::OnFocusChanged(ControlHost& host, bool focused)
{
    // The ring fades in or out (W5.4, spring.micro), from the focus before the change: at once by the shared rules and in High
    // Contrast. The first frame repaints the ring through the control's own paint route; Tick repaints the ring alone.
    const bool was = HasFocus();
    Panel::OnFocusChanged(host, focused);
    if (was == focused)
        return;
    ControlHost* const current = GetHost();
    const bool land            = Detail::ColorChangeLandsAtOnce(current, *this);
    if (! _motion)
    {
        if (land)
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
            RouteAffects(Affects::Paint);
            return;
        }
        const float position = _selectedIndex ? static_cast<float>(_selectedIndex.value()) : 0.0f;
        EnsureSelectionMotionBlock(_motion, position, was);
        _motion->painted = position;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->focus, focused ? 1.0f : 0.0f, Detail::MotionToken::SpringMicro, land, Affects::Paint));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void TabControl::RemoveTab(size_t index) noexcept
{
    const auto& children = AccessChildren();
    if (index >= _tabs.size() || index >= children.size())
    {
        return;
    }

    Control* const page = children[index].get();
    if (! page)
    {
        return;
    }
    const std::weak_ptr<int> pageLifetime = GetControlLifetimeToken(*page);
    size_t removedIndex                   = 0u;
    static_cast<void>(RemoveTabByIdentity(page, pageLifetime, removedIndex));
}

std::optional<size_t> TabControl::FindTabIndex(const Control* page, const std::weak_ptr<int>& pageLifetime) const noexcept
{
    if (! page || pageLifetime.expired())
    {
        return std::nullopt;
    }

    const auto& children = AccessChildren();
    for (size_t index = 0u; index < children.size() && index < _tabs.size(); ++index)
    {
        if (children[index].get() == page && ! pageLifetime.expired())
        {
            return index;
        }
    }
    return std::nullopt;
}

std::unique_ptr<Control> TabControl::TakeTab(size_t index) noexcept
{
    auto& children = AccessChildren();
    if (index >= _tabs.size() || index >= children.size() || ! children[index])
        return {};
    Control* const page               = children[index].get();
    const std::weak_ptr<int> lifetime = GetControlLifetimeToken(*page);
    std::unique_ptr<Control> taken;
    size_t removedIndex = 0u;
    static_cast<void>(RemoveTabByIdentity(page, lifetime, removedIndex, &taken));
    return taken;
}

std::unique_ptr<Control> TabControl::TakeChild(size_t index) noexcept
{
    return TakeTab(index);
}

void TabControl::ClearChildren() noexcept
{
    if (! CancelTabReorderDrag(GetHost())) // W5.9: the tabs removed end a reorder drag
        return;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    _tabs.clear();
    _selectedIndex.reset();
    InvalidateTabHeaderLayoutCache();
    LandSelectionPosition();
    if (lifetime.expired())
        return;
    Panel::ClearChildren();
    if (! lifetime.expired())
        static_cast<void>(SyncLayout());
}

bool TabControl::RemoveTabByIdentity(Control* page, const std::weak_ptr<int>& pageLifetime, size_t& removedIndex, std::unique_ptr<Control>* takenPage) noexcept
{
    const std::weak_ptr<int> controlLifetime = GetLifetimeToken();
    std::optional<size_t> currentIndex       = FindTabIndex(page, pageLifetime);
    if (! currentIndex)
    {
        return false;
    }
    // W5.9: a tab removed ends a reorder drag. The control is not told that its capture is released, but its window is
    // (WM_CAPTURECHANGED), where the application may destroy the control or change the tabs. The removal repaints the strip; one
    // refused below does not, so where a drag or a glide ended the strip is repainted then.
    const bool endsReorder = _headerGesture.kind == HeaderGesture::Kind::TabReorderDrag || (_motion && (! _motion->glide.empty() || _motion->lifted));
    auto repaintRefused    = wil::scope_exit([&]() noexcept
    {
        if (! endsReorder || controlLifetime.expired())
            return;
        Detail::ReleaseMotionAtNextTick(*this, _motion);
        if (! controlLifetime.expired())
            RequestInvalidate();
    });
    if (! CancelTabReorderDrag(GetHost()) || ! FindTabIndex(page, pageLifetime))
        return false;
    ControlHost* const initialHost      = GetHost();
    const uint64_t focusBeforeObservers = initialHost ? initialHost->_focusRequestRevision : 0u;
    // Cancel forwarded capture while the page is still attached.
    NotifyContainersOfDetaching(*page, DescendantDetachPhase::Detaching);
    if (controlLifetime.expired())
        return false;
    currentIndex = FindTabIndex(page, pageLifetime);
    if (! currentIndex)
        return false;

    if (GetHost() != initialHost)
        return false;
    if (ControlHost* host = GetHost())
    {
        if (Control* focused = host->GetFocusControl(); host->_focusRequestRevision != focusBeforeObservers && focused && IsControlInTree(page, focused))
            return false;
        // The host's own capture, whatever capture scope a pointer callback opened, and every touch or pen contact's capture slot
        // inside the page (W5.8).
        if (Control* captured = host->_capturedControl; captured && IsControlInTree(page, captured))
        {
            const uint64_t focusBeforeCancellation = host->_focusRequestRevision;
            host->CancelCapturedControlInteraction();
            if (controlLifetime.expired() || pageLifetime.expired() || GetHost() != host)
                return false;
            if (Control* focused = host->GetFocusControl(); host->_focusRequestRevision != focusBeforeCancellation && focused && IsControlInTree(page, focused))
                return false;
            if (Control* restoredCapture = host->_capturedControl; restoredCapture && IsControlInTree(page, restoredCapture))
                return false;
            currentIndex = FindTabIndex(page, pageLifetime);
            if (! currentIndex)
                return false;
        }
        ControlCaptureAccess::CancelContactCapturesIn(*host, *page);
        if (controlLifetime.expired() || pageLifetime.expired() || GetHost() != host)
            return false;
        currentIndex = FindTabIndex(page, pageLifetime);
        if (! currentIndex)
            return false;
        if (Control* focused = host->GetFocusControl(); focused && IsControlInTree(page, focused))
        {
            // A focus callback may destroy the TabControl, remove the requested page, or shift it among its siblings.
            const uint64_t focusBeforeTransfer = host->_focusRequestRevision;
            if (! FocusControlAndSurvive(*host, *this) || controlLifetime.expired() || pageLifetime.expired() || GetHost() != host)
            {
                return false;
            }
            // A TabControl that cannot take focus (not focusable, disabled or hidden) refused it without a request, leaving
            // it in the page: clear it, as Panel::TakeChild does, unless a focus callback made a newer request.
            if (Control* stillFocused = host->GetFocusControl();
                stillFocused && IsControlInTree(page, stillFocused) && host->_focusRequestRevision == focusBeforeTransfer)
            {
                host->SetFocusControl(nullptr);
                if (controlLifetime.expired() || pageLifetime.expired() || GetHost() != host)
                    return false;
            }
            currentIndex = FindTabIndex(page, pageLifetime);
            if (! currentIndex)
            {
                return false;
            }
        }
        if (Control* focused = host->GetFocusControl(); focused && IsControlInTree(page, focused))
            return false;
        if (Control* captured = host->_capturedControl; captured && IsControlInTree(page, captured))
            return false;
    }

    repaintRefused.release();
    auto& children                       = AccessChildren();
    const size_t index                   = currentIndex.value();
    std::unique_ptr<Control> removedPage = std::move(children[index]);
    children.erase(children.begin() + static_cast<ptrdiff_t>(index));
    _tabs.erase(_tabs.begin() + static_cast<ptrdiff_t>(index));
    removedIndex = index;
    InvalidateTabHeaderLayoutCache();

    if (_tabs.empty())
    {
        _selectedIndex.reset();
    }
    else if (_selectedIndex.has_value())
    {
        if (_selectedIndex.value() > index)
        {
            _selectedIndex = _selectedIndex.value() - 1u;
        }
        else if (_selectedIndex.value() >= _tabs.size())
        {
            _selectedIndex = _tabs.size() - 1u;
        }

        if (! _tabs[_selectedIndex.value()].visible)
        {
            _selectedIndex.reset();
            for (size_t candidate = 0u; candidate < _tabs.size(); ++candidate)
            {
                if (_tabs[candidate].visible)
                {
                    _selectedIndex = candidate;
                    break;
                }
            }
        }
    }

    // Detach before hover callbacks so the removed page cannot regain focus.
    DetachChildPreservingInheritance(*removedPage);
    // A structural change lands the moving selection indicator on the selected tab (W5.4). After the detach, which reads this
    // control: the landing's requests can run the application's code, which may destroy it.
    if (! controlLifetime.expired())
        LandSelectionPosition();
    if (pageLifetime.expired())
    {
        static_cast<void>(removedPage.release());
        return false;
    }
    if (! controlLifetime.expired())
        NotifyContainersOfDetaching(*removedPage, DescendantDetachPhase::Detached);
    if (takenPage)
    {
        if (pageLifetime.expired())
        {
            static_cast<void>(removedPage.release());
            return false;
        }
        *takenPage = std::move(removedPage);
    }
    return ! controlLifetime.expired() && SyncLayout();
}

void TabControl::SetTabTitle(size_t index, std::wstring title)
{
    if (index >= _tabs.size())
    {
        return;
    }
    // A title names its tab item (UI Automation).
    Assign(_tabs[index].title,
           std::move(title),
           Affects::Paint | Affects::SemanticName,
           [this, index]() noexcept
    {
        // The tab first: ending the drag can run the application's code, which may change the tabs.
        _tabs[index].measuredTitleWidthDip.reset();
        _tabs[index].measuredTitleTextFormat = nullptr;
        InvalidateTabHeaderLayoutCache();
        if (! CancelTabReorderDrag(GetHost())) // W5.9: a tab retitled ends a reorder drag
            return;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        LandSelectionPosition();
        if (! lifetime.expired())
            static_cast<void>(SyncLayout(false));
    });
}

std::wstring_view TabControl::GetTabTitle(size_t index) const noexcept
{
    return index < _tabs.size() ? _tabs[index].title : std::wstring_view{};
}

void TabControl::SetTabTooltip(size_t index, std::wstring tooltipText)
{
    if (index >= _tabs.size())
    {
        return;
    }
    // Read when the pointer next rests on the tab.
    Assign(_tabs[index].tooltipText, std::move(tooltipText), Affects::None);
}

std::wstring_view TabControl::GetTabTooltip(size_t index) const noexcept
{
    return index < _tabs.size() ? _tabs[index].tooltipText : std::wstring_view{};
}

void TabControl::SetTabClosable(size_t index, bool closable) noexcept
{
    if (index >= _tabs.size())
    {
        return;
    }
    // The close button widens the tab's header, which moves the rectangles of this tab item and every later one that UI
    // Automation reports: they are republished with the tab items.
    Assign(_tabs[index].closable,
           closable,
           Affects::Paint | Affects::SemanticState,
           [this]() noexcept
    {
        InvalidateTabHeaderLayoutCache();
        if (! CancelTabReorderDrag(GetHost())) // W5.9: a tab made closable or not ends a reorder drag
            return;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        LandSelectionPosition();
        if (! lifetime.expired())
            static_cast<void>(SyncLayout(false));
    });
}

bool TabControl::IsTabClosable(size_t index) const noexcept
{
    return index < _tabs.size() && _tabs[index].closable;
}

void TabControl::SetTabVisible(size_t index, bool visible) noexcept
{
    if (index >= _tabs.size())
    {
        return;
    }
    // The visible tabs are the tab items UI Automation lists, and hiding the selected one selects another.
    Assign(_tabs[index].visible,
           visible,
           Affects::Paint | Affects::SemanticState,
           [this, index, visible]() noexcept
    {
        const bool endsPress = ! visible && IsPressedTab(index);
        if (! visible && _hoveredTabIndex == index)
        {
            _hoveredTabIndex.reset();
        }

        if (_selectedIndex == index && ! visible)
        {
            _selectedIndex.reset();
            for (size_t candidate = 0u; candidate < _tabs.size(); ++candidate)
            {
                if (_tabs[candidate].visible)
                {
                    _selectedIndex = candidate;
                    break;
                }
            }
        }
        else if (! _selectedIndex.has_value() && visible)
        {
            _selectedIndex = index;
        }

        InvalidateTabHeaderLayoutCache();
        // After the change of the tabs: ending the drag or the press can run the application's code, which may change them again.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        if (! CancelTabReorderDrag(GetHost())) // W5.9: a tab hidden or shown ends a reorder drag
            return;
        if (endsPress)
            CancelPointerGesture(GetHost());
        if (lifetime.expired())
            return;
        LandSelectionPosition();
        if (! lifetime.expired())
            static_cast<void>(SyncLayout(false));
    });
}

bool TabControl::IsTabVisible(size_t index) const noexcept
{
    return index < _tabs.size() && _tabs[index].visible;
}

void TabControl::SetTabReorderingEnabled(bool enabled) noexcept
{
    Assign(_tabReorderingEnabled,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (! enabled)
        {
            static_cast<void>(CancelTabReorderDrag(GetHost(), true)); // W5.5: the passed tabs glide back
        }
    });
}

bool TabControl::IsTabReorderingEnabled() const noexcept
{
    return _tabReorderingEnabled;
}

size_t TabControl::GetTabCount() const noexcept
{
    return _tabs.size();
}

size_t TabControl::GetVisibleTabCount() const noexcept
{
    return static_cast<size_t>(std::count_if(_tabs.begin(), _tabs.end(), [](const TabItem& tab) noexcept { return tab.visible; }));
}

void TabControl::SetSelectedIndex(std::optional<size_t> index) noexcept
{
    if (index.has_value() && (index.value() >= _tabs.size() || ! _tabs[index.value()].visible))
    {
        index.reset();
        for (size_t candidate = _tabs.size(); candidate > 0u; --candidate)
        {
            if (_tabs[candidate - 1u].visible)
            {
                index = candidate - 1u;
                break;
            }
        }
    }
    // The selected tab item, and the one a focused tab control reports focused; the page switches at once and the selected tab
    // chrome moves there from where it shows (W5.4). The page area cross-fades from a picture of the page that leaves, made
    // before it is hidden.
    const std::optional<float> from   = GetShownSelectionPosition();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const PageChange change           = index != _selectedIndex ? PreparePageChange(index) : PageChange::None;
    if (lifetime.expired())
        return;
    Assign(_selectedIndex, index, Affects::Paint | Affects::SemanticState, [this]() noexcept { static_cast<void>(SyncLayout(false)); });
    if (! lifetime.expired())
        MoveSelectionPosition(from);
    if (! lifetime.expired())
        FinishPageChange(change);
}

std::optional<size_t> TabControl::GetSelectedIndex() const noexcept
{
    return _selectedIndex;
}

Control* TabControl::GetSelectedPage() noexcept
{
    auto& children = AccessChildren();
    return (_selectedIndex.has_value() && _selectedIndex.value() < children.size()) ? children[_selectedIndex.value()].get() : nullptr;
}

const Control* TabControl::GetSelectedPage() const noexcept
{
    const auto& children = AccessChildren();
    return (_selectedIndex.has_value() && _selectedIndex.value() < children.size()) ? children[_selectedIndex.value()].get() : nullptr;
}

void TabControl::SetOnSelectionChanged(std::function<void(size_t)> onSelectionChanged)
{
    ReplaceControlCallback(_onSelectionChanged, std::move(onSelectionChanged));
}

void TabControl::SetOnTabCloseRequested(std::function<bool(size_t)> onTabCloseRequested)
{
    ReplaceControlCallback(_onTabCloseRequested, std::move(onTabCloseRequested));
}

void TabControl::SetOnTabClosed(std::function<void(size_t)> onTabClosed)
{
    ReplaceControlCallback(_onTabClosed, std::move(onTabClosed));
}

void TabControl::SetOnTabReordered(std::function<void(size_t, size_t)> onTabReordered)
{
    ReplaceControlCallback(_onTabReordered, std::move(onTabReordered));
}

D2D1_RECT_F TabControl::GetHeaderRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    return D2D1::RectF(bounds.left, bounds.top, bounds.right, (std::min)(bounds.bottom, bounds.top + kTabStripHeightDip));
}

D2D1_RECT_F TabControl::GetContentRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    const D2D1_RECT_F header = GetHeaderRect();
    return D2D1::RectF(bounds.left, header.bottom, bounds.right, bounds.bottom);
}

void TabControl::InvalidateTabHeaderLayoutCache() const noexcept
{
    _tabHeaderLayoutCache.valid = false;
    RequestVisualContentPreparation(false);
}

void TabControl::InvalidateTabTitleMeasurements() const noexcept
{
    for (const TabItem& tab : _tabs)
    {
        tab.measuredTitleWidthDip.reset();
        tab.measuredTitleTextFormat.reset();
        tab.measuredTitleReadingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    }
    InvalidateTabHeaderLayoutCache();
}

bool TabControl::NeedsOverflowButtons() const noexcept
{
    return EnsureTabHeaderLayoutCache().needsOverflowButtons;
}

D2D1_RECT_F TabControl::GetHeaderDividerRect() const noexcept
{
    const D2D1_RECT_F contentRect = GetContentRect();
    if (GetVisibleTabCount() == 0u || contentRect.right <= contentRect.left)
    {
        return D2D1::RectF();
    }

    return D2D1::RectF(contentRect.left, contentRect.top, contentRect.right, contentRect.top + 1.0f);
}

bool TabControl::HasHeaderDividerPaintSegment() const noexcept
{
    const D2D1_RECT_F dividerRect = GetHeaderDividerRect();
    if (dividerRect.right <= dividerRect.left || dividerRect.bottom <= dividerRect.top)
    {
        return false;
    }

    const auto hasVisibleSegment = [&](const float fromX, const float toX) noexcept
    {
        const float left  = std::clamp(fromX, dividerRect.left, dividerRect.right);
        const float right = std::clamp(toX, dividerRect.left, dividerRect.right);
        return right - left > 0.5f;
    };

    if (_selectedIndex.has_value() && _selectedIndex.value() < _tabs.size())
    {
        const D2D1_RECT_F selectedTabRect = GetTabRect(_selectedIndex.value());
        return hasVisibleSegment(dividerRect.left, selectedTabRect.left) || hasVisibleSegment(selectedTabRect.right, dividerRect.right);
    }

    return hasVisibleSegment(dividerRect.left, dividerRect.right);
}

float TabControl::GetHeaderViewportLeft() const noexcept
{
    return EnsureTabHeaderLayoutCache().viewportLeftDip;
}

float TabControl::GetHeaderViewportRight() const noexcept
{
    return EnsureTabHeaderLayoutCache().viewportRightDip;
}

float TabControl::MeasureTabTitleWidthDip(size_t index, const ControlHost& host) const noexcept
{
    if (index >= _tabs.size())
    {
        return 0.0f;
    }

    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    auto* format       = host.GetTextFormat(FontRole::Body, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, readingDirection);
    const TabItem& tab = _tabs[index];
    if (tab.measuredTitleWidthDip.has_value() && tab.measuredTitleTextFormat.get() == format && tab.measuredTitleReadingDirection == readingDirection)
    {
        return tab.measuredTitleWidthDip.value();
    }

    const bool perfEnabled            = Debug::Perf::IsCaptureEnabled();
    const auto startedAt              = perfEnabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const float widthDip              = MeasureSingleLineTextWidthDip(&host, tab.title, FontRole::Body, kTabStripHeightDip, readingDirection);
    tab.measuredTitleWidthDip         = widthDip;
    tab.measuredTitleTextFormat       = format;
    tab.measuredTitleReadingDirection = readingDirection;

    if (perfEnabled)
    {
        const std::wstring_view detail = readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT ? L"rtl" : L"ltr";
        Debug::Perf::Emit(L"dxui.tabcontrol.title_measure_count", detail, Debug::Perf::ElapsedUs(startedAt), 1u, tab.title.size(), S_OK);
    }

    return widthDip;
}

const TabControl::TabHeaderLayoutCache& TabControl::EnsureTabHeaderLayoutCache() const noexcept
{
    // Layout-cache allocation failure remains fatal by repository policy; noexcept is intentional at this UI boundary.
    if (_tabHeaderLayoutCache.valid)
    {
        return _tabHeaderLayoutCache;
    }

#if DXUI_ENABLE_DIAGNOSTICS
    ++_debugHeaderLayoutBuildCount;
#endif
    TabHeaderLayoutCache& layout = _tabHeaderLayoutCache;
    layout.valid                 = true;
    layout.needsOverflowButtons  = false;
    layout.viewportLeftDip       = 0.0f;
    layout.viewportRightDip      = 0.0f;
    layout.totalTabWidthDip      = 0.0f;
    layout.backButtonRect        = D2D1::RectF();
    layout.forwardButtonRect     = D2D1::RectF();
    layout.tabWidthsDip.clear();
    layout.tabRects.clear();
    layout.tabWidthsDip.reserve(_tabs.size());
    layout.tabRects.reserve(_tabs.size());

    size_t visibleTabCount = 0u;
    for (size_t index = 0u; index < _tabs.size(); ++index)
    {
        const float widthDip = _tabs[index].visible ? MeasureTabWidthDip(index) : 0.0f;
        layout.tabWidthsDip.push_back(widthDip);
        if (widthDip > 0.0f)
        {
            if (visibleTabCount != 0u)
            {
                layout.totalTabWidthDip += kTabHeaderGapDip;
            }
            layout.totalTabWidthDip += widthDip;
            ++visibleTabCount;
        }
    }

    const D2D1_RECT_F header        = GetHeaderRect();
    const float reserved            = kTabHeaderGapDip * 2.0f;
    layout.needsOverflowButtons     = layout.totalTabWidthDip > ((header.right - header.left) - reserved);
    const float overflowButtonWidth = layout.needsOverflowButtons ? kTabHeaderOverflowButtonWidthDip : 0.0f;
    layout.viewportLeftDip          = header.left + kTabHeaderGapDip + overflowButtonWidth;
    layout.viewportRightDip         = header.right - kTabHeaderGapDip - overflowButtonWidth;

    if (layout.needsOverflowButtons)
    {
        layout.backButtonRect    = IsRightToLeft()
                                       ? D2D1::RectF(header.right - kTabHeaderOverflowButtonWidthDip, header.top + 4.0f, header.right, header.bottom - 4.0f)
                                       : D2D1::RectF(header.left, header.top + 4.0f, header.left + kTabHeaderOverflowButtonWidthDip, header.bottom - 4.0f);
        layout.forwardButtonRect = IsRightToLeft()
                                       ? D2D1::RectF(header.left, header.top + 4.0f, header.left + kTabHeaderOverflowButtonWidthDip, header.bottom - 4.0f)
                                       : D2D1::RectF(header.right - kTabHeaderOverflowButtonWidthDip, header.top + 4.0f, header.right, header.bottom - 4.0f);
    }

    if (header.bottom > header.top)
    {
        const float top    = header.top + 4.0f;
        const float bottom = header.bottom;
        if (IsRightToLeft())
        {
            float cursor = layout.viewportRightDip + _headerScrollOffsetDip;
            for (float widthDip : layout.tabWidthsDip)
            {
                if (widthDip <= 0.0f)
                {
                    layout.tabRects.push_back(D2D1::RectF());
                    continue;
                }
                const D2D1_RECT_F rect = D2D1::RectF(cursor - widthDip, top, cursor, bottom);
                layout.tabRects.push_back(rect);
                cursor = rect.left - kTabHeaderGapDip;
            }
        }
        else
        {
            float cursor = layout.viewportLeftDip - _headerScrollOffsetDip;
            for (float widthDip : layout.tabWidthsDip)
            {
                if (widthDip <= 0.0f)
                {
                    layout.tabRects.push_back(D2D1::RectF());
                    continue;
                }
                const D2D1_RECT_F rect = D2D1::RectF(cursor, top, cursor + widthDip, bottom);
                layout.tabRects.push_back(rect);
                cursor = rect.right + kTabHeaderGapDip;
            }
        }
    }

    if (Debug::Perf::IsCaptureEnabled())
    {
        Debug::Perf::Emit(
            L"dxui.tabcontrol.header_layout_rebuild_count", L"", 0u, static_cast<uint64_t>(layout.tabRects.size()), static_cast<uint64_t>(_tabs.size()), S_OK);
    }

    return layout;
}

float TabControl::MeasureTabWidthDip(size_t index) const noexcept
{
    if (index >= _tabs.size() || ! _tabs[index].visible)
    {
        return 0.0f;
    }

    const ControlHost* host  = GetHost();
    const float textWidthDip = host ? MeasureTabTitleWidthDip(index, *host) : static_cast<float>(_tabs[index].title.size()) * 7.5f;
    return (std::max)(kTabHeaderMinWidthDip,
                      textWidthDip + (kTabHeaderPaddingXDip * 2.0f) + (_tabs[index].closable ? (kTabHeaderCloseButtonSizeDip + 6.0f) : 0.0f));
}

float TabControl::GetTotalTabWidthDip() const noexcept
{
    return EnsureTabHeaderLayoutCache().totalTabWidthDip;
}

D2D1_RECT_F TabControl::GetBackButtonRect() const noexcept
{
    return EnsureTabHeaderLayoutCache().backButtonRect;
}

D2D1_RECT_F TabControl::GetForwardButtonRect() const noexcept
{
    return EnsureTabHeaderLayoutCache().forwardButtonRect;
}

D2D1_RECT_F TabControl::GetTabRect(size_t index) const noexcept
{
    return IsTabReorderPreviewShown() ? GetTabRectForSlot(index, _headerGesture.index, _headerGesture.targetIndex) : GetTabRectForSlot(index, std::nullopt, 0u);
}

D2D1_RECT_F TabControl::GetTabRectForSlot(size_t index, std::optional<size_t> dragged, size_t target) const noexcept
{
    const TabHeaderLayoutCache& layout = EnsureTabHeaderLayoutCache();
    if (index >= layout.tabRects.size())
    {
        return D2D1::RectF();
    }

    D2D1_RECT_F rect = layout.tabRects[index];
    // W5.9: during a reorder drag the strip shows the tabs as they will be after the drop, from the cached rectangles (the
    // layout is not rebuilt): the dragged tab in its target slot, and the tabs it passed shifted by its width and one gap
    // toward its old place. The model keeps its order until the drop.
    if (! dragged || rect.right <= rect.left)
        return rect;
    const size_t from = dragged.value();
    const size_t to   = target;
    if (from >= layout.tabRects.size() || to >= layout.tabRects.size())
        return rect;
    const D2D1_RECT_F& draggedRect = layout.tabRects[from];
    const float width              = draggedRect.right - draggedRect.left;
    const bool later               = to > from;
    // Toward the strip's end on screen: rightward in left-to-right, leftward in right-to-left.
    const bool rightward = later != IsRightToLeft();
    if (index == from)
    {
        const D2D1_RECT_F& slot = layout.tabRects[to];
        return rightward ? D2D1::RectF(slot.right - width, rect.top, slot.right, rect.bottom)
                         : D2D1::RectF(slot.left, rect.top, slot.left + width, rect.bottom);
    }
    if (later ? (index > from && index <= to) : (index >= to && index < from))
    {
        const float shift = (rightward ? -1.0f : 1.0f) * (width + kTabHeaderGapDip);
        rect.left += shift;
        rect.right += shift;
    }
    return rect;
}

D2D1_RECT_F TabControl::GetCloseButtonRect(size_t index) const noexcept
{
    if (index >= _tabs.size() || ! _tabs[index].visible || ! _tabs[index].closable)
    {
        return D2D1::RectF();
    }

    const D2D1_RECT_F tabRect = GetTabRect(index);
    const float top           = tabRect.top + ((tabRect.bottom - tabRect.top - kTabHeaderCloseButtonSizeDip) * 0.5f);
    return IsRightToLeft() ? D2D1::RectF(tabRect.left + 6.0f, top, tabRect.left + 6.0f + kTabHeaderCloseButtonSizeDip, top + kTabHeaderCloseButtonSizeDip)
                           : D2D1::RectF(tabRect.right - 6.0f - kTabHeaderCloseButtonSizeDip, top, tabRect.right - 6.0f, top + kTabHeaderCloseButtonSizeDip);
}

bool TabControl::IsCloseButtonVisible(size_t index) const noexcept
{
    if (index >= _tabs.size() || ! _tabs[index].visible || ! _tabs[index].closable)
    {
        return false;
    }

    const bool selected = _selectedIndex.has_value() && _selectedIndex.value() == index;
    const bool hovered  = _hoveredTabIndex.has_value() && _hoveredTabIndex.value() == index;
    return selected || hovered;
}

TabControl::HeaderHitInfo TabControl::HitTestHeader(D2D1_POINT_2F point) const noexcept
{
    if (! PointInRect(GetHeaderRect(), point))
    {
        return {};
    }

    if (NeedsOverflowButtons())
    {
        if (PointInRect(GetBackButtonRect(), point))
        {
            return HeaderHitInfo{.part = HeaderPart::BackButton};
        }
        if (PointInRect(GetForwardButtonRect(), point))
        {
            return HeaderHitInfo{.part = HeaderPart::ForwardButton};
        }
    }

    for (size_t index = 0u; index < _tabs.size(); ++index)
    {
        const D2D1_RECT_F tabRect = GetTabRect(index);
        if (! PointInRect(tabRect, point))
        {
            continue;
        }

        if (IsCloseButtonVisible(index) && PointInRect(GetCloseButtonRect(index), point))
        {
            return HeaderHitInfo{.part = HeaderPart::CloseButton, .index = index};
        }

        return HeaderHitInfo{.part = HeaderPart::Tab, .index = index};
    }

    return {};
}

void TabControl::ScrollHeaderBy(float deltaDip) noexcept
{
    const float viewportWidth = (std::max)(0.0f, GetHeaderViewportRight() - GetHeaderViewportLeft());
    const float maxOffset     = (std::max)(0.0f, GetTotalTabWidthDip() - viewportWidth);
    const float oldOffset     = _headerScrollOffsetDip;
    _headerScrollOffsetDip    = (std::clamp)(_headerScrollOffsetDip + deltaDip, 0.0f, maxOffset);
    if (_headerScrollOffsetDip != oldOffset)
    {
        InvalidateTabHeaderLayoutCache();
        // The headers' rectangles moved: a geometry change of this tab control's record, marked for UI Automation (W8.2).
        NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Geometry);
    }
    const AttestedInvalidation header(GetHost());
    RequestInvalidate();
}

void TabControl::EnsureSelectedTabVisible() noexcept
{
    if (! _selectedIndex.has_value())
    {
        return;
    }

    const D2D1_RECT_F viewport = D2D1::RectF(GetHeaderViewportLeft(), GetHeaderRect().top, GetHeaderViewportRight(), GetHeaderRect().bottom);
    const D2D1_RECT_F tabRect  = GetTabRect(_selectedIndex.value());
    if (tabRect.right <= tabRect.left || viewport.right <= viewport.left)
    {
        return;
    }

    if (tabRect.left < viewport.left)
    {
        ScrollHeaderBy(IsRightToLeft() ? (viewport.left - tabRect.left) : (tabRect.left - viewport.left));
    }
    else if (tabRect.right > viewport.right)
    {
        ScrollHeaderBy(IsRightToLeft() ? (viewport.right - tabRect.right) : (tabRect.right - viewport.right));
    }
}

bool TabControl::UpdateVisiblePageBounds() noexcept
{
    Debug::Perf::Scope updatePerf(L"dxui.tabcontrol.update_visible_pages_us");
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const size_t visitBudget               = (std::min)(AccessChildren().size(), _tabs.size());
    updatePerf.SetValue0(_selectedIndex.has_value() ? static_cast<uint64_t>(_selectedIndex.value()) : 0u);
    updatePerf.SetValue1(static_cast<uint64_t>(visitBudget));

    // Page callbacks may synchronously remove or reorder siblings, or destroy this TabControl. Re-fetch the
    // owning vector after each callback, resolve the page by identity, and cap visits to the initial page count;
    // a nested SyncLayout handles pages inserted by a callback.
    size_t index  = 0u;
    size_t visits = 0u;
    while (visits < visitBudget)
    {
        if (ownerLifetime.expired())
        {
            return false;
        }

        auto& children = AccessChildren();
        if (index >= children.size() || index >= _tabs.size())
        {
            break;
        }

        Control* const page = children[index].get();
        if (! page)
        {
            ++index;
            ++visits;
            continue;
        }
        const std::weak_ptr<int> pageLifetime = GetControlLifetimeToken(*page);
        bool visible                          = _tabs[index].visible && _selectedIndex.has_value() && _selectedIndex.value() == index;
        if (visible)
        {
            page->SetBounds(GetContentRect());
            if (ownerLifetime.expired())
            {
                return false;
            }

            const std::optional<size_t> currentIndex = FindTabIndex(page, pageLifetime);
            if (! currentIndex)
            {
                ++visits;
                continue;
            }
            index = currentIndex.value();
        }

        std::optional<size_t> currentIndex = FindTabIndex(page, pageLifetime);
        if (! currentIndex)
        {
            ++visits;
            continue;
        }
        index   = currentIndex.value();
        visible = _tabs[index].visible && _selectedIndex.has_value() && _selectedIndex.value() == index;
        page->SetVisible(visible);
        if (ownerLifetime.expired())
        {
            return false;
        }

        currentIndex = FindTabIndex(page, pageLifetime);
        ++visits;
        index = currentIndex ? currentIndex.value() + 1u : index;
    }
    return ! ownerLifetime.expired();
}

bool TabControl::SyncLayout(bool route) noexcept
{
    RequestVisualContentPreparation(false);
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Debug::Perf::Scope syncPerf(L"dxui.tabcontrol.sync_layout_us");
    const float viewportWidth = (std::max)(0.0f, GetHeaderViewportRight() - GetHeaderViewportLeft());
    const float maxOffset     = (std::max)(0.0f, GetTotalTabWidthDip() - viewportWidth);
    const float oldOffset     = _headerScrollOffsetDip;
    _headerScrollOffsetDip    = (std::clamp)(_headerScrollOffsetDip, 0.0f, maxOffset);
    if (_headerScrollOffsetDip != oldOffset)
    {
        InvalidateTabHeaderLayoutCache();
    }
    syncPerf.SetValue0(_selectedIndex.has_value() ? static_cast<uint64_t>(_selectedIndex.value()) : 0u);
    syncPerf.SetValue1(static_cast<uint64_t>(_tabs.size()));
    if (! UpdateVisiblePageBounds() || ownerLifetime.expired())
    {
        return false;
    }
    EnsureSelectedTabVisible();
    if (ownerLifetime.expired())
    {
        return false;
    }
    // A setter that assigns through Control::Assign routes the repaint and the publication itself.
    if (! route)
        return true;
    RequestInvalidate();
    if (ownerLifetime.expired())
        return false;
    // Its tabs, their titles and the selected one are what UI Automation reads of a tab control, and every change of them
    // comes through here. Publishing marks the view and runs no application code unless the focus moved unpublished.
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
    return ! ownerLifetime.expired();
}

bool TabControl::SelectTab(ControlHost& host, size_t index, bool focusSelf) noexcept
{
    if (index >= _tabs.size() || ! _tabs[index].visible)
    {
        return true;
    }

    const bool changed = _selectedIndex != index;
    Debug::Perf::Scope selectPerf(L"dxui.tabcontrol.select_tab_us");
    selectPerf.SetValue0(static_cast<uint64_t>(index));
    selectPerf.SetValue1(changed ? 1u : 0u);
    if (! changed)
    {
        return ! focusSelf || FocusControlAndSurvive(host, *this);
    }

    const auto& initialChildren = AccessChildren();
    if (index >= initialChildren.size() || ! initialChildren[index])
    {
        return true;
    }
    Control* const requestedPage             = initialChildren[index].get();
    const std::weak_ptr<int> pageLifetime    = GetControlLifetimeToken(*requestedPage);
    const std::weak_ptr<int> controlLifetime = GetLifetimeToken();
    // The tab, its page and the focus change at once; the selected tab chrome moves there from where it shows (W5.4). The move
    // is asked for before the focus changes (review B, M-1): the focus change of an unfocused control makes the motion block,
    // which must then hold the motion from the tab the chrome showed on, not a block at rest on the new tab.
    const std::optional<float> from = GetShownSelectionPosition();
    // W5.4: the picture of the page that leaves, before it is hidden; the fade starts after the chrome's motion.
    const PageChange change = PreparePageChange(index);
    if (controlLifetime.expired())
        return false;
    _selectedIndex = index;
    MoveSelectionPosition(from);
    if (! controlLifetime.expired())
        FinishPageChange(change);
    // A control the application moved to another host in one of these requests asks this one for no focus.
    if (controlLifetime.expired() || (focusSelf && GetHost() == &host && (! FocusControlAndSurvive(host, *this) || controlLifetime.expired())))
    {
        return false;
    }
    std::optional<size_t> currentIndex = FindTabIndex(requestedPage, pageLifetime);
    if (! currentIndex)
    {
        return true;
    }
    if (_selectedIndex != currentIndex)
    {
        // The focus callbacks moved the tabs: the chrome moves on to where the page is now, from where it shows.
        const std::optional<float> shown = GetShownSelectionPosition();
        _selectedIndex                   = currentIndex;
        MoveSelectionPosition(shown);
    }
    if (controlLifetime.expired() || ! SyncLayout() || controlLifetime.expired())
    {
        return false;
    }
    if (controlLifetime.expired())
    {
        return false;
    }
    currentIndex = FindTabIndex(requestedPage, pageLifetime);
    if (! currentIndex || _selectedIndex != currentIndex)
    {
        return true;
    }
    if (const auto onSelectionChanged = _onSelectionChanged; onSelectionChanged)
    {
        // Contained: this path is noexcept, and the selection has already changed.
        static_cast<void>(TryControlCallback([&] { (*onSelectionChanged)(currentIndex.value()); }));
    }
    return ! controlLifetime.expired();
}

void TabControl::CloseTab(ControlHost& host, size_t index) noexcept
{
    const auto& initialChildren = AccessChildren();
    if (index >= _tabs.size() || index >= initialChildren.size() || ! initialChildren[index])
    {
        return;
    }

    Control* const requestedPage           = initialChildren[index].get();
    const std::weak_ptr<int> pageLifetime  = GetControlLifetimeToken(*requestedPage);
    const std::weak_ptr<int> closeLifetime = GetLifetimeToken();
    const auto onTabCloseRequested         = _onTabCloseRequested;
    if (onTabCloseRequested)
    {
        // A handler that fails has not agreed to the close: the tab stays.
        bool closeCanceled = true;
        static_cast<void>(TryControlCallback([&] { closeCanceled = (*onTabCloseRequested)(index); }));
        if (closeLifetime.expired())
        {
            return;
        }
        if (closeCanceled)
        {
            // A control the application moved to another host asks this one nothing more: it may be gone.
            if (GetHost() == &host)
                Invalidate(host);
            return;
        }
    }

    if (closeLifetime.expired())
    {
        return;
    }

    size_t closedIndex = 0u;
    if (! RemoveTabByIdentity(requestedPage, pageLifetime, closedIndex) || closeLifetime.expired())
    {
        return;
    }
    const auto onTabClosed = _onTabClosed;
    if (onTabClosed)
    {
        static_cast<void>(TryControlCallback([&] { (*onTabClosed)(closedIndex); }));
        if (closeLifetime.expired())
        {
            return;
        }
    }
    if (GetHost() == &host)
        Invalidate(host);
}

void TabControl::ReorderTab(size_t fromIndex, size_t toIndex) noexcept
{
    auto& children = AccessChildren();
    if (fromIndex >= _tabs.size() || toIndex >= _tabs.size() || fromIndex == toIndex || fromIndex >= children.size() || toIndex >= children.size())
    {
        return;
    }

    auto movedTab   = std::move(_tabs[fromIndex]);
    auto movedChild = std::move(children[fromIndex]);
    _tabs.erase(_tabs.begin() + static_cast<ptrdiff_t>(fromIndex));
    children.erase(children.begin() + static_cast<ptrdiff_t>(fromIndex));
    _tabs.insert(_tabs.begin() + static_cast<ptrdiff_t>(toIndex), std::move(movedTab));
    children.insert(children.begin() + static_cast<ptrdiff_t>(toIndex), std::move(movedChild));
    // W5.5: each tab keeps its reorder glide (the fields are in the model's order). A drop moves no other tab: the strip already
    // showed them at these places, so a tab still gliding there goes on from where it is drawn.
    if (_motion && _motion->glide.size() == _tabs.size())
    {
        const auto glide = _motion->glide.begin();
        if (fromIndex < toIndex)
            std::rotate(glide + static_cast<ptrdiff_t>(fromIndex), glide + static_cast<ptrdiff_t>(fromIndex) + 1, glide + static_cast<ptrdiff_t>(toIndex) + 1);
        else
            std::rotate(glide + static_cast<ptrdiff_t>(toIndex), glide + static_cast<ptrdiff_t>(fromIndex), glide + static_cast<ptrdiff_t>(fromIndex) + 1);
    }
    NotifyChildTreeChanged();

    if (_selectedIndex.has_value())
    {
        if (_selectedIndex.value() == fromIndex)
        {
            _selectedIndex = toIndex;
        }
        else if (fromIndex < _selectedIndex.value() && toIndex >= _selectedIndex.value())
        {
            _selectedIndex = _selectedIndex.value() - 1u;
        }
        else if (fromIndex > _selectedIndex.value() && toIndex <= _selectedIndex.value())
        {
            _selectedIndex = _selectedIndex.value() + 1u;
        }
    }
    InvalidateTabHeaderLayoutCache();
    LandSelectionPosition();
}

void TabControl::CancelPointerGesture(ControlHost* host) noexcept
{
    const bool hadActive = _headerGesture.IsActive();
    _headerGesture.Reset();
    // From a public setter too (no pointer event): whichever capture holds the gesture, a contact's slot or the host's (W5.8).
    if (hadActive && host)
    {
        ControlCaptureAccess::ReleaseCaptureOf(*host, *this);
    }
}

bool TabControl::CancelTabReorderDrag(ControlHost* host, bool glideBack) noexcept
{
    // W5.5: a change of the tabs, of the control or of its host leaves no valid place to glide from: every tab lands at once,
    // a glide back after a drag that ended included.
    // That path asks no repaint and no tick: each caller's cause repaints the whole control after it (a hidden one needs none),
    // and asks the tick that releases the motion block. Its capture's release alone can run the application's code.
    if (! glideBack)
    {
        LandReorderGlide();
        ReleaseLiftedTab();
    }
    if (_headerGesture.kind != HeaderGesture::Kind::TabReorderDrag)
        return true;
    const bool previewed              = IsTabReorderPreviewShown() && _headerGesture.targetIndex != _headerGesture.index;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! glideBack)
    {
        // Releasing the capture tells a window so (WM_CAPTURECHANGED), where the application may destroy the control.
        CancelPointerGesture(host);
        if (lifetime.expired())
            return false;
        // The strip shows the model's order again: its selected chrome is prepared there.
        if (previewed)
            RequestVisualContentPreparation(false);
        return true;
    }
    // W5.5: Escape and reordering turned off put the passed tabs back by a glide, from where the strip draws them. Asking the
    // glide's frames, or the tick that releases the block, can run the application's code.
    const bool wasGliding = IsReorderGlideInFlight();
    if (IsTabReorderPreviewShown())
        GlideReorderedTabs(_headerGesture.index, _headerGesture.targetIndex, std::nullopt, 0u);
    if (lifetime.expired())
        return false;
    const bool landed = wasGliding && (! _motion || _motion->glide.empty());
    // The window is told here too.
    CancelPointerGesture(host);
    if (lifetime.expired())
        return false;
    EndReorderGlideDrag();
    if (lifetime.expired())
        return false;
    // The dragged tab's picture goes back too, to the slot the tab came from.
    const bool lifted = TravelLiftedTab();
    if (lifetime.expired())
        return false;
    // The strip shows the model's order again: its selected chrome is prepared there, and the strip repaints, last. Tabs that
    // landed instead of gliding back (reduced motion) moved too, with the slot back at the dragged tab's own place as well.
    if (! previewed && ! landed && ! lifted)
        return true;
    RequestVisualContentPreparation(false);
    RequestInvalidate();
    return ! lifetime.expired();
}

void TabControl::UpdateDragReorder(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    if (! _tabReorderingEnabled || ! IsTabReorderPreviewShown())
    {
        return;
    }

    const size_t dragIndex = _headerGesture.index;
    if (dragIndex >= _tabs.size() || _headerGesture.targetIndex >= _tabs.size())
    {
        return;
    }
    // The dragged tab's picture follows the pointer inside the slot too, which then repaints the header band.
    const bool lifted = MoveLiftedTab(host);
    // W5.9: a drag moves the target slot only; the model changes once, at the drop. The dragged tab passes a visible neighbor
    // once the pointer crosses that neighbor's midpoint as the strip shows it (the slots as they will be after the move),
    // toward the neighbor; a fast drag passes several. A passed neighbor shifts by the dragged tab's width toward its old
    // place, so a pointer resting near the midpoint it just crossed never flips the slot back, and passing the last tab's
    // midpoint reaches the last slot.
    const bool rtl    = IsRightToLeft();
    const auto passed = [&](size_t neighbor, bool later) noexcept
    {
        const D2D1_RECT_F tabRect = GetTabRect(neighbor);
        const float midpoint      = (tabRect.left + tabRect.right) * 0.5f;
        return (later != rtl) ? point.x > midpoint : point.x < midpoint;
    };
    // The nearest visible tab after (or before) the dragged one, in the order the strip shows.
    const auto shownNeighbor = [&](bool later) noexcept -> std::optional<size_t>
    {
        const size_t target = _headerGesture.targetIndex;
        if (later)
        {
            for (size_t index = target < dragIndex ? target : target + 1u; index < _tabs.size(); ++index)
                if (index != dragIndex && _tabs[index].visible)
                    return index;
        }
        else
        {
            for (size_t index = target > dragIndex ? target + 1u : target; index-- > 0u;)
                if (index != dragIndex && _tabs[index].visible)
                    return index;
        }
        return std::nullopt;
    };
    const size_t before = _headerGesture.targetIndex;
    for (std::optional<size_t> next = shownNeighbor(true); next && passed(next.value(), true); next = shownNeighbor(true))
        _headerGesture.targetIndex = static_cast<uint32_t>(next.value() < dragIndex ? next.value() + 1u : next.value());
    if (_headerGesture.targetIndex == before)
        for (std::optional<size_t> next = shownNeighbor(false); next && passed(next.value(), false); next = shownNeighbor(false))
            _headerGesture.targetIndex = static_cast<uint32_t>(next.value() > dragIndex ? next.value() - 1u : next.value());
    if (_headerGesture.targetIndex == before)
    {
        if (lifted)
            InvalidateHeaderBand(host);
        return;
    }
    // W5.5: the tabs the slot passed glide to their new places; the dragged tab is in its slot at once. Asking the host for
    // the glide's frames can run the application's code (an embedded host's wake callback).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    GlideReorderedTabs(dragIndex, before, dragIndex, _headerGesture.targetIndex);
    if (lifetime.expired())
        return;
    // The strip repaints the tabs in their new places (the selected chrome is drawn there unprepared during the drag).
    InvalidateHeaderBand(host);
}

void TabControl::InvalidateHeaderBand(ControlHost& host) const noexcept
{
    // W5.9: a drag's slot change moves tabs within the header strip only: the strip, with the selected tab's attach fill below
    // it and the focus ring's reach around it, is repainted, never the page under it. The strip clips its titles, and the
    // model and its accessibility records are unchanged until the drop, so the repaint is declared.
    const D2D1_RECT_F header = GetHeaderRect();
    constexpr float reach    = kLibraryPaintReachDip + 1.0f; // the focus ring around the chrome, and antialiasing
    const AttestedInvalidation declared(&host);
    PaintExtentAccess::InvalidateInk(
        host, *this, D2D1::RectF(header.left - reach, header.top - reach, header.right + reach, header.bottom + kTabAttachFillExtensionDip + reach));
}

// --- TabControl reorder glide (W5.5) ---
//
// One spring.spatial field per tab (Motion::glide, in the model's order), sized at a reorder drag's start or at a move by key
// that glides, which first takes each resting tab's place (HoldReorderGlidePlaces). A field's value is
// where the strip draws the tab's leading edge, its target the tab's place at rest, both along the strip's content: the
// rectangle's left edge plus the header scroll offset in left-to-right, minus it in right-to-left, so an auto-scroll, which moves
// the cached rectangles and never the content, moves neither. Paint draws a tab at its place at rest translated by the field's
// value minus its target (snapped to whole device pixels); hit testing, the slot arithmetic and UI Automation read the places at
// rest. A slot change retargets the passed tabs' fields from the value and velocity they have, so a tab passed and passed back
// turns round without a step in position or velocity.

void TabControl::ReserveReorderGlide() noexcept
{
    // A reorder drag's start or a move by key: one allocation at most for the block and one for its fields, none in any later move or frame. No
    // glide where a state change lands at once (reduced motion, no host, a hidden, disabled or not yet painted control).
    if (Detail::StateChangeLandsAtOnce(GetHost(), *this, MotionClass::Spatial))
        return;
    if (! _motion)
    {
        EnsureSelectionMotionBlock(_motion, _selectedIndex ? static_cast<float>(_selectedIndex.value()) : 0.0f, HasFocus());
        _motion->painted = _selectedIndex ? static_cast<float>(_selectedIndex.value()) : 0.0f;
    }
    // A glide still in flight from an earlier drag (a tab gliding back after Escape) keeps its fields.
    if (_motion->glide.size() != _tabs.size())
    {
        try
        {
            _motion->glide.assign(_tabs.size(), Detail::AnimatedFloat(0.0f, Detail::MotionToken::SpringSpatial));
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
}

D2D1_RECT_F TabControl::GetDrawnTabRect(size_t index, float pixelScale) const noexcept
{
    // The selected tab glides after a move by key: its chrome, the gap it opens in the separators and its ring go with it,
    // by the same whole device pixels as its title.
    D2D1_RECT_F rect = GetTabRect(index);
    float offset     = GetReorderGlideOffsetDip(index);
    if (pixelScale > 0.0f && std::isfinite(pixelScale))
        offset = std::round(offset * pixelScale) / pixelScale;
    rect.left += offset;
    rect.right += offset;
    return rect;
}

bool TabControl::IsReorderGlideInFlight() const noexcept
{
    return _motion && std::any_of(_motion->glide.begin(), _motion->glide.end(), [](const Detail::AnimatedFloat& field) noexcept { return ! field.IsAtRest(); });
}

namespace
{
// A tab's leading edge along the strip's content: where it is whatever the header scroll offset (W5.5).
[[nodiscard]] float ReorderGlideCoordinate(const D2D1_RECT_F& rect, float scrollOffsetDip, bool rightToLeft) noexcept
{
    return rect.left + (rightToLeft ? -scrollOffsetDip : scrollOffsetDip);
}
} // namespace

void TabControl::HoldReorderGlidePlaces() noexcept
{
    // Each resting field takes its tab's place along the content, which ReorderTab moves along with the tab; a field still
    // gliding keeps its value and velocity. One allocation at most, none while a glide is still in flight.
    ReserveReorderGlide();
    if (! _motion || _motion->glide.size() != _tabs.size())
        return;
    for (size_t index = 0u; index < _tabs.size(); ++index)
        if (_motion->glide[index].IsAtRest())
            _motion->glide[index].Snap(ReorderGlideCoordinate(GetTabRect(index), _headerScrollOffsetDip, IsRightToLeft()));
}

void TabControl::GlideReorderedTabs(std::optional<size_t> dragged, size_t fromTarget, std::optional<size_t> toDragged, size_t toTarget, bool held) noexcept
{
    ControlHost* const host = GetHost();
    if (! _motion || _motion->glide.size() != _tabs.size() || ! host || Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Spatial))
    {
        // Reduced motion and the other cases that land at once: every tab is at its place at rest in the next frame.
        LandReorderGlide();
        return;
    }
    const bool rtl            = IsRightToLeft();
    const uint64_t nowUs      = Detail::AnimationClockUs(host->GetAnimationTickMs());
    const MotionPolicy policy = Detail::HostMotionPolicy(*host);
    const float scale         = PaintExtentAccess::PixelScale(*host);
    bool moving               = false;
    for (size_t index = 0u; index < _tabs.size(); ++index)
    {
        Detail::AnimatedFloat& field = _motion->glide[index];
        const D2D1_RECT_F was        = GetTabRectForSlot(index, dragged, fromTarget);
        const D2D1_RECT_F is         = GetTabRectForSlot(index, toDragged, toTarget);
        // A hidden tab has no place: skipped. The dragged tab goes to its slot at once.
        if (! _tabs[index].visible || is.right <= is.left || index == dragged || index == toDragged)
        {
            field.Snap(ReorderGlideCoordinate(is, _headerScrollOffsetDip, rtl));
            continue;
        }
        const float target = ReorderGlideCoordinate(is, _headerScrollOffsetDip, rtl);
        if (field.IsAtRest())
        {
            // Held: the field already is at the place the tab had before the model changed.
            // Under half a device pixel nothing would move: the new order's sums can round a place another way.
            const float start = held ? field.Target() : ReorderGlideCoordinate(was, _headerScrollOffsetDip, rtl);
            if (std::fabs(target - start) * scale < 0.5f)
            {
                field.Snap(target);
                continue;
            }
            // From where the strip drew it, at rest at its earlier place.
            field.Snap(start);
        }
        if (field.StartsAfter(nowUs))
            field.Land(); // started on a clock ahead of this host's: it lands first
        field.Retarget(target, Detail::MotionToken::SpringSpatial, nowUs, policy);
        Detail::NoteMotion(*this, &field, &field, Detail::MotionToken::SpringSpatial, nowUs, field.IsAtRest(), Detail::MotionFieldKind::Scalar);
        moving = moving || ! field.IsAtRest();
    }
    if (! moving)
        return;
    // The glide's frames, held while the control cannot be seen and woken once at its settle instant (W3.4), as the other
    // control motions are.
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    for (const Detail::AnimatedFloat& field : _motion->glide)
        Detail::StateAnimatedMotion(loop, settleTickMs, field);
    MotionScheduleAccess::RequestMotion(*host, *this, false, (std::max)(settleTickMs, host->GetAnimationTickMs()));
}

void TabControl::LandReorderGlide() noexcept
{
    if (! _motion || _motion->glide.empty())
        return;
    // The fields go; their storage stays with the block. Neither a repaint nor the tick that releases the block is asked here:
    // an embedded host's request calls the application at once, which may destroy the control, and every caller goes on with it.
    // Each caller's cause repaints the strip after it, and asks the tick (LandSelectionPosition, EndReorderGlideDrag).
    _motion->glide.clear();
}

void TabControl::EndReorderGlideDrag() noexcept
{
    if (! _motion)
        return;
    if (std::all_of(_motion->glide.begin(), _motion->glide.end(), [](const Detail::AnimatedFloat& field) noexcept { return field.IsAtRest(); }))
        _motion->glide.clear();
    // Under reduced motion a drag's end asks no tick (nothing glides): a block held for the drag's picture alone stays, small and
    // still, until the control's next one.
    if (const ControlHost* const host = GetHost(); host && ! Detail::HostMotionPolicy(*host).Allows(MotionClass::Spatial))
        return;
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

float TabControl::GetReorderGlideOffsetDip(size_t index) const noexcept
{
    if (! _motion || index >= _motion->glide.size())
        return 0.0f;
    const Detail::AnimatedFloat& field = _motion->glide[index];
    const ControlHost* const host      = GetHost();
    if (field.IsAtRest() || ! host)
        return 0.0f;
    // Sampled for paint: a harness capture at a frozen progress holds it (Detail::MotionProbe).
    return field.Sample(Detail::AnimationClockUs(host->GetAnimationTickMs())).value - field.Target();
}

bool TabControl::TickReorderGlide(ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! _motion || _motion->glide.empty())
        return false;
    auto& glide = _motion->glide;
    if (std::all_of(glide.begin(), glide.end(), [](const Detail::AnimatedFloat& field) noexcept { return field.IsAtRest(); }))
    {
        // At rest: after the drag the state goes (and the block with it, below); during it the fields stay for its next slot.
        if (! IsTabReorderPreviewShown())
            glide.clear();
        return false;
    }
    const uint64_t nowUs          = Detail::AnimationClockUs(nowTickMs);
    const MotionPolicy policy     = Detail::HostMotionPolicy(host);
    const float scale             = PaintExtentAccess::PixelScale(host);
    constexpr float kFrameSeconds = 1.0f / 60.0f;
    bool again                    = false;
    for (Detail::AnimatedFloat& field : glide)
    {
        if (field.IsAtRest())
            continue;
        if (field.StartsAfter(nowUs))
        {
            field.Land();
            continue;
        }
        if (! field.Advance(nowUs, policy))
            continue;
        // Lands once it is drawn at its place (within half a device pixel, so the snapped paint already shows it there) and
        // moves less than half a pixel in a frame: the spring's tail below that would repaint the same pixels.
        const Detail::MotionSample sample = field.Sample(nowUs);
        if (std::fabs(sample.value - field.Target()) * scale < 0.5f && std::fabs(sample.velocity) * scale * kFrameSeconds < 0.5f)
            field.Land();
        else
            again = true;
    }
    if (! again && ! IsTabReorderPreviewShown())
        glide.clear();
    // The frame repaints the header band, never the page: from where the last frame drew the tabs to where this one does, both
    // within the strip.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    InvalidateHeaderBand(host);
    if (lifetime.expired() || ! again || ! _motion || GetHost() != &host)
        return false;
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    for (const Detail::AnimatedFloat& field : _motion->glide)
        Detail::StateAnimatedMotion(loop, settleTickMs, field);
    MotionScheduleAccess::RequestMotion(host, *this, false, (std::max)(settleTickMs, host.GetAnimationTickMs()));
    return true;
}

// --- The dragged tab's picture ---
//
// One bitmap (Motion::lifted) holds the tab as the strip draws it, opaque, over the popup shadow: the shadow's effect passes are
// drawn once into it, so a drag frame makes no effect and no brush, only draws the bitmap at its place. The place (leftDip, and
// after the drag `travel`) and the bitmap are the whole state. The model, the slots, hit testing and UI Automation never read it.

void TabControl::LiftDraggedTab(ControlHost& host) noexcept
{
    if (! IsTabReorderPreviewShown() || GetHost() != &host || ! PaintExtentAccess::HasPainted(*this))
        return;
    if (! _motion)
    {
        const float position = _selectedIndex ? static_cast<float>(_selectedIndex.value()) : 0.0f;
        EnsureSelectionMotionBlock(_motion, position, HasFocus());
        _motion->painted = position;
    }
    try
    {
        _motion->lifted = std::make_unique<LiftedTab>();
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    _motion->lifted->tabId = _headerGesture.tabId;
}

bool TabControl::CanMakeLiftedPicture(const ControlHost& host) const noexcept
{
    // Nothing is made for a strip that is not shown; its first frame once it is asks the tick that makes it. The dragged tab is
    // the selected one: the picture has its selected look.
    const LiftedTab* const lifted = _motion ? _motion->lifted.get() : nullptr;
    return lifted && lifted->wanted && ! lifted->shot.bitmap && IsTabReorderPreviewShown() && GetHost() == &host && _selectedIndex &&
           IsPressedTab(_selectedIndex.value()) && ! PageTransitionAccess::IsNotShown(host, *this) && MotionScheduleAccess::IsSeen(host, *this) &&
           std::isfinite(_paintOrigin.x) && std::isfinite(_paintOrigin.y);
}

void TabControl::CaptureLiftedTab(ControlHost& host) noexcept
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc || ! CanMakeLiftedPicture(host))
        return;
    LiftedTab* const lifted  = _motion->lifted.get();
    lifted->wanted           = false;
    const D2D1_RECT_F tab    = GetTabRect(_selectedIndex.value());
    const D2D1_RECT_F header = GetHeaderRect();
    // The shadow's reach on both sides (three standard deviations of its blur); above and below, the header band cuts it.
    const float reach = host.GetTheme().highContrast ? 1.0f : std::ceil(PopupMaterialStyle{}.shadowSpreadDip * 3.0f);
    struct Paint final
    {
        const TabControl* tabs;
        size_t index;
    };
    const Paint paint{this, _selectedIndex.value()};
    bool made = false;
    wil::com_ptr_nothrow<ID2D1DeviceContext> context;
    {
        const TextLayoutPaintScope textScope(host, true); // outside a frame, as a page change's picture
        static_cast<void>(TryControlCallback([&]
        {
            made = PageTransitionAccess::RenderSnapshot(*this,
                                                        host,
                                                        *dc,
                                                        D2D1::Matrix3x2F::Translation(_paintOrigin.x, _paintOrigin.y),
                                                        context,
                                                        D2D1::RectF(tab.left - reach, header.top, tab.right + reach, header.bottom),
                                                        _motion->pageShot.Bytes(),
                                                        Detail::PageSnapshotBudget(),
                                                        [](ControlHost& target, const void* data)
            {
                const auto& what = *static_cast<const Paint*>(data);
                what.tabs->PaintLiftedTabPicture(target, what.index);
            },
                                                        &paint,
                                                        lifted->shot,
                                                        false);
        }));
    }
    if (! made)
        return; // over the budget or not drawable: the drag shows the tab in its slot
    dc->GetDevice(lifted->device.put());
    lifted->dpi          = host.GetDpi();
    lifted->theme        = LiftedTabThemeMark(host.GetTheme());
    lifted->highContrast = host.GetTheme().highContrast;
    lifted->tabRect      = tab;
    lifted->moved        = true;
}

bool TabControl::MoveLiftedTab(ControlHost& host) noexcept
{
    CaptureLiftedTab(host);
    LiftedTab* const lifted = _motion ? _motion->lifted.get() : nullptr;
    if (! lifted || ! lifted->shot.bitmap)
        return false;
    const float scale    = PaintExtentAccess::PixelScale(host);
    const float was      = GetLiftedOffsetDip(*lifted, scale);
    const float leftmost = GetHeaderViewportLeft();
    const float width    = lifted->tabRect.right - lifted->tabRect.left;
    lifted->leftDip      = std::clamp(_headerGesture.pressX - _headerGesture.grabOffsetDip, leftmost, (std::max)(leftmost, GetHeaderViewportRight() - width));
    return std::exchange(lifted->moved, false) || GetLiftedOffsetDip(*lifted, scale) != was;
}

bool TabControl::ReleaseLiftedTab() noexcept
{
    if (! _motion || ! _motion->lifted)
        return false;
    // The picture and its state only. The block goes in the control's next Tick: a drag can end inside a request that this
    // control's own Tick makes, and that Tick reads the block afterwards.
    _motion->lifted.reset();
    return true;
}

const TabControl::LiftedTab* TabControl::GetShownLiftedTab() const noexcept
{
    const LiftedTab* const lifted = _motion ? _motion->lifted.get() : nullptr;
    if (! lifted || ! lifted->shot.bitmap || ! (lifted->travels || IsTabReorderPreviewShown()) || ! _selectedIndex || _selectedIndex.value() >= _tabs.size())
        return nullptr;
    const TabItem& tab = _tabs[_selectedIndex.value()];
    return tab.visible && static_cast<uint32_t>(tab.id) == lifted->tabId ? lifted : nullptr;
}

const TabControl::LiftedTab* TabControl::GetDrawableLiftedTab(const ControlHost& host) const noexcept
{
    const LiftedTab* const lifted = GetShownLiftedTab();
    ID2D1DeviceContext* const dc  = host.GetDeviceContext();
    if (! lifted || ! dc)
        return nullptr;
    wil::com_ptr_nothrow<ID2D1Device> device;
    dc->GetDevice(device.put());
    const ThemePalette& theme = host.GetTheme();
    return device.get() == lifted->device.get() && lifted->dpi == host.GetDpi() && lifted->highContrast == theme.highContrast &&
                   SameTabPageThemeMark(lifted->theme, LiftedTabThemeMark(theme))
               ? lifted
               : nullptr;
}

bool TabControl::IsLiftedTabTravelling() const noexcept
{
    return _motion && _motion->lifted && _motion->lifted->travels;
}

float TabControl::GetLiftedOffsetDip(const LiftedTab& lifted, float pixelScale) const noexcept
{
    float left = lifted.leftDip;
    if (lifted.travels && _selectedIndex) // the selected tab is the picture's (GetShownLiftedTab)
        left = GetTabRect(_selectedIndex.value()).left + lifted.DrawnTravel(Detail::ShownValue(GetHost(), lifted.travel));
    const float offset = left - lifted.tabRect.left;
    return pixelScale > 0.0f && std::isfinite(pixelScale) ? std::round(offset * pixelScale) / pixelScale : offset;
}

bool TabControl::TravelLiftedTab() noexcept
{
    // The application may have started another drag, or ended this picture, in a request made since the drag's end.
    if (! _motion || ! _motion->lifted || IsTabReorderPreviewShown() || _motion->lifted->travels)
        return false;
    ControlHost* const host = GetHost();
    LiftedTab& lifted       = *_motion->lifted;
    lifted.travels          = true;
    // At once where a state change lands at once (reduced motion, a disabled or hidden control), where the strip cannot be seen,
    // and without a picture of the tab as it is: none is made for a travel.
    if (Detail::StateChangeLandsAtOnce(host, *this, MotionClass::Spatial) || ! GetShownLiftedTab() || PageTransitionAccess::IsNotShown(*host, *this) ||
        ! MotionScheduleAccess::IsSeen(*host, *this) || ! IsControlEffectivelyInteractive(host->GetRoot(), this))
        return ReleaseLiftedTab();
    // Less than half a device pixel from the slot nothing would move.
    const float from = lifted.leftDip - GetTabRect(_selectedIndex.value()).left;
    if (std::fabs(from) * PaintExtentAccess::PixelScale(*host) < 0.5f)
        return ReleaseLiftedTab();
    const uint64_t nowUs = Detail::AnimationClockUs(host->GetAnimationTickMs());
    lifted.travelSide    = from < 0.0f ? -1.0f : 1.0f;
    lifted.travel.Snap(from);
    lifted.travel.Retarget(0.0f, Detail::MotionToken::SpringSpatial, nowUs, Detail::HostMotionPolicy(*host));
    // A probe names the field while the picture is held (~LiftedTab).
    Detail::NoteMotion(
        *this, &lifted.travel, &lifted.travel, Detail::MotionToken::SpringSpatial, nowUs, lifted.travel.IsAtRest(), Detail::MotionFieldKind::Scalar);
    if (lifted.travel.IsAtRest())
        return ReleaseLiftedTab();
    // Its frames, as the reorder glide asks its own: held while the control cannot be seen, and woken once at the settle instant
    // of the last of them all.
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateMotion(*host, loop, settleTickMs);
    MotionScheduleAccess::RequestMotion(*host, *this, false, (std::max)(settleTickMs, host->GetAnimationTickMs()));
    return true;
}

bool TabControl::TickLiftedTab(ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! IsLiftedTabTravelling())
    {
        // A paint (another theme, scale, device or selected tab), a lost device or a hidden window released the picture: made
        // again here, outside the frame.
        if (CanMakeLiftedPicture(host) && MoveLiftedTab(host))
            InvalidateHeaderBand(host);
        return false;
    }
    LiftedTab& lifted            = *_motion->lifted;
    Detail::AnimatedFloat& field = lifted.travel;
    const uint64_t nowUs         = Detail::AnimationClockUs(nowTickMs);
    const float scale            = PaintExtentAccess::PixelScale(host);
    bool again                   = GetShownLiftedTab() && ! PageTransitionAccess::IsNotShown(host, *this) && ! field.StartsAfter(nowUs) &&
                                   field.Advance(nowUs, Detail::HostMotionPolicy(host));
    // It lands where it first reaches the slot: at the first tick that finds its spring less than half a device pixel short of
    // the slot, where it is drawn at the slot already, or past it. The spring's speed there is not waited out, and its pass of
    // the slot is never drawn (LiftedTab::DrawnTravel).
    if (again)
        again = std::fabs(lifted.DrawnTravel(field.Sample(nowUs).value)) * scale >= 0.5f;
    // The last frame draws the tab in its slot; this tick then releases the block.
    if (! again)
        ReleaseLiftedTab();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    InvalidateHeaderBand(host);
    if (! again || lifetime.expired() || GetHost() != &host || ! IsLiftedTabTravelling())
        return false;
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    StateMotion(host, loop, settleTickMs);
    MotionScheduleAccess::RequestMotion(host, *this, false, (std::max)(settleTickMs, host.GetAnimationTickMs()));
    return true;
}

float TabControl::GetDragAutoScrollSpeed(float x) const noexcept
{
    // W5.9: within 24 DIP of the viewport's edge the strip scrolls toward that edge, in proportion to the depth, at most
    // 600 DIP per second, reached at the edge and beyond it (over an overflow button). The scroll offset grows toward the
    // strip's end, which is the right edge in left-to-right and the left edge in right-to-left.
    constexpr float kZoneDip           = 24.0f;
    constexpr float kMaxSpeedDipPerSec = 600.0f;
    const auto& layout                 = EnsureTabHeaderLayoutCache();
    if (! layout.needsOverflowButtons || layout.viewportRightDip <= layout.viewportLeftDip)
        return 0.0f;
    const float towardEnd = IsRightToLeft() ? -1.0f : 1.0f;
    if (x > layout.viewportRightDip - kZoneDip)
        return towardEnd * kMaxSpeedDipPerSec * (std::min)(1.0f, (x - (layout.viewportRightDip - kZoneDip)) / kZoneDip);
    if (x < layout.viewportLeftDip + kZoneDip)
        return -towardEnd * kMaxSpeedDipPerSec * (std::min)(1.0f, ((layout.viewportLeftDip + kZoneDip) - x) / kZoneDip);
    return 0.0f;
}

bool TabControl::TickDragAutoScroll(ControlHost& host, uint64_t nowTickMs) noexcept
{
    const float speed = _tabReorderingEnabled && IsTabReorderPreviewShown() ? GetDragAutoScrollSpeed(_headerGesture.pressX) : 0.0f;
    // Without a drag near an edge the header layout is not asked for: a tick of a resting tab control builds nothing.
    if (speed == 0.0f)
    {
        _headerGesture.autoScrollTickMs.reset();
        return false;
    }
    const auto& layout        = EnsureTabHeaderLayoutCache();
    const float viewportWidth = (std::max)(0.0f, layout.viewportRightDip - layout.viewportLeftDip);
    const float maxOffset     = (std::max)(0.0f, layout.totalTabWidthDip - viewportWidth);
    // Nothing to do at the end the strip scrolls toward: the clock is dropped and the ticks stop.
    if (speed > 0.0f ? _headerScrollOffsetDip >= maxOffset : _headerScrollOffsetDip <= 0.0f)
    {
        _headerGesture.autoScrollTickMs.reset();
        return false;
    }
    const auto now = static_cast<uint32_t>(nowTickMs);
    if (! _headerGesture.autoScrollTickMs)
    {
        // The first tick only starts the clock: the scroll is proportional to the time spent in the zone.
        _headerGesture.autoScrollTickMs = now;
        return true;
    }
    // A long gap between ticks (a stalled frame) scrolls at most 50 ms' worth.
    const uint32_t elapsedMs        = (std::min)(now - _headerGesture.autoScrollTickMs.value(), 50u);
    _headerGesture.autoScrollTickMs = now;
    const float oldOffset           = _headerScrollOffsetDip;
    _headerScrollOffsetDip          = (std::clamp)(oldOffset + speed * static_cast<float>(elapsedMs) / 1000.0f, 0.0f, maxOffset);
    const float delta               = _headerScrollOffsetDip - oldOffset;
    if (delta == 0.0f)
        return true;
    // The tabs move by the change, in place in the cached layout (nothing is measured again): left as the offset grows in
    // left-to-right, right in right-to-left.
    const float shift = IsRightToLeft() ? delta : -delta;
    for (D2D1_RECT_F& rect : _tabHeaderLayoutCache.tabRects)
    {
        if (rect.right > rect.left)
        {
            rect.left += shift;
            rect.right += shift;
        }
    }
    // The headers' rectangles moved: a geometry change of this tab control's record, marked for UI Automation (W8.2).
    NoteAccessibilityRecordChange(*this, AccessibilityRecordAspect::Geometry);
    // The slot follows the tabs moving under the resting pointer, and the strip repaints.
    // Either request can run the application's code, which may destroy the control: the strip's is the last thing done here.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    UpdateDragReorder(host, D2D1::Point2F(_headerGesture.pressX, 0.0f));
    if (lifetime.expired())
        return false;
    InvalidateHeaderBand(host);
    return true;
}

void TabControl::MoveSelectedTabByKey(ControlHost& host, bool later) noexcept
{
    // The place the selected tab moves to: that of the nearest visible tab after (or before) it. None at the strip's end, which
    // does not wrap, and none while a pointer drag shows its preview: one reorder gesture at a time.
    const auto place = [this, later]() noexcept -> std::optional<size_t>
    {
        if (IsTabReorderPreviewShown() || ! _selectedIndex || _selectedIndex.value() >= _tabs.size())
            return std::nullopt;
        if (later)
        {
            for (size_t index = _selectedIndex.value() + 1u; index < _tabs.size(); ++index)
                if (_tabs[index].visible)
                    return index;
        }
        else
        {
            for (size_t index = _selectedIndex.value(); index-- > 0u;)
                if (_tabs[index].visible)
                    return index;
        }
        return std::nullopt;
    };
    std::optional<size_t> to = place();
    if (! to)
        return;
    if (_headerGesture.IsActive() || _hoveredTabIndex)
    {
        // A press still held would name another tab after the move: it ends, as at any other change of the tabs. A tooltip shown
        // or pending for a tab ends as a drag's start ends it. Either can run the application's code (a window is told that its
        // capture went, an embedded host asks for a frame), so the tabs are read again after them.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        if (_headerGesture.IsActive())
            CancelPointerGesture(&host);
        // A control the application moved to another host asks this one nothing more.
        if (lifetime.expired() || GetHost() != &host)
            return;
        if (_hoveredTabIndex)
            static_cast<void>(host.BeginTooltipHideDelay());
        if (lifetime.expired() || ! _tabReorderingEnabled || GetHost() != &host)
            return;
        to = place();
        if (! to)
            return;
    }
    DropDraggedTab(host, _selectedIndex.value(), to.value(), true);
}

void TabControl::ResolveHoverAfterMove(const ControlHost& host) noexcept
{
    if (! _hoveredTabIndex)
        return;
    const std::optional<size_t> before = _hoveredTabIndex;
    if (host._restingMouse != ControlHost::RestingMouse::Away)
    {
        const std::optional<D2D1_POINT_2F> point = RenderEffectsAccess::TryMapPointIn(*this, host._restingMousePointDip);
        const HeaderHitInfo hit                  = point ? HitTestHeader(point.value()) : HeaderHitInfo{};
        _hoveredTabIndex = hit.part == HeaderPart::Tab || hit.part == HeaderPart::CloseButton ? std::optional<size_t>{hit.index} : std::nullopt;
    }
    else if (before.value() >= _tabs.size() || ! _tabs[before.value()].visible)
    {
        _hoveredTabIndex.reset();
    }
    if (_hoveredTabIndex != before)
        RequestVisualContentPreparation(false);
}

void TabControl::DropDraggedTab(ControlHost& host, size_t fromIndex, size_t toIndex, bool byKey) noexcept
{
    const auto& children = AccessChildren();
    if (fromIndex >= _tabs.size() || toIndex >= _tabs.size() || fromIndex >= children.size() || ! children[fromIndex])
    {
        RequestVisualContentPreparation(false);
        Invalidate(host);
        return;
    }
    Control* const movedPage                   = children[fromIndex].get();
    const std::weak_ptr<int> movedPageLifetime = GetControlLifetimeToken(*movedPage);
    const std::weak_ptr<int> ownerLifetime     = GetLifetimeToken();
    // A move by key has no drag preview: its tabs glide from where the strip draws them now (a drop's are already in place).
    // Where the strip must scroll to show the moved tab, the whole strip moves at once: a glide from the places held along its
    // content would show the tab going back first. That move lands, with any glide in flight, and allocates and asks nothing.
    const float scale      = PaintExtentAccess::PixelScale(host);
    const float heldOffset = _headerScrollOffsetDip;
    bool glide             = false;
    if (byKey)
    {
        // A dropped tab's picture that still travels goes at once: the tab glides from its slot.
        ReleaseLiftedTab();
        const D2D1_RECT_F place = GetTabRectForSlot(fromIndex, fromIndex, toIndex);
        glide                   = (GetHeaderViewportLeft() - place.left) * scale < 0.5f && (place.right - GetHeaderViewportRight()) * scale < 0.5f;
        if (glide)
            HoldReorderGlidePlaces();
        else
            LandReorderGlide();
    }
    ReorderTab(fromIndex, toIndex);
    // Landing the selection asks a repaint, which can run the application's code.
    if (ownerLifetime.expired() || ! SyncLayout() || ownerLifetime.expired())
    {
        return;
    }
    // Asking the glide's frames can run the application's code (an embedded host's wake callback).
    if (glide && std::fabs(_headerScrollOffsetDip - heldOffset) * scale < 0.5f)
        GlideReorderedTabs(std::nullopt, 0u, std::nullopt, 0u, true);
    else if (byKey)
        LandReorderGlide();
    else
        TravelLiftedTab(); // from where the drag left the picture to the tab's new slot; the callback below runs while it travels
    if (ownerLifetime.expired())
    {
        return;
    }
    // A control the application moved to another host in one of these requests asks this one nothing more.
    if (byKey && GetHost() == &host)
        ResolveHoverAfterMove(host);
    if (GetHost() == &host)
        Invalidate(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    // Read after the last request before the callback: the application may have moved or removed the tab in any of them.
    const std::optional<size_t> currentIndex = FindTabIndex(movedPage, movedPageLifetime);
    if (! currentIndex)
    {
        return;
    }
    const auto onTabReordered = _onTabReordered;
    if (onTabReordered)
    {
        // Application code inside this noexcept drop: a throwing callback leaves the committed order as it is.
        static_cast<void>(TryControlCallback([&] { (*onTabReordered)(fromIndex, currentIndex.value()); }));
    }
}

void TabControl::PaintHeaderDivider(ControlHost& host) const noexcept
{
    const D2D1_RECT_F dividerRect = GetHeaderDividerRect();
    if (! HasHeaderDividerPaintSegment())
    {
        return;
    }

    const auto& theme          = host.GetTheme();
    const D2D1_COLOR_F divider = theme.highContrast ? theme.border : theme.borderStrong;
    const float dividerY       = HairlineEdgeCenterDip(host, dividerRect.top, 1.0f);
    const auto drawSegment     = [&](const float fromX, const float toX) noexcept
    {
        const float left  = std::clamp(fromX, dividerRect.left, dividerRect.right);
        const float right = std::clamp(toX, dividerRect.left, dividerRect.right);
        if (right - left > 0.5f)
        {
            DrawLineWithColor(host, D2D1::Point2F(left, dividerY), D2D1::Point2F(right, dividerY), divider, HairlineWidthDip(host));
        }
    };

    // Closed while the selected tab is lifted: its slot is a gap in the strip.
    if (_selectedIndex.has_value() && _selectedIndex.value() < _tabs.size() && ! GetShownLiftedTab())
    {
        // The divider opens under the chrome where it is drawn (W5.4): between two tabs while the selection position moves.
        const std::optional<float> shownPosition = GetShownSelectionPosition();
        const bool indicatorMoving               = shownPosition && _motion && ! _motion->position.IsAtRest();
        const float glideScale                   = PaintExtentAccess::PixelScale(host);
        const D2D1_RECT_F selectedTabRect =
            indicatorMoving ? GetSelectionIndicatorRect(shownPosition.value(), glideScale) : GetDrawnTabRect(_selectedIndex.value(), glideScale);
        drawSegment(dividerRect.left, selectedTabRect.left);
        drawSegment(selectedTabRect.right, dividerRect.right);
        return;
    }

    drawSegment(dividerRect.left, dividerRect.right);
}

void TabControl::PaintTabHeaderContent(ControlHost& host, size_t index) const
{
    const auto& theme           = host.GetTheme();
    const D2D1_RECT_F tabRect   = GetTabRect(index);
    const D2D1_RECT_F closeRect = GetCloseButtonRect(index);
    const float closeSide       = _tabs[index].closable ? kTabHeaderCloseButtonSizeDip + 12.0f : kTabHeaderPaddingXDip;
    const D2D1_RECT_F textRect  = IsRightToLeft() ? D2D1::RectF(tabRect.left + closeSide, tabRect.top, tabRect.right - kTabHeaderPaddingXDip, tabRect.bottom)
                                                  : D2D1::RectF(tabRect.left + kTabHeaderPaddingXDip, tabRect.top, tabRect.right - closeSide, tabRect.bottom);
    DrawCenteredText(host,
                     _tabs[index].title,
                     textRect,
                     FontRole::Body,
                     theme.text,
                     DWRITE_TEXT_ALIGNMENT_LEADING, // The format reads in the flow direction, so leading is the start side.
                     DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                     false,
                     GetFlowDirection());

    if (IsCloseButtonVisible(index))
    {
        DrawCenteredText(host,
                         L"\xE711",
                         closeRect,
                         FontRole::Icon,
                         theme.subduedText,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         FlowDirection::LeftToRight);
    }
}

void TabControl::PaintLiftedTabPicture(ControlHost& host, size_t index) const
{
    ID2D1DeviceContext* const dc = host.GetDeviceContext();
    if (! dc)
        return;
    const auto& theme      = host.GetTheme();
    const D2D1_RECT_F rect = GetTabRect(index);
    // Opaque: the card's color over the strip's background.
    const D2D1_COLOR_F card   = theme.cardBackground;
    const D2D1_COLOR_F under  = theme.windowBackground;
    const D2D1_COLOR_F opaque = D2D1::ColorF(std::lerp(under.r, card.r, card.a), std::lerp(under.g, card.g, card.a), std::lerp(under.b, card.b, card.a));
    // The strip's own tab shape: rounded above, its sides running down to the strip's edge, which cuts them. High Contrast has the
    // popups' square corners and full border there, and no shadow.
    const float radius            = theme.highContrast ? 0.0f : kTabCornerRadiusDip;
    const float below             = theme.highContrast ? 0.0f : kTabAttachFillExtensionDip + radius;
    const D2D1_RECT_F shape       = D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom + below);
    const HairlineBorder hairline = ResolveHairlineBorder(host, shape, radius);
    if (! theme.highContrast)
    {
        const PopupMaterialStyle popup{};
        DrawDropShadow(host,
                       InflateRect(rect, -popup.shadowInsetDip, -popup.shadowInsetDip),
                       (std::max)(0.0f, radius - popup.shadowInsetDip),
                       popup.shadowYOffsetDip,
                       popup.shadowSpreadDip,
                       popup.shadowOuterOpacity,
                       popup.shadowInnerOpacity);
    }
    if (auto* const brush = host.GetSolidBrush(opaque))
        dc->FillRoundedRectangle(D2D1::RoundedRect(SnapRectToPixel(host, shape), radius, radius), brush);
    if (auto* const brush = host.GetSolidBrush(theme.highContrast ? theme.border : theme.borderDefault))
        dc->DrawRoundedRectangle(hairline.stroke, brush, hairline.widthDip);
    PaintTabHeaderContent(host, index);
}

void TabControl::Paint(ControlHost& host) const
{
    Debug::Perf::Scope tabPaintPerf(L"dxui.tabcontrol.paint");

    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    const auto& theme             = host.GetTheme();
    const D2D1_RECT_F bounds      = GetBounds();
    const D2D1_RECT_F headerRect  = GetHeaderRect();
    const D2D1_RECT_F contentRect = GetContentRect();
    {
        // W5.4: where this paint draws (in DIPs, W5.13), the phase a page change's picture is made at.
        D2D1_MATRIX_3X2_F world{};
        dc->GetTransform(&world);
        world                   = PaintExtentAccess::DipWorld(host, world);
        const bool translation  = world._11 == 1.0f && world._12 == 0.0f && world._21 == 0.0f && world._22 == 1.0f;
        constexpr float unknown = std::numeric_limits<float>::quiet_NaN();
        _paintOrigin            = translation ? D2D1::Point2F(world._31, world._32) : D2D1::Point2F(unknown, unknown);
    }

    // W5.13: on whole device pixels, so that no fill spills a partial pixel outside the content's border.
    FillRectangleWithColor(host, SnapRectToPixel(host, bounds), theme.windowBackground);
    FillRectangleWithColor(host, SnapRectToPixel(host, contentRect), theme.cardBackground);
    // The selected tab chrome (its card, its border and the gap it opens in the separator) is drawn at the selection position
    // (W5.4): on the selected tab at rest, between two tabs while it moves.
    const std::optional<float> shownPosition = GetShownSelectionPosition();
    const bool indicatorMoving               = shownPosition && _motion && ! _motion->position.IsAtRest();
    const float glideScale                   = PaintExtentAccess::PixelScale(host);
    std::optional<D2D1_RECT_F> indicator;
    if (_selectedIndex.has_value() && _selectedIndex.value() < _tabs.size())
        indicator = indicatorMoving ? GetSelectionIndicatorRect(shownPosition.value(), glideScale) : GetDrawnTabRect(_selectedIndex.value(), glideScale);
    // The dragged tab's picture, made for this device, scale and theme and with the tab's selected look. One that no longer
    // matches is released, and this frame draws the tab in its slot; a travel ends with it. Only whether there is one is kept: the
    // page's controls are painted before the picture is drawn, and their Paint can end the drag or release the picture.
    const bool lifted = GetDrawableLiftedTab(host) != nullptr;
    if (! lifted && IsLiftedTabTravelling())
        _motion->lifted.reset();
    else if (! lifted && _motion && _motion->lifted && _motion->lifted->shot.bitmap)
        _motion->lifted->ReleasePicture();
    // A picture released here, by a lost device or by a hidden window comes back with a still pointer: the next tick makes it.
    if (! lifted && CanMakeLiftedPicture(host))
        host.RequestAnimation(*this);
    // The lifted tab leaves a gap: neither its chrome nor its ring is drawn at its slot, and the separators close across it.
    if (lifted)
        indicator.reset();
    // W5.9: during a reorder drag the selected chrome is drawn where the strip shows its tab, as in flight, so that a slot change
    // prepares nothing (a preparation repaints the whole control, the page under the strip included).
    Detail::NoteMotionOffsetPaint(indicatorMoving && indicator && shownPosition.value() != static_cast<float>(_selectedIndex.value()));
    const bool dragChrome = ! indicatorMoving && indicator && IsTabReorderPreviewShown();
    // While tabs glide past it, the selected tab is painted last: its card covers the titles it passes, in either direction.
    const bool selectedLast = indicator && IsReorderGlideInFlight();
    // Where this paint draws the chrome: the next motion frame repaints from there (a paint the Tick did not sample, such as a
    // capture at a frozen progress, is still covered).
    if (indicatorMoving)
        _motion->painted = shownPosition.value();
    // In flight the chrome exactly on a tab (the two ends of a motion: the tab it started on, the selected tab) is that tab's
    // chrome at rest: drawn through the geometry the preparation pass prepared for it, when that geometry is current.
    const PreparedAttachedGeometry* restChrome = nullptr;
    std::optional<size_t> restChromeIndex;
    if (indicatorMoving && indicator)
    {
        const auto current = [&](const PreparedAttachedGeometry& geometry) noexcept
        {
            const D2D1_RECT_F& at = indicator.value();
            return geometry.valid && geometry.owner == &host && geometry.resourceGeneration == host.GetResourceGeneration() && geometry.dpi == host.GetDpi() &&
                   geometry.sourceRect.left == at.left && geometry.sourceRect.top == at.top && geometry.sourceRect.right == at.right &&
                   geometry.sourceRect.bottom == at.bottom;
        };
        const float shown = shownPosition.value();
        // A tab that glides is drawn under its own translation: no prepared chrome, whose place is a place at rest, stands for it.
        if (shown == std::floor(shown) && shown >= 0.0f && static_cast<size_t>(shown) < _tabs.size() &&
            GetReorderGlideOffsetDip(static_cast<size_t>(shown)) == 0.0f)
        {
            if (current(_selectedHeaderGeometry))
                restChrome = &_selectedHeaderGeometry;
            else if (current(_motion->from))
                restChrome = &_motion->from;
            if (restChrome)
                restChromeIndex = static_cast<size_t>(shown);
        }
    }
    if (contentRect.right > contentRect.left && contentRect.bottom > contentRect.top)
    {
        // W5.13: the content's border is a hairline inside its snapped edges.
        const HairlineBorder contentBorder    = ResolveHairlineBorder(host, contentRect, 0.0f);
        const D2D1_RECT_F line                = contentBorder.stroke.rect;
        const auto drawHeaderSeparatorSegment = [&](const float fromX, const float toX) noexcept
        {
            const float left  = std::clamp(fromX, contentRect.left, contentRect.right);
            const float right = std::clamp(toX, contentRect.left, contentRect.right);
            if (right - left > 0.5f)
            {
                DrawLineWithColor(host, D2D1::Point2F(left, line.top), D2D1::Point2F(right, line.top), theme.borderDefault, contentBorder.widthDip);
            }
        };

        if (indicator)
        {
            const D2D1_RECT_F selectedTabRect = indicator.value();
            drawHeaderSeparatorSegment(contentRect.left, selectedTabRect.left);
            drawHeaderSeparatorSegment(selectedTabRect.right, contentRect.right);
        }
        else
        {
            drawHeaderSeparatorSegment(contentRect.left, contentRect.right);
        }

        const D2D1_RECT_F outer = contentBorder.outer;
        DrawLineWithColor(host, D2D1::Point2F(line.left, outer.top), D2D1::Point2F(line.left, outer.bottom), theme.borderDefault, contentBorder.widthDip);
        DrawLineWithColor(host, D2D1::Point2F(line.right, outer.top), D2D1::Point2F(line.right, outer.bottom), theme.borderDefault, contentBorder.widthDip);
        DrawLineWithColor(host, D2D1::Point2F(outer.left, line.bottom), D2D1::Point2F(outer.right, line.bottom), theme.borderDefault, contentBorder.widthDip);
    }

    if (NeedsOverflowButtons())
    {
        const D2D1_RECT_F backRect    = GetBackButtonRect();
        const D2D1_RECT_F forwardRect = GetForwardButtonRect();
        DrawRoundedRect(host, backRect, theme.headerBackground, theme.borderDefault, 4.0f);
        DrawRoundedRect(host, forwardRect, theme.headerBackground, theme.borderDefault, 4.0f);
        DrawCenteredText(host,
                         IsRightToLeft() ? L"\xE76C" : L"\xE76B",
                         backRect,
                         FontRole::Icon,
                         theme.text,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         FlowDirection::LeftToRight);
        DrawCenteredText(host,
                         IsRightToLeft() ? L"\xE76B" : L"\xE76C",
                         forwardRect,
                         FontRole::Icon,
                         theme.text,
                         DWRITE_TEXT_ALIGNMENT_CENTER,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER,
                         false,
                         FlowDirection::LeftToRight);
    }

    // W5.13: the clip's edges on whole device pixels, as the tab's snapped border: a clip between pixels would cut part of it.
    const D2D1_RECT_F clipRect = SnapRectToPixel(host, D2D1::RectF(GetHeaderViewportLeft(), headerRect.top, GetHeaderViewportRight(), headerRect.bottom));
    dc->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    const auto paintFloatingChrome = [&]() noexcept
    {
        // In flight the chrome has no prepared geometry (it is prepared for the selected tab): the same top-rounded card and
        // border, drawn as a rounded rectangle whose lower corners a clip cuts off, which creates nothing per frame.
        const D2D1_RECT_F rect       = indicator.value();
        const D2D1_RECT_F fillRect   = SnapRectToPixel(host, D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom + kTabAttachFillExtensionDip));
        const D2D1_RECT_F strokeRect = SnapRectToPixel(host, rect);
        const float radius       = std::clamp(kTabCornerRadiusDip, 0.0f, (std::min)((fillRect.right - fillRect.left) * 0.5f, fillRect.bottom - fillRect.top));
        const float strokeBottom = std::clamp(SnapDipToPixel(host, rect.bottom - kTabAttachStrokeInsetDip), strokeRect.top + radius, fillRect.bottom);
        if (fillRect.right > fillRect.left && fillRect.bottom > fillRect.top)
        {
            dc->PushAxisAlignedClip(fillRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            if (auto* brush = host.GetSolidBrush(theme.cardBackground))
                dc->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(fillRect.left, fillRect.top, fillRect.right, fillRect.bottom + radius), radius, radius),
                                         brush);
            dc->PopAxisAlignedClip();
            dc->PushAxisAlignedClip(D2D1::RectF(strokeRect.left - 1.0f, strokeRect.top - 1.0f, strokeRect.right + 1.0f, strokeBottom),
                                    D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            // W5.13: the same hairline as the prepared chrome, inside the snapped edges.
            const HairlineBorder hairline = ResolveHairlineBorder(host, rect, radius);
            const D2D1_RECT_F line        = hairline.stroke.rect;
            if (auto* brush = host.GetSolidBrush(theme.borderDefault))
                dc->DrawRoundedRectangle(
                    D2D1::RoundedRect(D2D1::RectF(line.left, line.top, line.right, strokeBottom + radius), hairline.stroke.radiusX, hairline.stroke.radiusY),
                    brush,
                    hairline.widthDip);
            dc->PopAxisAlignedClip();
        }
    };
    // A chrome between two tabs lies under every title; a dragged tab's lies over the tabs that glide past it, painted with it.
    if (indicatorMoving ? indicator && ! restChrome : dragChrome && ! selectedLast)
        paintFloatingChrome();
    // W5.5: a tab gliding after a reorder drag's slot change is drawn as at rest under a translation, snapped to whole device
    // pixels (W5.13: its edges and its text keep their pixel rows; it lands exactly on its place at rest). Nothing is laid out,
    // measured or built for it.
    const float pixelScale = _motion && ! _motion->glide.empty() ? PaintExtentAccess::PixelScale(host) : 0.0f;
    D2D1_MATRIX_3X2_F stripTransform{};
    if (pixelScale > 0.0f)
        dc->GetTransform(&stripTransform);
    for (size_t step = 0u; step < _tabs.size(); ++step)
    {
        // The model's order, the selected tab taken out of it and put last while tabs glide.
        size_t index = step;
        if (selectedLast && step >= _selectedIndex.value())
            index = step + 1u < _tabs.size() ? step + 1u : _selectedIndex.value();
        if (! _tabs[index].visible || (lifted && _selectedIndex == index))
        {
            continue;
        }
        if (dragChrome && selectedLast && _selectedIndex == index)
            paintFloatingChrome();
        const float glideOffset = pixelScale > 0.0f && std::isfinite(pixelScale) ? std::round(GetReorderGlideOffsetDip(index) * pixelScale) / pixelScale : 0.0f;
        Detail::NoteMotionOffsetPaint(glideOffset != 0.0f);
        if (glideOffset != 0.0f)
            dc->SetTransform(D2D1::Matrix3x2F::Translation(glideOffset, 0.0f) * *D2D1::Matrix3x2F::ReinterpretBaseType(&stripTransform));
        const auto restoreTransform    = wil::scope_exit([&]() noexcept
        {
            if (glideOffset != 0.0f)
                dc->SetTransform(stripTransform);
        });
        const bool selected            = _selectedIndex.has_value() && _selectedIndex.value() == index;
        const bool hovered             = _hoveredTabIndex.has_value() && _hoveredTabIndex.value() == index;
        const D2D1_COLOR_F fill        = selected ? theme.cardBackground : (hovered ? theme.headerHovered : theme.windowBackground);
        const D2D1_COLOR_F transparent = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
        if (restChrome && restChromeIndex == index)
        {
            DrawPreparedTopRoundedAttachedRect(host, *restChrome, theme.cardBackground, theme.borderDefault);
        }
        else if (selected)
        {
            if (! indicatorMoving && ! dragChrome)
                DrawPreparedTopRoundedAttachedRect(host, _selectedHeaderGeometry, fill, theme.borderDefault);
        }
        else if (hovered)
        {
            DrawPreparedTopRoundedAttachedRect(host, _hoveredHeaderGeometry, fill, transparent);
        }

        PaintTabHeaderContent(host, index);
    }
    dc->PopAxisAlignedClip();

    // The ring fades in and out with its field (W5.4: spring.micro opacity) while the keyboard cue shows.
    if (const float focus = GetShownFocusRing(host); ! lifted && (HasFocus() || focus > 0.0f) && host.IsKeyboardFocusVisible() && _selectedIndex.has_value())
    {
        // W4.10: a selected tab can lie outside the control (one long title, or more tabs than fit); its ring is clipped to the
        // control's painted extent (its bounds plus the library's 3 DIP reach, snapped outward to whole device pixels, so a ring
        // inside it keeps every pixel), instead of declaring a reach of hundreds of DIP. A pixel change, named in the changelog.
        const D2D1_RECT_F tab     = indicator ? indicator.value() : GetTabRect(_selectedIndex.value()); // W5.4: with the chrome
        const D2D1_RECT_F control = GetBounds();
        D2D1_MATRIX_3X2_F transform{};
        dc->GetTransform(&transform);
        const bool outside = tab.left < control.left || tab.top < control.top || tab.right > control.right || tab.bottom > control.bottom;
        const bool clip    = outside && transform._12 == 0.0f && transform._21 == 0.0f;
        if (clip)
            dc->PushAxisAlignedClip(PaintExtentAccess::SnapOutward(host, transform, InflateRect(control, kLibraryPaintReachDip, kLibraryPaintReachDip)),
                                    D2D1_ANTIALIAS_MODE_ALIASED);
        // A selected tab that an overflowing strip cuts, gliding in from an edge or at rest after a scroll, has its ring cut with
        // it: at the viewport and the ring's reach, which ends in the gap before each scroll button. No ring covers a button.
        const bool clipStrip = NeedsOverflowButtons() && transform._12 == 0.0f && transform._21 == 0.0f;
        if (clipStrip)
            dc->PushAxisAlignedClip(PaintExtentAccess::SnapOutward(host,
                                                                   transform,
                                                                   D2D1::RectF(GetHeaderViewportLeft() - kLibraryPaintReachDip,
                                                                               headerRect.top - kLibraryPaintReachDip,
                                                                               GetHeaderViewportRight() + kLibraryPaintReachDip,
                                                                               headerRect.bottom + kLibraryPaintReachDip)),
                                    D2D1_ANTIALIAS_MODE_ALIASED);
        const TransitionBrushScope transition(host, _motion && ! _motion->focus.IsAtRest(), TransitionBrushScope::NotedColors{});
        PaintFocusRing(host, tab, 6.0f, focus);
        if (clipStrip)
            dc->PopAxisAlignedClip();
        if (clip)
            dc->PopAxisAlignedClip();
    }

    // W5.4: during a page change's fade the page area is its picture under the page that arrives.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! PaintPageFade(host))
        Panel::Paint(host);
    PaintHeaderDivider(host);
    if (! lifted || lifetime.expired())
        return;

    // The lifted tab is above every tab, inside the strip's viewport and row: it covers no overflow button, no pixel of the page
    // and not the lines at the strip's bottom edge, where the clip ends (the ring is not drawn meanwhile).
    // The page's paint may have released the picture, or made another one: the one there now is drawn, when it matches the
    // device, the scale and the theme as they are now and this paint's context is still the host's.
    if (const LiftedTab* const shown = GetDrawableLiftedTab(host); shown && host.GetDeviceContext() == dc)
    {
        const PaintExtentAccess::HostScaleScope hostScale(host); // the picture is at the surface's DPI (W5.13)
        const float offset    = GetLiftedOffsetDip(*shown, glideScale);
        const D2D1_RECT_F& at = shown->shot.rectDip;
        // A picture under the pointer is where it belongs; one that travels is away from its slot until it is drawn there.
        Detail::NoteMotionOffsetPaint(shown->travels && shown->DrawnTravel(Detail::ShownValue(&host, shown->travel)) != 0.0f);
        PageTransitionAccess::DrawSnapshot(*dc, *shown->shot.bitmap, D2D1::RectF(at.left + offset, at.top, at.right + offset, at.bottom), 1.0f, clipRect);
    }
    else if (GetHost() == &host)
    {
        // This frame shows the gap alone: the next one paints the strip as it is then, the tab in its slot where the drag goes
        // on, and asks the tick that makes the picture again.
        InvalidateHeaderBand(host);
    }
}

bool TabControl::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton || ! IsEnabled())
    {
        return false;
    }
    // A left press, wherever it is, lands a dropped tab's picture at once, and a held drag that it ends sends none on its way.
    const bool landed = IsLiftedTabTravelling();
    ReleaseLiftedTab();
    if (landed || IsTabReorderPreviewShown())
    {
        // The left button pressed again during a drag: its release never came. The drag ends first, as a lost capture ends it,
        // where the application may destroy the control or move it to another host. The repaint after a travel can run its code too.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        if (landed)
            InvalidateHeaderBand(host);
        else
            OnCaptureLost(host);
        if (lifetime.expired() || GetHost() != &host)
            return true;
        // Disabled or hidden there, itself or with a control that contains it: the press ends with the drag.
        if (! IsControlEffectivelyInteractive(host.GetRoot(), this))
            return true;
    }

    // Where the pressed tab is now, found by its identity: nowhere once it is gone or hidden, or once the control is disabled,
    // hidden or at another host.
    const auto pressedPlace = [this, &host](uint64_t id) noexcept -> std::optional<uint32_t>
    {
        if (GetHost() != &host || ! IsControlEffectivelyInteractive(host.GetRoot(), this))
            return std::nullopt;
        const auto pressed = std::find_if(_tabs.begin(), _tabs.end(), [id](const TabItem& tab) noexcept { return tab.id == id; });
        return pressed == _tabs.end() || ! pressed->visible ? std::nullopt : std::optional<uint32_t>{static_cast<uint32_t>(pressed - _tabs.begin())};
    };
    // Takes the capture for a press on that tab, and says where the tab is then. Another window of the thread that held the
    // capture is told at once (WM_CAPTURECHANGED), where the application may do anything: without a place no gesture starts, and
    // the caller leaves the control alone, which may be gone.
    const auto capturePress = [this, &host, &pressedPlace](uint64_t id) noexcept -> std::optional<uint32_t>
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        host.CaptureMouse(this);
        if (lifetime.expired() || GetHost() != &host || host.GetCapturedControl() != this)
            return std::nullopt;
        const std::optional<uint32_t> place = pressedPlace(id);
        if (! place)
            host.ReleaseMouseCapture(); // tells this window, last
        return place;
    };

    const HeaderHitInfo hit = HitTestHeader(point);
    switch (hit.part)
    {
        case HeaderPart::None: break;
        case HeaderPart::BackButton:
            ScrollHeaderBy(IsRightToLeft() ? 96.0f : -96.0f);
            Invalidate(host);
            return true;
        case HeaderPart::ForwardButton:
            ScrollHeaderBy(IsRightToLeft() ? -96.0f : 96.0f);
            Invalidate(host);
            return true;
        case HeaderPart::CloseButton:
        {
            const uint64_t pressedId                   = _tabs[hit.index].id;
            const std::weak_ptr<int> lifetime          = GetLifetimeToken();
            const std::optional<uint32_t> pressedIndex = capturePress(pressedId);
            if (! pressedIndex)
            {
                return true;
            }
            _headerGesture.kind          = HeaderGesture::Kind::CloseButtonPress;
            _headerGesture.tabId         = static_cast<uint32_t>(pressedId);
            _headerGesture.index         = pressedIndex.value();
            _headerGesture.reorderActive = false;
            if (IsFocusable() && ! FocusControlAndSurvive(host, *this))
            {
                return true;
            }
            // The focus callbacks may have left the pressed tab without a place: the press ends there, with its capture. An embedded
            // host drops the capture of a control that is disabled or hidden without a word to it.
            if (_headerGesture.kind == HeaderGesture::Kind::CloseButtonPress && ! pressedPlace(pressedId))
            {
                _headerGesture.Reset();
                if (GetHost() == &host && host.GetCapturedControl() == this)
                    host.ReleaseMouseCapture(); // tells this window
                if (lifetime.expired())
                    return true;
            }
            // They may have moved the control to another host: this one is asked nothing more.
            if (GetHost() == &host)
                Invalidate(host);
            return true;
        }
        case HeaderPart::Tab:
        {
            const uint64_t pressedId = _tabs[hit.index].id;
            if (! SelectTab(host, hit.index, IsFocusable()))
            {
                return true;
            }
            // The selection's callbacks may have changed the tabs, the control or the host: the gesture is the pressed tab's,
            // wherever it is now, and none starts for a tab that is gone or hidden.
            if (! pressedPlace(pressedId))
            {
                return true;
            }
            const std::optional<uint32_t> pressedIndex = capturePress(pressedId);
            if (! pressedIndex)
            {
                return true;
            }
            _headerGesture.kind          = _tabReorderingEnabled ? HeaderGesture::Kind::TabReorderDrag : HeaderGesture::Kind::TabPress;
            _headerGesture.tabId         = static_cast<uint32_t>(pressedId);
            _headerGesture.index         = pressedIndex.value();
            _headerGesture.pressX        = point.x;
            _headerGesture.reorderActive = false;
            // W5.9: where the tab was grabbed (after the press's selection scrolled the strip), and its slot until it moves.
            _headerGesture.grabOffsetDip = point.x - GetTabRect(pressedIndex.value()).left;
            _headerGesture.targetIndex   = pressedIndex.value();
            return true;
        }
    }

    return false;
}

bool TabControl::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    // The application released the host's capture, which tells the control nothing, and the left release went elsewhere: the
    // gesture ends as a lost capture ends it, and this move is an ordinary one.
    if (_headerGesture.IsActive() && (modifiers & MK_LBUTTON) == 0u && ! ControlCaptureAccess::CaptureCarriesGestureOf(host, *this))
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        OnCaptureLost(host);
        if (lifetime.expired() || GetHost() != &host)
            return true;
    }
    // W5.9: an active reorder drag owns the pointer: no hover follows it, no tooltip is scheduled, and a move allocates
    // nothing; a slot change, and a move of the dragged tab's picture by a device pixel, repaint the header band alone.
    if (_tabReorderingEnabled && _headerGesture.kind == HeaderGesture::Kind::TabReorderDrag)
    {
        const std::weak_ptr<int> dragLifetime = GetLifetimeToken();
        if (! _headerGesture.reorderActive && std::fabs(point.x - _headerGesture.pressX) >= 6.0f)
        {
            _headerGesture.reorderActive = true;
            // A tooltip shown or pending starts its hide delay once, as the drag begins, and the hover highlight (a close
            // button shown on hover included) drops until the drag ends. Either can run the application's code (an embedded
            // host asks for a frame), which may destroy the control, move it to another host or end this drag.
            const uint32_t draggedId = _headerGesture.tabId;
            const auto dragEnded     = [&]() noexcept
            { return dragLifetime.expired() || GetHost() != &host || ! IsTabReorderPreviewShown() || _headerGesture.tabId != draggedId; };
            static_cast<void>(host.BeginTooltipHideDelay());
            if (dragEnded())
                return true;
            if (_hoveredTabIndex.has_value())
            {
                _hoveredTabIndex.reset();
                InvalidateHeaderBand(host);
                if (dragEnded())
                    return true;
            }
            // W5.5: the reorder glide's fields, once per drag, so that no later move or frame allocates.
            ReserveReorderGlide();
            LiftDraggedTab(host);
        }
        if (_headerGesture.reorderActive)
        {
            _headerGesture.pressX = point.x; // the pointer's last x, for the auto-scroll between moves
            // A slot change asks the host for frames, where the application may destroy the control or move it to another host.
            UpdateDragReorder(host, point);
            if (dragLifetime.expired() || GetHost() != &host)
                return true;
            // Near the strip's edge (or over an overflow button) the strip scrolls on the animation clock (also under reduced
            // motion: it follows the pointer, it is no transition).
            if (GetDragAutoScrollSpeed(point.x) != 0.0f)
                host.RequestAnimation(*this);
            return true;
        }
    }

    const HeaderHitInfo hit = HitTestHeader(point);
    const std::optional<size_t> nextHover =
        (hit.part == HeaderPart::Tab || hit.part == HeaderPart::CloseButton) ? std::optional<size_t>{hit.index} : std::nullopt;
    bool tooltipChanged = false;
    if (nextHover.has_value() && nextHover.value() < _tabs.size() && ! _tabs[nextHover.value()].tooltipText.empty())
    {
        tooltipChanged = host.SetTooltipDelayed(std::wstring(_tabs[nextHover.value()].tooltipText), RenderEffectsAccess::MapPointOut(*this, point));
    }
    else
    {
        tooltipChanged = host.BeginTooltipHideDelay();
    }
    if (_hoveredTabIndex != nextHover)
    {
        _hoveredTabIndex = nextHover;
        RequestVisualContentPreparation(false);
        Invalidate(host);
    }
    else if (tooltipChanged)
    {
        Invalidate(host);
    }

    return hit.part != HeaderPart::None;
}

bool TabControl::OnMouseLeave(ControlHost& host)
{
    const bool tooltipChanged = host.BeginTooltipHideDelay();
    if (_hoveredTabIndex.has_value())
    {
        _hoveredTabIndex.reset();
        RequestVisualContentPreparation(false);
        Invalidate(host);
    }
    else if (tooltipChanged)
    {
        Invalidate(host);
    }
    return true;
}

void TabControl::OnCaptureLost(ControlHost& host)
{
    // W5.9: a reorder drag that loses the capture ends with the order unchanged and no callback.
    const bool hadPressedState = _headerGesture.IsActive();
    const bool previewed       = IsTabReorderPreviewShown();
    // W5.5: the passed tabs glide back from where the strip draws them. Asking the glide's frames, or the tick that releases the
    // motion block, can run the application's code (a capture the application cancels outside input).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (previewed)
        GlideReorderedTabs(_headerGesture.index, _headerGesture.targetIndex, std::nullopt, 0u);
    if (lifetime.expired())
        return;
    _headerGesture.Reset();
    EndReorderGlideDrag();
    if (lifetime.expired())
        return;
    // The dragged tab's picture goes back too, to the slot the tab came from.
    if (previewed)
        TravelLiftedTab();
    if (lifetime.expired())
        return;
    if (previewed)
    {
        RequestVisualContentPreparation(false);
    }
    // A control the application moved to another host in one of these requests asks this one nothing more.
    if (hadPressedState && GetHost() == &host)
    {
        Invalidate(host);
    }
}

bool TabControl::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    // Only the left button holds a gesture: the release of a second button pressed during it leaves the gesture, the capture and
    // the strip's preview to the left button's own release, as the window host does. With the left button up that release was
    // lost: the gesture ends as a lost capture ends it, since the host now releases the capture and tells the control nothing.
    if (rightButton)
    {
        if (_headerGesture.IsActive() && (modifiers & MK_LBUTTON) == 0u)
            OnCaptureLost(host);
        return false;
    }

    // A window is told that its capture went (WM_CAPTURECHANGED), where the application may destroy the control.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    host.ReleaseMouseCapture();
    if (lifetime.expired())
        return false;
    // The application disabled or hid the control there, or a control that contains it: the gesture ends as the host ends one it
    // finds in that state (CancelStaleCapture), with nothing closed, selected or dropped.
    if (GetHost() == &host && ! IsControlEffectivelyInteractive(host.GetRoot(), this))
    {
        OnCaptureLost(host);
        return false;
    }

    if (IsTabReorderPreviewShown())
    {
        // W5.5: the drop moves no other tab (the strip shows them where the new order puts them); a tab still gliding goes on
        // (ReorderTab keeps each tab's field), and the state goes once every tab has landed. Asking that tick can run the
        // application's code (an embedded host's wake callback), so the gesture is still held: a change of the tabs or of the
        // host there, or reordering turned off, ends the drag as it does at any other time.
        EndReorderGlideDrag();
        if (lifetime.expired())
            return false;
        // Disabled or hidden there, itself or with a control that contains it: nothing is dropped, as above.
        if (GetHost() == &host && ! IsControlEffectivelyInteractive(host.GetRoot(), this))
        {
            OnCaptureLost(host);
            return false;
        }
    }
    // The application moved the control to another host, which this release is not for: the press ends there.
    if (GetHost() != &host)
    {
        _headerGesture.Reset();
        ReleaseLiftedTab();
        return false;
    }

    const HeaderHitInfo hit = HitTestHeader(point);
    // The pressed tab, by its identity: the application may have changed the tabs since the press, and another tab may be under
    // the pointer at the pressed one's index.
    const bool overPressedTab   = (hit.part == HeaderPart::Tab || hit.part == HeaderPart::CloseButton) && IsPressedTab(hit.index);
    const HeaderGesture gesture = _headerGesture;
    _headerGesture.Reset();

    if (gesture.kind == HeaderGesture::Kind::TabReorderDrag && gesture.reorderActive)
    {
        // W5.9: the drop, wherever the pointer is let go: the order changes once, to the slot the strip showed; a tab dropped
        // where it started changes nothing. The dragged tab's picture then goes to the slot.
        if (gesture.targetIndex != gesture.index)
        {
            DropDraggedTab(host, gesture.index, gesture.targetIndex, false);
            // A drop that ended before the travel leaves no picture behind. A drag the application started meanwhile keeps its own.
            if (! lifetime.expired() && ! IsLiftedTabTravelling() && ! IsTabReorderPreviewShown())
                ReleaseLiftedTab();
        }
        else
        {
            TravelLiftedTab();
            if (lifetime.expired() || GetHost() != &host)
                return false;
            RequestVisualContentPreparation(false);
            Invalidate(host);
        }
        return false;
    }

    if (gesture.kind == HeaderGesture::Kind::CloseButtonPress && hit.part == HeaderPart::CloseButton && overPressedTab)
    {
        CloseTab(host, hit.index);
        return true;
    }

    if ((gesture.kind == HeaderGesture::Kind::TabPress || (gesture.kind == HeaderGesture::Kind::TabReorderDrag && ! gesture.reorderActive)) &&
        hit.part == HeaderPart::Tab && overPressedTab)
    {
        static_cast<void>(SelectTab(host, hit.index, IsFocusable()));
        return true;
    }

    Invalidate(host);
    return false;
}

bool TabControl::OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT /*modifiers*/)
{
    if (! PointInRect(GetHeaderRect(), point) || ! NeedsOverflowButtons())
    {
        return false;
    }

    ScrollHeaderBy((wheelDelta > 0.0f ? -72.0f : 72.0f) * (IsRightToLeft() ? -1.0f : 1.0f));
    Invalidate(host);
    return true;
}

bool TabControl::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    // W5.9: Escape puts a dragged tab back and ends the drag; without an active drag it is left as before.
    if (virtualKey == VK_ESCAPE && IsTabReorderPreviewShown())
    {
        static_cast<void>(CancelTabReorderDrag(&host, true)); // W5.5: the passed tabs glide back
        return true;
    }
    if (GetVisibleTabCount() == 0u)
    {
        return false;
    }

    const bool rightToLeft = IsRightToLeft();
    // Ctrl+Shift+Left and Right move the selected tab one place as the strip shows it, while reordering is enabled. The key is
    // handled at the strip's ends and during a drag too, so it never selects a neighbour instead.
    if ((virtualKey == VK_LEFT || virtualKey == VK_RIGHT) && _tabReorderingEnabled && _selectedIndex && ModifiersContainCtrl(modifiers) &&
        ModifiersContainShift(modifiers) && ! ModifiersContainAlt(modifiers))
    {
        MoveSelectedTabByKey(host, (virtualKey == VK_RIGHT) != rightToLeft);
        return true;
    }
    const size_t current   = _selectedIndex.value_or(0u);
    const auto findVisible = [this](size_t start, int direction) noexcept -> size_t
    {
        size_t candidate = start;
        do
        {
            candidate = direction > 0 ? ((candidate + 1u) % _tabs.size()) : ((candidate + _tabs.size() - 1u) % _tabs.size());
            if (_tabs[candidate].visible)
            {
                return candidate;
            }
        } while (candidate != start);
        return start;
    };
    const auto firstVisible = [this]() noexcept -> size_t
    {
        for (size_t index = 0u; index < _tabs.size(); ++index)
        {
            if (_tabs[index].visible)
            {
                return index;
            }
        }
        return 0u;
    };
    const auto lastVisible = [this]() noexcept -> size_t
    {
        for (size_t index = _tabs.size(); index > 0u; --index)
        {
            if (_tabs[index - 1u].visible)
            {
                return index - 1u;
            }
        }
        return 0u;
    };
    switch (virtualKey)
    {
        case VK_HOME: static_cast<void>(SelectTab(host, firstVisible(), true)); return true;
        case VK_END: static_cast<void>(SelectTab(host, lastVisible(), true)); return true;
        case VK_LEFT: static_cast<void>(SelectTab(host, findVisible(current, rightToLeft ? 1 : -1), true)); return true;
        case VK_RIGHT: static_cast<void>(SelectTab(host, findVisible(current, rightToLeft ? -1 : 1), true)); return true;
        default: return false;
    }
}

Control* TabControl::HitTest(D2D1_POINT_2F point)
{
    if (! Control::HitTest(point))
    {
        return nullptr;
    }

    if (PointInRect(GetHeaderRect(), point))
    {
        return this;
    }

    return Panel::HitTest(point);
}

const Control* TabControl::HitTest(D2D1_POINT_2F point) const
{
    if (! Control::HitTest(point))
    {
        return nullptr;
    }

    if (PointInRect(GetHeaderRect(), point))
    {
        return this;
    }

    return Panel::HitTest(point);
}

void TabControl::PrepareVisualContent(ControlHost& host) noexcept
{
    if (GetHost() != &host)
        return;
    const auto& header = EnsureTabHeaderLayoutCache();
    const auto prepare = [&](std::optional<size_t> index, bool stroke, PreparedAttachedGeometry& geometry)
    {
        if (! index || index.value() >= header.tabRects.size() || ! _tabs[index.value()].visible)
        {
            geometry = {};
            return;
        }
        const auto rect = GetTabRect(index.value()); // W5.9: where the strip shows it, a reorder drag's preview included
        if (geometry.valid && geometry.owner == &host && geometry.resourceGeneration == host.GetResourceGeneration() && geometry.dpi == host.GetDpi() &&
            geometry.sourceRect.left == rect.left && geometry.sourceRect.top == rect.top && geometry.sourceRect.right == rect.right &&
            geometry.sourceRect.bottom == rect.bottom)
            return;
        uint64_t* creationCount = nullptr;
#if DXUI_ENABLE_DIAGNOSTICS
        creationCount = &_debugHeaderGeometryBuildCount;
        if (std::exchange(_debugFailNextHeaderGeometry, false))
        {
            geometry          = {};
            geometry.fillRect = SnapRectToPixel(host, D2D1::RectF(rect.left, rect.top, rect.right, rect.bottom + kTabAttachFillExtensionDip));
        }
        else
#endif
            PrepareTopRoundedAttachedRect(
                host, rect, stroke, kTabCornerRadiusDip, kTabAttachFillExtensionDip, stroke ? kTabAttachStrokeInsetDip : 0.f, geometry, creationCount);
        geometry.owner              = &host;
        geometry.sourceRect         = rect;
        geometry.resourceGeneration = host.GetResourceGeneration();
        geometry.dpi                = host.GetDpi();
        geometry.valid              = geometry.fill && (! stroke || geometry.stroke);
    };
    prepare(_selectedIndex, true, _selectedHeaderGeometry);
    prepare(_hoveredTabIndex != _selectedIndex ? _hoveredTabIndex : std::nullopt, false, _hoveredHeaderGeometry);
    // W5.4: the selected chrome on the tab its motion started on, for the frames that show it exactly there.
    if (_motion)
        prepare(! _motion->position.IsAtRest() && _motion->fromTab != _selectedIndex ? _motion->fromTab : std::nullopt, true, _motion->from);
    const auto& theme = host.GetTheme();
    for (const auto& color : {theme.windowBackground,
                              theme.cardBackground,
                              theme.headerBackground,
                              theme.headerHovered,
                              theme.borderDefault,
                              theme.border,
                              theme.borderStrong,
                              theme.text,
                              theme.subduedText,
                              theme.focusStrokeOuter,
                              theme.focusStrokeInner})
        static_cast<void>(host.GetSolidBrush(color));
    static_cast<void>(host.GetTextFormat(
        FontRole::Body, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(GetFlowDirection())));
    static_cast<void>(
        host.GetTextFormat(FontRole::Icon, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT));
}

void TabControl::CancelVisualContentPreparation() noexcept
{
    _selectedHeaderGeometry = {};
    _hoveredHeaderGeometry  = {};
    if (_motion)
    {
        _motion->from = {};
        // Its device may be going. A drag in flight makes it again; a travel ends.
        if (IsLiftedTabTravelling())
            ReleaseLiftedTab();
        else if (_motion->lifted)
            _motion->lifted->ReleasePicture();
    }
}
void TabControl::PropagateHost(ControlHost* host) noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const bool hostChanged                 = GetHost() != host;
    // W5.9: leaving its host ends a reorder drag (the capture it holds is the old host's).
    if (hostChanged && ! CancelTabReorderDrag(GetHost()))
        return;
    Panel::PropagateHost(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    if (hostChanged)
    {
        InvalidateTabTitleMeasurements();
        LandSelectionPosition();
    }
}

void TabControl::OnBoundsChanged() noexcept
{
    if (! CancelTabReorderDrag(GetHost())) // W5.9: a change of the control's bounds ends a reorder drag
        return;
    InvalidateTabHeaderLayoutCache();
    // The tabs move with the control: a moving selection indicator lands (W5.4).
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    LandSelectionPosition();
    if (lifetime.expired())
        return;
    // Not routed: a resize changes no tab, title or selection. The page's bounds are marked by its own SetBounds, the headers'
    // rectangles and offset by the geometry mark SetBounds made for this control (W8.2), and SetBounds repaints.
    static_cast<void>(SyncLayout(false));
}

void TabControl::OnFlowDirectionChanged() noexcept
{
    if (! CancelTabReorderDrag(GetHost())) // W5.9: the strip is laid out again: a reorder drag ends
        return;
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Panel::OnFlowDirectionChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    InvalidateTabHeaderLayoutCache();
    LandSelectionPosition();
    if (ownerLifetime.expired())
        return;
    static_cast<void>(SyncLayout());
}

void TabControl::OnDensityChanged() noexcept
{
    if (! CancelTabReorderDrag(GetHost())) // W5.9: the tabs are measured again: a reorder drag ends
        return;
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Panel::OnDensityChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    InvalidateTabTitleMeasurements();
    LandSelectionPosition();
    if (ownerLifetime.expired())
        return;
    static_cast<void>(SyncLayout());
}

void TabControl::OnHostDpiChanged(ControlHost& host) noexcept
{
    // W5.9: a DPI change ends a reorder drag, also where the control keeps its bounds in DIPs; every glide lands with it.
    if (! CancelTabReorderDrag(GetHost()))
        return;
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    Panel::OnHostDpiChanged(host);
    if (ownerLifetime.expired())
    {
        return;
    }
    InvalidateTabTitleMeasurements();
    LandSelectionPosition();
    if (ownerLifetime.expired())
        return;
    static_cast<void>(SyncLayout());
}

#if DXUI_ENABLE_DIAGNOSTICS
D2D1_RECT_F TabControl::DebugGetTabRect(size_t index) const noexcept
{
    return GetTabRect(index);
}

D2D1_RECT_F TabControl::DebugGetDrawnTabRect(size_t index) const noexcept
{
    D2D1_RECT_F rect   = GetTabRect(index);
    const float offset = GetReorderGlideOffsetDip(index);
    rect.left += offset;
    rect.right += offset;
    return rect;
}

bool TabControl::DebugHoldsReorderGlide() const noexcept
{
    return _motion && ! _motion->glide.empty();
}

D2D1_RECT_F TabControl::DebugGetCloseButtonRect(size_t index) const noexcept
{
    return GetCloseButtonRect(index);
}

bool TabControl::DebugIsCloseButtonVisible(size_t index) const noexcept
{
    return IsCloseButtonVisible(index);
}

float TabControl::DebugGetHeaderScrollOffsetDip() const noexcept
{
    return _headerScrollOffsetDip;
}

bool TabControl::DebugHasOverflowButtons() const noexcept
{
    return NeedsOverflowButtons();
}

D2D1_RECT_F TabControl::DebugGetHeaderDividerRect() const noexcept
{
    return GetHeaderDividerRect();
}

bool TabControl::DebugHasHeaderDivider() const noexcept
{
    return HasHeaderDividerPaintSegment();
}

D2D1_RECT_F TabControl::DebugGetBackButtonRect() const noexcept
{
    return GetBackButtonRect();
}

D2D1_RECT_F TabControl::DebugGetForwardButtonRect() const noexcept
{
    return GetForwardButtonRect();
}

D2D1_RECT_F TabControl::DebugGetSelectionIndicatorRect() const noexcept
{
    const std::optional<float> position = GetShownSelectionPosition();
    if (! position)
        return D2D1::RectF();
    return _motion && ! _motion->position.IsAtRest() ? GetSelectionIndicatorRect(position.value(), 0.0f) : GetDrawnTabRect(_selectedIndex.value(), 0.0f);
}
#endif

// --- StatusStrip (multi-section upgrade) ---

StatusStrip::StatusStrip(std::wstring text) : _text(std::move(text))
{
}

void StatusStrip::SetText(std::wstring text)
{
    Assign(_text, std::move(text), Affects::Paint);
}

std::wstring_view StatusStrip::GetText() const noexcept
{
    return _text;
}

void StatusStrip::SetFontRole(FontRole fontRole) noexcept
{
    Assign(_fontRole, fontRole, Affects::Paint);
}

void StatusStrip::SetBlendWithWindowBackground(bool blend) noexcept
{
    Assign(_blendWithWindowBackground, blend, Affects::Paint);
}

bool StatusStrip::GetBlendWithWindowBackground() const noexcept
{
    return _blendWithWindowBackground;
}

void StatusStrip::SetSections(std::vector<Section> sections)
{
    Assign(_sections, std::move(sections), Affects::Paint);
}

void StatusStrip::SetSectionText(size_t index, std::wstring text)
{
    if (index < _sections.size())
    {
        Assign(_sections[index].text, std::move(text), Affects::Paint);
    }
}

size_t StatusStrip::GetSectionCount() const noexcept
{
    return _sections.size();
}

std::wstring_view StatusStrip::GetSectionText(size_t index) const noexcept
{
    if (index >= _sections.size())
    {
        return {};
    }

    return _sections[index].text;
}

DWRITE_TEXT_ALIGNMENT StatusStrip::GetSectionAlignment(size_t index) const noexcept
{
    if (index >= _sections.size())
    {
        return DWRITE_TEXT_ALIGNMENT_LEADING;
    }

    return _sections[index].alignment;
}

bool StatusStrip::GetSectionLeadingEllipsis(size_t index) const noexcept
{
    return index < _sections.size() && _sections[index].leadingEllipsis;
}

std::wstring StatusStrip::ElideLeadingForWidth(const ControlHost* host, std::wstring_view text, FontRole fontRole, float widthDip, float heightDip) noexcept
{
    if (text.empty())
    {
        return {};
    }

    if (widthDip <= 0.5f)
    {
        return L"...";
    }

    // One layout of the dots followed by the text measures both; its cluster metrics price every cut. Without a
    // layout each UTF-16 unit counts 7 DIP, the single-line measuring fallback.
    constexpr std::wstring_view kEllipsis = L"...";
    std::wstring measured(kEllipsis);
    measured.append(text);
    std::vector<DWRITE_CLUSTER_METRICS> clusters;
    bool measuredByLayout = false;
    if (host)
    {
        auto* factory = host->GetWriteFactory();
        auto* format  = host->GetTextFormat(fontRole, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false);
        if (factory && format)
        {
            constexpr float kMeasureWidthDip = 32768.0f;
            wil::com_ptr<IDWriteTextLayout> layout;
#if DXUI_ENABLE_DIAGNOSTICS
            ++testSingleLineMeasureLayoutCreations; // The single-line measuring counter; the layout is also counted by kind.
#endif
            UINT32 count = 0u;
            if (SUCCEEDED(CountedCreateTextLayout(
                    factory, measured.data(), static_cast<UINT32>(measured.size()), format, kMeasureWidthDip, heightDip, layout.addressof())) &&
                layout && layout->GetClusterMetrics(nullptr, 0u, &count) == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER))
            {
                clusters.resize(count);
                measuredByLayout = SUCCEEDED(layout->GetClusterMetrics(clusters.data(), count, &count)) && count <= clusters.size();
                clusters.resize(measuredByLayout ? count : 0u);
            }
        }
    }
    if (! measuredByLayout)
    {
        DWRITE_CLUSTER_METRICS unit{};
        unit.width  = 7.0f;
        unit.length = 1u;
        clusters.assign(measured.size(), unit);
    }

    float ellipsisWidth = 0.0f;
    float textWidth     = 0.0f;
    size_t position     = 0u;
    for (const auto& cluster : clusters)
    {
        (position < kEllipsis.size() ? ellipsisWidth : textWidth) += cluster.width;
        position += cluster.length;
    }
    if (textWidth <= (widthDip + 0.5f))
    {
        return std::wstring(text);
    }
    if (ellipsisWidth > widthDip)
    {
        return std::wstring(kEllipsis);
    }

    // Keep the longest tail that fits. A cut is admitted only where a layout cluster starts on a grapheme boundary,
    // so the tail never begins inside a combining sequence, surrogate pair or emoji ZWJ sequence.
    std::vector<size_t> boundaries(1u, 0u);
    while (boundaries.back() < text.size())
    {
        boundaries.push_back(FindNextTextElementBoundary(text, boundaries.back()));
    }
    size_t cut        = text.size();
    float suffixWidth = 0.0f;
    size_t end        = measured.size();
    auto boundary     = boundaries.rbegin();
    for (auto cluster = clusters.rbegin(); cluster != clusters.rend(); ++cluster)
    {
        if (cluster->length > end || end - cluster->length < kEllipsis.size())
        {
            break;
        }
        end -= cluster->length;
        suffixWidth += cluster->width;
        if (ellipsisWidth + suffixWidth > (widthDip + 0.5f))
        {
            break;
        }
        const size_t textStart = end - kEllipsis.size();
        while (boundary != boundaries.rend() && *boundary > textStart)
        {
            ++boundary;
        }
        if (boundary != boundaries.rend() && *boundary == textStart)
        {
            cut = textStart;
        }
    }

    std::wstring result(kEllipsis);
    result.append(text.substr(cut));
    return result;
}

std::wstring StatusStrip::DebugElideLeadingForWidth(
    const ControlHost* host, std::wstring_view text, FontRole fontRole, float widthDip, float heightDip) noexcept
{
    return ElideLeadingForWidth(host, text, fontRole, widthDip, heightDip);
}

void StatusStrip::Paint(ControlHost& host) const
{
    const auto& theme             = host.GetTheme();
    const D2D1_RECT_F bounds      = GetBounds();
    const float textInsetLeftDip  = theme.density == Density::Compact ? 6.0f : 8.0f;
    const float textInsetRightDip = theme.density == Density::Compact ? 3.0f : 4.0f;
    const float separatorInset    = theme.density == Density::Compact ? 3.0f : 4.0f;

    // 22 DIP height (spec §3.10), subtle background unless embedded as inline status text.
    if (host.GetDeviceContext() && ! _blendWithWindowBackground)
    {
        FillRectangleWithColor(host, bounds, theme.cardBackground);
        // Top border
        const D2D1_RECT_F topBorder = D2D1::RectF(bounds.left, bounds.top, bounds.right, bounds.top + 1.0f);
        FillRectangleWithColor(host, topBorder, theme.borderDefault);
    }

    if (_sections.empty())
    {
        // Single-text mode (backward compatible)
        if (! _text.empty())
        {
            const D2D1_RECT_F textRect = D2D1::RectF(bounds.left + 8.0f, bounds.top + 1.0f, bounds.right - 8.0f, bounds.bottom);
            DrawCenteredText(
                host, _text, textRect, _fontRole, theme.text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, GetFlowDirection());
        }
        return;
    }

    // Multi-section layout
    const float totalWidth = bounds.right - bounds.left;
    float fixedWidth       = 0.0f;
    int stretchCount       = 0;
    for (const auto& section : _sections)
    {
        if (section.widthDip > 0.0f)
        {
            fixedWidth += section.widthDip;
        }
        else
        {
            ++stretchCount;
        }
    }
    const float remainingWidth  = (std::max)(0.0f, totalWidth - fixedWidth);
    const float stretchWidth    = stretchCount > 0 ? remainingWidth / static_cast<float>(stretchCount) : 0.0f;
    const D2D1_COLOR_F sepColor = BlendColor(theme.windowBackground, theme.borderDefault, theme.dark ? 0.50f : 0.36f);

    float xPos = bounds.left;
    for (size_t i = 0; i < _sections.size(); ++i)
    {
        const auto& section        = _sections[i];
        const float sectionWidth   = section.widthDip > 0.0f ? section.widthDip : stretchWidth;
        const D2D1_RECT_F textRect = D2D1::RectF(xPos + textInsetLeftDip, bounds.top + 1.0f, xPos + sectionWidth - textInsetRightDip, bounds.bottom);

        if (! section.text.empty())
        {
            std::wstring elidedText;
            std::wstring_view text = section.text;
            if (section.leadingEllipsis)
            {
                elidedText =
                    ElideLeadingForWidth(&host, section.text, _fontRole, std::max(0.0f, textRect.right - textRect.left), textRect.bottom - textRect.top);
                text = elidedText;
            }

            DrawCenteredText(host, text, textRect, _fontRole, theme.text, section.alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, GetFlowDirection());
        }

        xPos += sectionWidth;

        // Separator between sections
        if (i + 1 < _sections.size() && ! _blendWithWindowBackground)
        {
            if (host.GetDeviceContext())
            {
                const D2D1_RECT_F sep = D2D1::RectF(xPos - 0.5f, bounds.top + separatorInset, xPos + 0.5f, bounds.bottom - separatorInset);
                FillRectangleWithColor(host, sep, sepColor);
            }
        }
    }
}

namespace
{
// A ColorSwatch's style between two ends (W5.4), each color in the space of its ends at rest.
[[nodiscard]] ColorSwatchVisualStyle MixColorSwatchStyleFromRest(const ColorSwatchVisualStyle& from,
                                                                 const ColorSwatchVisualStyle& to,
                                                                 float t,
                                                                 const ColorSwatchVisualStyle& restFrom,
                                                                 const ColorSwatchVisualStyle& restTo) noexcept
{
    ColorSwatchVisualStyle style = t < 0.5f ? from : to;
    style.fill                   = Detail::MixMotionColor(from.fill, to.fill, t, restFrom.fill, restTo.fill);
    style.border                 = Detail::MixMotionColor(from.border, to.border, t, restFrom.border, restTo.border);
    style.focus                  = Detail::MixMotionColor(from.focus, to.focus, t, restFrom.focus, restTo.focus);
    style.swatchFill             = Detail::MixMotionColor(from.swatchFill, to.swatchFill, t, restFrom.swatchFill, restTo.swatchFill);
    style.swatchBorder           = Detail::MixMotionColor(from.swatchBorder, to.swatchBorder, t, restFrom.swatchBorder, restTo.swatchBorder);
    style.showFocus              = from.showFocus || to.showFocus;
    return style;
}
} // namespace

// The ColorSwatch's motion (W5.4): one spring.micro progress per ColorSwatch::MotionField (hover, press, focus).
struct ColorSwatch::Motion final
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

void ColorSwatch::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

ColorSwatch::ColorSwatch(std::optional<uint32_t> swatchArgb) : _swatchArgb(swatchArgb)
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::ColorSwatch);
}

float ColorSwatch::MotionRestProgress(MotionField field) const noexcept
{
    return (_motionRest >> static_cast<size_t>(field)) & 1u ? 1.0f : 0.0f;
}

float ColorSwatch::MotionProgress(const ControlHost& host, MotionField field) const noexcept
{
    const float rest = MotionRestProgress(field);
    return _motion ? Detail::PaintedColorProgress(host.GetTheme(), _motion->fields[static_cast<size_t>(field)].Value(host), rest) : rest;
}

void ColorSwatch::MoveMotion(MotionField field, bool on) noexcept
{
    constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
    const auto index                    = static_cast<size_t>(field);
    const auto bit                      = static_cast<uint8_t>(1u << index);
    const bool wasOn                    = (_motionRest & bit) != 0u;
    ControlHost* const host             = GetHost();
    const bool land                     = Detail::ColorChangeLandsAtOnce(host, *this);
    _motionRest                         = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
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
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    static_cast<void>(Detail::MoveAnimated(*this, _motion->fields[index], on ? 1.0f : 0.0f, token, land, Affects::Paint));
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void ColorSwatch::SetPressed(bool pressed) noexcept
{
    _pressed = pressed;
    MoveMotion(MotionField::Press, pressed);
}

bool ColorSwatch::Tick(ControlHost& host, uint64_t nowTickMs)
{
    if (! _motion)
        return false;
    _motion->Apply([&](auto&... fields) noexcept { Detail::LandColorsThatNeverMix(host.GetTheme(), fields...); });
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const bool more                   = _motion->Apply([&](auto&... fields) noexcept { return Detail::AdvanceAnimated(*this, host, nowTickMs, fields...); });
    // Once every field has landed the block is released: _motionRest holds each field's target.
    if (! lifetime.expired())
        static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    return more;
}

void ColorSwatch::OnFocusChanged(ControlHost& host, bool focused)
{
    Control::OnFocusChanged(host, focused);
    MoveMotion(MotionField::Focus, focused);
}

void ColorSwatch::OnHoverChanged(ControlHost& host, bool hovered)
{
    Control::OnHoverChanged(host, hovered);
    MoveMotion(MotionField::Hover, hovered);
}

void ColorSwatch::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps ticking on a disabled swatch: its fields land on their targets.
    if (! enabled)
    {
        if (_motion)
            _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
        Detail::ReleaseMotionAtNextTick(*this, _motion);
    }
}

void ColorSwatch::SetOnClick(std::function<void()> onClick)
{
    ReplaceControlCallback(_onClick, std::move(onClick));
}

void ColorSwatch::SetSwatchValue(std::optional<uint32_t> swatchArgb) noexcept
{
    Assign(_swatchArgb, swatchArgb, Affects::Paint);
}

std::optional<uint32_t> ColorSwatch::GetSwatchValue() const noexcept
{
    return _swatchArgb;
}

void ColorSwatch::Paint(ControlHost& host) const
{
    // A state change in flight (W5.4) draws its in-between colors through the host's transition brushes.
    const TransitionBrushScope transition(
        host, _motion && _motion->Apply([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }), TransitionBrushScope::NotedColors{});
    const ThemePalette& theme = host.GetTheme();
    const D2D1_RECT_F bounds  = GetBounds();
    const bool keyboardFocus  = host.IsKeyboardFocusVisible();
    const auto resolve        = [&](bool hovered, bool pressed, bool focused) noexcept
    { return ResolveColorSwatchVisualStyle(theme, IsEnabled(), hovered, pressed, focused, focused && keyboardFocus, _swatchArgb); };
    // Each field's progress mixes the style resolved at its two ends, each color in the space of its ends at rest (W5.4).
    const float hover     = MotionProgress(host, MotionField::Hover);
    const float press     = MotionProgress(host, MotionField::Press);
    const float focus     = Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
    const bool hoverRest  = MotionRestProgress(MotionField::Hover) > 0.0f;
    const bool pressRest  = MotionRestProgress(MotionField::Press) > 0.0f;
    const bool focusRest  = MotionRestProgress(MotionField::Focus) > 0.0f;
    const auto atFocusEnd = [&](bool focused)
    {
        return Detail::ResolveMixed(
            [&](bool hovered, bool pressed) noexcept { return resolve(hovered, pressed, focused); }, [&](bool hovered, bool pressed) noexcept {
            return resolve(hovered, pressed, focusRest);
        }, MixColorSwatchStyleFromRest, hover, MotionRestProgress(MotionField::Hover), press);
    };
    const ColorSwatchVisualStyle style =
        focus <= 0.0f   ? atFocusEnd(false)
        : focus >= 1.0f ? atFocusEnd(true)
                        : MixColorSwatchStyleFromRest(
                              atFocusEnd(false), atFocusEnd(true), focus, resolve(hoverRest, pressRest, false), resolve(hoverRest, pressRest, true));
    DrawRoundedRect(host, bounds, style.fill, style.border, 4.0f);

    // The inner swatch needs room inside the 4 DIP margin: a swatch laid out smaller turns the rectangle inside out and draws it
    // beyond the paint reach, where no region frame repaints it.
    const D2D1_RECT_F innerRect = InflateRect(bounds, -4.0f, -4.0f);
    if (innerRect.right > innerRect.left && innerRect.bottom > innerRect.top)
        DrawRoundedRect(host, innerRect, style.swatchFill, style.swatchBorder, 2.5f);

    // The ring fades in and out with the focus progress (W5.4: spring.micro opacity) where focus chrome shows.
    if ((HasFocus() || focus > 0.0f) && resolve(false, false, true).showFocus)
    {
        PaintFocusRing(host, bounds, 4.0f, focus);
    }
}

bool ColorSwatch::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    if (! IsEnabled() || rightButton)
    {
        return false;
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    SetPressed(PointInRect(GetHitBounds(), point));
    Invalidate(host);
    return _pressed;
}

bool ColorSwatch::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT /*modifiers*/)
{
    const Failure::Scope outerFailureScope;
    if (! IsEnabled() || rightButton)
    {
        return false;
    }

    const bool wasPressed = _pressed;
    SetPressed(false);
    Invalidate(host);
    if (wasPressed && PointInRect(GetHitBounds(), point))
    {
        const auto onClick = _onClick;
        if (onClick)
        {
            (*onClick)();
        }
    }
    return wasPressed;
}

bool ColorSwatch::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    if (! IsEnabled())
    {
        return false;
    }

    // A press with Alt held is the system's or the application's (Alt+Space opens the window menu): never a click.
    if ((virtualKey == VK_SPACE || virtualKey == VK_RETURN) && ! ModifiersContainAlt(modifiers))
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        if (const auto onClick = _onClick; onClick)
        {
            (*onClick)();
        }
        if (lifetime.expired())
        {
            return true;
        }
        Invalidate(host);
        return true;
    }

    return false;
}

void ColorSwatch::OnCaptureLost(ControlHost& host)
{
    if (_pressed)
    {
        SetPressed(false);
        Invalidate(host);
    }
}

void PopupLayer::Paint(ControlHost& host) const
{
    static_cast<void>(host);
}

void PopupLayer::PaintOverlay(ControlHost& host) const
{
    Panel::Paint(host);
    Panel::PaintOverlay(host);
}

Control* PopupLayer::HitTestOverlay(D2D1_POINT_2F point)
{
    return Panel::HitTest(point);
}

const Control* PopupLayer::HitTestOverlay(D2D1_POINT_2F point) const
{
    return Panel::HitTest(point);
}

// --- StackPanel ---

void StackPanel::SetOrientation(StackOrientation orientation) noexcept
{
    Assign(_orientation, orientation, Affects::Layout | Affects::Paint, [this]() noexcept { ++_layoutRevision; });
}

StackOrientation StackPanel::GetOrientation() const noexcept
{
    return _orientation;
}

void StackPanel::SetLayoutTransitionEnabled(bool enabled) noexcept
{
    // Read by the next ApplyLayout, never painted: Affects::None. Turned off, a glide in flight lands and its block is released.
    Assign(_layoutTransitionEnabled,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (! enabled)
            PaintExtentAccess::LandLayoutGlide(*this, true, true); // W5.5: nothing else repaints, so it asks for the frame, last
    });
}

bool StackPanel::IsLayoutTransitionEnabled() const noexcept
{
    return _layoutTransitionEnabled;
}

void StackPanel::SetGap(float gapDip) noexcept
{
    if (! std::isfinite(gapDip))
    {
        return;
    }
    Assign(_gapDip, gapDip, Affects::Layout | Affects::Paint, [this]() noexcept { ++_layoutRevision; });
}

float StackPanel::GetGap() const noexcept
{
    return _gapDip;
}

void StackPanel::SetPadding(float left, float top, float right, float bottom) noexcept
{
    if (! std::isfinite(left) || ! std::isfinite(top) || ! std::isfinite(right) || ! std::isfinite(bottom))
    {
        return;
    }
    Assign(std::tie(_padLeft, _padTop, _padRight, _padBottom),
           std::tuple<float, float, float, float>(left, top, right, bottom),
           Affects::Layout | Affects::Paint,
           [this]() noexcept { ++_layoutRevision; });
}

void StackPanel::SetChildExtent(const Control* child, float extentDip)
{
    // Destroyed children's entries go first, which keeps the list as long as the live children's.
    std::erase_if(_childExtents, [](const ChildExtent& entry) noexcept { return entry.lifetime.expired(); });
    if (! child || ! std::isfinite(extentDip))
    {
        return;
    }
    for (auto& entry : _childExtents)
    {
        if (entry.child == child)
        {
            Assign(entry.extentDip, extentDip, Affects::Layout | Affects::Paint, [this]() noexcept { ++_layoutRevision; });
            return;
        }
    }
    _childExtents.push_back(ChildExtent{.child = child, .lifetime = GetControlLifetimeToken(*child), .extentDip = extentDip});
    ++_layoutRevision;
    RouteAffects(Affects::Layout | Affects::Paint);
}

float StackPanel::FindChildExtent(const Control& child) const noexcept
{
    for (const auto& entry : _childExtents)
    {
        if (entry.child == &child && ! entry.lifetime.expired())
        {
            return entry.extentDip;
        }
    }
    return 0.0f;
}

float StackPanel::GetContentExtent() const noexcept
{
    const auto children  = GetChildren();
    const bool vertical  = (_orientation == StackOrientation::Vertical);
    const float padStart = vertical ? _padTop : _padLeft;
    const float padEnd   = vertical ? _padBottom : _padRight;

    float extent = padStart;
    bool first   = true;
    for (const auto& child : children)
    {
        if (! child || ! child->IsVisible())
        {
            continue;
        }

        const float childExtent = FindChildExtent(*child);

        if (! first)
        {
            extent += _gapDip;
        }
        extent += childExtent;
        first = false;
    }

    extent += padEnd;
    return extent;
}

void StackPanel::ApplyLayout()
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    const uint64_t layoutRevision          = ++_layoutRevision;
    const D2D1_RECT_F bounds               = GetBounds();
    const bool vertical                    = _orientation == StackOrientation::Vertical;
    const bool rightToLeft                 = ! vertical && IsRightToLeft();
    const float gapDip                     = _gapDip;
    const float padLeft                    = _padLeft;
    const float padTop                     = _padTop;
    const float padRight                   = _padRight;
    const float padBottom                  = _padBottom;
    const size_t initialChildCount         = GetLogicalChildCount();
    // W5.5: the children's places before the pass (no callback runs in it), when the glide is on.
    const bool glide = PaintExtentAccess::BeginLayoutGlide(*this, _layoutTransitionEnabled);

    const float crossStart = vertical ? bounds.left + padLeft : bounds.top + padTop;
    const float crossEnd   = vertical ? bounds.right - padRight : bounds.bottom - padBottom;
    float mainCursor       = vertical ? bounds.top + padTop : (rightToLeft ? bounds.right - padRight : bounds.left + padLeft);
    bool first             = true;
    size_t nextChildIndex  = 0u;
    bool staleLayout       = false;
    ForEachPanelChildCallback(*this,
                              ownerLifetime,
                              [&](Control& child) noexcept
    {
        if (staleLayout || ownerLifetime.expired())
        {
            return;
        }
        if (_layoutRevision != layoutRevision)
        {
            staleLayout = true;
            return;
        }
        const auto children = GetChildren();
        if (children.size() != initialChildCount)
        {
            staleLayout = true;
            return;
        }
        size_t childIndex = nextChildIndex;
        while (childIndex < children.size() && children[childIndex].get() != &child)
        {
            ++childIndex;
        }
        if (childIndex >= children.size())
        {
            staleLayout = true;
            return;
        }
        const bool visible = child.IsVisible();
        nextChildIndex     = childIndex + 1u;
        if (! visible)
        {
            return;
        }

        const float childExtent = FindChildExtent(child);

        if (! first)
        {
            mainCursor += rightToLeft ? -gapDip : gapDip;
        }

        const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(child);
        D2D1_RECT_F childBounds{};
        if (vertical)
        {
            childBounds = D2D1::RectF(crossStart, mainCursor, crossEnd, mainCursor + childExtent);
        }
        else
        {
            childBounds = rightToLeft ? D2D1::RectF(mainCursor - childExtent, crossStart, mainCursor, crossEnd)
                                      : D2D1::RectF(mainCursor, crossStart, mainCursor + childExtent, crossEnd);
        }
        child.SetBounds(childBounds);
        if (ownerLifetime.expired() || childLifetime.expired() || _layoutRevision != layoutRevision)
        {
            staleLayout = true;
            return;
        }
        const auto currentChildren = GetChildren();
        if (currentChildren.size() != initialChildCount || childIndex >= currentChildren.size() || currentChildren[childIndex].get() != &child ||
            child.IsVisible() != visible)
        {
            staleLayout = true;
            return;
        }
        mainCursor += rightToLeft ? -childExtent : childExtent;
        first = false;
    });
    // W5.5: the places after it, and the glide from the ones before (a pass that stopped lands).
    if (glide && ! ownerLifetime.expired())
        PaintExtentAccess::CommitLayoutGlide(*this, ! staleLayout && _layoutRevision == layoutRevision);
}

HRESULT ArrangeMeasuredActions(std::span<const D2D1_SIZE_F> sizes,
                               float availableWidthDip,
                               D2D1_SIZE_F gapsDip,
                               std::span<D2D1_RECT_F> bounds,
                               MeasuredActionLayout& result,
                               FlowDirection direction) noexcept
{
    if (! std::isfinite(availableWidthDip) || availableWidthDip <= 0.0f || ! std::isfinite(gapsDip.width) || gapsDip.width < 0.0f ||
        ! std::isfinite(gapsDip.height) || gapsDip.height < 0.0f || bounds.size() < sizes.size() ||
        (direction != FlowDirection::LeftToRight && direction != FlowDirection::RightToLeft))
    {
        return E_INVALIDARG;
    }
    for (const auto size : sizes)
    {
        if (! std::isfinite(size.width) || ! std::isfinite(size.height) || size.width < 0.0f || size.height < 0.0f || size.width > availableWidthDip ||
            ((size.width == 0.0f) != (size.height == 0.0f)))
        {
            return E_INVALIDARG;
        }
    }
    // First pass validates the total height. No partial bounds can escape on overflow.
    const auto arrange = [&](bool publish, MeasuredActionLayout& measured) noexcept
    {
        double x         = 0.0;
        double y         = 0.0;
        double rowHeight = 0.0;
        size_t rows      = 0;
        for (size_t index = 0; index < sizes.size(); ++index)
        {
            const auto size = sizes[index];
            if (size.width == 0.0f)
            {
                if (publish)
                {
                    bounds[index] = {};
                }
                continue;
            }
            if (rows == 0)
            {
                rows = 1;
            }
            if (x > 0.0)
            {
                if (x + gapsDip.width + size.width > availableWidthDip)
                {
                    y += rowHeight + gapsDip.height;
                    x         = 0.0;
                    rowHeight = 0.0;
                    ++rows;
                }
                else
                {
                    x += gapsDip.width;
                }
            }
            rowHeight = (std::max)(rowHeight, static_cast<double>(size.height));
            if (y + rowHeight > (std::numeric_limits<float>::max)())
            {
                return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
            }
            if (publish)
            {
                const double left = direction == FlowDirection::RightToLeft ? availableWidthDip - x - size.width : x;
                bounds[index] =
                    D2D1::RectF(static_cast<float>(left), static_cast<float>(y), static_cast<float>(left + size.width), static_cast<float>(y + size.height));
            }
            x += size.width;
        }
        measured = {static_cast<float>(y + rowHeight), rows};
        return S_OK;
    };
    MeasuredActionLayout measured{};
    const HRESULT hr = arrange(false, measured);
    if (FAILED(hr))
    {
        return hr;
    }
    return arrange(true, result);
}

// --- ScrollPanel ---

void ScrollPanel::SetInnerHovered(Control* child) noexcept
{
    // W4.10: inner hover is painted state no control invalidates for: the old and the new hovered child join the paint region.
    if (ControlHost* const host = GetHost(); host && child != _innerHoveredChild)
    {
        // Only a child that is still alive and in this panel (LiveInnerHovered's test, which itself clears through here).
        const bool left = _innerHoveredChild && ! _innerHoveredLifetime.expired() && IsControlInTree(this, _innerHoveredChild);
        if (left)
            PaintExtentAccess::AddHoverChange(*host, *_innerHoveredChild);
        if (child)
            PaintExtentAccess::AddHoverChange(*host, *child);
        // W5.12: the host's hovered control may be this panel before and after, so nothing else asks for the frame that paints
        // the change (a child that is gone or left the panel needs none: it is not drawn here).
        if (left || child)
            PaintExtentAccess::RequestHoverFrame(*host);
    }
    _innerHoveredChild    = child;
    _innerHoveredLifetime = child ? child->GetLifetimeToken() : std::weak_ptr<int>{};
}

void ScrollPanel::SetInnerCaptured(Control* child, bool rightButton) noexcept
{
    ++_innerCaptureRevision;
    _innerCapturedChild      = child;
    _innerCapturedLifetime   = child ? child->GetLifetimeToken() : std::weak_ptr<int>{};
    _innerCaptureRightButton = child && rightButton;
}

Control* ScrollPanel::LiveInnerHovered() noexcept
{
    // The lifetime is checked first, so a child that is gone is never dereferenced; one that left this panel is forgotten.
    if (_innerHoveredChild && (_innerHoveredLifetime.expired() || ! IsControlInTree(this, _innerHoveredChild)))
        SetInnerHovered(nullptr);
    return _innerHoveredChild;
}

Control* ScrollPanel::LiveInnerCaptured() const noexcept
{
    // The gesture record itself stays until the release or a capture loss ends it: a pressed child that left the panel
    // still owns the rest of its gesture, so its moves and its release reach no other child.
    if (! _innerCapturedChild || _innerCapturedLifetime.expired() || ! IsControlInTree(this, _innerCapturedChild))
        return nullptr;
    return _innerCapturedChild;
}

namespace
{
// A touch or pen pan that passed its slop is a held gesture (W5.7): its lift ends the pan, never as a long press. A still
// finger whose pan is only pending is not.
bool ScrollPanHolds(const Detail::ScrollFeel* feel) noexcept
{
    return feel && feel->pan.state == Detail::ScrollPan::State::Panning;
}
} // namespace

bool HeldPressAccess::PressIsHeldGesture(const Control* control) noexcept
{
    // Through nested ScrollPanel forwarding: the panel's own scrollbar thumb drag, else the child whose press it carries.
    for (size_t depth = 0u; control && depth < 64u; ++depth)
    {
        if (const auto* const panel = dynamic_cast<const ScrollPanel*>(control))
        {
            if (panel->_dragThumb || ScrollPanHolds(panel->_scrollFeel.get()))
                return true;
            Control* const child = panel->LiveInnerCaptured();
            if (child == control)
                return false;
            control = child;
            continue;
        }
        if (const auto* const slider = dynamic_cast<const Slider*>(control))
            return slider->_dragging; // a track or thumb press sets the value at once and drags
        if (const auto* const splitter = dynamic_cast<const Splitter*>(control))
            return splitter->_dragging;
        if (const auto* const picker = dynamic_cast<const ColorPicker*>(control))
            return picker->_drag != ColorPicker::Drag::None;
        if (const auto* const grid = dynamic_cast<const Grid*>(control))
        {
            using Kind      = Grid::GridPointerGesture::Kind;
            const Kind kind = grid->_pointerGesture.kind;
            return kind == Kind::ColumnResize || kind == Kind::HeaderReorderDrag || kind == Kind::VerticalThumbDrag || kind == Kind::HorizontalThumbDrag ||
                   ScrollPanHolds(grid->_scrollFeel.get());
        }
        if (const auto* const tree = dynamic_cast<const Tree*>(control))
            return tree->_dragVerticalThumb || ScrollPanHolds(tree->_scrollFeel.get());
        if (const auto* const field = dynamic_cast<const TextField*>(control))
            // The password shows while a pointer holds the reveal button (a key holding it is no pointer press).
            return field->_passwordRevealInteraction.pressed && ! field->_passwordRevealInteraction.keyboardFocused;
        if (const auto* const combo = dynamic_cast<const ComboBox*>(control))
            return combo->_dragPopupScrollbar;
        if (const auto* const editor = dynamic_cast<const RichTextEditor*>(control))
            return RichTextEditorPressIsHeldGesture(*editor);
        return false;
    }
    return false;
}

bool ScrollPanel::HostCaptureCarriesGesture(const ControlHost& host) const noexcept
{
    // Any capture carries it: the host's (the mouse, the primary contact) or a touch or pen contact's slot (W5.8), so another
    // pointer's move or leave never mistakes a contact's live gesture for an ended one.
    for (const Control* control = this; control; control = control->_parent)
    {
        if (ControlCaptureAccess::HoldsAnyCapture(host, *control))
            return true;
    }
    return false;
}

void ScrollPanel::OnDescendantDetaching(Control& subtree) noexcept
{
    ControlHost* const host               = GetHost();
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    Control* const parent                 = _parent;
    if (Control* const captured = LiveInnerCaptured(); captured && IsControlInTree(&subtree, captured))
    {
        SetInnerCaptured(nullptr);
        if (host)
        {
            static_cast<void>(TryControlCallback([&] { captured->OnCaptureLost(*host); }));
            if (selfLifetime.expired() || GetHost() != host || _parent != parent)
                return;
            // The capture that carried the child's gesture, a contact's slot or the host's (W5.8).
            if (! _dragThumb)
                ControlCaptureAccess::ReleaseCaptureOf(*host, *this);
        }
    }
}

void ScrollPanel::OnDescendantDetached(Control& subtree) noexcept
{
    ControlHost* const host                  = GetHost();
    const std::weak_ptr<int> selfLifetime    = GetLifetimeToken();
    Control* const parent                    = _parent;
    const std::weak_ptr<int> subtreeLifetime = subtree.GetLifetimeToken();
    if (selfLifetime.expired() || subtreeLifetime.expired())
        return;
    if (Control* const hovered = _innerHoveredChild; hovered && ! _innerHoveredLifetime.expired() && IsControlInTree(&subtree, hovered))
    {
        SetInnerHovered(nullptr);
        if (host)
        {
            const std::weak_ptr<int> hoveredLifetime = hovered->GetLifetimeToken();
            static_cast<void>(TryControlCallback([&] { hovered->OnHoverChanged(*host, false); }));
            if (! selfLifetime.expired() && ! hoveredLifetime.expired() && ! subtreeLifetime.expired() && GetHost() == host && _parent == parent)
                static_cast<void>(TryControlCallback([&] { hovered->OnMouseLeave(*host); }));
        }
    }
}

void ScrollPanel::ClearChildren() noexcept
{
    SetInnerHovered(nullptr);
    SetInnerCaptured(nullptr);
    _scrollbarHotPart   = HotPart::None;
    _dragThumb          = false;
    _dragThumbOffsetDip = 0.0f;
    Panel::ClearChildren();
}

namespace
{
// W5.7 re-review L-f: the offset the application last read when the panel was drawn at `drawnOffsetDip`. Content is drawn
// past its range only through the scrolling feel, whose axis holds the range it was drawn in.
[[nodiscard]] float PreviouslyReportedScrollOffset(float drawnOffsetDip, const Detail::ScrollFeel* feel) noexcept
{
    if (drawnOffsetDip < 0.0f)
        return 0.0f;
    if (feel && static_cast<double>(drawnOffsetDip) > feel->vertical.Maximum())
        return static_cast<float>(feel->vertical.Maximum());
    return drawnOffsetDip;
}
} // namespace

void ScrollPanel::SetContentHeight(float heightDip) noexcept
{
    if (! std::isfinite(heightDip))
    {
        return;
    }
    const float previousOffset   = _scrollOffsetDip;
    const float previousReported = PreviouslyReportedScrollOffset(previousOffset, _scrollFeel.get());
    const auto lifetime          = GetLifetimeToken();
    if (Assign(_contentHeightDip, (std::max)(0.0f, heightDip), Affects::Paint, [this]() noexcept { ClampScrollOffset(); }) && ! lifetime.expired())
        static_cast<void>(NotifyScrollChanged(previousOffset, GetScrollOffset() != previousReported));
}

void StackPanel::OnBoundsChanged() noexcept
{
    ++_layoutRevision;
    if (_layoutTransitionEnabled) [[unlikely]]
        PaintExtentAccess::LandLayoutGlideIfResized(*this); // W5.5: a change of the panel's size is drawn at once
}

void StackPanel::OnFlowDirectionChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    ++_layoutRevision;
    Panel::OnFlowDirectionChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    ApplyLayout();
}

void StackPanel::OnDensityChanged() noexcept
{
    const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
    ++_layoutRevision;
    Panel::OnDensityChanged();
    if (ownerLifetime.expired())
    {
        return;
    }
    ApplyLayout();
}

float ScrollPanel::GetContentHeight() const noexcept
{
    return _contentHeightDip;
}

namespace
{
// What the application reads of a scroll offset: inside [0, extent] always. The rubber band moves the drawn content past
// the range; that is a picture displacement, never a scroll position (W5.7 review M7).
[[nodiscard]] float ReportedScrollOffset(float offsetDip, float extent) noexcept
{
    if (! std::isfinite(extent) || ! (extent > 0.0f) || ! std::isfinite(offsetDip))
        return 0.0f;
    return (std::clamp)(offsetDip, 0.0f, extent);
}
} // namespace

float ScrollPanel::GetScrollOffset() const noexcept
{
    return ReportedScrollOffset(_scrollOffsetDip, GetScrollableExtent());
}

void ScrollPanel::SetScrollOffset(float offsetDip) noexcept
{
    if (! std::isfinite(offsetDip))
    {
        return;
    }
    const float previousOffset = _scrollOffsetDip;
    const float extent         = GetScrollableExtent();
    const auto lifetime        = GetLifetimeToken();
    // Content moves under a still pointer (the hit revision moves at the scroll site), then the application hears of it.
    if (AssignAccess::Assign(*this,
                             HitRevisionSite::ScrollOffset,
                             _scrollOffsetDip,
                             (extent <= 0.0f) ? 0.0f : (std::clamp)(offsetDip, 0.0f, extent),
                             Affects::Paint | Affects::Hit,
                             []() noexcept {}) &&
        ! lifetime.expired())
        static_cast<void>(NotifyScrollChanged(previousOffset));
}

void ScrollPanel::ScrollToTop() noexcept
{
    SetScrollOffset(0.0f);
}

// The viewport sets the scrollable extent, so a resize re-clamps the offset by itself: the result never depends on a caller
// setting an unchanged content height again (an equal SetContentHeight is no change). A moved offset moves the content under
// a still pointer (the hit revision at the scroll site) and is reported; SetBounds repaints after this hook.
void ScrollPanel::OnBoundsChanged() noexcept
{
    Panel::OnBoundsChanged();
    const float previousOffset   = _scrollOffsetDip;
    const float previousReported = PreviouslyReportedScrollOffset(previousOffset, _scrollFeel.get());
    ClampScrollOffset();
    if (_scrollOffsetDip != previousOffset)
        static_cast<void>(NotifyScrollChanged(previousOffset, GetScrollOffset() != previousReported));
}

void ScrollPanel::SetScrollStepDip(float stepDip) noexcept
{
    if (! std::isfinite(stepDip))
    {
        return;
    }
    // Read by the next wheel or key step.
    Assign(_scrollStepDip, (std::max)(1.0f, stepDip), Affects::None);
}

void ScrollPanel::SetInternalScrollbarEnabled(bool enabled) noexcept
{
    Assign(_internalScrollbarEnabled,
           enabled,
           Affects::Paint,
           [this]() noexcept
    {
        _scrollbarHotPart   = HotPart::None;
        _dragThumb          = false;
        _dragThumbOffsetDip = 0.0f;
    });
}

void ScrollPanel::SetOnScrollChanged(std::function<void(float)> callback) noexcept
{
    ReplaceControlCallback(_onScrollChanged, std::move(callback));
}

bool ScrollPanel::NeedsScrollbar() const noexcept
{
    const D2D1_RECT_F bounds   = GetBounds();
    const float viewportHeight = bounds.bottom - bounds.top;
    return _contentHeightDip > viewportHeight && viewportHeight > 0.0f;
}

float ScrollPanel::GetScrollbarThickness() const noexcept
{
    return kScrollbarThicknessDip;
}

bool ScrollPanel::IsInternalScrollbarEnabled() const noexcept
{
    return _internalScrollbarEnabled;
}

bool ScrollPanel::DebugGetScrollbarThumbHitRect(D2D1_RECT_F& out) const noexcept
{
    if (! UsesInternalScrollbar())
    {
        out = D2D1::RectF();
        return false;
    }

    out = GetScrollbarThumbHitRect();
    return out.right > out.left && out.bottom > out.top;
}

float ScrollPanel::GetScrollableExtent() const noexcept
{
    const D2D1_RECT_F bounds   = GetBounds();
    const float viewportHeight = bounds.bottom - bounds.top;
    return (std::max)(0.0f, _contentHeightDip - viewportHeight);
}

bool ScrollPanel::UsesInternalScrollbar() const noexcept
{
    return _internalScrollbarEnabled && NeedsScrollbar();
}

D2D1_RECT_F ScrollPanel::GetViewportRect() const noexcept
{
    D2D1_RECT_F bounds = GetBounds();
    if (UsesInternalScrollbar())
    {
        if (IsRightToLeft())
        {
            bounds.left += kScrollbarThicknessDip;
        }
        else
        {
            bounds.right -= kScrollbarThicknessDip;
        }
    }
    return bounds;
}

D2D1_RECT_F ScrollPanel::GetScrollbarTrackRect() const noexcept
{
    const D2D1_RECT_F bounds = GetBounds();
    return IsRightToLeft() ? D2D1::RectF(bounds.left, bounds.top, bounds.left + kScrollbarThicknessDip, bounds.bottom)
                           : D2D1::RectF(bounds.right - kScrollbarThicknessDip, bounds.top, bounds.right, bounds.bottom);
}

D2D1_RECT_F ScrollPanel::GetScrollbarThumbRect() const noexcept
{
    const D2D1_RECT_F track    = GetScrollbarTrackRect();
    const D2D1_RECT_F bounds   = GetBounds();
    const float viewportHeight = bounds.bottom - bounds.top;
    const float extent         = GetScrollableExtent();
    return ComputeScrollbarThumbRect(track, ScrollbarOrientation::Vertical, viewportHeight, _contentHeightDip, _scrollOffsetDip, extent);
}

D2D1_RECT_F ScrollPanel::GetScrollbarThumbHitRect() const noexcept
{
    const D2D1_RECT_F track    = GetScrollbarTrackRect();
    const D2D1_RECT_F bounds   = GetBounds();
    const float viewportHeight = bounds.bottom - bounds.top;
    const float extent         = GetScrollableExtent();
    return ComputeScrollbarThumbHitRect(track, ScrollbarOrientation::Vertical, viewportHeight, _contentHeightDip, _scrollOffsetDip, extent);
}

void ScrollPanel::ClampScrollOffset() noexcept
{
    if (! std::isfinite(_scrollOffsetDip))
    {
        _scrollOffsetDip = 0.0f;
    }
    const float extent = GetScrollableExtent();
    _scrollOffsetDip   = (! std::isfinite(extent) || extent <= 0.0f) ? 0.0f : (std::clamp)(_scrollOffsetDip, 0.0f, extent);
}

bool ScrollPanel::NotifyScrollChanged(float previousOffsetDip, bool reportChange) noexcept
{
    // Every offset change comes here: content moved under a still pointer (an open popup of a scrolled child included).
    if (_scrollOffsetDip != previousOffsetDip)
    {
        NoteHitTestChange(*this, HitRevisionSite::ScrollOffset);
        // W4.10: overlay content below it (a PopupLayer's children) is drawn through no viewport and moved with the offset.
        PaintExtentAccess::ScrollMoved(*this, previousOffsetDip);
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    // The application hears of the offset inside the range only: a rubber band past an edge changes the picture, not it
    // (the motion passes `reportChange` false then).
    const float reported = ReportedScrollOffset(_scrollOffsetDip, GetScrollableExtent());
    if (_scrollOffsetDip != previousOffsetDip && reportChange && _onScrollChanged)
    {
        const auto onScrollChanged = _onScrollChanged;
        // The scroll has committed; a standard application exception stops this
        // continuation without escaping the noexcept setter/input boundary.
        if (! TryControlCallback([&] { (*onScrollChanged)(reported); }))
            return false;
    }
    return ! lifetime.expired();
}

D2D1_POINT_2F ScrollPanel::ToContentSpace(D2D1_POINT_2F viewportPoint) const noexcept
{
    // W5.13: where the content is drawn (whole device pixels), so a point on a child's drawn pixel finds that child.
    return D2D1::Point2F(viewportPoint.x, viewportPoint.y + Detail::ScrollFeelAccess::DrawnScrollOffset(*this));
}

namespace
{
// W5.13: the content (or, `overlay`, its overlay content) is drawn under the drawn offset (whole device pixels) as a pure
// translation through the render effects' push, which paints it at device scale at 125, 150 and 175% (text keeps its row
// against its box) and nests inside a translated or scrolled ancestor already in that state. At offset 0 nothing is pushed:
// the content is drawn as it was. Pop after painting.
void PushScrollOffset(ControlHost& host, const ScrollPanel& panel, bool overlay, RenderEffectsAccess::Pushed& pushed) noexcept
{
    const float drawn = Detail::ScrollFeelAccess::DrawnScrollOffset(panel);
    if (! overlay)
        Detail::NoteMotionOffsetPaint(Detail::ScrollFeelAccess::Glides(panel));
    if (drawn == 0.0f)
        return;
    RenderEffectsAccess::Sample sample;
    sample.matrix      = D2D1::Matrix3x2F::Translation(0.0f, -drawn);
    sample.transformed = true;
    RenderEffectsAccess::PushSample(host, panel, sample, overlay, pushed);
}
} // namespace

Control* ScrollPanel::FindChildAtContent(D2D1_POINT_2F contentPoint)
{
    return FindPanelChildHit(
        *this, GetLifetimeToken(), [contentPoint](Control& child) { return child.IsVisible() ? RenderEffectsAccess::HitTest(child, contentPoint) : nullptr; });
}

Control* ScrollPanel::FindOverlayChildAtContent(D2D1_POINT_2F contentPoint)
{
    return FindPanelChildHit(*this, GetLifetimeToken(), [contentPoint](Control& child) {
        return child.IsVisible() ? RenderEffectsAccess::HitTestOverlay(child, contentPoint) : nullptr;
    });
}

const Control* ScrollPanel::FindOverlayChildAtContent(D2D1_POINT_2F contentPoint) const
{
    return const_cast<ScrollPanel*>(this)->FindOverlayChildAtContent(contentPoint);
}

void ScrollPanel::UpdateInnerHover(ControlHost& host, D2D1_POINT_2F viewportPoint)
{
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    const D2D1_RECT_F viewport            = GetViewportRect();
    Control* newHovered                   = nullptr;
    std::weak_ptr<int> newHoveredLifetime;
    if (PointInRect(viewport, viewportPoint))
    {
        const D2D1_POINT_2F contentPoint = ToContentSpace(viewportPoint);
        newHovered                       = FindChildAtContent(contentPoint);
        if (selfLifetime.expired())
        {
            return;
        }
        if (newHovered)
        {
            newHoveredLifetime = newHovered->GetLifetimeToken();
        }
    }

    if (LiveInnerHovered() != newHovered)
    {
        if (Control* const oldHovered = LiveInnerHovered())
        {
            const std::weak_ptr<int> oldHoveredLifetime = _innerHoveredLifetime;
            oldHovered->OnHoverChanged(host, false);
            if (selfLifetime.expired())
            {
                return;
            }
            SetInnerHovered(RevalidateScrollPanelChild(oldHoveredLifetime, this, oldHovered));
        }
        SetInnerHovered(RevalidateScrollPanelChild(newHoveredLifetime, this, newHovered));
        if (Control* const entered = LiveInnerHovered())
        {
            const std::weak_ptr<int> enteredLifetime = _innerHoveredLifetime;
            entered->OnHoverChanged(host, true);
            if (selfLifetime.expired())
            {
                return;
            }
            SetInnerHovered(RevalidateScrollPanelChild(enteredLifetime, this, entered));
        }
    }
}

void ScrollPanel::Paint(ControlHost& host) const
{
    if (! IsVisible())
    {
        return;
    }

    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    const auto ownerLifetime   = GetLifetimeToken();
    const D2D1_RECT_F viewport = GetViewportRect();

    D2D1_MATRIX_3X2_F oldTransform;
    dc->GetTransform(&oldTransform);
    // Clip to viewport, unless every pixel of the paint clip already lies inside it (W4.10): the clip would change nothing.
    // The children are culled against the clip narrowed to the viewport either way.
    const bool pushClip = ! PaintExtentAccess::ClipEnclosedBy(host, oldTransform, viewport);
    const PaintExtentAccess::ClipScope paintClip(host);
    if (pushClip)
        dc->PushAxisAlignedClip(viewport, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    else
        ++Detail::Work().frame.clipPushesSkipped;
    PaintExtentAccess::IntersectClip(host, oldTransform, viewport);

    auto restoreDrawingState = wil::scope_exit([dc, oldTransform, pushClip]
    {
        dc->SetTransform(oldTransform);
        if (pushClip)
            dc->PopAxisAlignedClip();
    });

    // The scroll translation, in the panel's own space (W5.3: under a scale or rotation of its render effects the offset is
    // scaled and rotated with it), by the drawn offset (W5.13, PushScrollOffset).
    RenderEffectsAccess::Pushed scrolled;
    PushScrollOffset(host, *this, false, scrolled);
    auto popScroll = wil::scope_exit([&host, &scrolled] { RenderEffectsAccess::Pop(host, scrolled); });

    // Paint children in content space
    Panel::Paint(host);

    // Restore
    popScroll.reset();
    restoreDrawingState.reset();
    if (ownerLifetime.expired() || ! PaintTreeAccess::IsCurrent(host))
        return;

    // Paint scrollbar
    if (UsesInternalScrollbar())
    {
        const D2D1_RECT_F track = GetScrollbarTrackRect();
        const D2D1_RECT_F thumb = GetScrollbarThumbRect();
        const auto visuals = ResolveScrollbarVisuals(host.GetTheme(), _scrollbarHotPart == HotPart::Track, _scrollbarHotPart == HotPart::Thumb, _dragThumb);
        PaintScrollbar(host, track, thumb, visuals);
    }
}

void ScrollPanel::PaintOverlay(ControlHost& host) const
{
    if (! IsVisible())
    {
        return;
    }

    auto* dc = host.GetDeviceContext();
    if (! dc)
    {
        return;
    }

    // In the panel's own space (W5.3), by the drawn offset as the content is (W5.13): overlay content of a child lands on the
    // child's drawn pixels.
    RenderEffectsAccess::Pushed scrolled;
    PushScrollOffset(host, *this, true, scrolled);
    const auto popScroll = wil::scope_exit([&host, &scrolled] { RenderEffectsAccess::Pop(host, scrolled); });

    Panel::PaintOverlay(host);
}

Control* ScrollPanel::HitTest(D2D1_POINT_2F point)
{
    if (! IsVisible() || ! IsEnabled())
    {
        return nullptr;
    }
    const D2D1_RECT_F bounds = GetBounds();
    if (! PointInRect(bounds, point))
    {
        return nullptr;
    }
    // ScrollPanel intercepts all events (returns this, not children)
    // to manage coordinate translation between viewport and content space.
    return this;
}

const Control* ScrollPanel::HitTest(D2D1_POINT_2F point) const
{
    return const_cast<ScrollPanel*>(this)->HitTest(point);
}

// HitTest answers this panel for every point inside it, so the host asks it for the cursor: it answers what the child its
// pointer events go to answers, with the same selection and mapping as OnMouseMove's forward sites. That lookup runs the
// children's HitTest, which an application's control may override (application code, as the host's own cursor hit test
// runs): a failure in it follows the host's hit-test policy.
WindowHostCursorKind ScrollPanel::ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept
try
{
    if (_dragThumb)
        return WindowHostCursorKind::Default;
    auto& self                       = const_cast<ScrollPanel&>(*this);
    const D2D1_POINT_2F contentPoint = ToContentSpace(pointDip);
    const Control* child             = nullptr;
    if (_innerCapturedChild)
        child = LiveInnerCaptured();
    else
    {
        child = self.FindOverlayChildAtContent(contentPoint);
        if (! child)
        {
            if ((UsesInternalScrollbar() && PointInRect(GetScrollbarTrackRect(), pointDip)) || ! PointInRect(GetViewportRect(), pointDip))
                return WindowHostCursorKind::Default;
            child = self.FindChildAtContent(contentPoint);
        }
    }
    if (! child)
        return WindowHostCursorKind::Default;
    const std::optional<D2D1_POINT_2F> local = RenderEffectsAccess::PointFor(child, contentPoint, this); // W5.3: its own point
    return local ? child->ResolveCursorKind(host, *local) : WindowHostCursorKind::Default;
}
catch (const std::bad_alloc&)
{
    Failure::FailAllocation();
}
catch (const std::exception&)
{
    Failure::FailUnexpected();
}

Control* ScrollPanel::HitTestOverlay(D2D1_POINT_2F point)
{
    if (! IsVisible() || ! IsEnabled())
    {
        return nullptr;
    }

    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    const Control* const hit              = FindOverlayChildAtContent(ToContentSpace(point));
    return ! selfLifetime.expired() && hit ? this : nullptr;
}

const Control* ScrollPanel::HitTestOverlay(D2D1_POINT_2F point) const
{
    return const_cast<ScrollPanel*>(this)->HitTestOverlay(point);
}

bool ScrollPanel::DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point)
{
    return Control::DismissOverlayOnPointerDown(host, ToContentSpace(point));
}

bool ScrollPanel::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    ArmScrollPan(host, point, rightButton);
    if (selfLifetime.expired())
        return true;
    // A contact that caught the moving content activates nothing: its press reaches no child.
    const bool caught  = _scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::PendingWithoutTap;
    const bool handled = ! caught && DispatchPress(host, point, rightButton, modifiers, 1u);
    if (selfLifetime.expired())
        return handled;
    AfterScrollPanPress(host);
    return handled || (_scrollFeel && _scrollFeel->pan.IsPending());
}

bool ScrollPanel::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    // The second press of a double-click reaches the child under the pointer as that child's double-click (a control
    // without one treats it as a press, so a second right-click opens its menu again), and the scrollbar as a press: a
    // second click on the track pages again and a second press on the thumb drags it, as on a native scrollbar.
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    ArmScrollPan(host, point, rightButton);
    if (selfLifetime.expired())
        return true;
    const bool caught  = _scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::PendingWithoutTap;
    const bool handled = ! caught && DispatchPress(host, point, rightButton, modifiers, 2u);
    if (selfLifetime.expired())
        return handled;
    AfterScrollPanPress(host);
    return handled || (_scrollFeel && _scrollFeel->pan.IsPending());
}

bool ScrollPanel::OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    // W5.7 re-review L-b: the third press stops a moving panel as the first two do.
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    ArmScrollPan(host, point, rightButton);
    if (selfLifetime.expired())
        return true;
    const bool caught  = _scrollFeel && _scrollFeel->pan.state == Detail::ScrollPan::State::PendingWithoutTap;
    const bool handled = ! caught && DispatchPress(host, point, rightButton, modifiers, 3u);
    if (selfLifetime.expired())
        return handled;
    AfterScrollPanPress(host);
    return handled || (_scrollFeel && _scrollFeel->pan.IsPending());
}

bool ScrollPanel::OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    // W5.7 re-review L-b: a middle press stops a moving panel where it is drawn (it never pans: armed as a press that
    // cannot), then acts as usual.
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    ArmScrollPan(host, point, true);
    if (selfLifetime.expired())
        return true;
    return DispatchPress(host, point, false, modifiers, 4u);
}

bool ScrollPanel::OnMouseMiddleUp(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    if ((_innerCapturedChild || _dragThumb) && ! HostCaptureCarriesGesture(host))
    {
        // The capture went away without a capture-loss callback: that gesture ended, and this release is ordinary.
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        OnCaptureLost(host);
        if (selfLifetime.expired())
            return true;
    }
    const D2D1_POINT_2F contentPoint = ToContentSpace(point);
    if (_innerCapturedChild)
    {
        // The release reaches the child that owns the forwarded gesture, as its press did. As in a host, the middle
        // release ends no gesture by itself: the gesture stays the child's until its own button is up or it releases it.
        // W5.3: in the child's own coordinates. A middle release ends no gesture, so a singular transform drops it.
        Control* const capturedChild = LiveInnerCaptured();
        const auto local             = RenderEffectsAccess::PointFor(capturedChild, contentPoint, this);
        return capturedChild && local && capturedChild->OnMouseMiddleUp(host, *local, modifiers);
    }
    if (_dragThumb)
        return false;

    const std::weak_ptr<int> queryLifetime = GetLifetimeToken();
    Control* overlayChild                  = FindOverlayChildAtContent(contentPoint);
    if (queryLifetime.expired())
        return false;
    if (overlayChild)
    {
        const auto local = RenderEffectsAccess::PointFor(overlayChild, contentPoint, this);
        return local && overlayChild->OnMouseMiddleUp(host, *local, modifiers);
    }
    if (PointInRect(GetViewportRect(), point))
    {
        Control* const child = FindChildAtContent(contentPoint);
        if (queryLifetime.expired())
            return false;
        if (child)
        {
            const auto local = RenderEffectsAccess::PointFor(child, contentPoint, this);
            return local && child->OnMouseMiddleUp(host, *local, modifiers);
        }
    }
    return false;
}

bool ScrollPanel::DispatchPress(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers, unsigned clickCount)
{
    // W5.3: every press reaches the child in its own coordinates; a singular transform on the way delivers nothing.
    const auto forward = [&](Control& child, D2D1_POINT_2F contentPoint)
    {
        const std::optional<D2D1_POINT_2F> local = RenderEffectsAccess::PointFor(&child, contentPoint, this);
        if (! local)
            return false;
        return clickCount == 4u   ? child.OnMouseMiddleDown(host, *local, modifiers)
               : clickCount == 3u ? child.OnMouseTripleClick(host, *local, rightButton, modifiers)
               : clickCount == 2u ? child.OnMouseDoubleClick(host, *local, rightButton, modifiers)
                                  : child.OnMouseDown(host, *local, rightButton, modifiers);
    };
    // A host takes no capture for a middle press: the panel forwards one as a gesture only when the child captured itself.
    const auto takesGesture = [&](Control& liveChild) noexcept
    { return clickCount != 4u ? PressStillOwnsPointer(host, rightButton) : host.GetCapturedControl() == &liveChild; };
    if ((_innerCapturedChild || _dragThumb) && ! HostCaptureCarriesGesture(host))
    {
        // The capture went away without a capture-loss callback: that gesture ended, and this press begins another.
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        OnCaptureLost(host);
        if (selfLifetime.expired())
            return true;
    }
    if (_dragThumb)
    {
        // A second button pressed while the thumb is held belongs to that drag, which ignores it.
        return false;
    }
    if (_innerCapturedChild)
    {
        // A second button pressed during a forwarded gesture reaches the child that owns the gesture, as the host's
        // capture sends it to an unscrolled control, and the gesture stays that child's until its own button is up.
        // Hit-testing it instead handed the gesture to another child, and the first never saw its release.
        Control* const capturedChild = LiveInnerCaptured();
        return capturedChild && forward(*capturedChild, ToContentSpace(point));
    }

    const D2D1_POINT_2F contentPoint       = ToContentSpace(point);
    const std::weak_ptr<int> queryLifetime = GetLifetimeToken();
    Control* overlayChild                  = FindOverlayChildAtContent(contentPoint);
    if (queryLifetime.expired())
    {
        return false;
    }
    if (overlayChild)
    {
        const std::weak_ptr<int> selfLifetime  = GetLifetimeToken();
        const std::weak_ptr<int> childLifetime = overlayChild->GetLifetimeToken();
        const bool childHandled                = forward(*overlayChild, contentPoint);
        if (selfLifetime.expired())
        {
            return childHandled;
        }
        if (childHandled)
        {
            if (Control* const liveChild = RevalidateScrollPanelChild(childLifetime, this, overlayChild); liveChild && takesGesture(*liveChild))
            {
                SetInnerCaptured(liveChild, rightButton);
                host.CaptureMouse(this);
            }
            return true;
        }
        return false;
    }

    // Scrollbars respond only to the primary button; secondary presses continue to content-space children.
    if (clickCount != 4u && ! rightButton && UsesInternalScrollbar())
    {
        const D2D1_RECT_F track = GetScrollbarTrackRect();
        if (PointInRect(track, point))
        {
            const D2D1_RECT_F thumb = GetScrollbarThumbHitRect();
            if (PointInRect(thumb, point))
            {
                _dragThumb          = true;
                _dragThumbOffsetDip = point.y - thumb.top;
                _scrollbarHotPart   = HotPart::Thumb;
                host.CaptureMouse(this);
            }
            else
            {
                const D2D1_RECT_F bounds   = GetBounds();
                const float viewportDip    = std::max(1.0f, bounds.bottom - bounds.top);
                const float pageStep       = ComputeScrollbarPageStepDip(track, ScrollbarOrientation::Vertical, viewportDip, _contentHeightDip);
                const float previousOffset = _scrollOffsetDip;
                _scrollOffsetDip += (point.y < thumb.top) ? -pageStep : pageStep;
                ClampScrollOffset();
                _scrollbarHotPart = HotPart::Track;
                if (! NotifyScrollChanged(previousOffset))
                {
                    return true;
                }
            }
            // A page step marked its scroll (NotifyScrollChanged); a thumb press changes the scrollbar alone, which UI Automation
            // does not publish: either repaint is declared (W8.3).
            const AttestedInvalidation declared(GetHost());
            RequestInvalidate();
            return true;
        }
    }

    // Dispatch to child in content space
    const D2D1_RECT_F viewport = GetViewportRect();
    if (PointInRect(viewport, point))
    {
        Control* child = FindChildAtContent(contentPoint);
        if (queryLifetime.expired())
        {
            return false;
        }
        if (child)
        {
            const std::weak_ptr<int> selfLifetime  = GetLifetimeToken();
            const std::weak_ptr<int> childLifetime = child->GetLifetimeToken();
            const bool childHandled                = forward(*child, contentPoint);
            if (selfLifetime.expired())
            {
                return childHandled;
            }
            if (childHandled)
            {
                if (Control* const liveChild = RevalidateScrollPanelChild(childLifetime, this, child); liveChild && takesGesture(*liveChild))
                {
                    SetInnerCaptured(liveChild, rightButton);
                    host.CaptureMouse(this);
                }
                return true;
            }
        }
    }

    return false;
}

bool ScrollPanel::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers)
{
    if (ContinueScrollPan(host, point))
        return true;
    if ((_innerCapturedChild || _dragThumb) && ! HostCaptureCarriesGesture(host))
    {
        // The capture went away without a capture-loss callback: the gesture ended, and this move is ordinary hover.
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        OnCaptureLost(host);
        if (selfLifetime.expired())
            return true;
    }
    if (_innerCapturedChild)
    {
        // The gesture continues to its release even when the pressed child has left the panel meanwhile.
        // W5.3: in the child's own coordinates; a singular transform on the way delivers nothing.
        if (Control* const capturedChild = LiveInnerCaptured())
            if (const auto local = RenderEffectsAccess::PointFor(capturedChild, ToContentSpace(point), this))
                capturedChild->OnMouseMove(host, *local, modifiers);
        return true;
    }

    if (_dragThumb)
    {
        const D2D1_RECT_F track = GetScrollbarTrackRect();
        const D2D1_RECT_F thumb = GetScrollbarThumbHitRect();
        const float thumbHeight = thumb.bottom - thumb.top;
        const float available   = (std::max)(0.0f, (track.bottom - track.top) - thumbHeight);
        bool scrolled           = false;
        if (available > 0.0f)
        {
            const float previousOffset = _scrollOffsetDip;
            const float thumbTop       = (std::clamp)(point.y - _dragThumbOffsetDip, track.top, track.bottom - thumbHeight);
            _scrollOffsetDip           = ((thumbTop - track.top) / available) * GetScrollableExtent();
            ClampScrollOffset();
            scrolled = _scrollOffsetDip != previousOffset;
            if (! NotifyScrollChanged(previousOffset))
            {
                return true;
            }
        }
        // A thumb that moved the content repaints what its scroll mark declared (W8.3); one that did not is undeclared, as before.
        const AttestedInvalidation declared(GetHost(), scrolled);
        RequestInvalidate();
        return true;
    }

    const D2D1_POINT_2F contentPoint       = ToContentSpace(point);
    const std::weak_ptr<int> queryLifetime = GetLifetimeToken();
    Control* overlayChild                  = FindOverlayChildAtContent(contentPoint);
    if (queryLifetime.expired())
    {
        return true;
    }
    if (overlayChild)
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        std::weak_ptr<int> overlayLifetime    = overlayChild->GetLifetimeToken();
        if (LiveInnerHovered() != overlayChild)
        {
            if (Control* const oldHovered = LiveInnerHovered())
            {
                const std::weak_ptr<int> oldHoveredLifetime = _innerHoveredLifetime;
                oldHovered->OnHoverChanged(host, false);
                if (selfLifetime.expired())
                {
                    return true;
                }
                SetInnerHovered(RevalidateScrollPanelChild(oldHoveredLifetime, this, oldHovered));
            }
            overlayChild = RevalidateScrollPanelChild(overlayLifetime, this, overlayChild);
            SetInnerHovered(overlayChild);
            if (Control* const entered = LiveInnerHovered())
            {
                const std::weak_ptr<int> enteredLifetime = _innerHoveredLifetime;
                entered->OnHoverChanged(host, true);
                if (selfLifetime.expired())
                {
                    return true;
                }
                SetInnerHovered(RevalidateScrollPanelChild(enteredLifetime, this, entered));
                overlayChild = LiveInnerHovered();
            }
        }
        if (overlayChild)
        {
            overlayLifetime = overlayChild->GetLifetimeToken();
            if (const auto local = RenderEffectsAccess::PointFor(overlayChild, contentPoint, this)) // W5.3: its own coordinates
                overlayChild->OnMouseMove(host, *local, modifiers);
            if (selfLifetime.expired())
            {
                return true;
            }
            SetInnerHovered(RevalidateScrollPanelChild(overlayLifetime, this, overlayChild));
        }
        return true;
    }

    // Update scrollbar hover
    if (UsesInternalScrollbar())
    {
        const D2D1_RECT_F track = GetScrollbarTrackRect();
        HotPart newHot          = HotPart::None;
        if (PointInRect(track, point))
        {
            const D2D1_RECT_F thumb = GetScrollbarThumbHitRect();
            newHot                  = PointInRect(thumb, point) ? HotPart::Thumb : HotPart::Track;
        }
        if (_scrollbarHotPart != newHot)
        {
            _scrollbarHotPart = newHot;
            RequestInvalidate();
        }
    }

    // Inner child hover
    const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
    UpdateInnerHover(host, point);
    if (selfLifetime.expired())
    {
        return true;
    }

    // Dispatch move to inner hovered child
    if (Control* const hoveredChild = LiveInnerHovered())
    {
        const std::weak_ptr<int> childLifetime = _innerHoveredLifetime;
        if (const auto local = RenderEffectsAccess::PointFor(hoveredChild, contentPoint, this)) // W5.3: its own coordinates
            hoveredChild->OnMouseMove(host, *local, modifiers);
        if (selfLifetime.expired())
        {
            return true;
        }
        SetInnerHovered(RevalidateScrollPanelChild(childLifetime, this, hoveredChild));
    }

    return true;
}

bool ScrollPanel::OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    if (! rightButton && FinishScrollPan(host, true))
        return true;
    if (_innerCapturedChild)
    {
        // A pressed child that left the panel during its gesture still ends it here: the release reaches no other child.
        // The release of a second button pressed during the gesture reaches the same child and leaves the gesture open.
        Control* const capturedChild          = LiveInnerCaptured();
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        const bool gestureEnds                = rightButton == _innerCaptureRightButton;
        const uint64_t captureRevision        = _innerCaptureRevision;
        ControlHost* const originalHost       = GetHost();
        // W5.3: in the child's own coordinates. When a transform on the way has become singular there is no such position: a
        // release that ends the gesture reaches the child as a capture loss instead (it cancels, activating nothing), and
        // the release of a second button is dropped.
        const auto local = RenderEffectsAccess::PointFor(capturedChild, ToContentSpace(point), this);
        if (capturedChild && ! local)
        {
            if (gestureEnds)
            {
                SetInnerCaptured(nullptr);
                capturedChild->OnCaptureLost(host);
                if (selfLifetime.expired())
                    return true;
                UpdateInnerHover(host, point);
            }
            return true;
        }
        const bool handled = capturedChild ? capturedChild->OnMouseUp(host, *local, rightButton, modifiers) : true;
        if (selfLifetime.expired() || ! gestureEnds || GetHost() != originalHost || _innerCaptureRevision != captureRevision)
            return handled;
        // Keep the forwarded owner visible during its release; a callback may have replaced the gesture.
        SetInnerCaptured(nullptr);
        UpdateInnerHover(host, point);
        return handled;
    }

    if (_dragThumb)
    {
        if (rightButton)
        {
            // The thumb drag began with the primary button and ends only with its release.
            return false;
        }
        _dragThumb = false;
        host.ReleaseMouseCapture();

        // Update scrollbar hover after drag
        const D2D1_RECT_F track = GetScrollbarTrackRect();
        if (PointInRect(track, point))
        {
            const D2D1_RECT_F thumb = GetScrollbarThumbHitRect();
            _scrollbarHotPart       = PointInRect(thumb, point) ? HotPart::Thumb : HotPart::Track;
        }
        else
        {
            _scrollbarHotPart = HotPart::None;
        }
        // The end of a thumb drag repaints the scrollbar alone: declared (W8.3).
        const AttestedInvalidation declared(GetHost());
        RequestInvalidate();
        return true;
    }

    const D2D1_POINT_2F contentPoint       = ToContentSpace(point);
    const std::weak_ptr<int> queryLifetime = GetLifetimeToken();
    Control* overlayChild                  = FindOverlayChildAtContent(contentPoint);
    if (queryLifetime.expired())
    {
        return false;
    }
    if (overlayChild)
    {
        const auto local = RenderEffectsAccess::PointFor(overlayChild, contentPoint, this); // W5.3: its own coordinates
        return local && overlayChild->OnMouseUp(host, *local, rightButton, modifiers);
    }

    // Dispatch to child
    const D2D1_RECT_F viewport = GetViewportRect();
    if (PointInRect(viewport, point))
    {
        Control* child = FindChildAtContent(contentPoint);
        if (queryLifetime.expired())
        {
            return false;
        }
        if (child)
        {
            const auto local = RenderEffectsAccess::PointFor(child, contentPoint, this); // W5.3: its own coordinates
            return local && child->OnMouseUp(host, *local, rightButton, modifiers);
        }
    }

    return false;
}

bool ScrollPanel::OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers)
{
    const D2D1_POINT_2F contentPoint       = ToContentSpace(point);
    const std::weak_ptr<int> queryLifetime = GetLifetimeToken();
    Control* overlayChild                  = FindOverlayChildAtContent(contentPoint);
    if (queryLifetime.expired())
    {
        return false;
    }
    if (overlayChild)
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        const auto local                      = RenderEffectsAccess::PointFor(overlayChild, contentPoint, this); // W5.3: its own coordinates
        const bool childHandled               = local && overlayChild->OnMouseWheel(host, *local, wheelDelta, modifiers);
        if (selfLifetime.expired())
        {
            return childHandled;
        }
        if (childHandled)
        {
            return true;
        }
    }

    const D2D1_RECT_F viewport = GetViewportRect();
    if (PointInRect(viewport, point))
    {
        Control* child = FindChildAtContent(contentPoint);
        if (queryLifetime.expired())
        {
            return false;
        }
        if (child)
        {
            const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
            const auto local                      = RenderEffectsAccess::PointFor(child, contentPoint, this); // W5.3: its own coordinates
            const bool childHandled               = local && child->OnMouseWheel(host, *local, wheelDelta, modifiers);
            if (selfLifetime.expired())
            {
                return childHandled;
            }
            if (childHandled)
            {
                return true;
            }
        }
    }

    if (! _internalScrollbarEnabled)
    {
        return false;
    }

    if (GetScrollableExtent() <= 0.0f)
    {
        return false;
    }

    // W5.7: the shared wheel (a notch springs, a fraction moves at once). At the bound nothing moves: repaint nothing and leave
    // the wheel to an enclosing scroller.
    return WheelScrollMotion(host, wheelDelta);
}

bool ScrollPanel::OnMouseLeave(ControlHost& host)
{
    if ((_innerCapturedChild || _dragThumb) && ! HostCaptureCarriesGesture(host))
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        OnCaptureLost(host);
        if (selfLifetime.expired())
            return true;
    }
    if (_innerCapturedChild)
    {
        return true;
    }

    if (Control* const hoveredChild = LiveInnerHovered())
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        hoveredChild->OnHoverChanged(host, false);
        if (selfLifetime.expired())
        {
            return true;
        }
        SetInnerHovered(nullptr);
    }
    if (_scrollbarHotPart != HotPart::None)
    {
        _scrollbarHotPart = HotPart::None;
        RequestInvalidate();
    }
    return true;
}

void ScrollPanel::OnCaptureLost(ControlHost& host)
{
    {
        // A pan whose capture ends springs back from any overscroll and does not fling.
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        static_cast<void>(FinishScrollPan(host, false));
        if (selfLifetime.expired())
            return;
    }
    const bool hadDrag           = _dragThumb || _innerCapturedChild != nullptr;
    Control* const capturedChild = LiveInnerCaptured();
    SetInnerCaptured(nullptr);
    if (capturedChild)
    {
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        capturedChild->OnCaptureLost(host);
        if (selfLifetime.expired())
        {
            return;
        }
    }

    _dragThumb          = false;
    _dragThumbOffsetDip = 0.0f;
    _scrollbarHotPart   = HotPart::None;
    if (hadDrag)
    {
        Invalidate(host);
    }
}

// ---- ScrollPanel scrolling feel (W5.7; UI_InputAndAccessibility.md, "Scrolling feel") --------------------------------

namespace
{
[[nodiscard]] uint64_t ScrollClockUs(const ControlHost& host) noexcept
{
    return host.GetAnimationTickMs() * 1'000u;
}
[[nodiscard]] MotionPolicy ScrollMotionPolicy(const ControlHost& host) noexcept
{
    return Detail::ThemeMotionPolicy(host.GetTheme());
}
} // namespace

void ScrollPanel::ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept
{
    if (! _scrollFeel)
        return;
    Detail::ScrollFeel& feel   = *_scrollFeel;
    const float previousOffset = _scrollOffsetDip;
    // The rubber band shows the content beyond its range: the offset is outside [0, extent] only then.
    _scrollOffsetDip                  = static_cast<float>(feel.vertical.Value(nowUs));
    feel.verticalDrawn                = static_cast<double>(_scrollOffsetDip);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_scrollOffsetDip != previousOffset)
    {
        {
            // A declared repaint: the scroll is marked for UI Automation as this panel's scroll scope moving (W8.3).
            const AttestedInvalidation declared(GetHost());
            RequestInvalidate();
        }
        const float extent       = GetScrollableExtent();
        const bool reportedMoved = ReportedScrollOffset(_scrollOffsetDip, extent) != ReportedScrollOffset(previousOffset, extent);
        if (! NotifyScrollChanged(previousOffset, reportedMoved) || lifetime.expired())
            return;
    }
    if (_scrollFeel && _scrollFeel->vertical.IsMoving() && GetHost() == &host)
        host.RequestAnimation(*this);
}

bool ScrollPanel::WheelScrollMotion(ControlHost& host, float wheelDelta) noexcept
{
    Detail::ScrollFeel& feel = Detail::EnsureScrollFeel(_scrollFeel);
    const D2D1_RECT_F bounds = GetBounds();
    const float viewportDip  = (std::max)(0.0f, bounds.bottom - bounds.top);
    // The step is one notch at the system's default of three lines; a notch moves the system's wheel-line count of lines.
    const double lineDip   = static_cast<double>(_scrollStepDip) / 3.0;
    const size_t pageLines = (std::max<size_t>)(1u, static_cast<size_t>(std::floor(static_cast<double>(viewportDip) / lineDip)));
    const size_t lines     = ResolveWheelScrollLineCount(pageLines);
    if (lines == 0u)
        return false;
    Detail::SyncScrollAxis(feel.vertical, feel.verticalDrawn, static_cast<double>(_scrollOffsetDip), static_cast<double>(GetScrollableExtent()), viewportDip);
    if (! feel.vertical.Wheel(
            Detail::WheelScrollDip(wheelDelta, lines, lineDip), Detail::IsFractionalWheelDelta(wheelDelta), ScrollClockUs(host), ScrollMotionPolicy(host)))
        return false;
    ApplyScrollMotion(host, ScrollClockUs(host));
    return true;
}

void ScrollPanel::ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton) noexcept
{
    const PointerDetails& details     = host.GetPointerDetails();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    const uint64_t nowUs              = ScrollClockUs(host);
    const auto sync                   = [this]() noexcept
    {
        const D2D1_RECT_F bounds = GetBounds();
        Detail::SyncScrollAxis(_scrollFeel->vertical,
                               _scrollFeel->verticalDrawn,
                               static_cast<double>(_scrollOffsetDip),
                               static_cast<double>(GetScrollableExtent()),
                               (std::max)(0.0f, bounds.bottom - bounds.top));
    };
    if (_scrollFeel && _scrollFeel->pan.IsActive())
    {
        if (ControlCaptureAccess::CaptureCarriesGestureOf(host, *this))
            return; // a pan in progress: a second button or contact changes nothing
        // The capture that carried the pan ended without telling the panel: that pan is over, and the content rests in range.
        _scrollFeel->pan.Reset();
        sync();
        _scrollFeel->vertical.Stop(nowUs);
        ApplyScrollMotion(host, nowUs);
        if (lifetime.expired())
            return;
    }
    const bool mayPan = Detail::PressMayPan(details, rightButton, true) && _internalScrollbarEnabled && GetScrollableExtent() > 0.0f &&
                        PointInRect(GetViewportRect(), point) && ! (UsesInternalScrollbar() && PointInRect(GetScrollbarTrackRect(), point));
    bool caught       = false;
    if (_scrollFeel && _scrollFeel->vertical.IsMoving())
    {
        // A press stops a moving panel where it is drawn. A contact that may pan catches it: the content holds, overscroll
        // included, a pan from there continues through the rubber band, and the press reaches no child. Any other press (the
        // mouse, the scroll bar) stops it in range and goes on as usual.
        sync();
        if (mayPan)
            _scrollFeel->vertical.BeginPan(nowUs);
        else
            _scrollFeel->vertical.Stop(nowUs);
        caught = mayPan;
        ApplyScrollMotion(host, nowUs);
        if (lifetime.expired())
            return;
    }
    if (! mayPan)
        return;
    Detail::ScrollPan& pan = Detail::EnsureScrollFeel(_scrollFeel).pan;
    pan.Reset();
    pan.state     = caught ? Detail::ScrollPan::State::PendingWithoutTap : Detail::ScrollPan::State::Pending;
    pan.pointerId = details.id;
    pan.originX = pan.lastX = point.x;
    pan.originY = pan.lastY = point.y;
}

void ScrollPanel::AfterScrollPanPress(ControlHost& host) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsPending())
        return;
    if (_dragThumb)
    {
        static_cast<void>(FinishScrollPan(host, false)); // the press took the scroll bar's thumb
        return;
    }
    if (_innerCapturedChild || host.GetCapturedControl() == this)
        return;
    // Nothing under the contact took the press: the panel holds the contact so it can pan. A press that no longer owns the
    // pointer (a child's handler let the contact go: another window took the capture, or a nested loop ate the lift) leaves
    // nothing to hold: the pending pan ends and no capture is taken.
    if (! PressStillOwnsPointer(host, false))
    {
        static_cast<void>(FinishScrollPan(host, false));
        return;
    }
    host.CaptureMouse(this);
}

bool ScrollPanel::ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsActive())
        return false;
    Detail::ScrollFeel& feel      = *_scrollFeel;
    Detail::ScrollPan& pan        = feel.pan;
    const PointerDetails& details = host.GetPointerDetails();
    if (details.device == PointerDevice::Mouse || details.id != pan.pointerId)
        return false; // another pointer: a second contact is ignored by the pan
    const D2D1_RECT_F bounds = GetBounds();
    const float viewportDip  = (std::max)(0.0f, bounds.bottom - bounds.top);
    if (pan.IsPending())
    {
        if (_dragThumb)
        {
            static_cast<void>(FinishScrollPan(host, false));
            return false;
        }
        const Detail::ScrollPanAxis axis = Detail::CrossedPanSlop(pan, point.x, point.y, false, _internalScrollbarEnabled && GetScrollableExtent() > 0.0f);
        if (axis == Detail::ScrollPanAxis::None)
            return false; // still a press of the child
        Control* const child = LiveInnerCaptured();
        // Dragging down asks for a smaller offset. A nested scroller at its bound in that direction hands the drag to this
        // panel when this panel can move that way (the drag chains outward, as the wheel does).
        const double offsetDelta = static_cast<double>(pan.originY) - static_cast<double>(point.y);
        const bool canMove       = Detail::CanScrollToward(Detail::ScrollFeelAccess::GetVerticalRoom(*this), offsetDelta);
        if (child && Detail::ControlKeepsDragAlong(*child, axis, offsetDelta, details.device, canMove))
        {
            pan.Reset(); // the child's own drag along that axis
            return false;
        }
        // The panel takes the gesture: the pressed child loses its capture (no click follows) and the content follows the
        // contact from here.
        pan.state = Detail::ScrollPan::State::Panning;
        pan.lastX = point.x;
        pan.lastY = point.y;
        Detail::SyncScrollAxis(
            feel.vertical, feel.verticalDrawn, static_cast<double>(_scrollOffsetDip), static_cast<double>(GetScrollableExtent()), viewportDip);
        feel.vertical.BeginPan(ScrollClockUs(host));
        const std::weak_ptr<int> selfLifetime = GetLifetimeToken();
        if (child)
        {
            SetInnerCaptured(nullptr);
            static_cast<void>(TryControlCallback([&] { child->OnCaptureLost(host); }));
            if (selfLifetime.expired())
                return true;
        }
        // An enclosing panel that holds the capture and forwards the gesture here keeps it: taking it from that panel would
        // read there as a gesture ended without a capture-loss callback.
        if (! HostCaptureCarriesGesture(host))
            host.CaptureMouse(this);
        return true;
    }
    const double delta = static_cast<double>(point.y) - static_cast<double>(pan.lastY);
    pan.lastX          = point.x;
    pan.lastY          = point.y;
    Detail::SyncScrollAxis(feel.vertical, feel.verticalDrawn, static_cast<double>(_scrollOffsetDip), static_cast<double>(GetScrollableExtent()), viewportDip);
    feel.vertical.PanBy(-delta, details.timeUs, ScrollMotionPolicy(host).Allows(MotionClass::Spatial));
    ApplyScrollMotion(host, ScrollClockUs(host));
    return true;
}

bool ScrollPanel::FinishScrollPan(ControlHost& host, bool lifted) noexcept
{
    if (! _scrollFeel || ! _scrollFeel->pan.IsActive())
        return false;
    Detail::ScrollFeel& feel      = *_scrollFeel;
    const PointerDetails& details = host.GetPointerDetails();
    if (lifted && (details.device == PointerDevice::Mouse || details.id != feel.pan.pointerId))
        return false;
    const Detail::ScrollPan::State state = feel.pan.state;
    feel.pan.Reset();
    if (state == Detail::ScrollPan::State::Pending)
        return false; // a press that never panned: the child's release follows as usual
    // A started pan flings; a press that caught the moving content (it reached no child) springs back from any overscroll.
    const MotionPolicy policy = ScrollMotionPolicy(host);
    feel.vertical.EndPan(lifted && details.timeUs != 0u ? details.timeUs : Detail::PointerClockNowUs(host),
                         ScrollClockUs(host),
                         policy,
                         lifted && state == Detail::ScrollPan::State::Panning,
                         policy.Allows(MotionClass::Spatial));
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (lifted && host.GetCapturedControl() == this)
        host.ReleaseMouseCapture();
    if (lifetime.expired())
        return true;
    ApplyScrollMotion(host, ScrollClockUs(host));
    return true;
}

bool ScrollPanel::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // W5.7 re-review M-b: Panel::Tick advances the scroll motion, so a subclass whose override chains to Panel::Tick keeps it.
    return Panel::Tick(host, nowTickMs);
}

// The picture's fade (W5.4; Specs/UI/UI_ControlsAndLayout.md, "The tooltip's fade"): held only while it moves.
struct TooltipLayer::Fade final
{
    Detail::MotionValue opacity{0.0f, Detail::MotionToken::CurveFade};
    // A fade out: the picture the hide took from the state (its text, its layout and place, its inspection scroll), drawn until
    // the fade lands and released then, as a hide released it before. Empty for a fade in.
    std::wstring text;
    LayoutCache picture{};
    float scrollOffsetDip = 0.0f;
    bool leaving          = false;
};

void TooltipLayer::FadeDeleter::operator()(Fade* fade) const noexcept
{
    delete fade;
}

bool TooltipLayer::FadeAnimates() const noexcept
{
    // A host that presents no frame (hidden, minimized, its presentation off, not attached) shows no fade: it lands.
    return _fadeOwner && Detail::HostMotionPolicy(*_fadeOwner).Allows(MotionClass::Fade) && ! HostPresentsNoFrame(*_fadeOwner);
}

bool TooltipLayer::KeepLeavingPicture() noexcept
{
    // An inspection's end (Escape, F1, a press outside it) is not faded: the dismissal shows what lies below at once.
    if (! _fadeOwner || _text.empty() || ! IsVisible() || IsInspecting() || ! FadeAnimates())
        return false;
    static_cast<void>(EnsureLayoutCache(*_fadeOwner)); // the layout its last paint made (a tooltip never painted: made now)
    if (Detail::EnsureMotionBlock(_fade))
        _fade->opacity = Detail::MotionValue{_pictureShown ? 1.0f : 0.0f, Detail::MotionToken::CurveFade};
    _fade->text = std::move(_text);
    _text.clear();
    _fade->picture         = std::move(_layoutCache);
    _layoutCache           = {};
    _fade->scrollOffsetDip = _scrollOffsetDip;
    _fade->leaving         = true;
    return true;
}

void TooltipLayer::FollowPicture(bool land) noexcept
{
    if (! _fadeOwner)
        return;
    const bool shown = HasTooltip();
    if (shown && _fade && _fade->leaving)
    {
        // A show while a fade out draws: the new picture replaces the kept one at once, at the opacity shown (no cross-fade).
        _fade->text    = {};
        _fade->picture = {};
        _fade->leaving = false;
    }
    const float target = shown ? 1.0f : 0.0f;
    if (! _fade && _pictureShown == shown)
        return; // at rest where the state is: a new text or place while shown is drawn at once
    const bool animates = ! land && FadeAnimates();
    if (_fade && _fade->opacity.Target() == target && animates)
        return; // already moving there
    const uint64_t nowUs = Detail::AnimationClockUs(_fadeOwner->GetAnimationTickMs());
    _pictureShown        = shown;
    if (! animates)
    {
        // Reduced motion, a host that presents no frame, an inspection's end: the picture shows or goes at once, as before.
        LandFade();
        Detail::NoteMotion(*this, nullptr, nullptr, Detail::MotionToken::CurveFade, nowUs, true, Detail::MotionFieldKind::Value);
        return;
    }
    // From the opacity shown: a block made now starts where the picture rests.
    if (Detail::EnsureMotionBlock(_fade))
        _fade->opacity = Detail::MotionValue{shown ? 0.0f : 1.0f, Detail::MotionToken::CurveFade};
    _fade->opacity.Retarget(target, nowUs, Detail::HostMotionPolicy(*_fadeOwner));
    const bool atRest = _fade->opacity.IsAtRest();
    Detail::NoteMotion(*this, &_fade->opacity, nullptr, Detail::MotionToken::CurveFade, nowUs, atRest, Detail::MotionFieldKind::Value);
    if (atRest)
        LandFade(); // a change undone at the instant it was made: nothing moves
}

void TooltipLayer::LandFade() noexcept
{
    if (! _fade)
        return;
    Detail::ForgetMotion(*this);
    _fade.reset(); // a fade out's picture (its text and its layout) goes with the block
    _pictureShown = HasTooltip();
}

bool TooltipLayer::IsFading() const noexcept
{
    return _fade != nullptr;
}

bool TooltipLayer::HasPicture() const noexcept
{
    return HasTooltip() || (_fade && _fade->leaving);
}

float TooltipLayer::PictureOpacity(const ControlHost& host) const noexcept
{
    if (! _fade)
        return HasTooltip() ? 1.0f : 0.0f;
    const float value = Detail::SampleMotionForPaint(_fade->opacity, Detail::AnimationClockUs(host.GetAnimationTickMs())).value;
    return std::clamp(value, 0.0f, 1.0f);
}

IDWriteTextLayout* TooltipLayer::LeavingLayout(size_t& textLength) const noexcept
{
    textLength = _fade && _fade->leaving ? _fade->text.size() : 0u;
    return _fade && _fade->leaving ? _fade->picture.layout.get() : nullptr;
}

D2D1_RECT_F TooltipLayer::PictureBoundsDip(const ControlHost& host) const noexcept
{
    if (_fade && _fade->leaving)
        return _fade->picture.bounds;
    if (HasTooltip())
        return ComputeBoundsDip(host);
    return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
}

D2D1_RECT_F TooltipLayer::AdvanceFade(ControlHost& host, uint64_t nowTickMs) noexcept
{
    if (! _fade)
        return D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
    // The rectangle drawn before and after this frame: the same one, as nothing but the opacity moves.
    const D2D1_RECT_F bounds = PictureBoundsDip(host);
    if (! _fade->opacity.Advance(Detail::AnimationClockUs(nowTickMs), Detail::HostMotionPolicy(host)))
        LandFade();
    return bounds;
}

bool TooltipLayer::SetTooltip(std::wstring text, const D2D1_POINT_2F& originDip)
{
    if (IsInspecting())
    {
        return false;
    }
    const bool nextVisible = ! text.empty();
    if (_text == text && TooltipPointsMatch(_originDip, originDip) && IsVisible() == nextVisible && _mode != Mode::VisibleHideScheduled)
    {
        return false;
    }

    // Placed in a control tree (a host's own layer has no host and is repainted by it), the tooltip it showed and the one it
    // shows now repaint: while it has text its extent is unbounded (Control::GetPaintOverhang), so each is a whole frame. A
    // call that only withdraws a pending hide draws nothing new and asks for no frame.
    const bool drawnChanges       = _text != text || ! TooltipPointsMatch(_originDip, originDip) || IsVisible() != nextVisible;
    ControlHost* const treeHost   = GetHost();
    const std::weak_ptr<int> life = GetLifetimeToken();
    if (drawnChanges && treeHost)
        PaintExtentAccess::AddToRegion(*treeHost, *this, false);
    if (! nextVisible)
        static_cast<void>(KeepLeavingPicture()); // the host's own layer: the hide fades the picture out
    _text      = std::move(text);
    _originDip = originDip;
    _pendingText.clear();
    _mode           = nextVisible ? Mode::VisiblePassive : Mode::Hidden;
    _deadlineTickMs = 0u;
    InvalidateLayoutCache();
    PaintExtentAccess::ExtentChanged(*this);
    SetVisible(nextVisible);
    FollowPicture();
    if (life.expired() || GetHost() != treeHost)
        return true;
    if (drawnChanges)
        RequestInvalidate();
    return true;
}

bool TooltipLayer::Inspect(std::wstring text, const D2D1_POINT_2F& originDip)
{
    // Replacing an inspection starts at the first line, even for the same value (in a control tree, a scrolled one repaints).
    const std::weak_ptr<int> life = GetLifetimeToken();
    ControlHost* const treeHost   = GetHost();
    if (IsInspecting())
        _mode = HasTooltip() ? Mode::VisiblePassive : Mode::Hidden;
    const bool shownAndScrolled = HasTooltip() && _scrollOffsetDip != 0.0f;
    const bool changed          = SetTooltip(std::move(text), originDip);
    if (life.expired() || GetHost() != treeHost)
        return false;

    _scrollOffsetDip = 0.0f;
    if (HasTooltip())
        _mode = Mode::Inspecting;
    if (shownAndScrolled && ! changed)
        RequestInvalidate();
    return ! life.expired() && GetHost() == treeHost && IsInspecting();
}

bool TooltipLayer::IsInspecting() const noexcept
{
    return _mode == Mode::Inspecting || _mode == Mode::InspectingDrag;
}

bool TooltipLayer::IsDismissGestureActive() const noexcept
{
    return _dismissGestureUpMessage != 0u;
}

void TooltipLayer::ScrollInspection(ControlHost& host, float offsetDip) noexcept
{
    static_cast<void>(EnsureLayoutCache(host));
    const float viewportHeight = (std::max)(0.0f, _layoutCache.bounds.bottom - _layoutCache.bounds.top - 2.0f * kTooltipPaddingYDip);
    const float maximum        = (std::max)(0.0f, _layoutCache.textHeightDip - viewportHeight);
    const float previous       = _scrollOffsetDip;
    _scrollOffsetDip           = std::clamp(offsetDip, 0.0f, maximum);
    // A scroll that moves nothing (at either end) asks for no frame.
    if (_scrollOffsetDip != previous)
        host.Invalidate();
}

bool TooltipLayer::HandleInspectionKey(ControlHost& host, UINT virtualKey) noexcept
{
    if (! IsInspecting())
        return false;
    static_cast<void>(EnsureLayoutCache(host));
    const float page = (std::max)(kTooltipFallbackLineHeightDip, _layoutCache.bounds.bottom - _layoutCache.bounds.top - 2.0f * kTooltipPaddingYDip);
    switch (virtualKey)
    {
        case VK_ESCAPE:
        case VK_F1:
        {
            const std::weak_ptr<int> life = GetLifetimeToken();
            ControlHost* const treeHost   = GetHost();
            static_cast<void>(Clear());
            if (! life.expired() && GetHost() == treeHost)
                host.Invalidate();
            return true;
        }
        case VK_UP: ScrollInspection(host, _scrollOffsetDip - kTooltipFallbackLineHeightDip); return true;
        case VK_DOWN: ScrollInspection(host, _scrollOffsetDip + kTooltipFallbackLineHeightDip); return true;
        case VK_PRIOR: ScrollInspection(host, _scrollOffsetDip - page); return true;
        case VK_NEXT: ScrollInspection(host, _scrollOffsetDip + page); return true;
        case VK_HOME: ScrollInspection(host, 0.0f); return true;
        case VK_END: ScrollInspection(host, (std::numeric_limits<float>::max)()); return true;
        default: return false;
    }
}

bool TooltipLayer::HandleInspectionPointer(ControlHost& host, UINT message, D2D1_POINT_2F point, float wheelDelta) noexcept
{
    if (_dismissGestureUpMessage != 0u)
    {
        if (message == WM_MOUSEMOVE || message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDBLCLK ||
            message == WM_MOUSEWHEEL)
        {
            return true;
        }
        if (message == _dismissGestureUpMessage)
        {
            _dismissGestureUpMessage = 0u;
            if (_mode == Mode::AwaitingDismissUp)
                _mode = Mode::Hidden;
            return true;
        }
        if (message == WM_LBUTTONUP || message == WM_RBUTTONUP)
            return true;
        if (message == WM_CAPTURECHANGED || message == WM_CANCELMODE)
        {
            _dismissGestureUpMessage = 0u;
            if (_mode == Mode::AwaitingDismissUp)
                _mode = Mode::Hidden;
            return true;
        }
        if (message == WM_MOUSELEAVE)
        {
            // The dismissal press owns capture until its matching release or cancellation. A leave
            // cannot complete the gesture because the eventual up must remain consumed here.
            return true;
        }
        return true;
    }
    if (! IsInspecting())
        return false;
    const auto bounds = ComputeBoundsDip(host);
    if (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_LBUTTONDBLCLK || message == WM_RBUTTONDBLCLK)
    {
        if (! PointInRect(bounds, point))
        {
            const std::weak_ptr<int> life = GetLifetimeToken();
            ControlHost* const treeHost   = GetHost();
            static_cast<void>(Clear());
            if (life.expired() || GetHost() != treeHost)
                return true;
            _mode                    = Mode::AwaitingDismissUp;
            _dismissGestureUpMessage = message == WM_RBUTTONDOWN || message == WM_RBUTTONDBLCLK ? WM_RBUTTONUP : WM_LBUTTONUP;
            host.Invalidate();
        }
        else
        {
            _mode            = (message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK) ? Mode::InspectingDrag : Mode::Inspecting;
            _inspectionDragY = point.y;
        }
    }
    else if (message == WM_MOUSEMOVE && _mode == Mode::InspectingDrag)
    {
        const float offset = _scrollOffsetDip + _inspectionDragY - point.y;
        _inspectionDragY   = point.y;
        ScrollInspection(host, offset);
    }
    else if (message == WM_LBUTTONUP || message == WM_RBUTTONUP || message == WM_CAPTURECHANGED || message == WM_CANCELMODE || message == WM_MOUSELEAVE)
    {
        _mode = Mode::Inspecting;
    }
    else if (message == WM_MOUSEWHEEL)
        ScrollInspection(host, _scrollOffsetDip - wheelDelta / static_cast<float>(WHEEL_DELTA) * 3.0f * kTooltipFallbackLineHeightDip);
    // Keep hover/click dispatch away from the underlying cell while inspecting it.
    return true;
}

bool TooltipLayer::SetTooltipDelayed(std::wstring text, const D2D1_POINT_2F& originDip, uint64_t nowTickMs, uint64_t delayMs)
{
    if (IsInspecting())
        return false;
    if (text.empty())
    {
        return Clear();
    }

    if (HasTooltip() && _text == text)
    {
        if (TooltipPointsMatch(_originDip, originDip))
        {
            return false;
        }
        // The shown tooltip moves: in a control tree it repaints where it was and where it is (see SetTooltip).
        if (ControlHost* const treeHost = GetHost())
            PaintExtentAccess::AddToRegion(*treeHost, *this, false);
        _originDip = originDip;
        InvalidateLayoutCache();
        PaintExtentAccess::ExtentChanged(*this);
        RequestInvalidate();
        return true;
    }

    const uint64_t nextShowTickMs = delayMs > (std::numeric_limits<uint64_t>::max)() - nowTickMs ? (std::numeric_limits<uint64_t>::max)() : nowTickMs + delayMs;
    if (_mode == Mode::ShowScheduled && _pendingText == text)
    {
        // A pending tooltip paints nothing, so a moved origin is only stored: it changes no pixels and no deadline, and the
        // tooltip shows at the last pointer origin.
        _pendingOriginDip = originDip;
        return false;
    }

    _pendingText      = std::move(text);
    _pendingOriginDip = originDip;
    _mode             = Mode::ShowScheduled;
    _deadlineTickMs   = nextShowTickMs;

    // A layer placed in a control tree (it has a host; the host's own layer has none and the host repaints and ticks it).
    ControlHost* const treeHost            = GetHost();
    const std::weak_ptr<int> layerLifetime = GetLifetimeToken();
    if (! _text.empty())
    {
        // The tooltip it showed goes now, before its text does: while it has text its reach is unbounded (see SetTooltip).
        if (treeHost)
            PaintExtentAccess::AddToRegion(*treeHost, *this, false);
        static_cast<void>(KeepLeavingPicture()); // the host's own layer: the shown text fades out while the next one waits
        _text.clear();
        InvalidateLayoutCache();
        PaintExtentAccess::ExtentChanged(*this);
        RequestInvalidate();
        if (layerLifetime.expired() || GetHost() != treeHost)
            return true;
    }
    if (! treeHost)
    {
        if (IsVisible())
            SetVisible(false);
        FollowPicture();
        return true;
    }
    // In a tree the layer stays visible while its show waits, painting nothing, since the host holds a hidden control's request
    // without ticking it; a hidden one is shown for it (a frame of its own bounds, which paints nothing). It then asks its host
    // for the show deadline itself, as its Tick asks for the next one.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! IsVisible())
    {
        SetVisible(true);
        if (lifetime.expired() || GetHost() != treeHost)
            return true;
    }
    if (_mode == Mode::ShowScheduled)
        treeHost->RequestAnimationAt(*this, _deadlineTickMs);
    return true;
}

bool TooltipLayer::BeginHideDelay(uint64_t nowTickMs, uint64_t delayMs) noexcept
{
    if (IsInspecting())
        return false;
    if (_mode == Mode::ShowScheduled)
    {
        _pendingText.clear();
        _mode           = HasTooltip() ? Mode::VisiblePassive : Mode::Hidden;
        _deadlineTickMs = 0u;
        // In a control tree the layer was visible only for its show (see SetTooltipDelayed): it hides again, as one outside.
        if (GetHost() && _text.empty() && IsVisible())
            SetVisible(false);
        return true;
    }

    if (_text.empty() || ! IsVisible())
    {
        return false;
    }

    const uint64_t nextHideTickMs = delayMs > (std::numeric_limits<uint64_t>::max)() - nowTickMs ? (std::numeric_limits<uint64_t>::max)() : nowTickMs + delayMs;
    if (_mode == Mode::VisibleHideScheduled && _deadlineTickMs == nextHideTickMs)
    {
        return false;
    }

    _mode           = Mode::VisibleHideScheduled;
    _deadlineTickMs = nextHideTickMs;
    // A layer in a control tree asks its host for the hide deadline itself (the host's own layer is read by its host).
    if (ControlHost* const treeHost = GetHost())
        treeHost->RequestAnimationAt(*this, _deadlineTickMs);
    return true;
}

bool TooltipLayer::CancelHideDelay() noexcept
{
    if (_mode != Mode::VisibleHideScheduled)
    {
        return false;
    }

    _mode           = HasTooltip() ? Mode::VisiblePassive : Mode::Hidden;
    _deadlineTickMs = 0u;
    return true;
}

bool TooltipLayer::Clear() noexcept
{
    const bool hadScheduledDeadline = _mode == Mode::ShowScheduled || _mode == Mode::VisibleHideScheduled;
    _dismissGestureUpMessage        = 0u;
    _scrollOffsetDip                = 0.0f;
    if (_text.empty() && _pendingText.empty() && ! IsVisible() && ! hadScheduledDeadline)
    {
        _mode           = Mode::Hidden;
        _deadlineTickMs = 0u;
        return false;
    }

    ControlHost* const treeHost   = GetHost();
    const std::weak_ptr<int> life = GetLifetimeToken();
    if (! _text.empty() && treeHost)
        PaintExtentAccess::AddToRegion(*treeHost, *this, false); // the tooltip it showed; a pending one painted nothing
    const bool inspectionEnds = IsInspecting();
    static_cast<void>(KeepLeavingPicture()); // the host's own layer: a hide fades the picture out (an inspection's end does not)
    _text.clear();
    _pendingText.clear();
    InvalidateLayoutCache();
    _mode           = Mode::Hidden;
    _deadlineTickMs = 0u;
    PaintExtentAccess::ExtentChanged(*this);
    SetVisible(false);
    FollowPicture(inspectionEnds);
    if (! life.expired() && treeHost && GetHost() == treeHost)
        RequestInvalidate();
    return true;
}

bool TooltipLayer::HasTooltip() const noexcept
{
    return ! _text.empty() && IsVisible();
}

std::wstring_view TooltipLayer::GetTooltipText() const noexcept
{
    return _text;
}

#if DXUI_ENABLE_DIAGNOSTICS
std::wstring_view TooltipLayer::DebugGetPendingTooltipText() const noexcept
{
    return _mode == Mode::ShowScheduled ? std::wstring_view{_pendingText} : std::wstring_view{};
}
#endif

std::optional<TooltipLayer::PendingDeadline> TooltipLayer::GetPendingDeadline() const noexcept
{
    if (_mode == Mode::ShowScheduled)
        return PendingDeadline{true, _deadlineTickMs};
    if (_mode == Mode::VisibleHideScheduled)
        return PendingDeadline{false, _deadlineTickMs};
    return std::nullopt;
}

// Show and hide are deadlines (W3.3): Tick does something only when one is reached and asks for no next frame, since
// nothing about a tooltip moves between them. The owning host ticks its layer at the deadline GetPendingDeadline names.
// A layer placed in a control tree instead names its deadlines to its host's frame schedule itself: SetTooltipDelayed and
// BeginHideDelay the one they set, Tick the next one.
bool TooltipLayer::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // Invalidate may run application code (an embedded view's callback) that destroys a layer placed in a tree.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ControlHost* const attachedHost   = GetHost();
    const auto armNext                = wil::scope_exit([this, &host, &lifetime]() noexcept
    {
        if (! lifetime.expired() && GetHost() == &host)
        {
            if (const auto next = GetPendingDeadline())
                host.RequestAnimationAt(*this, next->dueTickMs);
        }
    });
    if (_mode == Mode::ShowScheduled)
    {
        if (nowTickMs < _deadlineTickMs)
        {
            return false;
        }

        std::wstring text                            = std::move(_pendingText);
        const D2D1_POINT_2F originDip                = _pendingOriginDip;
        constexpr uint64_t kTooltipDisplayDurationMs = 5000u;
        const bool nextVisible                       = ! text.empty();
        const bool changed                           = _text != text || ! TooltipPointsMatch(_originDip, originDip) || IsVisible() != nextVisible;
        if (changed)
            PaintExtentAccess::AddToRegion(host, *this, false);
        _text      = std::move(text);
        _originDip = originDip;
        _pendingText.clear();
        _mode           = nextVisible ? Mode::VisibleHideScheduled : Mode::Hidden;
        _deadlineTickMs = kTooltipDisplayDurationMs > (std::numeric_limits<uint64_t>::max)() - nowTickMs ? (std::numeric_limits<uint64_t>::max)()
                                                                                                         : nowTickMs + kTooltipDisplayDurationMs;
        InvalidateLayoutCache();
        PaintExtentAccess::ExtentChanged(*this);
        SetVisible(nextVisible);
        FollowPicture(); // the host's own layer: the show fades the picture in
        if (lifetime.expired() || GetHost() != attachedHost)
            return false;
        if (changed)
        {
            Invalidate(host);
        }
        return false;
    }

    if (_mode != Mode::VisibleHideScheduled)
    {
        return false;
    }

    if (nowTickMs < _deadlineTickMs)
    {
        return false;
    }

    _mode           = Mode::VisiblePassive;
    _deadlineTickMs = 0u;
    if (Clear() && ! lifetime.expired() && GetHost() == attachedHost)
    {
        Invalidate(host);
    }
    return false;
}

void TooltipLayer::OnHostDpiChanged(ControlHost& host) noexcept
{
    Control::OnHostDpiChanged(host);
    InvalidateLayoutCache();
    LandFade(); // a fade out's picture was laid out for the old scale; the view repaints whole for the new one
}

void TooltipLayer::InvalidateLayoutCache() noexcept
{
    _layoutCache = {};
}

bool TooltipLayer::EnsureLayoutCache(const ControlHost& host) const noexcept
{
    const D2D1_RECT_F clientBounds    = host.GetClientBoundsDip();
    const FlowDirection flowDirection = host.GetRoot() ? host.GetRoot()->GetFlowDirection() : FlowDirection::LeftToRight;
    if (_text.empty() || clientBounds.right <= clientBounds.left || clientBounds.bottom <= clientBounds.top)
    {
        _layoutCache              = {};
        _layoutCache.bounds       = D2D1::RectF(_originDip.x, _originDip.y, _originDip.x, _originDip.y);
        _layoutCache.clientBounds = clientBounds;
        _layoutCache.valid        = true;
        return false;
    }

    if (_layoutCache.valid && TooltipRectsMatch(_layoutCache.clientBounds, clientBounds) && _layoutCache.flowDirection == flowDirection)
    {
        return static_cast<bool>(_layoutCache.layout);
    }

    // Keep both dimensions inside even a viewport smaller than the normal minimum size/margins.
    const float marginX           = (std::min)(kTooltipViewportMarginDip, (clientBounds.right - clientBounds.left) * 0.25f);
    const float marginY           = (std::min)(kTooltipViewportMarginDip, (clientBounds.bottom - clientBounds.top) * 0.25f);
    const float maxOuterWidthDip  = clientBounds.right - clientBounds.left - 2.0f * marginX;
    const float maxOuterHeightDip = clientBounds.bottom - clientBounds.top - 2.0f * marginY;
    const float maxInnerWidthDip  = (std::max)(1.0f, (std::min)(kTooltipMaxWidthDip, maxOuterWidthDip) - (kTooltipPaddingXDip * 2.0f));

    _layoutCache               = {};
    _layoutCache.clientBounds  = clientBounds;
    _layoutCache.flowDirection = flowDirection;
    _layoutCache.layout        = CreateTooltipTextLayout(host, _text, maxInnerWidthDip, kTooltipPreferredTextHeightDip, ResolveReadingDirection(flowDirection));

    D2D1_SIZE_F textSizeDip = D2D1::SizeF(0.0f, 0.0f);
    if (_layoutCache.layout)
    {
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(_layoutCache.layout->GetMetrics(&metrics)))
        {
            textSizeDip = D2D1::SizeF(metrics.widthIncludingTrailingWhitespace, metrics.height);
        }
    }

    if (textSizeDip.width <= 0.0f || textSizeDip.height <= 0.0f)
    {
        const float fallbackWidthDip = (std::min)(maxInnerWidthDip, static_cast<float>(_text.size()) * 7.0f);
        textSizeDip                  = D2D1::SizeF(fallbackWidthDip, kTooltipFallbackLineHeightDip);
    }

    const float widthDip =
        (std::min)((std::min)(kTooltipMaxWidthDip, maxOuterWidthDip), (std::max)(kTooltipMinWidthDip, textSizeDip.width + (kTooltipPaddingXDip * 2.0f)));
    const float heightDip      = (std::min)(maxOuterHeightDip, (std::max)(kTooltipMinHeightDip, textSizeDip.height + (kTooltipPaddingYDip * 2.0f)));
    _layoutCache.textHeightDip = textSizeDip.height;
    _scrollOffsetDip = std::clamp(_scrollOffsetDip, 0.0f, (std::max)(0.0f, textSizeDip.height - (std::max)(0.0f, heightDip - 2.0f * kTooltipPaddingYDip)));

    float left = flowDirection == FlowDirection::RightToLeft ? _originDip.x - kTooltipOffsetXDip - widthDip : _originDip.x + kTooltipOffsetXDip;
    float top  = _originDip.y + kTooltipOffsetYDip;
    if (flowDirection == FlowDirection::LeftToRight && (left + widthDip) > (clientBounds.right - marginX))
    {
        left = _originDip.x - kTooltipOffsetXDip - widthDip;
    }
    else if (flowDirection == FlowDirection::RightToLeft && left < (clientBounds.left + marginX))
    {
        left = _originDip.x + kTooltipOffsetXDip;
    }
    if ((top + heightDip) > (clientBounds.bottom - kTooltipViewportMarginDip))
    {
        top = _originDip.y - kTooltipOffsetYDip - heightDip;
    }

    const float minLeft = clientBounds.left + marginX;
    const float maxLeft = (std::max)(minLeft, clientBounds.right - marginX - widthDip);
    const float minTop  = clientBounds.top + marginY;
    const float maxTop  = (std::max)(minTop, clientBounds.bottom - marginY - heightDip);
    left                = std::clamp(left, minLeft, maxLeft);
    top                 = std::clamp(top, minTop, maxTop);

    _layoutCache.bounds = D2D1::RectF(left, top, left + widthDip, top + heightDip);
    _layoutCache.valid  = true;
    return static_cast<bool>(_layoutCache.layout);
}

D2D1_RECT_F TooltipLayer::ComputeBoundsDip(const ControlHost& host) const noexcept
{
    static_cast<void>(EnsureLayoutCache(host));
    return _layoutCache.bounds;
}

#if DXUI_ENABLE_DIAGNOSTICS
D2D1_RECT_F TooltipLayer::DebugGetBoundsDip(const ControlHost& host) const noexcept
{
    return ComputeBoundsDip(host);
}

bool TooltipLayer::DebugIsInspectionFinalGlyphVisible(const ControlHost& host) const noexcept
{
    if (! IsInspecting() || _text.empty() || ! EnsureLayoutCache(host) || ! _layoutCache.layout || _text.size() > (std::numeric_limits<UINT32>::max)())
    {
        return false;
    }

    FLOAT trailingX = 0.0f;
    FLOAT trailingY = 0.0f;
    DWRITE_HIT_TEST_METRICS lastCluster{};
    if (FAILED(_layoutCache.layout->HitTestTextPosition(static_cast<UINT32>(_text.size() - 1u), TRUE, &trailingX, &trailingY, &lastCluster)))
    {
        return false;
    }
    static_cast<void>(trailingX);
    static_cast<void>(trailingY);

    const D2D1_RECT_F bounds       = _layoutCache.bounds;
    const float paddingY           = (std::min)(kTooltipPaddingYDip, (bounds.bottom - bounds.top) * 0.25f);
    const float textViewportTop    = bounds.top + paddingY;
    const float textViewportBottom = bounds.bottom - paddingY;
    const float finalGlyphTop      = textViewportTop - _scrollOffsetDip + lastCluster.top;
    const float finalGlyphBottom   = finalGlyphTop + lastCluster.height;
    return finalGlyphTop >= textViewportTop && finalGlyphBottom <= textViewportBottom;
}
#endif

void TooltipLayer::Paint(ControlHost& host) const
{
    // A fade out draws the picture its hide kept; otherwise the state's text, as before.
    const bool leaving = _text.empty();
    if (leaving && ! (_fade && _fade->leaving))
    {
        return;
    }
    // W5.4: the picture's opacity (1 at rest), drawn as one group so the fill, border and text fade together. No layer object:
    // the device context keeps its own, as the render effects' opacity does, so a frame of the fade allocates nothing.
    const float opacity = PictureOpacity(host);
    if (! (opacity > 0.0f))
    {
        return;
    }

    const D2D1_RECT_F bounds       = leaving ? _fade->picture.bounds : ComputeBoundsDip(host);
    const TooltipVisualStyle style = ResolveTooltipVisualStyle(host.GetTheme());
    auto* dc                       = host.GetDeviceContext();
    std::optional<CountedPaintLayer> group;
    if (opacity < 1.0f && dc)
    {
        group.emplace(host,
                      *dc,
                      D2D1::LayerParameters1(D2D1::RectF(bounds.left - 1.0f, bounds.top - 1.0f, bounds.right + 1.0f, bounds.bottom + 1.0f),
                                             nullptr,
                                             D2D1_ANTIALIAS_MODE_PER_PRIMITIVE,
                                             D2D1::IdentityMatrix(),
                                             opacity,
                                             nullptr,
                                             D2D1_LAYER_OPTIONS1_NONE),
                      nullptr);
    }
    DrawRoundedRect(host, bounds, style.fill, style.border, kTooltipCornerRadiusDip);

    const float paddingX       = (std::min)(kTooltipPaddingXDip, (bounds.right - bounds.left) * 0.25f);
    const float paddingY       = (std::min)(kTooltipPaddingYDip, (bounds.bottom - bounds.top) * 0.25f);
    const D2D1_RECT_F textRect = D2D1::RectF(bounds.left + paddingX, bounds.top + paddingY, bounds.right - paddingX, bounds.bottom - paddingY);
    auto* brush                = host.GetSolidBrush(style.text);
    if (dc && brush)
    {
        IDWriteTextLayout* const layout = leaving ? _fade->picture.layout.get() : (EnsureLayoutCache(host) ? _layoutCache.layout.get() : nullptr);
        if (layout)
        {
            dc->PushAxisAlignedClip(textRect, D2D1_ANTIALIAS_MODE_ALIASED);
            // Clip to the viewport rather than the layout's measurement height: inspection must reach every line.
            dc->DrawTextLayout(D2D1::Point2F(textRect.left, textRect.top - (leaving ? _fade->scrollOffsetDip : _scrollOffsetDip)),
                               layout,
                               brush,
                               D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
            dc->PopAxisAlignedClip();
            return;
        }
    }

    DrawCenteredText(
        host, leaving ? _fade->text : _text, textRect, FontRole::Small, style.text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true);
}
} // namespace DxUi
