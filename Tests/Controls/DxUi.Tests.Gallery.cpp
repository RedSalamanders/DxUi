#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.MenuPopupReadiness.h"
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.LayoutTransition.h"
#include "Controls/DxUi.PageTransition.h"
#include "Controls/DxUi.PreparedFlowchart.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <DxUi/RichImage.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dxgi.h>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace
{
using namespace DxUi;

constexpr float kGalleryWidthDip = 1600.0f;
constexpr float kMarginDip       = 24.0f;
constexpr float kGapDip          = 10.0f;
constexpr size_t kColumnCount    = 7u;
constexpr float kTileWidthDip = (kGalleryWidthDip - (kMarginDip * 2.0f) - (kGapDip * static_cast<float>(kColumnCount - 1u))) / static_cast<float>(kColumnCount);

[[nodiscard]] UINT DipsToPixelsCeil(const WindowHost& host, float dips) noexcept;
void ResizeClientArea(AttachedHostWindow& window, UINT widthPx, UINT heightPx);
[[nodiscard]] std::unique_ptr<Panel> BuildGalleryTransitionPage(const D2D1_RECT_F& content, bool second);
void AddComboItems(ComboBox& combo);

// The test process is not DPI aware, so every gallery window starts at 96 DPI. A scaled capture gives each host the
// requested DPI the way the system would, through WM_DPICHANGED, before the window is sized; 96 DPI sends nothing, so an
// unscaled capture is the gallery's original path.
void ApplyGalleryDpi(AttachedHostWindow& window, UINT dpi)
{
    if (dpi == USER_DEFAULT_SCREEN_DPI)
        return;
    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_DPICHANGED, MAKEWPARAM(dpi, dpi), 0, handled));
    Require(handled && window.Host().GetDpi() == static_cast<float>(dpi), "gallery host adopts the requested capture DPI");
}

// A menu popup takes the requested DPI from the same message; its suggested rectangle keeps its place.
[[nodiscard]] bool ApplyGalleryPopupDpi(HWND popupHwnd, UINT dpi)
{
    if (dpi == USER_DEFAULT_SCREEN_DPI)
        return true;
    ContextMenuPopupDebugState state{};
    if (! DebugGetContextMenuPopupState(popupHwnd, state))
        return false;
    if (state.dpi == dpi)
        return true;
    RECT suggested    = state.windowRectPx;
    DWORD_PTR ignored = 0u;
    if (SendMessageTimeoutW(popupHwnd,
                            WM_DPICHANGED,
                            MAKEWPARAM(static_cast<WORD>(dpi), static_cast<WORD>(dpi)),
                            reinterpret_cast<LPARAM>(&suggested),
                            SMTO_NORMAL,
                            2000u,
                            &ignored) == 0)
        return false;
    return DebugGetContextMenuPopupState(popupHwnd, state) && state.dpi == dpi;
}

[[nodiscard]] float ClampUnit(float value) noexcept
{
    return std::clamp(value, 0.0f, 1.0f);
}

[[nodiscard]] uint32_t PackArgbForGallery(const D2D1_COLOR_F& color) noexcept
{
    const auto toByte = [](float value) noexcept -> uint32_t { return static_cast<uint32_t>(std::clamp(std::lround(ClampUnit(value) * 255.0f), 0l, 255l)); };

    return (toByte(color.a) << 24u) | (toByte(color.r) << 16u) | (toByte(color.g) << 8u) | toByte(color.b);
}

struct GalleryTheme
{
    std::wstring name;
    std::wstring slug;
    ThemePalette palette;
};
[[nodiscard]] std::vector<GalleryTheme> BuildGalleryThemes()
{
    std::vector<GalleryTheme> themes;
    for (int i = 0; i < 5; ++i)
    {
        const bool dark       = i == 1 || i == 3 || i == 4;
        auto palette          = MakeDefaultThemePalette(dark);
        palette.reducedMotion = true;
        if (i == 2 || i == 3)
        {
            palette.rainbowMode = true;
        }
        if (i == 4)
        {
            ThemeColors colors{};
            colors.backgroundArgb          = 0xFF000000;
            colors.textArgb                = 0xFFFFFFFF;
            colors.selectionBackgroundArgb = 0xFF003B80;
            colors.selectionTextArgb       = 0xFFFFFFFF;
            colors.accentArgb              = 0xFFFFFF00;
            colors.darkMode                = TRUE;
            colors.darkBase                = TRUE;
            colors.highContrast            = TRUE;
            palette                        = MakeThemePalette(colors);
            palette.reducedMotion          = true;
        }
        const wchar_t* names[] = {L"Light", L"Dark", L"Rainbow light", L"Rainbow dark", L"High contrast"};
        const wchar_t* slugs[] = {L"light", L"dark", L"rainbow-light", L"rainbow-dark", L"high-contrast"};
        themes.push_back({names[i], slugs[i], palette});
    }
    return themes;
}

[[nodiscard]] HWND FindOwnedContextMenuPopupWindowByFirstItemText(HWND ownerHwnd, std::wstring_view firstItemText)
{
    HWND popupHwnd = nullptr;
    while ((popupHwnd = FindWindowExW(nullptr, popupHwnd, L"DxUi_ContextMenu", nullptr)) != nullptr)
    {
        if (! IsReadyOwnedContextMenuPopupWindow(popupHwnd, ownerHwnd))
        {
            continue;
        }

        std::wstring popupFirstItemText;
        if (DebugGetContextMenuPopupItemText(popupHwnd, 0u, popupFirstItemText) && std::wstring_view(popupFirstItemText) == firstItemText)
        {
            return popupHwnd;
        }
    }

    return nullptr;
}

[[nodiscard]] HWND WaitForOwnedContextMenuPopupWindowByFirstItemText(HWND ownerHwnd,
                                                                     std::wstring_view firstItemText,
                                                                     std::chrono::milliseconds timeout = std::chrono::seconds(10))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        if (HWND popupHwnd = FindOwnedContextMenuPopupWindowByFirstItemText(ownerHwnd, firstItemText))
        {
            return popupHwnd;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);

    return nullptr;
}

void DismissGalleryPopupChain(HWND ownerHwnd) noexcept
{
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        HWND popupHwnd               = nullptr;
        const DWORD currentProcessId = GetCurrentProcessId();
        bool dismissed               = false;
        while ((popupHwnd = FindWindowExW(nullptr, popupHwnd, L"DxUi_ContextMenu", nullptr)) != nullptr)
        {
            DWORD popupProcessId = 0u;
            static_cast<void>(GetWindowThreadProcessId(popupHwnd, &popupProcessId));
            if (popupProcessId == currentProcessId && GetWindow(popupHwnd, GW_OWNER) == ownerHwnd)
            {
                PostMessageW(popupHwnd, WM_KEYDOWN, VK_ESCAPE, 0);
                dismissed = true;
                break;
            }
        }

        if (! dismissed)
        {
            break;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
}

template <typename TPredicate>
[[nodiscard]] bool WaitForContextMenuPopupState(HWND popupHwnd,
                                                TPredicate&& predicate,
                                                ContextMenuPopupDebugState& outState,
                                                std::chrono::milliseconds timeout = std::chrono::milliseconds(1200))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        if (DebugGetContextMenuPopupState(popupHwnd, outState) && predicate(outState))
        {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);

    return false;
}

[[nodiscard]] bool HasPaintedPopupContent(const WindowHostBitmapCapture& capture) noexcept
{
    // A shown popup can still expose a newly allocated transparent surface before its first completed paint.
    // Menu content is opaque; require a meaningful painted area instead of accepting only allocated dimensions.
    size_t opaquePixels = 0;
    const size_t pixels = static_cast<size_t>(capture.widthPx) * capture.heightPx;
    if (pixels == 0 || capture.bgraPixels.size() != pixels * 4u)
        return false;
    for (size_t i = 3; i < capture.bgraPixels.size(); i += 4)
        if (capture.bgraPixels[i] >= 128u)
            ++opaquePixels;
    return opaquePixels >= pixels / 4u;
}
[[nodiscard]] bool WaitForContextMenuPopupBitmapCapture(HWND popupHwnd,
                                                        WindowHostBitmapCapture& outCapture,
                                                        std::chrono::milliseconds timeout = std::chrono::milliseconds(1200))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        // The hidden measurement HWND already has a bitmap. Inspect only the shown, sized popup.
        // Capture dimensions are physical pixels; the driver thread's client rectangle can be DPI-virtualized.
        if (IsWindowVisible(popupHwnd) && DebugCaptureContextMenuPopupBitmap(popupHwnd, outCapture) && outCapture.widthPx > 1u && outCapture.heightPx > 1u &&
            HasPaintedPopupContent(outCapture))
        {
            // Diagnostics: a menu popup is a real window on the desktop, so the person's pointer can hover a row of it.
            ContextMenuPopupDebugState state{};
            POINT cursor{};
            if (DebugGetContextMenuPopupState(popupHwnd, state) && state.hoveredIndex && GetCursorPos(&cursor))
                std::cerr << std::format("  [GALLERY] the captured menu popup has row {} hovered (pointer at {},{}; popup at {},{}-{},{})\n",
                                         *state.hoveredIndex,
                                         cursor.x,
                                         cursor.y,
                                         state.windowRectPx.left,
                                         state.windowRectPx.top,
                                         state.windowRectPx.right,
                                         state.windowRectPx.bottom);
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    } while (std::chrono::steady_clock::now() < deadline);

    return false;
}

void CopyCaptureInto(WindowHostBitmapCapture& destination, const WindowHostBitmapCapture& source, UINT leftPx, UINT topPx)
{
    Require(leftPx <= destination.widthPx && topPx <= destination.heightPx, "gallery popup capture destination origin is in range");
    const UINT copyWidthPx  = std::min(source.widthPx, destination.widthPx - leftPx);
    const UINT copyHeightPx = std::min(source.heightPx, destination.heightPx - topPx);
    for (UINT row = 0u; row < copyHeightPx; ++row)
    {
        const size_t sourceOffset      = static_cast<size_t>(row) * static_cast<size_t>(source.widthPx) * 4u;
        const size_t destinationOffset = ((static_cast<size_t>(topPx + row) * static_cast<size_t>(destination.widthPx)) + static_cast<size_t>(leftPx)) * 4u;
        std::copy_n(source.bgraPixels.data() + sourceOffset, static_cast<size_t>(copyWidthPx) * 4u, destination.bgraPixels.data() + destinationOffset);
    }
}

[[nodiscard]] WindowHostBitmapCapture CombinePopupCapturesHorizontally(const WindowHostBitmapCapture& rootCapture,
                                                                       const WindowHostBitmapCapture& submenuCapture)
{
    Require(rootCapture.widthPx > 0u && rootCapture.heightPx > 0u, "gallery root menu capture is non-empty before combining");
    Require(submenuCapture.widthPx > 0u && submenuCapture.heightPx > 0u, "gallery submenu capture is non-empty before combining");

    constexpr UINT kOverlapPx = 10u;
    WindowHostBitmapCapture combined;
    combined.widthPx  = rootCapture.widthPx + submenuCapture.widthPx - std::min(kOverlapPx, rootCapture.widthPx);
    combined.heightPx = std::max(rootCapture.heightPx, submenuCapture.heightPx);
    combined.bgraPixels.assign(static_cast<size_t>(combined.widthPx) * static_cast<size_t>(combined.heightPx) * 4u, 0u);

    CopyCaptureInto(combined, rootCapture, 0u, 0u);
    CopyCaptureInto(combined, submenuCapture, rootCapture.widthPx - std::min(kOverlapPx, rootCapture.widthPx), 0u);
    return combined;
}

[[nodiscard]] WindowHostBitmapCapture CaptureMenuPopupBitmapForGallery(const ThemePalette& theme,
                                                                       const std::vector<MenuFlyoutItem>& items,
                                                                       std::wstring_view firstItemText,
                                                                       UINT dpi,
                                                                       std::optional<size_t> submenuItemIndex = std::nullopt,
                                                                       std::wstring_view submenuFirstItemText = {})
{
    // A popup is a real window on the desktop: the picture must not depend on where the person's pointer rests.
    Detail::SetMenuPopupsIgnorePointerForTest(true);
    const auto restorePointer = wil::scope_exit([]() noexcept { Detail::SetMenuPopupsIgnorePointerForTest(false); });

    AttachedHostWindow ownerWindow;
    SetWindowPos(ownerWindow.Hwnd(), nullptr, 120, 120, 420, 280, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(ownerWindow.Hwnd(), SW_SHOWNOACTIVATE);
    ownerWindow.PumpMessages();

    WindowHostBitmapCapture capture;
    std::string driverFailure;
    std::atomic<bool> menuEnded{false};
    std::thread driver([&]
    {
        // `ContextMenu::Show` runs its own loop on the test's thread until its popup closes, so the driver closes the popup on
        // every way out, one that shows after a wait below gave up included: it asks again until the test's thread says the
        // menu ended. A capture that fails then fails by its name at once, where it used to hold the run until the watchdog.
        const auto dismissPopup  = wil::scope_exit([&]() noexcept
        {
            while (! menuEnded.load())
            {
                DismissGalleryPopupChain(ownerWindow.Hwnd());
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
        });
        const HWND rootPopupHwnd = WaitForOwnedContextMenuPopupWindowByFirstItemText(ownerWindow.Hwnd(), firstItemText);
        if (! rootPopupHwnd)
        {
            driverFailure = "gallery menu popup window appears";
            return;
        }
        const auto noHoveredRow = [](HWND popupHwnd)
        {
            ContextMenuPopupDebugState state{};
            return DebugGetContextMenuPopupState(popupHwnd, state) && ! state.hoveredIndex;
        };

        if (dpi != USER_DEFAULT_SCREEN_DPI)
        {
            ContextMenuPopupDebugState shownState{};
            if (! WaitForContextMenuPopupState(rootPopupHwnd,
                                               [](const ContextMenuPopupDebugState& state) noexcept
            { return state.visibleWidthDip > 0.0f && state.visibleHeightDip > 0.0f; },
                                               shownState) ||
                ! ApplyGalleryPopupDpi(rootPopupHwnd, dpi))
            {
                driverFailure = "gallery menu popup adopts the requested capture DPI";
                return;
            }
        }

        if (submenuItemIndex.has_value())
        {
            ContextMenuPopupDebugState rootState{};
            if (! WaitForContextMenuPopupState(rootPopupHwnd, [](const ContextMenuPopupDebugState& state) noexcept {
                return state.visibleWidthDip > 0.0f && state.visibleHeightDip > 0.0f;
            }, rootState))
            {
                driverFailure = "gallery submenu root popup exposes geometry";
                return;
            }

            for (size_t index = 0u; index <= submenuItemIndex.value(); ++index)
            {
                PostMessageW(rootPopupHwnd, WM_KEYDOWN, VK_DOWN, 0);
            }
            if (! WaitForContextMenuPopupState(rootPopupHwnd, [&](const ContextMenuPopupDebugState& state) noexcept {
                return state.keyboardIndex.has_value() && state.keyboardIndex.value() == submenuItemIndex.value();
            }, rootState))
            {
                driverFailure = "gallery submenu root popup focuses requested item";
                return;
            }

            PostMessageW(rootPopupHwnd, WM_KEYDOWN, VK_RIGHT, 0);

            const HWND submenuHwnd = WaitForOwnedContextMenuPopupWindowByFirstItemText(ownerWindow.Hwnd(), submenuFirstItemText);
            if (! submenuHwnd)
            {
                driverFailure = "gallery submenu popup window appears";
                return;
            }
            if (! ApplyGalleryPopupDpi(submenuHwnd, dpi))
            {
                driverFailure = "gallery submenu popup adopts the requested capture DPI";
                return;
            }

            WindowHostBitmapCapture rootCapture;
            WindowHostBitmapCapture submenuCapture;
            if (! WaitForContextMenuPopupBitmapCapture(rootPopupHwnd, rootCapture) || ! WaitForContextMenuPopupBitmapCapture(submenuHwnd, submenuCapture))
            {
                driverFailure = "gallery submenu bitmap captures succeed";
                return;
            }

            if (! noHoveredRow(rootPopupHwnd) || ! noHoveredRow(submenuHwnd))
            {
                driverFailure = "gallery submenu popups are captured with no hovered row";
                return;
            }

            capture = CombinePopupCapturesHorizontally(rootCapture, submenuCapture);
            return;
        }

        if (! WaitForContextMenuPopupBitmapCapture(rootPopupHwnd, capture))
        {
            driverFailure = "gallery menu popup bitmap capture succeeds";
        }
        else if (! noHoveredRow(rootPopupHwnd))
        {
            driverFailure = "gallery menu popup is captured with no hovered row";
        }
    });

    const std::optional<int> result = ContextMenu::Show(ownerWindow.Hwnd(), POINT{180, 180}, items, theme);
    menuEnded.store(true);
    driver.join();

    Require(driverFailure.empty(), driverFailure.c_str());
    Require(! result.has_value(), "gallery menu capture closes without invoking a command");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "gallery menu popup capture is non-empty");
    return capture;
}

[[nodiscard]] std::vector<MenuFlyoutItem> BuildButtonDropDownMenuItems()
{
    return {
        MenuFlyoutItem{.text = L"Open", .acceleratorText = L"Enter", .iconGlyph = L"\xE8E5", .commandId = 4101},
        MenuFlyoutItem{.kind = MenuItemKind::Toggle, .text = L"Show hidden files", .iconGlyph = L"\xE8A5", .checked = true, .commandId = 4102},
        MenuFlyoutItem{.kind = MenuItemKind::Separator},
        MenuFlyoutItem{.text = L"Unavailable action", .iconGlyph = L"\xE711", .enabled = false, .commandId = 4103},
    };
}

[[nodiscard]] std::vector<MenuFlyoutItem> BuildButtonSplitMenuItems()
{
    return {
        MenuFlyoutItem{.text = L"Run normally", .acceleratorText = L"Ctrl+R", .iconGlyph = L"\xE768", .commandId = 4201},
        MenuFlyoutItem{.text = L"Run as administrator", .iconGlyph = L"\xE83D", .commandId = 4202},
        MenuFlyoutItem{.kind = MenuItemKind::Toggle, .text = L"Remember choice", .checked = true, .commandId = 4203},
    };
}

[[nodiscard]] std::vector<MenuFlyoutItem> BuildStatefulSubmenuItems()
{
    return {
        MenuFlyoutItem{.text            = L"Open With",
                       .acceleratorText = L"Ctrl+Enter",
                       .iconGlyph       = L"\xE8A7",
                       .commandId       = 4301,
                       .children =
                           {
                               MenuFlyoutItem{.text = L"Internal Viewer", .iconGlyph = L"\xE890", .commandId = 4311},
                               MenuFlyoutItem{.kind = MenuItemKind::Radio, .text = L"Text Editor", .iconGlyph = L"\xE70F", .checked = true, .commandId = 4312},
                               MenuFlyoutItem{.text = L"External Tool", .iconGlyph = L"\xE8B7", .enabled = false, .commandId = 4313},
                           }},
        MenuFlyoutItem{.kind = MenuItemKind::Toggle, .text = L"Preview pane", .iconGlyph = L"\xE8A5", .checked = true, .commandId = 4302},
        MenuFlyoutItem{.kind = MenuItemKind::Radio, .text = L"Sort by name", .iconGlyph = L"\xE8CB", .checked = true, .commandId = 4303},
        MenuFlyoutItem{.kind = MenuItemKind::Separator},
        MenuFlyoutItem{.text = L"Disabled command", .iconGlyph = L"\xE711", .enabled = false, .commandId = 4304},
    };
}

[[nodiscard]] WindowHostBitmapCapture CaptureComboBoxOpenBitmapForGallery(
    const ThemePalette& theme, ComboBoxVariant variant, bool editable, UINT dpi, bool contentBehind = false)
{
    AttachedHostWindow window;
    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), 190.0f), DipsToPixelsCeil(window.Host(), 174.0f));
    window.Host().SetTheme(theme);

    auto root = std::make_unique<Panel>();
    if (contentBehind)
    {
        // W5.12: text under the list, which a blurred material shows through it.
        for (int line = 0; line < 6; ++line)
        {
            auto* behind = root->AddChild<Label>(line % 2 == 0 ? L"Text behind the open list" : L"shows through its material");
            behind->SetBounds(D2D1::RectF(4.0f, 40.0f + 21.0f * static_cast<float>(line), 186.0f, 60.0f + 21.0f * static_cast<float>(line)));
        }
    }
    auto* combo = root->AddChild<ComboBox>();
    combo->SetItems({
        ComboBox::Item{L"system", L"System"},
        ComboBox::Item{L"light", L"Light"},
        ComboBox::Item{L"dark", L"Dark"},
        ComboBox::Item{L"rainbow", L"Rainbow"},
    });
    combo->SetSelectedIndex(1u);
    combo->SetVariant(variant);
    combo->SetMaxVisibleItems(4u);
    if (variant == ComboBoxVariant::Modern)
        combo->SetMinimumPopupItemHeight(48.0f);
    combo->SetEditable(editable);
    if (editable)
    {
        combo->SetText({});
        combo->SetPlaceholder(L"Type to filter");
    }
    combo->SetBounds(D2D1::RectF(1.0f, 1.0f, 189.0f, 33.0f));
    window.Host().SetRoot(std::move(root));

    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();

    const D2D1_RECT_F bounds = combo->GetBounds();
    Require(combo->OnMouseDown(window.Host(), D2D1::Point2F(bounds.right - 8.0f, (bounds.top + bounds.bottom) * 0.5f), false, 0u),
            "gallery combo opens for bitmap capture");
    Require(combo->DebugIsPopupOpen(), "gallery combo popup is open before bitmap capture");

    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages();

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "gallery combo open bitmap capture succeeds");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "gallery combo open capture is non-empty");
    return capture;
}

// A focused TextField in a host of its own (the sheet's one focus belongs to the rich editor), editable or read-only, with
// a frozen caret phase: the caret clock's blink time is INFINITE through the host's test seam, so the caret is drawn in its
// shown phase whenever the capture runs (W3.2). Logical focus only: no native focus transfer, no activation.
// The width a one-column tile gives its content (GalleryFlow::Next insets it 12 DIP each side): the capture is drawn unscaled.
constexpr float kGalleryFieldWidthDip = kTileWidthDip - 24.0f;
[[nodiscard]] WindowHostBitmapCapture CaptureFocusedTextFieldBitmapForGallery(const ThemePalette& theme, bool readOnly, UINT dpi)
{
    AttachedHostWindow window;
    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), kGalleryFieldWidthDip), DipsToPixelsCeil(window.Host(), 34.0f));
    window.Host().SetTheme(theme);
    window.Host().DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u});

    auto root   = std::make_unique<Panel>();
    auto* field = root->AddChild<TextField>(readOnly ? L"Read-only value" : L"Search text");
    field->SetReadOnly(readOnly);
    field->SetBounds(D2D1::RectF(0.0f, 1.0f, kGalleryFieldWidthDip, 33.0f));
    window.Host().SetRoot(std::move(root));

    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(100u);
    window.Host().SetFocusControl(field, false);
    Require(field->HasFocus() && field->DebugIsCaretVisible() && window.Host().DebugGetFrameScheduleWakeForTest().kind == 0u,
            "gallery focused field shows its steady caret with nothing scheduled");

    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages(100u);

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "gallery focused field bitmap capture succeeds");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "gallery focused field capture is non-empty");
    return capture;
}

