#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "DxUi.ControlMotion.h"
#include "DxUi.Internal.h"
#include "DxUi.ScrollMotion.h"
#include "DxUi.TextEditHistory.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <d2d1effects.h>
#include <limits>
#include <typeinfo>

#include "Support/Diagnostics.h"
#include "Support/ListExtents.h"

namespace DxUi
{
#if DXUI_ENABLE_DIAGNOSTICS
thread_local bool testComboBoxMeasurePopupItemsEveryLayout{};
#endif

namespace
{
constexpr float kComboBoxPopupPaddingDip      = 4.0f;
constexpr float kComboBoxPopupCornerRadiusDip = kPopupRoundSmallCornerRadiusDip;
constexpr size_t kComboBoxMaxVisibleItems     = 8u;

using ComboBoxPopupMaterialStyle = PopupMaterialStyle;

[[nodiscard]] const ScrollPanel* FindContainingScrollPanelRecursive(const Control* control, const Control* target, const ScrollPanel* activeScroll) noexcept
{
    if (! control || ! target)
    {
        return nullptr;
    }

    if (const auto* scroll = dynamic_cast<const ScrollPanel*>(control))
    {
        activeScroll = scroll;
    }

    if (control == target)
    {
        return activeScroll;
    }

    const size_t childCount = control->GetLogicalChildCount();
    for (size_t index = 0u; index < childCount; ++index)
    {
        if (const ScrollPanel* result = FindContainingScrollPanelRecursive(control->GetLogicalChild(index), target, activeScroll))
        {
            return result;
        }
    }

    return nullptr;
}

[[nodiscard]] const ScrollPanel* FindContainingScrollPanel(const ControlHost* host, const Control& target) noexcept
{
    return host ? FindContainingScrollPanelRecursive(host->GetRoot(), &target, nullptr) : nullptr;
}

[[nodiscard]] std::wstring NormalizeSingleLineClipboardText(std::wstring_view text)
{
    if (text.empty())
    {
        return {};
    }

    std::wstring normalized;
    normalized.reserve(text.size());
    for (wchar_t ch : text)
    {
        if (std::iswcntrl(static_cast<wint_t>(ch)) != 0)
        {
            continue;
        }

        normalized.push_back(ch);
    }

    return normalized;
}

[[nodiscard]] D2D1_RECT_F ClipTextInputRectToBounds(D2D1_RECT_F rect, const D2D1_RECT_F& bounds) noexcept
{
    rect.left   = std::clamp(rect.left, bounds.left, bounds.right);
    rect.right  = std::clamp(rect.right, rect.left, bounds.right);
    rect.top    = std::clamp(rect.top, bounds.top, bounds.bottom);
    rect.bottom = std::clamp(rect.bottom, rect.top, bounds.bottom);
    return rect;
}

// The popup's rows on the shared list primitive (W10.1): every row has the popup's item height and the scroll position is
// a whole row, the top of row _popupScrollIndex. A uniform row's top is one multiplication of its index (exact in double for
// any count a ComboBox holds), so the float that a rectangle takes from it is the one the float product gave before.
[[nodiscard]] Detail::ListExtents MakeComboPopupRows(size_t count, float itemHeightDip) noexcept
{
    return Detail::ListExtents(static_cast<uint64_t>(count), static_cast<double>(itemHeightDip));
}

// The extent of `rows` rows of the popup (its viewport or its content); defined past the count too.
[[nodiscard]] double ComboPopupRowsExtent(const Detail::ListExtents& rows, size_t rowCount) noexcept
{
    return rows.TopOf(static_cast<uint64_t>(rowCount));
}

// The rows a popup of visibleCount rows shows at a whole-row scroll position.
[[nodiscard]] Detail::ListExtents::Range ComboPopupShownRows(const Detail::ListExtents& rows, size_t scrollIndex, size_t visibleCount) noexcept
{
    return rows.ItemsIn(rows.TopOf(static_cast<uint64_t>(scrollIndex)), ComboPopupRowsExtent(rows, visibleCount));
}

// The scroll bar thumb's share of the track (the rows shown over all rows) and its position along the free track (the
// scroll offset over the scrollable extent). For uniform rows each is the float quotient of the row counts it was before.
struct ComboPopupThumbRatios
{
    float extent   = 0.0f;
    float position = 0.0f;
};
[[nodiscard]] ComboPopupThumbRatios ComputeComboPopupThumbRatios(const Detail::ListExtents& rows, size_t scrollIndex, size_t visibleCount) noexcept
{
    const double viewport   = ComboPopupRowsExtent(rows, visibleCount);
    const double total      = rows.Total();
    const double scrollable = Detail::ListAlignedScrollableExtent(rows, viewport);
    return ComboPopupThumbRatios{total > 0.0 ? static_cast<float>(viewport / total) : 0.0f,
                                 scrollable > 0.0 ? static_cast<float>(rows.TopOf(static_cast<uint64_t>(scrollIndex)) / scrollable) : 0.0f};
}

// A whole-row position clamped to the list: the last is the row whose top is the scrollable extent.
[[nodiscard]] size_t ClampComboPopupScrollIndex(const Detail::ListExtents& rows, uint64_t scrollIndex, size_t visibleCount) noexcept
{
    const double scrollable = Detail::ListAlignedScrollableExtent(rows, ComboPopupRowsExtent(rows, visibleCount));
    const double offset     = Detail::ClampListOffset(rows.TopOf(scrollIndex), scrollable);
    return static_cast<size_t>(Detail::SnapListOffset(rows, offset, Detail::ListSnap::AtOrBefore).index);
}

[[nodiscard]] float ComputeComboPopupHeightDip(size_t visibleRows, float itemHeightDip) noexcept
{
    return (kComboBoxPopupPaddingDip * 2.0f) + static_cast<float>(ComboPopupRowsExtent(MakeComboPopupRows(visibleRows, itemHeightDip), visibleRows));
}

[[nodiscard]] size_t ComputeComboPopupRowsThatFit(float availableHeightDip, float itemHeightDip) noexcept
{
    const float usableHeightDip = availableHeightDip - (kComboBoxPopupPaddingDip * 2.0f);
    if (usableHeightDip < itemHeightDip)
    {
        return 0u;
    }

    return static_cast<size_t>(std::floor(usableHeightDip / itemHeightDip));
}

[[nodiscard]] float ResolveComboBoxItemHeightDip(const ThemePalette& theme) noexcept
{
    return ResolveMenuItemHeightDip(theme);
}

// The popup's row height for a host that may be absent (the default menu row height then).
[[nodiscard]] float ResolveComboPopupRowHeightDip(float minimumDip, const ControlHost* host) noexcept
{
    return std::max(minimumDip, host ? ResolveComboBoxItemHeightDip(host->GetTheme()) : kMenuItemHeightDip);
}

[[nodiscard]] float ResolveComboBoxDropButtonWidthDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? 20.0f : 22.0f;
}

[[nodiscard]] float ResolveComboBoxLeftInsetDip(const ComboBoxVisualStyle& style, const ThemePalette& theme) noexcept
{
    if (style.showLeftFocusAccent)
    {
        return theme.density == Density::Compact ? 13.0f : 12.0f;
    }

    return theme.density == Density::Compact ? 10.0f : 8.0f;
}

[[nodiscard]] float ResolveComboBoxVerticalInsetDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? 3.0f : 4.0f;
}

[[nodiscard]] float ResolveComboBoxRightTextInsetDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? 6.0f : 8.0f;
}

[[nodiscard]] float ResolveComboBoxPopupItemLeftInsetDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? 10.0f : 12.0f;
}

[[nodiscard]] float ResolveComboBoxPopupItemRightInsetDip(const ThemePalette& theme) noexcept
{
    return theme.density == Density::Compact ? 8.0f : 10.0f;
}

[[nodiscard]] D2D1_COLOR_F WithAlpha(const D2D1_COLOR_F& color, float alpha) noexcept
{
    return D2D1::ColorF(color.r, color.g, color.b, (std::clamp)(alpha, 0.0f, 1.0f));
}

// `forceSolid`: the Solid material whatever the theme names (W5.12: the list's surface when its blur cannot be made).
[[nodiscard]] ComboBoxPopupMaterialStyle ResolveComboBoxPopupMaterialStyle(const ThemePalette& theme,
                                                                           const ComboBoxVisualStyle& style,
                                                                           bool forceSolid = false) noexcept
{
    const D2D1_COLOR_F highlightBase = ChooseContrastingTextColor(style.popupFill);
    ComboBoxPopupMaterialStyle material{
        .baseFill           = WithAlpha(style.popupFill, 0.96f),
        .glazeTop           = WithAlpha(BlendColor(style.popupFill, highlightBase, theme.dark ? 0.12f : 0.08f), theme.dark ? 0.10f : 0.08f),
        .glazeMid           = WithAlpha(BlendColor(style.popupFill, theme.windowBackground, theme.dark ? 0.32f : 0.18f), theme.dark ? 0.05f : 0.035f),
        .bottomShade        = D2D1::ColorF(0.0f, 0.0f, 0.0f, theme.dark ? 0.10f : 0.06f),
        .outerBorder        = WithAlpha(style.popupBorder, theme.dark ? 0.76f : 0.62f),
        .innerBorder        = WithAlpha(BlendColor(style.popupBorder, highlightBase, theme.dark ? 0.20f : 0.12f), theme.dark ? 0.48f : 0.42f),
        .topRim             = WithAlpha(highlightBase, theme.dark ? 0.18f : 0.14f),
        .shadowYOffsetDip   = 4.0f,
        .shadowSpreadDip    = 10.0f,
        .shadowOuterOpacity = theme.dark ? 0.24f : 0.16f,
        .shadowInnerOpacity = theme.dark ? 0.14f : 0.09f,
        .backdropOpacity    = 0.0f,
        .backdropBlurDip    = 0.0f,
    };

    // W5.12: High Contrast draws the solid themed fill, whatever material the theme names.
    switch (theme.highContrast || forceSolid ? OverlayMaterial::Solid : theme.overlayMaterial)
    {
        case OverlayMaterial::Mica:
            material.baseFill    = WithAlpha(BlendColor(style.popupFill, theme.surfaceBackground, theme.dark ? 0.22f : 0.12f), theme.dark ? 0.70f : 0.76f);
            material.glazeTop    = WithAlpha(BlendColor(style.popupFill, highlightBase, theme.dark ? 0.28f : 0.18f), theme.dark ? 0.18f : 0.14f);
            material.glazeMid    = WithAlpha(BlendColor(material.baseFill, theme.windowBackground, theme.dark ? 0.52f : 0.28f), theme.dark ? 0.12f : 0.08f);
            material.bottomShade = D2D1::ColorF(0.0f, 0.0f, 0.0f, theme.dark ? 0.15f : 0.10f);
            material.outerBorder = WithAlpha(BlendColor(style.popupBorder, highlightBase, theme.dark ? 0.10f : 0.04f), theme.dark ? 0.82f : 0.68f);
            material.innerBorder = WithAlpha(BlendColor(style.popupBorder, highlightBase, theme.dark ? 0.30f : 0.20f), theme.dark ? 0.60f : 0.52f);
            material.topRim      = WithAlpha(highlightBase, theme.dark ? 0.24f : 0.19f);
            material.shadowOuterOpacity = theme.dark ? 0.28f : 0.18f;
            material.shadowInnerOpacity = theme.dark ? 0.17f : 0.10f;
            material.backdropOpacity    = ResolveOverlayBackdropOpacity(theme);
            material.backdropBlurDip    = ResolveOverlayBackdropBlurDip(theme);
            break;
        case OverlayMaterial::MicaAlt:
            material.baseFill    = WithAlpha(BlendColor(style.popupFill, theme.headerBackground, theme.dark ? 0.28f : 0.18f), theme.dark ? 0.60f : 0.70f);
            material.glazeTop    = WithAlpha(BlendColor(material.baseFill, theme.headerHovered, theme.dark ? 0.56f : 0.34f), theme.dark ? 0.22f : 0.16f);
            material.glazeMid    = WithAlpha(BlendColor(theme.headerHovered, theme.accent, theme.dark ? 0.46f : 0.30f), theme.dark ? 0.16f : 0.10f);
            material.bottomShade = D2D1::ColorF(0.0f, 0.0f, 0.0f, theme.dark ? 0.17f : 0.10f);
            material.outerBorder = WithAlpha(BlendColor(style.popupBorder, theme.accent, theme.dark ? 0.22f : 0.12f), theme.dark ? 0.88f : 0.74f);
            material.innerBorder = WithAlpha(BlendColor(material.outerBorder, highlightBase, theme.dark ? 0.36f : 0.22f), theme.dark ? 0.66f : 0.56f);
            material.topRim      = WithAlpha(BlendColor(highlightBase, theme.accent, 0.20f), theme.dark ? 0.28f : 0.22f);
            material.shadowOuterOpacity = theme.dark ? 0.30f : 0.19f;
            material.shadowInnerOpacity = theme.dark ? 0.18f : 0.11f;
            material.backdropOpacity    = ResolveOverlayBackdropOpacity(theme);
            material.backdropBlurDip    = ResolveOverlayBackdropBlurDip(theme);
            break;
        case OverlayMaterial::Acrylic:
            material.baseFill           = WithAlpha(BlendColor(style.popupFill, theme.headerHovered, theme.dark ? 0.18f : 0.14f), theme.dark ? 0.22f : 0.28f);
            material.glazeTop           = WithAlpha(BlendColor(material.baseFill, highlightBase, theme.dark ? 0.30f : 0.18f), theme.dark ? 0.14f : 0.10f);
            material.glazeMid           = WithAlpha(BlendColor(theme.accent, theme.headerHovered, theme.dark ? 0.24f : 0.14f), theme.dark ? 0.08f : 0.06f);
            material.bottomShade        = D2D1::ColorF(0.0f, 0.0f, 0.0f, theme.dark ? 0.07f : 0.04f);
            material.outerBorder        = WithAlpha(BlendColor(style.popupBorder, theme.accent, theme.dark ? 0.28f : 0.18f), theme.dark ? 0.92f : 0.80f);
            material.innerBorder        = WithAlpha(BlendColor(material.outerBorder, highlightBase, theme.dark ? 0.38f : 0.24f), theme.dark ? 0.74f : 0.64f);
            material.topRim             = WithAlpha(BlendColor(highlightBase, theme.accent, 0.22f), theme.dark ? 0.20f : 0.16f);
            material.shadowInsetDip     = 2.0f;
            material.shadowYOffsetDip   = 4.0f;
            material.shadowSpreadDip    = 12.0f;
            material.shadowOuterOpacity = theme.dark ? 0.34f : 0.22f;
            material.shadowInnerOpacity = theme.dark ? 0.22f : 0.14f;
            material.backdropOpacity    = ResolveOverlayBackdropOpacity(theme);
            material.backdropBlurDip    = ResolveOverlayBackdropBlurDip(theme);
            break;
        case OverlayMaterial::Solid:
        default: break;
    }

    return material;
}

} // namespace

ComboBox::ComboBox() : _text(EmptySharedText())
{
    ControlModelQueryAccess::SetAccessibilityKind(*this, Detail::AccessibilityControlKind::ComboBox);
    SetFocusable(true);
}

bool ComboBox::KeepsDefaultTextInputState() const noexcept
{
    return typeid(*this) == typeid(ComboBox);
}

void ComboBox::SettlePreview(const ControlHost* host) noexcept
{
    if (! _committedText)
        return;
    // The preview the composition left is now the text: filter and select by it.
    _committedText.reset();
    SyncEditableSelectionFromText();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RebuildPopupItems(host);
    if (lifetime.expired())
        return;
    EnsurePopupSelectionVisible(host);
    RequestInvalidate();
}

const std::wstring& ComboBox::Text() const noexcept
{
    return *_text;
}

std::wstring& ComboBox::MutableText(size_t requiredUnits)
{
    // An edit commits its text: the popup filters by it again.
    _committedText.reset();
    return MutableSharedText(_text, requiredUnits);
}

const std::wstring& ComboBox::FilterText() const noexcept
{
    return _committedText ? *_committedText : *_text;
}

void ComboBox::SetVariant(ComboBoxVariant variant) noexcept
{
    _typeaheadBuffer.clear();
    // An editable box has a text pattern and a writable value (UI Automation); the measure reads neither. The popup's rows are
    // filtered again, and they size the popup (GetHitBounds, HitTestOverlay).
    AssignAccess::Assign(*this,
                         HitRevisionSite::ComboBoxRebuild,
                         _variant,
                         variant,
                         Affects::Paint | Affects::Hit | Affects::SemanticState,
                         [this, variant]() noexcept
    {
        _pendingLeadSurrogate = 0;
        const bool editable   = variant == ComboBoxVariant::Edit;
        _editable             = editable;
        if (_editable)
        {
            if (_text->empty() && _selectedIndex && _selectedIndex.value() < _items.size())
            {
                try
                {
                    if (! _items[_selectedIndex.value()].value.empty())
                        TextEditHistory::NoteUnrecordedChange(_undoHistory, _redoHistory, *_text);
                }
                catch (const std::bad_alloc&)
                {
                    Failure::FailAllocation();
                }
                _text = MakeSharedText(_items[_selectedIndex.value()].value);
                _committedText.reset();
            }
            SyncEditableSelectionFromText();
            _caretIndex = std::min(_caretIndex, _text->size());
        }
        else
        {
            _caretIndex = 0u;
        }
        InvalidateSingleLineLayoutCache();
        RebuildPopupItems();
    });
}

ComboBoxVariant ComboBox::GetVariant() const noexcept
{
    return _variant;
}

void ComboBox::SetChromeVisible(bool visible) noexcept
{
    // Paint only: the measure reserves the same chrome either way.
    Assign(_chromeVisible, visible, Affects::Paint);
}

bool ComboBox::IsChromeVisible() const noexcept
{
    return _chromeVisible;
}

void ComboBox::SetMaxVisibleItems(size_t maxItems) noexcept
{
    // The popup's rectangle (GetHitBounds, HitTestOverlay) is placed again.
    AssignAccess::Assign(
        *this, HitRevisionSite::ComboBoxLayout, _maxVisibleItemsOverride, maxItems, Affects::Paint | Affects::Hit, [this]() noexcept { ResetPopupLayout(); });
}

void ComboBox::SetNoMatchesText(std::wstring text)
{
    AssignAccess::Assign(*this,
                         HitRevisionSite::ComboBoxLayout,
                         _noMatchesText,
                         std::move(text),
                         Affects::Paint | Affects::Hit,
                         [this]() noexcept
    {
        _popupItemWidthCache.noMatchesValid = false;
        ResetPopupLayout();
    });
}

std::wstring_view ComboBox::GetNoMatchesText() const noexcept
{
    return _noMatchesText.empty() ? std::wstring_view(L"No matches") : std::wstring_view(_noMatchesText);
}