// A page change under the Reduce form of reduced motion, half way through its fade (W5.14), in a host of its own: both pages
// at one place, one fading out and one fading in, with no slide and no connected element in flight. The theme selects the
// form, as an application's does: the page transition mode seam, one value for the whole process, is not set while this runs.
// The seam freezes a share of the transition's TIME, and curve.fade (cubic-bezier(0.55, 0.55, 0, 1)) is half way at 28% of
// its time: at half its time the leaving page is already at 8%, a trace.
constexpr float kGalleryReducedPageChangeTimeShare = 0.28f;
constexpr float kGalleryTransitionHeightDip        = 50.0f; // what a tile of the default height gives its content (GalleryFlow::Next)
[[nodiscard]] WindowHostBitmapCapture CaptureReducedPageChangeBitmapForGallery(const ThemePalette& theme, UINT dpi)
{
    ThemePalette reduced      = theme;
    reduced.reducedMotion     = true;
    reduced.reducedMotionForm = MotionMode::Reduce;

    AttachedHostWindow window;
    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), kGalleryFieldWidthDip), DipsToPixelsCeil(window.Host(), kGalleryTransitionHeightDip));
    window.Host().SetTheme(reduced);

    // The tile's card lies behind the pages here too, its border outside the window.
    const D2D1_RECT_F content = D2D1::RectF(0.0f, 0.0f, kGalleryFieldWidthDip, kGalleryTransitionHeightDip);
    auto root                 = std::make_unique<Panel>();
    auto* card                = root->AddChild<CardPanel>();
    card->SetBounds(D2D1::RectF(content.left - 12.0f, content.top - 10.0f, content.right + 12.0f, content.bottom + 36.0f));
    auto* pageHost = root->AddChild<PageHost>();
    pageHost->SetBounds(content);
    pageHost->SetPage(BuildGalleryTransitionPage(content, false));
    window.Host().SetRoot(std::move(root));

    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();

    pageHost->SetPage(BuildGalleryTransitionPage(content, true), L"hero");
    Require(pageHost->HasActiveTransition(), "gallery PageHost / Transition (Reduce) tile starts its cross-fade");
    pageHost->DebugFreezeTransitionProgress(kGalleryReducedPageChangeTimeShare);
    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages();

    const PageHostDebugState state = pageHost->DebugGetTransitionState(GetTickCount64());
    Require(state.active && ! state.hasConnectedAnimation && state.incomingOffsetXDip == 0.0f && state.outgoingOffsetXDip == 0.0f &&
                state.incomingOpacity > 0.0f && state.incomingOpacity < 1.0f && state.outgoingOpacity > 0.0f && state.outgoingOpacity < 1.0f,
            "gallery PageHost / Transition (Reduce) tile shows both pages part faded at one place, with no flight");

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "gallery PageHost / Transition (Reduce) bitmap capture succeeds");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "gallery PageHost / Transition (Reduce) capture is non-empty");
    return capture;
}

// A TabControl with its first tab held in mid-drag (W5.9), in a host of its own: one window has one mouse capture, and each
// drag needs it. The tile's own calls press the tab and move it past the second one, so nothing depends on the machine's
// pointer. The gallery's themes reduce motion: the passed tab is in its new place at once, and the lifted picture follows
// the pointer without a tick, so no time enters the picture. A multiple of 4 DIP is a whole number of pixels at every
// scale the gallery renders: with this size, at such a place, the sheet draws the capture pixel for pixel.
constexpr float kGalleryDraggedTabsWidthDip   = 404.0f;
constexpr float kGalleryDraggedTabsHeightDip  = 84.0f;
constexpr float kGalleryDraggedTabPastSlotDip = 44.0f; // wider than the reach of the picture's shadow, so the gap shows the strip
struct GalleryDraggedTabCapture
{
    WindowHostBitmapCapture pixels;
    D2D1_RECT_F pictureDip = D2D1::RectF();
    D2D1_RECT_F slotDip    = D2D1::RectF();
};
[[nodiscard]] GalleryDraggedTabCapture CaptureDraggedTabForGallery(const ThemePalette& theme, bool rightToLeft, UINT dpi)
{
    AttachedHostWindow window;
    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), kGalleryDraggedTabsWidthDip), DipsToPixelsCeil(window.Host(), kGalleryDraggedTabsHeightDip));
    window.Host().SetTheme(theme);

    // The tile's card lies behind the tabs here too, its border outside the window.
    const D2D1_RECT_F content = D2D1::RectF(0.0f, 0.0f, kGalleryDraggedTabsWidthDip, kGalleryDraggedTabsHeightDip);
    auto root                 = std::make_unique<Panel>();
    auto* card                = root->AddChild<CardPanel>();
    card->SetBounds(D2D1::RectF(content.left - 12.0f, content.top - 10.0f, content.right + 12.0f, content.bottom + 36.0f));
    auto* tabs = root->AddChild<TabControl>();
    tabs->SetBounds(content);
    tabs->AddTab<Label>(L"Overview", L"Overview page");
    tabs->AddTab<Label>(L"Details", L"Details page");
    tabs->AddTab<Label>(L"Activity", L"Activity page");
    tabs->AddTab<Label>(L"Diagnostics", L"Diagnostics page");
    tabs->SetTabReorderingEnabled(true);
    tabs->SetFlowDirection(rightToLeft ? FlowDirection::RightToLeft : FlowDirection::LeftToRight);
    window.Host().SetRoot(std::move(root));

    // The picture is made only of a strip that was painted: a condition, with the test watchdog as its only limit.
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(100u);
    while (window.Host().DebugGetRenderCount() == 0u)
    {
        RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        window.PumpMessages(100u);
    }
    window.Host().SetFocusControl(tabs, false); // the press finds the focus there: no native focus transfer

    const D2D1_RECT_F first  = tabs->DebugGetTabRect(0u);
    const D2D1_RECT_F second = tabs->DebugGetTabRect(1u);
    // From the first slot to the second one, as the strip shows it once the second tab has moved aside, and on past it.
    const float moved = rightToLeft ? second.left - first.left - kGalleryDraggedTabPastSlotDip : second.right - first.right + kGalleryDraggedTabPastSlotDip;
    const D2D1_POINT_2F grab = D2D1::Point2F((first.left + first.right) * 0.5f, (first.top + first.bottom) * 0.5f);
    static_cast<void>(tabs->OnMouseDown(window.Host(), grab, false, MK_LBUTTON));
    static_cast<void>(tabs->OnMouseMove(window.Host(), D2D1::Point2F(grab.x + (moved * 0.5f), grab.y), MK_LBUTTON));
    static_cast<void>(tabs->OnMouseMove(window.Host(), D2D1::Point2F(grab.x + moved, grab.y), MK_LBUTTON));
    do
    {
        RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        window.PumpMessages(100u);
    } while (PageTransitionAccess::TabLiftedPictureBytes(*tabs) == 0u);

    GalleryDraggedTabCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture.pixels), "gallery TabControl / Reorder drag bitmap capture succeeds");
    Require(capture.pixels.widthPx > 0u && capture.pixels.heightPx > 0u && ! capture.pixels.bgraPixels.empty(),
            "gallery TabControl / Reorder drag capture is non-empty");
    capture.pictureDip = PageTransitionAccess::TabLiftedPictureRect(*tabs);
    capture.slotDip    = tabs->DebugGetTabRect(0u);
    Require(std::abs(capture.pictureDip.left - first.left - moved) <= 1.0f, "gallery TabControl / Reorder drag tile shows its picture where the drag put it");
    Require(std::abs(std::abs(capture.pictureDip.left - capture.slotDip.left) - kGalleryDraggedTabPastSlotDip) <= 1.0f,
            "gallery TabControl / Reorder drag tile shows its picture past the slot it would drop in");
    return capture;
}

// ---- Motions held half way (W5.4) ----------------------------------------------------------------------------------------
//
// Each of these tiles shows one motion of a control at half its progress, in a host of its own. The gallery's themes remove
// motion, which lands every change at once, so the host's theme plays motion in full; its animation clock is stopped, and the
// motion probe holds what a paint samples at one half, so no time enters the picture. In High Contrast a colour lands at once
// (W5.14), and so do the row looks of a list, a Tree and a Grid in rainbow mode: there the tile shows the look after the change.

// A place in a moving part, named, with its colour before the change, held half way, and once the change has settled.
struct GalleryMotionPoint
{
    std::string_view name;
    D2D1_POINT_2F dip = D2D1::Point2F();
    uint32_t from     = 0u;
    uint32_t held     = 0u;
    uint32_t to       = 0u;
};
struct GalleryHeldMotionCapture
{
    WindowHostBitmapCapture pixels;
    std::vector<GalleryMotionPoint> points;
    bool started = false; // the change started a motion (false: it landed at once)
};

[[nodiscard]] uint32_t GalleryCapturePixel(const WindowHostBitmapCapture& capture, D2D1_POINT_2F dip, UINT dpi)
{
    const float scale = static_cast<float>(dpi) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
    const long x      = static_cast<long>(std::floor(dip.x * scale));
    const long y      = static_cast<long>(std::floor(dip.y * scale));
    Require(x >= 0 && y >= 0 && x < static_cast<long>(capture.widthPx) && y < static_cast<long>(capture.heightPx),
            "a checked pixel of a gallery capture lies within it");
    const uint8_t* const bgra = capture.bgraPixels.data() + ((static_cast<size_t>(y) * capture.widthPx + static_cast<size_t>(x)) * 4u);
    return (static_cast<uint32_t>(bgra[2]) << 16u) | (static_cast<uint32_t>(bgra[1]) << 8u) | bgra[0];
}

// The host's own pointer move, dispatched at once (the host holds a frame credit). The move asks Windows to tell when the mouse
// leaves the window, where the real pointer never is: that request and its answer are taken back, so the tile's hover stays.
void MoveGalleryPointer(WindowHost& host, D2D1_POINT_2F dip)
{
    const HWND hwnd = host.GetHwnd();
    Require(AwaitFrameCreditForTest(host), "a gallery tile's pointer move finds a frame credit");
    bool handled = false;
    const auto x = static_cast<WORD>(std::lround(host.DipsToPixels(dip.x)));
    const auto y = static_cast<WORD>(std::lround(host.DipsToPixels(dip.y)));
    static_cast<void>(host.HandleMessage(hwnd, WM_MOUSEMOVE, 0u, MAKELPARAM(x, y), handled));
    TRACKMOUSEEVENT tracked{.cbSize = sizeof(TRACKMOUSEEVENT), .dwFlags = TME_LEAVE | TME_CANCEL, .hwndTrack = hwnd, .dwHoverTime = 0u};
    TrackMouseEvent(&tracked);
    MSG leave{};
    while (PeekMessageW(&leave, hwnd, WM_MOUSELEAVE, WM_MOUSELEAVE, PM_REMOVE) != FALSE)
    {
    }
}

// The clock at `clockMs`, and the host painted and ticked until it schedules nothing: a condition, with the test watchdog as
// its only limit.
void SettleGalleryMotion(AttachedHostWindow& window, uint64_t clockMs)
{
    window.Host().DebugSetAnimationClockForTest(clockMs);
    do
    {
        RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        window.PumpMessages(100u);
    } while (window.Host().DebugGetRenderCount() == 0u || window.Host().DebugGetFrameScheduleWakeForTest().kind != 0u);
}

// `build(root)` fills the host's root, `ready(host)` brings the painted control to its look before the change, and
// `change(host)` changes it and returns the places to read. The looks at both ends are captured only `withEnds`.
template <typename Build, typename Ready, typename Change>
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldMotionForGallery(
    const ThemePalette& theme, UINT dpi, D2D1_SIZE_F sizeDip, bool withEnds, const Build& build, const Ready& ready, const Change& change)
{
    constexpr uint64_t kBuiltMs  = 1'000u;
    constexpr uint64_t kReadyMs  = 11'000u;
    constexpr uint64_t kLandedMs = 21'000u;

    ThemePalette moving  = theme;
    moving.reducedMotion = false;

    AttachedHostWindow window;
    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), sizeDip.width), DipsToPixelsCeil(window.Host(), sizeDip.height));
    window.Host().SetTheme(moving);
    window.Host().DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{INFINITE, 0u});

    // The tile's card lies behind the control here too, its border outside the window.
    auto root  = std::make_unique<Panel>();
    auto* card = root->AddChild<CardPanel>();
    card->SetBounds(D2D1::RectF(-12.0f, -10.0f, sizeDip.width + 12.0f, sizeDip.height + 36.0f));
    build(*root);
    window.Host().SetRoot(std::move(root));
    window.Host().DebugSetAnimationClockForTest(kBuiltMs);
    window.Host().DebugSetAnimationClockOwnsWakesForTest(true); // no tick at the machine's own time
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(100u);
    SettleGalleryMotion(window, kBuiltMs);
    ready(window.Host());
    SettleGalleryMotion(window, kReadyMs);

    const auto capture = [&window](WindowHostBitmapCapture& out)
    {
        Require(window.Host().DebugCaptureBitmap(out) && out.widthPx > 0u && out.heightPx > 0u && ! out.bgraPixels.empty(),
                "a gallery tile of a motion held half way is captured");
    };
    WindowHostBitmapCapture before;
    if (withEnds)
        capture(before);

    GalleryHeldMotionCapture tile;
    {
        Detail::MotionProbe probe;
        Detail::MotionProbe* const previous = Detail::InstallMotionProbe(&probe);
        const auto restoreProbe             = wil::scope_exit([previous]() noexcept { Detail::InstallMotionProbe(previous); });
        tile.points                         = change(window.Host());
        probe.frozenProgress                = 0.5f;
        capture(tile.pixels);
        Require(probe.count <= Detail::MotionProbe::kCapacity, "the motion probe kept every start of a gallery tile");
        tile.started = std::ranges::any_of(std::span(probe.starts).first(probe.count), [](const auto& start) noexcept { return ! start.landed; });
    }
    if (withEnds)
    {
        SettleGalleryMotion(window, kLandedMs);
        WindowHostBitmapCapture after;
        capture(after);
        for (GalleryMotionPoint& point : tile.points)
        {
            point.from = GalleryCapturePixel(before, point.dip, dpi);
            point.held = GalleryCapturePixel(tile.pixels, point.dip, dpi);
            point.to   = GalleryCapturePixel(after, point.dip, dpi);
        }
    }
    return tile;
}

// The `ready` of a control whose look before the change is the one it was built with.
void LeaveGalleryAsBuilt(WindowHost&) noexcept
{
}

// The pointer comes onto a ComboBox's field: its fill and its border.
constexpr D2D1_SIZE_F kGalleryHeldFieldSizeDip{184.0f, 44.0f};
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldComboHoverForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr D2D1_RECT_F kField{2.0f, 6.0f, 182.0f, 38.0f};
    ComboBox* combo  = nullptr;
    const auto build = [&](Panel& root)
    {
        combo = root.AddChild<ComboBox>();
        AddComboItems(*combo);
        combo->SetVariant(ComboBoxVariant::Window);
        combo->SetBounds(kField);
    };
    const auto hover = [&](WindowHost& host)
    {
        MoveGalleryPointer(host, D2D1::Point2F(100.0f, 22.0f));
        Require(combo->IsHovered(), "the pointer hovers the gallery's ComboBox");
        return std::vector<GalleryMotionPoint>{{.name = "border", .dip = D2D1::Point2F(kField.left + 0.25f, 22.0f)},
                                               {.name = "fill", .dip = D2D1::Point2F(110.0f, 22.0f)}};
    };
    return CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldFieldSizeDip, withEnds, build, LeaveGalleryAsBuilt, hover);
}

// The highlight of a ComboBox's open list passes from one row to the next, under the plain material: under a blurred one it
// lands at once.
constexpr D2D1_SIZE_F kGalleryHeldListSizeDip{184.0f, 184.0f};
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldComboHighlightForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr size_t kLeftRow    = 2u;
    constexpr size_t kReachedRow = 3u;
    ThemePalette plain           = theme;
    plain.overlayMaterial        = OverlayMaterial::Solid;
    ComboBox* combo              = nullptr;
    const auto pointAt           = [&combo](WindowHost& host, size_t row)
    {
        const D2D1_RECT_F rect = combo->DebugGetPopupItemRect(row, &host);
        MoveGalleryPointer(host, D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f));
        Require(combo->DebugGetHoveredPopupIndex() == row, "the pointer highlights the row of the gallery's open list");
    };
    const auto build = [&](Panel& root)
    {
        combo = root.AddChild<ComboBox>();
        AddComboItems(*combo);
        combo->SetVariant(ComboBoxVariant::Window);
        combo->SetSelectedIndex(0u); // its own fill is away from the two rows that move
        combo->SetMaxVisibleItems(4u);
        combo->SetBounds(D2D1::RectF(8.0f, 2.0f, 176.0f, 34.0f));
    };
    const auto open = [&](WindowHost& host)
    {
        const D2D1_RECT_F bounds = combo->GetBounds();
        Require(combo->OnMouseDown(host, D2D1::Point2F(bounds.right - 8.0f, (bounds.top + bounds.bottom) * 0.5f), false, 0u) && combo->DebugIsPopupOpen(),
                "the gallery's list opens for its highlight");
        pointAt(host, kLeftRow);
    };
    const auto fill = [&](WindowHost& host, size_t row)
    {
        const D2D1_RECT_F rect = combo->DebugGetPopupItemRect(row, &host);
        return D2D1::Point2F(rect.right - 12.0f, (rect.top + rect.bottom) * 0.5f);
    };
    const auto pass = [&](WindowHost& host)
    {
        pointAt(host, kReachedRow);
        return std::vector<GalleryMotionPoint>{{.name = "row left", .dip = fill(host, kLeftRow)}, {.name = "row reached", .dip = fill(host, kReachedRow)}};
    };
    return CaptureHeldMotionForGallery(plain, dpi, kGalleryHeldListSizeDip, withEnds, build, open, pass);
}

// The keyboard's focus comes into a TagPicker: the border of its frame. Logical focus only, no native transfer, and the caret
// is steady.
constexpr D2D1_SIZE_F kGalleryHeldPickerSizeDip{184.0f, 60.0f};
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldTagPickerFocusForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr D2D1_RECT_F kPicker{2.0f, 2.0f, 182.0f, 58.0f};
    TagPicker* picker = nullptr;
    const auto build  = [&](Panel& root)
    {
        picker = root.AddChild<TagPicker>();
        picker->SetOptions(L"All", {L"Audio", L"Video", L"Devices"});
        picker->SetSelectedValues({L"Audio"});
        picker->SetBounds(kPicker);
    };
    const auto focus = [&](WindowHost& host)
    {
        host.SetFocusControl(picker->DebugGetEmbeddedCombo(), false);
        for (const UINT message : {static_cast<UINT>(WM_KEYDOWN), static_cast<UINT>(WM_KEYUP)}) // the keyboard, not the pointer, is in use
        {
            bool handled = false;
            static_cast<void>(host.HandleMessage(host.GetHwnd(), message, VK_SHIFT, 0, handled));
        }
        Require(picker->DebugGetEmbeddedCombo()->HasFocus(), "the gallery's TagPicker takes the focus");
        return std::vector<GalleryMotionPoint>{{.name = "border", .dip = D2D1::Point2F(kPicker.left + 0.25f, 30.0f)}};
    };
    return CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldPickerSizeDip, withEnds, build, LeaveGalleryAsBuilt, focus);
}

// A Tree of plain rows, one below the other.
class GalleryRowsTreeModel final : public ITreeModel
{
public:
    explicit GalleryRowsTreeModel(size_t rows) noexcept : _rows(rows)
    {
    }
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return _rows;
    }
    void GetVisibleItem(size_t visibleIndex, TreeItemData& outItem) const override
    {
        outItem.id       = visibleIndex + 1u;
        outItem.text     = std::format(L"Folder {}", visibleIndex + 1u);
        outItem.iconText = L"F";
    }

private:
    size_t _rows;
};
constexpr D2D1_SIZE_F kGalleryHeldTreeSizeDip{184.0f, 120.0f};
constexpr D2D1_RECT_F kGalleryHeldTreeBounds{0.0f, 0.0f, kGalleryHeldTreeSizeDip.width, kGalleryHeldTreeSizeDip.height};

// A place in a Tree's row with nothing but its fill.
[[nodiscard]] D2D1_POINT_2F GalleryTreeRowFillPoint(const Tree& tree, const WindowHost& host, size_t row)
{
    const D2D1_RECT_F rect = tree.GetItemLayoutMetrics(host, row).rowRect;
    return D2D1::Point2F(140.0f, (rect.top + rect.bottom) * 0.5f);
}

// The pointer comes onto a Tree's row: its fill.
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldTreeHoverForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr size_t kRow = 1u;
    GalleryRowsTreeModel model(4u);
    Tree* tree       = nullptr;
    const auto build = [&](Panel& root)
    {
        tree = root.AddChild<Tree>();
        tree->SetBounds(kGalleryHeldTreeBounds);
        tree->SetModel(&model);
    };
    const auto hover = [&](WindowHost& host)
    {
        const D2D1_POINT_2F fill = GalleryTreeRowFillPoint(*tree, host, kRow);
        MoveGalleryPointer(host, fill);
        Require(tree->IsHovered(), "the pointer hovers the gallery's Tree");
        return std::vector<GalleryMotionPoint>{{.name = "fill", .dip = fill}};
    };
    return CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldTreeSizeDip, withEnds, build, LeaveGalleryAsBuilt, hover);
}

// A Tree's selection passes from one row to another: their fills and texts.
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldTreeSelectionForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr size_t kLeftRow    = 0u;
    constexpr size_t kReachedRow = 2u;
    GalleryRowsTreeModel model(4u);
    Tree* tree       = nullptr;
    const auto build = [&](Panel& root)
    {
        tree = root.AddChild<Tree>();
        tree->SetBounds(kGalleryHeldTreeBounds);
        tree->SetModel(&model);
        tree->SetSelectedItemId(kLeftRow + 1u);
    };
    const auto select = [&](WindowHost& host)
    {
        tree->SetSelectedItemId(kReachedRow + 1u);
        return std::vector<GalleryMotionPoint>{{.name = "row left", .dip = GalleryTreeRowFillPoint(*tree, host, kLeftRow)},
                                               {.name = "row reached", .dip = GalleryTreeRowFillPoint(*tree, host, kReachedRow)}};
    };
    return CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldTreeSizeDip, withEnds, build, LeaveGalleryAsBuilt, select);
}

// A Grid of plain rows in two columns.
class GalleryRowsGridModel final : public IGridModel
{
public:
    explicit GalleryRowsGridModel(size_t rows) noexcept : _rows(rows)
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _rows;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        return columnIndex == 0u ? GridColumnDesc{.id = L"name", .title = L"Name", .widthDip = 96.0f, .minWidthDip = 60.0f, .multiline = false}
                                 : GridColumnDesc{.id = L"size", .title = L"Size", .widthDip = 68.0f, .minWidthDip = 60.0f, .multiline = false};
    }
    void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
    {
        outCell.kind = GridCellKind::Text;
        outCell.text = columnIndex == 0u ? std::format(L"File {}", rowIndex + 1u) : std::format(L"{} KB", 12u + (rowIndex * 7u));
    }
    [[nodiscard]] GridRowStyle GetRowStyle(size_t) const override
    {
        return {};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
    {
        return static_cast<uint64_t>(rowIndex + 1u);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId >= 1u && rowId <= _rows ? std::optional<size_t>(static_cast<size_t>(rowId - 1u)) : std::nullopt;
    }

private:
    size_t _rows;
};
constexpr D2D1_SIZE_F kGalleryHeldGridSizeDip{184.0f, 128.0f};
constexpr float kGalleryHeldGridHeaderDip = 30.0f;
constexpr float kGalleryHeldGridRowDip    = 24.0f;
constexpr float kGalleryHeldGridFillXDip  = 80.0f; // in the first column, past its text: nothing but a row's fill

[[nodiscard]] Grid* AddGalleryRowsGrid(Panel& root, GalleryRowsGridModel& model)
{
    auto* grid = root.AddChild<Grid>();
    grid->SetBounds(D2D1::RectF(0.0f, 0.0f, kGalleryHeldGridSizeDip.width, kGalleryHeldGridSizeDip.height));
    grid->SetHeaderHeightDip(kGalleryHeldGridHeaderDip);
    grid->SetRowHeightDip(kGalleryHeldGridRowDip);
    grid->SetModel(&model);
    return grid;
}

// The pointer comes onto a Grid's row: its fill.
[[nodiscard]] GalleryHeldMotionCapture CaptureHeldGridHoverForGallery(const ThemePalette& theme, UINT dpi, bool withEnds)
{
    constexpr size_t kRow = 1u;
    GalleryRowsGridModel model(4u);
    Grid* grid       = nullptr;
    const auto build = [&](Panel& root) { grid = AddGalleryRowsGrid(root, model); };
    const auto hover = [&](WindowHost& host)
    {
        const D2D1_POINT_2F fill =
            D2D1::Point2F(kGalleryHeldGridFillXDip, kGalleryHeldGridHeaderDip + (kGalleryHeldGridRowDip * (static_cast<float>(kRow) + 0.5f)));
        MoveGalleryPointer(host, fill);
        Require(grid->DebugGetHoveredRow() == kRow, "the pointer hovers the row of the gallery's Grid");
        return std::vector<GalleryMotionPoint>{{.name = "fill", .dip = fill}};
    };
    return CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldGridSizeDip, withEnds, build, LeaveGalleryAsBuilt, hover);
}

// The edge fades of a Tree and of a Grid scrolled to between their ends (W5.3): nothing moves here. The row that leaves at the
// top is selected, and so is the one that comes at the bottom, since a fade is a wash of the surface's colour and shows best
// over another one. At each edge the selected row's fill (`held`) lies between the surface (`from`) and the same fill past the
// fade (`to`), which it equals in High Contrast, where there is no fade.
constexpr size_t kGalleryEdgeFadeRows    = 12u;
constexpr size_t kGalleryEdgeFadeTopRow  = 3u; // scrolled by 4 DIP past its top: what is left of it is longer than the fade
constexpr size_t kGalleryEdgeFadeLastRow = 7u;
constexpr float kGalleryEdgeFadePastDip  = 4.0f;
[[nodiscard]] GalleryHeldMotionCapture ReadGalleryEdgeFades(
    GalleryHeldMotionCapture tile, UINT dpi, D2D1_POINT_2F top, D2D1_POINT_2F bottom, D2D1_POINT_2F surface, D2D1_POINT_2F unfaded)
{
    for (const auto& [name, dip] : {std::pair{std::string_view("top"), top}, std::pair{std::string_view("bottom"), bottom}})
        tile.points.push_back({.name = name,
                               .dip  = dip,
                               .from = GalleryCapturePixel(tile.pixels, surface, dpi),
                               .held = GalleryCapturePixel(tile.pixels, dip, dpi),
                               .to   = GalleryCapturePixel(tile.pixels, unfaded, dpi)});
    tile.started = std::ranges::any_of(tile.points, [](const GalleryMotionPoint& point) noexcept { return point.held != point.to; });
    return tile;
}

[[nodiscard]] GalleryHeldMotionCapture CaptureTreeEdgeFadesForGallery(const ThemePalette& theme, UINT dpi, bool /*withEnds*/)
{
    constexpr float kRowDip = 28.0f;
    GalleryRowsTreeModel model(kGalleryEdgeFadeRows);
    Tree* tree       = nullptr;
    const auto build = [&](Panel& root)
    {
        tree = root.AddChild<Tree>();
        tree->SetBounds(kGalleryHeldTreeBounds);
        tree->SetRowHeightDip(kRowDip);
        tree->SetModel(&model);
        tree->SetMultiSelectEnabled(true);
        tree->SetSelectedItemIds(std::array<uint64_t, 2u>{kGalleryEdgeFadeTopRow + 1u, kGalleryEdgeFadeLastRow + 1u});
    };
    const auto scroll = [&](WindowHost&)
    { tree->DebugSetVerticalScrollOffset((kRowDip * static_cast<float>(kGalleryEdgeFadeTopRow)) + kGalleryEdgeFadePastDip); };
    const auto rest = [](WindowHost&) { return std::vector<GalleryMotionPoint>{}; };
    const float x   = 140.0f; // past the texts
    return ReadGalleryEdgeFades(CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldTreeSizeDip, false, build, scroll, rest),
                                dpi,
                                D2D1::Point2F(x, 3.0f),
                                D2D1::Point2F(x, kGalleryHeldTreeSizeDip.height - 3.0f),
                                D2D1::Point2F(x, (kRowDip * 1.5f) - kGalleryEdgeFadePastDip),
                                D2D1::Point2F(x, kRowDip - kGalleryEdgeFadePastDip - 4.0f));
}

[[nodiscard]] GalleryHeldMotionCapture CaptureGridEdgeFadesForGallery(const ThemePalette& theme, UINT dpi, bool /*withEnds*/)
{
    GalleryRowsGridModel model(kGalleryEdgeFadeRows);
    Grid* grid       = nullptr;
    const auto build = [&](Panel& root)
    {
        grid = AddGalleryRowsGrid(root, model);
        grid->SetSelectionMode(GridSelectionMode::Extended);
        grid->SetSelectedRowIds(std::array<uint64_t, 2u>{kGalleryEdgeFadeTopRow + 1u, kGalleryEdgeFadeLastRow + 1u});
    };
    const auto scroll = [&](WindowHost&)
    { grid->DebugSetVerticalScrollOffset((kGalleryHeldGridRowDip * static_cast<float>(kGalleryEdgeFadeTopRow)) + kGalleryEdgeFadePastDip); };
    const auto rest  = [](WindowHost&) { return std::vector<GalleryMotionPoint>{}; };
    const float x    = kGalleryHeldGridFillXDip;
    const float body = kGalleryHeldGridHeaderDip;
    return ReadGalleryEdgeFades(CaptureHeldMotionForGallery(theme, dpi, kGalleryHeldGridSizeDip, false, build, scroll, rest),
                                dpi,
                                D2D1::Point2F(x, body + 3.0f),
                                D2D1::Point2F(x, kGalleryHeldGridSizeDip.height - 3.0f),
                                D2D1::Point2F(x, body + (kGalleryHeldGridRowDip * 1.5f) - kGalleryEdgeFadePastDip),
                                D2D1::Point2F(x, body + kGalleryHeldGridRowDip - kGalleryEdgeFadePastDip - 2.0f));
}

// The tiles, in the order of the sheet. A size is a multiple of 4 DIP, a whole number of pixels at every scale the gallery
// renders, and at least 4 DIP less each way than the tile gives its content (GalleryFlow::Next), so it is placed on one too.
struct GalleryHeldMotionTile
{
    std::wstring_view label;
    D2D1_SIZE_F sizeDip;
    float heightDip;
    GalleryHeldMotionCapture (*capture)(const ThemePalette& theme, UINT dpi, bool withEnds);
    bool edgeFade = false; // no motion: the fades at the edges of what scrolls
};
constexpr std::array kGalleryHeldMotionTiles = {
    GalleryHeldMotionTile{L"ComboBox / Hover (half way)", kGalleryHeldFieldSizeDip, 96.0f, &CaptureHeldComboHoverForGallery},
    GalleryHeldMotionTile{L"ComboBox / List highlight (half way)", kGalleryHeldListSizeDip, 236.0f, &CaptureHeldComboHighlightForGallery},
    GalleryHeldMotionTile{L"TagPicker / Focus frame (half way)", kGalleryHeldPickerSizeDip, 112.0f, &CaptureHeldTagPickerFocusForGallery},
    GalleryHeldMotionTile{L"Tree / Row hover (half way)", kGalleryHeldTreeSizeDip, 172.0f, &CaptureHeldTreeHoverForGallery},
    GalleryHeldMotionTile{L"Tree / Selection (half way)", kGalleryHeldTreeSizeDip, 172.0f, &CaptureHeldTreeSelectionForGallery},
    GalleryHeldMotionTile{L"Grid / Row hover (half way)", kGalleryHeldGridSizeDip, 180.0f, &CaptureHeldGridHoverForGallery},
    GalleryHeldMotionTile{L"Tree / Edge fades", kGalleryHeldTreeSizeDip, 172.0f, &CaptureTreeEdgeFadesForGallery, true},
    GalleryHeldMotionTile{L"Grid / Edge fades", kGalleryHeldGridSizeDip, 180.0f, &CaptureGridEdgeFadesForGallery, true},
};

struct GalleryMenuCaptures
{
    WindowHostBitmapCapture buttonDropDown;
    WindowHostBitmapCapture buttonSplit;
    WindowHostBitmapCapture menuSubmenu;
    WindowHostBitmapCapture menuDescriptions;
    WindowHostBitmapCapture comboWindowOpen;
    WindowHostBitmapCapture comboModernOpen;
    WindowHostBitmapCapture comboEditOpen;
    WindowHostBitmapCapture comboAcrylicOpen; // W5.12: the list's material over text (Solid under High Contrast)
    WindowHostBitmapCapture textFieldFocused;
    WindowHostBitmapCapture textFieldFocusedReadOnly;
    WindowHostBitmapCapture reducedPageChange; // W5.14: a page change under the Reduce form, half way through its fade
    WindowHostBitmapCapture draggedTab;        // W5.9: a tab held in mid-drag
    WindowHostBitmapCapture draggedTabRightToLeft;
    std::array<WindowHostBitmapCapture, kGalleryHeldMotionTiles.size()> heldMotions; // W5.4: in the order of kGalleryHeldMotionTiles
};

[[nodiscard]] GalleryMenuCaptures CaptureGalleryMenus(const ThemePalette& theme, UINT dpi)
{
    GalleryMenuCaptures captures;
    captures.buttonDropDown = CaptureMenuPopupBitmapForGallery(theme, BuildButtonDropDownMenuItems(), L"Open", dpi);
    captures.buttonSplit    = CaptureMenuPopupBitmapForGallery(theme, BuildButtonSplitMenuItems(), L"Run normally", dpi);
    captures.menuSubmenu    = CaptureMenuPopupBitmapForGallery(theme, BuildStatefulSubmenuItems(), L"Open With", dpi, 0u, L"Internal Viewer");
    const std::wstring leaf = L"Sélection définitive pour impression et archivage — photographies familiales";
    const std::vector<MenuFlyoutItem> describedItems{
        {.kind          = MenuItemKind::Radio,
         .text          = leaf,
         .checked       = true,
         .commandId     = 801,
         .secondaryText = L"D:\\Sauvegardes\\Archives photographiques personnelles\\Exposition annuelle de la médiathèque"},
        {.kind          = MenuItemKind::Radio,
         .text          = leaf,
         .commandId     = 802,
         .secondaryText = L"D:\\Sauvegardes\\Archives photographiques personnelles\\Collection permanente du musée"}};
    captures.menuDescriptions         = CaptureMenuPopupBitmapForGallery(theme, describedItems, leaf, dpi);
    captures.comboWindowOpen          = CaptureComboBoxOpenBitmapForGallery(theme, ComboBoxVariant::Window, false, dpi);
    captures.comboModernOpen          = CaptureComboBoxOpenBitmapForGallery(theme, ComboBoxVariant::Modern, false, dpi);
    captures.comboEditOpen            = CaptureComboBoxOpenBitmapForGallery(theme, ComboBoxVariant::Window, true, dpi);
    ThemePalette acrylic              = theme;
    acrylic.overlayMaterial           = OverlayMaterial::Acrylic;
    captures.comboAcrylicOpen         = CaptureComboBoxOpenBitmapForGallery(acrylic, ComboBoxVariant::Window, false, dpi, true);
    captures.textFieldFocused         = CaptureFocusedTextFieldBitmapForGallery(theme, false, dpi);
    captures.textFieldFocusedReadOnly = CaptureFocusedTextFieldBitmapForGallery(theme, true, dpi);
    captures.reducedPageChange        = CaptureReducedPageChangeBitmapForGallery(theme, dpi);
    captures.draggedTab               = CaptureDraggedTabForGallery(theme, false, dpi).pixels;
    captures.draggedTabRightToLeft    = CaptureDraggedTabForGallery(theme, true, dpi).pixels;
    std::ranges::transform(
        kGalleryHeldMotionTiles, captures.heldMotions.begin(), [&](const GalleryHeldMotionTile& tile) { return tile.capture(theme, dpi, false).pixels; });
    return captures;
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class GalleryBitmapPreview final : public Control
{
public:
    explicit GalleryBitmapPreview(WindowHostBitmapCapture capture) : _capture(std::move(capture))
    {
    }

    void Paint(WindowHost& host) const override
    {
        ID2D1Bitmap1* const bitmap   = EnsureBitmap(host);
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! bitmap || ! dc)
        {
            return;
        }

        const D2D1_RECT_F bounds      = GetBounds();
        const float boundsWidth       = std::max(1.0f, bounds.right - bounds.left);
        const float boundsHeight      = std::max(1.0f, bounds.bottom - bounds.top);
        const D2D1_SIZE_F naturalSize = bitmap->GetSize();
        const float naturalWidth      = std::max(1.0f, naturalSize.width);
        const float naturalHeight     = std::max(1.0f, naturalSize.height);
        const float scale             = std::min({1.0f, boundsWidth / naturalWidth, boundsHeight / naturalHeight});
        const float drawWidth         = naturalWidth * scale;
        const float drawHeight        = naturalHeight * scale;
        const float left              = bounds.left + ((boundsWidth - drawWidth) * 0.5f);
        const D2D1_RECT_F destination = D2D1::RectF(left, bounds.top, left + drawWidth, bounds.top + drawHeight);
        dc->DrawBitmap(bitmap, destination, 1.0f, D2D1_INTERPOLATION_MODE_LINEAR);
    }

private:
    [[nodiscard]] ID2D1Bitmap1* EnsureBitmap(WindowHost& host) const noexcept
    {
        if (_capture.widthPx == 0u || _capture.heightPx == 0u || _capture.bgraPixels.empty())
        {
            return nullptr;
        }

        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
        {
            return nullptr;
        }

        wil::com_ptr<ID2D1Device> device;
        dc->GetDevice(device.put());
        if (! device)
        {
            return nullptr;
        }

        if (_bitmap && _device && _device.get() == device.get())
        {
            return _bitmap.get();
        }

        const D2D1_BITMAP_PROPERTIES1 bitmapProperties = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_NONE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), host.GetDpi(), host.GetDpi());
        wil::com_ptr<ID2D1Bitmap1> bitmap;
        const UINT32 pitch = static_cast<UINT32>(_capture.widthPx * 4u);
        const HRESULT hr =
            dc->CreateBitmap(D2D1::SizeU(_capture.widthPx, _capture.heightPx), _capture.bgraPixels.data(), pitch, &bitmapProperties, bitmap.put());
        if (FAILED(hr) || ! bitmap)
        {
            return nullptr;
        }

        _device = std::move(device);
        _bitmap = std::move(bitmap);
        return _bitmap.get();
    }

    WindowHostBitmapCapture _capture;
    mutable wil::com_ptr<ID2D1Device> _device;
    mutable wil::com_ptr<ID2D1Bitmap1> _bitmap;
};
#pragma warning(pop)

struct Tile
{
    D2D1_RECT_F outer   = D2D1::RectF();
    D2D1_RECT_F content = D2D1::RectF();
};

// A tile's caption and its frame on the sheet in DIPs. Scaled tile captures crop the sheet to these frames.
struct GalleryTileRecord
{
    std::wstring label;
    D2D1_RECT_F outerDip = D2D1::RectF();
};

struct GalleryFlow
{
    float y         = 80.0f;
    size_t column   = 0u;
    float rowHeight = 0.0f;
    std::vector<GalleryTileRecord> tiles;

    [[nodiscard]] Tile Next(Panel& root, std::wstring label, size_t span = 1u, float heightDip = 96.0f)
    {
        const size_t clampedSpan = std::clamp(span, size_t{1u}, kColumnCount);
        if (column + clampedSpan > kColumnCount)
        {
            NewRow();
        }

        const float left        = kMarginDip + (static_cast<float>(column) * (kTileWidthDip + kGapDip));
        const float width       = (kTileWidthDip * static_cast<float>(clampedSpan)) + (kGapDip * static_cast<float>(clampedSpan - 1u));
        const D2D1_RECT_F outer = D2D1::RectF(left, y, left + width, y + heightDip);
        tiles.push_back(GalleryTileRecord{.label = label, .outerDip = outer});
        auto* frame = root.AddChild<CardPanel>();
        frame->SetBounds(outer);

        auto* caption = root.AddChild<Label>(std::move(label));
        caption->SetFontRole(FontRole::Small);
        caption->SetAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        caption->SetMultiline(true);
        caption->SetBounds(D2D1::RectF(outer.left + 8.0f, outer.bottom - 30.0f, outer.right - 8.0f, outer.bottom - 6.0f));

        column += clampedSpan;
        rowHeight = std::max(rowHeight, heightDip);
        if (column >= kColumnCount)
        {
            NewRow();
        }

        return Tile{.outer = outer, .content = D2D1::RectF(outer.left + 12.0f, outer.top + 10.0f, outer.right - 12.0f, outer.bottom - 36.0f)};
    }

    void NewRow() noexcept
    {
        if (rowHeight > 0.0f)
        {
            y += rowHeight + kGapDip;
        }
        column    = 0u;
        rowHeight = 0.0f;
    }
};

[[nodiscard]] D2D1_RECT_F CenterIn(const D2D1_RECT_F& bounds, float widthDip, float heightDip) noexcept
{
    const float resolvedWidthDip = std::min(widthDip, std::max(1.0f, bounds.right - bounds.left));
    const float x                = bounds.left + (((bounds.right - bounds.left) - resolvedWidthDip) * 0.5f);
    const float y                = bounds.top + (((bounds.bottom - bounds.top) - heightDip) * 0.5f);
    return D2D1::RectF(x, y, x + resolvedWidthDip, y + heightDip);
}

class GalleryTreeModel final : public ITreeModel
{
public:
    GalleryTreeModel()
    {
        _items = {
            TreeItemData{.id = 1u, .text = L"Controls", .iconText = L"C", .hasChildren = true, .expanded = true},
            TreeItemData{.id = 2u, .parentId = 1u, .text = L"Buttons", .iconText = L"B", .badgeText = L"6", .depth = 1u},
            TreeItemData{.id = 3u, .parentId = 1u, .text = L"Inputs", .iconText = L"I", .badgeText = L"3", .depth = 1u, .badgeTone = AdornmentTone::Info},
            TreeItemData{.id = 4u, .text = L"Themes", .iconText = L"T", .badgeText = L"On", .badgeTone = AdornmentTone::Warning},
        };
    }

    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return _items.size();
    }

    void GetVisibleItem(size_t visibleIndex, TreeItemData& outItem) const override
    {
        outItem = _items.at(visibleIndex);
    }

private:
    std::vector<TreeItemData> _items;
};

class GalleryGridModel final : public IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 6u;
    }

    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 3u;
    }

    [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        switch (columnIndex)
        {
            case 0u: return GridColumnDesc{.id = L"kind", .title = L"Kind", .widthDip = 120.0f, .minWidthDip = 90.0f, .multiline = false};
            case 1u: return GridColumnDesc{.id = L"value", .title = L"Value", .widthDip = 170.0f, .minWidthDip = 120.0f, .multiline = false};
            default: return GridColumnDesc{.id = L"status", .title = L"Status", .widthDip = 120.0f, .minWidthDip = 90.0f, .multiline = false};
        }
    }

    void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
    {
        if (columnIndex == 0u)
        {
            constexpr std::wstring_view labels[] = {L"Text", L"Checkbox", L"IconText", L"ColorSwatch", L"Spinner", L"Marquee"};
            outCell.kind                         = GridCellKind::Text;
            outCell.text                         = std::wstring(labels[std::min(rowIndex, std::size(labels) - 1u)]);
            return;
        }

        if (columnIndex == 2u)
        {
            outCell.kind      = GridCellKind::Text;
            outCell.text      = (rowIndex % 2u) == 0u ? L"Ready" : L"Live";
            outCell.badgeText = (rowIndex % 2u) == 0u ? L"Info" : L"Warn";
            outCell.badgeTone = (rowIndex % 2u) == 0u ? AdornmentTone::Info : AdornmentTone::Warning;
            return;
        }

        switch (rowIndex)
        {
            case 1u:
                outCell.kind    = GridCellKind::Checkbox;
                outCell.text    = L"Enabled";
                outCell.checked = true;
                return;
            case 2u:
                outCell.kind      = GridCellKind::IconText;
                outCell.iconText  = L"\xE946";
                outCell.text      = L"Plugin";
                outCell.badgeText = L"Beta";
                outCell.badgeTone = AdornmentTone::Accent;
                return;
            case 3u:
                outCell.kind           = GridCellKind::ColorSwatch;
                outCell.hasSwatchValue = true;
                outCell.swatchArgb     = 0xFF33AA55u;
                return;
            case 4u:
                outCell.kind = GridCellKind::Spinner;
                outCell.text = L"Loading";
                return;
            case 5u:
                outCell.kind     = GridCellKind::Marquee;
                outCell.progress = 0.64f;
                return;
            default:
                outCell.kind      = GridCellKind::Text;
                outCell.text      = L"Une description française suffisamment longue pour montrer le contenu omis";
                outCell.multiline = true;
                return;
        }
    }

    [[nodiscard]] GridRowStyle GetRowStyle(size_t rowIndex) const override
    {
        if (rowIndex == 2u)
        {
            return GridRowStyle{.tone = GridRowTone::Info, .rainbowSeed = L"grid-info"};
        }
        if (rowIndex == 3u)
        {
            return GridRowStyle{.tone = GridRowTone::Warning, .rainbowSeed = L"grid-warning"};
        }
        if (rowIndex == 4u)
        {
            return GridRowStyle{.tone = GridRowTone::Error, .rainbowSeed = L"grid-error"};
        }
        return GridRowStyle{.rainbowSeed = L"grid-row-" + std::to_wstring(rowIndex)};
    }

    [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
    {
        return static_cast<uint64_t>(rowIndex + 1u);
    }

    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId >= 1u && rowId <= GetRowCount() ? std::optional<size_t>(static_cast<size_t>(rowId - 1u)) : std::nullopt;
    }
};

// W10.3: rows that are Ready, Pending or Failed, for the placeholder tiles. Nothing ever arrives: a request is ignored, so the
// capture shows the state itself. Row 0 and 1 are ready, 2 and 3 pending, 4 failed.
[[nodiscard]] ModelRowState GalleryPlaceholderRowState(size_t row) noexcept
{
    return row < 2u ? ModelRowState::Ready : (row < 4u ? ModelRowState::Pending : ModelRowState::Failed);
}

[[nodiscard]] ModelRowRun GalleryPlaceholderRowRun(size_t first, size_t maxCount, size_t rowCount) noexcept
{
    if (maxCount == 0u || first >= rowCount)
        return {ModelRowState::Ready, maxCount == 0u ? 0u : 1u};
    size_t count = 1u;
    while (count < maxCount && first + count < rowCount && GalleryPlaceholderRowState(first + count) == GalleryPlaceholderRowState(first))
        ++count;
    return {GalleryPlaceholderRowState(first), count};
}

class GalleryPlaceholderGridModel final : public IGridModel, public IGridRowAvailability
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 5u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        return columnIndex == 0u ? GridColumnDesc{.id = L"name", .title = L"Name", .widthDip = 150.0f, .minWidthDip = 90.0f, .multiline = false}
                                 : GridColumnDesc{.id = L"size", .title = L"Size", .widthDip = 120.0f, .minWidthDip = 90.0f, .multiline = false};
    }
    void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
    {
        outCell.kind = GridCellKind::Text;
        outCell.text = columnIndex == 0u ? std::format(L"Document {}", rowIndex + 1u) : std::format(L"{} KB", 120u + (rowIndex * 36u));
    }
    [[nodiscard]] GridRowStyle GetRowStyle(size_t) const override
    {
        return {};
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t rowIndex) const noexcept override
    {
        return static_cast<uint64_t>(rowIndex + 1u);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId >= 1u && rowId <= GetRowCount() ? std::optional<size_t>(static_cast<size_t>(rowId - 1u)) : std::nullopt;
    }
    [[nodiscard]] ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        return GalleryPlaceholderRowRun(first, maxCount, GetRowCount());
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
    }
};

class GalleryPlaceholderTreeModel final : public ITreeModel, public ITreeRowAvailability
{
public:
    [[nodiscard]] size_t GetVisibleItemCount() const noexcept override
    {
        return 5u;
    }
    void GetVisibleItem(size_t visibleIndex, TreeItemData& outItem) const override
    {
        outItem.id       = visibleIndex + 1u;
        outItem.text     = std::format(L"Folder {}", visibleIndex + 1u);
        outItem.iconText = L"F";
    }
    [[nodiscard]] ModelRowRun GetRowRun(size_t first, size_t maxCount) const noexcept override
    {
        return GalleryPlaceholderRowRun(first, maxCount, GetVisibleItemCount());
    }
    void RequestRows(size_t, size_t, uint64_t) noexcept override
    {
    }
};

struct GalleryScene
{
    GalleryScene()                               = default;
    GalleryScene(const GalleryScene&)            = delete;
    GalleryScene& operator=(const GalleryScene&) = delete;
    GalleryScene(GalleryScene&&)                 = default;
    GalleryScene& operator=(GalleryScene&&)      = default;
    ~GalleryScene()                              = default;