void ComboBox::SetMinimumPopupItemHeight(float heightDip) noexcept
{
    if (! std::isfinite(heightDip) || heightDip < 0.0f || heightDip > 4096.0f)
    {
        return;
    }
    AssignAccess::Assign(*this,
                         HitRevisionSite::ComboBoxLayout,
                         _minimumPopupItemHeightDip,
                         heightDip,
                         Affects::Paint | Affects::Hit,
                         [this]() noexcept
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        ResetPopupLayout();
        if (! lifetime.expired() && _open)
        {
            _hoveredPopupIndex.reset();
            _dragPopupScrollbar = false;
            EnsurePopupSelectionVisible(GetHost());
        }
    });
}

float ComboBox::GetMinimumPopupItemHeight() const noexcept
{
    return _minimumPopupItemHeightDip;
}

void ComboBox::SetEditable(bool editable) noexcept
{
    _typeaheadBuffer.clear();
    if (editable)
    {
        SetVariant(ComboBoxVariant::Edit);
    }
    else
    {
        SetVariant(_variant == ComboBoxVariant::Edit ? ComboBoxVariant::Modern : _variant);
    }

    if (! editable)
    {
        _selectionAnchorIndex.reset();
        _dragSelecting = false;
    }
    // A focused box gains or loses its caret with the mode.
    if (ControlHost* const host = GetHost(); host && HasFocus())
    {
        if (_editable)
            ResetEditableCaretBlink(*host);
        else
            CaretClockAccess::Stop(*host, *this);
    }
}

bool ComboBox::IsEditable() const noexcept
{
    return _editable;
}

void ComboBox::SetAutoOpenOnTextInput(bool autoOpen) noexcept
{
    // Read by the next typed character.
    Assign(_autoOpenOnTextInput, autoOpen, Affects::None);
}

bool ComboBox::GetAutoOpenOnTextInput() const noexcept
{
    return _autoOpenOnTextInput;
}

void ComboBox::SetItems(std::vector<Item> items)
{
    _typeaheadBuffer.clear();
    // The items give the shown text and selection UI Automation reads, and the popup's rows (GetHitBounds, HitTestOverlay); an
    // unchanged list keeps the popup as it is.
    AssignAccess::Assign(*this,
                         HitRevisionSite::ComboBoxRebuild,
                         _items,
                         std::move(items),
                         Affects::Paint | Affects::Hit | Affects::SemanticValue,
                         [this]()
    {
        _popupScrollIndex = 0u;
        // New items: their widths are measured again at the next placement of the open popup.
        _popupItemWidthCache.valid        = false;
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        RebuildPopupItems();
        if (lifetime.expired())
            return;
        if (_editable)
        {
            SyncEditableSelectionFromText();
            _caretIndex = std::min(_caretIndex, _text->size());
            _selectionAnchorIndex.reset();
            _editableHorizontalScrollDip = 0.0f;
            _dragSelecting               = false;
            InvalidateSingleLineLayoutCache();
        }
        else if (_items.empty())
        {
            _selectedIndex.reset();
        }
        else if (! _selectedIndex || _selectedIndex.value() >= _items.size())
        {
            _selectedIndex = 0u;
        }
        EnsurePopupSelectionVisible();
    });
}

std::span<const ComboBox::Item> ComboBox::GetItems() const noexcept
{
    return _items;
}

void ComboBox::SetSelectedIndex(std::optional<size_t> selectedIndex) noexcept
{
    _typeaheadBuffer.clear();
    // An index past the items selects nothing.
    const bool rejected = selectedIndex && selectedIndex.value() >= _items.size();
    if (rejected)
        selectedIndex.reset();
    Assign(_selectedIndex,
           selectedIndex,
           Affects::Paint | Affects::SemanticValue,
           [this, rejected]() noexcept
    {
        if (rejected)
            return;
        if (_editable)
        {
            _selectionAnchorIndex.reset();
            _dragSelecting = false;
        }
        EnsurePopupSelectionVisible();
    });
}

std::optional<size_t> ComboBox::GetSelectedIndex() const noexcept
{
    return _selectedIndex;
}

std::wstring_view ComboBox::GetSelectedValue() const noexcept
{
    if (! _selectedIndex || _selectedIndex.value() >= _items.size())
    {
        return {};
    }
    return _items[_selectedIndex.value()].value;
}

std::wstring_view ComboBox::GetDisplayedText() const noexcept
{
    if (_editable)
    {
        return *_text;
    }
    if (! _selectedIndex || _selectedIndex.value() >= _items.size())
    {
        return {};
    }
    return _items[_selectedIndex.value()].display;
}

void ComboBox::SetText(std::wstring text)
{
    _typeaheadBuffer.clear();
    _pendingLeadSurrogate = 0;
    const auto lifetime   = GetLifetimeToken();
    _text                 = MakeSharedText(std::move(text));
    _committedText.reset();
    _caretIndex = _text->size();
    _selectionAnchorIndex.reset();
    _undoHistory.clear();
    _redoHistory.clear();
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    // A focused editable box restarts its blink now, with the caret shown, and sleeps until the first flip.
    if (ControlHost* const caretHost = GetHost(); caretHost && _editable && HasFocus())
        ResetEditableCaretBlink(*caretHost);
    _editableHorizontalScrollDip = 0.0f;
    _dragSelecting               = false;
    InvalidateSingleLineLayoutCache();
    if (_editable)
    {
        SyncEditableSelectionFromText();
        RebuildPopupItems();
        if (lifetime.expired())
            return;
        EnsurePopupSelectionVisible();
    }
    if (_editable)
    {
        if (auto* host = GetHost(); host && host->GetFocusControl() == this)
        {
            host->SyncTextInput(this);
            if (lifetime.expired())
                return;
        }
    }
    RefreshAccessibilitySnapshot();
    if (lifetime.expired())
        return;
    RequestInvalidate();
}

void ComboBox::SetTextAndNotify(std::wstring text)
{
    const Failure::Scope outerFailureScope;
    const auto lifetime = GetLifetimeToken();
    SetText(std::move(text));
    if (lifetime.expired())
        return;
    // The callback may destroy this control; both the callable and its argument must survive that callback.
    const auto callback = _onTextChanged;
    if (callback)
    {
        // A pinned buffer: valid however the callback edits or destroys this control.
        const SharedText snapshot = _text;
        (*callback)(std::wstring_view(*snapshot));
    }
}

std::wstring_view ComboBox::GetText() const noexcept
{
    if (_editable)
    {
        return *_text;
    }

    return GetSelectedValue();
}

const SharedText& SharedTextInputAccess::Text(const ComboBox& comboBox) noexcept
{
    return comboBox._text;
}

void ComboBox::SetPlaceholder(std::wstring text)
{
    // Painted while nothing is selected or typed.
    Assign(_placeholder, std::move(text), Affects::Paint);
}

void ComboBox::SetOnTextChanged(std::function<void(std::wstring_view)> onTextChanged)
{
    ReplaceControlCallback(_onTextChanged, std::move(onTextChanged));
}

void ComboBox::SetOnSelectionChanged(std::function<void(size_t)> onSelectionChanged)
{
    ReplaceControlCallback(_onSelectionChanged, std::move(onSelectionChanged));
}

void ComboBox::SetOnSubmitted(std::function<void()> onSubmitted)
{
    ReplaceControlCallback(_onSubmitted, std::move(onSubmitted));
}

void ComboBox::SetOnPopupRequested(std::function<bool()> onPopupRequested)
{
    ReplaceControlCallback(_onPopupRequested, std::move(onPopupRequested));
}

// The ComboBox's motion (W5.4): one spring.micro progress per ComboBox::MotionField (hover, open, focus) for the field's frame:
// its fill and border, the drop button's fill and border, the split line and the left focus accent. The text, the caret, the
// selection, the chevron and the popup do not move with them. The open popup's item highlights move too, each a progress from no
// highlight (0) to the highlight (1) under spring.micro in one of kHighlightSlots slots with its item (an index into the items).
// Only a moving highlight holds a slot; a change that finds every slot busy lands the highlight nearest its landing and takes its
// slot, so the block never grows and a frame allocates nothing.
struct ComboBox::Motion final
{
    // Four highlights, as the Tree's and the Grid's row hover: a highlight fades for about 220 ms, so a pointer or a held key
    // that reaches a new row every few frames leaves the row it reached and about three rows still fading out; a faster sweep
    // lands the highlight nearest its landing (the faintest) first.
    static constexpr size_t kHighlightSlots = 4u;

    std::array<Detail::AnimatedFloat, static_cast<size_t>(MotionField::Count)> fields{};
    std::array<Detail::AnimatedFloat, kHighlightSlots> highlight{};
    std::array<size_t, kHighlightSlots> highlightItem{};
    // The popup row (its list index) a highlight was last laid on (at its start, then by each paint that draws it), which its
    // frames repaint, and whether the last paint drew it (W3.4: a highlight whose row the list scrolled away asks for no frames).
    std::array<size_t, kHighlightSlots> highlightRow{};
    std::array<bool, kHighlightSlots> highlightPainted{};