    std::unique_ptr<GalleryTreeModel> treeModel;
    std::unique_ptr<GalleryTreeModel> multiSelectTreeModel;
    std::unique_ptr<GalleryGridModel> gridModel;
    std::unique_ptr<GalleryPlaceholderGridModel> placeholderGridModel;
    std::unique_ptr<GalleryPlaceholderTreeModel> placeholderTreeModel;
    bool hasPlaceholderTiles = false; // W10.3: the capture runs a stopped clock past the 150 ms grace
    std::unique_ptr<Panel> root;
    ExposedButton* selectorHoverButton = nullptr;
    ExposedButton* hoverButton         = nullptr;
    ExposedButton* pressedButton       = nullptr;
    Slider* hoverSlider                = nullptr;
    Slider* pressedSlider              = nullptr;
    Slider* touchSlider                = nullptr;
    Control* focusedControl            = nullptr;
    Grid* grid                         = nullptr;
    RichTextEditor* presentationEditor = nullptr;
    RichTextEditor* svgEditor          = nullptr; // its picture is completed by the harness after the first preparation (W7.7)
    PageHost* pageHost                 = nullptr; // W5.6: captured in a transition frozen at progress 0.5
    StackPanel* glideStack             = nullptr; // W5.5: captured half way through a layout glide (CaptureThemeSection)
    StackPanel* revealStack            = nullptr; // W5.15: the Expander toggled open and frozen half way (CaptureThemeSection)
    Expander* revealExpander           = nullptr;
    D2D1_RECT_F pageHostContent{};
    size_t presentationLinkOffset  = 0u;
    size_t presentationMatchOffset = 0u;
    std::optional<D2D1_POINT_2F> tooltipOrigin;
    std::vector<GalleryTileRecord> tiles;
    float heightDip = 1.0f;
};

// A page of the PageHost tile: a caption and a button that is the connected element of the W5.6 transition, at the leading
// side of the first page and the trailing side of the second.
[[nodiscard]] std::unique_ptr<Panel> BuildGalleryTransitionPage(const D2D1_RECT_F& content, bool second)
{
    auto page   = std::make_unique<Panel>();
    auto* label = page->AddChild<Label>(second ? L"Second page" : L"Page content");
    label->SetBounds(D2D1::RectF(content.left + 8.0f, content.top + 4.0f, content.right - 8.0f, content.top + 28.0f));
    auto* hero = page->AddChild<Button>(L"Open");
    hero->SetPrimary(true);
    hero->SetConnectedAnimationKey(L"hero");
    hero->SetBounds(second ? D2D1::RectF(content.right - 96.0f, content.bottom - 36.0f, content.right - 8.0f, content.bottom - 6.0f)
                           : D2D1::RectF(content.left + 8.0f, content.top + 34.0f, content.left + 84.0f, content.top + 62.0f));
    return page;
}

void AddSectionHeader(GalleryScene& scene, const GalleryTheme& theme)
{
    auto* title = scene.root->AddChild<Label>(L"DxUi controls and variants - " + theme.name);
    title->SetFontRole(FontRole::Subtitle);
    title->SetBounds(D2D1::RectF(kMarginDip, 18.0f, 760.0f, 48.0f));

    constexpr std::wstring_view swatchLabels[] = {L"Accent", L"Surface", L"Selection", L"Border"};
    const uint32_t colors[]                    = {
        PackArgbForGallery(theme.palette.accent),
        PackArgbForGallery(theme.palette.surfaceBackground),
        PackArgbForGallery(theme.palette.selectionFill),
        PackArgbForGallery(theme.palette.border),
    };

    float x = 1010.0f;
    for (size_t index = 0u; index < std::size(swatchLabels); ++index)
    {
        auto* swatch = scene.root->AddChild<ColorSwatch>(colors[index]);
        swatch->SetBounds(D2D1::RectF(x, 20.0f, x + 28.0f, 48.0f));
        auto* label = scene.root->AddChild<Label>(std::wstring(swatchLabels[index]));
        label->SetFontRole(FontRole::Small);
        label->SetBounds(D2D1::RectF(x + 34.0f, 20.0f, x + 120.0f, 48.0f));
        x += 140.0f;
    }
}

void AddButtonTile(GalleryScene& scene, GalleryFlow& flow, std::wstring label, std::wstring text, ButtonVariant variant, bool primary = false)
{
    const Tile tile = flow.Next(*scene.root, std::move(label));
    auto* button    = scene.root->AddChild<ExposedButton>(std::move(text));
    button->SetVariant(variant);
    button->SetPrimary(primary);
    button->SetBounds(CenterIn(tile.content, variant == ButtonVariant::IconOnly ? 36.0f : 132.0f, 32.0f));
}

void AddOpenButtonTile(
    GalleryScene& scene, GalleryFlow& flow, std::wstring label, std::wstring text, ButtonVariant variant, WindowHostBitmapCapture popupCapture)
{
    const Tile tile = flow.Next(*scene.root, std::move(label), 1u, 174.0f);
    auto* button    = scene.root->AddChild<ExposedButton>(std::move(text));
    button->SetVariant(variant);
    button->SetBounds(D2D1::RectF(tile.content.left + 8.0f, tile.content.top + 2.0f, tile.content.right - 8.0f, tile.content.top + 34.0f));
    button->SetPressed(true);

    auto* preview = scene.root->AddChild<GalleryBitmapPreview>(std::move(popupCapture));
    preview->SetBounds(D2D1::RectF(tile.content.left, tile.content.top + 40.0f, tile.content.right, tile.content.bottom - 2.0f));
}

void AddComboOpenTile(GalleryScene& scene, GalleryFlow& flow, std::wstring label, WindowHostBitmapCapture popupCapture)
{
    const Tile tile = flow.Next(*scene.root, std::move(label), 1u, 220.0f);
    auto* preview   = scene.root->AddChild<GalleryBitmapPreview>(std::move(popupCapture));
    preview->SetBounds(D2D1::RectF(tile.content.left, tile.content.top, tile.content.right, tile.content.bottom));
}

void AddComboItems(ComboBox& combo)
{
    combo.SetItems({
        ComboBox::Item{L"system", L"System"},
        ComboBox::Item{L"light", L"Light"},
        ComboBox::Item{L"dark", L"Dark"},
        ComboBox::Item{L"rainbow", L"Rainbow"},
    });
    combo.SetSelectedIndex(1u);
}

[[nodiscard]] GalleryScene BuildGalleryScene(const GalleryTheme& theme, GalleryMenuCaptures menuCaptures)
{
    GalleryScene scene;
    scene.root = std::make_unique<Panel>();
    AddSectionHeader(scene, theme);

    GalleryFlow flow;

    {
        const Tile tile = flow.Next(*scene.root, L"Label / Body");
        auto* label     = scene.root->AddChild<Label>(L"Readable body text");
        label->SetBounds(CenterIn(tile.content, 220.0f, 28.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Label / Typography override");
        auto* label     = scene.root->AddChild<Label>(L"Section heading");
        static_cast<void>(label->SetTypographyOverride(LabelTypography{16.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, 0.2f}));
        label->SetBounds(CenterIn(tile.content, 220.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Separator / Horizontal");
        auto* separator = scene.root->AddChild<Separator>();
        separator->SetOrientation(SeparatorOrientation::Horizontal);
        separator->SetBounds(CenterIn(tile.content, 200.0f, 20.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"CardPanel / Inline");
        auto* card      = scene.root->AddChild<CardPanel>();
        card->SetBounds(CenterIn(tile.content, 220.0f, 50.0f));
        auto* label = scene.root->AddChild<Label>(L"Card content");
        label->SetAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        label->SetBounds(CenterIn(tile.content, 200.0f, 34.0f));
    }

    AddButtonTile(scene, flow, L"Button / Standard", L"Standard", ButtonVariant::Standard);
    AddButtonTile(scene, flow, L"Button / Primary", L"Primary", ButtonVariant::Standard, true);
    for (const auto appearance : {ButtonAppearance::Subtle, ButtonAppearance::Outline, ButtonAppearance::Tab})
    {
        const auto name = appearance == ButtonAppearance::Subtle    ? L"Button / Subtle"
                          : appearance == ButtonAppearance::Outline ? L"Button / Outline"
                                                                    : L"Button / Tab";
        const Tile tile = flow.Next(*scene.root, name);
        auto* button    = scene.root->AddChild<Button>(appearance == ButtonAppearance::Tab ? L"Compose" : L"Find");
        button->SetAppearance(appearance);
        button->SetBounds(CenterIn(tile.content, 160.f, 36.f));
        if (appearance == ButtonAppearance::Tab)
            button->SetToggleState(true);
        else
        {
            button->SetLeadingIcon(L"\xE721");
            button->SetShortcutText(L"Ctrl+F");
        }
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Button / Theme preview", 1u, 128.0f);
        auto* button    = scene.root->AddChild<Button>(L"Ocean");
        static_cast<void>(button->SetThemePreview(
            ButtonThemePreview{{D2D1::ColorF(0.08f, 0.16f, 0.28f), D2D1::ColorF(0.12f, 0.48f, 0.72f), D2D1::ColorF(0.84f, 0.92f, 0.98f)}}));
        const auto bounds = CenterIn(tile.content, 160.0f, 76.0f);
        Require(bounds.left >= tile.content.left && bounds.top >= tile.content.top && bounds.right <= tile.content.right &&
                    bounds.bottom <= tile.content.bottom,
                "gallery theme preview stays within its content tile and clear of the caption");
        button->SetBounds(bounds);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Button / French multiline", 1u, 128.0f);
        auto* button    = scene.root->AddChild<Button>(L"Conserver les deux versions");
        button->SetMultiline(true);
        button->SetBounds(CenterIn(tile.content, 164.0f, 72.0f));
    }
    AddButtonTile(scene, flow, L"Button / DropDown", L"Options", ButtonVariant::DropDown);
    AddButtonTile(scene, flow, L"Button / Selector", L"Parallel", ButtonVariant::Selector);
    {
        const Tile tile           = flow.Next(*scene.root, L"Button / Selector hover");
        scene.selectorHoverButton = scene.root->AddChild<ExposedButton>(L"Parallel");
        scene.selectorHoverButton->SetVariant(ButtonVariant::Selector);
        scene.selectorHoverButton->SetBounds(CenterIn(tile.content, 132.0f, 32.0f));
    }
    AddButtonTile(scene, flow, L"Button / Split", L"Run", ButtonVariant::Split);
    AddOpenButtonTile(scene, flow, L"Button / DropDown open", L"Options", ButtonVariant::DropDown, std::move(menuCaptures.buttonDropDown));
    AddOpenButtonTile(scene, flow, L"Button / Split open", L"Run", ButtonVariant::Split, std::move(menuCaptures.buttonSplit));
    AddButtonTile(scene, flow, L"Button / Hyperlink", L"Learn more", ButtonVariant::Hyperlink);
    AddButtonTile(scene, flow, L"Button / IconOnly", L"\xE72C", ButtonVariant::IconOnly);
    AddButtonTile(scene, flow, L"Button / Repeat", L"Repeat", ButtonVariant::Repeat);

    {
        const Tile tile   = flow.Next(*scene.root, L"Button / Hover");
        scene.hoverButton = scene.root->AddChild<ExposedButton>(L"Hover");
        scene.hoverButton->SetBounds(CenterIn(tile.content, 132.0f, 32.0f));
    }
    {
        const Tile tile     = flow.Next(*scene.root, L"Button / Pressed");
        scene.pressedButton = scene.root->AddChild<ExposedButton>(L"Pressed");
        scene.pressedButton->SetBounds(CenterIn(tile.content, 132.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Button / Disabled");
        auto* button    = scene.root->AddChild<Button>(L"Disabled");
        button->SetEnabled(false);
        button->SetBounds(CenterIn(tile.content, 132.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Toggle / Off");
        auto* toggle    = scene.root->AddChild<Toggle>(L"Notifications");
        toggle->SetBounds(CenterIn(tile.content, 250.0f, 36.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Toggle / On");
        auto* toggle    = scene.root->AddChild<Toggle>(L"Sync");
        toggle->SetChecked(true);
        toggle->SetBounds(CenterIn(tile.content, 250.0f, 36.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Toggle / Disabled");
        auto* toggle    = scene.root->AddChild<Toggle>(L"Offline");
        toggle->SetEnabled(false);
        toggle->SetBounds(CenterIn(tile.content, 250.0f, 36.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Checkbox / Unchecked");
        auto* checkbox  = scene.root->AddChild<Checkbox>(L"Include hidden");
        checkbox->SetBounds(CenterIn(tile.content, 230.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Checkbox / Checked");
        auto* checkbox  = scene.root->AddChild<Checkbox>(L"Enable preview");
        checkbox->SetChecked(true);
        checkbox->SetBounds(CenterIn(tile.content, 230.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Checkbox / Indeterminate");
        auto* checkbox  = scene.root->AddChild<Checkbox>(L"Mixed plugins");
        checkbox->SetIndeterminate(true);
        checkbox->SetBounds(CenterIn(tile.content, 230.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Checkbox / Wrapped French");
        auto* checkbox  = scene.root->AddChild<Checkbox>(L"Appliquer ce choix aux éléments similaires restants");
        checkbox->SetMultiline(true);
        checkbox->SetChecked(true);
        checkbox->SetBounds(CenterIn(tile.content, 250.0f, 72.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"RadioButton / Selected");
        auto* radio     = scene.root->AddChild<RadioButton>(L"Daily");
        radio->SetChecked(true);
        radio->SetBounds(CenterIn(tile.content, 220.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"RadioButtons / Group");
        auto* group     = scene.root->AddChild<RadioButtons>();
        group->SetHeader(L"Update cadence");
        group->SetBounds(tile.content);
        auto* daily = group->AddItem(L"Daily");
        daily->SetBounds(D2D1::RectF(tile.content.left + 8.0f, tile.content.top + 24.0f, tile.content.left + 95.0f, tile.content.top + 56.0f));
        auto* weekly = group->AddItem(L"Weekly");
        weekly->SetBounds(D2D1::RectF(tile.content.left + 96.0f, tile.content.top + 24.0f, tile.content.right - 8.0f, tile.content.top + 56.0f));
        group->SetSelectedIndex(1);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ProgressBar / Determinate");
        auto* progress  = scene.root->AddChild<ProgressBar>();
        progress->SetValue(62.0);
        progress->SetBounds(CenterIn(tile.content, 260.0f, 20.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ProgressBar / Indeterminate");
        auto* progress  = scene.root->AddChild<ProgressBar>();
        progress->SetIndeterminate(true);
        progress->SetBounds(CenterIn(tile.content, 260.0f, 20.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"PageIndicator / Pages");
        auto* indicator = scene.root->AddChild<PageIndicator>();
        indicator->SetPageCount(5);
        indicator->SetSelectedIndex(2);
        indicator->SetBounds(CenterIn(tile.content, 180.0f, PageIndicator::kStripHeightDip));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Splitter / Vertical");
        auto* splitter  = scene.root->AddChild<Splitter>();
        splitter->SetBounds(CenterIn(tile.content, 260.0f, 48.0f));
        splitter->SetMinimumFirstPane(40.0f);
        splitter->SetMinimumSecondPane(40.0f);
        splitter->SetPosition(150.0f);
        auto* first = scene.root->AddChild<Label>(L"Canvas");
        first->SetFontRole(FontRole::Small);
        first->SetAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        first->SetBounds(splitter->GetFirstPaneBounds());
        auto* second = scene.root->AddChild<Label>(L"Layers");
        second->SetFontRole(FontRole::Small);
        second->SetAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        second->SetBounds(splitter->GetSecondPaneBounds());
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Splitter / Horizontal");
        auto* splitter  = scene.root->AddChild<Splitter>();
        splitter->SetOrientation(SplitterOrientation::Horizontal);
        splitter->SetBounds(CenterIn(tile.content, 260.0f, 48.0f));
        splitter->SetMinimumFirstPane(8.0f);
        splitter->SetMinimumSecondPane(8.0f);
        splitter->SetPosition(21.0f);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"NumericStepper / Inspector");
        auto* stepper   = scene.root->AddChild<NumericStepper>();
        stepper->SetLabel(L"W", 20.0f);
        stepper->SetUnit(L"px", 24.0f);
        stepper->SetMinimum(0.0);
        stepper->SetMaximum(4096.0);
        stepper->SetDecimals(1);
        stepper->SetValue(1024.5);
        stepper->SetBounds(CenterIn(tile.content, 220.0f, NumericStepper::kDefaultHeightDip));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ColorPicker / Sheet", 2u, 300.0f);
        auto* picker    = scene.root->AddChild<ColorPicker>();
        picker->SetColor(0xFF3A7BD5u);
        picker->SetBounds(CenterIn(tile.content, ColorPicker::kDefaultWidthDip, ColorPicker::kDefaultHeightDip));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Slider / Horizontal");
        auto* slider    = scene.root->AddChild<Slider>();
        slider->SetValue(68.0);
        slider->SetTickMarks({0.0, 25.0, 50.0, 75.0, 100.0});
        slider->SetBounds(CenterIn(tile.content, 270.0f, 48.0f));
    }
    {
        const Tile tile   = flow.Next(*scene.root, L"Slider / Hover");
        scene.hoverSlider = scene.root->AddChild<Slider>();
        scene.hoverSlider->SetValue(62.0);
        scene.hoverSlider->SetBounds(CenterIn(tile.content, 270.0f, 48.0f));
    }
    {
        const Tile tile     = flow.Next(*scene.root, L"Slider / Pressed");
        scene.pressedSlider = scene.root->AddChild<Slider>();
        scene.pressedSlider->SetValue(54.0);
        scene.pressedSlider->SetBounds(CenterIn(tile.content, 270.0f, 48.0f));
    }
    {
        const Tile tile   = flow.Next(*scene.root, L"Slider / Touch pressed");
        scene.touchSlider = scene.root->AddChild<Slider>();
        scene.touchSlider->SetValue(40.0);
        scene.touchSlider->SetBounds(CenterIn(tile.content, 270.0f, 48.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Slider / Vertical");
        auto* slider    = scene.root->AddChild<Slider>();
        slider->SetOrientation(SliderOrientation::Vertical);
        slider->SetValue(74.0);
        slider->SetBounds(CenterIn(tile.content, 32.0f, 64.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Toolbar / Icon buttons");
        auto* toolbar   = scene.root->AddChild<Toolbar>();
        toolbar->SetBounds(CenterIn(tile.content, 220.0f, 40.0f));
        const auto bar = toolbar->GetBounds();
        toolbar->AddButton(L"Refresh", L"\xE72C")->SetBounds(D2D1::RectF(bar.left + 8, bar.top + 4, bar.left + 44, bar.bottom - 4));
        toolbar->AddButton(L"Copy", L"\xE8C8")->SetBounds(D2D1::RectF(bar.left + 48, bar.top + 4, bar.left + 84, bar.bottom - 4));
        auto* pin = toolbar->AddToggleButton(L"Pin", L"\xE718");
        pin->SetChecked(true);
        pin->SetBounds(D2D1::RectF(bar.left + 104, bar.top + 4, bar.left + 148, bar.bottom - 4));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"MenuBar / Standard");
        auto* menuBar   = scene.root->AddChild<MenuBar>();
        menuBar->SetBounds(CenterIn(tile.content, 300.0f, 32.0f));
        menuBar->SetItems({
            MenuBarItem{.text = L"File", .mnemonic = L'F'},
            MenuBarItem{.text = L"Edit", .mnemonic = L'E'},
            MenuBarItem{.text = L"View", .mnemonic = L'V'},
        });
        menuBar->SetSelectedIndex(1u);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TabControl / Selected", 2u, 136.0f);
        auto* tabs      = scene.root->AddChild<TabControl>();
        tabs->SetBounds(tile.content);
        tabs->AddTab<Label>(L"Overview", L"Overview page");
        tabs->AddTab<Label>(L"Details", L"Details page");
        tabs->AddTab<Label>(L"Activity", L"Activity page");
        tabs->AddTab<Label>(L"Diagnostics", L"Diagnostics page");
        tabs->SetTabClosable(3u, true);
        tabs->SetSelectedIndex(1u);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ColorSwatch / Accent");
        auto* swatch    = scene.root->AddChild<ColorSwatch>(PackArgbForGallery(theme.palette.accent));
        swatch->SetBounds(CenterIn(tile.content, 52.0f, 52.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Single line");
        auto* field     = scene.root->AddChild<TextField>(L"Search text");
        field->SetClearButtonEnabled(true);
        field->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
        scene.focusedControl = scene.focusedControl ? scene.focusedControl : field;
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Monospace");
        auto* field     = scene.root->AddChild<TextField>(L"x^2 + y^2 = r^2");
        field->SetFontRole(FontRole::Monospace);
        field->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Multiline");
        auto* field     = scene.root->AddChild<TextField>(L"Alpha\nBeta\nGamma");
        field->SetMultiline(true);
        field->SetBounds(CenterIn(tile.content, 280.0f, 58.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Password");
        auto* field     = scene.root->AddChild<TextField>(L"salamander");
        field->SetMasked(true);
        field->SetPasswordRevealMode(PasswordRevealMode::Peek);
        field->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Read-only");
        auto* field     = scene.root->AddChild<TextField>(L"Read-only value");
        field->SetReadOnly(true);
        field->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"RichTextEditor / semantic preview", 2u, 480.0f);
        auto* editor    = scene.root->AddChild<RichTextEditor>(
            L"# Owned Unicode\r\n\r\n**Bold**, *italic*, `code`, ~~strike~~, [link](local) and <u>HTML</u> &amp;.\r\n\r\n"
            L"9. A hanging marker keeps wrapped text aligned with the first text column.\n10. Both items share a text edge.\n\n"
            L"| Language | Text |\n| :--- | ---: |\n| Greek | \u03b2 |\n| Japanese | \u65e5\u672c\u8a9e \U0001f600 |\n\n"
            L"- [x] Checked task\n- [ ] Unchecked task\n\n> Source-preserving semantic preview");
        editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
        editor->SetMarkdownRenderingEnabled(true);
        auto taskAppearance                 = editor->GetAppearance();
        taskAppearance.strikeCompletedTasks = true;
        editor->SetAppearance(taskAppearance);
        editor->SetBounds(tile.content);
    }
    {
        const Tile presentationTile      = flow.Next(*scene.root, L"RichTextEditor / document surface and link cues", 2u, 350.0f);
        constexpr auto* presentationText = L"# Document surface\n\nA focused [link with **style**](local) has a native underline.\n\n"
                                           L"Inactive paragraphs use subdued ink.\n\nSearch highlights preserve source.";
        auto* presentation               = scene.root->AddChild<RichTextEditor>(presentationText);
        presentation->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
        presentation->SetMarkdownRenderingEnabled(true);
        RichTextEditorAppearance appearance;
        appearance.drawBorder                     = false;
        appearance.blendWithWindowBackground      = true;
        appearance.useAccentLinkColor             = true;
        appearance.maximumTextWidthDip            = 520.0f;
        appearance.bodyFontSizeDip                = 16.0f;
        appearance.lineHeightMultiplier           = 1.65f;
        appearance.paragraphSpacingAfterLines     = 1.0f;
        appearance.listItemSpacingDip             = 10.0f;
        appearance.headingFontSizeDip[0]          = 28.0f;
        appearance.headingLineHeightMultiplier[0] = 1.2f;
        presentation->SetAppearance(appearance);
        presentation->SetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy::HoverOrCaret);
        presentation->SetFocusModeEnabled(true);
        const auto text  = presentation->GetText();
        const auto link  = text.find(L"link with");
        const auto match = text.find(L"Search");
        Require(link != std::wstring::npos && match != std::wstring::npos, "gallery presentation fixture has its link and search match");
        presentation->SetSelection({link + 1u, link + 1u});
        const std::array highlights{RichTextSourceHighlight{match, 6u, true}};
        presentation->SetSourceHighlights(highlights);
        presentation->SetBounds(presentationTile.content);
        scene.presentationEditor      = presentation;
        scene.presentationLinkOffset  = link + 1u;
        scene.presentationMatchOffset = match;
        scene.focusedControl          = presentation;
    }
    {
        const Tile sourceTile = flow.Next(*scene.root, L"RichTextEditor / prepared Source syntax ink", 2u, 210.0f);
        auto* sourceEditor    = scene.root->AddChild<RichTextEditor>(
            L"# Source stays exact\n\n- **Emphasis** and [a local link](https://example.invalid/note)\n- `literal tokens` keep every delimiter.\n");
        sourceEditor->SetBounds(sourceTile.content);
        sourceEditor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::CommonMark0312);
        sourceEditor->SetViewMode(RichText::ViewMode::Source);
        RichTextEditorAppearance sourceAppearance;
        sourceAppearance.drawBorder                = false;
        sourceAppearance.blendWithWindowBackground = true;
        sourceAppearance.colorizeMarkdownSource    = true;
        sourceAppearance.bodyFontFamily            = L"Consolas";
        sourceAppearance.bodyFontSizeDip           = 14.0f;
        sourceAppearance.lineHeightMultiplier      = 1.6f;
        sourceEditor->SetAppearance(sourceAppearance);
        sourceEditor->SetReadOnly(true);

        const Tile tile = flow.Next(*scene.root, L"RichTextEditor / composed document", 2u, 560.0f);
        auto* editor    = scene.root->AddChild<RichTextEditor>(L"---\ntitle: Field notes\nauthor: Sample Editor\n---\n\n"
                                                               L"[^second]: Unicode \u03b2 and exact source.\n[^first]: **Styled** note body.\n\n"
                                                               L"### Internal navigation\n\nFirst[^first], second[^second], repeated[^first].\n\n"
                                                               L"Inline $E=mc^2$ and ![sample image](example.png).\n\n"
                                                               L"```mermaid\ngraph LR;A[Draft]-->B[Ready]\n```\n");
        editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetBounds(tile.content);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"RichTextEditor / native C++ mathematics", 2u, 480.0f);
        auto* editor = scene.root->AddChild<RichTextEditor>(L"### Mathematics stays in the document\n\nInline $E=mc^2$ and display notation:\n\n"
                                                            L"$$\nx=\\frac{-b+\\sqrt{b^2-4ac}}{2a}\n$$\n\n$$\n\\begin{bmatrix}a&b\\\\c&d\\end{bmatrix}\n$$\n");
        editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetBounds(tile.content);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"RichTextEditor / native C++ diagrams", 2u, 480.0f);
        auto* editor    = scene.root->AddChild<RichTextEditor>(L"```mermaid\nstateDiagram-v2\ndirection LR\n[*] --> Draft\nDraft --> Published : Save\n```\n\n"
                                                               L"```mermaid\nclassDiagram\ndirection LR\nDocument <|-- Markdown\nMarkdown : +save()\n```\n");
        editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetBounds(tile.content);
    }
    {
        const Tile sequenceTile = flow.Next(*scene.root, L"RichTextEditor / actors, notes and message numbers", 2u, 360.0f);
        auto* sequence          = scene.root->AddChild<RichTextEditor>(L"```mermaid\nsequenceDiagram\nactor Writer\nparticipant App\nautonumber\n"
                                                                       L"Note over Writer,App: Exact source\nWriter->App: Save\nApp-->>Writer: Saved\n```\n");
        sequence->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        sequence->SetMarkdownRenderingEnabled(true);
        sequence->SetBounds(sequenceTile.content);
    }
    {
        // W7.7: a colored formula (authored colors decide their contrast on the page colors), and the flowchart edge styles a
        // connector path draws (a dashed edge and a 3 px colored edge with bends, a hollow marker), and an SVG picture.
        const Tile mathTile = flow.Next(*scene.root, L"RichTextEditor / native C++ colored mathematics", 2u, 300.0f);
        auto* colored       = scene.root->AddChild<RichTextEditor>(
            L"Inline $\\textcolor{red}{E}=mc^2$ and display notation:\n\n"
            L"$$\n\\frac{\\textcolor{blue}{a}+b}{c^2} + \\colorbox{yellow}{\\sqrt{x_1^2}} + \\textcolor{#c04040}{\\sum_{k=1}^{n} k}\n$$\n");
        colored->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        colored->SetMarkdownRenderingEnabled(true);
        colored->SetBounds(mathTile.content);
        const Tile edgeTile = flow.Next(*scene.root, L"RichTextEditor / native C++ flowchart edges", 2u, 520.0f);
        auto* edges =
            scene.root->AddChild<RichTextEditor>(L"```mermaid\nflowchart TD\nA[Draft]-->B[Review]\nB-->C[Ready]\nB-->A\nA-->C\nC-->D[Published]\n"
                                                 L"style A fill:#204080,color:#ffffff\nlinkStyle 0 stroke:#c04040,stroke-width:3px\n"
                                                 L"linkStyle 2 stroke-dasharray:5 5\nlinkStyle 3 stroke:#2080a0,stroke-width:3px,stroke-dasharray:5 5\n```\n");
        edges->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        edges->SetMarkdownRenderingEnabled(true);
        edges->SetBounds(edgeTile.content);
        const Tile svgTile = flow.Next(*scene.root, L"RichTextEditor / SVG picture", 1u, 240.0f);
        auto* svg          = scene.root->AddChild<RichTextEditor>(L"![vector](gallery.svg)\n");
        svg->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        svg->SetMarkdownRenderingEnabled(true);
        svg->SetDocumentFilePath(L"C:\\gallery\\svg.md"); // resolves the relative source; never opened
        svg->SetSvgImagesEnabled(true);
        svg->SetBounds(svgTile.content);
        scene.svgEditor = svg;
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ComboBox / Window");
        auto* combo     = scene.root->AddChild<ComboBox>();
        AddComboItems(*combo);
        combo->SetVariant(ComboBoxVariant::Window);
        combo->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ComboBox / Modern");
        auto* combo     = scene.root->AddChild<ComboBox>();
        AddComboItems(*combo);
        combo->SetVariant(ComboBoxVariant::Modern);
        combo->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ComboBox / Edit");
        auto* combo     = scene.root->AddChild<ComboBox>();
        AddComboItems(*combo);
        combo->SetEditable(true);
        combo->SetText(L"theme");
        combo->SetBounds(CenterIn(tile.content, 280.0f, 32.0f));
    }
    AddComboOpenTile(scene, flow, L"ComboBox / Window open", std::move(menuCaptures.comboWindowOpen));
    AddComboOpenTile(scene, flow, L"ComboBox / Modern open, 48-DIP rows", std::move(menuCaptures.comboModernOpen));
    AddComboOpenTile(scene, flow, L"ComboBox / Edit open", std::move(menuCaptures.comboEditOpen));
    AddComboOpenTile(scene, flow, L"ComboBox / Acrylic open over text", std::move(menuCaptures.comboAcrylicOpen));
    {
        const Tile tile = flow.Next(*scene.root, L"StatusStrip / Sections", 2u);
        auto* status    = scene.root->AddChild<StatusStrip>();
        status->SetBounds(CenterIn(tile.content, 600.0f, 28.0f));
        status->SetSections({
            StatusStrip::Section{.text = L"Ready", .widthDip = 0.0f},
            StatusStrip::Section{.text = L"UTF-8", .widthDip = 80.0f},
            StatusStrip::Section{.text = L"Ln 8, Col 42", .widthDip = 126.0f},
        });
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Menu / Submenu state + icon", 3u, 210.0f);
        auto* menuBar   = scene.root->AddChild<MenuBar>();
        menuBar->SetBounds(D2D1::RectF(tile.content.left + 8.0f, tile.content.top + 2.0f, tile.content.right - 8.0f, tile.content.top + 32.0f));
        menuBar->SetItems({
            MenuBarItem{.text = L"File", .mnemonic = L'F'},
            MenuBarItem{.text = L"Edit", .mnemonic = L'E'},
            MenuBarItem{.text = L"View", .mnemonic = L'V'},
        });
        menuBar->SetSelectedIndex(0u);

        auto* preview = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.menuSubmenu));
        preview->SetBounds(D2D1::RectF(tile.content.left + 8.0f, tile.content.top + 38.0f, tile.content.right - 8.0f, tile.content.bottom - 2.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Menu / Wrapped French names and distinct parent locations", 3u, 340.0f);
        auto* preview   = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.menuDescriptions));
        preview->SetBounds(tile.content);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ScrollPanel / Internal scrollbar", 2u, 148.0f);
        auto* scroll    = scene.root->AddChild<ScrollPanel>();
        scroll->SetBounds(tile.content);
        scroll->SetContentHeight(230.0f);
        scroll->SetScrollOffset(54.0f);
        for (int index = 0; index < 7; ++index)
        {
            auto* row = scroll->AddChild<Label>(std::format(L"Scrollable row {}", index + 1));
            row->SetBounds(D2D1::RectF(tile.content.left + 14.0f,
                                       tile.content.top + 8.0f + (static_cast<float>(index) * 30.0f),
                                       tile.content.right - 32.0f,
                                       tile.content.top + 36.0f + (static_cast<float>(index) * 30.0f)));
        }
    }
    {
        const Tile tile = flow.Next(*scene.root, L"FlexPanel / Intrinsic wrapping", 1u, 158.0f);
        auto* panel     = scene.root->AddChild<FlexPanel>();
        panel->SetBounds(D2D1::RectF(tile.content.left + 8, tile.content.top + 8, tile.content.right - 8, tile.content.bottom - 8));
        RequireSucceeded(panel->SetOrientation(StackOrientation::Horizontal), "gallery horizontal intrinsic flow");
        RequireSucceeded(panel->SetWrap(true), "gallery intrinsic wrapping");
        RequireSucceeded(panel->SetGap(8), "gallery intrinsic gap");
        panel->AddChild<Button>(L"Conserver");
        panel->AddChild<Button>(L"Annuler");
        panel->AddChild<Button>(L"Réessayer");
    }
    {
        const Tile tile = flow.Next(*scene.root, L"FormField / Required and invalid", 2u, 220.0f);
        auto* field     = scene.root->AddChild<FormField>(L"document.name", L"Nom du document");
        field->SetBounds(D2D1::RectF(tile.content.left + 8, tile.content.top + 8, tile.content.right - 8, tile.content.bottom - 8));
        Require(field->AddEditor<TextField>(L"Projet e\u0301 \U0001F642") != nullptr, "gallery form field editor");
        field->SetDescription(L"Ce nom est conservé avec votre document.");
        RequireSucceeded(field->SetRequired(true), "gallery required field semantics");
        RequireSucceeded(field->SetValidation(ValidationState::Error, L"Saisissez un nom unique avant de confirmer."), "gallery textual field error");
    }
    {
        const Tile tile = flow.Next(*scene.root, L"FormPanel / Two columns and separate actions", 2u, 230.0f);
        auto* form      = scene.root->AddChild<FormPanel>();
        form->SetBounds(D2D1::RectF(tile.content.left + 8, tile.content.top + 8, tile.content.right - 8, tile.content.bottom - 52));
        RequireSucceeded(form->SetColumns(2), "gallery form columns");
        auto* width  = form->AddField(L"canvas.width", L"Largeur du dessin");
        auto* height = form->AddField(L"canvas.height", L"Hauteur du dessin");
        Require(width && height, "gallery stable form field identities");
        auto* widthEditor  = width->AddEditor<NumericStepper>();
        auto* heightEditor = height->AddEditor<NumericStepper>();
        Require(widthEditor && heightEditor, "gallery form numeric editors");
        widthEditor->SetValue(1920);
        heightEditor->SetValue(1080);
        width->SetDescription(L"Pixels, de 1 à 4096.");
        height->SetDescription(L"La valeur reste un brouillon.");
        auto* action = scene.root->AddChild<Button>(L"Confirmer les dimensions");
        action->SetBounds(D2D1::RectF(tile.content.left + 8, tile.content.bottom - 40, tile.content.right - 8, tile.content.bottom - 8));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"FormPanel / Beside labels, RTL and errors", 2u, 280.0f);
        auto* form      = scene.root->AddChild<FormPanel>();
        form->SetBounds(D2D1::RectF(tile.content.left + 8, tile.content.top + 8, tile.content.right - 8, tile.content.bottom - 8));
        form->SetFlowDirection(FlowDirection::RightToLeft);
        RequireSucceeded(form->SetLabelPlacement(LabelPlacement::Beside), "gallery shared RTL labels");
        auto* field = form->AddField(L"profile.name", L"اسم المستند");
        auto* mode  = form->AddField(L"profile.mode", L"وضع العرض");
        Require(field && mode && field->AddEditor<TextField>(L"وثيقة جديدة") && mode->AddEditor<ComboBox>(), "gallery RTL form editors");
        field->SetDescription(L"يحافظ التخطيط على النص وترتيب التنقل.");
        RequireSucceeded(field->SetValidation(ValidationState::Error, L"أدخل اسماً فريداً قبل التأكيد."), "gallery RTL textual error");
        AddComboItems(*static_cast<ComboBox*>(mode->GetEditor()));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Tree / Hierarchy", 2u, 156.0f);
        scene.treeModel = std::make_unique<GalleryTreeModel>();
        auto* tree      = scene.root->AddChild<Tree>();
        tree->SetBounds(tile.content);
        tree->SetModel(scene.treeModel.get());
        tree->SetSelectedItemId(3u);
    }
    {
        // Several rows selected, not next to one another: Ctrl+click adds a row, Shift+click a range, and Ctrl+A every row.
        // Tall enough for all four rows: a selected row that is only partly visible paints its fill past the tree's edge.
        const Tile tile            = flow.Next(*scene.root, L"Tree / Multi-select", 2u, 170.0f);
        scene.multiSelectTreeModel = std::make_unique<GalleryTreeModel>();
        auto* tree                 = scene.root->AddChild<Tree>();
        tree->SetBounds(tile.content);
        tree->SetModel(scene.multiSelectTreeModel.get());
        tree->SetMultiSelectEnabled(true);
        tree->SetSelectedItemIds(std::vector<uint64_t>{1u, 3u, 4u});
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Grid / Cell variants", 2u, 176.0f);
        scene.gridModel = std::make_unique<GalleryGridModel>();
        scene.grid      = scene.root->AddChild<Grid>();
        scene.grid->SetBounds(tile.content);
        scene.grid->SetHeaderHeightDip(30.0f);
        scene.grid->SetRowHeightDip(24.0f);
        scene.grid->SetModel(scene.gridModel.get());
        static_cast<void>(scene.grid->RequestSelectRow(1u, 0u));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"PageHost / Transition");
        auto* pageHost  = scene.root->AddChild<PageHost>();
        pageHost->SetBounds(tile.content);
        pageHost->SetPage(BuildGalleryTransitionPage(tile.content, false));
        // W5.6: the capture replaces this page with a second one and freezes the transition half way (CaptureThemeSection).
        scene.pageHost        = pageHost;
        scene.pageHostContent = tile.content;
    }
    {
        // W5.14: the same page change under the Reduce form, beside the full one. One DIP of slack on each side: a capture's
        // size is rounded up to whole pixels, and the preview must not shrink it; its left edge is on a whole DIP.
        const Tile tile  = flow.Next(*scene.root, L"PageHost / Transition (Reduce)");
        auto* preview    = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.reducedPageChange));
        const float left = std::floor(tile.content.left);
        preview->SetBounds(
            D2D1::RectF(left - 1.0f, tile.content.top, left + std::ceil(kGalleryFieldWidthDip) + 1.0f, tile.content.top + kGalleryTransitionHeightDip + 1.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"PopupLayer / Overlay");
        auto* popup     = scene.root->AddChild<PopupLayer>();
        popup->SetBounds(tile.content);
        auto* card = popup->AddChild<CardPanel>();
        card->SetCornerRadius(8.0f);
        card->SetBounds(CenterIn(tile.content, 220.0f, 54.0f));
        auto* label = popup->AddChild<Label>(L"Overlay content");
        label->SetAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        label->SetBounds(CenterIn(tile.content, 200.0f, 34.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TooltipLayer / Tooltip");
        auto* target    = scene.root->AddChild<Button>(L"Hover target");
        target->SetBounds(CenterIn(tile.content, 150.0f, 32.0f));
        scene.tooltipOrigin = D2D1::Point2F(tile.content.left + 16.0f, tile.content.top + 4.0f);
    }

    {
        const Tile tile = flow.Next(*scene.root, L"TagPicker / Selected tags");
        auto* tags      = scene.root->AddChild<TagPicker>();
        tags->SetOptions(L"All", {L"Audio", L"Video", L"Devices"});
        tags->SetSelectedValues({L"Audio", L"Video"});
        tags->SetBounds(tile.content);
    }
    {
        const Tile tile = flow.Next(*scene.root, L"ThroughputGraph / History");
        auto* graph     = scene.root->AddChild<ThroughputGraph>();
        graph->SetBounds(tile.content);
        const std::array<ThroughputGraphSample, 8> samples{{{12}, {24}, {18}, {43}, {28}, {62}, {51}, {74}}};
        graph->SetSamples(samples);
        graph->SetLimit(100);
        graph->SetCurrentValueMarker(74, L"74 MB/s");
    }
    {
        const Tile tile = flow.Next(*scene.root, L"StackPanel / Layout");
        auto* stack     = scene.root->AddChild<StackPanel>();
        stack->SetBounds(tile.content);
        stack->SetGap(4);
        for (int i = 0; i < 2; ++i)
        {
            auto* label = stack->AddChild<Label>(std::format(L"Stacked item {}", i + 1));
            stack->SetChildExtent(label, 26);
        }
        stack->ApplyLayout();
    }
    {
        const Tile tile = flow.Next(*scene.root, L"Panel / Container");
        auto* panel     = scene.root->AddChild<Panel>();
        panel->SetBounds(tile.content);
        auto* label = panel->AddChild<Label>(L"Absolute child layout");
        label->SetBounds(tile.content);
    }
    {
        // Focused TextFields, in a host of their own: the editable caret in its shown phase, and the read-only caret, which is
        // steady (W3.2). Last on the sheet, so no earlier tile moves.
        const Tile tile = flow.Next(*scene.root, L"TextField / Focused");
        auto* preview   = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.textFieldFocused));
        preview->SetBounds(CenterIn(tile.content, kGalleryFieldWidthDip, 34.0f));
    }
    {
        const Tile tile = flow.Next(*scene.root, L"TextField / Focused read-only");
        auto* preview   = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.textFieldFocusedReadOnly));
        preview->SetBounds(CenterIn(tile.content, kGalleryFieldWidthDip, 34.0f));
    }
    {
        // Render effects (W5.3): a card with a label and a button, turned about its centre, faded to 0.6 as one group and
        // clipped to a rounded rectangle. Last on the sheet, so no earlier tile moves.
        const Tile tile = flow.Next(*scene.root, L"Panel / Transformed and faded", 1u, 128.0f);
        auto* card      = scene.root->AddChild<CardPanel>();
        card->SetBounds(CenterIn(tile.content, 200.0f, 64.0f));
        const D2D1_RECT_F bounds = card->GetBounds();
        auto* label              = card->AddChild<Label>(L"Turned card");
        label->SetBounds(D2D1::RectF(bounds.left + 10.0f, bounds.top + 6.0f, bounds.right - 10.0f, bounds.top + 28.0f));
        auto* button = card->AddChild<Button>(L"Faded");
        button->SetBounds(D2D1::RectF(bounds.left + 10.0f, bounds.top + 32.0f, bounds.left + 110.0f, bounds.bottom - 6.0f));
        card->SetClip(D2D1::RoundedRect(D2D1::RectF(0.0f, 0.0f, 200.0f, 64.0f), 10.0f, 10.0f));
        card->SetRenderTransform(D2D1::Matrix3x2F::Rotation(-6.0f));
        card->SetOpacity(0.6f);
    }
    {
        // W10.3: a Grid with two ready rows, two pending rows past their grace and a failed row. Last on the sheet, so no
        // earlier tile moves. The capture stops the clock (CaptureThemeSection).
        const Tile tile            = flow.Next(*scene.root, L"Grid / Rows still loading", 3u, 200.0f);
        scene.placeholderGridModel = std::make_unique<GalleryPlaceholderGridModel>();
        auto* grid                 = scene.root->AddChild<Grid>();
        grid->SetBounds(tile.content);
        grid->SetHeaderHeightDip(30.0f);
        grid->SetRowHeightDip(24.0f);
        grid->SetModel(scene.placeholderGridModel.get());
        scene.hasPlaceholderTiles = true;
    }
    {
        const Tile tile            = flow.Next(*scene.root, L"Tree / Rows that load later", 3u, 200.0f);
        scene.placeholderTreeModel = std::make_unique<GalleryPlaceholderTreeModel>();
        auto* tree                 = scene.root->AddChild<Tree>();
        tree->SetBounds(tile.content);
        tree->SetModel(scene.placeholderTreeModel.get());
    }
    {
        // W5.5: a StackPanel with its layout transition on, four items; the capture takes the first item out and freezes the
        // glide half way (CaptureThemeSection): the three others half way up to their new places, the removed item's picture at
        // half its opacity under them. Last on the sheet, so no earlier tile moves.
        const Tile tile = flow.Next(*scene.root, L"StackPanel / Mid glide", 1u, 160.0f);
        auto* stack     = scene.root->AddChild<StackPanel>();
        stack->SetBounds(tile.content);
        stack->SetGap(6);
        stack->SetLayoutTransitionEnabled(true);
        for (int i = 0; i < 4; ++i)
        {
            auto* item = stack->AddChild<Button>(std::format(L"Item {}", i + 1));
            stack->SetChildExtent(item, 22);
        }
        stack->ApplyLayout();
        scene.glideStack = stack;
    }
    {
        // W5.15: the same Expander in three tiles, one per point of its reveal: collapsed at rest (0), toggled open and frozen
        // half way by the capture (0.5, CaptureThemeSection), open at rest (1). Each sits directly in a StackPanel that glides,
        // with a sibling below it, so the sibling's glide shows at 0.5. The collapsed one shows the leading icon and the
        // summary. Last on the sheet, so no earlier tile moves.
        constexpr float kRevealContentDip = 64.0f;
        const auto addExpanderTile        = [&](std::wstring label, bool expanded, bool decorated) -> StackPanel*
        {
            const Tile tile = flow.Next(*scene.root, std::move(label), 1u, 180.0f);
            auto* stack     = scene.root->AddChild<StackPanel>();
            stack->SetBounds(tile.content);
            stack->SetGap(6);
            stack->SetLayoutTransitionEnabled(true);
            auto* expander = stack->AddChild<Expander>(L"Section");
            if (decorated)
            {
                expander->SetLeadingIcon(L"\uE713");
                expander->SetSummary(L"3 items");
            }
            Require(SUCCEEDED(expander->SetContentHeight(kRevealContentDip)), "gallery Expander tile takes its content height");
            auto* content = expander->SetContent<Panel>();
            Require(content != nullptr, "gallery Expander tile takes its content");
            const float top = tile.content.top + Expander::kHeaderHeightDip;
            auto* text      = content->AddChild<Label>(L"Content of the section");
            text->SetBounds(D2D1::RectF(tile.content.left + 12.0f, top + 2.0f, tile.content.right - 12.0f, top + 22.0f));
            // The button straddles the content's half height (32 DIP), so the clip at 0.5 cuts through it.
            auto* apply = content->AddChild<Button>(L"Apply");
            apply->SetBounds(D2D1::RectF(tile.content.left + 12.0f, top + 24.0f, tile.content.left + 112.0f, top + 54.0f));
            expander->SetExpanded(expanded);
            stack->SetChildExtent(expander, expander->GetLayoutHeight());
            auto* sibling = stack->AddChild<Button>(L"Below");
            stack->SetChildExtent(sibling, 24);
            stack->ApplyLayout();
            if (! expanded && ! decorated)
                scene.revealExpander = expander;
            return stack;
        };
        static_cast<void>(addExpanderTile(L"Expander / Collapsed", false, true));
        scene.revealStack = addExpanderTile(L"Expander / Half revealed", false, false);
        static_cast<void>(addExpanderTile(L"Expander / Expanded", true, false));
    }
    {
        // W5.9: a tab held in mid-drag, in a strip of each direction. Last on the sheet, so no earlier tile moves. The capture
        // is as large as the preview, and its corner is on a multiple of 4 DIP: whole pixels at every scale, nothing resampled.
        const auto addDraggedTabTile = [&](std::wstring label, WindowHostBitmapCapture capture)
        {
            const Tile tile  = flow.Next(*scene.root, std::move(label), 2u, 136.0f);
            auto* preview    = scene.root->AddChild<GalleryBitmapPreview>(std::move(capture));
            const float left = std::ceil(tile.content.left / 4.0f) * 4.0f;
            const float top  = std::ceil(tile.content.top / 4.0f) * 4.0f;
            preview->SetBounds(D2D1::RectF(left, top, left + kGalleryDraggedTabsWidthDip, top + kGalleryDraggedTabsHeightDip));
        };
        addDraggedTabTile(L"TabControl / Reorder drag", std::move(menuCaptures.draggedTab));
        addDraggedTabTile(L"TabControl / Reorder drag (right to left)", std::move(menuCaptures.draggedTabRightToLeft));
    }
    // W5.4: one motion of a control held half way in each tile. Last on the sheet, so no earlier tile moves; placed as the
    // dragged tabs are, so nothing is resampled.
    for (size_t index = 0u; index < kGalleryHeldMotionTiles.size(); ++index)
    {
        const GalleryHeldMotionTile& held = kGalleryHeldMotionTiles[index];
        const Tile tile                   = flow.Next(*scene.root, std::wstring(held.label), 1u, held.heightDip);
        auto* preview                     = scene.root->AddChild<GalleryBitmapPreview>(std::move(menuCaptures.heldMotions[index]));
        const float left                  = std::ceil(tile.content.left / 4.0f) * 4.0f;
        const float top                   = std::ceil(tile.content.top / 4.0f) * 4.0f;
        const D2D1_RECT_F bounds          = D2D1::RectF(left, top, left + held.sizeDip.width, top + held.sizeDip.height);
        Require(bounds.right <= tile.content.right && bounds.bottom <= tile.content.bottom, "a motion held half way fits its gallery tile");
        preview->SetBounds(bounds);
    }
    if (flow.rowHeight > 0.0f)
    {
        flow.NewRow();
    }
    scene.heightDip = std::max(1.0f, flow.y + kMarginDip);
    scene.tiles     = std::move(flow.tiles);
    return scene;
}

[[nodiscard]] UINT DipsToPixelsCeil(const WindowHost& host, float dips) noexcept
{
    return std::max(1u, static_cast<UINT>(std::ceil(host.DipsToPixels(dips))));
}

void ResizeClientArea(AttachedHostWindow& window, UINT widthPx, UINT heightPx)
{
    const HWND hwnd = window.Hwnd();
    RECT rect{0, 0, static_cast<LONG>(widthPx), static_cast<LONG>(heightPx)};
    const DWORD style   = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
    Require(AdjustWindowRectEx(&rect, style, FALSE, exStyle) != FALSE, "gallery window rect adjusts for client size");
    const int outerWidth  = static_cast<int>(rect.right - rect.left);
    const int outerHeight = static_cast<int>(rect.bottom - rect.top);
    // Sheets exceed common desktops. Without this the default tracking limit crops
    // them to the screen, so generated pixels would depend on the display size.
    window.AllowOuterSizeBeyondDesktop(SIZE{outerWidth, outerHeight});
    Require(SetWindowPos(hwnd, nullptr, -32000, -32000, outerWidth, outerHeight, SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "gallery window resizes to requested client area");
}

[[nodiscard]] WindowHostBitmapCapture CaptureThemeSection(const GalleryTheme& theme,
                                                          UINT dpi                              = USER_DEFAULT_SCREEN_DPI,
                                                          std::vector<GalleryTileRecord>* tiles = nullptr)
{
    GalleryScene scene = BuildGalleryScene(theme, CaptureGalleryMenus(theme.palette, dpi));
    if (tiles)
        *tiles = scene.tiles;
    // Borrowed models must survive capture cancellation and accessibility publication during host teardown.
    AttachedHostWindow window;

    ApplyGalleryDpi(window, dpi);
    ResizeClientArea(window, DipsToPixelsCeil(window.Host(), kGalleryWidthDip), DipsToPixelsCeil(window.Host(), scene.heightDip));
    window.Host().SetTheme(theme.palette);
    window.Host().SetRoot(std::move(scene.root));
    // W5.5: the StackPanel tile's pass in its host, which its glide starts from (the scene's own pass ran before the host).
    if (scene.glideStack)
        scene.glideStack->ApplyLayout();
    if (scene.revealStack) // W5.15: the same for the half revealed Expander's StackPanel
        scene.revealStack->ApplyLayout();

    // A full sheet can take longer than an animation tick under ASAN. Bound queue
    // settling by time; the explicit redraw below establishes the captured frame.
    // The first frame is a condition, not a duration: the pump's time can run out before the sheet was ever painted, and the
    // later steps need that paint (the StackPanel tile keeps a removed item's picture only of a panel painted with its glide
    // on, W5.5; the placeholders' waiting starts at it, W10.3). The test watchdog is the only limit.
    // W10.3: the placeholder tiles take their grace from a stopped clock: the first paint at 1,000 ms starts the waiting, the
    // capture is at 1,150 ms (the first instant the bars show; the gallery's themes reduce motion, so they do not pulse and
    // have the full opacity the pulse starts from). No wall clock enters the picture.
    constexpr uint64_t kPlaceholderFirstPaintMs = 1'000u;
    constexpr uint64_t kPlaceholderCaptureMs    = 1'150u;
    const auto restorePlaceholderClock          = wil::scope_exit([&]() noexcept { window.Host().DebugSetAnimationClockForTest(std::nullopt); });
    if (scene.hasPlaceholderTiles)
        window.Host().DebugSetAnimationClockForTest(kPlaceholderFirstPaintMs);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages(100u);
    while (window.Host().DebugGetRenderCount() == 0u)
    {
        RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        window.PumpMessages(100u);
    }

    if (scene.hoverButton)
    {
        scene.hoverButton->OnHoverChanged(window.Host(), true);
    }
    if (scene.selectorHoverButton)
    {
        scene.selectorHoverButton->OnHoverChanged(window.Host(), true);
    }
    if (scene.pressedButton)
    {
        scene.pressedButton->OnHoverChanged(window.Host(), true);
        scene.pressedButton->SetPressed(true);
    }
    if (scene.hoverSlider)
    {
        scene.hoverSlider->OnHoverChanged(window.Host(), true);
    }
    if (scene.pressedSlider)
    {
        const D2D1_RECT_F thumb         = scene.pressedSlider->DebugGetThumbRect();
        const D2D1_POINT_2F thumbCenter = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
        scene.pressedSlider->OnHoverChanged(window.Host(), true);
        static_cast<void>(scene.pressedSlider->OnMouseDown(window.Host(), thumbCenter, false, 0));
    }
    if (scene.touchSlider)
    {
        // A finger on the thumb: the press a touch contact makes, with the halo around it.
        const D2D1_RECT_F thumb         = scene.touchSlider->DebugGetThumbRect();
        const D2D1_POINT_2F thumbCenter = D2D1::Point2F((thumb.left + thumb.right) * 0.5f, (thumb.top + thumb.bottom) * 0.5f);
        window.Host().DebugSetPointerDevice(PointerDevice::Touch);
        static_cast<void>(scene.touchSlider->OnMouseDown(window.Host(), thumbCenter, false, 0));
        window.Host().DebugSetPointerDevice(PointerDevice::Mouse);
    }
    if (scene.focusedControl)
    {
        window.Host().SetFocusControl(scene.focusedControl);
    }
    if (scene.grid)
    {
        static_cast<void>(scene.grid->Tick(window.Host(), 300u));
    }

    // Exercise a native leave arriving between a previously visible tooltip and the final gallery overlay. The
    // synthetic sample is installed after message settling and content preparation below; queued pointer
    // messages are processed before the final fixture is installed.
    if (scene.tooltipOrigin)
    {
        Require(window.Host().SetTooltip(L"Interleaved tooltip", scene.tooltipOrigin.value()), "gallery installs its interleaving tooltip");
        Require(window.Host().HasTooltip() && window.Host().GetTooltipText() == L"Interleaved tooltip",
                "gallery interleaving tooltip is present before native leave");
        Require(PostMessageW(window.Hwnd(), WM_MOUSELEAVE, 0, 0) != FALSE, "gallery posts a native leave to its owned window");
        window.PumpMessages(100u);
        Require(! window.Host().HasTooltip(), "owned-window mouse leave clears the interleaved tooltip before gallery preparation");
    }

    // W5.6: the PageHost tile shows its transition at frozen progress 0.5 (the outgoing page fading out to the leading side,
    // the incoming page fading in, the connected button half way). The gallery's themes reduce motion, which removes page
    // transitions: the diagnostics seam selects the full transition for this capture only.
    Detail::SetPageTransitionModeForTest(Detail::PageTransitionMode::Full);
    const auto restoreTransitionMode = wil::scope_exit([]() noexcept { Detail::SetPageTransitionModeForTest(std::nullopt); });
    if (scene.pageHost)
    {
        scene.pageHost->SetPage(BuildGalleryTransitionPage(scene.pageHostContent, true), L"hero");
        Require(scene.pageHost->HasActiveTransition(), "gallery PageHost tile starts its transition");
        scene.pageHost->DebugFreezeTransitionProgress(0.5f);
    }
    // W5.5: the StackPanel tile shows its layout glide frozen half way: its first item is taken out (and destroyed) and the
    // panel laid out again, so the three others glide up by an item and a gap and the removed item's picture fades out. The
    // gallery's themes reduce motion: the diagnostics seam glides anyway and holds every sample at 0.5, for this capture only.
    Detail::SetLayoutGlideFrozenForTest(0.5f);
    const auto restoreLayoutGlide = wil::scope_exit([]() noexcept { Detail::SetLayoutGlideFrozenForTest(std::nullopt); });
    if (scene.glideStack)
    {
        Require(! scene.glideStack->GetChildren().empty(), "gallery StackPanel tile has items");
        scene.glideStack->TakeChild(0u).reset();
        static_cast<void>(scene.glideStack->CompactChildren());
        scene.glideStack->ApplyLayout();
        Require(PaintExtentAccess::LayoutGlidePictureBytes(*scene.glideStack) > 0u, "gallery StackPanel tile keeps the removed item's picture");
    }
    // W5.15: the half revealed Expander tile is toggled open now and shown at reveal progress 0.5: the content clipped to half its
    // height and faded to half, the chevron half turned, and the sibling below half way down through its StackPanel's glide
    // (held at 0.5 by the layout glide seam above). The gallery's themes reduce motion, which lands the reveal at once: the
    // diagnostics seam paints this Expander's reveal at 0.5 anyway, for this capture only.
    Detail::SetExpanderRevealFrozenForTest(scene.revealExpander, 0.5f);
    const auto restoreExpanderReveal = wil::scope_exit([]() noexcept { Detail::SetExpanderRevealFrozenForTest(nullptr, std::nullopt); });
    if (scene.revealStack && scene.revealExpander)
    {
        scene.revealExpander->SetExpanded(true);
        Require(scene.revealExpander->IsExpanded(), "gallery Expander tile expands");
        scene.revealStack->SetChildExtent(scene.revealExpander, scene.revealExpander->GetLayoutHeight());
        scene.revealStack->ApplyLayout();
    }

    if (scene.hasPlaceholderTiles)
        window.Host().DebugSetAnimationClockForTest(kPlaceholderCaptureMs);
    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages(100u);

    WindowHostBitmapCapture capture;
    Require(PrepareNativeContentForTests(window.Host()), "gallery cooperative controls reach one acknowledged frame");
    if (scene.svgEditor)
    {
        // The application's half of image loading: complete the picture the first preparation asked for, then prepare again.
        constexpr std::string_view vector =
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 40 30'><rect width='40' height='30' fill='#2060c0'/>"
            "<circle cx='20' cy='15' r='9' fill='#f0c020'/><path d='M4 26 L20 4 L36 26 Z' fill='none' stroke='#ffffff' stroke-width='2'/></svg>";
        std::shared_ptr<const RichText::RichImage> picture;
        Require(SUCCEEDED(RichText::RichImage::CreateSvg(160u, 120u, std::as_bytes(std::span(vector)), picture)), "gallery builds its SVG picture");
        std::vector<RichText::RichImageRequest> requests;
        scene.svgEditor->TakePendingImageRequests(requests);
        Require(requests.size() == 1u && scene.svgEditor->CompleteImageRequest(requests.front(), picture), "gallery completes its SVG picture");
        Require(PrepareNativeContentForTests(window.Host()), "gallery SVG picture reaches one acknowledged frame");
    }
    Require(scene.presentationEditor && scene.presentationEditor->HasFocus(), "gallery presentation has logical focus without desktop activation");
    Require(scene.presentationEditor->IsLinkUnderlineVisible(scene.presentationLinkOffset), "gallery presentation exposes its focused caret-link underline");
    const auto matchRects =
        scene.presentationEditor->TryGetTextInputRangeRects(window.Host(), scene.presentationMatchOffset, scene.presentationMatchOffset + 6u);
    Require(matchRects.has_value() && ! matchRects.value().empty(), "gallery presentation search match has acknowledged native geometry");
    const auto presentationBounds = scene.presentationEditor->GetBounds();
    for (const auto& rect : matchRects.value())
    {
        Require(rect.left >= presentationBounds.left - 0.5f && rect.top >= presentationBounds.top - 0.5f && rect.right <= presentationBounds.right + 0.5f &&
                    rect.bottom <= presentationBounds.bottom + 0.5f && rect.right > rect.left && rect.bottom > rect.top,
                "gallery presentation search highlight stays visible within its content tile");
    }
    if (scene.tooltipOrigin)
    {
        Require(window.Host().SetTooltip(L"Tooltip sample", scene.tooltipOrigin.value()), "gallery installs the synthetic tooltip after message settling");
        RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        Require(window.Host().HasTooltip() && window.Host().GetTooltipText() == L"Tooltip sample",
                "gallery installs its exact synthetic tooltip after message settling and preparation");
    }
    // Diagnostics: a sheet whose frame schedule still waits for something holds a control that changes with real time, so
    // two captures of it can differ. Printed only when something is scheduled.
    if (const auto wake = window.Host().DebugGetFrameScheduleWakeForTest(); wake.kind != 0u)
        std::cerr << std::format(
            "  [GALLERY] the sheet is captured with {} tick request(s) scheduled (wake kind {})\n", window.Host().DebugGetTickRequestCountForTest(), wake.kind);
    Require(window.Host().DebugCaptureBitmap(capture), "gallery section bitmap capture succeeds");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "gallery section capture is non-empty");
    return capture;
}

[[nodiscard]] WindowHostBitmapCapture StitchSections(std::span<const WindowHostBitmapCapture> captures)
{
    Require(! captures.empty(), "gallery has at least one section capture");

    UINT widthPx  = 0u;
    UINT heightPx = 0u;
    for (const auto& capture : captures)
    {
        widthPx = std::max(widthPx, capture.widthPx);
        Require(capture.heightPx <= std::numeric_limits<UINT>::max() - heightPx, "gallery stitched image height stays in range");
        heightPx += capture.heightPx;
    }

    WindowHostBitmapCapture stitched;
    stitched.widthPx  = widthPx;
    stitched.heightPx = heightPx;
    stitched.bgraPixels.assign(static_cast<size_t>(widthPx) * static_cast<size_t>(heightPx) * 4u, 0xFFu);

    UINT destinationY = 0u;
    for (const auto& capture : captures)
    {
        const UINT copyWidth = std::min(widthPx, capture.widthPx);
        for (UINT row = 0u; row < capture.heightPx; ++row)
        {
            const size_t sourceOffset      = (static_cast<size_t>(row) * static_cast<size_t>(capture.widthPx)) * 4u;
            const size_t destinationOffset = ((static_cast<size_t>(destinationY + row) * static_cast<size_t>(widthPx))) * 4u;
            std::copy_n(capture.bgraPixels.data() + sourceOffset, static_cast<size_t>(copyWidth) * 4u, stitched.bgraPixels.data() + destinationOffset);
        }
        destinationY += capture.heightPx;
    }

    return stitched;
}

[[nodiscard]] std::wstring MakeThemeGalleryFileSlug(std::wstring_view name)
{
    std::wstring slug;
    bool pendingSeparator = false;
    for (wchar_t ch : name)
    {
        if (ch >= L'A' && ch <= L'Z')
        {
            ch = static_cast<wchar_t>(L'a' + (ch - L'A'));
        }

        if ((ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9'))
        {
            if (pendingSeparator && ! slug.empty())
            {
                slug.push_back(L'-');
            }
            slug.push_back(ch);
            pendingSeparator = false;
            continue;
        }

        pendingSeparator = ! slug.empty();
    }

    return slug.empty() ? L"theme" : slug;
}

[[nodiscard]] std::filesystem::path MakeThemeGalleryOutputPath(const std::filesystem::path& outputDirectory,
                                                               const GalleryTheme& theme,
                                                               std::unordered_map<std::wstring, size_t>& slugCounts)
{
    const std::wstring slug = MakeThemeGalleryFileSlug(theme.slug.empty() ? std::wstring_view(theme.name) : std::wstring_view(theme.slug));
    const size_t count      = ++slugCounts[slug];

    std::wstring fileName = L"theme-controls-" + slug;
    if (count > 1u)
    {
        fileName += L"-" + std::to_wstring(count);
    }
    fileName += L".png";
    return outputDirectory / fileName;
}

constexpr float kButtonAuditWidthDip         = 1680.0f;
constexpr float kButtonAuditMarginDip        = 24.0f;
constexpr float kButtonAuditHeaderHeightDip  = 96.0f;
constexpr float kButtonAuditThemeGapDip      = 18.0f;
constexpr float kButtonAuditStateGapDip      = 10.0f;
constexpr float kButtonAuditRowLabelDip      = 112.0f;
constexpr float kButtonAuditTileHeightDip    = 96.0f;
constexpr float kButtonAuditSectionHeaderDip = 48.0f;

struct ButtonAuditState
{
    std::wstring_view name;
    bool enabled        = true;
    bool hovered        = false;
    bool pressed        = false;
    bool focused        = false;
    bool keyboardFocus  = false;
    float hoverStrength = 0.0f;
    float focusStrength = 0.0f;
};

struct ButtonAuditVariant
{
    std::wstring_view name;
    std::wstring_view buttonText;
    bool primary = false;
};

enum class ButtonAuditQuality : uint8_t
{
    Exempt,
    Fail,
    Aa,
    Aaa,
};

struct ButtonAuditMeasurement
{
    ButtonVisualStyle style{};
    double ratio               = 1.0;
    ButtonAuditQuality quality = ButtonAuditQuality::Fail;
};

struct ButtonAuditThemeSummary
{
    std::wstring name;
    double minimumEnabledRatio = std::numeric_limits<double>::max();
    size_t enabledCount        = 0u;
    size_t aaPassCount         = 0u;
    size_t aaaPassCount        = 0u;
};

constexpr std::array<ButtonAuditState, 5> kButtonAuditStates = {{
    ButtonAuditState{.name = L"Idle", .enabled = true},
    ButtonAuditState{.name = L"Hover", .enabled = true, .hovered = true, .hoverStrength = 1.0f},
    ButtonAuditState{.name = L"Pressed", .enabled = true, .pressed = true},
    ButtonAuditState{.name = L"Keyboard focus", .enabled = true, .focused = true, .keyboardFocus = true, .focusStrength = 1.0f},
    ButtonAuditState{.name = L"Disabled", .enabled = false},
}};

constexpr std::array<ButtonAuditVariant, 2> kButtonAuditVariants = {{
    ButtonAuditVariant{.name = L"Standard", .buttonText = L"Button", .primary = false},
    ButtonAuditVariant{.name = L"Primary", .buttonText = L"Primary", .primary = true},
}};

[[nodiscard]] float ButtonAuditSectionHeightDip() noexcept
{
    return kButtonAuditSectionHeaderDip + (static_cast<float>(kButtonAuditVariants.size()) * kButtonAuditTileHeightDip) +
           (static_cast<float>(kButtonAuditVariants.size() - 1u) * kButtonAuditStateGapDip) + (kButtonAuditMarginDip * 1.25f);
}

[[nodiscard]] D2D1_COLOR_F CompositeColorForAudit(const D2D1_COLOR_F& foreground, const D2D1_COLOR_F& background) noexcept
{
    const float alpha        = ClampUnit(foreground.a);
    const float inverseAlpha = 1.0f - alpha;
    return D2D1::ColorF((foreground.r * alpha) + (background.r * inverseAlpha),
                        (foreground.g * alpha) + (background.g * inverseAlpha),
                        (foreground.b * alpha) + (background.b * inverseAlpha),
                        alpha + (background.a * inverseAlpha));
}

[[nodiscard]] double LinearizeSrgbForAudit(float value) noexcept
{
    const double channel = static_cast<double>(ClampUnit(value));
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

[[nodiscard]] double RelativeLuminanceForAudit(const D2D1_COLOR_F& color) noexcept
{
    return (0.2126 * LinearizeSrgbForAudit(color.r)) + (0.7152 * LinearizeSrgbForAudit(color.g)) + (0.0722 * LinearizeSrgbForAudit(color.b));
}

[[nodiscard]] double ContrastRatioForAudit(const D2D1_COLOR_F& foreground, const D2D1_COLOR_F& background) noexcept
{
    const double foregroundLuminance = RelativeLuminanceForAudit(foreground);
    const double backgroundLuminance = RelativeLuminanceForAudit(background);
    const double lighter             = std::max(foregroundLuminance, backgroundLuminance);
    const double darker              = std::min(foregroundLuminance, backgroundLuminance);
    return (lighter + 0.05) / (darker + 0.05);
}

[[nodiscard]] D2D1_COLOR_F ChooseTextForAudit(const D2D1_COLOR_F& fill) noexcept
{
    const D2D1_COLOR_F white = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    const D2D1_COLOR_F black = D2D1::ColorF(0.02f, 0.02f, 0.02f, 1.0f);
    return ContrastRatioForAudit(white, fill) >= ContrastRatioForAudit(black, fill) ? white : black;
}

[[nodiscard]] std::wstring FormatContrastRatioForAudit(double ratio)
{
    return std::format(L"{:.1f}:1", ratio);
}

[[nodiscard]] ButtonAuditQuality ResolveButtonAuditQuality(double ratio, bool enabled) noexcept
{
    if (! enabled)
    {
        return ButtonAuditQuality::Exempt;
    }
    if (ratio >= 7.0)
    {
        return ButtonAuditQuality::Aaa;
    }
    if (ratio >= 4.5)
    {
        return ButtonAuditQuality::Aa;
    }
    return ButtonAuditQuality::Fail;
}

[[nodiscard]] std::wstring_view ButtonAuditQualityLabel(ButtonAuditQuality quality) noexcept
{
    switch (quality)
    {
        case ButtonAuditQuality::Aaa: return L"AAA";
        case ButtonAuditQuality::Aa: return L"AA";
        case ButtonAuditQuality::Exempt: return L"Exempt";
        case ButtonAuditQuality::Fail:
        default: return L"Fail";
    }
}

[[nodiscard]] D2D1_COLOR_F ButtonAuditQualityFill(ButtonAuditQuality quality, bool dark) noexcept
{
    switch (quality)
    {
        case ButtonAuditQuality::Aaa: return dark ? D2D1::ColorF(0.18f, 0.58f, 0.28f, 1.0f) : D2D1::ColorF(0.70f, 0.93f, 0.76f, 1.0f);
        case ButtonAuditQuality::Aa: return dark ? D2D1::ColorF(0.30f, 0.48f, 0.18f, 1.0f) : D2D1::ColorF(0.83f, 0.92f, 0.66f, 1.0f);
        case ButtonAuditQuality::Exempt: return dark ? D2D1::ColorF(0.32f, 0.32f, 0.32f, 1.0f) : D2D1::ColorF(0.86f, 0.86f, 0.86f, 1.0f);
        case ButtonAuditQuality::Fail:
        default: return dark ? D2D1::ColorF(0.68f, 0.14f, 0.16f, 1.0f) : D2D1::ColorF(1.0f, 0.72f, 0.72f, 1.0f);
    }
}

[[nodiscard]] ButtonAuditMeasurement MeasureButtonForAudit(const ThemePalette& theme,
                                                           const ButtonAuditVariant& variant,
                                                           const ButtonAuditState& state,
                                                           const D2D1_COLOR_F& tileBackground) noexcept
{
    ButtonAuditMeasurement measurement;
    measurement.style = ResolveButtonVisualStyle(
        theme, state.enabled, state.hovered, state.pressed, state.focused, state.keyboardFocus, variant.primary, state.hoverStrength, state.focusStrength);
    const D2D1_COLOR_F effectiveFill = CompositeColorForAudit(measurement.style.fill, tileBackground);
    const D2D1_COLOR_F effectiveText = CompositeColorForAudit(measurement.style.text, effectiveFill);
    measurement.ratio                = ContrastRatioForAudit(effectiveText, effectiveFill);
    measurement.quality              = ResolveButtonAuditQuality(measurement.ratio, state.enabled);
    return measurement;
}

[[nodiscard]] ButtonAuditThemeSummary SummarizeButtonAuditTheme(const GalleryTheme& theme)
{
    ButtonAuditThemeSummary summary{.name = theme.name};
    const D2D1_COLOR_F tileBackground = theme.palette.surfaceBackground;
    for (const ButtonAuditVariant& variant : kButtonAuditVariants)
    {
        for (const ButtonAuditState& state : kButtonAuditStates)
        {
            const ButtonAuditMeasurement measurement = MeasureButtonForAudit(theme.palette, variant, state, tileBackground);
            if (! state.enabled)
            {
                continue;
            }

            ++summary.enabledCount;
            summary.minimumEnabledRatio = std::min(summary.minimumEnabledRatio, measurement.ratio);
            if (measurement.quality == ButtonAuditQuality::Aa || measurement.quality == ButtonAuditQuality::Aaa)
            {
                ++summary.aaPassCount;
            }
            if (measurement.quality == ButtonAuditQuality::Aaa)
            {
                ++summary.aaaPassCount;
            }
        }
    }

    if (summary.enabledCount == 0u)
    {
        summary.minimumEnabledRatio = 0.0;
    }
    return summary;
}

void DrawAuditText(WindowHost& host, std::wstring_view text, const D2D1_RECT_F& rect, FontRole role, const D2D1_COLOR_F& color)
{
    if (auto* brush = host.GetSolidBrush(color))
    {
        host.GetDeviceContext()->DrawTextW(text.data(), static_cast<UINT32>(text.size()), host.GetTextFormat(role), rect, brush, kTextDrawOptions);
    }
}

void DrawAuditBadge(WindowHost& host, const D2D1_RECT_F& rect, std::wstring_view text, const D2D1_COLOR_F& fill, FontRole role = FontRole::Small)
{
    DrawRoundedRect(host, rect, fill, D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f), 4.0f);
    DrawCenteredText(host, text, rect, role, ChooseTextForAudit(fill));
}

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ButtonContrastAuditControl final : public Control
{
public:
    explicit ButtonContrastAuditControl(std::vector<GalleryTheme> themes, bool showHeader) : _themes(std::move(themes)), _showHeader(showHeader)
    {
    }

    void Paint(WindowHost& host) const override
    {
        const D2D1_RECT_F bounds = GetBounds();
        FillRectangle(host, bounds, D2D1::ColorF(0.96f, 0.96f, 0.96f, 1.0f));

        float y = 0.0f;
        if (_showHeader)
        {
            DrawAuditText(host,
                          L"Button state contrast audit",
                          D2D1::RectF(kButtonAuditMarginDip, 12.0f, bounds.right - kButtonAuditMarginDip, 56.0f),
                          FontRole::TitleLarge,
                          D2D1::ColorF(0.04f, 0.04f, 0.04f, 1.0f));
            DrawAuditText(
                host,
                L"Enabled text uses WCAG normal-text thresholds: AA >= 4.5:1, AAA >= 7:1. Disabled controls are shown with contrast but marked exempt.",
                D2D1::RectF(kButtonAuditMarginDip, 62.0f, bounds.right - kButtonAuditMarginDip, 88.0f),
                FontRole::Small,
                D2D1::ColorF(0.22f, 0.22f, 0.22f, 1.0f));
            y = kButtonAuditHeaderHeightDip + kButtonAuditMarginDip;
        }

        for (const GalleryTheme& theme : _themes)
        {
            PaintThemeSection(host, theme, y, bounds.right);
            y += ButtonAuditSectionHeightDip() + kButtonAuditThemeGapDip;
        }
    }

private:
    static void FillRectangle(WindowHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color)
    {
        if (auto* brush = host.GetSolidBrush(color))
        {
            host.GetDeviceContext()->FillRectangle(rect, brush);
        }
    }

    static void DrawRectangle(WindowHost& host, const D2D1_RECT_F& rect, const D2D1_COLOR_F& color, float widthDip = 1.0f)
    {
        if (auto* brush = host.GetSolidBrush(color))
        {
            host.GetDeviceContext()->DrawRectangle(rect, brush, widthDip);
        }
    }

    static void PaintButtonTile(
        WindowHost& host, const GalleryTheme& theme, const ButtonAuditVariant& variant, const ButtonAuditState& state, const D2D1_RECT_F& tileRect)
    {
        const D2D1_COLOR_F tileFill = theme.palette.surfaceBackground;
        DrawRoundedRect(host, tileRect, tileFill, theme.palette.borderDefault, 5.0f);
        DrawAuditText(host,
                      state.name,
                      D2D1::RectF(tileRect.left + 10.0f, tileRect.top + 8.0f, tileRect.right - 10.0f, tileRect.top + 28.0f),
                      FontRole::Small,
                      theme.palette.subduedText);

        const ButtonAuditMeasurement measurement = MeasureButtonForAudit(theme.palette, variant, state, tileFill);
        const D2D1_RECT_F buttonRect             = D2D1::RectF(tileRect.left + 12.0f, tileRect.top + 34.0f, tileRect.right - 12.0f, tileRect.top + 68.0f);
        const D2D1_COLOR_F transparent           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
        DrawRoundedRect(host, buttonRect, measurement.style.fill, measurement.style.showBorder ? measurement.style.border : transparent, 4.0f);
        if (measurement.style.showFocus)
        {
            PaintFocusRing(host, buttonRect, 4.0f);
        }

        const D2D1_RECT_F textRect = D2D1::RectF(buttonRect.left + measurement.style.textOffsetXDip,
                                                 buttonRect.top + measurement.style.textOffsetYDip,
                                                 buttonRect.right + measurement.style.textOffsetXDip,
                                                 buttonRect.bottom + measurement.style.textOffsetYDip);
        DrawCenteredText(host, variant.buttonText, textRect, FontRole::Body, measurement.style.text);

        const D2D1_COLOR_F badgeFill = ButtonAuditQualityFill(measurement.quality, theme.palette.dark);
        const D2D1_RECT_F badgeRect  = D2D1::RectF(tileRect.left + 10.0f, tileRect.bottom - 24.0f, tileRect.left + 74.0f, tileRect.bottom - 6.0f);
        DrawAuditBadge(host, badgeRect, ButtonAuditQualityLabel(measurement.quality), badgeFill);

        DrawAuditText(host,
                      FormatContrastRatioForAudit(measurement.ratio),
                      D2D1::RectF(badgeRect.right + 8.0f, tileRect.bottom - 25.0f, tileRect.right - 8.0f, tileRect.bottom - 4.0f),
                      FontRole::Small,
                      theme.palette.text);
    }

    static void PaintThemeSection(WindowHost& host, const GalleryTheme& theme, float y, float widthDip)
    {
        const float sectionHeight = ButtonAuditSectionHeightDip();
        const D2D1_RECT_F sectionRect =
            D2D1::RectF(kButtonAuditMarginDip, y, std::max(kButtonAuditMarginDip + 1.0f, widthDip - kButtonAuditMarginDip), y + sectionHeight);
        DrawRoundedRect(host, sectionRect, theme.palette.windowBackground, theme.palette.borderDefault, 6.0f);

        const ButtonAuditThemeSummary summary   = SummarizeButtonAuditTheme(theme);
        const bool allAa                        = summary.enabledCount > 0u && summary.aaPassCount == summary.enabledCount;
        const bool allAaa                       = summary.enabledCount > 0u && summary.aaaPassCount == summary.enabledCount;
        const ButtonAuditQuality summaryQuality = allAaa ? ButtonAuditQuality::Aaa : (allAa ? ButtonAuditQuality::Aa : ButtonAuditQuality::Fail);
        const std::wstring summaryText          = std::format(L"{} {}/{} enabled  min {}",
                                                              allAa ? L"Good" : L"Review",
                                                              summary.aaPassCount,
                                                              summary.enabledCount,
                                                              FormatContrastRatioForAudit(summary.minimumEnabledRatio));

        DrawAuditText(host,
                      theme.name,
                      D2D1::RectF(sectionRect.left + 16.0f, sectionRect.top + 12.0f, sectionRect.left + 360.0f, sectionRect.top + 40.0f),
                      FontRole::Header,
                      theme.palette.text);
        DrawAuditBadge(host,
                       D2D1::RectF(sectionRect.right - 310.0f, sectionRect.top + 12.0f, sectionRect.right - 188.0f, sectionRect.top + 36.0f),
                       ButtonAuditQualityLabel(summaryQuality),
                       ButtonAuditQualityFill(summaryQuality, theme.palette.dark),
                       FontRole::BodyStrong);
        DrawAuditText(host,
                      summaryText,
                      D2D1::RectF(sectionRect.right - 178.0f, sectionRect.top + 13.0f, sectionRect.right - 16.0f, sectionRect.top + 38.0f),
                      FontRole::Small,
                      theme.palette.subduedText);

        const float availableWidth = (sectionRect.right - sectionRect.left) - (kButtonAuditMarginDip * 2.0f) - kButtonAuditRowLabelDip -
                                     (kButtonAuditStateGapDip * static_cast<float>(kButtonAuditStates.size() - 1u));
        const float tileWidth      = availableWidth / static_cast<float>(kButtonAuditStates.size());
        const float rowsTop        = sectionRect.top + kButtonAuditSectionHeaderDip;

        for (size_t variantIndex = 0u; variantIndex < kButtonAuditVariants.size(); ++variantIndex)
        {
            const ButtonAuditVariant& variant = kButtonAuditVariants[variantIndex];
            const float rowTop                = rowsTop + (static_cast<float>(variantIndex) * (kButtonAuditTileHeightDip + kButtonAuditStateGapDip));
            DrawAuditText(host,
                          variant.name,
                          D2D1::RectF(sectionRect.left + 16.0f, rowTop + 34.0f, sectionRect.left + 16.0f + kButtonAuditRowLabelDip, rowTop + 58.0f),
                          FontRole::BodyStrong,
                          theme.palette.text);

            float x = sectionRect.left + kButtonAuditMarginDip + kButtonAuditRowLabelDip;
            for (const ButtonAuditState& state : kButtonAuditStates)
            {
                const D2D1_RECT_F tileRect = D2D1::RectF(x, rowTop, x + tileWidth, rowTop + kButtonAuditTileHeightDip);
                PaintButtonTile(host, theme, variant, state, tileRect);
                x += tileWidth + kButtonAuditStateGapDip;
            }
        }

        DrawRectangle(host, sectionRect, theme.palette.borderDefault);
    }

    std::vector<GalleryTheme> _themes;
    bool _showHeader = true;
};
#pragma warning(pop)

[[nodiscard]] WindowHostBitmapCapture CaptureButtonContrastAuditSlice(std::vector<GalleryTheme> themes, bool showHeader, float heightDip)
{
    AttachedHostWindow window;
    ResizeClientArea(window, static_cast<UINT>(std::ceil(kButtonAuditWidthDip)), static_cast<UINT>(std::ceil(heightDip)));
    ThemePalette hostTheme  = MakeDefaultThemePalette(false);
    hostTheme.reducedMotion = true;
    window.Host().SetTheme(hostTheme);
    window.Host().SetRoot(std::make_unique<ButtonContrastAuditControl>(std::move(themes), showHeader));

    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    RedrawWindow(window.Hwnd(), nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    window.PumpMessages();

    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "button contrast audit bitmap slice capture succeeds");
    Require(capture.widthPx > 0u && capture.heightPx > 0u && ! capture.bgraPixels.empty(), "button contrast audit slice capture is non-empty");
    return capture;
}
} // namespace

void RunGalleryGenerator(const std::filesystem::path& outputPath)
{
    const std::vector<GalleryTheme> themes = BuildGalleryThemes();
    Require(! themes.empty(), "gallery theme list is non-empty");

    std::vector<WindowHostBitmapCapture> sections;
    sections.reserve(themes.size());
    for (const GalleryTheme& theme : themes)
    {
        std::wcerr << L"  [GALLERY] Rendering " << theme.name << L'\n' << std::flush;
        sections.push_back(CaptureThemeSection(theme));
    }

    WindowHostBitmapCapture gallery = StitchSections(sections);
    std::error_code ec;
    const std::filesystem::path absoluteOutput = std::filesystem::absolute(outputPath, ec);
    Require(! ec, "gallery output path resolves to an absolute path");
    ec.clear();
    std::filesystem::remove(absoluteOutput, ec);
    Require(SaveWindowHostBitmapCaptureAsPngForTest(absoluteOutput, gallery), "gallery PNG is written");
    ec.clear();
    Require(std::filesystem::exists(absoluteOutput, ec) && ! ec, "gallery PNG exists after writing");

    std::wcout << L"Gallery image written: " << absoluteOutput.wstring() << L'\n';
}

void RunGalleryGeneratorPerTheme(const std::filesystem::path& outputDirectory)
{
    const std::vector<GalleryTheme> themes = BuildGalleryThemes();
    Require(! themes.empty(), "gallery theme list is non-empty");

    std::error_code ec;
    const std::filesystem::path absoluteOutputDirectory = std::filesystem::absolute(outputDirectory, ec);
    Require(! ec, "gallery output directory resolves to an absolute path");
    ec.clear();
    std::filesystem::create_directories(absoluteOutputDirectory, ec);
    Require(! ec, "gallery output directory is created");

    std::unordered_map<std::wstring, size_t> slugCounts;
    for (const GalleryTheme& theme : themes)
    {
        std::wcerr << L"  [GALLERY] Rendering " << theme.name << L'\n' << std::flush;
        WindowHostBitmapCapture capture        = CaptureThemeSection(theme);
        const std::filesystem::path outputPath = MakeThemeGalleryOutputPath(absoluteOutputDirectory, theme, slugCounts);

        ec.clear();
        std::filesystem::remove(outputPath, ec);
        Require(SaveWindowHostBitmapCaptureAsPngForTest(outputPath, capture), "gallery theme PNG is written");
        ec.clear();
        Require(std::filesystem::exists(outputPath, ec) && ! ec, "gallery theme PNG exists after writing");

        std::wcout << L"Gallery theme image written: " << outputPath.wstring() << L'\n';
    }
}

bool IsSupportedGalleryScalePercent(UINT percent) noexcept
{
    // Whole-number DPIs only (96 x percent / 100), up to the 300% a full sheet still fits in one Direct3D texture.
    return percent >= 100u && percent <= 300u && (percent * USER_DEFAULT_SCREEN_DPI) % 100u == 0u;
}

namespace
{
struct GalleryTileCapture
{
    std::wstring slug;
    std::wstring label;
    D2D1_RECT_F outerDip = D2D1::RectF();
    RECT rectPx{};
    WindowHostBitmapCapture pixels;
};

[[nodiscard]] UINT GalleryDpiForScalePercent(UINT percent) noexcept
{
    return (percent * USER_DEFAULT_SCREEN_DPI) / 100u;
}

// A tile's frame in device pixels at a DPI: each DIP edge rounded to the nearest pixel, in the float arithmetic the library
// snaps the card's frame with (SnapDipAt: std::round(dip * scale) with scale = dpi / 96.0f). At 175% an edge such as the
// 247.142853 DIP left of the second column is 432.5 in float but 432.49999 in double: rounding in double cut the picture one
// pixel left of the frame the library draws.
[[nodiscard]] RECT GalleryTileRectPx(const D2D1_RECT_F& outerDip, UINT dpi) noexcept
{
    const float scale = static_cast<float>(dpi) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
    return RECT{static_cast<LONG>(std::round(outerDip.left * scale)),
                static_cast<LONG>(std::round(outerDip.top * scale)),
                static_cast<LONG>(std::round(outerDip.right * scale)),
                static_cast<LONG>(std::round(outerDip.bottom * scale))};
}

[[nodiscard]] WindowHostBitmapCapture CropGalleryCapture(const WindowHostBitmapCapture& sheet, const RECT& rectPx)
{
    Require(rectPx.left >= 0 && rectPx.top >= 0 && rectPx.right > rectPx.left && rectPx.bottom > rectPx.top &&
                rectPx.right <= static_cast<LONG>(sheet.widthPx) && rectPx.bottom <= static_cast<LONG>(sheet.heightPx),
            "gallery tile lies within its sheet");
    WindowHostBitmapCapture tile;
    tile.widthPx  = static_cast<UINT>(rectPx.right - rectPx.left);
    tile.heightPx = static_cast<UINT>(rectPx.bottom - rectPx.top);
    tile.bgraPixels.resize(static_cast<size_t>(tile.widthPx) * static_cast<size_t>(tile.heightPx) * 4u);
    for (UINT row = 0u; row < tile.heightPx; ++row)
    {
        const size_t sourceOffset = ((static_cast<size_t>(rectPx.top) + row) * static_cast<size_t>(sheet.widthPx) + static_cast<size_t>(rectPx.left)) * 4u;
        std::copy_n(sheet.bgraPixels.data() + sourceOffset,
                    static_cast<size_t>(tile.widthPx) * 4u,
                    tile.bgraPixels.data() + (static_cast<size_t>(row) * static_cast<size_t>(tile.widthPx) * 4u));
    }
    return tile;
}

// A filter names a tile by its control ("TextField"), its caption ("TextField / Multiline") or its file name
// ("textfield-multiline"), compared as file slugs, so case, spaces and slashes do not matter.
[[nodiscard]] bool GalleryTileMatches(std::wstring_view filterSlug, std::wstring_view label, std::wstring_view slug)
{
    if (filterSlug == slug)
        return true;
    const size_t separator = label.find(L" / ");
    return MakeThemeGalleryFileSlug(label.substr(0, separator)) == filterSlug;
}

// Renders one theme's sheet at a DPI through the gallery's own capture and crops the tiles the filters name (every tile
// when there are none). `filterMatched` records which filters named at least one tile.
[[nodiscard]] std::vector<GalleryTileCapture> CaptureGalleryTiles(
    const GalleryTheme& theme, UINT dpi, std::span<const std::wstring> filters, std::vector<bool>& filterMatched, WindowHostBitmapCapture* sheetOut = nullptr)
{
    std::vector<GalleryTileRecord> records;
    WindowHostBitmapCapture sheet = CaptureThemeSection(theme, dpi, &records);
    Require(! records.empty(), "gallery sheet records its tiles");
    const double scale = static_cast<double>(dpi) / static_cast<double>(USER_DEFAULT_SCREEN_DPI);
    Require(sheet.widthPx == static_cast<UINT>(std::ceil(static_cast<double>(kGalleryWidthDip) * scale)), "gallery sheet width follows the capture DPI");

    std::vector<std::wstring> filterSlugs;
    for (const std::wstring& filter : filters)
        filterSlugs.push_back(MakeThemeGalleryFileSlug(filter));
    filterMatched.assign(filters.size(), false);

    std::unordered_map<std::wstring, size_t> slugCounts;
    std::vector<GalleryTileCapture> tiles;
    for (const GalleryTileRecord& record : records)
    {
        std::wstring slug  = MakeThemeGalleryFileSlug(record.label);
        const size_t count = ++slugCounts[slug];
        if (count > 1u)
            slug += L"-" + std::to_wstring(count);

        bool selected = filterSlugs.empty();
        for (size_t index = 0u; index < filterSlugs.size(); ++index)
        {
            if (GalleryTileMatches(filterSlugs[index], record.label, slug))
            {
                filterMatched[index] = true;
                selected             = true;
            }
        }
        if (! selected)
            continue;

        const RECT rectPx = GalleryTileRectPx(record.outerDip, dpi);
        tiles.push_back(GalleryTileCapture{
            .slug = std::move(slug), .label = record.label, .outerDip = record.outerDip, .rectPx = rectPx, .pixels = CropGalleryCapture(sheet, rectPx)});
    }
    if (sheetOut)
        *sheetOut = std::move(sheet);
    return tiles;
}

[[nodiscard]] std::string GalleryJsonString(std::wstring_view text)
{
    std::string json = "\"";
    for (const wchar_t ch : text)
    {
        if (ch == L'"' || ch == L'\\')
        {
            json.push_back('\\');
            json.push_back(static_cast<char>(ch));
        }
        else if (ch >= 0x20 && ch < 0x7F)
        {
            json.push_back(static_cast<char>(ch));
        }
        else
        {
            json += std::format("\\u{:04x}", static_cast<unsigned>(ch));
        }
    }
    json.push_back('"');
    return json;
}

// The adapter the captures used: WARP when forced; otherwise the default adapter, which the host uses unless hardware
// device creation fails and it falls back to WARP.
[[nodiscard]] std::wstring DescribeGalleryAdapter(bool forceWarp)
{
    if (forceWarp)
        return L"WARP (forced)";
    wil::com_ptr_nothrow<IDXGIFactory1> factory;
    wil::com_ptr_nothrow<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.put()))) || FAILED(factory->EnumAdapters1(0u, adapter.put())) || FAILED(adapter->GetDesc1(&description)))
        return L"default adapter (unidentified)";
    return std::wstring(description.Description) + L" (default adapter)";
}
} // namespace

void RunGalleryTileCaptures(const std::filesystem::path& outputDirectory,
                            const std::vector<UINT>& scalePercents,
                            const std::vector<std::wstring>& tileFilters,
                            const std::vector<std::wstring>& themeSlugs,
                            bool forceWarp)
{
    Require(! scalePercents.empty(), "gallery tile capture names at least one scale");
    for (const UINT percent : scalePercents)
        Require(IsSupportedGalleryScalePercent(percent), "gallery tile capture scale is supported");
#if DXUI_ENABLE_DIAGNOSTICS
    // W7.7 pixel evidence: DXUI_GALLERY_EDGE_CONNECTORS=1 strokes flowchart connectors one DrawLine per segment, as before
    // their prepared path, and =2 not at all, so that a capture can separate the connectors from everything else.
    {
        wchar_t connectors[8]{};
        if (GetEnvironmentVariableW(L"DXUI_GALLERY_EDGE_CONNECTORS", connectors, 8u) != 0u)
            DxUi::RichText::Detail::testRichFlowchartConnectors = static_cast<unsigned>(_wtoi(connectors));
    }
    const auto restoreConnectors = wil::scope_exit([]() noexcept { DxUi::RichText::Detail::testRichFlowchartConnectors = 0u; });
#endif

    std::vector<GalleryTheme> themes;
    for (GalleryTheme& theme : BuildGalleryThemes())
    {
        if (themeSlugs.empty() || std::ranges::find(themeSlugs, theme.slug) != themeSlugs.end())
            themes.push_back(std::move(theme));
    }
    for (const std::wstring& slug : themeSlugs)
    {
        if (std::ranges::none_of(themes, [&](const GalleryTheme& theme) { return theme.slug == slug; }))
            std::wcerr << L"  [GALLERY] Unknown theme: " << slug << L'\n';
    }
    Require(! themes.empty() && themes.size() == (themeSlugs.empty() ? themes.size() : themeSlugs.size()), "every requested gallery theme exists");

    std::error_code ec;
    const std::filesystem::path root = std::filesystem::absolute(outputDirectory, ec);
    Require(! ec, "gallery tile output directory resolves to an absolute path");
    std::filesystem::create_directories(root, ec);
    Require(! ec, "gallery tile output directory is created");

    // Every host this thread attaches while the anchor lives shares its WARP device, menu popups included.
    std::optional<AttachedHostWindow> warpAnchor;
    if (forceWarp)
        warpAnchor.emplace(WindowHost::PresentationMode::HwndSwapChain, true);

    std::vector<std::wstring> labels;
    std::vector<D2D1_RECT_F> frames;
    std::vector<std::wstring> labelSlugs;
    std::vector<bool> anyFilterMatched(tileFilters.size(), false);
    for (const UINT percent : scalePercents)
    {
        const UINT dpi = GalleryDpiForScalePercent(percent);
        for (const GalleryTheme& theme : themes)
        {
            std::wcerr << L"  [GALLERY] Rendering " << theme.name << L" at " << percent << L"%\n" << std::flush;
            std::vector<bool> filterMatched;
            const std::vector<GalleryTileCapture> tiles = CaptureGalleryTiles(theme, dpi, tileFilters, filterMatched);
            for (size_t index = 0u; index < filterMatched.size(); ++index)
                anyFilterMatched[index] = anyFilterMatched[index] || filterMatched[index];
            const std::filesystem::path directory = root / std::to_wstring(percent) / theme.slug;
            for (const GalleryTileCapture& tile : tiles)
            {
                const std::filesystem::path path = directory / (tile.slug + L".png");
                ec.clear();
                std::filesystem::remove(path, ec);
                Require(SaveWindowHostBitmapCaptureAsPngForTest(path, tile.pixels), "gallery tile PNG is written");
                if (std::ranges::find(labelSlugs, tile.slug) == labelSlugs.end())
                {
                    labelSlugs.push_back(tile.slug);
                    labels.push_back(tile.label);
                    frames.push_back(tile.outerDip);
                }
            }
        }
    }
    for (size_t index = 0u; index < tileFilters.size(); ++index)
    {
        if (! anyFilterMatched[index])
            std::wcerr << L"  [GALLERY] No tile matches: " << tileFilters[index] << L'\n';
    }
    Require(std::ranges::all_of(anyFilterMatched, [](bool matched) { return matched; }), "every gallery tile filter names at least one tile");

    // The run's own description: what tooling cannot read from the PNGs (adapter, DPI, captions).
    std::string json = "{\n  \"schemaVersion\": 1,\n  \"adapter\": " + GalleryJsonString(DescribeGalleryAdapter(forceWarp)) +
                       ",\n  \"forceWarp\": " + (forceWarp ? "true" : "false") + ",\n  \"scales\": [";
    for (size_t index = 0u; index < scalePercents.size(); ++index)
        json +=
            std::format("{}{{ \"percent\": {}, \"dpi\": {} }}", index == 0u ? "" : ", ", scalePercents[index], GalleryDpiForScalePercent(scalePercents[index]));
    json += "],\n  \"themes\": [";
    for (size_t index = 0u; index < themes.size(); ++index)
        json += (index == 0u ? "" : ", ") + GalleryJsonString(themes[index].slug);
    json += "],\n  \"tileFilters\": [";
    for (size_t index = 0u; index < tileFilters.size(); ++index)
        json += (index == 0u ? "" : ", ") + GalleryJsonString(tileFilters[index]);
    json += "],\n  \"tiles\": [";
    for (size_t index = 0u; index < labels.size(); ++index)
        json += std::format("{}\n    {{ \"slug\": {}, \"label\": {}, \"frameDip\": [{}, {}, {}, {}] }}",
                            index == 0u ? "" : ",",
                            GalleryJsonString(labelSlugs[index]),
                            GalleryJsonString(labels[index]),
                            frames[index].left,
                            frames[index].top,
                            frames[index].right,
                            frames[index].bottom);
    json += "\n  ]\n}\n";
    const std::filesystem::path capturePath = root / L"capture.json";
    {
        std::ofstream file(capturePath, std::ios::binary | std::ios::trunc);
        file.write(json.data(), static_cast<std::streamsize>(json.size()));
        Require(static_cast<bool>(file), "gallery capture description is written");
    }
    std::wcout << L"Gallery tiles written: " << root.wstring() << L'\n';
}

namespace
{
const GalleryTheme& LightGalleryTheme()
{
    static const std::vector<GalleryTheme> themes = BuildGalleryThemes();
    return themes.front();
}

// When two captures of one sheet differ: the rectangle the differing pixels span, every tile they fall in with its count,
// and both crops of that rectangle under .build/test-artifacts/gallery-determinism/<process>, so the next failure names its
// source. Printed only when the captures differ. Without `keepPictures` it only prints.
void ReportGallerySheetDifference(const WindowHostBitmapCapture& first,
                                  const WindowHostBitmapCapture& second,
                                  std::span<const GalleryTileRecord> records,
                                  UINT dpi          = USER_DEFAULT_SCREEN_DPI,
                                  bool keepPictures = true)
{
    if (first.widthPx != second.widthPx || first.heightPx != second.heightPx)
        return;
    RECT span{LONG_MAX, LONG_MAX, LONG_MIN, LONG_MIN};
    std::vector<size_t> perTile(records.size(), 0u);
    size_t outsideTiles = 0u;
    for (UINT y = 0u; y < first.heightPx; ++y)
        for (UINT x = 0u; x < first.widthPx; ++x)
        {
            const size_t offset = (static_cast<size_t>(y) * first.widthPx + x) * 4u;
            if (std::memcmp(first.bgraPixels.data() + offset, second.bgraPixels.data() + offset, 4u) == 0)
                continue;
            span.left   = (std::min)(span.left, static_cast<LONG>(x));
            span.top    = (std::min)(span.top, static_cast<LONG>(y));
            span.right  = (std::max)(span.right, static_cast<LONG>(x) + 1);
            span.bottom = (std::max)(span.bottom, static_cast<LONG>(y) + 1);
            bool inTile = false;
            for (size_t index = 0u; index < records.size(); ++index)
            {
                const RECT tile = GalleryTileRectPx(records[index].outerDip, dpi);
                if (static_cast<LONG>(x) >= tile.left && static_cast<LONG>(x) < tile.right && static_cast<LONG>(y) >= tile.top &&
                    static_cast<LONG>(y) < tile.bottom)
                {
                    ++perTile[index];
                    inTile = true;
                }
            }
            outsideTiles += inTile ? 0u : 1u;
        }
    if (span.left > span.right)
        return;
    std::cerr << std::format("  [GALLERY] the two captures differ in ({},{})-({},{})\n", span.left, span.top, span.right, span.bottom);
    for (size_t index = 0u; index < records.size(); ++index)
        if (perTile[index] != 0u)
            std::wcerr << L"  [GALLERY]   " << perTile[index] << L" differing pixels in tile \"" << records[index].label << L"\"\n";
    if (outsideTiles != 0u)
        std::cerr << "  [GALLERY]   " << outsideTiles << " differing pixels outside every tile\n";
    if (! keepPictures)
        return;
    const std::filesystem::path directory =
        FindRepoRootForDxUiTests() / L".build" / L"test-artifacts" / L"gallery-determinism" / std::to_wstring(GetCurrentProcessId());
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (SaveWindowHostBitmapCaptureAsPngForTest(directory / L"first-crop.png", CropGalleryCapture(first, span)) &&
        SaveWindowHostBitmapCaptureAsPngForTest(directory / L"second-crop.png", CropGalleryCapture(second, span)) &&
        SaveWindowHostBitmapCaptureAsPngForTest(directory / L"first-sheet.png", first) &&
        SaveWindowHostBitmapCaptureAsPngForTest(directory / L"second-sheet.png", second))
        std::cerr << "  [GALLERY]   crops and sheets written to " << directory.string() << '\n';
}

// Windows can draw some glyphs of a face and size a little differently just after the machine first uses them, and switch once
// within about a second (Specs/Testing/Testing_Validation.md). A verified capture that spans the switch reports pixels no
// control changed, and two captures around it differ. So the sheet is painted first with nothing verified, each time on a
// device stack of its own (no glyph image a device holds passes to the next capture), until two captures in a row are equal.
// Past the bound the real capture judges: nothing fails here.
void PaintGallerySheetBeforeCapture(const GalleryTheme& theme, UINT dpi)
{
    constexpr unsigned kMaximumCaptures = 5u;
    const bool verified                 = Detail::GetPaintRegionVerificationForTest();
    Detail::SetPaintRegionVerificationForTest(false);
    const auto restoreVerification = wil::scope_exit([&]() noexcept { Detail::SetPaintRegionVerificationForTest(verified); });

    WindowHostBitmapCapture previous;
    unsigned captures = 0u;
    bool equal        = false;
    while (! equal && captures < kMaximumCaptures)
    {
        std::vector<GalleryTileRecord> records;
        WindowHostBitmapCapture current = CaptureThemeSection(theme, dpi, &records);
        static_cast<void>(ReleaseRetainedNativeDeviceStack());
        Require(! HasSharedDeviceStackForTest(GetCurrentThreadId()), "a gallery sheet painted before its capture leaves no device stack behind");
        ++captures;
        if (captures > 1u)
        {
            const BitmapComparisonStats stats = CompareWindowHostBitmapCapturesForTest(current, previous, 0u);
            equal                             = stats.totalPixels > 0u && stats.differingPixels == 0u;
            if (! equal)
            {
                std::cerr << std::format("  [GALLERY] sheet at {} DPI: paints {} and {} before its capture differ in {} pixels, by at most {} levels\n",
                                         dpi,
                                         captures - 1u,
                                         captures,
                                         stats.differingPixels,
                                         stats.maxChannelDelta);
                ReportGallerySheetDifference(previous, current, records, dpi, false);
            }
        }
        previous = std::move(current);
    }
    std::cerr << std::format(
        "  [GALLERY] sheet at {} DPI painted {} times before its capture, the last two {}\n", dpi, captures, equal ? "equal" : "still different");
}

// A tile captured at 100% through the scale option is today's sheet, cropped: the option adds no second capture path.
void TestGalleryTileCaptureAtOneHundredPercentMatchesTheSheet()
{
    const GalleryTheme& theme = LightGalleryTheme();
    // In every configuration: the two captures below are compared with each other, verified or not.
    PaintGallerySheetBeforeCapture(theme, USER_DEFAULT_SCREEN_DPI);
    std::vector<GalleryTileRecord> records;
    const WindowHostBitmapCapture today   = CaptureThemeSection(theme, USER_DEFAULT_SCREEN_DPI, &records);
    const std::vector<std::wstring> named = {L"StatusStrip", L"TextField"};
    std::vector<bool> matched;
    WindowHostBitmapCapture optionSheet;
    const std::vector<GalleryTileCapture> tiles = CaptureGalleryTiles(theme, USER_DEFAULT_SCREEN_DPI, named, matched, &optionSheet);

    Require(matched.size() == 2u && matched[0] && matched[1], "both tile filters name gallery tiles");
    Require(tiles.size() == 8u, "the filters select the StatusStrip tile and the seven TextField tiles (two focused, W3.2)");
    Require(optionSheet.widthPx == today.widthPx && optionSheet.heightPx == today.heightPx, "a 100% sheet keeps today's size");
    const BitmapComparisonStats sheetStats = CompareWindowHostBitmapCapturesForTest(optionSheet, today, 0u);
    if (sheetStats.differingPixels != 0u)
        ReportGallerySheetDifference(today, optionSheet, records);
    Require(sheetStats.totalPixels > 0u && sheetStats.differingPixels == 0u, "a 100% sheet through the scale option is today's sheet pixel for pixel");
    for (const GalleryTileCapture& tile : tiles)
    {
        const BitmapComparisonStats stats = CompareWindowHostBitmapCapturesForTest(tile.pixels, CropGalleryCapture(today, tile.rectPx), 0u);
        Require(stats.totalPixels > 0u && stats.differingPixels == 0u, "a 100% tile is today's capture of that tile pixel for pixel");
    }
}

// At 125% and 150% the same tiles are rendered, not resampled, at the scaled pixel size of their DIP frame.
void TestGalleryTileCapturesAtScaleHaveScaledPixelSizes()
{
    const GalleryTheme& theme             = LightGalleryTheme();
    const std::vector<std::wstring> named = {L"StatusStrip", L"TextField / Multiline"};
    std::vector<bool> matched;
    // Nothing here compares pixels: only the frame verifier, where it is on, can see a font's switch.
    const bool verified = Detail::GetPaintRegionVerificationForTest();
    if (verified)
        PaintGallerySheetBeforeCapture(theme, USER_DEFAULT_SCREEN_DPI);
    const std::vector<GalleryTileCapture> base = CaptureGalleryTiles(theme, USER_DEFAULT_SCREEN_DPI, named, matched);
    Require(base.size() == 2u, "the filters select one StatusStrip tile and the multiline TextField tile");

    for (const UINT percent : {125u, 150u})
    {
        const UINT dpi = GalleryDpiForScalePercent(percent);
        if (verified)
            PaintGallerySheetBeforeCapture(theme, dpi);
        WindowHostBitmapCapture sheet;
        const std::vector<GalleryTileCapture> scaled = CaptureGalleryTiles(theme, dpi, named, matched, &sheet);
        Require(scaled.size() == base.size(), "a scaled capture selects the same tiles");
        const double factor = static_cast<double>(percent) / 100.0;
        Require(sheet.widthPx == static_cast<UINT>(std::ceil(1600.0 * factor)), "the scaled sheet is 1600 DIPs wide in pixels");
        for (size_t index = 0u; index < scaled.size(); ++index)
        {
            const GalleryTileCapture& tile = scaled[index];
            Require(tile.slug == base[index].slug, "a scaled capture keeps the tiles' names");
            const LONG expectedWidth  = tile.rectPx.right - tile.rectPx.left;
            const LONG expectedHeight = tile.rectPx.bottom - tile.rectPx.top;
            Require(static_cast<LONG>(tile.pixels.widthPx) == expectedWidth && static_cast<LONG>(tile.pixels.heightPx) == expectedHeight,
                    "a scaled tile has its frame's pixel size");
            // Each edge rounds to the nearest pixel, so a size is within one pixel of its DIP size times the scale.
            const double widthDip  = static_cast<double>(base[index].outerDip.right - base[index].outerDip.left);
            const double heightDip = static_cast<double>(base[index].outerDip.bottom - base[index].outerDip.top);
            Require(std::abs(static_cast<double>(tile.pixels.widthPx) - widthDip * factor) <= 1.0 &&
                        std::abs(static_cast<double>(tile.pixels.heightPx) - heightDip * factor) <= 1.0,
                    "a scaled tile is its DIP frame's size times the scale, within one pixel");
        }
    }
}

// The two dragged tab tiles (W5.9), in both directions, in Light and in High Contrast, at 100% and 150%: captured twice they
// are the same pixels, the gap shows the strip, and beside the lifted picture's edge there is its shadow, or in High Contrast
// the strip itself, the edge being the border, square at its corner.
void TestGalleryDraggedTabTiles()
{
    const std::vector<GalleryTheme> themes = BuildGalleryThemes();
    for (const wchar_t* const slug : {L"light", L"high-contrast"})
        for (const bool rightToLeft : {false, true})
            for (const UINT percent : {100u, 150u})
            {
                const auto theme = std::ranges::find(themes, std::wstring_view(slug), &GalleryTheme::slug);
                Require(theme != themes.end(), "the dragged tab's theme is one of the gallery's");
                const UINT dpi                       = GalleryDpiForScalePercent(percent);
                const GalleryDraggedTabCapture tile  = CaptureDraggedTabForGallery(theme->palette, rightToLeft, dpi);
                const GalleryDraggedTabCapture again = CaptureDraggedTabForGallery(theme->palette, rightToLeft, dpi);
                const BitmapComparisonStats repeated = CompareWindowHostBitmapCapturesForTest(tile.pixels, again.pixels, 0u);
                const float scale                    = static_cast<float>(dpi) / static_cast<float>(USER_DEFAULT_SCREEN_DPI);
                const auto device                    = [scale](float dip) { return std::lround(dip * scale); };
                const auto pixel                     = [&tile](long x, long y)
                {
                    Require(x >= 0 && y >= 0 && x < static_cast<long>(tile.pixels.widthPx) && y < static_cast<long>(tile.pixels.heightPx),
                            "a checked pixel of the dragged tab tile lies within it");
                    const size_t offset       = (static_cast<size_t>(y) * tile.pixels.widthPx + static_cast<size_t>(x)) * 4u;
                    const uint8_t* const bgra = tile.pixels.bgraPixels.data() + offset;
                    return (static_cast<uint32_t>(bgra[2]) << 16u) | (static_cast<uint32_t>(bgra[1]) << 8u) | bgra[0];
                };
                // The picture's edge on the side of the gap, and the way from it into the gap.
                const long out          = rightToLeft ? 1 : -1;
                const long edge         = rightToLeft ? device(tile.pictureDip.right) - 1 : device(tile.pictureDip.left);
                const long top          = device(tile.pictureDip.top);
                const long middle       = device((tile.pictureDip.top + tile.pictureDip.bottom) * 0.5f);
                const auto strip        = pixel(device(rightToLeft ? 2.0f : kGalleryDraggedTabsWidthDip - 2.0f), middle);
                const auto gap          = pixel(device(rightToLeft ? tile.slotDip.right - 4.0f : tile.slotDip.left + 4.0f), middle);
                const auto beside       = pixel(edge + (out * 3), middle);
                const auto side         = pixel(edge, middle);
                const auto corner       = pixel(edge - out, top);
                const bool highContrast = theme->palette.highContrast;
                std::cout << std::format("  gallery dragged tab ({}, {}, {}%): {} pixels differ between two captures; "
                                         "strip {:06x}, gap {:06x}, beside {:06x}, edge {:06x}, corner {:06x}\n",
                                         highContrast ? "high contrast" : "light",
                                         rightToLeft ? "right to left" : "left to right",
                                         percent,
                                         repeated.differingPixels,
                                         strip,
                                         gap,
                                         beside,
                                         side,
                                         corner);
                Require(repeated.totalPixels > 0u && repeated.differingPixels == 0u, "the dragged tab tile is the same at every capture");
                Require(gap == strip, "the dragged tab tile shows the strip in the dragged tab's slot");
                Require((beside == strip) == highContrast, "the dragged tab tile shows a shadow beside its picture, and none in High Contrast");
                if (highContrast)
                {
                    const uint32_t border = PackArgbForGallery(theme->palette.border) & 0xFFFFFFu;
                    Require(border != strip && side == border && corner == border,
                            "the dragged tab tile shows a square picture with its border in High Contrast");
                }
            }
}

// The tiles of motions held half way, or those of the edge fades, in Light and in High Contrast, at 100% and 150%: captured
// twice a tile is the same pixels, and each of its named places has a colour strictly between its two ends, or in High
// Contrast the colour of the second one. Returns the failures.
[[nodiscard]] size_t CountGalleryHeldTileFailures(bool edgeFades)
{
    const std::vector<GalleryTheme> themes = BuildGalleryThemes();
    // Between the two colours in every channel, and strictly in each one that has a level between them.
    const auto between = [](const GalleryMotionPoint& point) noexcept
    {
        bool strictly = false;
        for (const uint32_t shift : {0u, 8u, 16u})
        {
            const uint32_t from = (point.from >> shift) & 0xFFu, held = (point.held >> shift) & 0xFFu, to = (point.to >> shift) & 0xFFu;
            const uint32_t low = (std::min)(from, to), high = (std::max)(from, to);
            if (high - low < 2u ? (held < low || held > high) : (held <= low || held >= high))
                return false;
            strictly = strictly || high - low >= 2u;
        }
        return strictly;
    };
    size_t failures = 0u;
    for (const GalleryHeldMotionTile& held : kGalleryHeldMotionTiles)
        for (const wchar_t* const slug : {L"light", L"high-contrast"})
            for (const UINT percent : {100u, 150u})
            {
                if (held.edgeFade != edgeFades)
                    continue;
                const auto theme = std::ranges::find(themes, std::wstring_view(slug), &GalleryTheme::slug);
                Require(theme != themes.end(), "the theme of a motion held half way is one of the gallery's");
                const UINT dpi                       = GalleryDpiForScalePercent(percent);
                const bool highContrast              = theme->palette.highContrast;
                const GalleryHeldMotionCapture tile  = held.capture(theme->palette, dpi, true);
                const GalleryHeldMotionCapture again = held.capture(theme->palette, dpi, false);
                const BitmapComparisonStats repeated = CompareWindowHostBitmapCapturesForTest(tile.pixels, again.pixels, 0u);
                const bool same                      = repeated.totalPixels > 0u && repeated.differingPixels == 0u;
                // A place may keep its colour in High Contrast (a field's fill, whose border alone tells the hover); not every one.
                bool placed = std::ranges::any_of(tile.points, [](const GalleryMotionPoint& point) noexcept { return point.from != point.to; });
                std::cout << std::format("  gallery {} ({}, {}%): {} pixels differ between two captures; {}",
                                         GalleryJsonString(held.label),
                                         highContrast ? "high contrast" : "light",
                                         percent,
                                         repeated.differingPixels,
                                         edgeFades ? (tile.started ? "fades" : "no fade") : (tile.started ? "moves" : "landed"));
                for (const GalleryMotionPoint& point : tile.points)
                {
                    placed = placed && (highContrast ? point.held == point.to : between(point));
                    std::cout << std::format("; {} {:06x} -> {:06x} -> {:06x}", point.name, point.from, point.held, point.to);
                }
                std::cout << '\n';
                if (! same || ! placed || tile.started == highContrast)
                    ++failures;
            }
    return failures;
}

// Each named place of a moving part is between the colours the same control shows before the change and once it has settled;
// in High Contrast, where a colour lands at once, it has the settled one (W5.4).
void TestGalleryFrozenMotionTiles()
{
    Require(CountGalleryHeldTileFailures(false) == 0u,
            "a tile of a motion held half way is the same at every capture and shows its moving part half way, or landed in High Contrast");
}

// At each edge of a scrolled Tree and Grid the selected row's fill is between the surface and the same fill past the fade; in
// High Contrast, where there is no fade, it is that fill (W5.3).
void TestGalleryEdgeFadeTiles()
{
    Require(CountGalleryHeldTileFailures(true) == 0u,
            "a tile of the edge fades is the same at every capture and shows a fade at both edges, or none in High Contrast");
}
} // namespace

void RunGalleryScaleTests()
{
    DXUI_RUN_TEST(TestGalleryDraggedTabTiles);
    DXUI_RUN_TEST(TestGalleryEdgeFadeTiles);
    DXUI_RUN_TEST(TestGalleryFrozenMotionTiles);
    DXUI_RUN_TEST(TestGalleryTileCaptureAtOneHundredPercentMatchesTheSheet);
    DXUI_RUN_TEST(TestGalleryTileCapturesAtScaleHaveScaledPixelSizes);
}

void RunButtonContrastAuditGenerator(const std::filesystem::path& outputPath)
{
    std::vector<GalleryTheme> themes = BuildGalleryThemes();
    Require(! themes.empty(), "button contrast audit theme list is non-empty");

    std::vector<ButtonAuditThemeSummary> summaries;
    summaries.reserve(themes.size());
    for (const GalleryTheme& theme : themes)
    {
        summaries.push_back(SummarizeButtonAuditTheme(theme));
    }

    std::vector<WindowHostBitmapCapture> captures;
    captures.reserve(themes.size() + 1u);
    captures.push_back(CaptureButtonContrastAuditSlice({}, true, kButtonAuditHeaderHeightDip + kButtonAuditMarginDip));
    for (const GalleryTheme& theme : themes)
    {
        captures.push_back(CaptureButtonContrastAuditSlice({theme}, false, ButtonAuditSectionHeightDip() + kButtonAuditThemeGapDip));
    }

    WindowHostBitmapCapture capture = StitchSections(captures);

    std::error_code ec;
    const std::filesystem::path absoluteOutput = std::filesystem::absolute(outputPath, ec);
    Require(! ec, "button contrast audit output path resolves to an absolute path");
    ec.clear();
    std::filesystem::remove(absoluteOutput, ec);
    Require(SaveWindowHostBitmapCaptureAsPngForTest(absoluteOutput, capture), "button contrast audit PNG is written");
    ec.clear();
    Require(std::filesystem::exists(absoluteOutput, ec) && ! ec, "button contrast audit PNG exists after writing");

    std::wcout << L"Button contrast audit image written: " << absoluteOutput.wstring() << L'\n';
    for (const ButtonAuditThemeSummary& summary : summaries)
    {
        const bool allAa = summary.enabledCount > 0u && summary.aaPassCount == summary.enabledCount;
        std::wcout << L"  " << summary.name << L": " << (allAa ? L"GOOD" : L"REVIEW") << L" " << summary.aaPassCount << L"/" << summary.enabledCount
                   << L" enabled AA, min " << FormatContrastRatioForAudit(summary.minimumEnabledRatio) << L'\n';
    }
}