    // When the last of the moving highlights the last paint did not draw settles, in whole milliseconds of the animation clock; 0
    // for none.
    [[nodiscard]] uint64_t UnseenHighlightSettleMs() const noexcept
    {
        uint64_t settleMs = 0u;
        for (size_t slot = 0u; slot < kHighlightSlots; ++slot)
            if (! highlight[slot].IsAtRest() && ! highlightPainted[slot])
                settleMs = (std::max)(settleMs, (highlight[slot].SettleUs() + 999u) / 1'000u);
        return settleMs;
    }

    // Every field: landings, the release at rest.
    template <typename Function> decltype(auto) Apply(Function&& function)
    {
        return function(fields[0], fields[1], fields[2], highlight[0], highlight[1], highlight[2], highlight[3]);
    }
    template <typename Function> decltype(auto) Apply(Function&& function) const
    {
        return function(fields[0], fields[1], fields[2], highlight[0], highlight[1], highlight[2], highlight[3]);
    }
    // The field's frame alone: its fields advance and ask their wake through the motion core. The highlights do not (W3.4),
    // ComboBox::Tick advances them.
    template <typename Function> decltype(auto) ApplyFields(Function&& function)
    {
        return function(fields[0], fields[1], fields[2]);
    }
    template <typename Function> decltype(auto) ApplyFields(Function&& function) const
    {
        return function(fields[0], fields[1], fields[2]);
    }
    static_assert(static_cast<size_t>(MotionField::Count) == 3u && kHighlightSlots == 4u, "Apply passes three fields and four highlight slots");
};

void ComboBox::MotionDeleter::operator()(Motion* motion) const noexcept
{
    delete motion;
}

float ComboBox::MotionRestProgress(MotionField field) const noexcept
{
    return (_motionRest >> static_cast<size_t>(field)) & 1u ? 1.0f : 0.0f;
}

float ComboBox::MotionProgress(const ControlHost& host, MotionField field) const noexcept
{
    const float rest = MotionRestProgress(field);
    return _motion ? Detail::PaintedColorProgress(host.GetTheme(), _motion->fields[static_cast<size_t>(field)].Value(host), rest) : rest;
}

void ComboBox::MoveMotion(MotionField field, bool on) noexcept
{
    constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
    const auto index                    = static_cast<size_t>(field);
    const auto bit                      = static_cast<uint8_t>(1u << index);
    const bool wasOn                    = (_motionRest & bit) != 0u;
    ControlHost* const host             = GetHost();
    // While the host resets its interaction state (it detaches, replaces its root, or ResetInteractionState runs) a look of the
    // box that changes lands (the one the reset takes from it, or one a handler gives a box from inside the reset), and with it
    // every other look of that box still in flight: such a box is at rest at once.
    const bool resetting = host && ControlModelQueryAccess::IsResettingInteractionState(*host);
    // The Edit variant draws no open look.
    const bool land = resetting || Detail::ColorChangeLandsAtOnce(host, *this) || (field == MotionField::Open && _variant == ComboBoxVariant::Edit);
    _motionRest     = static_cast<uint8_t>(on ? (_motionRest | bit) : (_motionRest & ~bit));
    if (! _motion)
    {
        // No block: every field shows its target already. A change that lands needs none; the first motion allocates it,
        // the other fields at rest on their targets and this one where it was.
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
    // At a reset the other looks land first. The paint that the changed look routes shows them at rest; one whose own look was
    // already there routes it for them.
    const bool othersLanded = resetting && _motion->ApplyFields([](const auto&... fields) noexcept { return (! fields.IsAtRest() || ...); });
    if (resetting)
        _motion->ApplyFields([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    if (! Detail::MoveAnimated(*this, _motion->fields[index], on ? 1.0f : 0.0f, token, land, Affects::Paint) && othersLanded)
        RouteAffects(Affects::Paint);
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

void ComboBox::LandMotion() noexcept
{
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void ComboBox::PropagateHost(ControlHost* host) noexcept
{
    // A motion in flight lands where it goes (no host ticks it there); its block goes at the next tick on the new host.
    if (GetHost() != host && _motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Control::PropagateHost(host);
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void ComboBox::OnHidden() noexcept
{
    // A hidden box is not ticked: its hover, open and focus motion lands.
    if (_motion)
        _motion->Apply([](auto&... fields) noexcept { Detail::LandAnimated(fields...); });
    Control::OnHidden();
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void ComboBox::OnHoverChanged(ControlHost& host, bool hovered)
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    Control::OnHoverChanged(host, hovered);
    MoveMotion(MotionField::Hover, hovered);
    if (! lifetime.expired())
        TagPickerHoverAccess::InnerHoverChanged(GetParent(), *this, host);
}

ComboBoxVisualStyle ComboBox::ResolveShownStyle(const ControlHost& host, ComboBoxVariant variant, bool enabled) const noexcept
{
    const ThemePalette& theme = host.GetTheme();
    const bool keyboardFocus  = host.IsKeyboardFocusVisible();
    ComboBoxVisualStyle style = ResolveComboBoxVisualStyle(theme, variant, enabled, IsHovered(), _open, HasFocus(), HasFocus() && keyboardFocus);
    if (! _motion)
        return style;
    // The frame follows the hover, open and focus progress: each progress mixes the style resolved at its two ends, each color
    // in the space of its ends at rest (every other field at its target), and a part drawn at one end only (the Modern drop
    // button's background, its left focus accent) fades from or to its transparent form. In High Contrast none of them fades:
    // each is drawn at its target.
    const auto resolve = [&](bool hovered, bool opened, bool focused) noexcept
    { return ResolveComboBoxVisualStyle(theme, variant, enabled, hovered, opened, focused, focused && keyboardFocus); };
    const auto mix = [](const ComboBoxVisualStyle& from,
                        const ComboBoxVisualStyle& to,
                        float t,
                        const ComboBoxVisualStyle& restFrom,
                        const ComboBoxVisualStyle& restTo) noexcept
    {
        ComboBoxVisualStyle mixed = t < 0.5f ? from : to;
        const auto pair           = [&](D2D1_COLOR_F ComboBoxVisualStyle::* color, bool ComboBoxVisualStyle::* shown) noexcept
        {
            const auto end = [&](const ComboBoxVisualStyle& at) noexcept { return shown ? Detail::ShownColor(at.*color, at.*shown) : at.*color; };
            mixed.*color   = Detail::MixMotionColor(end(from), end(to), t, end(restFrom), end(restTo));
        };
        pair(&ComboBoxVisualStyle::fieldFill, nullptr);
        pair(&ComboBoxVisualStyle::fieldBorder, nullptr);
        pair(&ComboBoxVisualStyle::buttonFill, &ComboBoxVisualStyle::showButtonBackground);
        pair(&ComboBoxVisualStyle::buttonBorder, &ComboBoxVisualStyle::showButtonBackground);
        pair(&ComboBoxVisualStyle::splitStroke, nullptr);
        pair(&ComboBoxVisualStyle::focusAccent, &ComboBoxVisualStyle::showLeftFocusAccent);
        mixed.showButtonBackground = from.showButtonBackground || to.showButtonBackground;
        mixed.showLeftFocusAccent  = from.showLeftFocusAccent || to.showLeftFocusAccent;
        return mixed;
    };
    const float hoverRest = MotionRestProgress(MotionField::Hover);
    const bool focusRest  = MotionRestProgress(MotionField::Focus) >= 0.5f;
    const float focus     = Detail::ClampProgress(MotionProgress(host, MotionField::Focus));
    // Hover then open at one end of focus; then focus between its two ends.
    const auto atFocus = [&](bool focusEnd)
    {
        return Detail::ResolveMixed(
            [&](bool hovered, bool opened) noexcept { return resolve(hovered, opened, focusEnd); }, [&](bool hovered, bool opened) noexcept {
            return resolve(hovered, opened, focusRest);
        }, mix, MotionProgress(host, MotionField::Hover), hoverRest, MotionProgress(host, MotionField::Open));
    };
    ComboBoxVisualStyle frame{};
    if (focus <= 0.0f)
        frame = atFocus(false);
    else if (focus >= 1.0f)
        frame = atFocus(true);
    else
    {
        const bool hoverEnd = hoverRest >= 0.5f;
        const bool openEnd  = MotionRestProgress(MotionField::Open) >= 0.5f;
        frame               = mix(atFocus(false), atFocus(true), focus, resolve(hoverEnd, openEnd, false), resolve(hoverEnd, openEnd, true));
    }
    // Only the frame moves: the text, caret, selection and chevron colors, and the text's inset, stay the resolved style's.
    style.fieldFill            = frame.fieldFill;
    style.fieldBorder          = frame.fieldBorder;
    style.buttonFill           = frame.buttonFill;
    style.buttonBorder         = frame.buttonBorder;
    style.splitStroke          = frame.splitStroke;
    style.focusAccent          = frame.focusAccent;
    style.showButtonBackground = frame.showButtonBackground;
    style.showLeftFocusAccent  = frame.showLeftFocusAccent;
    return style;
}

void ComboBox::InvalidateFieldFrame(ControlHost& host) const noexcept
{
    // Moved to another host by the wake's application code: a whole repaint there (the field is in `host`'s terms).
    if (GetHost() != &host)
    {
        RequestInvalidate();
        return;
    }
    // What the motion moves is the field's frame, drawn inside the box's bounds and reach; the popup over it does not change.
    const D2D1_RECT_F bounds = GetBounds();
    InvalidateOverlayRect(host,
                          D2D1::RectF(bounds.left - kLibraryPaintReachDip,
                                      bounds.top - kLibraryPaintReachDip,
                                      bounds.right + kLibraryPaintReachDip,
                                      bounds.bottom + kLibraryPaintReachDip));
}

void ComboBox::InvalidateOverlayRect(ControlHost& host, D2D1_RECT_F rect) const noexcept
{
    const AttestedInvalidation reported(&host);
    if (! _open)
    {
        PaintExtentAccess::InvalidateInk(host, *this, rect);
        return;
    }
    // The open popup makes the box's painted reach unbounded (W4.10), where InvalidateInk repaints the whole view: the rectangle
    // is mapped to the view here as InvalidateInk maps an ink rectangle, and what the popup draws over it repaints inside it.
    RenderEffectsAccess::Apply(*this, false, rect);
    if (! Detail::PaintRegionsEnabled() || ! PaintExtentAccess::MapToView(host, GetParent(), false, rect))
    {
        Invalidate(host); // the box's own repaint, as before the highlight faded
        return;
    }
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    PaintExtentAccess::AddDip(host, rect);
    // The region frame, attested: the field's look and the popup's highlight are drawn, never published.
    PaintExtentAccess::RequestHoverFrame(host);
}

namespace
{
// W5.4: the popup's material blurs the view behind it (Mica, MicaAlt or Acrylic with a backdrop) as its paint resolves it
// (ResolveComboBoxPopupMaterialStyle: High Contrast and a theme without backdrop are the Solid material). Under a blurred material a
// row's repaint grows to what the pane's backdrop reads, up to the whole view under Acrylic, so the highlight lands at once there.
// A paint whose blur cannot be made shows the Solid look for that paint only; the highlight still lands then.
[[nodiscard]] bool PopupMaterialBlurs(const ThemePalette& theme) noexcept
{
    const ComboBoxPopupMaterialStyle material = ResolveComboBoxPopupMaterialStyle(theme, ComboBoxVisualStyle{});
    return material.backdropOpacity > 0.0f && material.backdropBlurDip > 0.0f;
}
} // namespace

// W5.4: a highlight change lands at once (no fade) as any state change of a box that moves nothing does (reduced motion, before
// the first paint, no host, disabled or hidden), on a closed popup or one not yet painted since it opened (nothing fades on a list
// not shown), in High Contrast (Detail::ColorsNeverMix) and in rainbow mode (the text follows its fill), where the Tree's and the Grid's row hover lands too,
// and under a blurred popup material (PopupMaterialBlurs: lifting that limit is removing its one term).
bool ComboBox::HighlightLandsAtOnce(const ControlHost& host) const noexcept
{
    const ThemePalette& theme = host.GetTheme();
    return Detail::ColorChangeLandsAtOnce(&host, *this) || ! _open || ! _popupPainted || theme.rainbowMode || PopupMaterialBlurs(theme);
}

void ComboBox::LandHighlights() noexcept
{
    if (! _motion)
        return;
    for (size_t slot = 0u; slot < Motion::kHighlightSlots; ++slot)
    {
        _motion->highlight[slot].Land();
        _motion->highlightPainted[slot] = false;
    }
    Detail::ReleaseMotionAtNextTick(*this, _motion);
}

void ComboBox::InvalidatePopupItemRow(ControlHost& host, size_t itemIndex) const noexcept
{
    if (const std::optional<size_t> row = FindPopupListIndexForItem(itemIndex))
        InvalidatePopupRow(host, row.value());
}

void ComboBox::InvalidatePopupRow(ControlHost& host, size_t popupListIndex) const noexcept
{
    if (! _open)
        return;
    // The row as the popup shows it: a row the list scrolled away repaints nothing.
    const D2D1_RECT_F rect  = GetPopupItemRect(popupListIndex, &host);
    const D2D1_RECT_F popup = GetPopupBounds();
    const D2D1_RECT_F shown = D2D1::RectF(
        (std::max)(rect.left, popup.left), (std::max)(rect.top, popup.top), (std::min)(rect.right, popup.right), (std::min)(rect.bottom, popup.bottom));
    if (shown.right > shown.left && shown.bottom > shown.top)
        InvalidateOverlayRect(host, shown);
}

void ComboBox::RequestHighlightFrames(ControlHost& host) const noexcept
{
    if (! _motion)
        return;
    bool loop             = false;
    uint64_t settleTickMs = 0u;
    for (size_t slot = 0u; slot < Motion::kHighlightSlots; ++slot)
        if (_motion->highlightPainted[slot])
            Detail::StateAnimatedMotion(loop, settleTickMs, _motion->highlight[slot]);
    if (loop || settleTickMs != 0u)
        MotionScheduleAccess::RequestMotion(host, *this, loop, settleTickMs == 0u ? 0u : (std::max)(settleTickMs, host.GetAnimationTickMs()));
}

// W5.4: the item the highlight left fades out and the item it reached fades in, each a progress under spring.micro in a slot with
// its item: the item's own slot while it moves (an item highlighted again continues from the highlight it shows, with its
// velocity), else a free one starting from the state before, else the slot nearest its landing, landed first (its row repaints
// once at its end), so the block never grows. The rows of both items repaint alone, as each frame of their fade does.
void ComboBox::MoveHighlight(ControlHost& host, std::optional<size_t> before) noexcept
{
    const std::optional<size_t> after = GetHighlightedPopupIndex();
    if (before == after || ! _open)
        return;
    UpdatePopupLayout(&host); // the rows' rectangles below are the placed popup's (a leave comes with no placement of its own)
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    std::array<std::optional<size_t>, 2u> landedItems{};
    if (HighlightLandsAtOnce(host))
    {
        LandHighlights();
        if (lifetime.expired())
            return;
        // Under the core's rule (reduced motion, hidden, disabled, before the first paint) one landing per row the change moves,
        // as each would have started; a landing by the popup's own rule (High Contrast, rainbow mode, a blurred material, a popup
        // not yet painted) is one landing for the change, as the catalog's "lands at once by rule: one landing" asks of a row
        // that never starts ("ComboBox popup item highlight in High Contrast (no fade)").
        if (Detail::StateChangeLandsAtOnce(&host, *this, MotionClass::Fade))
        {
            for (const std::optional<size_t>& changed : {before, after})
                if (changed)
                    Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        }
        else
        {
            Detail::NoteMotionLanding(*this, Detail::MotionToken::SpringMicro);
        }
        // A change that lands repaints as it did before the highlight faded: the box, and with the popup open the whole view.
        Invalidate(host);
        if (lifetime.expired() || GetHost() != &host)
            return;
        Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
        return;
    }
    else
    {
        constexpr Detail::MotionToken token = Detail::MotionToken::SpringMicro;
        const uint64_t nowUs                = Detail::AnimationClockUs(host.GetAnimationTickMs());
        const MotionPolicy policy           = Detail::HostMotionPolicy(host);
        if (Detail::EnsureMotionBlock(_motion))
        {
            // A new block: the field's frame at rest on its targets.
            for (size_t field = 0u; field < _motion->fields.size(); ++field)
                _motion->fields[field] = Detail::AnimatedFloat(MotionRestProgress(static_cast<MotionField>(field)), token);
        }
        Motion& motion  = *_motion;
        const auto fade = [&](std::optional<size_t> item, float target, std::optional<size_t>& landedItem) noexcept
        {
            if (! item)
                return;
            size_t slot = Motion::kHighlightSlots;
            for (size_t index = 0u; index < Motion::kHighlightSlots && slot == Motion::kHighlightSlots; ++index)
                if (! motion.highlight[index].IsAtRest() && motion.highlightItem[index] == *item)
                    slot = index;
            for (size_t index = 0u; index < Motion::kHighlightSlots && slot == Motion::kHighlightSlots; ++index)
                if (motion.highlight[index].IsAtRest())
                    slot = index;
            if (slot == Motion::kHighlightSlots)
            {
                slot = 0u;
                for (size_t index = 1u; index < Motion::kHighlightSlots; ++index)
                    if (motion.highlight[index].SettleUs() < motion.highlight[slot].SettleUs())
                        slot = index;
                if (motion.highlightPainted[slot])
                    landedItem = motion.highlightItem[slot];
                motion.highlight[slot].Land();
            }
            Detail::AnimatedFloat& highlight = motion.highlight[slot];
            if (highlight.IsAtRest() || motion.highlightItem[slot] != *item)
                highlight.Snap(1.0f - target);
            const std::optional<size_t> row = FindPopupListIndexForItem(*item);
            motion.highlightItem[slot]      = *item;
            motion.highlightRow[slot]       = row.value_or(0u);
            motion.highlightPainted[slot]   = row.has_value(); // taken as drawn until a paint says otherwise
            if (highlight.StartsAfter(nowUs))
                highlight.Land();
            highlight.Retarget(target, token, nowUs, policy);
            Detail::NoteMotion(*this, &highlight, &highlight, token, nowUs, highlight.IsAtRest(), Detail::MotionFieldKind::Scalar);
        };
        fade(before, 0.0f, landedItems[0]);
        fade(after, 1.0f, landedItems[1]);
        RequestHighlightFrames(host);
        if (lifetime.expired() || GetHost() != &host)
            return;
    }
    // The rows of the two items, and of a highlight landed to free its slot (each an item).
    for (const std::optional<size_t>& item : {before, after, landedItems[0], landedItems[1]})
    {
        if (! item)
            continue;
        InvalidatePopupItemRow(host, *item);
        if (lifetime.expired() || GetHost() != &host)
            return;
    }
    Detail::ReleaseMotionAtNextTick(*this, lifetime, _motion);
}

ComboBoxMotionAccess::ShownFocus ComboBoxMotionAccess::Focus(const ComboBox& comboBox, const ControlHost& host) noexcept
{
    ShownFocus focus{};
    focus.rest     = comboBox.MotionRestProgress(ComboBox::MotionField::Focus);
    focus.progress = focus.rest;
    if (! comboBox._motion)
        return focus;
    const Detail::AnimatedFloat& field = comboBox._motion->fields[static_cast<size_t>(ComboBox::MotionField::Focus)];
    // As ResolveShownStyle reads it.
    focus.progress = Detail::ClampProgress(comboBox.MotionProgress(host, ComboBox::MotionField::Focus));
    focus.moving   = field.IsAtRest() ? nullptr : &field;
    return focus;
}

void ComboBox::Paint(ControlHost& host) const
{
    _caretInkKnown = false; // known again only where this paint works the caret's ink out
    // A hover, open or focus change in flight (W5.4) draws its in-between frame colors through the host's transition brushes.
    const TransitionBrushScope transition(host,
                                          _motion && _motion->ApplyFields([](const auto&... fields) noexcept { return Detail::AnyAnimated(fields...); }),
                                          TransitionBrushScope::NotedColors{});
    const ThemePalette& theme = host.GetTheme();
    const ComboBoxVisualStyle style =
        ResolveComboBoxVisualStyle(theme, _variant, IsEnabled(), IsHovered(), _open, HasFocus(), HasFocus() && host.IsKeyboardFocusVisible());
    // The frame as shown (W5.4): the resolved style at rest, its colors in between while the hover, open or focus moves.
    const ComboBoxVisualStyle frame = _motion ? ResolveShownStyle(host, _variant, IsEnabled()) : style;
    const D2D1_RECT_F bounds        = SnapRectToPixel(host, GetBounds());
    const D2D1_COLOR_F transparent  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    if (_chromeVisible)
    {
        DrawRoundedRect(host, bounds, frame.fieldFill, frame.showOuterBorder ? frame.fieldBorder : transparent, frame.cornerRadiusDip);
    }

    const D2D1_RECT_F buttonRect = GetDropButtonRect();
    if (_chromeVisible && frame.showButtonBackground)
    {
        DrawRoundedRect(host, buttonRect, frame.buttonFill, frame.buttonBorder, std::max(3.0f, frame.cornerRadiusDip - 1.0f));
    }
    if (_chromeVisible && frame.showButtonSplit)
    {
        if (auto* dc = host.GetDeviceContext())
        {
            if (auto* brush = host.GetSolidBrush(frame.splitStroke))
            {
                const float splitX = HairlineCenterDip(host, buttonRect.left);
                dc->DrawLine(D2D1::Point2F(splitX, GetBounds().top + 3.0f), D2D1::Point2F(splitX, GetBounds().bottom - 3.0f), brush, HairlineWidthDip(host));
            }
        }
    }
    if (_chromeVisible && frame.showLeftFocusAccent)
    {
        const D2D1_RECT_F accentRect = D2D1::RectF(GetBounds().left + 3.0f, GetBounds().top + 3.0f, GetBounds().left + 6.0f, GetBounds().bottom - 3.0f);
        if (accentRect.bottom > accentRect.top) // a box too low for it shows none (Direct2D would draw it inverted)
            DrawRoundedRect(host, accentRect, frame.focusAccent, frame.focusAccent, 1.5f);
    }

    const std::wstring_view text =
        _editable
            ? (_text->empty() ? std::wstring_view(_placeholder) : std::wstring_view(Text()))
            : ((_selectedIndex && _selectedIndex.value() < _items.size()) ? std::wstring_view(_items[_selectedIndex.value()].display) : std::wstring_view(L""));
    const bool usePlaceholder    = _editable && _text->empty() && ! _placeholder.empty();
    const float leftInsetDip     = ResolveComboBoxLeftInsetDip(style, theme);
    const float verticalInsetDip = ResolveComboBoxVerticalInsetDip(theme);
    const float rightInsetDip    = ResolveComboBoxRightTextInsetDip(theme);
    const D2D1_RECT_F textRect =
        D2D1::RectF(bounds.left + leftInsetDip, bounds.top + verticalInsetDip, buttonRect.left - rightInsetDip, bounds.bottom - verticalInsetDip);
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const float editableTextWidthDip                = std::max(1.0f, textRect.right - textRect.left);
    const float editableTextHeightDip               = std::max(1.0f, textRect.bottom - textRect.top);
    float editableCaretOffsetDip                    = 0.0f;
    if (_editable && ! usePlaceholder)
    {
        editableCaretOffsetDip = EnsureEditableCaretVisible(&host, editableTextWidthDip);
        const wil::com_ptr<IDWriteTextLayout> editableLayout =
            GetOrCreateSingleLineLayout(&host, text, editableTextWidthDip + _editableHorizontalScrollDip, editableTextHeightDip, readingDirection);
        DrawSingleLineSelectionWithLayout(host,
                                          text,
                                          textRect,
                                          FontRole::Body,
                                          style.text,
                                          style.selectionFill,
                                          style.selectionText,
                                          _editableHorizontalScrollDip,
                                          GetEditableSelectionRange(),
                                          readingDirection,
                                          editableLayout.get());
    }
    else if (usePlaceholder)
    {
        DrawSingleLineTextClipped(host, text, textRect, FontRole::Body, style.placeholderText, 0.0f, readingDirection);
    }
    else
    {
        DrawCenteredText(host, text, textRect, FontRole::Body, style.text, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    if (_editable && ! usePlaceholder)
    {
        DrawTextInputUnderlineRects(host, BuildNativeCompositionUnderlineRects(host, *this, false), style.text);
        DrawTextInputUnderlineRects(host, BuildNativeCompositionUnderlineRects(host, *this, true), theme.accent);
    }

    if (_editable && HasFocus())
    {
        const float caretMaxX = std::max(textRect.left, textRect.right - 1.0f);
        const float caretX    = std::clamp(textRect.left + editableCaretOffsetDip - _editableHorizontalScrollDip, textRect.left, caretMaxX);
        const float snappedX  = SnapDipToPixel(host, caretX);
        const float topY      = SnapDipToPixel(host, textRect.top + 2.0f);
        const float bottomY   = SnapDipToPixel(host, textRect.bottom - 2.0f);
        // A 1 DIP line centred on the snapped x with flat caps; worked out while the caret is hidden too (W4.7).
        _caretInkDip   = D2D1::RectF(snappedX - 0.5f, (std::min)(topY, bottomY), snappedX + 0.5f, (std::max)(topY, bottomY));
        _caretInkKnown = true;
        if (CaretClockAccess::Shown(host, *this))
        {
            if (auto* dc = host.GetDeviceContext())
            {
                if (auto* brush = host.GetSolidBrush(style.caret))
                    dc->DrawLine(D2D1::Point2F(snappedX, topY), D2D1::Point2F(snappedX, bottomY), brush, 1.0f);
            }
        }
    }

    const D2D1_RECT_F glyphRect = D2D1::RectF(buttonRect.left, buttonRect.top + 1.0f, buttonRect.right, buttonRect.bottom + 1.0f);
    DrawChevronGlyph(host, glyphRect, ChevronDirection::Down, style.glyph);
}

void ComboBox::PaintOverlay(ControlHost& host) const
{
    if (! _open)
    {
        return;
    }

    // A frame verifier's paints write nothing of the box's own state and ask nothing.
    const bool verifierPaint = Detail::VerifierPaintDropsRequests();
    UpdatePopupLayout(&host);
    const ThemePalette& theme = host.GetTheme();
    const ComboBoxVisualStyle style =
        ResolveComboBoxVisualStyle(theme, GetVariant(), IsEnabled(), IsHovered(), true, HasFocus(), host.IsKeyboardFocusVisible());
    const D2D1_RECT_F popup                   = SnapRectToPixel(host, GetPopupBounds());
    const ComboBoxPopupMaterialStyle material = ResolveComboBoxPopupMaterialStyle(theme, style);
    if (! _popupSurfaceCache && ! verifierPaint)
    {
        try
        {
            _popupSurfaceCache.reset(new PopupSurfaceCache());
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation(sizeof(PopupSurfaceCache));
        }
    }
    // Solid draws its retained shadow passes over the view. Blurred materials blur the view's own surface behind the list in this
    // paint pass (W5.12) and use a retained shadow bitmap for clip parity.
    // When the blur cannot be made in this paint, the list is the Solid material's (rule of "Overlay backdrops").
    PopupSurfaceCache unused;
    const ComboBoxPopupMaterialStyle solidMaterial = ResolveComboBoxPopupMaterialStyle(theme, style, true);
    PaintPopupMaterialSurface(host,
                              _popupSurfaceCache ? *_popupSurfaceCache : unused,
                              nullptr,
                              popup,
                              kComboBoxPopupCornerRadiusDip,
                              material,
                              PopupShadowTarget::OverContent,
                              true,
                              &solidMaterial);
    const std::optional<size_t> highlightedPopupIndex = GetHighlightedPopupIndex();
    const bool drawScrollbar                          = HasPopupScrollbar();
    const D2D1_RECT_F popupScrollbar                  = drawScrollbar ? GetPopupScrollbarRect() : D2D1::RectF();
    const float itemHeightDip                         = std::max(_minimumPopupItemHeightDip, ResolveComboBoxItemHeightDip(theme));
    const float contentRight                   = drawScrollbar ? std::max(popup.left + kComboBoxPopupPaddingDip, popupScrollbar.left - kComboBoxPopupPaddingDip)
                                                               : (popup.right - kComboBoxPopupPaddingDip);
    const float y                              = popup.top + kComboBoxPopupPaddingDip; // the no-matches row's top: it shows only with no row
    const Detail::ListExtents rows             = MakeComboPopupRows(GetPopupItemCount(), itemHeightDip);
    const Detail::ListExtents::Range shownRows = ComboPopupShownRows(rows, _popupScrollIndex, GetPopupVisibleItemCount());
    // W5.4: an item's highlight (0 none, 1 the highlight): the highlight moving for the item while it moves toward the row's own
    // state, that state otherwise (and always under reduced motion, in High Contrast and in rainbow mode, where it lands at once).
    // A highlight in flight mixes the row's fill and its text between their looks without and with the highlight (the text turns
    // with its fill), drawn through the paint's transition brushes. This paint records the row it lays each moving highlight on
    // (its frames repaint that row) and whether it drew it, and asks the frames of a highlight it shows again (W3.4).
    const bool highlightsMove = ! Detail::ColorChangesLand(theme) && ! theme.rainbowMode && ! PopupMaterialBlurs(theme) && _motion &&
                                std::ranges::any_of(_motion->highlight, [](const Detail::AnimatedFloat& highlight) noexcept { return ! highlight.IsAtRest(); });
    bool highlightPaintedBefore = false;
    if (_motion && ! verifierPaint)
        for (bool& painted : _motion->highlightPainted)
            highlightPaintedBefore = std::exchange(painted, false) || highlightPaintedBefore;
    const TransitionBrushScope highlightTransition(host, highlightsMove, TransitionBrushScope::NotedColors{});
    const auto highlightOf = [&](size_t itemIndex, size_t popupListIndex, bool highlighted) noexcept
    {
        const float rest = highlighted ? 1.0f : 0.0f;
        if (! highlightsMove)
            return rest;
        for (size_t slot = 0u; slot < Motion::kHighlightSlots; ++slot)
        {
            const Detail::AnimatedFloat& highlight = _motion->highlight[slot];
            if (highlight.IsAtRest() || _motion->highlightItem[slot] != itemIndex || highlight.Target() != rest)
                continue;
            if (! verifierPaint)
            {
                _motion->highlightRow[slot]     = popupListIndex;
                _motion->highlightPainted[slot] = true;
            }
            return Detail::ShownValue(&host, highlight);
        }
        return rest;
    };
    for (size_t popupListIndex = static_cast<size_t>(shownRows.first); popupListIndex < static_cast<size_t>(shownRows.end); ++popupListIndex)
    {
        const std::optional<size_t> itemIndex = GetPopupItemIndexAt(popupListIndex);
        if (! itemIndex)
        {
            continue;
        }
        const D2D1_RECT_F itemRect = GetPopupItemRect(popupListIndex, &host);
        const bool highlighted     = highlightedPopupIndex && highlightedPopupIndex.value() == itemIndex.value();
        const bool selected        = _selectedIndex && _selectedIndex.value() == itemIndex.value();
        const float shown          = highlightOf(itemIndex.value(), popupListIndex, highlighted);
        D2D1_COLOR_F fill          = highlighted ? style.popupActiveFill : style.popupSelectedFill;
        D2D1_COLOR_F text          = highlighted ? style.popupActiveText : (selected ? style.popupSelectedText : style.popupText);
        bool drawFill              = highlighted || selected;
        if (shown != (highlighted ? 1.0f : 0.0f))
        {
            // In between: from the row's look without the highlight (the selected fill, or no fill) to the highlight.
            fill = Detail::MixMotionColor(selected ? style.popupSelectedFill : Detail::ShownColor(style.popupActiveFill, false), style.popupActiveFill, shown);
            text = Detail::MixMotionColor(selected ? style.popupSelectedText : style.popupText, style.popupActiveText, shown);
            drawFill = fill.a > 0.0f;
        }
        if (drawFill)
        {
            const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(itemRect, 4.0f, 4.0f);
            if (auto* dc = host.GetDeviceContext())
            {
                if (auto* brush = host.GetSolidBrush(fill))
                {
                    dc->FillRoundedRectangle(&rounded, brush);
                }
            }
        }
        DrawCenteredText(host,
                         _items[itemIndex.value()].display,
                         GetPopupItemTextRect(popupListIndex, &host),
                         FontRole::Body,
                         text,
                         DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    if (_editable && GetPopupItemCount() == 0u && ! _items.empty())
    {
        const D2D1_RECT_F emptyRect = D2D1::RectF(popup.left + kComboBoxPopupPaddingDip, y, contentRight, y + itemHeightDip);
        DrawCenteredText(
            host, GetNoMatchesText(), emptyRect, FontRole::Small, style.popupEmptyText, DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }

    if (drawScrollbar)
    {
        if (auto* dc = host.GetDeviceContext())
        {
            if (auto* brush = host.GetSolidBrush(style.popupScrollbarTrack))
            {
                dc->FillRectangle(popupScrollbar, brush);
            }
            const D2D1_ROUNDED_RECT thumb = D2D1::RoundedRect(GetPopupScrollbarThumbRect(), 4.0f, 4.0f);
            if (auto* brush = host.GetSolidBrush(_dragPopupScrollbar ? style.popupScrollbarThumbHot : style.popupScrollbarThumb))
            {
                dc->FillRoundedRectangle(&thumb, brush);
            }
        }
    }
    if (verifierPaint)
        return;
    _popupPainted = true;
    // A moving highlight shown again (its row scrolled back into the list) asks for the frames it went without.
    if (! highlightPaintedBefore && _motion && std::ranges::any_of(_motion->highlightPainted, [](bool painted) noexcept { return painted; }))
        RequestHighlightFrames(host);
    // A moving highlight this paint does not draw (its row scrolled out of the list) asks no frames (W3.4) but one tick at its
    // settle, which lands it unseen so that the block goes.
    const uint64_t unseenSettleMs = _motion ? _motion->UnseenHighlightSettleMs() : 0u;
    if (unseenSettleMs != 0u)
        MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
}

bool ComboBox::OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    _typeaheadBuffer.clear();
    _pendingLeadSurrogate           = 0;
    ControlHost* const originalHost = GetHost();
    if (rightButton)
    {
        ResetSingleLineSelectionClickSequence(_selectionClickSequence);
        return OnContextMenu(host, false, point);
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_open)
    {
        UpdatePopupLayout(&host);
    }
    const bool onDropButton = PointInRect(GetDropButtonRect(), point);
    if (_editable && ! _open && ! onDropButton && ! ModifiersContainShift(modifiers) &&
        ShouldPromoteSingleLineClickToSelectAll(host, _selectionClickSequence, point))
    {
        ResetSingleLineSelectionClickSequence(_selectionClickSequence);
        SelectAllEditableText();
        _dragSelecting             = false;
        const D2D1_RECT_F textRect = GetEditableTextRect();
        EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
        ResetEditableCaretBlink(host);
        host.SyncTextInput(this);
        Invalidate(host);
        return true;
    }

    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    if (_open)
    {
        if (PointInRect(GetBounds(), point))
        {
            if (_editable && ! onDropButton)
            {
                const D2D1_RECT_F textRect = GetEditableTextRect();
                const size_t hitIndex      = HitTestCaretIndexDip(
                    &host, Text(), FontRole::Body, textRect, _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
                if (ModifiersContainShift(modifiers))
                {
                    SetEditableCaretIndex(hitIndex, true);
                }
                else
                {
                    _selectionAnchorIndex = hitIndex;
                    _caretIndex           = hitIndex;
                }
                _dragSelecting = true;
                EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
                ResetEditableCaretBlink(host);
            }
            ClosePopup();
            if (! lifetime.expired())
                Invalidate(host);
            return true;
        }

        if (HasPopupScrollbar() && PointInRect(GetPopupScrollbarRect(), point))
        {
            const D2D1_RECT_F thumb = GetPopupScrollbarThumbHitRect();
            if (PointInRect(thumb, point))
            {
                _dragPopupScrollbar          = true;
                _popupScrollbarDragOffsetDip = point.y - thumb.top;
            }
            else
            {
                const float itemHeightDip      = std::max(_minimumPopupItemHeightDip, ResolveComboBoxItemHeightDip(host.GetTheme()));
                const Detail::ListExtents rows = MakeComboPopupRows(GetPopupItemCount(), itemHeightDip);
                const float viewportDip        = static_cast<float>(ComboPopupRowsExtent(rows, GetPopupVisibleItemCount()));
                const float totalContentDip    = static_cast<float>(rows.Total());
                const float pageStepDip = ComputeScrollbarPageStepDip(GetPopupScrollbarRect(), ScrollbarOrientation::Vertical, viewportDip, totalContentDip);
                // The page in whole rows: the row boundary nearest the page step (a row is at least the compact menu row high).
                const uint64_t pageRows = Detail::SnapListOffset(rows, static_cast<double>(pageStepDip), Detail::ListSnap::Nearest).index;
                const int pageItems     = static_cast<int>(std::clamp<uint64_t>(pageRows, 1u, static_cast<uint64_t>((std::numeric_limits<int>::max)())));
                ScrollPopupBy(point.y < thumb.top ? -pageItems : pageItems, &host);
            }
        }
        else if (const std::optional<size_t> hitIndex = HitTestPopupItem(point))
        {
            CommitSelection(host, hitIndex.value(), true);
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
        }
        else
        {
            ClosePopup();
            if (lifetime.expired())
                return true;
        }
    }
    else
    {
        if (_editable && ! onDropButton)
        {
            const D2D1_RECT_F textRect = GetEditableTextRect();
            const size_t hitIndex =
                HitTestCaretIndexDip(&host, Text(), FontRole::Body, textRect, _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
            if (ModifiersContainShift(modifiers))
            {
                SetEditableCaretIndex(hitIndex, true);
            }
            else
            {
                _selectionAnchorIndex = hitIndex;
                _caretIndex           = hitIndex;
            }
            _dragSelecting = true;
            EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
            ResetEditableCaretBlink(host);
        }
        else if (! _items.empty())
        {
            static_cast<void>(RequestPopup(host));
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
        }
    }

    if (_editable)
    {
        host.SyncTextInput(this);
    }
    Invalidate(host);
    return true;
}

bool ComboBox::OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers)
{
    // A second right-click within the double-click time is another press: the context menu opens again.
    if (rightButton)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }

    const bool onDropButton = PointInRect(GetDropButtonRect(), point);
    if (! _editable || _open || onDropButton)
    {
        return OnMouseDown(host, point, rightButton, modifiers);
    }

    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    const D2D1_RECT_F textRect = GetEditableTextRect();
    const size_t hitIndex =
        HitTestCaretIndexDip(&host, Text(), FontRole::Body, textRect, _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
    SelectEditableWordAt(hitIndex);
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    ArmSingleLineSelectionClickSequence(_selectionClickSequence, point);
    _dragSelecting = false;
    EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
    ResetEditableCaretBlink(host);
    host.SyncTextInput(this);
    Invalidate(host);
    return true;
}

bool ComboBox::OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT /*modifiers*/)
{
    if (_dragPopupScrollbar)
    {
        UpdatePopupLayout(&host);
        DragPopupScrollbarThumb(point);
        _hoveredPopupIndex.reset();
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        LandHighlights(); // a drag scrolls the list: the whole view repaints, nothing fades
        if (! lifetime.expired())
            Invalidate(host);
        return true;
    }

    if (_editable && _dragSelecting && ! _open)
    {
        const D2D1_RECT_F textRect = GetEditableTextRect();
        const size_t hitIndex =
            HitTestCaretIndexDip(&host, Text(), FontRole::Body, textRect, _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
        SetEditableCaretIndex(hitIndex, true);
        EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
        ResetEditableCaretBlink(host);
        host.SyncTextInput(this);
        Invalidate(host);
        return true;
    }

    if (! _open)
    {
        return false;
    }

    UpdatePopupLayout(&host);
    const std::optional<size_t> hoveredPopupIndex           = HitTestPopupItem(point);
    const std::optional<size_t> highlightedPopupIndexBefore = GetHighlightedPopupIndex();
    _hoveredPopupIndex                                      = hoveredPopupIndex;
    // W5.4: the highlight fades from row to row; the two rows repaint alone.
    MoveHighlight(host, highlightedPopupIndexBefore);
    return true;
}

size_t ComboBox::DebugGetFadingPopupHighlightCount() const noexcept
{
    if (! _motion)
        return 0u;
    return static_cast<size_t>(
        std::ranges::count_if(_motion->highlight, [](const Detail::AnimatedFloat& highlight) noexcept { return ! highlight.IsAtRest(); }));
}

std::optional<float> ComboBox::DebugGetPopupHighlightProgress(size_t itemIndex) const noexcept
{
    if (_motion)
        for (size_t slot = 0u; slot < Motion::kHighlightSlots; ++slot)
            if (! _motion->highlight[slot].IsAtRest() && _motion->highlightItem[slot] == itemIndex)
                return Detail::ShownValue(GetHost(), _motion->highlight[slot]);
    return std::nullopt;
}

std::optional<size_t> ComboBox::DebugGetHoveredPopupIndex() const noexcept
{
    return GetHighlightedPopupIndex();
}

D2D1_RECT_F ComboBox::DebugGetPopupBounds() const noexcept
{
    return _popupBounds;
}

D2D1_RECT_F ComboBox::DebugGetPopupItemRect(size_t popupListIndex, const ControlHost* host) const noexcept
{
    // A test may ask between events: place the popup for `host` first, as paint does.
    if (_open)
    {
        UpdatePopupLayout(host);
    }
    return GetPopupItemRect(popupListIndex, host);
}

D2D1_RECT_F ComboBox::DebugGetPopupItemTextRect(size_t popupListIndex, const ControlHost* host) const noexcept
{
    if (_open)
    {
        UpdatePopupLayout(host);
    }
    return GetPopupItemTextRect(popupListIndex, host);
}

D2D1_RECT_F ComboBox::DebugGetEditableTextRect() const noexcept
{
    return GetEditableTextRect();
}

bool ComboBox::DebugIsCaretVisible() const noexcept
{
    const ControlHost* const host = GetHost();
    return ! host || CaretClockAccess::Shown(*host, *this);
}

bool ComboBox::DebugGetEditablePaintState(const ControlHost& host, ComboBoxDebugEditablePaintState& out) const noexcept
{
    if (! _editable)
    {
        out = {};
        return false;
    }

    out                                = {};
    out.textRect                       = SnapRectToPixel(host, GetEditableTextRect());
    out.compositionUnderlineRects      = BuildNativeCompositionUnderlineRects(host, *this, false);
    out.conversionTargetUnderlineRects = BuildNativeCompositionUnderlineRects(host, *this, true);
    out.horizontalScrollDip            = _editableHorizontalScrollDip;
    return true;
}

size_t ComboBox::HitTestEditableCaretIndex(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    if (! _editable)
    {
        return 0u;
    }

    return HitTestCaretIndexDip(
        &host, Text(), FontRole::Body, GetEditableTextRect(), _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
}

bool ComboBox::OnMouseUp(ControlHost& host, D2D1_POINT_2F /*point*/, bool rightButton, UINT /*modifiers*/)
{
    if (rightButton)
    {
        return false;
    }

    const bool wasDragging       = _dragPopupScrollbar;
    const bool wasSelecting      = _dragSelecting;
    _dragPopupScrollbar          = false;
    _dragSelecting               = false;
    _popupScrollbarDragOffsetDip = 0.0f;
    if (wasDragging || wasSelecting)
    {
        Invalidate(host);
    }
    return wasDragging || wasSelecting;
}

void ComboBox::OnCaptureLost(ControlHost& host)
{
    const bool wasDragging       = _dragPopupScrollbar;
    const bool wasSelecting      = _dragSelecting;
    _dragPopupScrollbar          = false;
    _dragSelecting               = false;
    _popupScrollbarDragOffsetDip = 0.0f;
    if (wasDragging || wasSelecting)
    {
        Invalidate(host);
    }
}

bool ComboBox::OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT /*modifiers*/)
{
    if (_open)
    {
        UpdatePopupLayout(&host);
    }
    if (! _open || ! PointInRect(GetHitBounds(), point))
    {
        return false;
    }

    // W5.7: a notch scrolls the user's wheel lines in items (one screen at a time: the items the list shows). The list's
    // position stays a whole item (left to W10.1); a precision touchpad's fractions move an item as soon as they add up to
    // one item's share of a notch (W5.7 review point 14).
    const size_t lines  = ResolveWheelScrollLineCount((std::max<size_t>)(1u, GetPopupVisibleItemCount()));
    const int64_t items = Detail::TakeWheelLines(_popupWheelRemainder, wheelDelta, lines);
    if (items != 0)
    {
        ScrollPopupBy(static_cast<int>(items), &host);
        Invalidate(host);
    }
    return true;
}

bool ComboBox::OnMouseLeave(ControlHost& host)
{
    if (_hoveredPopupIndex)
    {
        const std::optional<size_t> highlightedPopupIndexBefore = GetHighlightedPopupIndex();
        _hoveredPopupIndex.reset();
        // W5.4: the highlight fades back to the keyboard's row; the two rows repaint alone.
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        MoveHighlight(host, highlightedPopupIndexBefore);
        if (lifetime.expired())
            return true;
    }
    return _open;
}

bool ComboBox::OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    if (_editable && ! KeyKeepsPendingSurrogate(virtualKey))
        _pendingLeadSurrogate = 0;
    ControlHost* const originalHost = GetHost();
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (virtualKey == VK_ESCAPE && _open)
    {
        ClosePopup();
        if (! lifetime.expired())
            Invalidate(host);
        return true;
    }

    if (_editable)
    {
        const auto textRect             = GetEditableTextRect();
        const auto refreshEditableCaret = [this, &host, &textRect]() noexcept
        {
            ResetEditableCaretBlink(host);
            EnsureEditableCaretVisible(&host, std::max(1.0f, textRect.right - textRect.left));
            Invalidate(host);
        };

        // AltGr arrives as Ctrl+Alt and types a character: Ctrl with Alt is never an editing shortcut.
        if (ModifiersContainCtrl(modifiers) && ! ModifiersContainAlt(modifiers))
        {
            if (virtualKey == 'Z' && ! ModifiersContainShift(modifiers))
            {
                if (TryUndoEditableEdit())
                {
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                return false;
            }
            if (virtualKey == 'Y' && ! ModifiersContainShift(modifiers))
            {
                if (TryRedoEditableEdit())
                {
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                return false;
            }
            if (virtualKey == 'A')
            {
                SelectAllEditableText();
                refreshEditableCaret();
                return true;
            }
            if (virtualKey == 'C')
            {
                return OnCopy(host);
            }
            if (virtualKey == VK_INSERT)
            {
                return OnCopy(host);
            }
            if (virtualKey == 'X')
            {
                if (OnCopy(host))
                {
                    RecordUndoStateForEditableEdit();
                    static_cast<void>(DeleteEditableSelection());
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                return false;
            }
            if (virtualKey == 'V')
            {
                const auto clipboardText = host.ReadTextFromClipboard();
                if (clipboardText)
                {
                    const std::wstring normalizedClipboardText = NormalizeSingleLineClipboardText(clipboardText.value());
                    const bool willMutate                      = HasEditableSelection() || ! normalizedClipboardText.empty();
                    if (willMutate)
                    {
                        RecordUndoStateForEditableEdit();
                        static_cast<void>(DeleteEditableSelection());
                        MutableText(_text->size() + normalizedClipboardText.size()).insert(_caretIndex, normalizedClipboardText);
                        _caretIndex += normalizedClipboardText.size();
                        _selectionAnchorIndex.reset();
                        RefreshEditableTextAfterMutation(host);
                    }
                    return true;
                }
            }
            if (virtualKey == VK_BACK)
            {
                if (HasEditableSelection())
                {
                    RecordUndoStateForEditableEdit();
                    static_cast<void>(DeleteEditableSelection());
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                const size_t eraseFrom = FindPreviousWordBoundary(Text(), _caretIndex);
                if (eraseFrom < _caretIndex)
                {
                    RecordUndoStateForEditableEdit();
                    MutableText(_text->size()).erase(eraseFrom, _caretIndex - eraseFrom);
                    _caretIndex = eraseFrom;
                    _selectionAnchorIndex.reset();
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                return true;
            }
            if (virtualKey == VK_DELETE)
            {
                if (HasEditableSelection())
                {
                    RecordUndoStateForEditableEdit();
                    static_cast<void>(DeleteEditableSelection());
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                const size_t eraseTo = FindNextWordBoundary(Text(), _caretIndex);
                if (eraseTo > _caretIndex)
                {
                    RecordUndoStateForEditableEdit();
                    MutableText(_text->size()).erase(_caretIndex, eraseTo - _caretIndex);
                    _selectionAnchorIndex.reset();
                    RefreshEditableTextAfterMutation(host);
                    return true;
                }
                return true;
            }
        }

        if (virtualKey == VK_INSERT && ModifiersContainShift(modifiers))
        {
            const auto clipboardText = host.ReadTextFromClipboard();
            if (clipboardText)
            {
                const std::wstring normalizedClipboardText = NormalizeSingleLineClipboardText(clipboardText.value());
                const bool willMutate                      = HasEditableSelection() || ! normalizedClipboardText.empty();
                if (willMutate)
                {
                    RecordUndoStateForEditableEdit();
                    static_cast<void>(DeleteEditableSelection());
                    MutableText(_text->size() + normalizedClipboardText.size()).insert(_caretIndex, normalizedClipboardText);
                    _caretIndex += normalizedClipboardText.size();
                    _selectionAnchorIndex.reset();
                    RefreshEditableTextAfterMutation(host);
                }
                return true;
            }
        }
        if (virtualKey == VK_DELETE && ModifiersContainShift(modifiers))
        {
            if (OnCopy(host))
            {
                RecordUndoStateForEditableEdit();
                static_cast<void>(DeleteEditableSelection());
                RefreshEditableTextAfterMutation(host);
                return true;
            }
            return false;
        }

        if (virtualKey == VK_LEFT)
        {
            const bool extendSelection = ModifiersContainShift(modifiers);
            if (ModifiersContainCtrl(modifiers))
            {
                SetEditableCaretIndex(FindPreviousWordBoundary(Text(), _caretIndex), extendSelection);
                refreshEditableCaret();
                return true;
            }
            if (! extendSelection && HasEditableSelection())
            {
                _caretIndex = GetEditableSelectionRange().value().first;
                _selectionAnchorIndex.reset();
                refreshEditableCaret();
                return true;
            }
            if (_caretIndex > 0u)
            {
                SetEditableCaretIndex(StepToPreviousTextElement(Text(), _caretIndex), extendSelection);
                refreshEditableCaret();
            }
            return true;
        }
        if (virtualKey == VK_RIGHT)
        {
            const bool extendSelection = ModifiersContainShift(modifiers);
            if (ModifiersContainCtrl(modifiers))
            {
                SetEditableCaretIndex(FindNextWordBoundary(Text(), _caretIndex), extendSelection);
                refreshEditableCaret();
                return true;
            }
            if (! extendSelection && HasEditableSelection())
            {
                _caretIndex = GetEditableSelectionRange().value().second;
                _selectionAnchorIndex.reset();
                refreshEditableCaret();
                return true;
            }
            SetEditableCaretIndex(StepToNextTextElement(Text(), _caretIndex), extendSelection);
            refreshEditableCaret();
            return true;
        }
        if (virtualKey == VK_HOME)
        {
            SetEditableCaretIndex(0u, ModifiersContainShift(modifiers));
            refreshEditableCaret();
            return true;
        }
        if (virtualKey == VK_END)
        {
            SetEditableCaretIndex(_text->size(), ModifiersContainShift(modifiers));
            refreshEditableCaret();
            return true;
        }
        if (virtualKey == VK_BACK)
        {
            if (HasEditableSelection())
            {
                RecordUndoStateForEditableEdit();
                static_cast<void>(DeleteEditableSelection());
                RefreshEditableTextAfterMutation(host);
                return true;
            }
            if (_caretIndex > 0u && ! _text->empty())
            {
                const auto range = GetTextElementDeletionRange(Text(), _caretIndex, true);
                RecordUndoStateForEditableEdit();
                MutableText(_text->size()).erase(range.first, range.last - range.first);
                _caretIndex = range.first;
                _selectionAnchorIndex.reset();
                RefreshEditableTextAfterMutation(host);
            }
            return true;
        }
        if (virtualKey == VK_DELETE)
        {
            if (HasEditableSelection())
            {
                RecordUndoStateForEditableEdit();
                static_cast<void>(DeleteEditableSelection());
                RefreshEditableTextAfterMutation(host);
                return true;
            }
            if (_caretIndex < _text->size())
            {
                const auto range = GetTextElementDeletionRange(Text(), _caretIndex, false);
                RecordUndoStateForEditableEdit();
                MutableText(_text->size()).erase(range.first, range.last - range.first);
                _caretIndex = range.first;
                _selectionAnchorIndex.reset();
                RefreshEditableTextAfterMutation(host);
            }
            return true;
        }
    }

    if (_items.empty() && ! _editable)
    {
        return false;
    }

    if (_open)
    {
        UpdatePopupLayout(&host);
    }

    // F4, Space and Enter with Alt held are the system's or the application's (Alt+F4 closes the window, Alt+Space opens the
    // window menu): never a toggle of the list. Alt+Down and Alt+Up stay the box's.
    if (! ModifiersContainAlt(modifiers) && (virtualKey == VK_F4 || (! _editable && (virtualKey == VK_SPACE || virtualKey == VK_RETURN))) && ! _items.empty())
    {
        if (_open)
        {
            ClosePopup();
            if (lifetime.expired())
                return true;
        }
        else
        {
            static_cast<void>(RequestPopup(host));
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
        }
        Invalidate(host);
        return true;
    }
    if (ModifiersContainAlt(modifiers) && virtualKey == VK_DOWN && ! _items.empty())
    {
        if (! _open)
        {
            static_cast<void>(RequestPopup(host));
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            Invalidate(host);
        }
        return true;
    }
    if (ModifiersContainAlt(modifiers) && virtualKey == VK_UP && _open)
    {
        ClosePopup();
        if (! lifetime.expired())
            Invalidate(host);
        return true;
    }

    const auto resolvePopupAnchor = [this]() noexcept -> std::optional<size_t>
    {
        if (_open)
        {
            if (const std::optional<size_t> highlightedPopupIndex = GetHighlightedPopupIndex())
            {
                if (const std::optional<size_t> highlightedPopupListIndex = FindPopupListIndexForItem(highlightedPopupIndex.value()))
                {
                    return highlightedPopupListIndex;
                }
            }
        }
        if (_selectedIndex)
        {
            return FindPopupListIndexForItem(_selectedIndex.value());
        }
        return std::nullopt;
    };
    // Page Up and Page Down move by the rows the popup shows, at least one, clamped to the list.
    const auto pagePopupListIndex = [this, &host](size_t popupListIndex, bool forward) noexcept -> size_t
    {
        const Detail::ListExtents rows = MakeComboPopupRows(GetPopupItemCount(), ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, &host));
        return static_cast<size_t>(Detail::ListPageTarget(rows, popupListIndex, ComboPopupRowsExtent(rows, GetPopupVisibleItemCount()), forward));
    };
    const auto commitPopupListIndex = [this, &host, &lifetime, originalHost](size_t popupListIndex) -> bool
    {
        if (const std::optional<size_t> itemIndex = GetPopupItemIndexAt(popupListIndex))
        {
            const std::optional<size_t> highlightedBefore = GetHighlightedPopupIndex();
            CommitSelection(host, itemIndex.value(), false);
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            if (_open)
            {
                _activePopupIndex = itemIndex.value();
                _hoveredPopupIndex.reset();
                EnsurePopupSelectionVisible(&host);
                // W5.4: the highlight fades from row to row (the selection, and the box with it, repaints whole below).
                MoveHighlight(host, highlightedBefore);
                if (lifetime.expired() || GetHost() != originalHost)
                {
                    return true;
                }
            }
            Invalidate(host);
            return true;
        }
        return false;
    };

    if (virtualKey == VK_DOWN)
    {
        if (_items.empty())
        {
            return false;
        }

        if (_editable && ! _open)
        {
            static_cast<void>(RequestPopup(host));
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            Invalidate(host);
            return true;
        }

        const size_t popupItemCount = GetPopupItemCount();
        if (popupItemCount == 0u)
        {
            return _editable && _open;
        }

        const std::optional<size_t> currentPopupListIndex = resolvePopupAnchor();
        const size_t nextPopupListIndex                   = currentPopupListIndex ? std::min(currentPopupListIndex.value() + 1u, popupItemCount - 1u) : 0u;
        return commitPopupListIndex(nextPopupListIndex);
    }
    if (virtualKey == VK_UP)
    {
        if (_items.empty())
        {
            return false;
        }

        if (_editable && ! _open)
        {
            static_cast<void>(RequestPopup(host));
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            Invalidate(host);
            return true;
        }

        const size_t popupItemCount = GetPopupItemCount();
        if (popupItemCount == 0u)
        {
            return _editable && _open;
        }

        const std::optional<size_t> currentPopupListIndex = resolvePopupAnchor();
        const size_t nextPopupListIndex = (! currentPopupListIndex || currentPopupListIndex.value() == 0u) ? 0u : (currentPopupListIndex.value() - 1u);
        return commitPopupListIndex(nextPopupListIndex);
    }
    if (virtualKey == VK_PRIOR && ! _items.empty())
    {
        const size_t popupItemCount = GetPopupItemCount();
        if (popupItemCount == 0u)
        {
            return _editable && _open;
        }

        return commitPopupListIndex(pagePopupListIndex(resolvePopupAnchor().value_or(0u), false));
    }
    if (virtualKey == VK_NEXT && ! _items.empty())
    {
        const size_t popupItemCount = GetPopupItemCount();
        if (popupItemCount == 0u)
        {
            return _editable && _open;
        }

        return commitPopupListIndex(pagePopupListIndex(resolvePopupAnchor().value_or(0u), true));
    }
    if ((virtualKey == VK_HOME || virtualKey == VK_END) && ! _editable && ! _items.empty())
    {
        const size_t popupItemCount = GetPopupItemCount();
        if (popupItemCount == 0u)
        {
            return false;
        }

        const size_t popupListIndex = virtualKey == VK_HOME ? 0u : (popupItemCount - 1u);
        return commitPopupListIndex(popupListIndex);
    }
    if (virtualKey == VK_RETURN && _editable)
    {
        if (_open && GetHighlightedPopupIndex())
        {
            CommitSelection(host, GetHighlightedPopupIndex().value(), true);
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            Invalidate(host);
            return true;
        }
        if (_onSubmitted)
        {
            const auto onSubmitted = _onSubmitted;
            (*onSubmitted)();
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            Invalidate(host);
            return true;
        }
        return false;
    }
    return false;
}

bool ComboBox::OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip)
{
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    if (! FocusControlAndSurvive(host, *this))
    {
        return true;
    }
    if (_editable)
    {
        host.SyncTextInput(this);
        ResetEditableCaretBlink(host);
    }
    Invalidate(host);
    return Control::OnContextMenu(host, keyboardInvocation, pointDip);
}

bool ComboBox::OnChar(ControlHost& host, wchar_t ch, UINT modifiers)
{
    const Failure::Scope outerFailureScope;
    ControlHost* const originalHost = GetHost();
    // Alt alone makes the system's characters (menu access keys, Alt+Space); AltGr arrives as Ctrl+Alt and types.
    if (ModifiersContainAlt(modifiers) && ! ModifiersContainCtrl(modifiers))
    {
        if (_editable)
            _pendingLeadSurrogate = 0;
        return false;
    }
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! _editable)
    {
        if (ch < 0x20u || _items.empty())
        {
            return false;
        }

        const uint64_t nowTickMs = ::GetTickCount64();
        if ((nowTickMs - _lastTypeaheadTickMs) > kTypeaheadResetMs)
        {
            _typeaheadBuffer.clear();
        }
        _lastTypeaheadTickMs = nowTickMs;
        _typeaheadBuffer.push_back(ch);

        if (const std::optional<size_t> matchIndex = FindTypeaheadMatch(_typeaheadBuffer))
        {
            const std::optional<size_t> highlightedBefore = GetHighlightedPopupIndex();
            CommitSelection(host, matchIndex.value(), false);
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            if (_open)
            {
                _activePopupIndex = matchIndex.value();
                _hoveredPopupIndex.reset();
                EnsurePopupSelectionVisible(&host);
                MoveHighlight(host, highlightedBefore); // W5.4: the highlight fades from row to row
                if (lifetime.expired() || GetHost() != originalHost)
                {
                    return true;
                }
            }
            Invalidate(host);
            return true;
        }

        _typeaheadBuffer.assign(1u, ch);
        if (const std::optional<size_t> matchIndex = FindTypeaheadMatch(_typeaheadBuffer))
        {
            const std::optional<size_t> highlightedBefore = GetHighlightedPopupIndex();
            CommitSelection(host, matchIndex.value(), false);
            if (lifetime.expired() || GetHost() != originalHost)
            {
                return true;
            }
            if (_open)
            {
                _activePopupIndex = matchIndex.value();
                _hoveredPopupIndex.reset();
                EnsurePopupSelectionVisible(&host);
                MoveHighlight(host, highlightedBefore); // W5.4: the highlight fades from row to row
                if (lifetime.expired() || GetHost() != originalHost)
                {
                    return true;
                }
            }
            Invalidate(host);
            return true;
        }

        return false;
    }

    if (IsUtf16LeadSurrogate(ch))
    {
        _pendingLeadSurrogate = ch;
        return true;
    }
    const wchar_t lead = std::exchange(_pendingLeadSurrogate, wchar_t{});
    if (IsUtf16TrailSurrogate(ch) && ! lead)
        return true;
    if (ch == L'\r')
    {
        return true;
    }
    if (std::iswcntrl(static_cast<wint_t>(ch)) != 0)
    {
        return false;
    }

    RecordUndoStateForEditableEdit();
    static_cast<void>(DeleteEditableSelection());
    if (IsUtf16TrailSurrogate(ch))
    {
        const wchar_t pair[] = {lead, ch};
        MutableText(_text->size() + 2u).insert(_caretIndex, pair, 2u);
        _caretIndex += 2u;
    }
    else
    {
        MutableText(_text->size() + 1u).insert(_caretIndex, 1u, ch);
        ++_caretIndex;
    }
    _selectionAnchorIndex.reset();
    InvalidateSingleLineLayoutCache();
    SyncEditableSelectionFromText();
    RebuildPopupItems(&host);
    if (lifetime.expired())
        return true;
    EnsurePopupSelectionVisible(&host);
    MaybeAutoOpenPopup(host);
    if (lifetime.expired())
        return true;
    if (! NotifyTextChanged())
    {
        return true;
    }
    ResetEditableCaretBlink(host);
    EnsureEditableCaretVisible(&host, std::max(1.0f, GetEditableTextRect().right - GetEditableTextRect().left));
    Invalidate(host);
    return true;
}

bool ComboBox::OnCopy(ControlHost& host)
{
    if (_editable)
    {
        if (const std::optional<std::pair<size_t, size_t>> selectionRange = GetEditableSelectionRange())
        {
            const auto [selectionStart, selectionEnd] = selectionRange.value();
            return host.CopyTextToClipboard(_text->substr(selectionStart, selectionEnd - selectionStart));
        }
        return false;
    }

    return host.CopyTextToClipboard(GetSelectedValue());
}

bool ComboBox::IsPopupOpen() const noexcept
{
    return _open;
}

bool ComboBox::DebugIsPopupOpen() const noexcept
{
    return IsPopupOpen();
}

bool ComboBox::Tick(ControlHost& host, uint64_t nowTickMs)
{
    // The caret keeps its own clock; an open list has nothing that moves on its own, so it keeps no frames ticking. The host's
    // caret clock flips the phase and arms the next flip.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (_editable && HasFocus() && CaretClockAccess::Tick(host, *this, nowTickMs))
    {
        // Only a blink-phase flip changes pixels, and only the caret's (W4.7); a tick within one phase leaves the surface clean.
        InvalidateCaretFlip(host, *this, _caretInkKnown ? &_caretInkDip : nullptr);
        if (lifetime.expired())
            return false;
    }
    // The field's hover, open and focus motion (W5.4), while its block is held: once every field has landed the block is
    // released (_motionRest holds each field's target). Each frame repaints the field alone (InvalidateFieldFrame).
    if (! _motion)
        return false;
    _motion->ApplyFields([&](auto&... fields) noexcept { Detail::LandColorsThatNeverMix(host.GetTheme(), fields...); });
    const bool more = _motion->ApplyFields([&](auto&... fields) noexcept
    { return Detail::AnimatedAssignmentDetail::AdvanceAndRepaint(*this, host, nowTickMs, [&]() noexcept { InvalidateFieldFrame(host); }, fields...); });
    if (lifetime.expired())
        return false;
    // W5.4: the popup's highlights advance (they land at once under reduced motion, in High Contrast, in rainbow mode and on a
    // closed popup). A highlight the last paint drew repaints its row alone on each frame it moves and once more at its landing,
    // then asks nothing.
    std::array<size_t, Motion::kHighlightSlots> rows{};
    size_t rowCount = 0u;
    bool fading     = false;
    if (_motion && GetHost() == &host)
    {
        const ThemePalette& theme = host.GetTheme();
        const MotionPolicy policy = Detail::HostMotionPolicy(host);
        const bool lands          = Detail::ColorChangesLand(theme) || theme.rainbowMode || PopupMaterialBlurs(theme) || ! _open;
        const uint64_t nowUs      = Detail::AnimationClockUs(nowTickMs);
        for (size_t slot = 0u; slot < Motion::kHighlightSlots; ++slot)
        {
            Detail::AnimatedFloat& highlight = _motion->highlight[slot];
            if (highlight.IsAtRest())
                continue;
            if (lands || highlight.StartsAfter(nowUs))
                highlight.Land();
            else
                static_cast<void>(highlight.Advance(nowUs, policy));
            if (_motion->highlightPainted[slot])
            {
                rows[rowCount++] = _motion->highlightRow[slot];
                fading           = fading || ! highlight.IsAtRest();
            }
            if (highlight.IsAtRest())
                _motion->highlightPainted[slot] = false;
        }
    }
    static_cast<void>(Detail::ReleaseMotionAtRest(*this, _motion));
    // A highlight the last paint did not draw asks one tick at its settle, which lands it unseen and lets the block go; a frame
    // asked for anything that still moves ticks it before that.
    const uint64_t unseenSettleMs = _motion && ! more && ! fading && GetHost() == &host ? _motion->UnseenHighlightSettleMs() : 0u;
    if (unseenSettleMs != 0u)
    {
        MotionScheduleAccess::RequestAt(host, *this, unseenSettleMs, false, unseenSettleMs);
        if (lifetime.expired())
            return false;
    }
    // The rows of the highlights that moved or landed: their rectangles alone, inside the popup.
    for (size_t at = 0u; at < rowCount; ++at)
    {
        InvalidatePopupRow(host, rows[at]);
        if (lifetime.expired())
            return false;
    }
    return more || fading;
}

bool ComboBox::OnSelectAll(ControlHost& host)
{
    if (! _editable)
    {
        return false;
    }

    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    SelectAllEditableText();
    ResetEditableCaretBlink(host);
    EnsureEditableCaretVisible(&host, std::max(1.0f, GetEditableTextRect().right - GetEditableTextRect().left));
    host.SyncTextInput(this);
    Invalidate(host);
    return true;
}

bool ComboBox::SupportsTextInput() const noexcept
{
    return _editable;
}

std::optional<D2D1_RECT_F> ComboBox::GetTextInputViewportRect() const noexcept
{
    return GetEditableTextRect();
}

std::optional<D2D1_RECT_F> ComboBox::GetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept
{
    if (! SupportsTextInput())
    {
        return std::nullopt;
    }

    const D2D1_RECT_F textRect                      = GetEditableTextRect();
    const size_t clampedCaretIndex                  = (std::min)(controlTextIndex, _text->size());
    const bool perfEnabled                          = Debug::Perf::IsCaptureEnabled();
    const auto startedAt                            = perfEnabled ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const float caretOffset                         = MeasureCaretOffsetDip(&host,
                                                                            Text(),
                                                                            FontRole::Body,
                                                                            clampedCaretIndex,
                                                                            std::max(1.0f, textRect.bottom - textRect.top),
                                                                            readingDirection,
                                                                            std::max(1.0f, textRect.right - textRect.left + _editableHorizontalScrollDip));
    const float caretMaxX                           = std::max(textRect.left, textRect.right - 1.0f);
    const float caretX                              = std::clamp(textRect.left + caretOffset - _editableHorizontalScrollDip, textRect.left, caretMaxX);
    const D2D1_RECT_F result                        = D2D1::RectF(caretX, textRect.top + 2.0f, caretX + 1.0f, textRect.bottom - 2.0f);
    if (perfEnabled && ShouldEmitSingleLineBiDiTextMetric(Text(), readingDirection))
    {
        const std::wstring_view detail = readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT ? L"editable-combo-rtl" : L"editable-combo-ltr";
        Debug::Perf::Emit(L"dxui.textinput.bidi_caret_rect_us", detail, Debug::Perf::ElapsedUs(startedAt), clampedCaretIndex, _text->size(), S_OK);
    }
    return result;
}

std::optional<std::vector<D2D1_RECT_F>> ComboBox::GetTextInputRangeRects(const ControlHost& host,
                                                                         size_t controlTextStartIndex,
                                                                         size_t controlTextEndIndex) const
{
    if (! SupportsTextInput() || controlTextStartIndex >= controlTextEndIndex)
    {
        return std::nullopt;
    }

    const size_t rangeStart = (std::min)(controlTextStartIndex, _text->size());
    const size_t rangeEnd   = (std::min)(controlTextEndIndex, _text->size());
    if (rangeStart >= rangeEnd || rangeStart > static_cast<size_t>(std::numeric_limits<UINT32>::max()) ||
        rangeEnd - rangeStart > static_cast<size_t>(std::numeric_limits<UINT32>::max()))
    {
        return std::nullopt;
    }

    const D2D1_RECT_F textRect = GetEditableTextRect();
    if (textRect.right <= textRect.left || textRect.bottom <= textRect.top)
    {
        return std::nullopt;
    }

    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const float heightDip                           = std::max(1.0f, textRect.bottom - textRect.top);
    const float measuredTextWidthDip                = MeasureSingleLineTextWidthDip(&host, Text(), FontRole::Body, heightDip, readingDirection);
    const float layoutWidthDip = std::max({1.0f, textRect.right - textRect.left + _editableHorizontalScrollDip, measuredTextWidthDip + 32.0f});
    const wil::com_ptr<IDWriteTextLayout> layout = CreateSingleLineTextLayout(&host, Text(), FontRole::Body, layoutWidthDip, heightDip, readingDirection);
    if (! layout)
    {
        return std::nullopt;
    }

    UINT32 actualCount = 0u;
    std::vector<DWRITE_HIT_TEST_METRICS> metrics(64u);
    HRESULT hr = layout->HitTestTextRange(static_cast<UINT32>(rangeStart),
                                          static_cast<UINT32>(rangeEnd - rangeStart),
                                          textRect.left - _editableHorizontalScrollDip,
                                          textRect.top,
                                          metrics.data(),
                                          static_cast<UINT32>(metrics.size()),
                                          &actualCount);
    if (hr == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER) && actualCount > 0u)
    {
        metrics.resize(actualCount);
        hr = layout->HitTestTextRange(static_cast<UINT32>(rangeStart),
                                      static_cast<UINT32>(rangeEnd - rangeStart),
                                      textRect.left - _editableHorizontalScrollDip,
                                      textRect.top,
                                      metrics.data(),
                                      static_cast<UINT32>(metrics.size()),
                                      &actualCount);
    }
    if (FAILED(hr) || actualCount == 0u)
    {
        return std::nullopt;
    }

    std::vector<D2D1_RECT_F> rects;
    rects.reserve(actualCount);
    for (UINT32 index = 0u; index < actualCount; ++index)
    {
        const DWRITE_HIT_TEST_METRICS& hit = metrics[index];
        D2D1_RECT_F rect                   = D2D1::RectF(hit.left, hit.top, hit.left + hit.width, hit.top + hit.height);
        rect                               = ClipTextInputRectToBounds(rect, textRect);
        if (rect.right > rect.left && rect.bottom > rect.top)
        {
            rects.push_back(rect);
        }
    }

    if (rects.empty())
    {
        return std::nullopt;
    }
    return rects;
}

std::optional<size_t> ComboBox::HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept
{
    if (! SupportsTextInput())
    {
        return std::nullopt;
    }

    const D2D1_RECT_F textRect = GetEditableTextRect();
    if (textRect.right <= textRect.left || textRect.bottom <= textRect.top)
    {
        return std::nullopt;
    }

    const size_t hitIndex =
        HitTestCaretIndexDip(&host, Text(), FontRole::Body, textRect, _editableHorizontalScrollDip, point, ResolveReadingDirection(GetFlowDirection()));
    return (std::min)(hitIndex, _text->size());
}

bool ComboBox::ExportTextInputState(TextInputState& outState) const
{
    if (! SupportsTextInput())
    {
        return false;
    }

    outState.text.assign(Text());
    outState.selectionAnchorIndex = _selectionAnchorIndex;
    outState.caretIndex           = _caretIndex;
    outState.readOnly             = false;
    outState.masked               = false;
    outState.multiline            = false;
    return true;
}

bool ComboBox::ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange)
{
    // Unchanged text keeps the buffer; changed text is the one copy of this import.
    return ImportTextInputText(host, SharedTextEquals(_text, state.text) ? _text : MakeSharedText(state.text), state, notifyChange);
}

bool ComboBox::ImportTextInputText(ControlHost& host, std::shared_ptr<const std::wstring> text, const TextInputState& state, bool notifyChange)
{
    const Failure::Scope outerFailureScope;
    const auto lifetime = GetLifetimeToken();
    if (! SupportsTextInput())
    {
        return false;
    }
    _typeaheadBuffer.clear();
    _pendingLeadSurrogate = 0;

    // Pinned for the comparisons below: the notification re-entry can replace _text.
    const SharedText previousText = _text;
    const bool changed            = ! SharedTextEquals(previousText, text);
    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    if (notifyChange && changed)
    {
        RecordUndoStateForEditableEdit();
    }
    else if (changed)
    {
        TextEditHistory::NoteUnrecordedChange(_undoHistory, _redoHistory, *previousText);
    }
    // A notifying import commits its text. A silent one that changes the text is a composition preview (or its
    // cancellation): the popup keeps filtering by the committed text until the composition commits.
    if (notifyChange)
        _committedText.reset();
    else if (changed && ! _committedText)
        _committedText = previousText;
    _text = std::move(text);
    if (_committedText && SharedTextEquals(_committedText, _text))
        _committedText.reset();
    _caretIndex = std::min(state.caretIndex, _text->size());
    if (state.selectionAnchorIndex)
    {
        _selectionAnchorIndex = std::min(state.selectionAnchorIndex.value(), _text->size());
        if (_selectionAnchorIndex.value() == _caretIndex)
        {
            _selectionAnchorIndex.reset();
        }
    }
    else
    {
        _selectionAnchorIndex.reset();
    }

    _dragSelecting = false;
    InvalidateSingleLineLayoutCache();
    if (notifyChange)
    {
        SyncEditableSelectionFromText();
        RebuildPopupItems(&host);
        if (lifetime.expired())
            return false;
        EnsurePopupSelectionVisible(&host);
    }
    ResetEditableCaretBlink(host);
    if (lifetime.expired())
        return false;
    EnsureEditableCaretVisible(&host, std::max(1.0f, GetEditableTextRect().right - GetEditableTextRect().left));
    if (notifyChange && ! SharedTextEquals(previousText, _text))
    {
        if (! NotifyTextChanged())
        {
            return false;
        }
    }
    Invalidate(host);
    return ! lifetime.expired();
}

ComboBox::EditHistoryState ComboBox::CaptureEditHistoryState() const
{
    // Shares the current buffer: history costs no copy, and a later edit makes its own buffer.
    return EditHistoryState{
        .text = _text, .caretIndex = _caretIndex, .selectionAnchorIndex = _selectionAnchorIndex, .horizontalScrollDip = _editableHorizontalScrollDip};
}

void ComboBox::RestoreEditHistoryState(const EditHistoryState& state) noexcept
{
    _typeaheadBuffer.clear();
    _pendingLeadSurrogate = 0;
    _committedText.reset();
    _caretIndex = std::min(state.caretIndex, _text->size());
    if (state.selectionAnchorIndex)
    {
        _selectionAnchorIndex = std::min(state.selectionAnchorIndex.value(), _text->size());
        if (_selectionAnchorIndex.value() == _caretIndex)
        {
            _selectionAnchorIndex.reset();
        }
    }
    else
    {
        _selectionAnchorIndex.reset();
    }

    _editableHorizontalScrollDip = state.horizontalScrollDip;
    _dragSelecting               = false;
    InvalidateSingleLineLayoutCache();
    SyncEditableSelectionFromText();
}

void ComboBox::RecordUndoStateForEditableEdit()
{
    TextEditHistory::Record(_undoHistory, _redoHistory, *_text, CaptureEditHistoryState(), kMaxEditHistoryEntries);
}

bool ComboBox::TryUndoEditableEdit() noexcept
{
    try
    {
        EditHistoryState applied;
        bool textChanged = false;
        if (! TextEditHistory::Undo(_undoHistory, _redoHistory, _text, CaptureEditHistoryState(), kMaxEditHistoryEntries, applied, textChanged))
            return false;
        RestoreEditHistoryState(applied);
        return true;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

bool ComboBox::TryRedoEditableEdit() noexcept
{
    try
    {
        EditHistoryState applied;
        bool textChanged = false;
        if (! TextEditHistory::Redo(_undoHistory, _redoHistory, _text, CaptureEditHistoryState(), kMaxEditHistoryEntries, applied, textChanged))
            return false;
        RestoreEditHistoryState(applied);
        return true;
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void ComboBox::RefreshEditableTextAfterMutation(ControlHost& host)
{
    InvalidateSingleLineLayoutCache();
    SyncEditableSelectionFromText();
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RebuildPopupItems(&host);
    if (lifetime.expired())
        return;
    EnsurePopupSelectionVisible(&host);
    if (! NotifyTextChanged())
    {
        return;
    }
    ResetEditableCaretBlink(host);
    EnsureEditableCaretVisible(&host, std::max(1.0f, GetEditableTextRect().right - GetEditableTextRect().left));
    Invalidate(host);
}

void ComboBox::SetEditableCaretIndex(size_t caretIndex, bool extendSelection) noexcept
{
    SetSingleLineCaretIndex(_caretIndex, _selectionAnchorIndex, std::min(caretIndex, _text->size()), extendSelection);
    RefreshAccessibilitySnapshot();
}

void ComboBox::SetEditableSelectionRange(size_t selectionStart, size_t selectionEnd) noexcept
{
    if (! _editable)
    {
        return;
    }

    selectionStart = std::min(selectionStart, _text->size());
    selectionEnd   = std::min(selectionEnd, _text->size());
    if (selectionStart > selectionEnd)
    {
        std::swap(selectionStart, selectionEnd);
    }

    ResetSingleLineSelectionClickSequence(_selectionClickSequence);
    _dragSelecting = false;
    _caretIndex    = selectionEnd;
    if (selectionStart == selectionEnd)
    {
        _selectionAnchorIndex.reset();
    }
    else
    {
        _selectionAnchorIndex = selectionStart;
    }
    if (auto* host = GetHost(); host && host->GetFocusControl() == this)
    {
        host->SyncTextInput(this);
    }
    RefreshAccessibilitySnapshot();
    RequestInvalidate();
}

bool ComboBox::HasEditableSelection() const noexcept
{
    return GetEditableSelectionRange().has_value();
}

std::optional<std::pair<size_t, size_t>> ComboBox::GetEditableSelectionRange() const noexcept
{
    return GetSingleLineSelectionRange(_selectionAnchorIndex, _caretIndex);
}

bool ComboBox::DeleteEditableSelection() noexcept
{
    if (! GetSingleLineSelectionRange(_selectionAnchorIndex, _caretIndex))
        return false;
    try
    {
        return DeleteSingleLineSelection(MutableText(_text->size()), _caretIndex, _selectionAnchorIndex);
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}

void ComboBox::SelectAllEditableText() noexcept
{
    SelectAllSingleLineText(_text->size(), _caretIndex, _selectionAnchorIndex);
    RefreshAccessibilitySnapshot();
}

void ComboBox::SelectEditableWordAt(size_t hitIndex) noexcept
{
    SelectSingleLineWordAt(Text(), hitIndex, _caretIndex, _selectionAnchorIndex);
    RefreshAccessibilitySnapshot();
}

D2D1_RECT_F ComboBox::GetHitBounds() const noexcept
{
    if (! _open)
    {
        return GetBounds();
    }

    const D2D1_RECT_F popup = GetPopupBounds();
    return D2D1::RectF(std::min(GetBounds().left, popup.left),
                       std::min(GetBounds().top, popup.top),
                       std::max(GetBounds().right, popup.right),
                       std::max(GetBounds().bottom, popup.bottom));
}

Control* ComboBox::HitTestOverlay(D2D1_POINT_2F point)
{
    if (! _open || ! IsVisible() || ! IsEnabled())
    {
        return nullptr;
    }

    UpdatePopupLayout(GetHost());
    return (PointInRect(GetBounds(), point) || PointInRect(GetPopupBounds(), point)) ? this : nullptr;
}

const Control* ComboBox::HitTestOverlay(D2D1_POINT_2F point) const
{
    if (! _open || ! IsVisible() || ! IsEnabled())
    {
        return nullptr;
    }

    UpdatePopupLayout(GetHost());
    return (PointInRect(GetBounds(), point) || PointInRect(GetPopupBounds(), point)) ? this : nullptr;
}

bool ComboBox::DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point)
{
    if (! _open || ! IsVisible() || ! IsEnabled())
    {
        return false;
    }

    UpdatePopupLayout(&host);
    if (PointInRect(GetBounds(), point) || PointInRect(GetPopupBounds(), point))
    {
        return false;
    }

    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ClosePopup();
    if (! lifetime.expired())
        Invalidate(host);
    return true;
}

D2D1_RECT_F ComboBox::GetEditableTextRect() const noexcept
{
    const ControlHost* host  = GetHost();
    const ThemePalette theme = host ? host->GetTheme() : MakeDefaultThemePalette(false);
    const ComboBoxVisualStyle style =
        ResolveComboBoxVisualStyle(theme, _variant, IsEnabled(), IsHovered(), _open, HasFocus(), HasFocus() && host && host->IsKeyboardFocusVisible());
    const float leftInsetDip     = ResolveComboBoxLeftInsetDip(style, theme);
    const float verticalInsetDip = ResolveComboBoxVerticalInsetDip(theme);
    const float rightInsetDip    = ResolveComboBoxRightTextInsetDip(theme);
    const D2D1_RECT_F buttonRect = GetDropButtonRect();
    return D2D1::RectF(
        GetBounds().left + leftInsetDip, GetBounds().top + verticalInsetDip, buttonRect.left - rightInsetDip, GetBounds().bottom - verticalInsetDip);
}

wil::com_ptr<IDWriteTextLayout> ComboBox::GetOrCreateSingleLineLayout(
    const ControlHost* host, std::wstring_view text, float minimumWidthDip, float heightDip, DWRITE_READING_DIRECTION readingDirection) const noexcept
{
    return GetOrCreateSingleLineTextLayout(host, &_singleLineLayoutCache, text, FontRole::Body, minimumWidthDip, heightDip, readingDirection);
}

void ComboBox::InvalidateSingleLineLayoutCache() const noexcept
{
    ClearSingleLineTextLayoutCache(_singleLineLayoutCache);
}

float ComboBox::EnsureEditableCaretVisible(const ControlHost* host, float availableWidthDip) const noexcept
{
    if (_text->empty())
    {
        _editableHorizontalScrollDip = 0.0f;
        return 0.0f;
    }

    const D2D1_RECT_F textRect                      = GetEditableTextRect();
    const DWRITE_READING_DIRECTION readingDirection = ResolveReadingDirection(GetFlowDirection());
    const float heightDip                           = std::max(1.0f, textRect.bottom - textRect.top);
    // W5.12, as TextField::EnsureCaretVisible: a right-to-left line is anchored at its layout's right edge, so measured in a
    // layout as wide as the box plus the scroll the caret moved with the scroll (the scroll grew by the padding at every
    // paint). It is measured in the layout the line has without scroll (as wide as the text and its margin), and scrolls at
    // most what that layout is wider than the box, so Paint's layout is that same one.
    const bool rightToLeft                       = readingDirection == DWRITE_READING_DIRECTION_RIGHT_TO_LEFT;
    const wil::com_ptr<IDWriteTextLayout> layout = GetOrCreateSingleLineLayout(
        host, Text(), std::max(1.0f, rightToLeft ? availableWidthDip : availableWidthDip + _editableHorizontalScrollDip), heightDip, readingDirection);
    const float caretOffset = MeasureCaretOffsetDip(layout.get(), Text(), _caretIndex);
    const float padding     = 6.0f;
    if (caretOffset < _editableHorizontalScrollDip + padding)
    {
        _editableHorizontalScrollDip = std::max(0.0f, caretOffset - padding);
    }
    else if (caretOffset > _editableHorizontalScrollDip + availableWidthDip - padding)
    {
        _editableHorizontalScrollDip = std::max(0.0f, caretOffset - availableWidthDip + padding);
    }
    if (rightToLeft && layout)
        _editableHorizontalScrollDip = std::min(_editableHorizontalScrollDip, std::max(0.0f, layout->GetMaxWidth() - availableWidthDip));
    return caretOffset;
}

void ComboBox::ResetEditableCaretBlink(ControlHost& host) noexcept
{
    // Focus gain or input: the caret shows now and blinks from here; a disabled box's caret is steady.
    CaretClockAccess::Restart(host, *this, IsEnabled());
}

void ComboBox::OnEnabledChanged(bool enabled) noexcept
{
    Control::OnEnabledChanged(enabled);
    // Nothing keeps moving on a disabled box (W5.4): its hover, open and focus motion lands.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (! enabled)
        LandMotion();
    if (lifetime.expired())
        return;
    // A focused editable box disabled or enabled again: its caret stops blinking, or blinks again from now.
    if (ControlHost* const host = GetHost(); host && _editable && HasFocus())
        ResetEditableCaretBlink(*host);
}

void ComboBox::OnFocusChanged(ControlHost& host, bool focused)
{
    if (! focused)
    {
        _typeaheadBuffer.clear();
        _pendingLeadSurrogate = 0;
    }
    Control::OnFocusChanged(host, focused);
    if (focused && _editable)
    {
        ResetEditableCaretBlink(host);
    }
    else if (! focused)
    {
        // The caret is the box's only tick: an unfocused box waits for nothing.
        CaretClockAccess::Stop(host, *this);
        _dragSelecting = false;
        ResetSingleLineSelectionClickSequence(_selectionClickSequence);
        // Focus left mid-composition: the preview it shows is the text now.
        SettlePreview(&host);
    }
    if (! focused && _open)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        ClosePopup();
        if (lifetime.expired())
            return;
        Invalidate(host);
        if (lifetime.expired())
            return;
    }
    // The field's border and focus accent move toward the new focus look (W5.4), after the caret and popup work above, in their
    // order. It moves toward the focus the box has now: a handler that focused it again already moved it there.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    MoveMotion(MotionField::Focus, HasFocus());
    // While the host resets its interaction state the box's looks land, and a TagPicker's frame lands with them: also when the
    // reset takes the focus alone and the frame's own hover still moves, or waits for its tick, from a pointer just gone.
    if (! lifetime.expired() && ControlModelQueryAccess::IsResettingInteractionState(host))
        TagPickerHoverAccess::InnerHoverChanged(GetParent(), *this, host);
}

void ComboBox::OnBoundsChanged() noexcept
{
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ResetPopupLayout();
    if (lifetime.expired() || ! _editable)
    {
        return;
    }

    ControlHost* const host = GetHost();
    if (host && HasFocus())
    {
        EnsureEditableCaretVisible(host, std::max(1.0f, GetEditableTextRect().right - GetEditableTextRect().left));
        host->SyncTextInput(this);
    }
}

std::optional<size_t> ComboBox::GetHighlightedPopupIndex() const noexcept
{
    return _hoveredPopupIndex ? _hoveredPopupIndex : _activePopupIndex;
}

bool ComboBox::NotifyTextChanged() const
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    if (const auto callback = _onTextChanged; callback)
    {
        // A pinned buffer: valid however the callback edits or destroys this control.
        const SharedText snapshot = _text;
        (*callback)(std::wstring_view(*snapshot));
    }
    if (lifetime.expired())
    {
        return false;
    }
    RefreshAccessibilitySnapshot();
    return ! lifetime.expired();
}

void ComboBox::RefreshAccessibilitySnapshot() const noexcept
{
    if (ControlHost* const host = GetHost())
    {
        RefreshWindowHostAccessibilitySnapshot(host->GetHwnd(), host);
    }
}

void ComboBox::ResetPopupLayout() noexcept
{
    NoteHitTestChange(*this, HitRevisionSite::ComboBoxLayout); // the popup rectangle GetHitBounds and HitTestOverlay read
    _popupBounds                 = D2D1::RectF();
    _popupVisibleItemCount       = 0u;
    _popupLayoutCache.valid      = false; // the placement above is gone: the next UpdatePopupLayout computes it
    _dragPopupScrollbar          = false;
    _popupScrollbarDragOffsetDip = 0.0f;
    // A closed popup keeps nothing of its surface (W2.4).
    _popupSurfaceCache.reset();
    // W5.4: a popup closed or placed again shows its highlight at rest (the whole popup repaints).
    LandHighlights();
}

void ComboBox::OpenPopup(ControlHost& host) noexcept
{
    if (_items.empty())
    {
        return;
    }

    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RebuildPopupItems(&host);
    if (lifetime.expired())
        return;
    _open                = true;
    _popupPainted        = false; // W5.4: a highlight change before the popup's first paint lands at once
    _popupWheelRemainder = 0.0f;
    // W4.10: the open popup makes the painted reach unbounded (GetPaintOverhang): the panels above extend again.
    PaintExtentAccess::ExtentChanged(*this);
    NoteHitTestChange(*this, HitRevisionSite::ComboBoxOpen); // the open popup covers what lies below it
    _activePopupIndex = (_selectedIndex && FindPopupListIndexForItem(_selectedIndex.value())) ? _selectedIndex : GetPopupItemIndexAt(0u);
    _hoveredPopupIndex.reset();
    EnsurePopupSelectionVisible(&host);
    // The field's open look (the drop button's pressed fill and border) moves in under spring.micro (W5.4); the popup itself
    // shows at once.
    MoveMotion(MotionField::Open, true);
}

bool ComboBox::RequestPopup(ControlHost& host)
{
    const Failure::Scope outerFailureScope;
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ControlHost* const originalHost   = GetHost();
    auto onPopupRequested             = _onPopupRequested;
    const bool handled                = onPopupRequested && (*onPopupRequested)();
    onPopupRequested.reset();
    if (handled)
    {
        return true;
    }
    if (lifetime.expired() || GetHost() != originalHost)
    {
        return false;
    }

    OpenPopup(host);
    return ! lifetime.expired() && _open;
}

void ComboBox::ClosePopup() noexcept
{
    if (_open)
    {
        NoteHitTestChange(*this, HitRevisionSite::ComboBoxClose); // what the popup covered is hit again
        // W4.10: the closing popup leaves pixels wherever it was drawn, which the bounded reach after it does not cover.
        if (ControlHost* const host = GetHost())
            PaintExtentAccess::MarkFull(*host);
    }
    // The landing of the highlights and the start of the open look ask the host for ticks, in which the application may destroy
    // the box: every caller checks its lifetime.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    _open                             = false;
    _popupPainted                     = false;
    PaintExtentAccess::ExtentChanged(*this);
    _activePopupIndex.reset();
    _hoveredPopupIndex.reset();
    ResetPopupLayout();
    if (lifetime.expired())
        return;
    // The field's open look moves out under spring.micro (W5.4); the popup itself goes at once.
    MoveMotion(MotionField::Open, false);
}

void ComboBox::MaybeAutoOpenPopup(ControlHost& host) noexcept
{
    if (_editable && _autoOpenOnTextInput && ! _open && ! _items.empty())
    {
        OpenPopup(host);
    }
}

void ComboBox::UpdatePopupLayout(const ControlHost* host) const noexcept
{
    const size_t renderRowCount = GetPopupRenderRowCount();
    const size_t maximumRows    = _maxVisibleItemsOverride > 0u ? _maxVisibleItemsOverride : kComboBoxMaxVisibleItems;
    size_t desiredVisibleRows   = std::min(renderRowCount, maximumRows);

    const D2D1_RECT_F bounds        = GetBounds();
    const ControlHost* resolvedHost = host ? host : GetHost();
    std::optional<ThemePalette> defaultTheme;
    const ThemePalette& popupTheme = resolvedHost ? resolvedHost->GetTheme() : defaultTheme.emplace(MakeDefaultThemePalette(false));
    const float gapDip             = popupTheme.density == Density::Compact ? 3.0f : 4.0f;
    const float itemHeightDip      = std::max(_minimumPopupItemHeightDip, ResolveComboBoxItemHeightDip(popupTheme));

    // A closed popup is not placed: nothing reads its placement until it opens, and the open path places it again. Placing
    // it measures the items, which typing into a closed field must not do.
    const bool placed        = host && _open && desiredVisibleRows > 0u;
    D2D1_RECT_F clientBounds = D2D1::RectF();
    if (placed)
    {
        clientBounds = host->GetClientBoundsDip();
        if (const auto* scrollParent = FindContainingScrollPanel(host, *this))
        {
            const D2D1_RECT_F scrollBounds = RenderEffectsAccess::MapRectOut(*scrollParent, scrollParent->GetBounds());
            clientBounds                   = D2D1::RectF((std::max)(clientBounds.left, scrollBounds.left),
                                                         (std::max)(clientBounds.top, scrollBounds.top),
                                                         (std::min)(clientBounds.right, scrollBounds.right),
                                                         (std::min)(clientBounds.bottom, scrollBounds.bottom));
        }
        // W5.3: the room the popup has, from where the ComboBox is shown, in its own coordinates (its popup is drawn there).
        clientBounds = RenderEffectsAccess::MapRectIn(*this, clientBounds);
    }
    const bool clientUsable     = clientBounds.right > clientBounds.left && clientBounds.bottom > clientBounds.top;
    const float contentWidthDip = placed && clientUsable ? ComputePopupContentWidthDip(host) : 0.0f;
    const PopupLayoutCache inputs{true,
                                  host,
                                  _open,
                                  renderRowCount,
                                  GetPopupItemCount(),
                                  maximumRows,
                                  {bounds.left,
                                   bounds.top,
                                   bounds.right,
                                   bounds.bottom,
                                   clientBounds.left,
                                   clientBounds.top,
                                   clientBounds.right,
                                   clientBounds.bottom,
                                   gapDip,
                                   itemHeightDip,
                                   contentWidthDip}};
#if DXUI_ENABLE_DIAGNOSTICS
    const bool reuse = ! testComboBoxMeasurePopupItemsEveryLayout && _popupLayoutCache == inputs;
#else
    const bool reuse = _popupLayoutCache == inputs;
#endif
    if (reuse)
    {
        return;
    }
    // W2.9: GetHitBounds and HitTestOverlay read the placement. Whatever input changed it (items, filter, no-matches text,
    // maximum rows, minimum row height, theme, bounds, the client or a containing ScrollPanel's visible bounds and offset),
    // a recomputed placement that differs from the previous one moves the hit revision, here, where it is known.
    const D2D1_RECT_F previousPopupBounds = _popupBounds;
    const auto notePlacementChange        = wil::scope_exit([this, previousPopupBounds]() noexcept
    {
        if (_popupBounds.left != previousPopupBounds.left || _popupBounds.top != previousPopupBounds.top || _popupBounds.right != previousPopupBounds.right ||
            _popupBounds.bottom != previousPopupBounds.bottom)
            NoteHitTestChange(*const_cast<ComboBox*>(this), HitRevisionSite::ComboBoxLayout);
    });
    _popupLayoutCache                     = inputs;
    ++Detail::Work().popups.comboBoxPopupLayouts;

    _popupVisibleItemCount       = desiredVisibleRows;
    const float defaultHeightDip = ComputeComboPopupHeightDip(desiredVisibleRows, itemHeightDip);
    _popupBounds                 = D2D1::RectF(bounds.left, bounds.bottom + gapDip, bounds.right, bounds.bottom + gapDip + defaultHeightDip);
    if (! placed || ! clientUsable)
    {
        return;
    }

    const float availableBelowDip = std::max(0.0f, clientBounds.bottom - (bounds.bottom + gapDip));
    const float availableAboveDip = std::max(0.0f, (bounds.top - gapDip) - clientBounds.top);
    const size_t fitBelow         = ComputeComboPopupRowsThatFit(availableBelowDip, itemHeightDip);
    const size_t fitAbove         = ComputeComboPopupRowsThatFit(availableAboveDip, itemHeightDip);
    if (renderRowCount > desiredVisibleRows)
    {
        if (renderRowCount <= fitBelow || renderRowCount <= fitAbove)
        {
            desiredVisibleRows     = renderRowCount;
            _popupVisibleItemCount = desiredVisibleRows;
        }
    }
    const size_t rowsBelow = std::min(desiredVisibleRows, fitBelow);
    const size_t rowsAbove = std::min(desiredVisibleRows, fitAbove);

    bool placeAbove      = false;
    size_t chosenRows    = desiredVisibleRows;
    const bool fitsBelow = rowsBelow >= desiredVisibleRows;
    const bool fitsAbove = rowsAbove >= desiredVisibleRows;
    if (fitsBelow || fitsAbove)
    {
        placeAbove = ! fitsBelow && fitsAbove;
    }
    else if (defaultHeightDip > availableBelowDip)
    {
        placeAbove = rowsAbove > rowsBelow;
        chosenRows = std::max(rowsAbove, rowsBelow);
        if (chosenRows == 0u)
        {
            chosenRows = desiredVisibleRows;
        }
    }

    _popupVisibleItemCount     = chosenRows;
    const float popupHeightDip = ComputeComboPopupHeightDip(chosenRows, itemHeightDip);
    const float popupWidthDip  = HasPopupScrollbar() ? contentWidthDip + kScrollbarThicknessDip : contentWidthDip;
    float popupLeft            = bounds.left;
    float popupRight           = popupLeft + popupWidthDip;
    const float clientWidthDip = clientBounds.right - clientBounds.left;
    if (popupWidthDip >= clientWidthDip)
    {
        popupLeft  = clientBounds.left;
        popupRight = clientBounds.right;
    }
    else
    {
        if (popupRight > clientBounds.right)
        {
            const float shiftLeftDip = popupRight - clientBounds.right;
            popupLeft -= shiftLeftDip;
            popupRight -= shiftLeftDip;
        }
        if (popupLeft < clientBounds.left)
        {
            const float shiftRightDip = clientBounds.left - popupLeft;
            popupLeft += shiftRightDip;
            popupRight += shiftRightDip;
        }
    }

    if (placeAbove)
    {
        const float popupBottom = bounds.top - gapDip;
        _popupBounds            = D2D1::RectF(popupLeft, popupBottom - popupHeightDip, popupRight, popupBottom);
        return;
    }

    const float popupTop = bounds.bottom + gapDip;
    _popupBounds         = D2D1::RectF(popupLeft, popupTop, popupRight, popupTop + popupHeightDip);
}

float ComboBox::ComputePopupContentWidthDip(const ControlHost* host) const noexcept
{
    // Width-table allocation failure remains fatal by repository policy; noexcept is intentional at this UI boundary.
    const ControlHost* resolvedHost = host ? host : GetHost();
    std::optional<ThemePalette> defaultTheme;
    const ThemePalette& theme     = resolvedHost ? resolvedHost->GetTheme() : defaultTheme.emplace(MakeDefaultThemePalette(false));
    const float itemTextInsetsDip = ResolveComboBoxPopupItemLeftInsetDip(theme) + ResolveComboBoxPopupItemRightInsetDip(theme);
    float popupWidthDip           = std::max(0.0f, GetBounds().right - GetBounds().left);
    const bool noMatches          = _editable && GetPopupItemCount() == 0u && ! _items.empty();
#if DXUI_ENABLE_DIAGNOSTICS
    if (testComboBoxMeasurePopupItemsEveryLayout)
    {
        // The measurement before retained widths (W2.2), kept for the test that compares both.
        for (size_t popupListIndex = 0u; popupListIndex < GetPopupItemCount(); ++popupListIndex)
        {
            const std::optional<size_t> itemIndex = GetPopupItemIndexAt(popupListIndex);
            if (! itemIndex)
            {
                continue;
            }

            popupWidthDip = std::max(popupWidthDip,
                                     MeasureSingleLineTextWidthDip(host, _items[itemIndex.value()].display, FontRole::Body) +
                                         (kComboBoxPopupPaddingDip * 2.0f) + itemTextInsetsDip);
        }
        if (noMatches)
        {
            popupWidthDip =
                std::max(popupWidthDip, MeasureSingleLineTextWidthDip(host, GetNoMatchesText(), FontRole::Small) + (kComboBoxPopupPaddingDip * 2.0f) + 12.0f);
        }
        return popupWidthDip;
    }
#endif

    // An item's width depends on its display text and on the host's Body text format, which is built from a fixed role
    // spec by the host's DirectWrite factory: a new factory moves the typography revision. Widths are in DIPs, measured
    // left to right in a single line, so DPI, density, flow direction and the filter do not change them.
    PopupItemWidthCache& cache = _popupItemWidthCache;
    if (! cache.valid || cache.host != host || cache.typographyRevision != (host ? host->GetTypographyRevision() : 0u))
    {
        cache.itemWidthsDip.resize(_items.size());
        for (size_t itemIndex = 0u; itemIndex < _items.size(); ++itemIndex)
        {
            cache.itemWidthsDip[itemIndex] = MeasureSingleLineTextWidthDip(host, _items[itemIndex].display, FontRole::Body);
            ++Detail::Work().popups.comboBoxItemWidthMeasurements;
        }
        cache.valid = true;
        cache.host  = host;
        // Read after measuring: the first measurement may create the host's DirectWrite factory, which moves the revision.
        cache.typographyRevision = host ? host->GetTypographyRevision() : 0u;
        cache.filteredValid      = false;
        cache.noMatchesValid     = false;
    }
    if (! cache.filteredValid)
    {
        cache.filteredMaximum.reset();
        for (const size_t itemIndex : _popupItemIndices)
        {
            if (itemIndex < cache.itemWidthsDip.size())
            {
                cache.filteredMaximum =
                    cache.filteredMaximum ? std::max(*cache.filteredMaximum, cache.itemWidthsDip[itemIndex]) : cache.itemWidthsDip[itemIndex];
            }
        }
        cache.filteredValid = true;
    }
    // Adding the padding and insets keeps the order of widths, so applying it to the maximum gives the maximum of the sums.
    if (cache.filteredMaximum)
    {
        popupWidthDip = std::max(popupWidthDip, *cache.filteredMaximum + (kComboBoxPopupPaddingDip * 2.0f) + itemTextInsetsDip);
    }
    if (noMatches)
    {
        if (! cache.noMatchesValid)
        {
            cache.noMatchesWidthDip = MeasureSingleLineTextWidthDip(host, GetNoMatchesText(), FontRole::Small);
            cache.noMatchesValid    = true;
            ++Detail::Work().popups.comboBoxItemWidthMeasurements;
        }
        popupWidthDip = std::max(popupWidthDip, cache.noMatchesWidthDip + (kComboBoxPopupPaddingDip * 2.0f) + 12.0f);
    }
    return popupWidthDip;
}

void ComboBox::InvalidatePopupLayoutCaches() const noexcept
{
    _popupItemWidthCache = {};
    _popupLayoutCache    = {};
}

bool ComboBox::HasPopupScrollbar() const noexcept
{
    return GetPopupItemCount() > GetPopupVisibleItemCount();
}

void ComboBox::RebuildPopupItems(const ControlHost* host) noexcept
{
    ++Detail::Work().popups.comboBoxPopupRebuilds;
    // W5.4: the rows change (new items, a new filter): a fading highlight lands (the whole popup repaints).
    // The landing asks the host for a tick, in which the application may destroy the box: every caller checks its lifetime.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    LandHighlights();
    if (lifetime.expired())
        return;
    _popupItemWidthCache.filteredValid = false;                 // the maximum over the filtered items follows the new filter
    NoteHitTestChange(*this, HitRevisionSite::ComboBoxRebuild); // the filtered rows size the popup, which GetHitBounds and HitTestOverlay read
    _popupItemIndices.clear();
    _popupItemIndices.reserve(_items.size());

    if (! _editable || FilterText().empty())
    {
        for (size_t itemIndex = 0; itemIndex < _items.size(); ++itemIndex)
        {
            _popupItemIndices.push_back(itemIndex);
        }
    }
    else
    {
        for (size_t itemIndex = 0; itemIndex < _items.size(); ++itemIndex)
        {
            if (StartsWithInsensitive(_items[itemIndex].value, FilterText()) || StartsWithInsensitive(_items[itemIndex].display, FilterText()))
            {
                _popupItemIndices.push_back(itemIndex);
            }
        }
    }

    if (_popupItemIndices.empty())
    {
        _popupScrollIndex = 0u;
        _activePopupIndex.reset();
        _hoveredPopupIndex.reset();
        UpdatePopupLayout(host);
    }
    else if (_popupScrollIndex >= _popupItemIndices.size())
    {
        _popupScrollIndex = _popupItemIndices.size() - 1u;
    }

    if (_popupItemIndices.empty())
    {
        return;
    }

    if (_hoveredPopupIndex && FindPopupListIndexForItem(_hoveredPopupIndex.value()))
    {
        UpdatePopupLayout(host);
        return;
    }

    _hoveredPopupIndex.reset();
    if (_activePopupIndex && FindPopupListIndexForItem(_activePopupIndex.value()))
    {
        UpdatePopupLayout(host);
        return;
    }

    if (_selectedIndex && FindPopupListIndexForItem(_selectedIndex.value()))
    {
        _activePopupIndex = _selectedIndex;
        UpdatePopupLayout(host);
        return;
    }

    _activePopupIndex = _popupItemIndices.front();
    UpdatePopupLayout(host);
}

void ComboBox::CommitSelection(ControlHost& host, size_t itemIndex, bool closePopup)
{
    const Failure::Scope outerFailureScope;
    if (itemIndex >= _items.size())
    {
        return;
    }
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    ControlHost* const originalHost   = GetHost();

    _selectedIndex    = itemIndex;
    _activePopupIndex = itemIndex;
    if (_editable)
    {
        // The committed item replaces the text without an undo step: the history's newest steps keep restoring their text.
        if (! SharedTextEquals(_text, _items[itemIndex].value))
            TextEditHistory::NoteUnrecordedChange(_undoHistory, _redoHistory, *_text);
        _text = MakeSharedText(_items[itemIndex].value);
        _committedText.reset();
        _caretIndex = _text->size();
        _selectionAnchorIndex.reset();
        _dragSelecting = false;
        if (! NotifyTextChanged() || lifetime.expired() || GetHost() != originalHost)
        {
            return;
        }
    }
    if (closePopup)
    {
        ClosePopup();
        if (lifetime.expired())
            return;
    }
    // Snapshot the state the rest of this method needs before notifying: the
    // selection-changed callback may re-enter and mutate this control (e.g.
    // TagPicker calls SetItems / SetSelectedIndex(std::nullopt) mid-callback),
    // including replacing the callback itself. The callback intentionally fires
    // after ClosePopup so consumers observe the popup as closed.
    const bool wasEditable = _editable;
    if (auto onSelectionChanged = _onSelectionChanged; onSelectionChanged)
    {
        (*onSelectionChanged)(itemIndex);
        onSelectionChanged.reset();
        if (lifetime.expired() || GetHost() != originalHost)
        {
            return;
        }
    }
    EnsurePopupSelectionVisible(closePopup ? nullptr : &host);
    if (wasEditable)
    {
        host.SyncTextInput(this);
    }
    if (lifetime.expired() || GetHost() != originalHost)
    {
        return;
    }
    Invalidate(host);
}

void ComboBox::SyncEditableSelectionFromText() noexcept
{
    if (! _editable)
    {
        return;
    }

    for (size_t itemIndex = 0; itemIndex < _items.size(); ++itemIndex)
    {
        if (_items[itemIndex].value == FilterText())
        {
            _selectedIndex = itemIndex;
            return;
        }
    }

    _selectedIndex.reset();
}

void ComboBox::EnsurePopupSelectionVisible(const ControlHost* host) noexcept
{
    UpdatePopupLayout(host);
    if (GetPopupItemCount() == 0u)
    {
        _popupScrollIndex = 0u;
        return;
    }

    if (! _selectedIndex)
    {
        _popupScrollIndex = 0u;
        return;
    }

    const size_t visibleCount                  = GetPopupVisibleItemCount();
    const std::optional<size_t> popupListIndex = FindPopupListIndexForItem(_selectedIndex.value());
    if (! popupListIndex)
    {
        _popupScrollIndex = 0u;
        return;
    }

    if (visibleCount == 0u || popupListIndex.value() < visibleCount)
    {
        _popupScrollIndex = 0u;
        return;
    }

    // The smallest movement that shows the row whole: a row above comes to the top, one below to the bottom. Rows are whole
    // positions, so the offset is a row's top.
    const ControlHost* resolvedHost = host ? host : GetHost();
    const Detail::ListExtents rows  = MakeComboPopupRows(GetPopupItemCount(), ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, resolvedHost));
    const double reveal             = Detail::ListOffsetToReveal(
        rows, popupListIndex.value(), rows.TopOf(static_cast<uint64_t>(_popupScrollIndex)), ComboPopupRowsExtent(rows, visibleCount));
    const bool above  = popupListIndex.value() < _popupScrollIndex;
    _popupScrollIndex = static_cast<size_t>(Detail::SnapListOffset(rows, reveal, Detail::ListSnap::AtOrBefore).index);
    if (above)
    {
        return;
    }

    UpdatePopupLayout(host);
}

void ComboBox::ScrollPopupBy(int deltaItems, const ControlHost* host) noexcept
{
    UpdatePopupLayout(host);
    if (GetPopupItemCount() <= GetPopupVisibleItemCount())
    {
        _popupScrollIndex = 0u;
        return;
    }

    // Whole rows (the wheel's lines, a page of the track): back stops at the first row, forward at the last position.
    if (deltaItems < 0)
    {
        const size_t amount = static_cast<size_t>(-deltaItems);
        _popupScrollIndex   = amount > _popupScrollIndex ? 0u : (_popupScrollIndex - amount);
        return;
    }

    const ControlHost* resolvedHost = host ? host : GetHost();
    const Detail::ListExtents rows  = MakeComboPopupRows(GetPopupItemCount(), ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, resolvedHost));
    _popupScrollIndex =
        ClampComboPopupScrollIndex(rows, static_cast<uint64_t>(_popupScrollIndex) + static_cast<uint64_t>(deltaItems), GetPopupVisibleItemCount());
}

size_t ComboBox::GetPopupItemCount() const noexcept
{
    return _popupItemIndices.size();
}

size_t ComboBox::GetPopupVisibleItemCount() const noexcept
{
    if (_open && _popupVisibleItemCount > 0u)
    {
        return _popupVisibleItemCount;
    }

    return std::min(GetPopupRenderRowCount(), _maxVisibleItemsOverride > 0u ? _maxVisibleItemsOverride : kComboBoxMaxVisibleItems);
}

size_t ComboBox::GetPopupRenderRowCount() const noexcept
{
    if (_editable && _items.size() > 0u && _popupItemIndices.empty())
    {
        return 1u;
    }

    return GetPopupItemCount();
}

std::optional<size_t> ComboBox::GetPopupItemIndexAt(size_t popupListIndex) const noexcept
{
    if (popupListIndex >= _popupItemIndices.size())
    {
        return std::nullopt;
    }

    ++Detail::Work().popups.comboBoxPopupRowsRead;
    return _popupItemIndices[popupListIndex];
}

std::optional<size_t> ComboBox::FindPopupListIndexForItem(size_t itemIndex) const noexcept
{
    // RebuildPopupItems fills the rows in item order, so the rows are sorted: a binary search, not a scan (W10.1).
    const auto found = std::lower_bound(_popupItemIndices.begin(),
                                        _popupItemIndices.end(),
                                        itemIndex,
                                        [](size_t row, size_t item) noexcept
    {
        ++Detail::Work().popups.comboBoxPopupRowsRead;
        return row < item;
    });
    if (found == _popupItemIndices.end() || *found != itemIndex)
    {
        return std::nullopt;
    }

    return static_cast<size_t>(found - _popupItemIndices.begin());
}

std::optional<size_t> ComboBox::FindTypeaheadMatch(std::wstring_view prefix) const noexcept
{
    if (prefix.empty())
    {
        return std::nullopt;
    }

    const size_t itemCount = GetPopupItemCount();
    if (itemCount == 0u)
    {
        return std::nullopt;
    }

    const std::optional<size_t> currentPopupListIndex = _selectedIndex ? FindPopupListIndexForItem(_selectedIndex.value()) : std::nullopt;
    const size_t startIndex                           = currentPopupListIndex ? ((currentPopupListIndex.value() + 1u) % itemCount) : 0u;
    for (size_t offset = 0; offset < itemCount; ++offset)
    {
        const size_t popupListIndex = (startIndex + offset) % itemCount;
        const size_t itemIndex      = _popupItemIndices[popupListIndex];
        if (StartsWithInsensitive(_items[itemIndex].display, prefix) || StartsWithInsensitive(_items[itemIndex].value, prefix))
        {
            return itemIndex;
        }
    }

    return std::nullopt;
}

std::optional<size_t> ComboBox::HitTestPopupItem(D2D1_POINT_2F point) const noexcept
{
    if (! _open)
    {
        return std::nullopt;
    }

    const D2D1_RECT_F popup = GetPopupBounds();
    if (! PointInRect(popup, point))
    {
        return std::nullopt;
    }
    if (HasPopupScrollbar() && PointInRect(GetPopupScrollbarRect(), point))
    {
        return std::nullopt;
    }

    const float offset = point.y - (popup.top + kComboBoxPopupPaddingDip);
    if (offset < 0.0f)
    {
        return std::nullopt;
    }
    // The row at the point among the rows shown; below the last shown row (the bottom padding, an unfilled popup) is none.
    const Detail::ListExtents rows             = MakeComboPopupRows(GetPopupItemCount(), ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, GetHost()));
    const Detail::ListExtents::Range shownRows = ComboPopupShownRows(rows, _popupScrollIndex, GetPopupVisibleItemCount());
    const double position                      = shownRows.firstTop + static_cast<double>(offset);
    if (shownRows.first == shownRows.end || position >= rows.TopOf(shownRows.end))
    {
        return std::nullopt;
    }
    return GetPopupItemIndexAt(static_cast<size_t>(rows.ItemAt(position).index));
}

D2D1_RECT_F ComboBox::GetPopupScrollbarRect() const noexcept
{
    if (! HasPopupScrollbar())
    {
        return D2D1::RectF();
    }

    const D2D1_RECT_F popup = GetPopupBounds();
    return D2D1::RectF(popup.right - kScrollbarThicknessDip, popup.top + kComboBoxPopupPaddingDip, popup.right - 2.0f, popup.bottom - kComboBoxPopupPaddingDip);
}

D2D1_RECT_F ComboBox::GetPopupScrollbarThumbRect() const noexcept
{
    const D2D1_RECT_F track = GetPopupScrollbarRect();
    if (track.right <= track.left || track.bottom <= track.top)
    {
        return D2D1::RectF();
    }

    const size_t visibleCount = GetPopupVisibleItemCount();
    const size_t itemCount    = GetPopupItemCount();
    if (visibleCount == 0u || itemCount == 0u || itemCount <= visibleCount)
    {
        return D2D1::RectF();
    }

    const float trackHeight            = std::max(0.0f, track.bottom - track.top);
    const float minThumb               = std::min(kScrollbarMinThumbDip, trackHeight);
    const ComboPopupThumbRatios ratios = ComputeComboPopupThumbRatios(
        MakeComboPopupRows(itemCount, ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, GetHost())), _popupScrollIndex, visibleCount);
    const float thumbHeight = std::clamp(ratios.extent * trackHeight, minThumb, trackHeight);
    const float available   = std::max(0.0f, trackHeight - thumbHeight);
    const float thumbTop    = track.top + (ratios.position * available);
    return D2D1::RectF(track.left + 2.0f, thumbTop + 2.0f, track.right - 2.0f, thumbTop + thumbHeight - 2.0f);
}

D2D1_RECT_F ComboBox::GetPopupScrollbarThumbHitRect() const noexcept
{
    const D2D1_RECT_F track = GetPopupScrollbarRect();
    if (track.right <= track.left || track.bottom <= track.top)
    {
        return D2D1::RectF();
    }

    const size_t visibleCount = GetPopupVisibleItemCount();
    const size_t itemCount    = GetPopupItemCount();
    if (visibleCount == 0u || itemCount == 0u || itemCount <= visibleCount)
    {
        return D2D1::RectF();
    }

    const float trackHeight            = std::max(0.0f, track.bottom - track.top);
    const float minThumb               = std::min(kScrollbarMinThumbDip, trackHeight);
    const ComboPopupThumbRatios ratios = ComputeComboPopupThumbRatios(
        MakeComboPopupRows(itemCount, ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, GetHost())), _popupScrollIndex, visibleCount);
    const float thumbHeight = std::clamp(ratios.extent * trackHeight, minThumb, trackHeight);
    const float available   = std::max(0.0f, trackHeight - thumbHeight);
    const float thumbTop    = track.top + (ratios.position * available);
    return D2D1::RectF(track.left, thumbTop, track.right, thumbTop + thumbHeight);
}

D2D1_RECT_F ComboBox::GetPopupItemRect(size_t popupListIndex, const ControlHost* host) const noexcept
{
    // Arithmetic over the placement the last UpdatePopupLayout computed (paint, hit testing and input place it first).
    if (! _open)
    {
        return D2D1::RectF();
    }

    const ControlHost* resolvedHost            = host ? host : GetHost();
    const float itemHeightDip                  = ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, resolvedHost);
    const Detail::ListExtents rows             = MakeComboPopupRows(GetPopupItemCount(), itemHeightDip);
    const Detail::ListExtents::Range shownRows = ComboPopupShownRows(rows, _popupScrollIndex, GetPopupVisibleItemCount());
    if (popupListIndex < shownRows.first || popupListIndex >= shownRows.end)
    {
        return D2D1::RectF();
    }

    const D2D1_RECT_F popup          = GetPopupBounds();
    const bool drawScrollbar         = HasPopupScrollbar();
    const D2D1_RECT_F popupScrollbar = drawScrollbar ? GetPopupScrollbarRect() : D2D1::RectF();
    const float contentRight         = drawScrollbar ? std::max(popup.left + kComboBoxPopupPaddingDip, popupScrollbar.left - kComboBoxPopupPaddingDip)
                                                     : (popup.right - kComboBoxPopupPaddingDip);
    // The row's top relative to the first row shown: exact in double, so its float is the float product it was before.
    const float rowTop         = popup.top + kComboBoxPopupPaddingDip + static_cast<float>(rows.TopOf(popupListIndex) - shownRows.firstTop);
    const D2D1_RECT_F itemRect = D2D1::RectF(popup.left + kComboBoxPopupPaddingDip, rowTop, contentRight, rowTop + itemHeightDip);
    return resolvedHost ? SnapRectToPixel(*resolvedHost, itemRect) : itemRect;
}

D2D1_RECT_F ComboBox::GetPopupItemTextRect(size_t popupListIndex, const ControlHost* host) const noexcept
{
    const D2D1_RECT_F itemRect      = GetPopupItemRect(popupListIndex, host);
    const ControlHost* resolvedHost = host ? host : GetHost();
    std::optional<ThemePalette> defaultTheme;
    const ThemePalette& theme = resolvedHost ? resolvedHost->GetTheme() : defaultTheme.emplace(MakeDefaultThemePalette(false));
    const float leftInsetDip  = ResolveComboBoxPopupItemLeftInsetDip(theme);
    const float rightInsetDip = ResolveComboBoxPopupItemRightInsetDip(theme);
    return D2D1::RectF(itemRect.left + leftInsetDip, itemRect.top, itemRect.right - rightInsetDip, itemRect.bottom);
}

void ComboBox::DragPopupScrollbarThumb(D2D1_POINT_2F point) noexcept
{
    const size_t visibleCount = GetPopupVisibleItemCount();
    const size_t itemCount    = GetPopupItemCount();
    if (itemCount <= visibleCount || visibleCount == 0u)
    {
        _popupScrollIndex = 0u;
        return;
    }

    const D2D1_RECT_F track     = GetPopupScrollbarRect();
    const D2D1_RECT_F thumb     = GetPopupScrollbarThumbHitRect();
    const float thumbHeight     = std::max(0.0f, thumb.bottom - thumb.top);
    const float available       = std::max(0.0f, (track.bottom - track.top) - thumbHeight);
    const size_t maxScrollIndex = itemCount - visibleCount;
    if (available <= 0.0f || maxScrollIndex == 0u)
    {
        _popupScrollIndex = 0u;
        return;
    }

    const float thumbTop = std::clamp(point.y - _popupScrollbarDragOffsetDip, track.top, track.bottom - thumbHeight);
    const float ratio    = (thumbTop - track.top) / available;
    // The whole row nearest the thumb's share of the scrollable extent (a tie goes to the later row, as std::lround did).
    const Detail::ListExtents rows = MakeComboPopupRows(itemCount, ResolveComboPopupRowHeightDip(_minimumPopupItemHeightDip, GetHost()));
    const double scrollable        = Detail::ListAlignedScrollableExtent(rows, ComboPopupRowsExtent(rows, visibleCount));
    const uint64_t nearest         = Detail::SnapListOffset(rows, static_cast<double>(ratio) * scrollable, Detail::ListSnap::Nearest).index;
    _popupScrollIndex              = ClampComboPopupScrollIndex(rows, nearest, visibleCount);
}

D2D1_RECT_F ComboBox::GetPopupBounds() const noexcept
{
    if (_popupBounds.bottom > _popupBounds.top && _popupBounds.right > _popupBounds.left)
    {
        return _popupBounds;
    }

    const ControlHost* host   = GetHost();
    const float itemHeightDip = std::max(_minimumPopupItemHeightDip, host ? ResolveComboBoxItemHeightDip(host->GetTheme()) : kMenuItemHeightDip);
    const float height        = ComputeComboPopupHeightDip(GetPopupVisibleItemCount(), itemHeightDip);
    return D2D1::RectF(GetBounds().left, GetBounds().bottom + 2.0f, GetBounds().right, GetBounds().bottom + 2.0f + height);
}

D2D1_RECT_F ComboBox::GetDropButtonRect() const noexcept
{
    const ControlHost* host    = GetHost();
    const float buttonWidthDip = host ? ResolveComboBoxDropButtonWidthDip(host->GetTheme()) : ResolveComboBoxDropButtonWidthDip(MakeDefaultThemePalette(false));
    return D2D1::RectF(GetBounds().right - buttonWidthDip, GetBounds().top, GetBounds().right, GetBounds().bottom);
}

} // namespace DxUi
