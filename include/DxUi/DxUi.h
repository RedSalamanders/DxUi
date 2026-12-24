#pragma once
#include "Configuration.h"
#include "FrameRuntime.h"
#include "MarkdownSyntax.h"
#include "NativeDiagramExport.h"
#include "PreparedTreeAccessibility.h"
#include "RichCodeTokenizer.h"
#include "RichImage.h"
#include "RichMarkdown.h"
#include "RichSemantic.h"
#include "RichSemanticDocument.h"
#include "RichTextCommands.h"
#include "RichTextExport.h"
#include "RichTextPresentation.h"

// Header capability: opt-in intrinsic measurement, flow layout and form presentation APIs are available.
#define DXUI_HAS_INTRINSIC_LAYOUT 1
#define DXUI_HAS_CHECKED_CONTROL_ALLOCATION 1
#define DXUI_HAS_FAILURE_POLICY 1
#define DXUI_HAS_RICH_PAPER_LAYOUT 1
#define DXUI_HAS_MANUSCRIPT_TYPESETTING 1
// ThemePalette::reducedMotionForm, MotionMode and MotionClass are available.
#define DXUI_HAS_MOTION_MODES 1

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027 4820 28182)
#include <wil/com.h>
#include <wil/resource.h>
#pragma warning(pop)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d2d1_1.h>
#include <d3d11.h>
#include <dcomp.h>
#include <dwrite.h>
#include <dxgi1_2.h>
#include <windows.h>

#include "ThemeColors.h"
#include <unordered_map>

struct IRawElementProviderFragmentRoot;
struct ITextStoreACP;
struct ITfThreadMgrEventSink;
struct ITfDocumentMgr;
struct IDataObject;

namespace DxUi
{
struct TextClipboardContent;
// Applications choose a policy; ordinary paste prefers Unicode over a bitmap.
enum class TextClipboardPreference : uint8_t
{
    TextFirst,
    ImageFirst
};
namespace RichText::Detail
{
struct AccessibilityEpoch;
}
inline constexpr UINT kModifierAlt = 0x0100u;

[[nodiscard]] inline bool ModifiersContainCtrl(UINT modifiers) noexcept
{
    return (modifiers & MK_CONTROL) != 0u;
}

[[nodiscard]] inline bool ModifiersContainShift(UINT modifiers) noexcept
{
    return (modifiers & MK_SHIFT) != 0u;
}

[[nodiscard]] inline bool ModifiersContainAlt(UINT modifiers) noexcept
{
    return (modifiers & kModifierAlt) != 0u;
}

[[nodiscard]] inline UINT ComposeModifierMask(bool shift,
                                              bool control,
                                              bool alt,
                                              bool leftButton   = false,
                                              bool rightButton  = false,
                                              bool middleButton = false,
                                              bool xButton1     = false,
                                              bool xButton2     = false) noexcept
{
    UINT modifiers = 0u;
    modifiers |= shift ? MK_SHIFT : 0u;
    modifiers |= control ? MK_CONTROL : 0u;
    modifiers |= alt ? kModifierAlt : 0u;
    modifiers |= leftButton ? MK_LBUTTON : 0u;
    modifiers |= rightButton ? MK_RBUTTON : 0u;
    modifiers |= middleButton ? MK_MBUTTON : 0u;
    modifiers |= xButton1 ? MK_XBUTTON1 : 0u;
    modifiers |= xButton2 ? MK_XBUTTON2 : 0u;
    return modifiers;
}

[[nodiscard]] bool IsDeviceLossHResult(HRESULT hr) noexcept;
[[nodiscard]] D2D1::ColorF ColorFromArgb(uint32_t argb) noexcept;
[[nodiscard]] D2D1_COLOR_F BlendColor(const D2D1_COLOR_F& from, const D2D1_COLOR_F& to, float amount) noexcept;
[[nodiscard]] HRESULT CreateD3D11DeviceWithWarpFallback(UINT creationFlags,
                                                        std::span<const D3D_FEATURE_LEVEL> featureLevels,
                                                        bool forceWarp,
                                                        ID3D11Device** device,
                                                        D3D_FEATURE_LEVEL* featureLevel,
                                                        ID3D11DeviceContext** context,
                                                        D3D_DRIVER_TYPE* driverType = nullptr) noexcept;

enum class ModalLoopResult : uint8_t
{
    Completed,
    Quit,
    GetMessageFailed,
};

using ModalLoopContinueCallback = bool (*)(void* context) noexcept;
using ModalLoopQuitCallback     = void (*)(WPARAM quitCode, void* context) noexcept;

struct ModalLoopOptions final
{
    std::wstring_view diagnosticName;
    ModalLoopContinueCallback shouldContinue = nullptr;
    void* context                            = nullptr;
    ModalLoopQuitCallback onQuit             = nullptr;
};

[[nodiscard]] ModalLoopResult RunModalLoop(HWND hwnd, const ModalLoopOptions& options) noexcept;

enum class SortDirection : uint8_t
{
    None,
    Ascending,
    Descending,
};

enum class GridSelectionMode : uint8_t
{
    Single,
    Extended,
};

enum class GridVisualMode : uint8_t
{
    Standard,
    FolderView,
};

enum class ComboBoxVariant : uint8_t
{
    Window,
    Modern,
    Edit,
};

enum class GridRowTone : uint8_t
{
    None,
    Info,
    Warning,
    Error,
};

enum class GridCellKind : uint8_t
{
    Text,
    Checkbox,
    IconText,
    ColorSwatch,
    Spinner,
    Marquee,
};

enum class GridColumnKind : uint8_t
{
    Text,
    Checkbox,
    StateImage,
};

enum class AdornmentTone : uint8_t
{
    Accent,
    Info,
    Warning,
    Error,
};

enum class OverlayMaterial : uint8_t
{
    Solid,
    Mica,
    MicaAlt,
    Acrylic,
};

enum class FontRole : uint8_t
{
    Body,
    BodyStrong, // 14/20 Semibold
    BodyLarge,  // 18/24 Regular
    ListItem,   // 12 Regular, dense file/list rows
    Title,
    Subtitle,   // 20/28 Semibold
    TitleLarge, // 40/52 Semibold
    Display,    // 68/92 Semibold
    Header,     // DEPRECATED — use Subtitle for new code; kept for backward compat
    Small,      // maps to Caption in WinUI
    Icon,       // 12 DIP Fluent/MDL2
    HeroIcon,   // 64 DIP Fluent/MDL2
    Monospace,
    IconLarge, // 32 DIP Fluent/MDL2; between Icon and HeroIcon
};

// ---------------------------------------------------------------------------
// Button variant types
// ---------------------------------------------------------------------------

enum class ButtonVariant : uint8_t
{
    Standard,   // Default button
    DropDown,   // Button with chevron, opens flyout
    Selector,   // Current-value selector; whole surface opens flyout, no split action
    Split,      // Left action + right dropdown divider
    Hyperlink,  // Text-only, accent color, underline on hover
    IconOnly,   // Square aspect, icon-only (no text label)
    Disclosure, // Card/group-integrated expand/collapse chevron without button chrome
    Repeat,     // Fires continuously while held
};

// Presentation is independent of invocation, drop-down and accessibility semantics.
enum class ButtonAppearance : uint8_t
{
    Filled,
    Subtle,
    Outline,
    Tab,
    Caption,
    CaptionClose,
};

enum class EasingCurve : uint8_t
{
    Linear,
    FastDecelerate,
    PointToPoint,
};

// ---------------------------------------------------------------------------
// Menu system types
// ---------------------------------------------------------------------------

enum class MenuItemKind : uint8_t
{
    Standard,  // Normal action item
    Toggle,    // Checkable on/off item
    Radio,     // Radio-exclusive item (within a group)
    Separator, // Visual divider
    Header,    // Non-interactive group label
    Info,      // Non-interactive body row with optional right-aligned detail text
    Slider,    // Discrete slider row with command-backed stops
};

struct MenuFlyoutItem
{
    MenuItemKind kind            = MenuItemKind::Standard;
    std::wstring text            = std::wstring(0u, L' ');
    std::wstring acceleratorText = std::wstring(0u, L' ');
    std::wstring iconGlyph       = std::wstring(0u, L' ');
    struct BitmapIcon final
    {
        BitmapIcon() = default;
        BitmapIcon(wil::unique_hbitmap sourceBitmapValue, UINT widthPxValue, UINT heightPxValue) noexcept
            : sourceBitmap(std::move(sourceBitmapValue)),
              widthPx(widthPxValue),
              heightPx(heightPxValue)
        {
        }

        BitmapIcon(const BitmapIcon&)            = delete;
        BitmapIcon& operator=(const BitmapIcon&) = delete;
        BitmapIcon(BitmapIcon&&)                 = default;
        BitmapIcon& operator=(BitmapIcon&&)      = default;

        wil::unique_hbitmap sourceBitmap;
        UINT widthPx  = 0u;
        UINT heightPx = 0u;
        mutable wil::com_ptr<ID2D1Bitmap1> cachedBitmap;
        mutable wil::com_ptr<ID2D1Device> cachedDevice;
    };
    std::shared_ptr<BitmapIcon> iconBitmap;
    struct SliderStop final
    {
        std::wstring text = std::wstring(0u, L' ');
        int commandId     = 0;
    };
    std::vector<SliderStop> sliderStops = std::vector<SliderStop>(0u);
    uint32_t sliderValue                = 0u;
    bool enabled                        = true;
    bool checked                        = false;
    int commandId                       = 0;
    std::vector<MenuFlyoutItem> children{}; // Non-empty → has submenu
    // Optional literal description below the primary label. Standard/Toggle/Radio/Info
    // rows wrap both fields at the available menu width and grow to fit their text.
    std::wstring secondaryText = std::wstring(0u, L' ');
    // Concise spoken identity of the entry's UIA element; empty uses the decoded label.
    // Include a path here when it distinguishes commands. The secondary text is exposed through HelpText.
    std::wstring accessibleName = std::wstring(0u, L' ');
};

struct MenuBarItem
{
    std::wstring text;
    wchar_t mnemonic    = L'\0';
    bool enabled        = true;
    bool rightJustified = false;
    size_t sourceIndex  = static_cast<size_t>(-1);
};

struct PointDip final
{
    float x = 0.0f;
    float y = 0.0f;

    [[nodiscard]] D2D1_POINT_2F AsD2D() const noexcept
    {
        return D2D1_POINT_2F{x, y};
    }
};

[[nodiscard]] inline PointDip MakePointDip(float x, float y) noexcept
{
    return PointDip{.x = x, .y = y};
}

[[nodiscard]] inline PointDip MakePointDip(D2D1_POINT_2F point) noexcept
{
    return MakePointDip(point.x, point.y);
}

struct SingleLineSelectionClickSequence final
{
    D2D1_POINT_2F pointDip           = D2D1::Point2F();
    uint64_t tickMs                  = 0u;
    bool promoteNextClickToSelectAll = false;
};

struct ContextMenuRootSwitchRequest
{
    POINT screenPoint{};
    std::vector<MenuFlyoutItem> items;
};

enum class ContextMenuRootHorizontalAlignment
{
    Start,
    End,
};

enum class ContextMenuRootVerticalPlacement
{
    Below,
    Above,
};

enum class FlowDirection : uint8_t
{
    LeftToRight,
    RightToLeft,
};

struct ContextMenuSessionCallbacks
{
    std::function<std::optional<ContextMenuRootSwitchRequest>(POINT screenPoint)> switchRootFromPointer;
    std::function<std::optional<ContextMenuRootSwitchRequest>(bool forward)> switchRootFromDirection;
    // Called by a running Show for each ContextMenu::PostMenuBarHover, with the values it posted.
    std::function<std::optional<ContextMenuRootSwitchRequest>(size_t hoverIndex, std::uintptr_t sequence)> switchRootFromMenuBarHover;
    ContextMenuRootHorizontalAlignment rootHorizontalAlignment = ContextMenuRootHorizontalAlignment::Start;
    ContextMenuRootVerticalPlacement rootVerticalPlacement     = ContextMenuRootVerticalPlacement::Below;
    FlowDirection flowDirection                                = FlowDirection::LeftToRight;
    float minRootWidthDip                                      = 0.0f;
    float maxRootHeightDip                                     = 0.0f;
    bool focusFirstNavigableItem                               = false;
    bool ignoreInitialLeftButtonUp                             = false;
    bool ignoreInitialRightButtonUp                            = false;
};

// Shows a context menu at the given screen coordinates.
// Blocking: runs a nested message loop (like TrackPopupMenu).
// Returns the commandId of the invoked item, or nullopt if dismissed.
// (ThemePalette is defined later in this header; forward declaration suffices for reference parameter.)
struct ThemePalette;

using ContextMenuClosedCallback = std::function<void(std::optional<int> commandId)>;

class ContextMenu final
{
public:
    [[nodiscard]] static std::optional<int> Show(HWND ownerHwnd,
                                                 POINT screenPoint,
                                                 std::span<const MenuFlyoutItem> items,
                                                 const ThemePalette& theme,
                                                 const ContextMenuSessionCallbacks& sessionCallbacks = {});
    // Shows a context menu without a nested message loop. The callback runs on
    // the owning UI thread when an item is invoked or the menu is dismissed.
    [[nodiscard]] static bool ShowAsync(HWND ownerHwnd,
                                        POINT screenPoint,
                                        std::span<const MenuFlyoutItem> items,
                                        const ThemePalette& theme,
                                        ContextMenuClosedCallback onClosed,
                                        const ContextMenuSessionCallbacks& sessionCallbacks = {});
    // Tells a running Show (not ShowAsync) that the pointer now hovers item `hoverIndex` of the application's menu bar.
    // Post it to a window of the menu's thread, such as the popup holding capture or the owner: Show calls the session's
    // switchRootFromMenuBarHover(hoverIndex, sequence) and opens the root it returns. Outside a Show the window's procedure
    // receives it like any other message, and HandleMessage ignores it. The message is registered by name, so no
    // application message shares its value. Returns false when it could not be posted.
    [[nodiscard]] static bool PostMenuBarHover(HWND target, size_t hoverIndex, std::uintptr_t sequence) noexcept;
};

// Native menu diagnostics share the optional borrowed Diagnostics::sink. No trace file is opened by DxUi.
[[nodiscard]] bool IsContextMenuDiagnosticsEnabled() noexcept;
void TraceContextMenuDiagnostics(std::wstring_view eventName, std::wstring_view details = {}) noexcept;

#if DXUI_ENABLE_DIAGNOSTICS
struct ContextMenuPopupDebugState
{
    bool hasScrollbar       = false;
    bool usesSystemBackdrop = false;
    // The library captures nothing behind a menu (W5.12): this is true only after a test installed a picture with
    // DebugSetContextMenuPopupBackdropCapture, which the popup then blurs under its surface. Kept for source compatibility.
    bool usesAppBackdropBlur          = false;
    UINT dpi                          = USER_DEFAULT_SCREEN_DPI;
    float visibleWidthDip             = 0.0f;
    float visibleHeightDip            = 0.0f;
    float contentHeightDip            = 0.0f;
    float scrollOffsetDip             = 0.0f;
    D2D1_RECT_F viewportRectDip       = D2D1::RectF();
    D2D1_RECT_F scrollbarTrackRectDip = D2D1::RectF();
    D2D1_RECT_F scrollbarThumbRectDip = D2D1::RectF();
    RECT surfaceRectPx{};
    RECT windowRectPx{};
    std::optional<size_t> hoveredIndex;
    std::optional<size_t> keyboardIndex;
    bool hoverTimerActive       = false;
    bool hoverTimerPendingOpen  = false;
    bool hoverTimerPendingClose = false;
    std::optional<size_t> hoverTimerItemIndex;
    std::vector<std::wstring> itemTexts;
    std::vector<std::wstring> itemAcceleratorTexts;
    std::vector<std::wstring> itemSecondaryTexts;
    std::vector<MenuItemKind> itemKinds;
    std::vector<bool> itemEnabled;
    std::vector<uint32_t> sliderValues;
    std::vector<uint32_t> sliderStopCounts;
    std::vector<float> sliderAnimatedPositions;
    std::vector<float> sliderTargetPositions;
    std::vector<bool> sliderDragging;
    std::vector<std::vector<float>> sliderStopVisualExtentsDip;
    uint64_t rootPointerSwitchCount         = 0;
    uint64_t rootSwitchImmediateRenderCount = 0;
    uint64_t renderCount                    = 0;
    size_t lastPaintedItemCount             = 0;
    uint64_t descriptionPreparationCount    = 0;
};

struct ContextMenuPopupItemLayoutDebugState
{
    D2D1_RECT_F itemRectDip          = D2D1::RectF();
    D2D1_RECT_F iconRectDip          = D2D1::RectF();
    D2D1_RECT_F textRectDip          = D2D1::RectF();
    D2D1_RECT_F acceleratorRectDip   = D2D1::RectF();
    D2D1_RECT_F chevronRectDip       = D2D1::RectF();
    D2D1_RECT_F secondaryTextRectDip = D2D1::RectF();
    UINT32 primaryLineCount          = 0;
    UINT32 secondaryLineCount        = 0;
    float primaryLayoutWidthDip      = 0.0f;
    float secondaryLayoutWidthDip    = 0.0f;
    // A described row's two fields are one layout: where its description starts below the top of that layout, which is the
    // row's text origin. The description is laid out a fixed gap below the label's height rounded up to whole DIPs.
    float descriptionOffsetDip = 0.0f;
    bool hasBitmapIcon         = false;
};

struct ContextMenuPopupItemPaintDebugState
{
    bool hovered                    = false;
    bool disabled                   = false;
    bool usesHighlightFill          = false;
    bool usesRainbowHighlight       = false;
    D2D1_COLOR_F fillColor          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F compositeFillColor = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F textColor          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F acceleratorColor   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F iconColor          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F checkColor         = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F chevronColor       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

// What the process's context menus hold alive, counted exactly whatever the renderer and the allocator keep, so a test can
// assert that a closed menu returned everything it held, even while a UI Automation client still holds one of its rows.
struct ContextMenuResourceDebugState
{
    size_t popups               = 0; // Menu popups alive: the root of each open menu and every open submenu.
    size_t rowLayouts           = 0; // Text layouts the rows of those popups hold (a described row holds one, for its label and its description).
    size_t accessibilityRecords = 0; // Control records of the UI Automation snapshots published for menu popups that are still alive, wherever held.

    [[nodiscard]] bool operator==(const ContextMenuResourceDebugState&) const noexcept = default;
};

struct WindowHostBitmapCapture;

[[nodiscard]] bool DebugGetContextMenuPopupState(HWND hwnd, ContextMenuPopupDebugState& outState) noexcept;
[[nodiscard]] ContextMenuResourceDebugState DebugGetContextMenuResources() noexcept;
void DebugSetContextMenuStateProbeStallForTest(HANDLE enteredEvent, HANDLE releaseEvent) noexcept;
// Fail one optional description preparation after primary text/resources remain available; zero disables the hook.
void DebugFailContextMenuDescriptionPreparationForTest(size_t rowIndexPlusOne) noexcept;
// Called on the menu's thread just before its modal loop peeks a popup's own messages (`message`: WM_PAINT, or the state
// probes' message), with that popup's window. PeekMessageW runs the handlers of messages other threads sent, which can open
// or close a submenu while the loop walks the popup chain; a test does the same from the hook. Null clears it.
using ContextMenuModalLoopPeekHook = void (*)(void* context, HWND popupHwnd, UINT message) noexcept;
void DebugSetContextMenuModalLoopPeekHookForTest(ContextMenuModalLoopPeekHook hook, void* context) noexcept;
[[nodiscard]] bool DebugGetContextMenuPopupItemRect(HWND hwnd, size_t itemIndex, D2D1_RECT_F& outRectDip) noexcept;
[[nodiscard]] bool DebugGetContextMenuItemDisplayText(const MenuFlyoutItem& item, std::wstring& outText);
[[nodiscard]] bool DebugGetContextMenuPopupItemText(HWND hwnd, size_t itemIndex, std::wstring& outText) noexcept;
[[nodiscard]] bool DebugGetContextMenuPopupItemLayout(HWND hwnd, size_t itemIndex, ContextMenuPopupItemLayoutDebugState& outState) noexcept;
[[nodiscard]] bool DebugGetContextMenuPopupItemPaint(HWND hwnd, size_t itemIndex, ContextMenuPopupItemPaintDebugState& outState) noexcept;
// Tests only. Installs `capture` as the popup's backdrop picture: the popup blurs it under its surface and reports
// usesAppBackdropBlur. The library itself captures nothing behind a menu (W5.12); kept for source compatibility and for the
// tests that give a popup a known picture.
[[nodiscard]] bool DebugSetContextMenuPopupBackdropCapture(HWND hwnd, const WindowHostBitmapCapture& capture) noexcept;
[[nodiscard]] bool DebugCaptureContextMenuPopupBitmap(HWND hwnd, WindowHostBitmapCapture& outCapture) noexcept;
// Discards the popup host's graphics device as a lost device would, so its next paint recreates the device resources. The
// popup must belong to the calling thread.
[[nodiscard]] bool DebugSimulateContextMenuPopupDeviceLoss(HWND hwnd) noexcept;
// Tests only (W3.6). The popup host's ControlHost::DebugWaitForFrameCreditForTest: takes a frame-latency credit, waiting at
// most timeoutMs, so the popup's next WM_PAINT renders at once instead of deferring to its paced frame. The popup must belong
// to the calling thread. True when the popup's host holds a credit or is unpaced; false when the window is not a menu popup
// of this thread or no credit came within timeoutMs.
[[nodiscard]] bool DebugWaitForContextMenuPopupFrameCreditForTest(HWND hwnd, DWORD timeoutMs) noexcept;
[[nodiscard]] bool DebugFireContextMenuPopupHoverTimer(HWND hwnd) noexcept;
[[nodiscard]] bool DebugComputeContextMenuPopupPosition(POINT screenPoint,
                                                        float widthDip,
                                                        float heightDip,
                                                        UINT dpi,
                                                        bool isSubmenu,
                                                        const RECT* parentRect,
                                                        const RECT* parentItemRect,
                                                        ContextMenuRootHorizontalAlignment rootHorizontalAlignment,
                                                        RECT& outRect) noexcept;
[[nodiscard]] bool DebugComputeContextMenuPopupPosition(POINT screenPoint,
                                                        float widthDip,
                                                        float heightDip,
                                                        UINT dpi,
                                                        bool isSubmenu,
                                                        const RECT* parentRect,
                                                        const RECT* parentItemRect,
                                                        ContextMenuRootHorizontalAlignment rootHorizontalAlignment,
                                                        ContextMenuRootVerticalPlacement rootVerticalPlacement,
                                                        RECT& outRect) noexcept;
#endif

enum class InputModality : uint8_t
{
    Pointer,
    Keyboard,
};

// The device behind a pointer event: the mouse, or a touch or pen contact that Windows promotes to mouse messages. A
// control reads it from ControlHost::GetPointerDevice while it handles the event, to give a finger the feedback it needs.
enum class PointerDevice : uint8_t
{
    Mouse,
    Touch,
    Pen,
};

// The device of a mouse message, from GetMessageExtraInfo() read while that message is handled. Windows marks a message
// it generated for a touch or pen contact with 0xFF515700 in the upper 24 bits of the low 32, and sets 0x80 for touch;
// anything else is the mouse. An application that forwards its own window's mouse messages to an EmbeddedHost fills
// PointerEvent::device with it.
[[nodiscard]] PointerDevice PointerDeviceFromMessageExtraInfo(LPARAM extraInfo) noexcept;

// The pointer behind the event a control handles, the same in both hosts (API revision 6): ControlHost::GetPointerDetails
// while the event is handled, and EmbeddedHost::DispatchPointer's PointerEvent::pointer. A native host fills it from
// WM_POINTER for a touch or pen contact and reports the mouse as { Mouse, 0 }.
struct PointerDetails
{
    PointerDevice device = PointerDevice::Mouse;
    // The contact's identity while it lasts: Windows' pointer id of a touch or pen contact, 0 for the mouse. Two contacts
    // down at once have different ids, and each keeps its own captured control.
    uint32_t id = 0u;
    // Pen pressure from 0 to 1: Windows' 0..1024 divided by 1024, which is exact. 0 when the device reports none.
    float pressure = 0.0f;
    // Pen tilt from -90 to 90 degrees along x (positive to the right) and y (positive toward the user); 0 when not reported.
    float tiltXDegrees = 0.0f;
    float tiltYDegrees = 0.0f;
    // The digitizer's palm-rejection hint (POINTER_FLAG_CONFIDENCE): set when it reports the contact as intended. The mouse
    // and a contact whose device reports no such hint read true.
    bool confident = true;
    bool barrel    = false; // the pen's barrel button is pressed (at the press: the contact's secondary button, both hosts)
    bool inverted  = false; // the pen's eraser end
    // When the sample was taken, in microseconds on any steady clock of the application's choosing (only differences are
    // read: a fling's release velocity, plan W5.7); 0 when not given, and the host then stamps the event when it dispatches
    // it: a native host from its own counter (QueryPerformanceCounter), an embedded host from the application's clock (its
    // animation clock, the one AdvanceAnimation is given; it reads no clock of its own). A native host fills it from the
    // pointer sample (POINTER_INFO's performance count, else its dwTime). An embedded application fills it for every event of
    // a contact or for none.
    uint64_t timeUs = 0u;
};

enum class Density : uint8_t
{
    Standard,
    Compact,
};

enum class TextInputBackend : uint8_t
{
    Native,
};

enum class PasswordRevealMode : uint8_t
{
    Peek,
    Visible,
    Hidden,
};

// The kind of text a TextField expects, reported to text services (TSF input scope) so a touch keyboard or IME can
// choose a matching layout. A masked field always reports a password scope.
enum class TextInputScope : uint8_t
{
    Default,
    Number,
    Url,
};

enum class PasswordRevealState : uint8_t
{
    Hidden,
    Peek,
    Visible,
};

enum class PasswordMaskLengthPolicy : uint8_t
{
    Exact,
    Concealed,
};

struct TextInputState
{
    std::wstring text = std::wstring(0u, L' ');
    std::optional<size_t> selectionAnchorIndex;
    size_t caretIndex       = 0u;
    size_t firstVisibleLine = 0u;
    bool readOnly           = false;
    bool masked             = false;
    bool multiline          = false;
};

struct NativeTextInputState
{
    std::wstring text = std::wstring(0u, L' ');
    std::optional<size_t> selectionAnchorIndex;
    size_t caretIndex       = 0u;
    size_t firstVisibleLine = 0u;
    bool readOnly           = false;
    bool masked             = false;
    bool multiline          = false;
    std::optional<size_t> compositionStartIndex;
    std::optional<size_t> compositionEndIndex;
    std::optional<size_t> conversionTargetStartIndex;
    std::optional<size_t> conversionTargetEndIndex;
    std::optional<size_t> compositionCursorIndex;
    std::vector<size_t> compositionClauseBoundaries = std::vector<size_t>(0u);
    FlowDirection flowDirection                     = FlowDirection::LeftToRight;
    DWRITE_READING_DIRECTION readingDirection       = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    PasswordRevealMode passwordRevealMode           = PasswordRevealMode::Peek;
    PasswordRevealState passwordRevealState         = PasswordRevealState::Hidden;
    PasswordMaskLengthPolicy maskLengthPolicy       = PasswordMaskLengthPolicy::Exact;
    size_t secretVisibleDotCount                    = 0u;
};

enum class TextInputAutomationEventKind : uint8_t
{
    TextChanged,
    TextSelectionChanged,
    ActiveTextPositionChanged,
    TextEditCompositionChanged,
    TextEditConversionTargetChanged,
};

struct NativeTextInputEventCounters
{
    uint64_t activationCount                         = 0u;
    uint64_t synchronizationCount                    = 0u;
    uint64_t deactivationCount                       = 0u;
    uint64_t tsfActivationAttemptCount               = 0u;
    uint64_t tsfActivationSuccessCount               = 0u;
    uint64_t tsfActivationFailureCount               = 0u;
    uint64_t tsfDeactivationCount                    = 0u;
    uint64_t caretUpdateCount                        = 0u;
    uint64_t uiaTextChangedCount                     = 0u;
    uint64_t uiaTextSelectionChangedCount            = 0u;
    uint64_t uiaActiveTextPositionChangedCount       = 0u;
    uint64_t uiaTextEditTextChangedCount             = 0u;
    uint64_t uiaTextEditConversionTargetChangedCount = 0u;
};

struct NativeTextInputImePayload
{
    bool hasCompositionString = false;
    std::wstring compositionString;
    bool hasResultString = false;
    std::wstring resultString;
    bool hasCursorPosition = false;
    size_t cursorPosition  = 0u;
    std::vector<uint8_t> compositionAttributes;
    std::vector<uint32_t> compositionClauses;
};

struct TextFieldDebugMultilineState
{
    size_t firstVisibleLine     = 0u;
    size_t visibleLineCount     = 0u;
    size_t totalLineCount       = 0u;
    bool canScrollVertically    = false;
    bool cachedLayoutPresent    = false;
    bool layoutDirty            = true;
    float cachedLayoutWidthDip  = 0.0f;
    float cachedLayoutHeightDip = 0.0f;
    // Selection paint geometry: the width the painted text and selection wrap at,
    // and the selection's hit-test rectangles in that layout's own coordinates.
    float selectionLayoutWidthDip = 0.0f;
    std::vector<D2D1_RECT_F> selectionRects;
};

struct TextFieldDebugSingleLinePaintState
{
    D2D1_RECT_F textRect{};
    D2D1_RECT_F selectionPaintRect{};
    D2D1_RECT_F trailingButtonRect{};
    std::vector<D2D1_RECT_F> compositionUnderlineRects;
    std::vector<D2D1_RECT_F> conversionTargetUnderlineRects;
    float horizontalScrollDip  = 0.0f;
    bool hasSelectionPaintRect = false;
    bool hasTrailingButtonRect = false;
};

struct SingleLineTextLayoutCache
{
    wil::com_ptr<IDWriteTextLayout> layout;
    std::wstring text;
    // Held, not borrowed: an evicted host format stays alive for this key, so its address is never another format's (W2.8).
    wil::com_ptr<IDWriteTextFormat> textFormat;
    FontRole role                             = FontRole::Body;
    DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
    float measuredTextWidthDip                = 0.0f;
    float layoutWidthDip                      = 0.0f;
    float layoutHeightDip                     = 0.0f;
};

struct ComboBoxDebugEditablePaintState
{
    D2D1_RECT_F textRect{};
    std::vector<D2D1_RECT_F> compositionUnderlineRects;
    std::vector<D2D1_RECT_F> conversionTargetUnderlineRects;
    float horizontalScrollDip = 0.0f;
};

struct VisibleSpan
{
    uint64_t beginIndex = 0;
    uint64_t endIndex   = 0;
    float offsetDip     = 0.0f;
};

struct GridVisibleWorkMetrics
{
    uint64_t visibleRowCount            = 0;
    uint64_t visibleGroupHeaderCount    = 0;
    size_t visibleColumnCount           = 0;
    uint64_t visibleCellCount           = 0;
    uint64_t visibleCellDataReadCount   = 0;
    uint64_t visibleIconCellCount       = 0;
    uint64_t visibleBitmapIconCellCount = 0;
    uint64_t visibleBadgeCellCount      = 0;
    float verticalScrollDip             = 0.0f;
    float horizontalScrollDip           = 0.0f;
    bool hasVerticalScrollbar           = false;
    bool hasHorizontalScrollbar         = false;
    // The vertical offset in full precision (W5.7): verticalScrollDip rounds it to a float beyond 2^24 DIP. Last, so positional
    // initialisation of the fields before it keeps its meaning.
    double verticalScrollOffsetDip = 0.0;
    // W10.3: the visible cells of rows the model reports Pending or Failed. Their content is not read, so they are in
    // visibleCellCount and in no other count.
    uint64_t visiblePendingCellCount = 0;
};

struct GridDebugRowVisualState
{
    uint32_t fillArgb          = 0u;
    uint32_t textArgb          = 0u;
    uint32_t iconArgb          = 0u;
    uint32_t busyArgb          = 0u;
    uint32_t progressTrackArgb = 0u;
    uint32_t progressFillArgb  = 0u;
    uint32_t focusArgb         = 0u;
    bool usesRainbow           = false;
    bool selected              = false;
    // The focused (current) row, which owns the focus ring whether or not it is selected, and the outline of the current
    // column's cell inside it once the keyboard chose that column.
    bool current         = false;
    bool showFocus       = false;
    bool showCurrentCell = false;
    // W10.3: the model reports the row Pending or Failed (failed: the failed one of those); its style is not read, and the
    // placeholder's colours (ARGB, 0 where it draws none) stand in for the text colours.
    bool pending                    = false;
    bool failed                     = false;
    uint32_t placeholderFillArgb    = 0u;
    uint32_t placeholderOutlineArgb = 0u;
};

struct GridDebugCellVisualState
{
    uint32_t checkboxIndicatorFillArgb   = 0u;
    uint32_t checkboxIndicatorBorderArgb = 0u;
    uint32_t checkboxCheckArgb           = 0u;
    uint32_t swatchFillArgb              = 0u;
    uint32_t swatchBorderArgb            = 0u;
    uint32_t badgeFillArgb               = 0u;
    uint32_t badgeTextArgb               = 0u;
    bool hasCheckbox                     = false;
    bool hasIcon                         = false;
    bool iconUsesIconFont                = false;
    bool hasSwatch                       = false;
    bool hasBadge                        = false;
    bool selected                        = false;
    // W10.3: the cell's row is Pending or Failed: no cell was read, so no checkbox, icon, swatch or badge; the placeholder's
    // colours (ARGB, 0 where it draws none).
    bool pending                    = false;
    bool failed                     = false;
    uint32_t placeholderFillArgb    = 0u;
    uint32_t placeholderOutlineArgb = 0u;
};

struct TreeDebugRowVisualState
{
    uint32_t fillArgb      = 0u;
    uint32_t textArgb      = 0u;
    uint32_t iconArgb      = 0u;
    uint32_t expanderArgb  = 0u;
    uint32_t badgeFillArgb = 0u;
    uint32_t badgeTextArgb = 0u;
    uint32_t focusArgb     = 0u;
    bool showFocus         = false;
    bool usesRainbow       = false;
    bool selected          = false;
    bool iconUsesIconFont  = false;
    // The focused (current) item, which owns the focus ring. It is the selected item unless multi-select is on.
    bool current = false;
};

struct GridSortGlyphVisualState
{
    SortDirection currentDirection  = SortDirection::None;
    float currentAlpha              = 0.0f;
    SortDirection previousDirection = SortDirection::None;
    float previousAlpha             = 0.0f;
    bool animating                  = false;
    bool reservesSpace              = false;
};

struct ScrollbarAnimationState
{
    float trackProgress = 0.0f;
    float thumbProgress = 0.0f;
    float targetTrack   = 0.0f;
    float targetThumb   = 0.0f;
    uint64_t lastTickMs = 0u;
    bool anchored       = false;
    bool active         = false;
};

struct GridScrollbarVisualState
{
    D2D1_RECT_F verticalTrackRect    = D2D1::RectF();
    D2D1_RECT_F verticalThumbRect    = D2D1::RectF();
    D2D1_RECT_F horizontalTrackRect  = D2D1::RectF();
    D2D1_RECT_F horizontalThumbRect  = D2D1::RectF();
    uint32_t verticalTrackArgb       = 0u;
    uint32_t verticalThumbArgb       = 0u;
    uint32_t horizontalTrackArgb     = 0u;
    uint32_t horizontalThumbArgb     = 0u;
    float verticalTrackHotProgress   = 0.0f;
    float verticalThumbHotProgress   = 0.0f;
    float horizontalTrackHotProgress = 0.0f;
    float horizontalThumbHotProgress = 0.0f;
    bool hasVerticalScrollbar        = false;
    bool hasHorizontalScrollbar      = false;
    bool verticalTrackHovered        = false;
    bool verticalThumbHovered        = false;
    bool horizontalTrackHovered      = false;
    bool horizontalThumbHovered      = false;
    bool verticalThumbDragging       = false;
    bool horizontalThumbDragging     = false;
};

struct TreeScrollbarVisualState
{
    D2D1_RECT_F verticalTrackRect  = D2D1::RectF();
    D2D1_RECT_F verticalThumbRect  = D2D1::RectF();
    uint32_t verticalTrackArgb     = 0u;
    uint32_t verticalThumbArgb     = 0u;
    float verticalTrackHotProgress = 0.0f;
    float verticalThumbHotProgress = 0.0f;
    bool hasVerticalScrollbar      = false;
    bool verticalTrackHovered      = false;
    bool verticalThumbHovered      = false;
    bool verticalThumbDragging     = false;
};

struct TreeItemData
{
    uint64_t id = 0u;
    std::optional<uint64_t> parentId;
    std::wstring text;
    std::wstring iconText;
    std::wstring badgeText;
    std::wstring tooltipText;
    uint32_t depth          = 0u;
    bool hasChildren        = false;
    bool expanded           = false;
    AdornmentTone badgeTone = AdornmentTone::Accent;
    // A dot retains badgeText as its accessible state description.
    bool badgeIsDot = false;
};

struct TreeItemLayoutMetrics
{
    bool hasExpander         = false;
    bool hasIcon             = false;
    bool hasBadge            = false;
    D2D1_RECT_F rowRect      = D2D1::RectF();
    D2D1_RECT_F expanderRect = D2D1::RectF();
    D2D1_RECT_F iconRect     = D2D1::RectF();
    D2D1_RECT_F textRect     = D2D1::RectF();
    D2D1_RECT_F badgeRect    = D2D1::RectF();
};

struct ThemePalette
{
    // ── Environment ──────────────────────────────────────────────────
    bool dark           = false;
    bool highContrast   = false;
    bool reducedMotion  = false;
    bool rainbowMode    = false;
    Density density     = Density::Standard;
    D2D1_COLOR_F accent = D2D1::ColorF(0.0f, 0.47f, 0.84f, 1.0f);

    // ── Surfaces ─────────────────────────────────────────────────────
    D2D1_COLOR_F windowBackground   = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    D2D1_COLOR_F surfaceBackground  = D2D1::ColorF(0.98f, 0.98f, 0.98f, 1.0f);
    D2D1_COLOR_F cardBackground     = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    D2D1_COLOR_F overlayBackground  = D2D1::ColorF(0.98f, 0.98f, 0.98f, 1.0f);
    D2D1_COLOR_F overlayBorder      = D2D1::ColorF(0.804f, 0.804f, 0.804f, 1.0f);
    OverlayMaterial overlayMaterial = OverlayMaterial::Solid;
    D2D1_COLOR_F smokeOverlay       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.30f);

    // ── Header ───────────────────────────────────────────────────────
    D2D1_COLOR_F headerBackground = D2D1::ColorF(0.95f, 0.95f, 0.95f, 1.0f);
    D2D1_COLOR_F headerHovered    = D2D1::ColorF(0.92f, 0.95f, 1.0f, 1.0f);
    D2D1_COLOR_F headerPressed    = D2D1::ColorF(0.86f, 0.91f, 0.98f, 1.0f);

    // ── Chrome ───────────────────────────────────────────────────────
    D2D1_COLOR_F border        = D2D1::ColorF(0.74f, 0.74f, 0.74f, 1.0f);
    D2D1_COLOR_F gridLine      = D2D1::ColorF(0.88f, 0.88f, 0.88f, 1.0f);
    D2D1_COLOR_F borderDefault = D2D1::ColorF(0.804f, 0.804f, 0.804f, 1.0f);
    D2D1_COLOR_F borderStrong  = D2D1::ColorF(0.678f, 0.678f, 0.678f, 1.0f);

    // ── Typography ───────────────────────────────────────────────────
    D2D1_COLOR_F text         = D2D1::ColorF(0.08f, 0.08f, 0.08f, 1.0f);
    D2D1_COLOR_F subduedText  = D2D1::ColorF(0.40f, 0.40f, 0.40f, 1.0f);
    D2D1_COLOR_F disabledText = D2D1::ColorF(0.58f, 0.58f, 0.58f, 1.0f);

    // ── Selection ────────────────────────────────────────────────────
    D2D1_COLOR_F selectionFill         = D2D1::ColorF(0.0f, 0.47f, 0.84f, 1.0f);
    D2D1_COLOR_F selectionText         = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    D2D1_COLOR_F selectionInactiveFill = D2D1::ColorF(0.0f, 0.47f, 0.84f, 0.45f);
    D2D1_COLOR_F toggleKnobFill        = D2D1::ColorF(0.98f, 0.98f, 0.98f, 1.0f);
    D2D1_COLOR_F toggleKnobCheckedFill = D2D1::ColorF(0.06f, 0.06f, 0.06f, 1.0f);

    // ── Interaction states ───────────────────────────────────────────
    D2D1_COLOR_F focusStroke   = D2D1::ColorF(0.0f, 0.47f, 0.84f, 1.0f);
    D2D1_COLOR_F hoverFill     = D2D1::ColorF(0.0f, 0.47f, 0.84f, 0.10f);
    D2D1_COLOR_F pressedFill   = D2D1::ColorF(0.0f, 0.47f, 0.84f, 0.16f);
    D2D1_COLOR_F accentHover   = D2D1::ColorF(0.0f, 0.42f, 0.74f, 1.0f);
    D2D1_COLOR_F accentPressed = D2D1::ColorF(0.0f, 0.35f, 0.62f, 1.0f);

    // ── Focus ────────────────────────────────────────────────────────
    D2D1_COLOR_F focusStrokeOuter = D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f);
    D2D1_COLOR_F focusStrokeInner = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);

    // ── Button ───────────────────────────────────────────────────────
    D2D1_COLOR_F buttonFill        = D2D1::ColorF(0.98f, 0.98f, 0.98f, 1.0f);
    D2D1_COLOR_F buttonBorder      = D2D1::ColorF(0.74f, 0.74f, 0.74f, 1.0f);
    D2D1_COLOR_F buttonHotFill     = D2D1::ColorF(0.96f, 0.97f, 1.0f, 1.0f);
    D2D1_COLOR_F buttonPressedFill = D2D1::ColorF(0.92f, 0.95f, 1.0f, 1.0f);
    // Optional primary-button colors. Empty keeps the shared default derived from selection colors.
    std::optional<D2D1_COLOR_F> primaryButtonFill;
    std::optional<D2D1_COLOR_F> primaryButtonText;

    // ── Input ────────────────────────────────────────────────────────
    D2D1_COLOR_F inputFill   = D2D1::ColorF(1.0f, 1.0f, 1.0f, 1.0f);
    D2D1_COLOR_F inputBorder = D2D1::ColorF(0.72f, 0.72f, 0.72f, 1.0f);

    // ── Scrollbar ────────────────────────────────────────────────────
    D2D1_COLOR_F scrollbarTrack    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.06f);
    D2D1_COLOR_F scrollbarThumb    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.22f);
    D2D1_COLOR_F scrollbarThumbHot = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.32f);

    // ── Tooltip ──────────────────────────────────────────────────────
    D2D1_COLOR_F tooltipBackground = D2D1::ColorF(0.10f, 0.10f, 0.10f, 0.96f);
    D2D1_COLOR_F tooltipText       = D2D1::ColorF(0.98f, 0.98f, 0.98f, 1.0f);

    // ── Status indicators ────────────────────────────────────────────
    D2D1_COLOR_F infoFill                = D2D1::ColorF(0.90f, 0.95f, 1.0f, 1.0f);
    D2D1_COLOR_F infoText                = D2D1::ColorF(0.0f, 0.39f, 0.71f, 1.0f);
    D2D1_COLOR_F warningFill             = D2D1::ColorF(1.0f, 0.98f, 0.90f, 1.0f);
    D2D1_COLOR_F warningText             = D2D1::ColorF(0.65f, 0.38f, 0.0f, 1.0f);
    D2D1_COLOR_F errorFill               = D2D1::ColorF(1.0f, 0.95f, 0.95f, 1.0f);
    D2D1_COLOR_F errorText               = D2D1::ColorF(0.75f, 0.0f, 0.0f, 1.0f);
    D2D1_COLOR_F captionCloseFill        = D2D1::ColorF(0xC42B1C);
    D2D1_COLOR_F captionClosePressedFill = D2D1::ColorF(0xA32418);
    D2D1_COLOR_F captionCloseText        = D2D1::ColorF(D2D1::ColorF::White);

    // ── Scrolling ────────────────────────────────────────────────────
    // The depth of the fade a scrolling list (Grid, Tree) paints at its top and bottom edges over content scrolled past them,
    // in the list's background colour (W5.7). 0 paints none. None is painted in High Contrast (highContrast), whatever this
    // depth: the content's edge stays solid.
    float scrollEdgeFadeDip = 16.0f;

    // ── Reduced motion (last: a field added in the middle breaks positional initialisation) ─
    // What reducedMotion (above) selects when it is true (MakeDefaultThemePalette sets reducedMotion from the system's
    // "Show animations" setting). Remove, the default, lands every motion at once. Reduce keeps color and opacity
    // fades, turns a page change into a cross-fade, lands every movement and rests every loop. The checked colors of Toggle,
    // Checkbox and RadioButton fade while the knob, the dot and the marks land. A child added to a panel whose layout
    // transition is on fades in at its place, and a removed child is gone at once. Full is read as Remove. Set it each time
    // the palette is rebuilt, before ControlHost::SetTheme.
    MotionMode reducedMotionForm = MotionMode::Remove;
};

struct ButtonVisualStyle
{
    D2D1_COLOR_F fill           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border         = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showBorder             = false;
    bool showFocus              = false;
    bool showSelectionUnderline = false;
    float textOffsetXDip        = 0.0f;
    float textOffsetYDip        = 0.0f;
};

inline constexpr float kButtonCornerRadiusDip         = 4.0f;
inline constexpr float kButtonDropDownChevronWidthDip = 20.0f;
inline constexpr float kButtonSelectorChevronWidthDip = 24.0f;
inline constexpr float kButtonSplitDropDownSegmentDip = 32.0f;
inline constexpr wchar_t kButtonDropDownChevronGlyph  = L'\xE70D';
inline constexpr wchar_t kButtonFallbackChevronGlyph  = L'\x25BE';

enum class ButtonChromeFocusRing : uint8_t
{
    Standard,
    Single,
};

struct ButtonChromeLayout
{
    D2D1_RECT_F textRect{};
    D2D1_RECT_F chevronRect{};
    float dividerX  = 0.0f;
    bool hasChevron = false;
    bool hasDivider = false;
};

struct ButtonChromeCustomStyle
{
    D2D1_COLOR_F fill               = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border             = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus              = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text               = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFill                   = true;
    bool showBorder                 = false;
    bool showFocus                  = false;
    float cornerRadiusDip           = kButtonCornerRadiusDip;
    float borderStrokeDip           = 1.0f;
    float focusOutsetDip            = 2.0f;
    float focusStrokeDip            = 2.0f;
    float textOffsetXDip            = 0.0f;
    float textOffsetYDip            = 0.0f;
    ButtonChromeFocusRing focusRing = ButtonChromeFocusRing::Single;
};

struct ButtonChromeResolvedStyle
{
    D2D1_COLOR_F fill     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F chevron  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFill         = true;
    bool showBorder       = false;
    bool showFocus        = false;
    float cornerRadiusDip = kButtonCornerRadiusDip;
    float borderStrokeDip = 1.0f;
    float focusOutsetDip  = 2.0f;
    float focusStrokeDip  = 2.0f;
    float textOffsetXDip  = 0.0f;
    float textOffsetYDip  = 0.0f;
    // Default aligned with ButtonChromeCustomStyle; ResolveButtonChromeResolvedStyle
    // always assigns this explicitly (Standard for the theme-resolved path).
    ButtonChromeFocusRing focusRing = ButtonChromeFocusRing::Single;
};

struct ButtonChromeDrawSpec
{
    D2D1_RECT_F bounds{};
    std::wstring_view text;
    ButtonVariant variant = ButtonVariant::Standard;
    bool primary          = false;
    bool enabled          = true;
    bool hovered          = false;
    bool pressed          = false;
    bool focused          = false;
    bool keyboardFocused  = false;
    float hoverStrength   = -1.0f;
    float focusStrength   = -1.0f;
    float scale           = 1.0f;
    wchar_t chevronGlyph  = kButtonDropDownChevronGlyph;
    std::optional<ButtonChromeCustomStyle> customStyle;
};

class ControlHost;
using WindowHost = ControlHost;

enum class ChevronDirection : uint8_t
{
    Left,
    Up,
    Right,
    Down,
};

struct DisclosureChevronVisualState final
{
    ChevronDirection direction = ChevronDirection::Right;
    float rotationDegrees      = 0.0f;
};

[[nodiscard]] float GetButtonChromeDropDownSegmentWidthDip(ButtonVariant variant) noexcept;
[[nodiscard]] ButtonChromeLayout ComputeButtonChromeLayout(const D2D1_RECT_F& bounds, ButtonVariant variant, float scale = 1.0f) noexcept;
[[nodiscard]] ButtonChromeResolvedStyle ResolveButtonChromeResolvedStyle(const ThemePalette& theme, const ButtonChromeDrawSpec& spec) noexcept;
void DrawButtonChrome(ID2D1RenderTarget* target,
                      ID2D1SolidColorBrush* brush,
                      IDWriteTextFormat* textFormat,
                      IDWriteTextFormat* iconFormat,
                      const ThemePalette& theme,
                      const ButtonChromeDrawSpec& spec) noexcept;
void DrawChevronGlyph(ControlHost& host, const D2D1_RECT_F& rect, ChevronDirection direction, const D2D1_COLOR_F& color) noexcept;
[[nodiscard]] DisclosureChevronVisualState ResolveDisclosureChevronVisualState(float expandedProgress,
                                                                               ChevronDirection collapsedDirection = ChevronDirection::Right) noexcept;
void DrawDisclosureChevron(ControlHost& host,
                           const D2D1_RECT_F& rect,
                           float expandedProgress,
                           const D2D1_COLOR_F& color,
                           ChevronDirection collapsedDirection = ChevronDirection::Right) noexcept;

struct LabelVisualStyle
{
    D2D1_COLOR_F text = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct CheckboxVisualStyle
{
    D2D1_COLOR_F indicatorFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F indicatorBorder = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F check           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F hoverFill       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showHoverFill           = false;
    bool showFocus               = false;
};

struct RadioButtonVisualStyle
{
    D2D1_COLOR_F circleBorder = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F circleFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F dotFill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text         = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F hoverFill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    float dotDiameterDip      = 8.0f;
    bool showHoverFill        = false;
    bool showFocus            = false;
};

struct ProgressBarVisualStyle
{
    D2D1_COLOR_F trackFill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F progressFill = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct ToolbarVisualStyle
{
    D2D1_COLOR_F background    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F bottomBorder  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F separatorLine = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct ColorSwatchVisualStyle
{
    D2D1_COLOR_F fill         = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F swatchFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F swatchBorder = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus        = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFocus            = false;
};

struct CardPanelVisualStyle
{
    D2D1_COLOR_F fill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct TooltipVisualStyle
{
    D2D1_COLOR_F fill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct ToggleVisualStyle
{
    D2D1_COLOR_F rowFill     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text        = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F trackFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F trackBorder = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F knobFill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F knobBorder  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    float knobDiameter       = 12.0f;
    bool showRowFill         = false;
    bool showFocus           = false;
};

struct ToggleLayoutMetrics
{
    bool compactSwitchOnly     = false;
    D2D1_RECT_F backgroundRect = D2D1::RectF();
    D2D1_RECT_F focusRect      = D2D1::RectF();
    D2D1_RECT_F textRect       = D2D1::RectF();
    D2D1_RECT_F trackRect      = D2D1::RectF();
    D2D1_RECT_F knobRect       = D2D1::RectF();
};

struct ComboBoxVisualStyle
{
    D2D1_COLOR_F fieldFill              = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F fieldBorder            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F buttonFill             = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F buttonBorder           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F splitStroke            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focusAccent            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F caret                  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F glyph                  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text                   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F placeholderText        = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F selectionFill          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F selectionText          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupFill              = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupBorder            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupSelectedFill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupActiveFill        = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupText              = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupSelectedText      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupActiveText        = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupEmptyText         = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupScrollbarTrack    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupScrollbarThumb    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F popupScrollbarThumbHot = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showOuterBorder                = true;
    bool showButtonBackground           = true;
    bool showButtonSplit                = false;
    bool showLeftFocusAccent            = false;
    float cornerRadiusDip               = 5.0f;
};

struct TextFieldVisualStyle
{
    D2D1_COLOR_F fill            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F focus           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F placeholderText = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F selectionFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F selectionText   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F caret           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    bool showFocus               = false;
};

struct GridSurfaceVisualStyle
{
    D2D1_COLOR_F fill            = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border          = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F headerFill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F headerBorder    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F rowSeparator    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F columnSeparator = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F emptyText       = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct TreeSurfaceVisualStyle
{
    D2D1_COLOR_F fill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F emptyText = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct GridHeaderVisualStyle
{
    D2D1_COLOR_F fill           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F hoveredFill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F pressedFill    = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F separator      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F titleText      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F busyGlyph      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F sortGlyph      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F groupFill      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F groupSeparator = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F groupText      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F groupGlyph     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct GridSwatchVisualStyle
{
    D2D1_COLOR_F fill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F border = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct GridCheckboxVisualStyle
{
    D2D1_COLOR_F indicatorFill   = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F indicatorBorder = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F check           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct GridBadgeVisualStyle
{
    D2D1_COLOR_F fill = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct TreeBadgeVisualStyle
{
    D2D1_COLOR_F fill = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F text = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

struct GridProgressVisualStyle
{
    D2D1_COLOR_F track = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
    D2D1_COLOR_F fill  = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
};

[[nodiscard]] D2D1_COLOR_F ResolveListIconColor(const ThemePalette& theme, const D2D1_COLOR_F& textColor, bool selected) noexcept;
[[nodiscard]] D2D1_COLOR_F ResolveGridBusyColor(const ThemePalette& theme, const D2D1_COLOR_F& textColor, bool selected) noexcept;
[[nodiscard]] GridProgressVisualStyle ResolveGridProgressVisualStyle(const ThemePalette& theme,
                                                                     const D2D1_COLOR_F& rowFill,
                                                                     const D2D1_COLOR_F& rowText,
                                                                     bool selected) noexcept;

struct GridSortSpec
{
    size_t columnIndex      = 0;
    SortDirection direction = SortDirection::None;
};

struct GridColumnLayoutEntry
{
    std::wstring columnId;
    size_t displayIndex = 0u;
    float widthDip      = 0.0f;
};

struct GridGroupLayoutEntry
{
    uint64_t groupStableId = 0u;
    bool collapsed         = false;
};

struct GridColumnDesc
{
    std::wstring id;
    std::wstring title;
    float widthDip                      = 120.0f;
    float minWidthDip                   = 64.0f;
    GridColumnKind kind                 = GridColumnKind::Text;
    bool sortable                       = true;
    bool multiline                      = true;
    DWRITE_TEXT_ALIGNMENT textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
};

struct GridCellData
{
    std::wstring text;
    std::wstring iconText;
    wil::com_ptr<ID2D1Bitmap1> iconBitmap;
    std::wstring badgeText;
    std::wstring tooltipText;
    int iconIndex                       = -1;
    GridCellKind kind                   = GridCellKind::Text;
    FontRole iconFontRole               = FontRole::Small;
    DWRITE_TEXT_ALIGNMENT textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    bool multiline                      = false;
    bool checked                        = false;
    bool enabled                        = true;
    bool hasSwatchValue                 = false;
    uint32_t swatchArgb                 = 0u;
    float progress                      = 0.0f;
    AdornmentTone badgeTone             = AdornmentTone::Accent;
};

struct GridCellLayoutMetrics
{
    bool hasCheckbox         = false;
    bool hasIcon             = false;
    bool hasSwatch           = false;
    bool hasBadge            = false;
    D2D1_RECT_F cellRect     = D2D1::RectF();
    D2D1_RECT_F checkboxRect = D2D1::RectF();
    D2D1_RECT_F iconRect     = D2D1::RectF();
    D2D1_RECT_F swatchRect   = D2D1::RectF();
    D2D1_RECT_F textRect     = D2D1::RectF();
    D2D1_RECT_F badgeRect    = D2D1::RectF();
};

struct GridRowStyle
{
    GridRowTone tone = GridRowTone::None;
    std::wstring rainbowSeed;
    std::optional<uint32_t> folderViewRainbowHash32;
};

struct GridGroupDesc
{
    uint64_t stableId = 0u;
    std::wstring title;
    size_t startRowIndex = 0u;
    size_t rowCount      = 0u;
    bool collapsed       = false;
};

class IGridModel
{
public:
    IGridModel()                             = default;
    IGridModel(const IGridModel&)            = default;
    IGridModel& operator=(const IGridModel&) = default;
    virtual ~IGridModel()                    = default;

    [[nodiscard]] virtual size_t GetRowCount() const noexcept                                  = 0;
    [[nodiscard]] virtual size_t GetColumnCount() const noexcept                               = 0;
    [[nodiscard]] virtual GridColumnDesc GetColumn(size_t columnIndex) const                   = 0;
    virtual void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const = 0;

    [[nodiscard]] virtual GridRowStyle GetRowStyle(size_t rowIndex) const;
    [[nodiscard]] virtual size_t GetGroupCount() const noexcept;
    [[nodiscard]] virtual GridGroupDesc GetGroup(size_t groupIndex) const;
    [[nodiscard]] virtual uint64_t GetStableRowId(size_t rowIndex) const noexcept;
    [[nodiscard]] virtual std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept = 0;
};

// Header capability: ModelRowState, ModelRowRun, IGridRowAvailability and Grid::NotifyRowStatesChanged (W10.3).
#define DXUI_HAS_ASYNC_MODELS 1

enum class ModelRowState : uint8_t
{
    Ready,
    Pending,
    Failed,
};

// The run of rows from `first` that share one state: `count` is in [1, maxCount] (0 only when maxCount is 0).
struct ModelRowRun
{
    ModelRowState state = ModelRowState::Ready;
    size_t count        = 0u;
};

// Optional. A Grid model that also derives from this is asked which rows it has before their content is read: a row that
// is not Ready keeps its identity (GetStableRowId, the counts, the groups and the columns are read as always) and the Grid
// reads no GetCellData or GetRowStyle of it, drawing a placeholder instead. Owner thread only. Neither call may block,
// throw or call back into the Grid. A row reported Ready stays readable until control returns to the application's message
// loop, or until the model publishes a change.
// What the Grid does with such a row besides painting it: hit testing, selection, ranges, select-all, keyboard navigation and
// focus work as for any row, since its identity is known. Hovering it draws hover and shows no tooltip. Pressing it selects and
// focuses it and reads no cell, so it is never a checkbox press; double-clicking it activates the row. Its checkboxes do not
// toggle. Ctrl+C with any selected row pending or failed is refused: the key stays unhandled and nothing is requested.
// InspectFocusedCell and IsFocusedCellClipped answer false for it, GetCellLayoutMetrics gives the metrics of an empty text
// cell, and GetVisibleWorkMetrics counts its cells apart in visiblePendingCellCount. The animation probe skips it. UI Automation
// names it, and gives its cells' ItemStatus, by the Grid's pending-state text (its failed-state text for a Failed row), and
// announces only the focused row's changes of state.
class IGridRowAvailability
{
public:
    IGridRowAvailability()                                       = default;
    IGridRowAvailability(const IGridRowAvailability&)            = default;
    IGridRowAvailability& operator=(const IGridRowAvailability&) = default;
    virtual ~IGridRowAvailability()                              = default;

    [[nodiscard]] virtual ModelRowRun GetRowRun(size_t firstRow, size_t maxCount) const noexcept = 0;
    // The rows the Grid wants now, in place of every earlier want; count 0 wants nothing. Returns at once; the answer comes
    // later through Grid::NotifyRowStatesChanged, never from inside this call, with the generation of the Grid's latest
    // want (Grid::GetRowRequestGeneration(): this generation unless the data changed since). A want is one range in the
    // model's row order, from the first row in view to the last with one viewport on each side: the rows of a collapsed
    // group between two groups in view are inside it, so it can be far larger than the view. The Grid does not ask again
    // for a pending row inside its last want; the model may load a want in the order it likes and answer in several
    // calls. Only a Grid hidden while in its host sends the empty want: removed from its host, moved or torn down with
    // it, the Grid calls nothing, and asks again when it is painted in a host.
    virtual void RequestRows(size_t firstRow, size_t count, uint64_t generation) noexcept = 0;
};

class Grid;
class Tree;
class NativeTextStoreTarget;
namespace Detail
{
// A single-line Grid cell's captured glyph runs (src/Controls/DxUi.GridGlyphRuns.h, plan item W9.4); the Grid holds them
// through this deleter, so the type stays private to the library.
struct CellGlyphRuns;
struct CellGlyphRunsDeleter
{
    void operator()(CellGlyphRuns* runs) const noexcept;
};
// A scroller's scrolling feel (src/Controls/DxUi.ScrollMotion.h, plan item W5.7): wheel spring, pan, fling and rubber band,
// allocated on first use and held through this deleter, so the type stays private to the library. ScrollFeelAccess reads
// what the pan's arbitration asks of a scroller.
struct ScrollFeel;
struct ScrollFeelDeleter
{
    void operator()(ScrollFeel* feel) const noexcept;
};
struct ScrollFeelAccess;
// A Grid's visible items (group headers and the rows of expanded groups) on the private list extents (plan item W10.1),
// built with its group layout and held through this deleter, so the type stays private to the library.
struct GridRowExtents;
struct GridRowExtentsDeleter
{
    void operator()(GridRowExtents* extents) const noexcept;
};
// What a string retained by the host's text table draws with (ControlHost::RetainedTextLayout, plan item W6.5): the layout
// it was laid out in, or the glyph runs captured from that layout, which is then released. One owning pointer whose lowest
// bit tells which (both are at least 8-byte aligned), so the entry keeps its size.
class RetainedTextInk final
{
public:
    RetainedTextInk() noexcept                         = default;
    RetainedTextInk(const RetainedTextInk&)            = delete;
    RetainedTextInk& operator=(const RetainedTextInk&) = delete;
    RetainedTextInk(RetainedTextInk&& other) noexcept : _bits(std::exchange(other._bits, uintptr_t{0u}))
    {
    }
    RetainedTextInk& operator=(RetainedTextInk&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            _bits = std::exchange(other._bits, uintptr_t{0u});
        }
        return *this;
    }
    ~RetainedTextInk()
    {
        Reset();
    }
    [[nodiscard]] explicit operator bool() const noexcept
    {
        return _bits != 0u;
    }
    // The layout, or null when the entry holds runs or nothing.
    [[nodiscard]] IDWriteTextLayout* Layout() const noexcept
    {
        return (_bits & kGlyphRunsTag) == 0u ? reinterpret_cast<IDWriteTextLayout*>(_bits) : nullptr;
    }
    // The captured runs, or null when the entry holds a layout or nothing.
    [[nodiscard]] CellGlyphRuns* GlyphRuns() const noexcept
    {
        return (_bits & kGlyphRunsTag) != 0u ? reinterpret_cast<CellGlyphRuns*>(_bits & ~kGlyphRunsTag) : nullptr;
    }
    void SetLayout(wil::com_ptr<IDWriteTextLayout> layout) noexcept
    {
        Reset();
        _bits = reinterpret_cast<uintptr_t>(layout.detach());
    }
    void SetGlyphRuns(std::unique_ptr<CellGlyphRuns, CellGlyphRunsDeleter> runs) noexcept
    {
        Reset();
        if (runs)
            _bits = reinterpret_cast<uintptr_t>(runs.release()) | kGlyphRunsTag;
    }
    // Gives up the captured runs, leaving the entry empty; null, with nothing changed, when it holds a layout or nothing.
    [[nodiscard]] std::unique_ptr<CellGlyphRuns, CellGlyphRunsDeleter> TakeGlyphRuns() noexcept
    {
        if ((_bits & kGlyphRunsTag) == 0u)
            return {};
        return std::unique_ptr<CellGlyphRuns, CellGlyphRunsDeleter>(reinterpret_cast<CellGlyphRuns*>(std::exchange(_bits, uintptr_t{0u}) & ~kGlyphRunsTag));
    }
    void Reset() noexcept
    {
        const uintptr_t bits = std::exchange(_bits, uintptr_t{0u});
        if (bits == 0u)
            return;
        if ((bits & kGlyphRunsTag) != 0u)
            CellGlyphRunsDeleter{}(reinterpret_cast<CellGlyphRuns*>(bits & ~kGlyphRunsTag));
        else
            reinterpret_cast<IDWriteTextLayout*>(bits)->Release();
    }

private:
    static constexpr uintptr_t kGlyphRunsTag = 1u;
    uintptr_t _bits                          = 0u;
};
} // namespace Detail

class IGridDelegate
{
public:
    virtual ~IGridDelegate() = default;

    virtual void OnGridSortRequested(const GridSortSpec& sortSpec);
    virtual void OnGridSelectionChanged(Grid& sender);
    virtual void OnGridSelectionChanged();
    virtual void OnGridFocusedRowChanged(Grid& sender, std::optional<uint64_t> rowId);
    virtual void OnGridCheckboxToggled(Grid& sender, size_t rowIndex, size_t columnIndex, bool checked);
    virtual void OnGridCheckboxToggled(size_t rowIndex, size_t columnIndex, bool checked);
    virtual void OnGridRowActivated(Grid& sender, size_t rowIndex);
    virtual void OnGridRowActivated(size_t rowIndex);
    virtual void OnGridContextMenu(Grid& sender, size_t rowIndex, POINT screenPoint);
    virtual void OnGridContextMenu(size_t rowIndex, POINT screenPoint);
    virtual void OnGridGroupToggled(Grid& sender, uint64_t groupStableId, bool collapsed);
    virtual void OnGridGroupToggled(uint64_t groupStableId, bool collapsed);
    // Called during paint; `d2dContext` is at the surface's DPI with its world in DIPs, also inside a translated subtree (W5.13).
    [[nodiscard]] virtual wil::com_ptr<ID2D1Bitmap1> GetGridIconBitmap(const Grid& sender, int iconIndex, float targetDipSize, ID2D1DeviceContext* d2dContext);
};

class ITreeModel
{
public:
    virtual ~ITreeModel() = default;

    [[nodiscard]] virtual size_t GetVisibleItemCount() const noexcept = 0;
    // For the rows the Tree paints, a model may set only the fields it uses: the others arrive as their declared defaults.
    virtual void GetVisibleItem(size_t visibleIndex, TreeItemData& outItem) const = 0;
    [[nodiscard]] virtual std::optional<size_t> FindVisibleItemById(uint64_t itemId) const noexcept;
    // Optional source for exactly the current visible model epoch, including offscreen rows. Capture only
    // retains an already prepared owner; it must not construct/copy/traverse rows. Null preserves legacy capture.
    [[nodiscard]] virtual std::shared_ptr<const IPreparedTreeAccessibilityRows> CapturePreparedAccessibilityRows() const noexcept
    {
        return {};
    }
};

// Header capability: ITreeRowAvailability and Tree::NotifyRowStatesChanged (W10.3).
#define DXUI_HAS_ASYNC_TREE_ROWS 1

// Optional, the Tree's IGridRowAvailability, addressed as ITreeModel addresses rows: by visible index. A Tree model that also
// derives from this is asked which visible rows it has before their content is read. A row that is not Ready keeps its
// identity and structure: GetVisibleItem is still called for it, and only its id, parentId, depth, hasChildren and expanded
// are used; the Tree ignores its text, iconText, badgeText, badgeTone, badgeIsDot and tooltipText (the model may leave them
// unset) and draws a placeholder instead. Owner thread only. Neither call may block, throw or call back into the Tree. A row
// reported Ready stays readable until control returns to the application's message loop, or until the model publishes a
// change. What the Tree does with such a row besides painting it: hit testing, selection, keyboard navigation, focus, expand
// and collapse, and reorder work as for any row, since its identity is known. Hovering it shows no tooltip; type-ahead skips
// it without reading it; GetItemLayoutMetrics gives the metrics of a row with no icon and no badge. UI Automation names it,
// and gives its ItemStatus, by the Tree's pending-state text (its failed-state text for a Failed row), and announces only the
// focused row's changes of state, by its Name change alone. A node whose children are not there yet is the model's to
// show: it publishes one child row of its own, reports it Pending, and replaces it when the children arrive; the Tree invents
// no row. With prepared accessibility rows (ITreeModel::CapturePreparedAccessibilityRows) UI Automation reads that source
// alone: the Tree adds no state text to it and raises no such Name change. Such a model writes each row's state into its
// prepared rows (the row's text, or its badgeText, read as the ItemStatus) and replaces the source when a state changes.
class ITreeRowAvailability
{
public:
    ITreeRowAvailability()                                       = default;
    ITreeRowAvailability(const ITreeRowAvailability&)            = default;
    ITreeRowAvailability& operator=(const ITreeRowAvailability&) = default;
    virtual ~ITreeRowAvailability()                              = default;

    [[nodiscard]] virtual ModelRowRun GetRowRun(size_t firstVisibleIndex, size_t maxCount) const noexcept = 0;
    // The visible rows the Tree wants now, in place of every earlier want; count 0 wants nothing. Returns at once; the answer
    // comes later through Tree::NotifyRowStatesChanged, never from inside this call, with the generation of the Tree's
    // latest want (Tree::GetRowRequestGeneration(): this generation unless the data changed since). Only a Tree hidden
    // while in its host sends the empty want: removed from its host, moved or torn down with it, the Tree calls nothing,
    // and asks again when it is painted in a host.
    virtual void RequestRows(size_t firstVisibleIndex, size_t count, uint64_t generation) noexcept = 0;
};

enum class TreeDropPlace : uint8_t
{
    Before = 0,
    After,
    Inside,
};

// A committed row drag. `sourceId` and `targetId` are model ids. Before/After are siblings of the target;
// Inside appends into a target that has children. The library does not move the model.
struct TreeDrop
{
    uint64_t sourceId   = 0u;
    uint64_t targetId   = 0u;
    TreeDropPlace place = TreeDropPlace::Before;
};

class ITreeDelegate
{
public:
    virtual ~ITreeDelegate() = default;

    // Membership changed to a nonempty selection. `itemId` is the primary selected member returned by
    // GetSelectedItemId; focus-only navigation uses OnTreeFocusedItemChanged instead.
    virtual void OnTreeSelectionChanged(uint64_t itemId);
    virtual void OnTreeFocusedItemChanged(Tree& sender, std::optional<uint64_t> itemId);
    virtual void OnTreeItemInvoked(uint64_t itemId);
    virtual void OnTreeToggleExpanded(uint64_t itemId, bool expanded);
    virtual void OnTreeContextMenu(uint64_t itemId, POINT screenPoint);
    virtual void OnTreeReorder(const TreeDrop& drop);
    // In either selection mode: the set of selected items changed, once per change, after
    // OnTreeSelectionChanged for the same gesture and after a model change (`NotifyDataChanged`, `SetModel`) dropped
    // selected items. `selectedItemIds` lists the selection in visible order and is valid during the call only.
    virtual void OnTreeSelectionSetChanged(std::span<const uint64_t> selectedItemIds);
};

#if DXUI_ENABLE_DIAGNOSTICS
// How many ids each buffer of a GridSelectionModel has room for, counted exactly whatever the allocator keeps, so a test can assert
// that the buffers of a large selection were given back (Specs/Core/Core_PerformanceAndResources.md).
struct GridSelectionBufferDebugState
{
    size_t orderedIds = 0; // The ids in selection order.
    size_t sortedIds  = 0; // The ascending copy.

    [[nodiscard]] bool operator==(const GridSelectionBufferDebugState&) const noexcept = default;
};
#endif

// The stable ids of the selected rows, held twice: in selection order, which GetOrderedSelection returns (the primary row is
// last), and ascending. A Grid asks IsSelected once per visible row on every paint, so what that costs must not grow with the
// selection: a selection of up to 1,024 ids is scanned, as it always was, and a larger one is binary searched, in O(log n). The
// ascending copy costs 8 bytes per selected row. The mutators, which run on user gestures and data changes, keep both copies
// equal at O(n log n) at most. An id the model is given twice is held twice. The room of a copy that exceeds 4,096 ids is given
// back, not kept, when Clear, SetSingle, SetRange or a PreserveOrdered that drops ids leaves the selection at most half as large,
// so a model does not hold on to the Ctrl+A that is behind it.
class GridSelectionModel final
{
public:
    GridSelectionModel()                                     = default;
    GridSelectionModel(const GridSelectionModel&)            = default;
    GridSelectionModel& operator=(const GridSelectionModel&) = default;
    // A moved-from model is empty and has no anchor; its epoch reads 0.
    GridSelectionModel(GridSelectionModel&& other) noexcept;
    GridSelectionModel& operator=(GridSelectionModel&& other) noexcept;
    ~GridSelectionModel() = default;

    void Clear() noexcept;
    void SetSingle(uint64_t rowId) noexcept;
    void Toggle(uint64_t rowId) noexcept;
    void SetRange(const std::vector<uint64_t>& orderedRowIds, uint64_t anchorRowId, uint64_t currentRowId);
    void AssignInOrder(std::span<const uint64_t> visibleRowIds, std::span<const uint64_t> requestedRowIds, std::optional<uint64_t> anchor);
    void PreserveOrdered(const std::vector<uint64_t>& orderedRowIds);

    // No allocation. Up to 1,024 selected ids it scans them, as it always did; above that it binary searches the ascending copy,
    // which does not grow with the selection and, whatever order the ids asked about come in, is never slower than the scan.
    [[nodiscard]] bool IsSelected(uint64_t rowId) const noexcept;
    [[nodiscard]] std::optional<uint64_t> GetAnchor() const noexcept;
    void SetAnchor(std::optional<uint64_t> rowId) noexcept;
    [[nodiscard]] size_t GetCount() const noexcept;
    [[nodiscard]] std::span<const uint64_t> GetOrderedSelection() const noexcept;
    // Moves whenever the ids GetOrderedSelection returns change (members or their order), never when a mutator leaves them as
    // they were, and reads 0 while the selection is empty; SetAnchor leaves it. Each change takes a value no model of the process
    // took before, so equal epochs mean equal selections, including across copies. A Grid compares epochs instead of copying the
    // selection to learn whether a gesture changed it.
    [[nodiscard]] uint64_t GetEpoch() const noexcept;

#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] GridSelectionBufferDebugState DebugGetBuffers() const noexcept;
#endif

private:
    friend class Grid;
    std::vector<uint64_t> _selectedRowIds;
    std::vector<uint64_t> _sortedRowIds;
    std::optional<uint64_t> _anchorRowId;
    uint64_t _epoch = 0u;
};

class ControlHost;
class Panel;

struct PageHostDebugState
{
    bool active                         = false;
    bool hasConnectedAnimation          = false;
    uint64_t startTickMs                = 0u;
    float linearProgress                = 1.0f;
    float easedPageProgress             = 1.0f;
    float easedConnectedProgress        = 1.0f;
    float incomingOpacity               = 1.0f;
    float outgoingOpacity               = 0.0f;
    float incomingOffsetXDip            = 0.0f;
    float outgoingOffsetXDip            = 0.0f;
    D2D1_RECT_F currentConnectedRectDip = D2D1::RectF();
    // W5.6: the connected element's cross-fade (0: the source snapshot, 1: the target's live paint), the horizontal velocity
    // of the outgoing page's content and of the incoming page (DIPs per second), whether the outgoing page is drawn from its
    // snapshot, and the pixel bytes of the transition's snapshots.
    float connectedFadeProgress    = 1.0f;
    float outgoingVelocityXDipPerS = 0.0f;
    float incomingVelocityXDipPerS = 0.0f;
    bool outgoingFromSnapshot      = false;
    uint64_t snapshotBytes         = 0u;
};

struct WindowHostBitmapCapture
{
    UINT widthPx                    = 0u;
    UINT heightPx                   = 0u;
    std::vector<uint8_t> bgraPixels = std::vector<uint8_t>(0u);
};

enum class WindowHostCursorKind : uint8_t
{
    Default,
    HorizontalResize,
    Hand,
    VerticalResize,
    IBeam,
};

enum class AccessibilityRole : uint8_t
{
    Default,
    Status,
    MenuItem,
    Separator,
};

// Intrinsic layout is opt-in. Missing maximum axes are explicitly unbounded; no arranged position enters a measurement.
struct LayoutConstraints
{
    D2D1_SIZE_F minimumDip{};
    std::optional<float> maximumWidthDip;
    std::optional<float> maximumHeightDip;

    [[nodiscard]] static LayoutConstraints AtMost(std::optional<float> widthDip = std::nullopt, std::optional<float> heightDip = std::nullopt) noexcept
    {
        return {.maximumWidthDip = widthDip, .maximumHeightDip = heightDip};
    }
};

struct DesiredSize
{
    D2D1_SIZE_F sizeDip{};
    std::optional<float> baselineDip;
    bool overflow = false;
};

class RichTextSourceMove final
{
public:
    [[nodiscard]] bool IsOwnerAlive() const noexcept
    {
        return _owner && ! _lifetime.expired();
    }

private:
    friend class RichTextEditor;
    const RichTextEditor* _owner = nullptr;
    std::weak_ptr<int> _lifetime;
    RichText::SourceSnapshot _source;
    RichText::Selection _selection;
    uint64_t _revision = 0, _selectionEpoch = 0, _binding = 0, _gestureEpoch = 0;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4623 4626 5027)
struct MeasureContext
{
    const ControlHost& host;
    // Optional caller-owned pass budget, borrowed synchronously. Nested containers preserve it; cached results consume no units.
    size_t* remainingTextUnits = nullptr;
};
#pragma warning(pop)

[[nodiscard]] bool AreValidLayoutConstraints(const LayoutConstraints& constraints) noexcept;
inline constexpr size_t kMaxIntrinsicTextUnits = 65'536u;

// The equality of Control::Assign (UI_ControlsAndLayout.md, "Assigning a property"): a value is unchanged when storing it
// would leave the field as it is. Floating point compares exactly, except that every NaN equals every NaN (a NaN assigned
// again is no change) and -0 equals +0 (the field keeps the zero it holds). Strings compare by content, a string with a view
// included; raw and smart pointers by identity; colours, rectangles, sizes and points member by member; optionals, tuples
// (std::tie of several fields) and other ranges element by element. A type with none of these and no operator== supplies
// SameAssignedValue(a, b), found by argument-dependent lookup, rather than comparing bytes (padding). A callable has no
// equality: a setter that stores one does not use Assign.
// Public for a control outside the library: Same (what Assign compares) and the SameAssignedValue extension point. The
// templates are in this header only because Assign instantiates them; AssignEquality::Detail is not API and may change.
namespace AssignEquality
{
void SameAssignedValue() = delete; // Unqualified lookup finds this; argument-dependent lookup adds a type's own.

template <typename A, typename B> [[nodiscard]] constexpr bool Same(const A& a, const B& b) noexcept;

namespace Detail
{
template <typename T> inline constexpr bool kIsOptional                   = false;
template <typename T> inline constexpr bool kIsOptional<std::optional<T>> = true;
template <typename T> inline constexpr bool kIsTuple                      = false;
template <typename... T> inline constexpr bool kIsTuple<std::tuple<T...>> = true;

template <typename A, typename B, size_t... Index> [[nodiscard]] constexpr bool SameTuple(const A& a, const B& b, std::index_sequence<Index...>) noexcept
{
    return (AssignEquality::Same(std::get<Index>(a), std::get<Index>(b)) && ...);
}

template <typename A, typename B> [[nodiscard]] constexpr bool SameRange(const A& a, const B& b) noexcept
{
    auto left  = a.begin();
    auto right = b.begin();
    for (; left != a.end() && right != b.end(); ++left, ++right)
        if (! AssignEquality::Same(*left, *right))
            return false;
    return left == a.end() && right == b.end();
}

// Stores a changed value: by assignment, or for a container given a range of another type (a vector from a span) by
// assigning its elements, which keeps the container's storage.
template <typename Field, typename Value> constexpr void Store(Field& field, Value&& value)
{
    if constexpr (std::is_assignable_v<Field&, Value&&>)
        field = std::forward<Value>(value);
    else
        field.assign(value.begin(), value.end());
}
} // namespace Detail

template <typename A, typename B> constexpr bool Same(const A& a, const B& b) noexcept
{
    if constexpr (requires { SameAssignedValue(a, b); })
        return SameAssignedValue(a, b);
    else if constexpr (std::is_floating_point_v<A> && std::is_floating_point_v<B>)
        return a == b || (a != a && b != b);
    else if constexpr (std::is_base_of_v<D3DCOLORVALUE, A> && std::is_base_of_v<D3DCOLORVALUE, B>) // D2D1::ColorF included
        return Same(a.r, b.r) && Same(a.g, b.g) && Same(a.b, b.b) && Same(a.a, b.a);
    else if constexpr (std::is_same_v<A, D2D_RECT_F> && std::is_same_v<B, D2D_RECT_F>)
        return Same(a.left, b.left) && Same(a.top, b.top) && Same(a.right, b.right) && Same(a.bottom, b.bottom);
    else if constexpr (std::is_same_v<A, D2D_SIZE_F> && std::is_same_v<B, D2D_SIZE_F>)
        return Same(a.width, b.width) && Same(a.height, b.height);
    else if constexpr (std::is_same_v<A, D2D_POINT_2F> && std::is_same_v<B, D2D_POINT_2F>)
        return Same(a.x, b.x) && Same(a.y, b.y);
    else if constexpr (Detail::kIsOptional<A> && Detail::kIsOptional<B>)
        return a.has_value() == b.has_value() && (! a.has_value() || Same(*a, *b));
    else if constexpr (Detail::kIsOptional<A>)
        return a.has_value() && Same(*a, b);
    else if constexpr (Detail::kIsTuple<A> && Detail::kIsTuple<B>)
        return Detail::SameTuple(a, b, std::make_index_sequence<std::tuple_size_v<A>>{});
    else if constexpr (std::is_convertible_v<const A&, std::wstring_view> && std::is_convertible_v<const B&, std::wstring_view>)
        return std::wstring_view(a) == std::wstring_view(b);
    else if constexpr (requires {
                           a.begin();
                           a.end();
                           b.begin();
                           b.end();
                       })
        return Detail::SameRange(a, b);
    else
        return a == b;
}
} // namespace AssignEquality

// How far a control's Paint draws outside its bounds, in DIPs on each side (Control::GetPaintOverhang; UI_ControlsAndLayout.md,
// "Painted extent"). Every side is zero or more; an infinite side declares the reach unbounded.
struct PaintOverhang final
{
    float left   = 0.0f;
    float top    = 0.0f;
    float right  = 0.0f;
    float bottom = 0.0f;
};
// Header capability: Control::GetPaintOverhang and Control::DeclarePaintOverhang (paint regions, W4.10).
#define DXUI_HAS_PAINT_OVERHANG 1

// How a render-effect assignment (Control::SetRenderTransform, SetOpacity, SetClip) reaches its value: at once, or moved there
// by one of the design system's motion tokens (Specs/DesignSystem/tokens.json, "motion"; UI_ControlsAndLayout.md, "Render
// effects"). Under reduced motion every token lands at once, except that under MotionMode::Reduce the opacity still fades.
enum class PropertyMotion : uint8_t
{
    Immediate,
    SpringMicro,   // spring.micro: hover, press, focus tints
    SpringControl, // spring.control: a control's own state (a knob, a mark)
    SpringSpatial, // spring.spatial: things that travel (panels, popups, reordering)
    CurveFade,     // curve.fade: appear and disappear
    CurvePage,     // curve.page: page changes
};
// Header capability: per-control render transform, opacity and clip (W5.3).
#define DXUI_HAS_RENDER_EFFECTS 1

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
class Control
{
public:
    Control() noexcept;
    // A control destroyed while still attached (only possible through the legacy GetChildren() span) leaves its host's
    // hit-reporting count as it found it.
    virtual ~Control();
    // Object storage is checked independently from member construction. The
    // factory can report its null result; unreportable member failures are fatal.
    [[nodiscard]] static void* operator new(size_t bytes);
    [[nodiscard]] static void* operator new(size_t bytes, const std::nothrow_t&) noexcept;
    [[nodiscard]] static void* operator new(size_t bytes, std::align_val_t alignment);
    [[nodiscard]] static void* operator new(size_t bytes, std::align_val_t alignment, const std::nothrow_t&) noexcept;
    // Placement construction borrows caller-owned, suitably aligned storage.
    [[nodiscard]] static void* operator new(size_t, void* storage) noexcept
    {
        return storage;
    }
    static void operator delete(void* block) noexcept;
    static void operator delete(void* block, const std::nothrow_t&) noexcept;
    static void operator delete(void* block, std::align_val_t) noexcept;
    static void operator delete(void* block, std::align_val_t, const std::nothrow_t&) noexcept;
    static void operator delete(void*, void*) noexcept
    {
    }

    // Calls the optional hook outside rendering. Invalid input, hook failure or reentrant retirement leaves result unchanged.
    [[nodiscard]] HRESULT Measure(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const noexcept;
    [[nodiscard]] uint64_t GetMeasureRevision() const noexcept;

    void SetBounds(const D2D1_RECT_F& bounds) noexcept;
    [[nodiscard]] D2D1_RECT_F GetBounds() const noexcept;
    [[nodiscard]] virtual D2D1_RECT_F GetHitBounds() const noexcept;
    // A host answers the cursor query, hover and dispatch of one pointer event from one hit result while its hit revision
    // holds (UI_InputAndAccessibility.md, "Pointer hit result"). Bounds, visibility, enabled state and tree membership move
    // that revision by themselves. A control whose HitTest, HitTestOverlay or GetHitBounds answer changes for any other
    // reason calls InvalidateHitTest when it changes; a control outside the library must also declare its hit test
    // reported (DeclareHitTestReported) before a host reuses results while it is attached.
    void InvalidateHitTest() noexcept;
    // What a property's value reaches, which Assign routes when the value changes (UI_ControlsAndLayout.md, "Assigning a
    // property"): Paint invalidates the host, Layout calls InvalidateMeasure, Hit calls InvalidateHitTest, and the three
    // semantic aspects raise one accessibility mutation (SemanticState one that can change patterns or focus).
    enum class Affects : uint8_t
    {
        None          = 0u,
        Paint         = 1u << 0u,
        Layout        = 1u << 1u,
        Hit           = 1u << 2u,
        SemanticName  = 1u << 3u,
        SemanticValue = 1u << 4u,
        SemanticState = 1u << 5u,
    };
    [[nodiscard]] friend constexpr Affects operator|(Affects left, Affects right) noexcept
    {
        return static_cast<Affects>(static_cast<uint8_t>(left) | static_cast<uint8_t>(right));
    }
    [[nodiscard]] friend constexpr bool HasAffects(Affects set, Affects flags) noexcept
    {
        return (static_cast<uint8_t>(set) & static_cast<uint8_t>(flags)) != 0u;
    }
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] bool DebugIsHitTestReported() const noexcept;
    [[nodiscard]] bool DebugVisualPreparationEnabled() const noexcept;
#endif
    [[nodiscard]] std::optional<D2D1_RECT_F> TryGetTextInputViewportRect() const noexcept;
    [[nodiscard]] std::optional<D2D1_RECT_F> TryGetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept;
    [[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> TryGetTextInputRangeRects(const ControlHost& host,
                                                                                    size_t controlTextStartIndex,
                                                                                    size_t controlTextEndIndex) const;
    [[nodiscard]] std::optional<size_t> TryHitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept;

    void SetVisible(bool visible) noexcept;
    [[nodiscard]] bool IsVisible() const noexcept;
    void SetEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsEnabled() const noexcept;
    void SetFocusable(bool focusable) noexcept;
    [[nodiscard]] bool IsFocusable() const noexcept;
    [[nodiscard]] bool HasFocus() const noexcept;
    [[nodiscard]] bool IsHovered() const noexcept;

    // Render effects (UI_ControlsAndLayout.md, "Render effects"): paint-time effects on this control and everything it paints
    // below it. Layout never sees them. Each setter takes its value at once (PropertyMotion::Immediate) or moves to it under a
    // motion token; an equal value is no change, and a value with a non-finite component is ignored. A getter returns the
    // value last assigned (the target while it moves). A control that never sets one pays nothing beyond a null pointer test.
    // - Transform: applied about the centre of the control's bounds (a scale or rotation keeps the centre in place), in its
    //   parent's coordinates. Hit testing maps the point through its inverse; a non-invertible transform paints and hits
    //   nothing. UI Automation reports the bounding box of the transformed rectangles.
    // - Opacity, clamped to [0, 1]: 1 draws directly, 0 paints nothing of the control and its subtree; in between they are
    //   composited as one group. Opacity does not change hit testing.
    // - Clip: a rectangle or a rounded rectangle in the control's own coordinates (the top-left of its bounds is 0, 0),
    //   transformed with it. Nothing of the subtree's paint is painted or hit outside it; an empty or inverted clip shows
    //   nothing. A control without a clip takes its first clip at once.
    // Overlay content inside the subtree (a PopupLayer's children) follows the transform alone: no opacity or clip of the
    // control fades or cuts it.
    void SetRenderTransform(const D2D1_MATRIX_3X2_F& transform, PropertyMotion motion = PropertyMotion::Immediate) noexcept;
    [[nodiscard]] D2D1_MATRIX_3X2_F GetRenderTransform() const noexcept;
    void SetOpacity(float opacity, PropertyMotion motion = PropertyMotion::Immediate) noexcept;
    [[nodiscard]] float GetOpacity() const noexcept;
    void SetClip(const D2D1_RECT_F& clip, PropertyMotion motion = PropertyMotion::Immediate) noexcept;
    // The rounded rectangle overload is a template only so that a braced SetClip({left, top, right, bottom}) means the rectangle:
    // a braced list deduces no type, so it is not ambiguous between the two. It takes a D2D1_ROUNDED_RECT and nothing else.
    template <typename RoundedRect>
    requires std::is_same_v<RoundedRect, D2D1_ROUNDED_RECT>
    void SetClip(const RoundedRect& clip, PropertyMotion motion = PropertyMotion::Immediate) noexcept
    {
        ApplyClip(clip, motion);
    }
    void ClearClip() noexcept;
    [[nodiscard]] std::optional<D2D1_ROUNDED_RECT> GetClip() const noexcept;

    // A library control animates its state changes (W5.4) only once it has been painted through the library's own paint walk:
    // the host painting its root, and Panel::Paint painting a panel's children. Until then, a change lands at once. A control
    // whose Paint an application calls itself is never painted through that walk, so its changes always land at once: put it
    // in a Panel whose Paint (Panel::Paint, from a derived Paint) paints it; no other call marks a control painted.
    // Paint draws in DIPs and takes the pixel scale from host.GetPaintScale(), never from the device context's DPI (GetDeviceContext).
    virtual void Paint(ControlHost& host) const = 0;
    virtual void PaintOverlay(ControlHost& host) const;
    // nowTickMs is the host's animation clock (ControlHost::GetAnimationTickMs) at this tick: stamp a transition's start with
    // that clock, never with system uptime. Return true to be ticked again.
    virtual bool Tick(ControlHost& host, uint64_t nowTickMs);

    virtual bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers);
    virtual bool OnMouseLeave(ControlHost& host);
    virtual bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers);
    virtual bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers);
    virtual bool OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers);
    virtual bool OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers);
    // The middle button's release reaches the captured control, or else the control under the pointer. The default declines.
    virtual bool OnMouseMiddleUp(ControlHost& host, D2D1_POINT_2F point, UINT modifiers);
    virtual bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers);
    virtual bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers);
    virtual bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers);
    virtual bool OnKeyUp(ControlHost& host, UINT virtualKey, UINT modifiers);
    virtual bool OnChar(ControlHost& host, wchar_t ch, UINT modifiers);
    virtual bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip);
    virtual bool OnCopy(ControlHost& host);
    virtual bool OnSelectAll(ControlHost& host);
    virtual bool OnMnemonic(ControlHost& host);
    // Traversal queries are read-only: do not mutate the tree, invoke application callbacks or pump messages.
    // Returned child pointers are borrowed until the next supported tree mutation on the owning UI thread.
    [[nodiscard]] virtual size_t GetLogicalChildCount() const noexcept;
    [[nodiscard]] virtual Control* GetLogicalChild(size_t index) noexcept;
    [[nodiscard]] virtual const Control* GetLogicalChild(size_t index) const noexcept;

    void SetMnemonic(wchar_t mnemonic) noexcept;
    [[nodiscard]] wchar_t GetMnemonic() const noexcept;
    void SetFlowDirection(FlowDirection direction) noexcept;
    void ClearFlowDirection() noexcept;
    [[nodiscard]] bool HasExplicitFlowDirection() const noexcept;
    [[nodiscard]] FlowDirection GetFlowDirection() const noexcept;
    [[nodiscard]] bool IsRightToLeft() const noexcept;
    void SetDensity(Density density) noexcept;
    void ClearDensity() noexcept;
    [[nodiscard]] bool HasExplicitDensity() const noexcept;
    [[nodiscard]] Density GetDensity() const noexcept;
    [[nodiscard]] bool IsCompactDensity() const noexcept;
    void SetConnectedAnimationKey(std::wstring key);
    [[nodiscard]] std::wstring_view GetConnectedAnimationKey() const noexcept;
    void SetTooltipText(std::wstring tooltipText);
    [[nodiscard]] std::wstring_view GetTooltipText() const noexcept;
    void SetAccessibleName(std::wstring name);
    [[nodiscard]] std::wstring_view GetAccessibleName() const noexcept;
    void SetAccessibleHelpText(std::wstring helpText);
    [[nodiscard]] std::wstring_view GetAccessibleHelpText() const noexcept;
    // Presentation metadata only. The application owns required/validation decisions; the label is weakly borrowed.
    HRESULT SetAccessibleFormProperties(Control* label, bool required, bool dataValid, std::wstring itemStatus = {}) noexcept;
    [[nodiscard]] Control* GetAccessibleLabelledBy() const noexcept;
    [[nodiscard]] bool IsAccessibleRequiredForForm() const noexcept;
    [[nodiscard]] bool IsAccessibleDataValidForForm() const noexcept;
    [[nodiscard]] std::wstring_view GetAccessibleItemStatus() const noexcept;
    void SetAccessibleAutomationId(std::wstring automationId);
    [[nodiscard]] std::wstring_view GetAccessibleAutomationId() const noexcept;
    void SetAccessibilityRole(AccessibilityRole role) noexcept;
    [[nodiscard]] AccessibilityRole GetAccessibilityRole() const noexcept;
    void SetAccessibleInvoke(std::function<void(ControlHost&)> onInvoke);
    void SetAccessibleInvokeResult(std::function<HRESULT(ControlHost&)> onInvoke);
    [[nodiscard]] bool SupportsAccessibleInvoke() const noexcept;
    bool InvokeAccessible(ControlHost& host);
    HRESULT InvokeAccessibleResult(ControlHost& host) noexcept;
    void SetOnContextMenu(std::function<void(POINT screenPoint, bool keyboardInvocation)> onContextMenu);

protected:
    friend class Panel;
    friend class Label;
    friend struct ControlModelQueryAccess;
    friend struct AssignAccess; // library-internal: Assign at a named hit-revision site (DxUi.Internal.h); not API
    friend class PageHost;
    friend class ScrollPanel;
    friend class ControlHost;
    friend class NativeTextStoreTarget;
    friend class EmbeddedHost;
    friend struct RetainedCacheAccess;
    friend struct SharedTextInputAccess;
    friend std::weak_ptr<int> GetControlLifetimeToken(const Control& control) noexcept;

    [[nodiscard]] virtual Control* HitTest(D2D1_POINT_2F point);
    [[nodiscard]] virtual const Control* HitTest(D2D1_POINT_2F point) const;
    [[nodiscard]] virtual Control* HitTestOverlay(D2D1_POINT_2F point);
    [[nodiscard]] virtual const Control* HitTestOverlay(D2D1_POINT_2F point) const;
    virtual bool DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point);
    [[nodiscard]] virtual POINT ResolveContextMenuAnchor(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) const noexcept;
    [[nodiscard]] virtual WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept;
    // Declares, from the constructor of a control class outside the library, that its HitTest, HitTestOverlay and
    // GetHitBounds answers depend only on its bounds, visibility, enabled state, children and state whose every change
    // it reports with InvalidateHitTest. The declaration covers exactly the class whose constructor makes it: a subclass
    // declares for itself. A host never reuses a hit result while an undeclared control outside the library (a subclass
    // of a library control or of a declaring class included) is attached.
    void DeclareHitTestReported() noexcept;
    // The farthest this control's Paint draws outside GetBounds(), in DIPs, in any state it can reach with its current content
    // and configuration: focus rings, elevation, glow and the sampling reach of a blur or shadow (UI_ControlsAndLayout.md,
    // "Painted extent"). A host repaints and culls a control by its bounds plus this reach. The default is the reach of the
    // library class the control derives from (zero for a direct Control subclass); a class that paints farther overrides it.
    // An infinite side makes the reach unbounded: every invalidation repaints the whole view. When the value changes, the
    // control invalidates while the larger value is returned.
    [[nodiscard]] virtual PaintOverhang GetPaintOverhang(const ControlHost& host) const noexcept;
    // Declares, from the constructor of a control class outside the library, that its Paint, apart from the children it
    // paints through Panel::Paint, draws only within its bounds plus GetPaintOverhang, applies no transform to those children
    // and changes its pixels only through its own invalidation. As DeclareHitTestReported, the declaration covers exactly the
    // class whose constructor makes it. A host repaints the whole view for any invalidation of an undeclared control outside
    // the library, or of a control below one, and never culls it.
    void DeclarePaintOverhang() noexcept;

    [[nodiscard]] ControlHost* GetHost() const noexcept;
    void Invalidate(ControlHost& host) const;
    void RequestInvalidate() const noexcept;
    [[nodiscard]] std::weak_ptr<int> GetLifetimeToken() const noexcept
    {
        return _lifetimeToken;
    }
    virtual void PropagateHost(ControlHost* host) noexcept;
    void SetParent(Panel* parent) noexcept;
    // Puts the control under `parent` (none for a host root) in `host`, then announces the flow direction
    // and density it now inherits (OnFlowDirectionChanged, OnDensityChanged) if they differ from before, as a parent's
    // own change is announced to its children. Nothing is announced when they do not differ.
    void Reparent(Panel* parent, ControlHost* host) noexcept;
    [[nodiscard]] Panel* GetParent() const noexcept;
    virtual void OnBoundsChanged() noexcept;
    virtual void OnFlowDirectionChanged() noexcept;
    virtual void OnDensityChanged() noexcept;
    virtual void OnEnabledChanged(bool enabled) noexcept;
    // Called when this control, or an ancestor, is hidden: it is not painted until shown again. A control releases what
    // its next paint rebuilds on demand (the Grid's retained text layouts); showing needs no call. Containers forward it.
    virtual void OnHidden() noexcept;
    virtual void OnHostDpiChanged(ControlHost& host) noexcept;
    // Existing custom controls remain valid: the default hook returns E_NOTIMPL, requiring an explicit owner-supplied extent.
    [[nodiscard]] virtual HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const;
    // Measure caches each result keyed by the measure revision, constraints and the host context (typography revision, DPI,
    // flow, density). A control whose MeasureOverride reads anything else must call InvalidateMeasure when it changes.
    // Returning false declares that the result does not depend on the maximum constraints (only its overflow flag does):
    // Measure then reuses one result across maxima. Default true; return false only for a measure that never wraps.
    [[nodiscard]] virtual bool MeasureDependsOnMaximum() const noexcept;
    void InvalidateMeasure() noexcept;
    // One way to assign a property (UI_ControlsAndLayout.md, "Assigning a property"). An equal value (AssignEquality) is no
    // change: Assign returns false and does nothing else. A changed value is stored, then `onStored` runs (the setter's own
    // bookkeeping: retiring a cache, clamping a dependent field), then `affects` is routed once unless onStored destroyed the
    // control, in this order: Hit, Layout, Paint, then one accessibility mutation for the semantic aspects. Assign returns true.
    // Routing can run the application's code (an embedded host's invalidation callback, an accessibility event), which may
    // destroy this control: a setter returns after a true Assign, or holds GetLifetimeToken() to touch the control again.
    // onStored is checked only after it returns: a step in it that can run the application's code (a part's setter, an
    // invalidation, a text-input sync, an animation request) is its last step or is followed at once by a lifetime check.
    // A control outside the library assigns its properties the same way. Field may be a std::tie of several fields, given a
    // std::tuple of their values.
    // Extension points: incremental accessibility publication marks only this control's record dirty for the semantic aspects
    // RouteAffects receives; animated assignment compares with the same AssignEquality, retargets toward a changed value and
    // routes Affects::Paint on each frame through RouteAffects.
    template <typename Field, typename Value> bool Assign(Field&& field, Value&& value, Affects affects)
    {
        if (AssignEquality::Same(field, value))
            return false;
        AssignEquality::Detail::Store(field, std::forward<Value>(value));
        RouteAffects(affects);
        return true;
    }
    template <typename Field, typename Value, typename OnStored> bool Assign(Field&& field, Value&& value, Affects affects, OnStored&& onStored)
    {
        if (AssignEquality::Same(field, value))
            return false;
        AssignEquality::Detail::Store(field, std::forward<Value>(value));
        const std::weak_ptr<int> lifetime = _lifetimeToken;
        std::forward<OnStored>(onStored)();
        if (! lifetime.expired())
            RouteAffects(affects);
        return true;
    }
    // Routes `affects` as a changed assignment does. For a value Assign cannot store (an element of a keyed list), call it
    // only after the value changed.
    void RouteAffects(Affects affects) noexcept;
    void EnableIntrinsicLayout() noexcept;
    void RequestIntrinsicLayout() noexcept;
    [[nodiscard]] virtual HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept;
    // Shared owner preparation: S_FALSE requests another cooperative turn;
    // failure retains dirty work for an explicit retry without a retry loop.
    // An override that calls a library control's PrepareContent returns that call's success code unchanged: the library may
    // return a private success code there (a borrowed scheduler's item holds the work, W10.2), which the host honours only while
    // a scheduler is lent and otherwise treats as S_FALSE.
    void EnableContentPreparation() noexcept;
    void RequestContentPreparation(bool requestWake = true) const noexcept;
    [[nodiscard]] virtual HRESULT PrepareContent(ControlHost& host) noexcept;
    virtual void CancelContentPreparation() noexcept;
    // Optional visual resources are prepared separately from geometry/input readiness.
    void EnableVisualContentPreparation() noexcept;
    void RequestVisualContentPreparation(bool requestWake = true) const noexcept;
    virtual void PrepareVisualContent(ControlHost& host) noexcept;
    virtual void CancelVisualContentPreparation() noexcept;
    [[nodiscard]] virtual bool AcceptsTextInputDuringPreparation() const noexcept;
    virtual void OnFocusChanged(ControlHost& host, bool focused);
    virtual void OnHoverChanged(ControlHost& host, bool hovered);
    virtual void OnCaptureLost(ControlHost& host);
    [[nodiscard]] virtual bool SupportsTextInput() const noexcept;
    [[nodiscard]] virtual bool AcceptsTypedText() const noexcept;
    [[nodiscard]] virtual std::optional<D2D1_RECT_F> GetTextInputViewportRect() const noexcept;
    [[nodiscard]] virtual std::optional<D2D1_RECT_F> GetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept;
    [[nodiscard]] virtual std::optional<std::vector<D2D1_RECT_F>> GetTextInputRangeRects(const ControlHost& host,
                                                                                         size_t controlTextStartIndex,
                                                                                         size_t controlTextEndIndex) const;
    [[nodiscard]] virtual std::optional<size_t> HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept;
    virtual bool ExportTextInputState(TextInputState& outState) const;
    virtual bool ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange);

private:
    // A host snapshots these before reset callbacks can retire the old parent chain.
    void ReparentWithPreviousInheritance(Control* parent, ControlHost* host, FlowDirection previousFlowDirection, Density previousDensity) noexcept;
    // RouteAffects with the library's named hit-revision site for Affects::Hit (0: the assignment site).
    void RouteAffectsAt(Affects affects, uint8_t hitRevisionSite) noexcept;
    // Both SetClip overloads (W5.3).
    void ApplyClip(const D2D1_ROUNDED_RECT& clip, PropertyMotion motion) noexcept;
    Control* _parent    = nullptr;
    ControlHost* _host  = nullptr;
    D2D1_RECT_F _bounds = D2D1::RectF();
    bool _visible       = true;
    bool _enabled       = true;
    bool _focusable     = false;
    bool _hasFocus      = false;
    bool _hovered       = false;
    // Left a host while it held a frame-schedule request: the host it joins next ticks it once, so it lands or resumes.
    bool _tickRequestPending = false;
    wchar_t _mnemonic        = L'\0';
    std::optional<FlowDirection> _explicitFlowDirection;
    std::optional<Density> _explicitDensity;
    std::optional<FlowDirection> _detachedFlowDirection;
    std::optional<Density> _detachedDensity;
    std::wstring _connectedAnimationKey = std::wstring(0u, L' ');
    std::wstring _tooltipText           = std::wstring(0u, L' ');
    std::wstring _accessibleName        = std::wstring(0u, L' ');
    std::wstring _accessibleHelpText    = std::wstring(0u, L' ');
    struct AccessibleFormProperties
    {
        Control* label = nullptr;
        std::weak_ptr<int> labelLifetime;
        bool required           = false;
        bool dataValid          = true;
        std::wstring itemStatus = std::wstring(0u, L' ');
    };
    // Render effects (W5.3), library-internal: defined in src/Controls/DxUi.RenderEffects.h.
    struct RenderEffects;
    struct RenderEffectsDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(RenderEffects* effects) const noexcept;
    };
    // State few controls use, allocated on demand: form presentation (SetAccessibleFormProperties) and render effects. A
    // control that uses neither pays only this empty pointer.
    struct SideState
    {
        std::optional<AccessibleFormProperties> form;
        std::unique_ptr<RenderEffects, RenderEffectsDeleter> effects;
        // Layout transitions of a panel's children (W5.5), library-internal: defined in src/Controls/DxUi.PanelLayoutGlide.h.
        // Held by a panel that glides its children, from its first layout pass with the glide on until it is hidden or leaves
        // its host.
        struct LayoutGlide;
        struct LayoutGlideDeleter // not final: an empty deleter keeps the pointer at 8 bytes
        {
            void operator()(LayoutGlide* glide) const noexcept;
        };
        std::unique_ptr<LayoutGlide, LayoutGlideDeleter> layoutGlide;
    };
    std::unique_ptr<SideState> _sideState;
    std::wstring _accessibleAutomationId = std::wstring(0u, L' ');
    AccessibilityRole _accessibilityRole = AccessibilityRole::Default;
    // Painted extent (W4.10), resolved when the control joins a host: the library class it derives from (PaintKind in
    // DxUi.Internal.h), whether its painted extent is declared, and whether its last paint drew text beyond its bounds plus
    // reach. Both bytes sit in the padding after the one-byte role, so sizeof(Control) does not grow.
    uint8_t _paintKind          = 0u;
    mutable uint8_t _paintFlags = 0u;
    // Library-internal (ControlModelQueryAccess): the library control class this object is or derives from, set by that
    // class's constructor, which UI Automation reads in place of type tests. Fills padding: the object does not grow.
    uint8_t _accessibilityKind = 0u;
    // Layout invalidation scopes (W6.3, LayoutScopeAccess in DxUi.Internal.h): whether this control or one below it holds
    // preparation work, and whether a measure invalidation of it waits in its host's queue. Fills padding as well.
    mutable uint8_t _layoutFlags = 0u;
    std::shared_ptr<const std::function<HRESULT(ControlHost&)>> _onAccessibleInvoke;
    std::shared_ptr<const std::function<void(POINT screenPoint, bool keyboardInvocation)>> _onContextMenu;
    std::shared_ptr<int> _lifetimeToken = std::make_shared<int>(0);
    // The measure cache (Specs/UI/UI_ControlsAndLayout.md, "Measure cache"): out of line, allocated by the first successful
    // measurement, so a control that is never measured pays one pointer.
    struct MeasureCache;
    struct MeasureCacheDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(MeasureCache* cache) const noexcept;
    };
    HRESULT MeasureCounted(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result, bool* executed) const noexcept;
    [[nodiscard]] size_t GetMeasureCacheEntries() const noexcept;
    [[nodiscard]] size_t GetMeasureCacheBytes() const noexcept;
    void DropMeasureCache() const noexcept;
    mutable std::unique_ptr<MeasureCache, MeasureCacheDeleter> _measureCache;
    uint64_t _measureRevision          = 0u;
    bool _intrinsicLayoutEnabled       = false;
    bool _intrinsicLayoutPending       = false;
    bool _intrinsicAllocationRetryUsed = false;
    bool _contentPreparationEnabled    = false;
    enum class ContentPreparationState : uint8_t
    {
        Ready,
        Pending,
        Failed,
        Waiting // W10.2: PrepareContent waits for a work item; its completion requests the next preparation.
    };
    static_assert(sizeof(ContentPreparationState) == sizeof(bool) && alignof(ContentPreparationState) == alignof(bool));
    mutable ContentPreparationState _contentPreparationState = ContentPreparationState::Ready;
    bool _visualPreparationEnabled                           = false;
    mutable bool _visualPreparationPending                   = false;
    // kHitTestCounted: _host counts this control as unreported (its hit testing the host cannot see).
    static constexpr uint8_t kHitTestCounted = 1u;
    uint8_t _hitTestReporting                = 0u;
    friend struct PaintExtentAccess;
    friend struct LayoutScopeAccess;
    friend struct MotionScheduleAccess;
    friend struct RenderEffectsAccess;
    [[nodiscard]] bool IsHitTestReported() const noexcept;
    // A plain Label (no mnemonic, no typography override, exactly class Label) has no visual preparation; anything else
    // derived from Label keeps it. Called when a mnemonic or override changes and when the control attaches.
    void RefreshLabelVisualPreparation() noexcept;
};
#pragma warning(pop)

[[nodiscard]] inline HRESULT MeasureControl(const Control& control,
                                            const MeasureContext& context,
                                            const LayoutConstraints& constraints,
                                            DesiredSize& result) noexcept
{
    return control.Measure(context, constraints, result);
}

namespace Detail
{
// Library-internal, not API: the library control class an object is or derives from (Control::_accessibilityKind), which UI
// Automation reads in place of type tests. A class's family is contiguous: Button covers Button to RadioButton, Toggle covers
// Toggle and Checkbox. Other means no class UI Automation tells apart.
enum class AccessibilityControlKind : uint8_t
{
    Other,
    Label,
    Button,
    Toggle,
    Checkbox,
    RadioButton,
    RadioButtons,
    ProgressBar,
    PageIndicator,
    ThroughputGraph,
    Slider,
    TabControl,
    ColorSwatch,
    RichTextEditor,
    TextField,
    ComboBox,
    ScrollPanel,
    Tree,
    Grid,
    Splitter,
    Expander,
};
// A storage-free member of a library control class whose constructor is defaulted or defined elsewhere, which records that
// class's kind when the object is built (after its bases, so a derived class's kind wins).
struct AccessibilityKindTag final
{
    AccessibilityKindTag(Control& owner, AccessibilityControlKind kind) noexcept;
};
} // namespace Detail

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Panel : public Control
{
public:
    Panel() = default;

    template <typename TControl, typename... TArgs> TControl* AddChild(TArgs&&... args)
    {
        const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
        auto child                             = std::make_unique<TControl>(std::forward<TArgs>(args)...);
        auto* raw                              = child.get();
        if (ownerLifetime.expired())
        {
            return nullptr;
        }
        const std::weak_ptr<int> childLifetime = GetControlLifetimeToken(*raw);
        raw->SetParent(this);
        if (ownerLifetime.expired())
        {
            if (childLifetime.expired())
            {
                static_cast<void>(child.release());
                return nullptr;
            }

            static_cast<Control*>(raw)->_parent = nullptr;
            static_cast<Control*>(raw)->PropagateHost(nullptr);
            if (childLifetime.expired())
            {
                static_cast<void>(child.release());
            }
            return nullptr;
        }
        if (childLifetime.expired())
        {
            static_cast<void>(child.release());
            return nullptr;
        }
        _children.push_back(std::move(child));
        InvalidateMeasure();
        return ownerLifetime.expired() || childLifetime.expired() ? nullptr : raw;
    }

    virtual void ClearChildren() noexcept;
    // Transfer ownership through this API. It leaves a null slot, detaches the child and retains inherited settings.
    // Returns empty if an interaction callback moves the owner to another host or restores branch focus/capture.
    [[nodiscard]] virtual std::unique_ptr<Control> TakeChild(size_t index) noexcept;
    // Removes the empty slots TakeChild left, keeping the children's order, and returns how many it removed. Indices
    // after a removed slot shift down, so call it where no index is held: not from a callback that runs while this
    // panel walks its children (a child's input handler, layout or paint).
    virtual size_t CompactChildren() noexcept;
    [[nodiscard]] size_t DebugChildCount() const noexcept
    {
        return _children.size();
    }
    // Legacy owning access retained for source compatibility. Prefer TakeChild; arbitrary slot rearrangement is unsupported.
    // TabControl pages must use TakeTab/TakeChild so page metadata remains coherent.
    [[nodiscard]] std::span<std::unique_ptr<Control>> GetChildren() noexcept;
    [[nodiscard]] std::span<const std::unique_ptr<Control>> GetChildren() const noexcept;
    [[nodiscard]] size_t GetLogicalChildCount() const noexcept override;
    [[nodiscard]] Control* GetLogicalChild(size_t index) noexcept override;
    [[nodiscard]] const Control* GetLogicalChild(size_t index) const noexcept override;

    void Paint(ControlHost& host) const override;
    void PaintOverlay(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

protected:
    void NotifyChildTreeChanged() noexcept;
    static void DetachChildPreservingInheritance(Control& child) noexcept;
    // Capture cancellation runs while the subtree is attached and may refuse extraction through a newer focus or capture.
    // The committed notification runs after the subtree leaves the host, so hover callbacks cannot restore its focus.
    // Either callback may retire this panel or the subtree; the ancestor walk checks lifetimes after each callback.
    virtual void OnDescendantDetaching(Control& subtree) noexcept;
    virtual void OnDescendantDetached(Control& subtree) noexcept;
    enum class DescendantDetachPhase
    {
        Detaching,
        Detached
    };
    void NotifyContainersOfDetaching(Control& subtree, DescendantDetachPhase phase = DescendantDetachPhase::Detaching) noexcept;
    [[nodiscard]] Control* HitTest(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTest(D2D1_POINT_2F point) const override;
    [[nodiscard]] Control* HitTestOverlay(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTestOverlay(D2D1_POINT_2F point) const override;
    void PropagateHost(ControlHost* host) noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHidden() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    [[nodiscard]] std::vector<std::unique_ptr<Control>>& AccessChildren() noexcept;
    [[nodiscard]] const std::vector<std::unique_ptr<Control>>& AccessChildren() const noexcept;

private:
    std::vector<std::unique_ptr<Control>> _children;
    // The painted extent of this panel and its visible descendants (W4.10, DxUi.RetainedCaches.cpp), in this panel's
    // coordinates; valid while the host's paint topology revision matches. Unbounded when any of them is undeclared or
    // unbounded. A ScrollPanel's own extent stands for its content, which its Paint clips.
    struct PaintExtent final
    {
        D2D1_RECT_F rect  = D2D1::RectF();
        uint32_t topology = 0u;
        bool valid        = false;
        bool unbounded    = false;
        bool overlay      = false; // the subtree holds overlay content (a PopupLayer), drawn through no ScrollPanel viewport
        bool effects      = false; // a descendant holds render effects (W5.3): its hits may lie outside this panel's bounds
    };
    mutable PaintExtent _paintExtent;
    friend struct PaintExtentAccess;
};
#pragma warning(pop)

namespace Detail
{
// W5.6: a PageHost's transition snapshots, motions and connected flight (src/Controls/DxUi.PageTransition.cpp).
struct PageTransitionState;
struct PageTransitionStateDeleter final
{
    void operator()(PageTransitionState* state) const noexcept;
};
} // namespace Detail

class PageHost final : public Control
{
public:
    PageHost()                           = default;
    PageHost(const PageHost&)            = delete;
    PageHost(PageHost&&)                 = delete;
    PageHost& operator=(const PageHost&) = delete;
    PageHost& operator=(PageHost&&)      = delete;

    void SetPage(std::unique_ptr<Control> page, std::wstring connectedAnimationKey = {});
    [[nodiscard]] Control* GetPage() noexcept;
    [[nodiscard]] const Control* GetPage() const noexcept;
    [[nodiscard]] bool HasActiveTransition() const noexcept;

    void Paint(ControlHost& host) const override;
    void PaintOverlay(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    [[nodiscard]] size_t GetLogicalChildCount() const noexcept override;
    [[nodiscard]] Control* GetLogicalChild(size_t index) noexcept override;
    [[nodiscard]] const Control* GetLogicalChild(size_t index) const noexcept override;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] PageHostDebugState DebugGetTransitionState(uint64_t nowTickMs) const noexcept;
    void DebugFreezeTransitionProgress(float linearProgress) noexcept;
    void DebugUnfreezeTransitionProgress() noexcept;
#endif

protected:
    [[nodiscard]] Control* HitTest(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTest(D2D1_POINT_2F point) const override;
    [[nodiscard]] Control* HitTestOverlay(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTestOverlay(D2D1_POINT_2F point) const override;
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHidden() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;

private:
    friend class ControlHost;

    void SyncChildBounds() noexcept;
    // Puts every control of the pages it holds on its own host, after a page change that was refused while one was being detached.
    void AttachPagesWhole() noexcept;
    [[nodiscard]] bool FinishTransition() noexcept;
    // W5.4 slice two: whether a transition runs, and its end, are kept with its motions in the motion core
    // (src/Controls/DxUi.PageTransition.cpp), which owns its start, progress and frozen diagnostics progress.
    void DeactivateTransition() noexcept;
    [[nodiscard]] PageHostDebugState ResolveDebugState(const ThemePalette& theme, uint64_t nowTickMs) const noexcept;
    // W5.6 (src/Controls/DxUi.PageTransition.cpp): the motions of a transition that starts now, the frame drawn from them, the
    // snapshots it draws from and the end of a transition that can no longer be drawn from them (size, DPI, device, detach).
    void StartTransitionMotion(ControlHost& host, const Control* source, const Control* target, bool retarget, bool replaceIncoming);
    void PaintTransition(ControlHost& host) const;
    void PaintTransitionOverlay(ControlHost& host) const;
    [[nodiscard]] bool AdvanceTransitionMotion(ControlHost& host, uint64_t nowTickMs) noexcept;
    void ReleaseTransitionSnapshots() noexcept;
    void RequestTransitionLanding() noexcept;
    [[nodiscard]] bool TransitionPainted() const noexcept;
    // Detaches and frees the page a retarget kept for its composite (false when a callback retired the PageHost).
    [[nodiscard]] bool ReleaseRetiredPage() noexcept;
    [[nodiscard]] bool RetiredPageReleasable() const noexcept;
    // Exchanges the host's device context and paint-clip flag with `context` and `clipBounded` (a snapshot renders on its own
    // context, under no clip of the frame) and back.
    static void SwapHostPaintContext(ControlHost& host, wil::com_ptr_nothrow<ID2D1DeviceContext>& context, bool& clipBounded) noexcept;

    static constexpr float kIncomingOffsetXDip = 24.0f;
    static constexpr float kOutgoingOffsetXDip = -12.0f;

    std::unique_ptr<Control> _currentPage;
    std::unique_ptr<Control> _outgoingPage;
    // W5.6: a retarget's previous outgoing page that was painted live, kept (attached, neither ticked nor hit) until the
    // composite of what the interrupted transition showed is made from it, then detached outside paint.
    std::unique_ptr<Control> _retiredPage;
    friend struct RetainedCacheAccess;
    friend struct PageTransitionAccess;
    bool _childBoundsPending = false;
    std::unique_ptr<Detail::PageTransitionState, Detail::PageTransitionStateDeleter> _transitionState;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class CardPanel : public Panel
{
public:
    CardPanel() = default;

    void SetCornerRadius(float cornerRadiusDip) noexcept;
    [[nodiscard]] float GetCornerRadius() const noexcept;

    void Paint(ControlHost& host) const override;

private:
    float _cornerRadiusDip = 4.0f; // 4 DIP inline card, 8 DIP overlay card
};
#pragma warning(pop)

struct LabelTypography final
{
    float fontSizeDip             = 13.0f;
    DWRITE_FONT_WEIGHT fontWeight = DWRITE_FONT_WEIGHT_NORMAL;
    // Total added spacing per character in DIPs; normalized to 1/64 DIP before
    // layout and paint. The host distributes this total across leading/trailing.
    float characterSpacingDip                                                       = 0.0f;
    friend bool operator==(const LabelTypography&, const LabelTypography&) noexcept = default;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Label : public Control
{
public:
    explicit Label(std::wstring text = {});

    void SetText(std::wstring text);
    [[nodiscard]] std::wstring_view GetText() const noexcept;
    [[nodiscard]] Control* GetMnemonicTarget() const noexcept;
    void SetFontRole(FontRole fontRole) noexcept;
    void SetAlignment(DWRITE_TEXT_ALIGNMENT alignment) noexcept;
    void SetMultiline(bool multiline) noexcept;
    void SetTextColor(std::optional<D2D1_COLOR_F> color) noexcept;
    // Nullopt restores role defaults; invalid values leave the current override unchanged.
    HRESULT SetTypographyOverride(std::optional<LabelTypography> typography) noexcept;
    [[nodiscard]] std::optional<LabelTypography> GetTypographyOverride() const noexcept;
    void SetMnemonicTarget(Control* target) noexcept;

    void Paint(ControlHost& host) const override;
    Control* HitTest(D2D1_POINT_2F point) override;
    const Control* HitTest(D2D1_POINT_2F point) const override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;
    void PrepareVisualContent(ControlHost& host) noexcept override;
    void CancelVisualContentPreparation() noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;

private:
    friend struct RetainedResourceAccess;
    void InvalidateTypographyPreparation() noexcept;
    std::wstring _text;
    FontRole _fontRole               = FontRole::Body;
    DWRITE_TEXT_ALIGNMENT _alignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    bool _multiline                  = false;
    std::optional<D2D1_COLOR_F> _textColor;
    std::optional<LabelTypography> _typographyOverride;
    friend struct RetainedCacheAccess;
    mutable wil::com_ptr<IDWriteTextLayout> _typographyLayout;
    mutable D2D1_SIZE_F _typographyLayoutSize{};
    mutable uint64_t _typographyLayoutGeneration = 0u;
    mutable uint64_t _typographyLayoutRevision   = 0u;
    const ControlHost* _typographyLayoutHost     = nullptr;
    uint64_t _typographyInputRevision{}, _typographyPreparedInputRevision{};
    wchar_t _typographyLayoutMnemonic{};
    Control* _mnemonicTarget = nullptr;
};
#pragma warning(pop)

enum class SeparatorOrientation : uint8_t
{
    Horizontal,
    Vertical,
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Separator final : public Control
{
public:
    Separator() noexcept;
    void SetOrientation(SeparatorOrientation orientation) noexcept;
    [[nodiscard]] SeparatorOrientation GetOrientation() const noexcept;
    void Paint(ControlHost& host) const override;
    Control* HitTest(D2D1_POINT_2F point) override;
    const Control* HitTest(D2D1_POINT_2F point) const override;

private:
    friend class Toolbar;
    SeparatorOrientation _orientation = SeparatorOrientation::Vertical;
    bool _toolbarStyle                = false;
};
#pragma warning(pop)

struct ButtonThemePreview final
{
    std::array<D2D1_COLOR_F, 3> swatches{};
    friend bool operator==(const ButtonThemePreview& left, const ButtonThemePreview& right) noexcept
    {
        for (size_t index = 0u; index < left.swatches.size(); ++index)
        {
            const auto& a = left.swatches[index];
            const auto& b = right.swatches[index];
            if (a.r != b.r || a.g != b.g || a.b != b.b || a.a != b.a)
                return false;
        }
        return true;
    }
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Button : public Control
{
public:
    explicit Button(std::wstring text = {});

    void SetText(std::wstring text);
    [[nodiscard]] std::wstring_view GetText() const noexcept;
    // Opt-in wrapping for Standard button text. The caller measures and supplies sufficient bounds.
    void SetMultiline(bool multiline) noexcept;
    [[nodiscard]] bool IsMultiline() const noexcept;
    // Optional consumer chrome size; null preserves the role default. Finite 6..96 DIP, normalized to 1/64 DIP.
    // Applies to caller content only; built-in drop-down/disclosure chevrons retain their chrome metrics.
    [[nodiscard]] HRESULT SetContentFontSizeDip(std::optional<float> fontSizeDip) noexcept;
    [[nodiscard]] std::optional<float> GetContentFontSizeDip() const noexcept;
    void SetPrimary(bool primary) noexcept;
    [[nodiscard]] bool IsPrimary() const noexcept;
    void SetThemePreview(std::optional<ButtonThemePreview> preview) noexcept;
    [[nodiscard]] std::optional<ButtonThemePreview> GetThemePreview() const noexcept;
    // Optional consumer-owned checked state exposed through UI Automation TogglePattern. Checked non-primary buttons use
    // selection fill/text; clicks invoke the normal command and the consumer changes this value when its state changes.
    void SetToggleState(std::optional<bool> checked) noexcept;
    [[nodiscard]] std::optional<bool> GetToggleState() const noexcept;
    void SetVariant(ButtonVariant variant) noexcept;
    [[nodiscard]] ButtonVariant GetVariant() const noexcept;
    void SetAppearance(ButtonAppearance appearance) noexcept;
    [[nodiscard]] ButtonAppearance GetAppearance() const noexcept;
    // Optional leading Fluent glyph and trailing keyboard hint for text buttons.
    void SetLeadingIcon(std::wstring glyph);
    [[nodiscard]] std::wstring_view GetLeadingIcon() const noexcept;
    void SetShortcutText(std::wstring text);
    [[nodiscard]] std::wstring_view GetShortcutText() const noexcept;
    void SetDisclosureCollapsedDirection(ChevronDirection direction) noexcept;
    void SetDisclosureExpanded(bool expanded) noexcept;
    [[nodiscard]] std::optional<bool> GetDisclosureExpanded() const noexcept;
    void ClearDisclosureState() noexcept;
    void SetOnClick(std::function<void()> onClick);
    void SetOnDropDownClick(std::function<void()> onDropDownClick);
    bool Invoke(ControlHost& host, bool focusSelf);
    void SetPressedVisual(bool pressed) noexcept;
    // Superseded by the library's shared motion probe (W5.4); kept for source compatibility. The hover, focus and chevron
    // progress (0 to 1) as the button's last Tick showed it: the target at rest, the value where the motion started before its
    // first Tick; not the sample at the host's clock that Paint draws. And whether the chevron still moves.
    [[nodiscard]] float DebugGetHoverAnimationProgress() const noexcept;
    [[nodiscard]] float DebugGetFocusAnimationProgress() const noexcept;
    [[nodiscard]] float DebugGetDisclosureAnimationProgress() const noexcept;
    [[nodiscard]] bool DebugIsDisclosureAnimationActive() const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] bool DebugIsPressed() const noexcept;
    [[nodiscard]] uint64_t DebugGetPreparedIconTextLayoutBuildCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetPreparedIconTextLayoutAttemptCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetPreparedIconTextLayoutFactoryLookupCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetPreparedIconTextLayoutPaintCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetShortcutMeasureCount() const noexcept
    {
        return _debugShortcutMeasureCount;
    }
    [[nodiscard]] uint64_t DebugGetHyperlinkMeasureCount() const noexcept
    {
        return _debugHyperlinkMeasureCount;
    }
    [[nodiscard]] float DebugGetPreparedHyperlinkWidthDip() const noexcept
    {
        return _preparedHyperlinkWidthDip;
    }
    void DebugFailNextPreparedIconTextLayoutForTest() noexcept;
    void DebugSetPreparedIconTextLayoutDisabledForTest(bool disabled) noexcept;
#endif

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;
    [[nodiscard]] bool IsPressed() const noexcept;
    void SetPressed(bool pressed) noexcept;
    void PrepareVisualContent(ControlHost& host) noexcept override;
    void CancelVisualContentPreparation() noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnCaptureLost(ControlHost& host) override;
    // Lands the button's motion when it is disabled (W5.4): a derived class that overrides OnEnabledChanged calls
    // Button::OnEnabledChanged, not Control::OnEnabledChanged, or a motion in flight keeps ticking on the disabled control.
    void OnEnabledChanged(bool enabled) noexcept override;
    // The hover and focus progress (0 to 1) at the host's animation clock.
    [[nodiscard]] float ResolveHoverAnimationProgress(const ControlHost& host) const noexcept;
    [[nodiscard]] float ResolveFocusAnimationProgress(const ControlHost& host) const noexcept;

private:
    // Motion (W5.4): the family's animated fields, one progress each, defined in src/Controls/DxUi.ControlMotion.h. Allocated
    // by the first state change that moves on a host and released by the Tick that lands its last field (a control at rest
    // pays the pointer only); _motionRest always holds each field's target (bit per MotionField), which a control without
    // the block shows.
    enum class MotionField : uint8_t
    {
        Hover,
        Focus,
        Press,
        Disclosure,
        Checked,       // the Toggle knob and track; the RadioButton dot and circle; the Checkbox indicator fill (checked or indeterminate)
        Indeterminate, // the Checkbox dash
        Mark,          // the Checkbox check mark (checked and not indeterminate)
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    friend class Toggle;
    friend class Checkbox;
    friend class RadioButton;
    // The field's progress at the host's animation clock (its target without the block).
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    // The field's target: 1 or 0.
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // Moves the field toward `on` (1) or off (0) under its token, routing `affects`: at once with no motion without a host or
    // on a hidden or disabled control.
    void MoveMotion(MotionField field, bool on, Affects affects) noexcept;
    // Whether the checked change in flight is the fade of its colors alone (W5.14): it started under MotionMode::Reduce, on
    // spring.micro in place of spring.control.
    [[nodiscard]] bool CheckedFades() const noexcept;
    // The checked progress a place or a size reads (the Toggle's knob, the RadioButton's dot): its end during such a fade.
    [[nodiscard]] float CheckedPlaceProgress(const ControlHost& host) const noexcept;
    // The field at `on` at once, with no motion and no routing (a state set up, not changed).
    void SnapMotion(MotionField field, bool on) noexcept;
    // The Debug…AnimationProgress readers: the field at its last Tick.
    [[nodiscard]] float DebugMotionProgress(MotionField field) const noexcept;
    // Moves the press field toward the press state (W5.4: the press wash).
    void SyncPressMotion() noexcept;
    // Unseen motion (W3.4): the family's animated fields, for MotionScheduleAccess::State.
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    [[nodiscard]] bool IsDropDownInvocationPoint(D2D1_POINT_2F point) const noexcept;
    [[nodiscard]] bool InvokeDropDown(ControlHost& host);
    [[nodiscard]] IDWriteTextFormat* ResolveContentTextFormat(const ControlHost& host, FontRole role, bool wrap = false) const noexcept;
    friend struct RetainedResourceAccess;
    void RetirePreparedIconTextLayout() noexcept;
    [[nodiscard]] bool HasCurrentPreparedIconTextLayout(const ControlHost& host, const D2D1_RECT_F& bounds, FlowDirection flowDirection) const noexcept;

    static constexpr float _dropDownChevronWidthDip = kButtonDropDownChevronWidthDip;
    static constexpr float _splitDropDownWidthDip   = kButtonSplitDropDownSegmentDip;
    std::wstring _text;
    std::shared_ptr<const std::function<void()>> _onClick;
    std::shared_ptr<const std::function<void()>> _onDropDownClick;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    std::optional<bool> _disclosureExpanded;
    ChevronDirection _disclosureCollapsedDirection = ChevronDirection::Right;
    bool _pressed                                  = false;
    uint8_t _motionRest                            = 0u; // W5.4: bit per MotionField, its target
    bool _pressedDropDown                          = false;
    bool _dropDownOpen                             = false;
    bool _primary                                  = false;
    std::optional<bool> _toggleState;
    std::optional<ButtonThemePreview> _themePreview;
    std::optional<float> _contentFontSizeDip;
    friend struct RetainedCacheAccess;
    wil::com_ptr<IDWriteTextFormat> _preparedIconTextFormat;
    wil::com_ptr<IDWriteTextLayout> _preparedIconTextLayout;
    ControlHost* _preparedIconTextHost   = nullptr;
    uint64_t _preparedIconTextRevision   = 0u;
    uint64_t _preparedIconTextResources  = 0u;
    uint64_t _preparedIconTextTypography = 0u;
    float _preparedIconTextWidthDip      = 0.0f;
    float _preparedIconTextHeightDip     = 0.0f;
    wchar_t _preparedIconText[2]{};
    UINT32 _preparedIconTextLength      = 0u;
    FlowDirection _preparedIconTextFlow = FlowDirection::LeftToRight;
    uint64_t _iconTextInputRevision     = 0u;
    bool _preparedIconTextKeyValid      = false;
    bool _preparedIconTextFailed        = false;
#if DXUI_ENABLE_DIAGNOSTICS
    uint64_t _debugPreparedIconTextLayoutBuildCount         = 0u;
    uint64_t _debugPreparedIconTextLayoutAttemptCount       = 0u;
    uint64_t _debugPreparedIconTextLayoutFactoryLookupCount = 0u;
    mutable uint64_t _debugPreparedIconTextLayoutPaintCount = 0u;
    uint64_t _debugShortcutMeasureCount                     = 0u;
    uint64_t _debugHyperlinkMeasureCount                    = 0u;
    bool _debugFailNextPreparedIconTextLayout               = false;
    bool _debugDisablePreparedIconTextLayout                = false;
#endif
    bool _multiline              = false;
    ButtonVariant _variant       = ButtonVariant::Standard;
    ButtonAppearance _appearance = ButtonAppearance::Filled;
    std::wstring _leadingIcon;
    std::wstring _shortcutText;
    float _preparedShortcutWidthDip          = 0.0f;
    const ControlHost* _preparedShortcutHost = nullptr;
    uint64_t _preparedShortcutResources = 0u, _preparedShortcutTypography = 0u;
    FlowDirection _preparedShortcutFlow = FlowDirection::LeftToRight;
    bool _preparedShortcutValid         = false;
    float _preparedHyperlinkWidthDip{}, _preparedHyperlinkBoundsWidth{}, _preparedHyperlinkBoundsHeight{};
    const ControlHost* _preparedHyperlinkHost{};
    uint64_t _preparedHyperlinkRevision{}, _preparedHyperlinkResources{}, _preparedHyperlinkTypography{};
    FlowDirection _preparedHyperlinkFlow = FlowDirection::LeftToRight;
    bool _preparedHyperlinkValid{};
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Toggle : public Button
{
public:
    explicit Toggle(std::wstring text = {});

    void SetChecked(bool checked) noexcept;
    [[nodiscard]] bool IsChecked() const noexcept;
    void SetStateLabels(std::wstring uncheckedText, std::wstring checkedText);
    [[nodiscard]] std::wstring_view GetActiveStateLabel() const noexcept;
    [[nodiscard]] std::wstring_view GetDisplayedText() const noexcept;
    void SetOnToggled(std::function<void(bool)> onToggled);
    [[nodiscard]] ToggleLayoutMetrics GetLayoutMetrics() const noexcept;

    void Paint(ControlHost& host) const override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;

private:
    void ApplyCheckedState(ControlHost& host, bool checked, bool notify);
    // Moves the checked motion toward the checked state (W5.4); a Checkbox moves its indicator fields instead.
    void SyncCheckedMotion() noexcept;

    std::wstring _uncheckedText;
    std::wstring _checkedText;
    std::shared_ptr<const std::function<void(bool)>> _onToggled;
    bool _checked = false;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Checkbox final : public Toggle
{
public:
    explicit Checkbox(std::wstring text = {});

    void SetIndeterminate(bool indeterminate) noexcept;
    [[nodiscard]] bool IsIndeterminate() const noexcept;

    void Paint(ControlHost& host) const override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;

private:
    // Moves the indicator's fields toward the checked and indeterminate state (W5.4: each field's target is what it draws).
    void SyncIndicatorMotion() noexcept;
    friend class Toggle;

    bool _indeterminate = false;
};
#pragma warning(pop)

class RadioButtons;

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RadioButton final : public Button
{
public:
    explicit RadioButton(std::wstring text = {});

    void SetChecked(bool checked) noexcept;
    [[nodiscard]] bool IsChecked() const noexcept;
    void SetOnSelected(std::function<void()> onSelected);
    void SetGroup(RadioButtons* group) noexcept;

    void Paint(ControlHost& host) const override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    // The circle and its gaps, not a push button's chrome, beside the label.
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;

private:
    friend class RadioButtons;
    void SelectSelf(ControlHost& host);
    // The state alone, for a group that changes several and publishes once; SetChecked also publishes it.
    [[nodiscard]] bool AssignChecked(bool checked) noexcept;

    std::shared_ptr<const std::function<void()>> _onSelected;
    RadioButtons* _group = nullptr;
    std::weak_ptr<int> _groupLifetime;
    bool _checked = false;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RadioButtons final : public Panel
{
public:
    RadioButtons() = default;

    // Null when application code run by the call destroys the group or the item, as Panel::AddChild.
    RadioButton* AddItem(std::wstring text);
    void SetSelectedIndex(int index) noexcept;
    [[nodiscard]] int GetSelectedIndex() const noexcept;
    void SetOnSelectionChanged(std::function<void(int)> onSelectionChanged);
    void SetHeader(std::wstring text);
    // The selected index follows its choice; a selection whose choice was taken out becomes none.
    size_t CompactChildren() noexcept override;

    void Paint(ControlHost& host) const override;

private:
    friend class RadioButton;
    friend struct ControlModelQueryAccess;
    void SelectItem(RadioButton* item);

    std::shared_ptr<const std::function<void(int)>> _onSelectionChanged;
    std::wstring _header;
    int _selectedIndex = -1;
    [[msvc::no_unique_address]] Detail::AccessibilityKindTag _accessibilityKindTag{*this, Detail::AccessibilityControlKind::RadioButtons};
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ProgressBar final : public Control
{
public:
    ProgressBar() = default;

    void SetValue(double value) noexcept;
    [[nodiscard]] double GetValue() const noexcept;
    void SetMinimum(double minimum) noexcept;
    [[nodiscard]] double GetMinimum() const noexcept;
    void SetMaximum(double maximum) noexcept;
    [[nodiscard]] double GetMaximum() const noexcept;
    void SetIndeterminate(bool indeterminate) noexcept;
    [[nodiscard]] bool IsIndeterminate() const noexcept;
    // Freeze indeterminate motion without changing its value, enabled state or semantics.
    void SetAnimationPaused(bool paused) noexcept;
    [[nodiscard]] bool IsAnimationPaused() const noexcept;
    void SetTrackHeightDip(float heightDip) noexcept;
    [[nodiscard]] float GetTrackHeightDip() const noexcept;
    void SetSegmentedValues(double primaryValue, double secondaryValue, D2D1_COLOR_F secondaryColor) noexcept;
    void ClearSegmentedValues() noexcept;
    [[nodiscard]] bool HasSegmentedValues() const noexcept;

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

#if DXUI_ENABLE_DIAGNOSTICS
    // The segment the indeterminate state paints under this theme, in DIPs. Empty (left == right) while off the track.
    [[nodiscard]] D2D1_RECT_F DebugGetIndeterminateSegmentRect(const ThemePalette& theme) const noexcept;
#endif

private:
    double _value                       = 0.0;
    double _minimum                     = 0.0;
    double _maximum                     = 100.0;
    double _primarySegmentValue         = 0.0;
    double _secondarySegmentValue       = 0.0;
    D2D1_COLOR_F _secondarySegmentColor = D2D1::ColorF(D2D1::ColorF::Orange);
    bool _segmented                     = false;
    bool _indeterminate                 = false;
    bool _animationPaused               = false;
    float _trackHeightDip               = 0.0f;
    // Where the indeterminate sweep last stopped (0 to 1); a running sweep shows it plus its loop's phase (W5.4).
    float _sweepPhase = 0.0f;
    // Motion (W5.4): the determinate fill's fraction (spring.control) and the sweep's loop (curve.loop), defined in
    // src/Controls/DxUi.ControlMotion.h. Allocated by the first change that moves on a host; until then, and at rest, the bar
    // shows its value's fraction and _sweepPhase.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    std::unique_ptr<Motion, MotionDeleter> _motion;
    Motion& EnsureMotion() noexcept;
    [[nodiscard]] double GetRestFraction() const noexcept;
    [[nodiscard]] double GetShownFraction() const noexcept;
    [[nodiscard]] float GetShownSweepPhase() const noexcept;
    // Whether the sweep runs: indeterminate, not paused, on a host that animates, enabled, visible and of some size.
    [[nodiscard]] bool ShouldSweep() const noexcept;
    // Starts the sweep's loop when it should run and stops it (keeping its phase) when it should not.
    void SyncSweep() noexcept;
    // Moves the fill to the value's fraction from `from` (the fraction shown before the change) under spring.control.
    void MoveFraction(double from) noexcept;
    void OnEnabledChanged(bool enabled) noexcept override;
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    // Unseen motion (W3.4): what this bar's motion is now, for MotionScheduleAccess::State.
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    [[msvc::no_unique_address]] Detail::AccessibilityKindTag _accessibilityKindTag{*this, Detail::AccessibilityControlKind::ProgressBar};
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class PageIndicator final : public Control
{
public:
    static constexpr uint32_t kMaximumPages      = 16;
    static constexpr float kStripHeightDip       = 20.0f;
    static constexpr float kDotRadiusDip         = 3.0f;
    static constexpr float kSelectedDotRadiusDip = 4.0f;
    static constexpr float kDotGapDip            = 14.0f;

    PageIndicator();

    void SetPageCount(uint32_t count) noexcept;
    [[nodiscard]] uint32_t GetPageCount() const noexcept;
    void SetSelectedIndex(uint32_t index) noexcept;
    [[nodiscard]] uint32_t GetSelectedIndex() const noexcept;
    void SetOnSelected(std::function<void(uint32_t)> onSelected);
    [[nodiscard]] uint32_t HitPageIndex(D2D1_POINT_2F point) const noexcept;
    [[nodiscard]] D2D1_POINT_2F DotCenter(uint32_t index) const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    // The selection position as Paint draws it now, in page units (W5.4: it moves between dots).
    [[nodiscard]] float DebugGetShownSelectionPosition() const noexcept;
#endif

    [[nodiscard]] D2D1_RECT_F GetHitBounds() const noexcept override;
    void Paint(ControlHost& host) const override;
    // Advances the moving selection (W5.4).
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;

protected:
    // More dots than the bounds hold are drawn centred on them, beyond both ends: the reach covers that row.
    [[nodiscard]] PaintOverhang GetPaintOverhang(const ControlHost& host) const noexcept override;
    // Lands the moving selection and focus ring when the indicator is disabled (W5.4).
    void OnEnabledChanged(bool enabled) noexcept override;
    // Fades the focus ring in or out (W5.4).
    void OnFocusChanged(ControlHost& host, bool focused) override;

private:
    friend struct ControlModelQueryAccess;
    void SelectIndex(ControlHost& host, uint32_t index);
    // UI Automation reads the page as a slider's value (see docs/controls.md); a change republishes it.
    void PublishAccessibility() const noexcept;
    // Motion (W5.4): the selection position, in page units (2.0 is page 2; 2.4 is four tenths of the way from page 2 to page
    // 3), moved under spring.spatial, and the focus ring's opacity under spring.micro; defined in DxUi.Controls.cpp. Allocated
    // when the selection or the focus first moves and released once both land; at rest the position is _selectedIndex and the
    // ring shows the focus.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The position Paint draws: the field at the host's animation clock while it moves, else _selectedIndex.
    [[nodiscard]] float GetShownSelectionPosition() const noexcept;
    // Moves the position from `from` toward _selectedIndex; at once with no motion without a host, on a hidden or disabled
    // indicator and under reduced motion.
    void MoveSelectionPosition(float from) noexcept;
    // Lands the position on _selectedIndex and the focus ring at once (a page count change, a disabled indicator) and releases
    // the block.
    void LandSelectionPosition() noexcept;
    // The focus ring's opacity Paint draws: the field at the host's animation clock while it moves, else the focus (and in High
    // Contrast, where it does not fade).
    [[nodiscard]] float GetShownFocusRing(const ControlHost& host) const noexcept;
    // Unseen motion (W3.4): the selection position's settle time, for MotionScheduleAccess::State.
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;

    std::shared_ptr<const std::function<void(uint32_t)>> _onSelected;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    uint32_t _pageCount     = 0;
    uint32_t _selectedIndex = 0;
    uint32_t _pressedIndex  = UINT32_MAX;
    bool _pressed           = false;
};
#pragma warning(pop)

struct ThroughputGraphHueWeight final
{
    float hueDegrees  = -1.0f;
    double weight     = 0.0;
    uint8_t colorSlot = (std::numeric_limits<uint8_t>::max)();
};

struct ThroughputGraphSample final
{
    static constexpr size_t kMaxSamples        = 180u;
    static constexpr size_t kMaxHueWeights     = 16u;
    static constexpr uint8_t kInvalidColorSlot = (std::numeric_limits<uint8_t>::max)();

    double value      = 0.0;
    float hueDegrees  = -1.0f;
    uint8_t colorSlot = kInvalidColorSlot;
    std::array<ThroughputGraphHueWeight, kMaxHueWeights> hueWeights{};
    size_t hueWeightCount = 0u;
};

struct ThroughputGraphBandPaintOptions final
{
    D2D1_COLOR_F baseFillColor{};
    bool rainbowMode    = false;
    bool perStreamBands = false;
    bool highContrast   = false;
    bool dark           = false;
};

struct ThroughputGraphBandPaintMetrics final
{
    size_t sampleCount          = 0u;
    size_t quadCount            = 0u;
    size_t geometryCount        = 0u;
    size_t activeColorSlotCount = 0u;
    uint64_t renderDurationUs   = 0u;
    float fillAlpha             = 0.0f;
    bool bandsActive            = false;
};

// One semantic gate is shared by the retained control and legacy/fallback host:
// Rainbow may color one admitted stream, while ordinary themes require history
// that proves at least two concurrent stream slots. High Contrast always wins.
[[nodiscard]] bool ShouldRenderThroughputGraphBands(bool rainbowMode, bool perStreamBands, bool highContrast, size_t maximumConcurrentColorSlots) noexcept;

// Canonical fixed-slot band painter used by all throughput graph hosts. Stream
// colorSlot values are bounded by ThroughputGraphSample::kMaxHueWeights; one
// internal fallback batch covers samples without stream attribution.
[[nodiscard]] ThroughputGraphBandPaintMetrics PaintThroughputGraphBands(ID2D1RenderTarget* target,
                                                                        const D2D1_RECT_F& bounds,
                                                                        std::span<const ThroughputGraphSample> samples,
                                                                        double displayedLatestValue,
                                                                        double maximum,
                                                                        const ThroughputGraphBandPaintOptions& options) noexcept;

struct ThroughputGraphDebugState final
{
    size_t sampleCount                    = 0u;
    size_t hueBandCount                   = 0u;
    size_t renderedQuadCount              = 0u;
    size_t renderedGeometryCount          = 0u;
    size_t activeColorSlotCount           = 0u;
    bool usesRainbowStroke                = false;
    bool bandsActive                      = false;
    bool transitionActive                 = false;
    bool reducedMotion                    = false;
    bool highContrast                     = false;
    uint64_t bandRenderDurationUs         = 0u;
    float bandFillAlpha                   = 0.0f;
    double displayedLatestValue           = 0.0;
    double targetLatestValue              = 0.0;
    bool currentValueMarkerVisible        = false;
    bool secondarySeriesVisible           = false;
    bool secondarySeriesColorCustomized   = false;
    bool currentValueTrailingLabelVisible = false;
    double displayedCurrentValue          = 0.0;
    double targetCurrentValue             = 0.0;
};

// Canonical rainbow color for throughput samples and any UI that identifies the
// same transfer stream outside the graph.
[[nodiscard]] D2D1_COLOR_F ThroughputGraphColorFromHue(float hueDegrees, bool dark) noexcept;

// Reusable throughput history control. It renders an optional limit marker,
// rainbow sample strokes, and per-stream hue-weight bands while honoring the
// host's reduced-motion and high-contrast palette contracts.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ThroughputGraph final : public Control
{
public:
    ThroughputGraph() = default;

    void SetSamples(std::span<const ThroughputGraphSample> samples);
    void SetSecondarySamples(std::span<const double> samples);
    void SetSecondarySeriesColor(D2D1_COLOR_F color) noexcept;
    void SetLimit(double value) noexcept;
    void SetCurrentValueMarker(double value, std::wstring label, std::wstring trailingLabel = {});
    void SetOverlayText(std::wstring text);
    void SetRainbowMode(bool enabled) noexcept;
    void SetPerStreamBands(bool enabled) noexcept;
    // Kept for source compatibility; it has no effect. The newest value and the marker move under the library's motion token
    // spring.control (W5.4), not over a set duration.
    void SetTransitionDuration(uint64_t durationMs) noexcept;
    [[nodiscard]] ThroughputGraphDebugState GetDebugState() const noexcept;

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

private:
    std::vector<ThroughputGraphSample> _samples;
    std::vector<double> _secondarySamples;
    std::optional<D2D1_COLOR_F> _secondarySeriesColor;
    std::wstring _overlayText;
    std::wstring _currentValueLabel;
    std::wstring _currentValueTrailingLabel;
    double _limit              = 0.0;
    double _targetLatestValue  = 0.0;
    double _targetCurrentValue = 0.0;
    // Motion (W5.4), defined in DxUi.Controls.cpp: the newest sample's value and the current-value marker, each moving to its
    // target (the value itself) under spring.control. Allocated by a change that moves on a host and released once both rest;
    // without it the graph shows its targets.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    std::unique_ptr<Motion, MotionDeleter> _motion;
    // The value painted: the target at rest, the field's sample at the host's clock while it moves.
    [[nodiscard]] double GetShownValue(bool latest) const noexcept;
    // The value at the last Tick, as GetDebugState reports it (the start before any Tick).
    [[nodiscard]] double GetDebugShownValue(bool latest) const noexcept;
    // Moves the latest (true) or current (false) field from `previousTarget` (what the graph showed at rest) to its target.
    void MoveValue(bool latest, double previousTarget, bool land) noexcept;
    void OnEnabledChanged(bool enabled) noexcept override;
    bool _rainbowMode               = false;
    bool _perStreamBands            = false;
    mutable bool _lastReducedMotion = false;
    mutable bool _lastHighContrast  = false;
    mutable ThroughputGraphBandPaintMetrics _lastBandPaintMetrics{};
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    [[msvc::no_unique_address]] Detail::AccessibilityKindTag _accessibilityKindTag{*this, Detail::AccessibilityControlKind::ThroughputGraph};
};
#pragma warning(pop)

enum class SliderOrientation : uint8_t
{
    Horizontal,
    Vertical,
};

enum class SliderChangePhase : uint8_t
{
    Preview,
    Commit,
    Cancel
};
struct SliderChange
{
    SliderChangePhase phase;
    double value;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Slider final : public Control
{
    friend struct HeldPressAccess;

public:
    Slider();

    void SetOrientation(SliderOrientation orientation) noexcept;
    [[nodiscard]] SliderOrientation GetOrientation() const noexcept;
    void SetMinimum(double minimum) noexcept;
    [[nodiscard]] double GetMinimum() const noexcept;
    void SetMaximum(double maximum) noexcept;
    [[nodiscard]] double GetMaximum() const noexcept;
    void SetValue(double value) noexcept;
    // One committed user edit; rejects disabled controls, active pointer gestures and non-finite/out-of-range values.
    bool RequestValue(ControlHost& host, double value) noexcept;
    [[nodiscard]] double GetValue() const noexcept;
    void SetStep(double step) noexcept;
    [[nodiscard]] double GetStep() const noexcept;
    void SetLargeStep(double step) noexcept;
    [[nodiscard]] double GetLargeStep() const noexcept;
    void SetTickMarks(std::vector<double> tickMarks);
    [[nodiscard]] std::span<const double> GetTickMarks() const noexcept;
    void SetOnValueChanged(std::function<void(double)> onValueChanged);
    // Preview during drag; exactly one Commit on release, or Cancel restoring the starting value. Keyboard changes commit.
    void SetOnChange(std::function<void(SliderChange)> onChange);

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnCaptureLost(ControlHost& host) override;
    [[nodiscard]] D2D1_RECT_F GetHitBounds() const noexcept override;

protected:
    // The hovered thumb (20 DIP) and the tick marks are not bounded by the cross size: on a short slider they pass its edges.
    [[nodiscard]] PaintOverhang GetPaintOverhang(const ControlHost& host) const noexcept override;
    // Fades the focus ring in or out (W5.4).
    void OnFocusChanged(ControlHost& host, bool focused) override;

public:
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] D2D1_RECT_F DebugGetTrackRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetInnerThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetHaloRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetFillRect() const noexcept;
    // The thumb's hover and press look (0 to 1), both read from its one thumb field (W5.4) as the slider's last Tick showed it:
    // the target at rest, the value where the motion started before its first Tick. A touch press moves between rest and
    // pressed directly, so its hover follows its press there.
    [[nodiscard]] float DebugGetHoverAnimationProgress() const noexcept;
    [[nodiscard]] float DebugGetPressAnimationProgress() const noexcept;
    // The touch halo, shown while a touch contact drags the slider: its painted rectangle and transition progress.
    [[nodiscard]] D2D1_RECT_F DebugGetTouchHaloRect() const noexcept;
    [[nodiscard]] float DebugGetTouchHaloProgress() const noexcept;
    [[nodiscard]] double DebugGetDisplayedValue() const noexcept;
#endif

private:
    // Motion (W5.4), defined in DxUi.Controls.cpp; each field's target is what the slider shows, so Paint reads one field per
    // quantity and never combines two:
    // - Thumb: the thumb's look as one level, 0 at rest, 1 hovered, 2 pressed (dragged), 3 pressed by a touch contact (the
    //   touch halo at full size), spring.micro; its size, its colors and the halo follow it piecewise.
    // - Position: the thumb's place in the range, 0 to 1, spring.control.
    // - Focus: the focus ring's opacity, 0 or 1, spring.micro (none in High Contrast: the ring shows and leaves at once).
    // Allocated by a change that moves on a host and released once every field is at rest; without it the slider shows its
    // targets: _motionRest (Thumb's level), the value itself and its focus.
    enum class MotionField : uint8_t
    {
        Thumb,
        Position,
        Focus,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The block, allocated with every field at rest on its target (allocation failure is fatal).
    Motion& EnsureMotion() noexcept;
    // A field's target at rest: Thumb's level, the value's place, the focus (1 or 0).
    [[nodiscard]] float MotionRest(MotionField field) const noexcept;
    // A field's value at the host's animation clock (its target at rest or without a host).
    [[nodiscard]] float MotionValueOf(MotionField field) const noexcept;
    // A field's value at its last Tick, as the Debug… readers report it (the start before any Tick), as Button's do.
    [[nodiscard]] float DebugMotionValueOf(MotionField field) const noexcept;
    // The Thumb level the thumb's diameter and the touch halo's size are drawn at: its target where the motion
    // policy refuses movements (under MotionMode::Reduce only the colors of the level fade, W5.14), else its value.
    [[nodiscard]] float ThumbSizeLevel() const noexcept;
    // Moves the Thumb field to the level `target`, or the Focus field to 1 or 0, under spring.micro: at once with no motion
    // without a host, before the first paint on it, on a hidden or disabled slider, under MotionMode::Remove, and in High
    // Contrast for focus and, under MotionMode::Reduce, for the thumb.
    void MoveMotion(MotionField field, float target) noexcept;
    // Every field on the slider's state at once (a cancelled or disabled slider); its next tick releases the block.
    void SnapMotion() noexcept;
    // A block whose fields all rest asks for one tick, which frees it (a block is freed only in Tick, W5.4 review A, M-A1).
    void ReleaseMotionAtNextTick() noexcept;

    [[nodiscard]] double ClampValue(double value) const noexcept;
    [[nodiscard]] double GetRestNormalizedValue() const noexcept;
    [[nodiscard]] double GetDisplayedNormalizedValue() const noexcept;
    [[nodiscard]] bool IsSameValueTarget(double clamped) const noexcept;
    void SetValueInternal(ControlHost* host, double value, bool notifyChanged, bool animatePosition) noexcept;
    void SnapDisplayedValue() noexcept;
    void PublishRangeState() noexcept;
    void SyncInteractionVisuals(ControlHost& host) noexcept;
    [[nodiscard]] D2D1_POINT_2F GetThumbCenter() const noexcept;
    [[nodiscard]] float ResolveInnerThumbDiameter() const noexcept;
    [[nodiscard]] float ResolveHaloDiameter(const D2D1_RECT_F& bounds) const noexcept;
    [[nodiscard]] D2D1_COLOR_F ResolveChromeColor(const ThemePalette& theme) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetTrackRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetInnerThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHaloRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetTouchHaloRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetFillRect() const noexcept;
    // `animate`: the thumb moves to the point under spring.control (a press), else it follows (a drag; W5.4).
    void UpdateValueFromPoint(ControlHost& host, D2D1_POINT_2F point, bool animate = false) noexcept;

    void NotifyChange(SliderChangePhase phase, bool notifyLegacy) noexcept;
    std::shared_ptr<const std::function<void(SliderChange)>> _onChange;
    double _dragInitialValue = 0.0;
    uint64_t _dragEpoch      = 0u;
    std::shared_ptr<const std::function<void(double)>> _onValueChanged;
    std::vector<double> _tickMarks;
    double _minimum                = 0.0;
    double _maximum                = 100.0;
    double _value                  = 0.0;
    double _step                   = 1.0;
    double _largeStep              = 10.0;
    SliderOrientation _orientation = SliderOrientation::Horizontal;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    bool _dragging = false;
    // The drag began with a touch contact, so the touch halo shows until it ends.
    bool _touchDragging              = false;
    uint8_t _motionRest              = 0u; // W5.4: the Thumb field's target level (0 to 3)
    float _dragThumbPointerOffsetDip = 0.0f;
    // Unseen motion (W3.4): its animated fields' settle time, for MotionScheduleAccess::State.
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Toolbar final : public Panel
{
public:
    Toolbar() = default;

    // Null when application code run by the call destroys the toolbar or the button, as Panel::AddChild.
    Button* AddButton(std::wstring tooltip, std::wstring iconGlyph);
    Toggle* AddToggleButton(std::wstring tooltip, std::wstring iconGlyph);
    void AddSeparator();

    void Paint(ControlHost& host) const override;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class MenuBar final : public Control
{
public:
    static constexpr float kDefaultHeightDip = 30.0f;

    using OpenItemCallback     = std::function<void(size_t index, POINT screenPoint, bool keyboardInvocation)>;
    using HoverChangedCallback = std::function<void(std::optional<size_t> hoveredIndex)>;

    MenuBar();

    void SetItems(std::vector<MenuBarItem> items);
    [[nodiscard]] std::span<const MenuBarItem> GetItems() const noexcept;
    void SetOnOpenItem(OpenItemCallback onOpenItem);
    void SetOnHoverChanged(HoverChangedCallback onHoverChanged);
    void SetSelectedIndex(std::optional<size_t> index) noexcept;
    void ClearInteractionState() noexcept;
    void SetRetainSelectedIndexOnFocusLost(bool retain) noexcept;
    [[nodiscard]] std::optional<size_t> GetSelectedIndex() const noexcept;
    [[nodiscard]] std::optional<size_t> GetHoveredIndex() const noexcept;
    [[nodiscard]] std::optional<size_t> GetVisualHighlightIndex() const noexcept;
    [[nodiscard]] size_t GetVisualHighlightCount() const noexcept;
    [[nodiscard]] bool ActivateMnemonic(ControlHost& host, wchar_t mnemonic);
    [[nodiscard]] bool ActivateItem(ControlHost& host, size_t index, bool keyboardInvocation);
    [[nodiscard]] bool ActivateSelected(ControlHost& host, bool keyboardInvocation);
    [[nodiscard]] std::optional<size_t> HitTestPoint(const ControlHost& host, PointDip pointDip) const noexcept;
    [[nodiscard]] bool TryGetItemScreenRect(const ControlHost& host, size_t index, RECT& rectPx) const noexcept;

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnMnemonic(ControlHost& host) override;

protected:
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnCaptureLost(ControlHost& host) override;
    // Nothing keeps moving on a hidden or disabled bar (W5.4): the item highlight lands.
    void OnHidden() noexcept override;
    void OnEnabledChanged(bool enabled) noexcept override;

private:
    struct MenuBarLayoutCache
    {
        bool valid              = false;
        const ControlHost* host = nullptr;
        D2D1_RECT_F bounds{};
        DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        wil::com_ptr<IDWriteTextFormat> textFormat; // held: see SingleLineTextLayoutCache::textFormat
        FontRole fontRole      = FontRole::Body;
        float menuBarHeightDip = 0.0f;
        float insetDip         = 0.0f;
        float itemGapDip       = 0.0f;
        float itemPaddingXDip  = 0.0f;
        float measureHeightDip = 0.0f;
        std::vector<float> itemWidthsDip;
        std::vector<D2D1_RECT_F> itemRects;
    };

    void InvalidateMenuBarLayoutCache() const noexcept;
    [[nodiscard]] const MenuBarLayoutCache& EnsureMenuBarLayoutCache(const ControlHost& host) const noexcept;
    [[nodiscard]] std::optional<size_t> HitTestItem(const ControlHost& host, PointDip pointDip) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetItemRect(const ControlHost& host, size_t index) const noexcept;
    [[nodiscard]] float MeasureItemWidth(const ControlHost& host, const MenuBarItem& item) const noexcept;
    [[nodiscard]] std::optional<size_t> FindMnemonicItem(wchar_t mnemonic) const noexcept;
    void InvalidateIfInteractive(ControlHost& host) noexcept;

    std::vector<MenuBarItem> _items;
    std::shared_ptr<const OpenItemCallback> _onOpenItem;
    std::shared_ptr<const HoverChangedCallback> _onHoverChanged;
    std::optional<size_t> _hoveredIndex;
    std::optional<size_t> _selectedIndex;
    std::optional<size_t> _pressedIndex;
    // The item highlight the last change left (W5.4): the highlighted item (SIZE_MAX: none) and whether it shows pressed. A
    // change moves the highlight from this look to the new one (SyncHighlightMotion).
    size_t _highlightRestIndex           = (std::numeric_limits<size_t>::max)();
    bool _highlightRestPressed           = false;
    bool _retainSelectedIndexOnFocusLost = false;
    // Motion (W5.4): the item highlight under spring.micro, defined in src/Controls/DxUi.Controls.cpp. Allocated by the first
    // change that moves on a host; released once every field rests.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    std::unique_ptr<Motion, MotionDeleter> _motion;
    void SyncHighlightMotion() noexcept;
    void LandHighlightMotion() noexcept;
    mutable MenuBarLayoutCache _menuBarLayoutCache;
    friend struct RetainedCacheAccess;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class TabControl final : public Panel
{
public:
    struct TabItem
    {
        std::wstring title;
        std::wstring tooltipText;
        mutable std::optional<float> measuredTitleWidthDip;
        mutable wil::com_ptr<IDWriteTextFormat> measuredTitleTextFormat;
        mutable DWRITE_READING_DIRECTION measuredTitleReadingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
        bool closable                                                  = false;
        bool visible                                                   = true;
        // The tab's identity for UI Automation, kept through reordering: a tab item element names its tab, not its slot.
        uint64_t id = 0u;
    };

    TabControl();

    template <typename TControl, typename... TArgs> TControl* AddTab(std::wstring title, TArgs&&... args)
    {
        if (! CancelTabReorderDrag(GetHost())) // W5.9: a tab added ends a reorder drag
        {
            return nullptr;
        }
        const std::weak_ptr<int> ownerLifetime = GetLifetimeToken();
        auto* child                            = AddChild<TControl>(std::forward<TArgs>(args)...);
        if (ownerLifetime.expired() || ! child)
        {
            return nullptr;
        }
        const std::weak_ptr<int> pageLifetime = GetControlLifetimeToken(*child);
        _tabs.push_back(TabItem{.title = std::move(title), .id = _nextTabId++});
        InvalidateTabHeaderLayoutCache();
        LandSelectionPosition();
        if (! _selectedIndex.has_value())
        {
            _selectedIndex = _tabs.size() - 1u;
        }
        if (! SyncLayout() || ownerLifetime.expired() || pageLifetime.expired() || ! FindTabIndex(child, pageLifetime))
        {
            return nullptr;
        }
        return child;
    }

    void RemoveTab(size_t index) noexcept;
    [[nodiscard]] std::unique_ptr<Control> TakeTab(size_t index) noexcept;
    [[nodiscard]] std::unique_ptr<Control> TakeChild(size_t index) noexcept override;
    void ClearChildren() noexcept override;
    void SetTabTitle(size_t index, std::wstring title);
    [[nodiscard]] std::wstring_view GetTabTitle(size_t index) const noexcept;
    void SetTabTooltip(size_t index, std::wstring tooltipText);
    [[nodiscard]] std::wstring_view GetTabTooltip(size_t index) const noexcept;
    void SetTabClosable(size_t index, bool closable) noexcept;
    [[nodiscard]] bool IsTabClosable(size_t index) const noexcept;
    void SetTabVisible(size_t index, bool visible) noexcept;
    [[nodiscard]] bool IsTabVisible(size_t index) const noexcept;
    // Lets the user reorder tabs: by a pointer drag, and with Ctrl+Shift+Left and Right, which move the selected tab one
    // visible place (mirrored in right-to-left, no wrap). Each drop or press calls SetOnTabReordered once.
    void SetTabReorderingEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsTabReorderingEnabled() const noexcept;
    [[nodiscard]] size_t GetTabCount() const noexcept;
    [[nodiscard]] size_t GetVisibleTabCount() const noexcept;
    void SetSelectedIndex(std::optional<size_t> index) noexcept;
    [[nodiscard]] std::optional<size_t> GetSelectedIndex() const noexcept;
    [[nodiscard]] Control* GetSelectedPage() noexcept;
    [[nodiscard]] const Control* GetSelectedPage() const noexcept;
    void SetOnSelectionChanged(std::function<void(size_t)> onSelectionChanged);
    void SetOnTabCloseRequested(std::function<bool(size_t)> onTabCloseRequested);
    void SetOnTabClosed(std::function<void(size_t)> onTabClosed);
    // Called once per tab drag, at the drop (W5.9), with the dragged tab's index before the drag and its index after the
    // move; not called when the tab is dropped where it started or the drag is cancelled (Escape, a lost capture, a change of
    // the tabs or of the control). The order, the pages and the selection are already committed when it runs. While reordering
    // is enabled a press on a tab is a drag that has not started: a tab added, removed, hidden, shown, retitled or made closable or not
    // during it ends it; a new tooltip or a selection set by the application does not.
    void SetOnTabReordered(std::function<void(size_t, size_t)> onTabReordered);

    void Paint(ControlHost& host) const override;
    // Advances the moving selection indicator (W5.4), then does what Panel::Tick does.
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;

#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] D2D1_RECT_F DebugGetTabRect(size_t index) const noexcept;
    [[nodiscard]] uint64_t DebugGetHeaderLayoutBuildCount() const noexcept
    {
        return _debugHeaderLayoutBuildCount;
    }
    [[nodiscard]] uint64_t DebugGetHeaderGeometryBuildCount() const noexcept
    {
        return _debugHeaderGeometryBuildCount;
    }
    void DebugFailNextHeaderGeometryForTest() noexcept
    {
        _debugFailNextHeaderGeometry = true;
        RequestVisualContentPreparation();
    }
    [[nodiscard]] D2D1_RECT_F DebugGetCloseButtonRect(size_t index) const noexcept;
    [[nodiscard]] bool DebugIsCloseButtonVisible(size_t index) const noexcept;
    [[nodiscard]] float DebugGetHeaderScrollOffsetDip() const noexcept;
    [[nodiscard]] bool DebugHasOverflowButtons() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetHeaderDividerRect() const noexcept;
    [[nodiscard]] bool DebugHasHeaderDivider() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetBackButtonRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetForwardButtonRect() const noexcept;
    // The selected tab chrome's rectangle as Paint draws it now (W5.4: it moves between tabs); empty with no selection.
    [[nodiscard]] D2D1_RECT_F DebugGetSelectionIndicatorRect() const noexcept;
    // A tab's rectangle as Paint draws it now: its place at rest (DebugGetTabRect) moved by its reorder glide (W5.5) at the
    // host's animation clock, before the paint snaps the move to whole device pixels.
    [[nodiscard]] D2D1_RECT_F DebugGetDrawnTabRect(size_t index) const noexcept;
    // Whether the tab control holds reorder glide state (W5.5): from a reorder drag's start until the drag ends and every tab
    // it moved has landed.
    [[nodiscard]] bool DebugHoldsReorderGlide() const noexcept;
#endif

protected:
    [[nodiscard]] Control* HitTest(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTest(D2D1_POINT_2F point) const override;
    void PrepareVisualContent(ControlHost& host) noexcept override;
    void CancelVisualContentPreparation() noexcept override;
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    // Lands the moving selection indicator and focus ring when the tab control is disabled (W5.4), and ends a reorder drag
    // (W5.9).
    void OnEnabledChanged(bool enabled) noexcept override;
    // Ends a reorder drag (W5.9), then does what Panel::OnHidden does.
    void OnHidden() noexcept override;
    // Fades the focus ring in or out (W5.4).
    void OnFocusChanged(ControlHost& host, bool focused) override;

private:
    enum class HeaderPart : uint8_t
    {
        None,
        BackButton,
        ForwardButton,
        Tab,
        CloseButton,
    };

    struct HeaderHitInfo
    {
        HeaderPart part = HeaderPart::None;
        size_t index    = 0u;
    };

    struct PreparedAttachedGeometry
    {
        D2D1_RECT_F fillRect{};
        D2D1_RECT_F sourceRect{};
        const ControlHost* owner    = nullptr;
        uint64_t resourceGeneration = 0u;
        float dpi                   = 0.f;
        bool valid                  = false;
        wil::com_ptr<ID2D1PathGeometry> fill;
        wil::com_ptr<ID2D1PathGeometry> stroke;
    };
    struct TabHeaderLayoutCache
    {
        bool valid                = false;
        bool needsOverflowButtons = false;
        float viewportLeftDip     = 0.0f;
        float viewportRightDip    = 0.0f;
        float totalTabWidthDip    = 0.0f;
        D2D1_RECT_F backButtonRect{};
        D2D1_RECT_F forwardButtonRect{};
        std::vector<float> tabWidthsDip;
        std::vector<D2D1_RECT_F> tabRects;
    };

    friend struct ControlModelQueryAccess;
    // route false leaves the repaint and the accessibility publication to the caller (a setter's Control::Assign).
    [[nodiscard]] bool SyncLayout(bool route = true) noexcept;
    [[nodiscard]] bool UpdateVisiblePageBounds() noexcept;
    [[nodiscard]] std::optional<size_t> FindTabIndex(const Control* page, const std::weak_ptr<int>& pageLifetime) const noexcept;
    [[nodiscard]] bool RemoveTabByIdentity(Control* page,
                                           const std::weak_ptr<int>& pageLifetime,
                                           size_t& removedIndex,
                                           std::unique_ptr<Control>* takenPage = nullptr) noexcept;
    void EnsureSelectedTabVisible() noexcept;
    void InvalidateTabHeaderLayoutCache() const noexcept;
    void InvalidateTabTitleMeasurements() const noexcept;
    [[nodiscard]] const TabHeaderLayoutCache& EnsureTabHeaderLayoutCache() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHeaderRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetContentRect() const noexcept;
    [[nodiscard]] bool NeedsOverflowButtons() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHeaderDividerRect() const noexcept;
    [[nodiscard]] bool HasHeaderDividerPaintSegment() const noexcept;
    [[nodiscard]] float GetHeaderViewportLeft() const noexcept;
    [[nodiscard]] float GetHeaderViewportRight() const noexcept;
    [[nodiscard]] float MeasureTabTitleWidthDip(size_t index, const ControlHost& host) const noexcept;
    [[nodiscard]] float MeasureTabWidthDip(size_t index) const noexcept;
    [[nodiscard]] float GetTotalTabWidthDip() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetBackButtonRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetForwardButtonRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetTabRect(size_t index) const noexcept;
    // W5.9: tab `index` at rest as the strip shows it while tab `dragged` is in slot `target` (no drag: the cached rectangle).
    [[nodiscard]] D2D1_RECT_F GetTabRectForSlot(size_t index, std::optional<size_t> dragged, size_t target) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetCloseButtonRect(size_t index) const noexcept;
    [[nodiscard]] bool IsCloseButtonVisible(size_t index) const noexcept;
    [[nodiscard]] HeaderHitInfo HitTestHeader(D2D1_POINT_2F point) const noexcept;
    void ScrollHeaderBy(float deltaDip) noexcept;
    // False when the focus or selection callbacks destroyed this control, which its caller then leaves alone.
    [[nodiscard]] bool SelectTab(ControlHost& host, size_t index, bool focusSelf) noexcept;
    void CloseTab(ControlHost& host, size_t index) noexcept;
    void ReorderTab(size_t fromIndex, size_t toIndex) noexcept;
    void UpdateDragReorder(ControlHost& host, D2D1_POINT_2F point) noexcept;
    // W5.9: the drop of a reorder drag: one ReorderTab, one SyncLayout and one onTabReordered(fromIndex, final index).
    // A move by key is the same drop with `byKey`: its tabs glide from their places, where a drag's already stand in theirs, or
    // land at once when the strip scrolls to show the moved tab.
    void DropDraggedTab(ControlHost& host, size_t fromIndex, size_t toIndex, bool byKey) noexcept;
    // Ctrl+Shift+Left or Right: the selected tab to the place of the nearest visible tab after (`later`) or before it.
    void MoveSelectedTabByKey(ControlHost& host, bool later) noexcept;
    // After a move by key: a hovered place is the tab now under the resting mouse, or keeps its index when the host knows none.
    void ResolveHoverAfterMove(const ControlHost& host) noexcept;
    // Sizes the glide and takes each resting tab's place, before a move by key changes the model.
    void HoldReorderGlidePlaces() noexcept;
    // Tab `index` as drawn: its place at rest moved by its glide (in whole device pixels when `pixelScale`).
    [[nodiscard]] D2D1_RECT_F GetDrawnTabRect(size_t index, float pixelScale) const noexcept;
    // Whether a tab of the strip glides now.
    [[nodiscard]] bool IsReorderGlideInFlight() const noexcept;
    // W5.9: repaints the header strip alone (with its attach fill and focus-ring reach), declared, never the page.
    void InvalidateHeaderBand(ControlHost& host) const noexcept;
    // W5.9: the auto-scroll of a reorder drag whose pointer rests at `x`: the signed change of the header scroll offset per
    // second (0 outside the edge zones or when the strip does not overflow).
    [[nodiscard]] float GetDragAutoScrollSpeed(float x) const noexcept;
    // W5.9: one auto-scroll step of a reorder drag on the animation clock; true while it goes on.
    [[nodiscard]] bool TickDragAutoScroll(ControlHost& host, uint64_t nowTickMs) noexcept;
    // The reorder glide (W5.5; defined in DxUi.Controls.cpp, held in the motion block): each tab a drag's slot passes glides
    // from where the strip drew it to its place at rest under spring.spatial. Drawn only: hit testing, the slot arithmetic and
    // UI Automation read the places at rest.
    // Sized to the tabs at a reorder drag's start (the one allocation of a drag), so no later move or frame allocates.
    void ReserveReorderGlide() noexcept;
    // Glides every visible tab but the dragged one from its place at rest with `dragged` in slot `fromTarget` to its place with
    // `toDragged` in slot `toTarget` (no `toDragged`: the order of the model, a cancelled drag); the dragged tab goes at once.
    // `held`: a resting tab starts from the place its field holds (a move by key), not from its place with `dragged` in `fromTarget`.
    void GlideReorderedTabs(std::optional<size_t> dragged, size_t fromTarget, std::optional<size_t> toDragged, size_t toTarget, bool held = false) noexcept;
    // Lands every tab at its place at rest at once and drops the glide state: a change of the tabs, the control or the DPI.
    void LandReorderGlide() noexcept;
    // After a drag ended: drops the glide state when no tab moves, and asks the tick that releases the motion block.
    void EndReorderGlideDrag() noexcept;
    // The drawn offset of tab `index` from its place at rest, in DIPs along the strip (0 at rest).
    [[nodiscard]] float GetReorderGlideOffsetDip(size_t index) const noexcept;
    // One glide frame on the animation clock: repaints the header band, lands what has arrived; true while a tab moves.
    [[nodiscard]] bool TickReorderGlide(ControlHost& host, uint64_t nowTickMs) noexcept;
    // The dragged tab's picture (defined in DxUi.Controls.cpp): an opaque copy of the tab as the strip draws it, with the popup
    // shadow in the same bitmap. It is held in the motion block from the drag's start to its end, and after a drop or a cancel
    // until it has travelled to the tab's slot; the strip draws a gap at that slot and the picture above everything, in the
    // strip's row, its place following the pointer.
    struct LiftedTab;
    // A drag that starts: holds the state; the picture is made by the first MoveLiftedTab.
    void LiftDraggedTab(ControlHost& host) noexcept;
    // A drag holds no picture and one can be made now: the strip can be seen, and the dragged tab is the selected one.
    [[nodiscard]] bool CanMakeLiftedPicture(const ControlHost& host) const noexcept;
    // Makes the picture when there is none (the start, or after its device, its scale, the theme or the window's hide released it).
    void CaptureLiftedTab(ControlHost& host) noexcept;
    // Puts the picture under the pointer, the grab point kept, inside the strip's viewport; true when it is drawn elsewhere.
    [[nodiscard]] bool MoveLiftedTab(ControlHost& host) noexcept;
    // Releases the picture and its state, never the motion block (the next Tick does); true when there was one. Asks nothing.
    bool ReleaseLiftedTab() noexcept;
    // The picture Paint draws, or null: none, or its tab is gone, hidden or not the selected one.
    [[nodiscard]] const LiftedTab* GetShownLiftedTab() const noexcept;
    // The same picture, when it was made for the device, the scale and the theme the host draws with now.
    [[nodiscard]] const LiftedTab* GetDrawableLiftedTab(const ControlHost& host) const noexcept;
    // The drag has ended by a drop, Escape, a lost capture or reordering turned off, and the strip shows the final order: the
    // picture goes to its tab's slot under spring.spatial, drawn only, or is released at once (reduced motion, a strip that is
    // not shown, no picture, or one at the slot already). Asks its frames last; true while there was a picture.
    bool TravelLiftedTab() noexcept;
    // Whether the picture travels now: no drag holds it.
    [[nodiscard]] bool IsLiftedTabTravelling() const noexcept;
    // How far from where it was made the picture is drawn, on whole device pixels (as a gliding tab is).
    [[nodiscard]] float GetLiftedOffsetDip(const LiftedTab& lifted, float pixelScale) const noexcept;
    // Makes a picture again that was released during the drag, with no further tick; one frame of a travel, whose last releases
    // the picture. Asks its repaint, then a travel's next frame, last; true while a travel goes on.
    [[nodiscard]] bool TickLiftedTab(ControlHost& host, uint64_t nowTickMs) noexcept;
    // What the picture holds; a tab's title and close button, at its slot.
    void PaintLiftedTabPicture(ControlHost& host, size_t index) const;
    void PaintTabHeaderContent(ControlHost& host, size_t index) const;
    void PaintHeaderDivider(ControlHost& host) const noexcept;
    // Motion (W5.4): the selection position, in tab units (2.0 is tab 2; 2.4 is four tenths of the way from tab 2 to tab 3),
    // moved under spring.spatial, and the focus ring's opacity under spring.micro; defined in DxUi.Controls.cpp. Allocated
    // when the selection or the focus first moves and released once both land; at rest the position is _selectedIndex. The
    // page under the tabs switches at once.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The position Paint draws: the field at the host's animation clock while it moves, else _selectedIndex (none without a
    // selection).
    [[nodiscard]] std::optional<float> GetShownSelectionPosition() const noexcept;
    // The selected tab chrome's rectangle at `position`: the interpolation of the visible tabs on either side of it, each where
    // it is drawn (GetDrawnTabRect).
    [[nodiscard]] D2D1_RECT_F GetSelectionIndicatorRect(float position, float pixelScale) const noexcept;
    // Moves the position from `from` toward _selectedIndex; at once with no motion without a host, on a hidden or disabled
    // tab control, under reduced motion, and from or to no selection.
    void MoveSelectionPosition(std::optional<float> from) noexcept;
    // Lands the position on _selectedIndex and the focus ring at once and releases the block: a structural change (tabs added, removed,
    // reordered, shown, hidden, retitled or resized; the control resized), a disabled tab control.
    void LandSelectionPosition() noexcept;
    // The focus ring's opacity Paint draws (W5.4, spring.micro, in the same block): the field at the host's animation clock
    // while it moves, else the focus (and in High Contrast, where it does not fade).
    [[nodiscard]] float GetShownFocusRing(const ControlHost& host) const noexcept;
    // Unseen motion (W3.4): the selection position's settle time, for MotionScheduleAccess::State.
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    friend struct PageTransitionAccess; // W10.1: a native window's unseen release lands the page change's fade
    // The page change (W5.4): the page area cross-fades under curve.page (curve.fade under Reduce), from a picture of the page that leaves (made by the
    // PageHost's one snapshot mechanism, in the motion block) to the page that arrives, painted live. PreparePageChange runs
    // before the selection changes, while the page that leaves is still shown, and makes the picture; FinishPageChange runs
    // after it and starts the fade or lands it. A second change under a fade pictures what the fade shows (as the PageHost's
    // retarget composite does). Defined in DxUi.Controls.cpp.
    enum class PageChange : uint8_t
    {
        None,  // no page area changes: no page before or after, no host, no content area
        Lands, // at once, no picture held: the Remove form of reduced motion, before the first paint, hidden, unseen, over the budget, no picture
        Fades,
    };
    [[nodiscard]] PageChange PreparePageChange(std::optional<size_t> index) noexcept;
    void FinishPageChange(PageChange change) noexcept;
    // Lands a page fade at once and releases its picture and device context; true when one was shown. Routes nothing.
    bool LandPageFade() noexcept;
    // Paints the page area of a fade (the picture, then the page under a layer); false at rest, which Panel::Paint paints.
    [[nodiscard]] bool PaintPageFade(ControlHost& host) const;

    void CancelPointerGesture(ControlHost* host = nullptr) noexcept;
    // W5.9: ends a reorder drag with the order unchanged and no callback, and repaints the strip in the model's order;
    // nothing without a reorder drag. W5.5: the passed tabs glide back with `glideBack` (Escape, a lost capture, reordering
    // turned off); otherwise every tab lands at once, also after a drag that ended (a change of the tabs or of the control).
    // False when the application destroyed this control there (a window is told that its capture went; a request of an embedded
    // host): the caller then leaves it alone. It may also have changed the tabs: a caller reads them again.
    [[nodiscard]] bool CancelTabReorderDrag(ControlHost* host, bool glideBack = false) noexcept;

    struct HeaderGesture
    {
        enum class Kind : uint8_t
        {
            None,
            CloseButtonPress,
            TabPress,
            TabReorderDrag,
        };

        // The pressed tab's identity (TabItem::id, its low 32 bits; 0 without a gesture): a release acts on that tab, wherever
        // the application moved it meanwhile, or on nothing.
        uint32_t tabId = 0u;
        // Its index at the press; for a reorder drag its index in the model, which keeps its order until the drop (W5.9): every
        // change of the tabs ends the drag. 32-bit values keep the gesture, and the control, at their size before W5.9.
        uint32_t index = 0u;
        // The pointer's x at the press, from which the 6 DIP threshold is measured; once a reorder drag is active, the pointer's
        // last x, from which the auto-scroll and its slot are computed between moves.
        float pressX = 0.0f;
        // A reorder drag (W5.9): the pointer's x minus the tab's left edge at the press, and the index the tab lands at if
        // dropped now (its target slot; `index` while it has not moved). Paint and hit testing show the tabs in that order.
        float grabOffsetDip  = 0.0f;
        uint32_t targetIndex = 0u;
        // The animation clock (low 32 bits) of the last auto-scroll tick of a reorder drag resting near the strip's edge.
        std::optional<uint32_t> autoScrollTickMs;
        Kind kind          = Kind::None;
        bool reorderActive = false;

        [[nodiscard]] bool IsActive() const noexcept
        {
            return kind != Kind::None;
        }

        void Reset() noexcept
        {
            tabId         = 0u;
            index         = 0u;
            pressX        = 0.0f;
            grabOffsetDip = 0.0f;
            targetIndex   = 0u;
            autoScrollTickMs.reset();
            kind          = Kind::None;
            reorderActive = false;
        }
    };
    // Whether tab `index` is the one the held gesture pressed.
    [[nodiscard]] bool IsPressedTab(size_t index) const noexcept
    {
        return _headerGesture.IsActive() && index < _tabs.size() && static_cast<uint32_t>(_tabs[index].id) == _headerGesture.tabId;
    }
    // W5.9: a reorder drag past its threshold, whose preview order the strip shows.
    [[nodiscard]] bool IsTabReorderPreviewShown() const noexcept
    {
        return _headerGesture.kind == HeaderGesture::Kind::TabReorderDrag && _headerGesture.reorderActive;
    }

    std::vector<TabItem> _tabs;
    uint64_t _nextTabId = 1u;
    std::shared_ptr<const std::function<void(size_t)>> _onSelectionChanged;
    std::shared_ptr<const std::function<bool(size_t)>> _onTabCloseRequested;
    std::shared_ptr<const std::function<void(size_t)>> _onTabClosed;
    std::shared_ptr<const std::function<void(size_t, size_t)>> _onTabReordered;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    std::optional<size_t> _selectedIndex;
    std::optional<size_t> _hoveredTabIndex;
    HeaderGesture _headerGesture;
    float _headerScrollOffsetDip = 0.0f;
    bool _tabReorderingEnabled   = true;
    // W5.4: where the last paint drew the control (its world translation in DIPs; NaN when it was not a translation or there
    // was none yet): the page change's picture is made at that sub-pixel phase, outside any frame.
    mutable D2D1_POINT_2F _paintOrigin{std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::quiet_NaN()};
    friend struct RetainedCacheAccess;
    mutable TabHeaderLayoutCache _tabHeaderLayoutCache;
    PreparedAttachedGeometry _selectedHeaderGeometry;
    PreparedAttachedGeometry _hoveredHeaderGeometry;
#if DXUI_ENABLE_DIAGNOSTICS
    mutable uint64_t _debugHeaderLayoutBuildCount = 0u;
    uint64_t _debugHeaderGeometryBuildCount       = 0u;
    bool _debugFailNextHeaderGeometry             = false;
#endif
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ColorSwatch final : public Control
{
public:
    explicit ColorSwatch(std::optional<uint32_t> swatchArgb = std::nullopt);

    void SetSwatchValue(std::optional<uint32_t> swatchArgb) noexcept;
    [[nodiscard]] std::optional<uint32_t> GetSwatchValue() const noexcept;
    void SetOnClick(std::function<void()> onClick);

    void Paint(ControlHost& host) const override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

protected:
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    // Lands the swatch's motion when it is disabled (W5.4).
    void OnEnabledChanged(bool enabled) noexcept override;

private:
    // Motion (W5.4): the hover, press and focus (border and ring) progress, one spring.micro field each, defined in
    // src/Controls/DxUi.Controls.cpp. Allocated by the first state change that moves on a host and released by the Tick that
    // lands its last field; _motionRest always holds each field's target (bit per MotionField).
    enum class MotionField : uint8_t
    {
        Hover,
        Press,
        Focus,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The field's progress at the host's animation clock (its target without the block).
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    // The field's target: 1 or 0.
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // Moves the field toward `on` (1) or off (0) under spring.micro: at once with no motion without a host, before the
    // first paint on it, when hidden or disabled, under MotionMode::Remove, and in High Contrast.
    void MoveMotion(MotionField field, bool on) noexcept;
    void SetPressed(bool pressed) noexcept;

    std::optional<uint32_t> _swatchArgb;
    std::shared_ptr<const std::function<void()>> _onClick;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    bool _pressed       = false;
    uint8_t _motionRest = 0u; // W5.4: bit per MotionField, its target
};
#pragma warning(pop)

// Bounded retained preview with shared native/embedded source TSF/IME and UIA
// adapters. Real IME/AT qualification and complete rich Markdown remain separate.
enum class MarkdownRenderingStatus
{
    Disabled,
    Pending,
    Semantic,
    SourceFallback
};
enum class RichTextLinkUnderlinePolicy : uint8_t
{
    Always,
    HoverOrCaret,
};
enum class RichTextTaskTogglePolicy : uint8_t
{
    EditableOnly,
    AlwaysInteractive
};
struct RichTextEditorAppearance
{
    bool drawBorder = true;
    // High contrast always retains its focus indicator. The text caret is independent.
    bool drawFocusIndicator        = true;
    bool blendWithWindowBackground = false;
    bool useAccentLinkColor        = false;
    bool colorizeMarkdownSource    = false;
    bool directSourceInkPreview    = false;
    // Reserve a vertical scrollbar lane, including in right-to-left layout.
    bool showVerticalScrollbar = false;
    bool sourceMonospace       = false;
    bool tableOverflow         = false; // Subtle table minimum widths may overflow horizontally.
    bool sourceWrap            = true;
    bool sourceLineNumbers     = false;
    bool sourceWhitespaceMarks = false;
    bool pasteUrlOnSelection   = false; // Opt in to a single source-preserving link command.
    float zoom                 = 1.0f;  // Font scale, .25..4; source/history are unchanged.
    float tabStopDip           = 0.0f;  // Zero keeps DirectWrite's default; otherwise 1..4096 DIP.
    // Zero preserves host Tab traversal; 1..16 inserts that many spaces in source/code.
    unsigned sourceTabSpaces   = 0u;
    bool sourceTabUsesTabs     = false; // When enabled, insert a tab instead of spaces.
    float maximumTextWidthDip  = 0.0f;
    float paddingDip           = -1.0f; // Negative one inherits the density-specific inset.
    float bodyFontSizeDip      = 0.0f;  // Zero inherits the host's body size.
    float codeFontSizeDip      = 0.0f;  // Zero inherits the body size.
    float lineHeightMultiplier = 0.0f;  // Zero retains native spacing; otherwise font-size relative.
    float headingScaleStep     = 0.15f;
    std::array<float, 6> headingFontSizeDip{};
    std::array<float, 6> headingLineHeightMultiplier{};
    // Explicit size construction lets Debug iterator-proxy allocation fail
    // normally instead of terminating inside the STL's noexcept empty ctor.
    std::wstring bodyFontFamily    = std::wstring(0u, L' '); // Empty inherits the host body family.
    std::wstring codeFontFamily    = std::wstring(0u, L' '); // Empty inherits the host monospace family.
    std::wstring headingFontFamily = std::wstring(0u, L' '); // Empty inherits the body family.
    // Semantic-only minimum gaps; either override credits real blank-source
    // caret lines. Unset paragraph gap is then an 8-DIP minimum. Null/null
    // preserves the existing 8-DIP gap after every semantic box.
    std::optional<float> paragraphSpacingAfterLines; // Finite 0..4 nominal body lines.
    std::optional<float> listItemSpacingDip;         // Finite 0..256 DIP between items.
    bool operator==(const RichTextEditorAppearance&) const noexcept = default;
    std::optional<RichText::SemanticSpacing> semanticSpacing;
    RichText::MarkdownPresentationStyle markdownPresentation = RichText::MarkdownPresentationStyle::Default;
    std::wstring mathFontFamily                              = std::wstring(0u, L' '); // Empty keeps Cambria Math; independent of body/code fonts.
    float diagramLabelWidthDip                               = 0.0f;                   // Zero uses 12.5 times the font size; otherwise 1..4096 DIP.
    RichText::SoftBreakPolicy softBreakPolicy                = RichText::SoftBreakPolicy::Space;
    RichText::MarkdownEnterPolicy enterPolicy                = RichText::MarkdownEnterPolicy::RawNewline;
    bool autoParagraphDirection                              = false; // Opt in to first-strong semantic paragraphs.
    bool strikeCompletedTasks                                = false; // Presentation only; never inserts source strikethrough syntax.
    std::optional<RichText::PaperLayout> paper;                       // Only the rendered rich view uses fixed pages.
    std::shared_ptr<const RichText::PaperHeading> paperHeading;
};
struct RichTextSourceHighlight
{
    size_t start{}, length{};
    bool current                                                   = false;
    bool operator==(const RichTextSourceHighlight&) const noexcept = default;
};
enum class RichTextTableSelection : std::uint8_t
{
    Row,
    Column,
    Table
};
struct RichTextTableCellRange
{
    std::size_t table{}, firstRow{}, lastRow{}, firstColumn{}, lastColumn{};
    bool operator==(const RichTextTableCellRange&) const = default;
};
struct RichTextLinkActivation
{
    RichText::MarkdownRange source;
    // Borrowed for the callback; the immutable semantic publication stays alive.
    // Wiki targets are unresolved application names; label is the rendered alias.
    std::wstring_view destination, title;
    std::wstring_view label;
    bool wiki = false;
};
struct RichTextImageActivation
{
    RichText::MarkdownRange source;
    // Borrowed from the immutable semantic publication during the callback.
    std::wstring_view destination, title, alternative;
    bool wiki = false;
};
struct RichTextScrollInfo
{
    float offsetDip{}, viewportHeightDip{}, contentHeightDip{};
};
struct RichTextHorizontalScrollInfo
{
    float offsetDip{}, viewportWidthDip{}, contentWidthDip{};
};
enum class RichTextDecorationKind
{
    Background,
    Underline,
    Squiggle,
    Foreground
};
enum class RichTextDecorationRole
{
    Accent,
    Subdued,
    Warning,
    Error
};
enum class RichTextDecorationStatus
{
    None,
    Pending,
    Ready,
    CapacityExceeded
};
enum class RichTextAnnotationKind
{
    None,
    Generic,
    Highlight,
    SpellingError,
    GrammarError
};
struct RichTextDecoration
{
    size_t start{}, length{};
    RichTextDecorationKind kind                               = RichTextDecorationKind::Background;
    RichTextDecorationRole role                               = RichTextDecorationRole::Accent;
    RichTextAnnotationKind annotation                         = RichTextAnnotationKind::None;
    bool operator==(const RichTextDecoration&) const noexcept = default;
};
struct RichTextContextMenuLabels
{
    std::wstring undo, redo, cut, copy, paste, selectAll, bold, italic;
};
enum class RichTextContextMenuCommand : int
{
    Undo = 1,
    Redo,
    Cut,
    Copy,
    Paste,
    SelectAll,
    Bold,
    Italic
};
enum class RichTextPreparationStage
{
    Idle,
    Markdown,
    Semantic,
    Images,
    Geometry,
    CodeInk,
    SourceInk,
    SourceGuides,
    Ready
};
struct RichTextEditorDebugState
{
    bool layoutReady                   = false;
    uint64_t layoutGeneration          = 0;
    float contentHeightDip             = 0;
    float scrollOffsetDip              = 0;
    bool dragging                      = false;
    size_t retainedGeometryChunks      = 0;
    size_t preparedGeometryChunks      = 0;
    size_t reusedGeometryChunks        = 0;
    size_t preparedSourceUnits         = 0;
    bool wholeGeometryFallback         = false;
    bool wholeRasterFallback           = false;
    size_t wholeLayoutsPrepared        = 0;
    size_t wholeLayoutSourceUnits      = 0;
    bool preparationPending            = false;
    size_t preparationAdvances         = 0;
    size_t cancelledPreparations       = 0;
    size_t lastAdvanceLayouts          = 0;
    size_t lastAdvanceBlockSteps       = 0;
    bool markdownPreparationPending    = false;
    size_t markdownPreparationAdvances = 0;
    size_t lastAdvanceMarkdownWork     = 0;
    bool semanticPreparationPending    = false;
    size_t semanticPreparationAdvances = 0;
    size_t lastAdvanceSemanticWork     = 0;
    bool sourceInkPreparationPending   = false;
    size_t sourceInkRangeCount         = 0;
    size_t preparedSelectionRectangles = 0, preparedHighlightRectangles = 0;
    size_t preparedDecorationRectangles = 0;
    bool overlayGeometryPending         = false;
    bool codeInkPreparationPending = false, sourceGuidesPreparationPending = false;
    size_t codeInkRangeCount             = 0u; // Published code-token ink ranges.
    RichTextPreparationStage activeStage = RichTextPreparationStage::Idle;
    size_t lastAdvanceUploadBytes        = 0u;
    // Image candidates actually visited in the last owner preparation turn (0..4).
    size_t lastAdvanceImageWork = 0u;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct SharedTextInputState;
class RichTextEditor : public Control
{
    friend struct HeldPressAccess;

public:
    using DefaultContextMenuLabels = RichTextContextMenuLabels;
    explicit RichTextEditor(std::wstring text = std::wstring(0u, L' '));
    ~RichTextEditor() noexcept override;
    // Source UTF-16 offsets, including hidden Markdown delimiters. Checked
    // setters preserve document and selection on refusal. SetText clears history.
    [[nodiscard]] RichText::SourceResult TrySetText(std::wstring_view text);
    void SetText(std::wstring text);
    [[nodiscard]] std::wstring GetText() const;
    [[nodiscard]] RichText::SourceSnapshot Snapshot() const noexcept;
    // Owner-thread document binding exchange for application workspaces. Both
    // source/selection and complete Undo/Redo histories move without an edit.
    // Refuses atomically for read-only/disabled input or a transient composition
    // in either document. Presentation and the control's callbacks stay here.
    [[nodiscard]] bool ExchangeDocumentState(RichText::Document& document);
    // Like SetText, call on the control's owner thread. A read-only Source view shares immutable source storage.
    // New snapshots advance the target's local revision and clear its history; syntax remains independently prepared.
    // Same-snapshot selection changes follow SetSelection. False leaves the target unchanged for ordinary SetText fallback.
    [[nodiscard]] bool SynchronizeReadOnlySourceSnapshot(const RichText::SourceSnapshot& source, RichText::Selection selection);
    // Optional owner-thread reuse of a completed canonical parse. The target
    // must already hold this exact snapshot as read-only Source with the same
    // analysis profile. Shares immutable syntax storage at a target-local
    // revision/document identity; source, selection, history and literal glyph
    // geometry are unchanged. S_FALSE refuses atomically; ordinary parsing
    // remains the fallback. E_OUTOFMEMORY preserves the previous publication.
    [[nodiscard]] HRESULT TryAdoptReadOnlyMarkdownSyntax(const RichText::SourceSnapshot& source,
                                                         const std::shared_ptr<const RichText::MarkdownSyntax>& syntax) noexcept;
    // Absolute Unicode file location used only as explicit resource/paste base.
    // Empty denotes an unsaved document. No filesystem access or source/history
    // rewrite occurs; no process working directory is used for relative links.
    [[nodiscard]] RichText::SourceResult TrySetDocumentFilePath(std::wstring_view path);
    void SetDocumentFilePath(std::wstring path);
    [[nodiscard]] std::wstring_view GetDocumentFilePath() const noexcept;
    // Disabled by default. Only absolute HTTP(S) image requests are exposed
    // after opt-in; no network I/O occurs here. Disabling immediately cancels
    // remote requests and evicts their pixels, retaining local image resources.
    void SetRemoteImagesEnabled(bool enabled);
    [[nodiscard]] bool RemoteImagesEnabled() const noexcept;
    // Data URI requests are independent of remote HTTP and disabled by default.
    // The caller owns URI validation, decoding and transport policy.
    void SetDataImagesEnabled(bool enabled);
    [[nodiscard]] bool DataImagesEnabled() const noexcept;
    void SetSvgImagesEnabled(bool enabled);
    [[nodiscard]] bool SvgImagesEnabled() const noexcept;
    // Call after owner preparation. The application executes these bounded
    // source requests in its own worker service and marshals completion to
    // this owner thread. No worker may call a ControlHost or editor directly.
    void TakePendingImageRequests(std::vector<RichText::RichImageRequest>& requests);
    // True accepts a current completion. Null/capacity keeps the image alt;
    // false rejects stale/canceled/foreign requests. No source/history edit.
    bool CompleteImageRequest(const RichText::RichImageRequest& request, std::shared_ptr<const RichText::RichImage> image);
    // Replace a completed image with a caller-scheduled immutable animation frame.
    // The exact acknowledged document guards against stale source publications.
    bool ReplaceImageFrame(ControlHost& host,
                           const std::shared_ptr<const RichText::SemanticDocument>& expected,
                           const RichText::RichImageRequest& request,
                           std::shared_ptr<const RichText::RichImage> image);
    void ReloadImages();
    [[nodiscard]] RichText::RichImageResourceStatistics GetImageResourceStatistics() const noexcept;
    // Prepare one source replacement for the native/app clipboard route. File
    // paths become Markdown images or named links in canonical rich contexts.
    // Destinations are document-relative; unsaved/cross-root uses file URIs.
    // Raw source/code stays literal. Files are never copied or opened here.
    // No edit/callback occurs; false leaves replacement unchanged.
    bool TryPrepareClipboardPaste(const TextClipboardContent& content, std::wstring& replacement) const;
    bool TryPrepareClipboardPaste(const TextClipboardContent& content, std::wstring& replacement, bool* stale) const;
    [[nodiscard]] uint64_t Revision() const noexcept;
    [[nodiscard]] RichText::SourceResult TrySetSelection(RichText::Selection selection);
    void SetSelection(RichText::Selection selection);
    [[nodiscard]] RichText::Selection GetSelection() const noexcept;
    // Inclusive, zero-based bounds in the current semantic table. This is separate from the text selection.
    [[nodiscard]] std::optional<RichTextTableCellRange> GetTableCellRange() const noexcept;
    // Select from the active cell in current editable Rich geometry. Includes the header and padded cells.
    // Leaves text, history and the current reading position alone. Returns false if the scope has no target.
    [[nodiscard]] bool TrySelectTableRange(ControlHost& host, RichTextTableSelection scope);
    // Logical source location, independent of visual line wrapping or footnote order.
    [[nodiscard]] std::optional<RichText::SourceLocation> GetSourceCaretLocation() const noexcept;
    [[nodiscard]] RichText::SourceResult TrySetViewMode(RichText::ViewMode mode);
    void SetViewMode(RichText::ViewMode mode);
    [[nodiscard]] RichText::ViewMode GetViewMode() const noexcept;
    // Validated owner-thread presentation; never changes source/history.
    // Font sizes are 0 (inherit) or 1..512 DIP, line height 0 or 1..4,
    // heading step 0..1, inset -1 (density default) or 0..256 DIP.
    [[nodiscard]] RichText::SourceResult TrySetAppearance(const RichTextEditorAppearance& appearance);
    void SetAppearance(const RichTextEditorAppearance& appearance);
    [[nodiscard]] const RichTextEditorAppearance& GetAppearance() const noexcept;
    [[nodiscard]] RichText::SourceResult TrySetZoom(float zoom);
    void SetZoom(float zoom);
    [[nodiscard]] float GetZoom() const noexcept;
    // Optional owner-thread visual preparation for visible code blocks plus
    // bounded overscan. Never withholds usable content; one callback per turn.
    // An empty callback restores ordinary ink.
    void SetCodeTokenizer(RichText::CodeTokenizer tokenizer);
    // Borrowed rendered code text is valid only during the owner-thread callback.
    void SetOnCodeCopyRequested(std::function<void(std::wstring_view)> callback, std::wstring accessibleName = L"Copy code");
    [[nodiscard]] RichText::SourceResult TrySetOnCodeCopyRequested(std::function<void(std::wstring_view)> callback, std::wstring accessibleName = L"Copy code");
    // Native hover action for Subtle code blocks. Copies code only, with
    // confirmation after the host's Unicode clipboard write. Empty disables it.
    [[nodiscard]] RichText::SourceResult TrySetNativeCodeCopy(std::wstring accessibleName);
    // Optional application converter: borrowed validated CF_HTML fragment to Markdown source.
    void SetHtmlPasteConverter(std::function<std::optional<std::wstring>(std::wstring_view)> converter);
    // Receives borrowed validated DIB bytes outside clipboard ownership; return
    // an absolute supported image path after application-owned asset storage.
    void SetBitmapPasteHandler(std::function<std::optional<std::wstring>(std::span<const std::byte>, bool)> handler);
    [[nodiscard]] bool HasBitmapPasteHandler() const noexcept;
    [[nodiscard]] bool HasHtmlPasteConverter() const noexcept;
    [[nodiscard]] std::wstring_view GetCodeCopyAccessibleName() const noexcept;
    HRESULT InvokeSemanticCodeCopy(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& document, size_t element) noexcept;
    // Unclipped host-DIP bounds; may lie outside the viewport.
    [[nodiscard]] std::optional<D2D1_RECT_F> GetSemanticCodeCopyBounds(const ControlHost& host, size_t element) const noexcept;
    [[nodiscard]] RichText::SourceResult TrySetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy policy);
    void SetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy policy);
    [[nodiscard]] RichTextLinkUnderlinePolicy GetLinkUnderlinePolicy() const noexcept;
    // Current semantic source style; source mode/pending geometry returns false.
    [[nodiscard]] bool IsLinkUnderlineVisible(size_t sourceOffset) const noexcept;
    // At most 4096 scalar/CRLF-safe source intervals; source edits clear them.
    [[nodiscard]] RichText::SourceResult TrySetSourceHighlights(std::span<const RichTextSourceHighlight> highlights);
    void SetSourceHighlights(std::span<const RichTextSourceHighlight> highlights);
    [[nodiscard]] RichText::SourceResult TrySetSearchMatches(const RichText::SourceSnapshot& expectedSource,
                                                             std::span<const RichText::MarkdownRange> matches,
                                                             std::optional<size_t> activeIndex = std::nullopt);
    void SetSearchMatches(const RichText::SourceSnapshot& expectedSource,
                          std::span<const RichText::MarkdownRange> matches,
                          std::optional<size_t> activeIndex = std::nullopt);
    void ClearSourceHighlights() noexcept;
    [[nodiscard]] std::span<const RichTextSourceHighlight> GetSourceHighlights() const noexcept;
    // Revision-guarded source annotations. Source changes retire them. Before
    // current layout they remain Pending; check status after preparation.
    // Returns E_INVALIDARG for invalid ranges, E_BOUNDS for capacity, and
    // ERROR_REVISION_MISMATCH for a stale source; native failures are preserved.
    [[nodiscard]] HRESULT TrySetDecorations(const RichText::SourceSnapshot& expectedSource, std::span<const RichTextDecoration> decorations);
    void SetDecorations(const RichText::SourceSnapshot& expectedSource, std::span<const RichTextDecoration> decorations);
    [[nodiscard]] std::span<const RichTextDecoration> GetDecorations() const noexcept;
    [[nodiscard]] RichTextDecorationStatus GetDecorationStatus() const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    void DebugSetDecorationRectangleLimitForTest(size_t limit) noexcept;
#endif
    // Supplying localized labels enables the built-in editing menu. Null disables it.
    void SetDefaultContextMenuLabels(const RichTextContextMenuLabels* labels);
    [[nodiscard]] RichText::SourceResult TrySetDefaultContextMenuLabels(const RichTextContextMenuLabels* labels);
    void BuildDefaultContextMenuItems(std::vector<MenuFlyoutItem>& items) const;
    bool InvokeDefaultContextMenuCommand(ControlHost& host, int commandId) noexcept;
    void SetFocusModeEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsFocusModeEnabled() const noexcept;
    // Opt-in lossless block/lexical analysis on the host's preparation turns.
    // This does not replace the v0 formatted renderer or text-store ACPs. Null
    // disables analysis; changing profile preserves source, history and selection.
    void SetMarkdownAnalysisProfile(std::optional<RichText::MarkdownProfile> profile);
    [[nodiscard]] RichText::SourceResult TrySetMarkdownAnalysisProfile(std::optional<RichText::MarkdownProfile> profile);
    [[nodiscard]] std::optional<RichText::MarkdownProfile> GetMarkdownAnalysisProfile() const noexcept;
    // Optional explicit extension mask. New definition/abbreviation bits are
    // RichMarkdown-only and remain disabled in the default profile.
    void SetMarkdownAnalysisExtensions(std::optional<RichText::MarkdownExtensions> extensions);
    [[nodiscard]] RichText::SourceResult TrySetMarkdownAnalysisExtensions(std::optional<RichText::MarkdownExtensions> extensions);
    [[nodiscard]] std::optional<RichText::MarkdownExtensions> GetMarkdownAnalysisExtensions() const noexcept;
    // Callback-free immutable localization of library-generated semantic/UIA text.
    // Null restores English; source, selection and undo history are preserved.
    void SetAccessibilityLabels(std::shared_ptr<const RichText::AccessibilityLabels> labels) noexcept;
    [[nodiscard]] std::shared_ptr<const RichText::AccessibilityLabels> GetAccessibilityLabels() const noexcept;
    // Returns only a completed analysis of current source/profile, never drains
    // pending work. Held results remain immutable after editing or detachment.
    [[nodiscard]] std::shared_ptr<const RichText::MarkdownSyntax> GetMarkdownSyntax() const noexcept;
    // Select the next exact source diagnostic without changing source/history or focus.
    bool SelectMarkdownDiagnostic(ControlHost& host, bool backwards = false);
    // Opt-in semantic rendering preview. Requires an analysis profile; clearing
    // that profile also disables rendering. Source view remains exact raw text.
    // Admission overflow displays SourceFallback without changing requested
    // view mode, text, selection or history. No getter drains preparation.
    void SetMarkdownRenderingEnabled(bool enabled);
    [[nodiscard]] RichText::SourceResult TrySetMarkdownRenderingEnabled(bool enabled);
    [[nodiscard]] bool IsMarkdownRenderingEnabled() const noexcept;
    [[nodiscard]] MarkdownRenderingStatus GetMarkdownRenderingStatus() const noexcept;
    [[nodiscard]] std::shared_ptr<const RichText::SemanticDocument> GetSemanticDocument() const noexcept;
    // Accessibility publication must match current prepared native geometry.
    // Returns null while source, typography, width or device work is pending.
    // This getter neither prepares content nor acquires OS focus.
    [[nodiscard]] std::shared_ptr<const RichText::SemanticDocument> GetAcknowledgedSemanticDocument(const ControlHost& host) const noexcept;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetSemanticElementBounds(const ControlHost& host, size_t element) const noexcept;
    // Unclipped bounds still use the current host's client DIPs. A viewer can
    // reuse the exact placement of an object that is partly scrolled away.
    [[nodiscard]] std::optional<D2D1_RECT_F> GetSemanticElementBounds(const ControlHost& host, size_t element, bool clipToViewport) const noexcept;
    [[nodiscard]] std::optional<size_t> HitTestNativeDiagram(const ControlHost& host, D2D1_POINT_2F point) const noexcept;
    [[nodiscard]] HRESULT RecordNativeDiagram(const ControlHost& host,
                                              const std::shared_ptr<const RichText::SemanticDocument>& expected,
                                              size_t element,
                                              const RichText::DiagramColors& colors,
                                              RichText::DiagramDrawing& drawing) const;
    // Revision-local accessible task action. Preserves the source selection;
    // one exact state-character edit/undo, without acquiring keyboard focus.
    bool ToggleSemanticTask(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element);
    [[nodiscard]] RichText::SourceResult TrySetTaskTogglePolicy(RichTextTaskTogglePolicy policy);
    void SetTaskTogglePolicy(RichTextTaskTogglePolicy policy);
    [[nodiscard]] RichTextTaskTogglePolicy GetTaskTogglePolicy() const noexcept;
    // Revision-local footnote/reference navigation. Selects the exact source
    // target and scrolls without editing history or acquiring keyboard focus.
    // Enabled read-only controls allow navigation; pending/composing ones do not.
    bool NavigateSemanticElement(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element);
    // On a successful local heading-link jump, report the selection and scroll offset from before the jump.
    void SetOnHeadingLinkNavigated(std::function<void(RichText::Selection, float)> callback);
    // Ctrl+click/Ctrl+Enter/UIA request navigation. Local heading fragments
    // navigate inside the document; external destinations are delegated only.
    // The library never launches a browser, file, process or network operation.
    void SetOnLinkActivated(std::function<void(const RichTextLinkActivation&)> callback);
    [[nodiscard]] bool HasLinkActivationHandler() const noexcept;
    // Explicit image intent; the application decides what opening means.
    void SetOnImageActivated(std::function<void(const RichTextImageActivation&)> callback);
    bool ActivateSemanticImage(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element);
    // Current prepared geometry only. Programmatic scrolling does not change
    // source, selection, undo history or focus; read-only views allow it.
    [[nodiscard]] std::optional<RichTextScrollInfo> GetScrollInfo() const noexcept;
    bool SetScrollOffsetDip(float offsetDip);
    void SetOnScrollChanged(std::function<void(float)> callback);
    [[nodiscard]] std::optional<RichTextHorizontalScrollInfo> GetHorizontalScrollInfo() const noexcept;
    bool SetHorizontalScrollOffsetDip(float offsetDip);
    void SetOnHorizontalScrollChanged(std::function<void(float)> callback);
    // F2/UIA source entry changes only local presentation and caret, without
    // taking OS focus. Exact document text/history remain authoritative. An
    // active IME composition or stale/unprepared target refuses the transition.
    bool BeginSemanticSourceEdit(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element);
    bool SetSemanticDisclosure(ControlHost& host, const std::shared_ptr<const RichText::SemanticDocument>& expected, size_t element, bool expanded);
    // Hidden reference or accepted abbreviation definitions have syntax nodes but no normal semantic child.
    bool BeginReferenceDefinitionSourceEdit(ControlHost& host, const std::shared_ptr<const RichText::MarkdownSyntax>& expected, size_t node);
    // Esc/Ctrl+Enter leaves raw presentation; committed edits remain undoable.
    bool EndSemanticSourceEdit(ControlHost& host);
    [[nodiscard]] std::optional<RichText::MarkdownSourceRegion> GetSemanticSourceRegion() const noexcept;
    void SetReadOnly(bool readOnly) noexcept;
    [[nodiscard]] bool IsReadOnly() const noexcept;
    // Programmatic edit commands obey read-only/disabled state. Only successful
    // source changes notify; selection, mode and SetText updates are silent.
    bool ReplaceSelection(std::wstring text);
    // Wrap the exact nonempty source selection as a quote or fenced code block.
    // Other block kinds, invalid language, capacity, read-only and composition
    // refuse without changing source/history. Available in Rich and Source modes.
    bool WrapSelectionInMarkdownBlock(RichText::MarkdownBlockKind kind, std::wstring_view codeLanguage = {});
    // Revision/snapshot-guarded source plan, committed as one undoable edit.
    // The same editable, cancellation, text-store and notification guards as
    // ReplaceSelection apply. No-op plans may silently update selection.
    bool ApplySourceEdits(const RichText::SourceSnapshot& expectedSource,
                          uint64_t expectedRevision,
                          std::span<const RichText::SourceEdit> edits,
                          RichText::Selection after);
    // A gesture token retains the immutable source and rejects intervening
    // source, selection or binding changes, including a restored selection.
    [[nodiscard]] std::optional<RichTextSourceMove> BeginSourceMove() noexcept;
    void CancelSourceMove() noexcept;
    bool MoveSelectedSource(const RichTextSourceMove& move, size_t destination);
    // Call only after an external OLE target reports a completed MOVE. A stale
    // token declines deletion, leaving the external copy and source intact.
    bool CompleteExternalSourceMove(const RichTextSourceMove& move);
    // Current prepared, editable source insertion point for a text drop.
    [[nodiscard]] std::optional<size_t> HitTestSourceDropPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept;
    // Called synchronously after a selected-text pointer drag crosses the drag
    // threshold and capture is released. Text is borrowed for that call.
    void SetOnSourceDragRequested(std::function<void(const RichTextSourceMove&, std::wstring_view)> callback);
    // Replace every non-overlapping source match in one undo transaction.
    // Returns the match count when text changed, otherwise zero.
    size_t ReplaceAllSourceMatches(std::wstring_view query, std::wstring_view replacement, RichText::SourceSearchOptions options = {});
    bool ReplaceSelectedSourceMatch(std::wstring_view query, std::wstring_view replacement, RichText::SourceSearchOptions options = {});
    // Select the next/previous source match, wrapping once at the document edge.
    bool SelectSourceMatch(std::wstring_view query, bool backwards = false, RichText::SourceSearchOptions options = {});
    [[nodiscard]] RichText::SourceResult TrySetSearchQuery(std::wstring_view query, RichText::SourceSearchOptions options = {});
    void SetSearchQuery(std::wstring_view query, RichText::SourceSearchOptions options = {});
    void SetSearchShortcutsEnabled(bool enabled) noexcept;
    void SetOnFindRequested(std::function<void()> callback);
    void SetMarkdownShortcutsEnabled(bool enabled) noexcept;
    // Optional paired delimiters for direct typing; disabled by default.
    void SetAutoPairEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsAutoPairEnabled() const noexcept;
    // Optional direct-typing typographic replacements; disabled by default.
    void SetSmartTypographyEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsSmartTypographyEnabled() const noexcept;
    // Optional Markdown trigger recognition for direct typing; disabled by default.
    void SetMarkdownAutoFormatEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsMarkdownAutoFormatEnabled() const noexcept;
    void SetOnLinkEditRequested(std::function<void()> callback);
    bool ToggleFormatting(std::wstring_view marker);
    // Opt-in semantic editing: current CPU analysis is required; commands never
    // advance preparation. Plans also guard syntax identity and source selection.
    // Read-only/disabled/source-view/pending/composing targets are unavailable.
    RichText::MarkdownCommandStatus ExecuteMarkdownCommand(const RichText::MarkdownCommandRequest& request);
    // Prepare exact availability for one request using the current planner.
    // Returns false when the current owner state cannot be prepared; allocation
    // and invalid-request failures propagate. This does not publish callbacks.
    bool PrepareMarkdownCommandState(const RichText::MarkdownCommandRequest& request);
    [[nodiscard]] std::optional<RichText::MarkdownCommandState> QueryMarkdownCommandState(const RichText::MarkdownCommandRequest& request) const noexcept;
    RichText::MarkdownCommandStatus ApplyMarkdownCommand(const RichText::MarkdownCommandPlan& plan);
    bool Undo();
    bool Redo();
    [[nodiscard]] bool CanUndo() const noexcept;
    [[nodiscard]] bool CanRedo() const noexcept;
    // Called after committed source publication/invalidation. When the selection
    // callback is registered, a notifying source edit invokes this callback before
    // publishing its corresponding selection notification. May replace/destroy
    // this control.
    // Unexpected exceptions from the callback are fatal.
    void SetOnTextChanged(std::function<void()> callback);
    // Owner-thread notification after source selection/gesture publication,
    // including keyboard, text services, UIA and programmatic selection. Silent
    // registration; unchanged source revision, selection endpoints and gesture
    // state are suppressed. During pointer selection, consumers can defer
    // expensive work until the final release/capture-loss notification observes
    // an inactive gesture. A callback may replace/destroy this control.
    // Unexpected exceptions from the callback are fatal.
    void SetOnSelectionChanged(std::function<void()> callback);
    [[nodiscard]] bool IsSelectionGestureActive() const noexcept;
    [[nodiscard]] RichTextEditorDebugState DebugGetState() const noexcept;
    [[nodiscard]] size_t DebugGetListStateAncestorSteps() const noexcept;
    // Accessible ranges use source offsets; geometry follows the current rich
    // projection. Includes complete lines that are partially visible. An
    // unavailable layout or a native geometry failure returns nullopt.
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> GetVisibleSourceRange(const ControlHost& host) const noexcept;
    // Valid only for the currently acknowledged semantic document and layout;
    // a native geometry failure also returns nullopt.
    [[nodiscard]] std::optional<RichText::MarkdownRange> GetVisibleSemanticDisplayRange(const ControlHost& host) const noexcept;
    // Draw an explicit vertical document slice into an application-owned page
    // on this host's prepared device context. Destination width must match the
    // prepared text viewport; prepare a separate export editor for another page
    // width. Clips at page edges (including oversized native objects). No editor
    // chrome, caret, selection or transient decorations; no scroll/source/focus
    // mutation, reflow, resource creation, worker or printer dialog. Returns
    // false if the prepared layout cannot be drawn, including native failure.
    [[nodiscard]] bool TryDrawPreparedPage(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const;
    [[nodiscard]] std::optional<RichText::PreparedPaperPages> TryGetPreparedPaperPages(const ControlHost& host) const noexcept;
    void DrawPreparedPage(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const;
    // Display word containing the caret, mapped to exact source-owned ranges.
    // Generated display text may have no source; transformed objects retain
    // their complete source owner. Requires this host's current prepared layout.
    [[nodiscard]] std::optional<std::vector<RichText::MarkdownRange>> GetPreparedCaretWordSourceRanges(const ControlHost& host) const noexcept;
    // Owner-thread accessibility geometry/scrolling. Offsets include hidden
    // syntax; scrolling preserves selection/history and never acquires focus.
    [[nodiscard]] std::optional<std::vector<std::pair<size_t, size_t>>> GetSourceVisualLineRanges(const ControlHost& host) const noexcept;
    bool ScrollSourceRangeIntoView(ControlHost& host, size_t sourceStart, size_t sourceEnd, bool alignToTop) noexcept;
    // The leading visible source line and the viewport's fractional offset
    // into it. Apply to a second projection of the same source revision.
    struct ScrollAnchor
    {
        size_t source{};
        float lineFraction{};
    };
    [[nodiscard]] std::optional<ScrollAnchor> TryGetScrollAnchor(const ControlHost& host) const noexcept;
    bool TryApplyScrollAnchor(ControlHost& host, ScrollAnchor anchor) noexcept;

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnChar(ControlHost& host, wchar_t character, UINT modifiers) noexcept override;
    bool OnKeyDown(ControlHost& host, UINT key, UINT modifiers) noexcept override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept override;
    bool OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept override;
    bool OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) noexcept override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) noexcept override;
    bool OnMouseLeave(ControlHost& host) noexcept override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float delta, UINT modifiers) noexcept override;
    bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F point) noexcept override;
    bool OnCopy(ControlHost& host) noexcept override;
    bool OnSelectAll(ControlHost& host) noexcept override;
    [[nodiscard]] WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept override;

protected:
    [[nodiscard]] HRESULT PrepareContent(ControlHost& host) noexcept override;
    void PrepareVisualContent(ControlHost& host) noexcept override;
    void CancelContentPreparation() noexcept override;
    [[nodiscard]] bool AcceptsTextInputDuringPreparation() const noexcept override;
    [[nodiscard]] bool SupportsTextInput() const noexcept override;
    [[nodiscard]] bool AcceptsTypedText() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputViewportRect() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputCaretRect(const ControlHost& host, size_t sourceIndex) const noexcept override;
    [[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> GetTextInputRangeRects(const ControlHost& host, size_t sourceStart, size_t sourceEnd) const override;
    [[nodiscard]] std::optional<size_t> HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept override;
    bool ExportTextInputState(TextInputState& state) const override;
    bool ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange) override;
    // True when this class does not override ExportTextInputState or ImportTextInputState, so text input may read the
    // document's immutable source revision instead of a flattened copy through those virtuals (Rich text-input snapshots).
    // The default is true only for the exact class; a derived class that keeps both virtuals may override it to return true.
    [[nodiscard]] virtual bool KeepsDefaultTextInputState() const noexcept;
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnHidden() noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnCaptureLost(ControlHost& host) override;

private:
    friend struct EmbeddedAccessibilityAccess;
    friend struct SharedTextInputAccess;
    // Text-input snapshots (W7.4): the export of the source revision, the contiguous copy of a revision kept for text input,
    // and an import that reads a shared buffer in place and keeps it as that copy.
    void ExportTextInputSource(SharedTextInputState& state) const;
    [[nodiscard]] std::shared_ptr<const std::wstring> TextInputText(const RichText::SourceSnapshot& source) const;
    [[nodiscard]] bool ShowsTextInputText(const std::shared_ptr<const std::wstring>& text) const noexcept;
    [[nodiscard]] bool ImportTextInputText(ControlHost& host, std::shared_ptr<const std::wstring> text, const TextInputState& fields, bool notifyChange);
    [[nodiscard]] bool ImportTextInputView(
        ControlHost& host, std::wstring_view text, const TextInputState& fields, bool notifyChange, const std::shared_ptr<const std::wstring>* buffer);
    [[nodiscard]] HRESULT DrawPreparedPageResult(ControlHost& host, D2D1_RECT_F destination, float sourceTopDip, const RichText::ExportDrawing& drawing) const;
    [[nodiscard]] std::optional<std::vector<std::pair<size_t, size_t>>> SourceVisualLineRangesFallible(const ControlHost& host) const;
    friend class ControlHost;
    friend class EmbeddedHost;
    [[nodiscard]] std::shared_ptr<const RichText::Detail::AccessibilityEpoch> AccessibilitySemanticEpoch() const noexcept;
    [[nodiscard]] uint64_t AccessibilityBindingRevision() const noexcept;
    void RetireSemanticAccessibility() const noexcept;
    // Writes the wheel spring's offset at nowUs (W5.7) and asks for the next frame while it moves.
    void ApplyWheelScrollMotion(ControlHost& host, uint64_t nowUs) noexcept;
    // A mouse press stops the wheel spring where the text is drawn, before it hits that text (W5.7 re-review).
    void StopWheelScrollMotion(ControlHost& host) noexcept;
    struct State;
    std::unique_ptr<State> _state;
    [[msvc::no_unique_address]] Detail::AccessibilityKindTag _accessibilityKindTag{*this, Detail::AccessibilityControlKind::RichTextEditor};
    [[nodiscard]] D2D1_RECT_F TextViewport() const noexcept;
    [[nodiscard]] bool LayoutIsCurrent(const ControlHost& host) const noexcept;
    [[nodiscard]] RichText::SourceResult TryBuildCurrentMarkdownCommand(const RichText::MarkdownCommandRequest& request,
                                                                        const std::shared_ptr<const RichText::MarkdownSyntax>& syntax,
                                                                        std::optional<RichText::MarkdownCommandPlan>& output) const;
    void RequireCurrentLayout(const ControlHost& host) const;
    HRESULT UpdateCaretScroll() const;
    void RetireLayout(bool retainGeometry = false) const noexcept;
    // The layout cache of line numbers and language badges of numbered code fences (W7.6): what it holds, and its release.
    void RetainedCodeLayouts(size_t& entries, uint64_t& bytes) const noexcept;
    void ReleaseCodeLayouts() const noexcept;
    friend struct RetainedCacheAccess;
    void ResetDocumentBinding();
    void UpdateSemanticSourceRegion() noexcept;
    void SourcePresentationChanged(ControlHost& host, bool revealCaret = true);
    [[nodiscard]] bool CanChangeSemanticSourcePresentation(ControlHost& host) const;
    [[nodiscard]] bool CanPasteMarkdownFileReferences(RichText::Selection selection) const noexcept;
    bool TryPrepareFileReferencesAt(const TextClipboardContent& content,
                                    RichText::Selection selection,
                                    std::wstring& replacement,
                                    size_t targetSite = RichText::MarkdownNoNode) const;
    bool ApplyClipboardFilePaste(const TextClipboardContent& content);
    bool ApplyClipboardBitmapPaste(const TextClipboardContent& content);
    struct FileDropPosition
    {
        size_t caret{}, site = RichText::MarkdownNoNode;
        bool operator==(const FileDropPosition&) const = default;
    };
    [[nodiscard]] std::optional<FileDropPosition> FileDropCaret(const ControlHost& host, D2D1_POINT_2F point) const;
    [[nodiscard]] uint64_t FileDropEpoch() const noexcept;
    bool CommitFileDrop(FileDropPosition position, const TextClipboardContent& content);
    void Changed(bool sourceChanged, bool synchronizeTextInput = true);
    void SelectionChanged(bool synchronizeTextInput = true, bool preservePreferredCaretX = false, bool publishSelection = true, bool revealCaret = true);
    HRESULT PrepareOverlayGeometry(ControlHost& host);
    [[nodiscard]] D2D1_RECT_F ScrollbarTrack() const noexcept;
    void PublishScrollChanged() noexcept;
    void PublishSelectionChanged() noexcept;
    void MoveCaret(ControlHost& host, UINT key, bool extend, bool byWord);
    bool ExtendTableCellRange(ControlHost& host, UINT key);
    bool SelectTableCellRange(ControlHost& host, std::size_t anchorSite, std::size_t activeSite, bool revealCaret, bool allowSingleCell = false);
    bool ReplaceTableCellRange(std::wstring_view tsv);
    bool ClearTableCellRange() noexcept;
    std::optional<bool> ErasePendingMarkdownJoin(ControlHost& host, RichText::Selection selection, bool backwards);
    std::optional<bool> ErasePendingMarkdownInline(ControlHost& host, RichText::Selection selection, bool backwards, bool byWord);
    [[nodiscard]] RichText::SourceResult ConfigureCodeCopy(std::function<void(std::wstring_view)> callback, std::wstring accessibleName, bool native);
    std::size_t CodeCopyElementAt(const ControlHost& host, D2D1_POINT_2F point) const noexcept;
    bool Erase(ControlHost& host, bool backwards, bool byWord, bool coalesceHistory = false);
    [[nodiscard]] size_t HitSource(ControlHost& host, D2D1_POINT_2F point) const;
    [[nodiscard]] std::optional<RichText::MarkdownRange> CaretLinkDisplayRange() const noexcept;
    void UpdateCaretLinkDisplayRange() noexcept;
    HRESULT PrepareSourceInk();
    [[nodiscard]] bool SourceInkCoversViewport() const;
    HRESULT PrepareSourceGuides(ControlHost& host);
    HRESULT PrepareMarkdownSyntax();
    [[nodiscard]] bool CodeInkCoversViewport() const noexcept;
    [[nodiscard]] float HorizontalTranslation() const noexcept;
    [[nodiscard]] float SourceGutterWidth() const noexcept;
    void PublishHorizontalScrollChanged() noexcept;
    HRESULT PrepareCodeInk(const std::shared_ptr<const RichText::SemanticDocument>& document);
    [[nodiscard]] std::optional<RichText::MarkdownRange> HoveredLinkDisplayRange(ControlHost& host, D2D1_POINT_2F point) const;
    [[nodiscard]] std::wstring_view HoveredTitle(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) const;
    // Everything HoveredTitle reads besides the point and modifiers. A host that remembers a resolved title resolves
    // again only when this key, the point or the modifiers change.
    struct HoveredTitleKey
    {
        uint64_t geometryGeneration{};
        float viewportLeft{}, viewportTop{}, viewportRight{}, viewportBottom{}, horizontalTranslation{}, scrollDip{};
        bool geometryReady{}, layoutCurrent{}, enabled{}, visible{}, editable{};
        bool operator==(const HoveredTitleKey&) const = default;
    };
    [[nodiscard]] HoveredTitleKey GetHoveredTitleKey(const ControlHost& host) const noexcept;
    [[nodiscard]] std::optional<RichText::MarkdownRange> ActiveParagraphDisplayRange() const;
    [[nodiscard]] bool Editable() const noexcept;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
class TextField : public Control
{
    friend struct HeldPressAccess;

public:
    explicit TextField(std::wstring text = {});
    ~TextField() noexcept override;

    void SetText(std::wstring text);
    void SetTextAndNotify(std::wstring text);
    [[nodiscard]] std::wstring_view GetText() const noexcept;
    // Selects the shared host font role used by text shaping, rendering and editor geometry. Body is the default.
    void SetFontRole(FontRole fontRole) noexcept;
    [[nodiscard]] FontRole GetFontRole() const noexcept;
    [[nodiscard]] size_t GetCaretIndex() const noexcept;
    void SetSelectionRange(size_t selectionStart, size_t selectionEnd) noexcept;
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> GetSelectionRange() const noexcept;
    void ReplaceSelectionAndNotify(std::wstring_view replacement);
    void SetMasked(bool masked) noexcept;
    [[nodiscard]] bool IsMasked() const noexcept;
    // Text services read the scope when they query the focused field; Default is the default.
    void SetInputScope(TextInputScope scope) noexcept;
    [[nodiscard]] TextInputScope GetInputScope() const noexcept;
    void SetPasswordRevealMode(PasswordRevealMode mode) noexcept;
    [[nodiscard]] PasswordRevealMode GetPasswordRevealMode() const noexcept;
    void SetPasswordRevealState(PasswordRevealState state) noexcept;
    [[nodiscard]] PasswordRevealState GetPasswordRevealState() const noexcept;
    void SetPasswordMaskLengthPolicy(PasswordMaskLengthPolicy policy) noexcept;
    [[nodiscard]] PasswordMaskLengthPolicy GetPasswordMaskLengthPolicy() const noexcept;
    [[nodiscard]] size_t GetSecretVisibleDotCount() const noexcept;
    void SetPasswordRevealAccessibleName(std::wstring name);
    [[nodiscard]] std::wstring_view GetPasswordRevealAccessibleName() const noexcept;
    [[nodiscard]] bool IsPasswordRevealButtonVisibleForAccessibility() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPasswordRevealButtonAccessibilityRect() const noexcept;
    [[nodiscard]] bool InvokePasswordRevealButton(ControlHost& host);
    void SetPlaceholder(std::wstring text);
    void SetMultiline(bool multiline) noexcept;
    [[nodiscard]] bool IsMultiline() const noexcept;
    void SetClearButtonEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsClearButtonEnabled() const noexcept;
    void SetCaretColor(std::optional<D2D1_COLOR_F> caretColor) noexcept;
    void SetHorizontalTextPadding(float leftDip, float rightDip) noexcept;
    void SetVerticalTextPadding(float topDip, float bottomDip) noexcept;
    void SetReadOnly(bool readOnly) noexcept;
    [[nodiscard]] bool IsReadOnly() const noexcept;
    void SetOnTextChanged(std::function<void(std::wstring_view)> onTextChanged);
    void SetOnSubmitted(std::function<void()> onSubmitted);
    void SetOnPreviewKeyDown(std::function<bool(ControlHost& host, UINT virtualKey, UINT modifiers)> onPreviewKeyDown);
    void SetOnBlur(std::function<void()> onBlur);
    [[nodiscard]] bool DebugGetMultilineState(const ControlHost& host, TextFieldDebugMultilineState& out) const noexcept;
    [[nodiscard]] bool DebugGetSingleLinePaintState(const ControlHost& host, TextFieldDebugSingleLinePaintState& out) const noexcept;
    [[nodiscard]] bool DebugGetCaretRect(const ControlHost& host, size_t controlTextIndex, D2D1_RECT_F& outRect) const noexcept;
    [[nodiscard]] bool DebugIsCaretVisible() const noexcept;

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnKeyUp(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnChar(ControlHost& host, wchar_t ch, UINT modifiers) override;
    bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) override;
    bool OnCopy(ControlHost& host) override;
    bool OnSelectAll(ControlHost& host) override;
    [[nodiscard]] WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept override;
    // A field leaving its host, or hidden, lands its hover and focus motion (W5.4).
    void PropagateHost(ControlHost* host) noexcept override;
    void OnHidden() noexcept override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    [[nodiscard]] bool SupportsTextInput() const noexcept override;
    [[nodiscard]] bool AcceptsTypedText() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputViewportRect() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept override;
    [[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> GetTextInputRangeRects(const ControlHost& host,
                                                                                 size_t controlTextStartIndex,
                                                                                 size_t controlTextEndIndex) const override;
    [[nodiscard]] std::optional<size_t> HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept override;
    bool ExportTextInputState(TextInputState& outState) const override;
    bool ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange) override;
    // True when this class does not override ExportTextInputState or ImportTextInputState, so text input may share the
    // document with it instead of copying it through those virtuals (Shared input text). The default is true only for the
    // exact class; a derived class that keeps both virtuals may override it to return true and keep sharing.
    [[nodiscard]] virtual bool KeepsDefaultTextInputState() const noexcept;

private:
    // One undo or redo step (src/Controls/DxUi.TextEditHistory.h). Open: `text` is the whole text the step restores, shared
    // with the text it was captured from. Sealed: applying the step replaces `replacedLength` units at `position` with `text`.
    struct EditHistoryState
    {
        std::shared_ptr<const std::wstring> text;
        size_t position       = 0u;
        size_t replacedLength = 0u;
        bool sealed           = false;
        size_t caretIndex     = 0u;
        std::optional<size_t> selectionAnchorIndex;
        size_t firstVisibleLine = 0u;
    };

    enum class DirectEditMergeKind : uint8_t
    {
        None,
        InsertRun,
        BackspaceRun,
        DeleteRun,
    };

    // The field's own buffer unless masked; the caller's pointer keeps the text valid while it lays out or measures it.
    [[nodiscard]] std::shared_ptr<const std::wstring> GetDisplayText() const;
    [[nodiscard]] const std::wstring& Text() const noexcept;
    // Writable text for one edit that leaves it at most requiredUnits long (see MutableSharedText); valid until the field's text is next
    // replaced or shared.
    [[nodiscard]] std::wstring& MutableText(size_t requiredUnits);
    // Imports `state` with `text` as the document, adopting the buffer; state.text is not read.
    [[nodiscard]] bool ImportTextInputText(ControlHost& host, std::shared_ptr<const std::wstring> text, const TextInputState& state, bool notifyChange);
    [[nodiscard]] bool UsesMaskedDisplayText() const noexcept;
    [[nodiscard]] const std::vector<size_t>& GetMaskedSourceTextElementBoundaries() const noexcept;
    [[nodiscard]] size_t ControlTextIndexToDisplayTextIndex(size_t controlTextIndex) const noexcept;
    [[nodiscard]] size_t DisplayTextIndexToControlTextIndex(size_t displayTextIndex) const noexcept;
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> ControlTextRangeToDisplayTextRange(size_t controlTextStartIndex,
                                                                                              size_t controlTextEndIndex) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetTextRect() const noexcept;
    [[nodiscard]] bool IsClearButtonVisible() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetClearButtonRect() const noexcept;
    [[nodiscard]] bool IsPasswordRevealButtonVisible() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPasswordRevealButtonRect() const noexcept;
    // The multiline layout of `displayText` (GetDisplayText) wrapped at the text rectangle's width, retained with its line
    // metrics (_cachedMultilineLineMetrics) while the buffer, width, height, font role and format stay (W2.7). Null when no
    // layout can be made; the metrics are then empty.
    [[nodiscard]] wil::com_ptr<IDWriteTextLayout> GetOrCreateMultilineLayout(const ControlHost* host,
                                                                             const std::shared_ptr<const std::wstring>& displayText,
                                                                             const D2D1_RECT_F& textRect) const noexcept;
    // The height of "Ag" in the multiline format, for a field whose layout could not be made; kept per held format.
    [[nodiscard]] float GetMultilineFallbackLineHeightDip(const ControlHost* host) const noexcept;
    [[nodiscard]] wil::com_ptr<IDWriteTextLayout> GetOrCreateSingleLineLayout(
        const ControlHost* host, std::wstring_view text, float minimumWidthDip, float heightDip, DWRITE_READING_DIRECTION readingDirection) const noexcept;
    friend struct RetainedResourceAccess;
    void InvalidateSingleLineLayoutCache() const noexcept;
    void InvalidateMultilineLayoutCache() const noexcept;
    void EnsureCaretVisible(const ControlHost* host, float availableWidthDip) const noexcept;
    void EnsureMultilineCaretVisible(const ControlHost* host) noexcept;
    void ResetCaretBlink(ControlHost& host) noexcept;
    void SetCaretIndex(size_t caretIndex, bool extendSelection) noexcept;
    [[nodiscard]] bool HasSelection() const noexcept;
    [[nodiscard]] bool DeleteSelection() noexcept;
    [[nodiscard]] EditHistoryState CaptureEditHistoryState() const;
    // Restores the caret, selection and scroll state of `state`; the history has already put its text in place.
    void RestoreEditHistoryState(const EditHistoryState& state, bool textChanged) noexcept;
    void SecureClearStorage() noexcept;
    void RefreshAccessibilitySnapshot() const noexcept;
    void BeginEditTransactionMetric(const wchar_t* detail) noexcept;
    void FinishEditTransactionMetric() noexcept;
    void RegenerateConcealedMaskEpoch() const noexcept;
    [[nodiscard]] size_t GetConcealedMaskVisibleDotCount(size_t exactCount) const noexcept;
    void BreakDirectEditMerge() noexcept;
    void RecordUndoStateForDirectEdit(DirectEditMergeKind mergeKind = DirectEditMergeKind::None);
    [[nodiscard]] bool TryUndoDirectEdit() noexcept;
    [[nodiscard]] bool TryRedoDirectEdit() noexcept;
    void RemaskPasswordReveal() noexcept;
    void SelectAllText() noexcept;
    void SelectWordAt(size_t hitIndex) noexcept;
    [[nodiscard]] bool NotifyChanged();

    // Motion (W5.4): the frame's hover and focus progress (border and fill; the accent bar's opacity), one spring.micro field
    // each, defined in src/Controls/DxUi.TextInput.cpp. Allocated by the first state change that moves on a host and released
    // by the Tick that lands its last field; _motionRest always holds each field's target (bit per MotionField).
    enum class MotionField : uint8_t
    {
        Hover,
        Focus,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The field's progress at the host's animation clock (its target without the block).
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    // The field's target: 1 or 0.
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // Moves the field toward `on` (1) or off (0) under spring.micro: at once with no motion without a host, before the
    // first paint on it, when hidden or disabled, under MotionMode::Remove, and in High Contrast.
    void MoveMotion(MotionField field, bool on) noexcept;
    // Lands every field (a disabled or hidden field, or one leaving its host); the block goes at the next tick.
    void LandMotion() noexcept;

    friend struct SharedTextInputAccess;

    wchar_t _pendingLeadSurrogate = 0;
    // Never null. Shared with the host's text-input cache, the TSF store and undo history; replaced, never written, while
    // shared.
    std::shared_ptr<const std::wstring> _text;
    std::wstring _placeholder;
    FontRole _fontRole = FontRole::Body;
    std::shared_ptr<const std::function<void(std::wstring_view)>> _onTextChanged;
    std::shared_ptr<const std::function<void()>> _onSubmitted;
    std::shared_ptr<const std::function<bool(ControlHost& host, UINT virtualKey, UINT modifiers)>> _onPreviewKeyDown;
    std::shared_ptr<const std::function<void()>> _onBlur;
    size_t _caretIndex = 0;
    std::optional<size_t> _selectionAnchorIndex;
    std::optional<float> _preferredMultilineXOffsetDip;
    mutable float _horizontalScrollDip = 0.0f;
    // The ink the last Paint drew for the caret, or would draw while it is hidden (control coordinates). Unknown until a Paint
    // computes it and after one that does not (unfocused): a blink flip then repaints the whole control (W4.7).
    mutable D2D1_RECT_F _caretInkDip = {};
    mutable bool _caretInkKnown      = false;
    friend struct RetainedCacheAccess;
    mutable SingleLineTextLayoutCache _singleLineLayoutCache;
    // True once the single-line cache took text while the field was masked: its next drop wipes it even if unmasked since.
    mutable bool _singleLineLayoutCacheSecret = false;
    // A masked field's display text (its dots), kept per dot count so a paint reads it without building it again.
    mutable std::shared_ptr<const std::wstring> _maskedDisplayText;
    mutable std::vector<size_t> _maskedSourceTextElementBoundaries;
    mutable wil::com_ptr<IDWriteTextLayout> _cachedMultilineLayout;
    // The display buffer the layout was made from, observed without owning it: holding it would make an edit copy the text.
    mutable std::weak_ptr<const std::wstring> _cachedLayoutText;
    mutable size_t _cachedLayoutTextLength = 0u;
    // Held, not borrowed (as SingleLineTextLayoutCache::textFormat): a new typography revision is a new format.
    mutable wil::com_ptr<IDWriteTextFormat> _cachedLayoutFormat;
    mutable std::vector<DWRITE_LINE_METRICS> _cachedMultilineLineMetrics;
    mutable D2D1_SIZE_F _cachedLayoutSize = D2D1::SizeF(0.0f, 0.0f);
    mutable FontRole _cachedLayoutRole    = FontRole::Body;
    mutable bool _multilineLayoutDirty    = true;
    mutable wil::com_ptr<IDWriteTextFormat> _cachedFallbackLineHeightFormat;
    mutable float _cachedFallbackLineHeightDip = 20.0f;
    size_t _multilineFirstVisibleLine          = 0u;
    float _multilineWheelDeltaRemainder        = 0.0f;
    bool _multiline                            = false;
    bool _readOnly                             = false;
    bool _masked                               = false;
    TextInputScope _inputScope                 = TextInputScope::Default;
    PasswordRevealMode _passwordRevealMode     = PasswordRevealMode::Peek;
    PasswordRevealState _passwordRevealState   = PasswordRevealState::Hidden;
    PasswordMaskLengthPolicy _maskLengthPolicy = PasswordMaskLengthPolicy::Exact;
    std::wstring _passwordRevealAccessibleName = L"Show password";
    struct PasswordRevealSubcontrolState final
    {
        bool hovered         = false;
        bool pressed         = false;
        bool keyboardFocused = false;

        [[nodiscard]] bool HasVisualHighlight() const noexcept
        {
            return hovered || pressed || keyboardFocused;
        }
        void ResetInteraction() noexcept
        {
            hovered         = false;
            pressed         = false;
            keyboardFocused = false;
        }
    };
    struct ConcealedMaskState final
    {
        uint64_t epoch     = 0u;
        size_t bucketStart = 0u;
        size_t bucketEnd   = 0u;
        size_t visibleDots = 0u;
        bool valid         = false;

        void ResetBucket() noexcept
        {
            bucketStart = 0u;
            bucketEnd   = 0u;
            visibleDots = 0u;
            valid       = false;
        }
    };

    mutable ConcealedMaskState _concealedMask;
    bool _dragSelecting      = false;
    bool _clearButtonHovered = false;
    bool _clearButtonEnabled = true;
    PasswordRevealSubcontrolState _passwordRevealInteraction;
    uint8_t _motionRest = 0u; // W5.4: bit per MotionField, its target
    std::optional<D2D1_COLOR_F> _caretColorOverride;
    float _textPaddingLeftDip              = 8.0f;
    float _textPaddingRightDip             = 8.0f;
    float _textPaddingTopDip               = 4.0f;
    float _textPaddingBottomDip            = 4.0f;
    bool _hasExplicitHorizontalTextPadding = false;
    bool _hasExplicitVerticalTextPadding   = false;
    SingleLineSelectionClickSequence _selectionClickSequence;
    std::unique_ptr<Motion, MotionDeleter> _motion; // W5.4: held only while a field moves
    std::vector<EditHistoryState> _undoHistory;
    std::vector<EditHistoryState> _redoHistory;
    DirectEditMergeKind _directEditMergeKind = DirectEditMergeKind::None;
    std::optional<std::chrono::steady_clock::time_point> _pendingEditTransactionStartedAt;
    const wchar_t* _pendingEditTransactionDetail = L"";

    static constexpr size_t kMaxEditHistoryEntries = 64u;
};
#pragma warning(pop)

// A popup's retained surface objects (W2.4; src/Controls/DxUi.Internal.h): private to the library.
struct PopupSurfaceCache;
namespace Detail
{
// Not final: an empty deleter that is not final keeps the owning pointer one pointer wide.
struct PopupSurfaceCacheDeleter
{
    void operator()(PopupSurfaceCache* cache) const noexcept;
};
} // namespace Detail

// The view's overlay backdrop scratch (W5.12; src/Controls/DxUi.Internal.h): private to the library.
struct SurfaceBackdropCache;
namespace Detail
{
struct SurfaceBackdropCacheDeleter
{
    void operator()(SurfaceBackdropCache* cache) const noexcept;
};
} // namespace Detail

// A native host's compositor layers in composition presentation mode (W5.9; src/Controls/DxUi.CompositionLayers.h): private
// to the library.
struct CompositionLayers;
namespace Detail
{
struct CompositionLayersDeleter
{
    void operator()(CompositionLayers* layers) const noexcept;
};
} // namespace Detail

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ComboBox : public Control
{
    friend struct HeldPressAccess;

public:
    struct Item
    {
        std::wstring value;
        std::wstring display;
    };

    ComboBox();

    void SetVariant(ComboBoxVariant variant) noexcept;
    [[nodiscard]] ComboBoxVariant GetVariant() const noexcept;
    void SetChromeVisible(bool visible) noexcept;
    [[nodiscard]] bool IsChromeVisible() const noexcept;
    // Override the default kComboBoxMaxVisibleItems cap for this instance.
    // Pass 0 to restore the default.
    void SetMaxVisibleItems(size_t maxItems) noexcept;
    // Owned per-instance translation; empty restores the English default. Open popup layout is refreshed.
    void SetNoMatchesText(std::wstring text);
    [[nodiscard]] std::wstring_view GetNoMatchesText() const noexcept;
    // Per-instance row minimum in DIPs, including paint, hit testing and scrolling. Zero restores the theme default.
    // Finite values in [0, 4096] are accepted; invalid values leave the current setting unchanged.
    void SetMinimumPopupItemHeight(float heightDip) noexcept;
    [[nodiscard]] float GetMinimumPopupItemHeight() const noexcept;
    void SetEditable(bool editable) noexcept;
    [[nodiscard]] bool IsEditable() const noexcept;
    void SetAutoOpenOnTextInput(bool autoOpen) noexcept;
    [[nodiscard]] bool GetAutoOpenOnTextInput() const noexcept;
    void SetItems(std::vector<Item> items);
    [[nodiscard]] std::span<const Item> GetItems() const noexcept;
    void SetSelectedIndex(std::optional<size_t> selectedIndex) noexcept;
    [[nodiscard]] std::optional<size_t> GetSelectedIndex() const noexcept;
    [[nodiscard]] std::wstring_view GetSelectedValue() const noexcept;
    [[nodiscard]] std::wstring_view GetDisplayedText() const noexcept;
    void SetText(std::wstring text);
    void SetTextAndNotify(std::wstring text);
    [[nodiscard]] std::wstring_view GetText() const noexcept;
    void SetEditableSelectionRange(size_t selectionStart, size_t selectionEnd) noexcept;
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> GetEditableSelectionRange() const noexcept;
    void SetPlaceholder(std::wstring text);
    void SetOnTextChanged(std::function<void(std::wstring_view)> onTextChanged);
    void SetOnSelectionChanged(std::function<void(size_t)> onSelectionChanged);
    void SetOnSubmitted(std::function<void()> onSubmitted);
    void SetOnPopupRequested(std::function<bool()> onPopupRequested);
    [[nodiscard]] bool IsPopupOpen() const noexcept;
    [[nodiscard]] bool DebugIsPopupOpen() const noexcept;
    [[nodiscard]] std::optional<size_t> DebugGetHoveredPopupIndex() const noexcept;
    // W5.4: the popup's rows whose item highlight fades, and an item's highlight (0 none, 1 the highlight) on the host's
    // animation clock while it fades.
    [[nodiscard]] size_t DebugGetFadingPopupHighlightCount() const noexcept;
    [[nodiscard]] std::optional<float> DebugGetPopupHighlightProgress(size_t itemIndex) const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetPopupBounds() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetPopupItemRect(size_t popupListIndex, const ControlHost* host = nullptr) const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetPopupItemTextRect(size_t popupListIndex, const ControlHost* host = nullptr) const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetEditableTextRect() const noexcept;
    [[nodiscard]] bool DebugGetEditablePaintState(const ControlHost& host, ComboBoxDebugEditablePaintState& out) const noexcept;
    [[nodiscard]] bool DebugIsCaretVisible() const noexcept;
    [[nodiscard]] size_t HitTestEditableCaretIndex(const ControlHost& host, D2D1_POINT_2F point) const noexcept;

    void Paint(ControlHost& host) const override;
    void PaintOverlay(ControlHost& host) const override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnChar(ControlHost& host, wchar_t ch, UINT modifiers) override;
    bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnCopy(ControlHost& host) override;
    bool OnSelectAll(ControlHost& host) override;
    // A box leaving its host, or hidden, lands its field's hover, open and focus motion (W5.4).
    void PropagateHost(ControlHost* host) noexcept override;
    void OnHidden() noexcept override;

    [[nodiscard]] D2D1_RECT_F GetHitBounds() const noexcept override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] bool MeasureDependsOnMaximum() const noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnBoundsChanged() noexcept override;
    [[nodiscard]] Control* HitTestOverlay(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTestOverlay(D2D1_POINT_2F point) const override;
    bool DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point) override;
    [[nodiscard]] bool SupportsTextInput() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputViewportRect() const noexcept override;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetTextInputCaretRect(const ControlHost& host, size_t controlTextIndex) const noexcept override;
    [[nodiscard]] std::optional<std::vector<D2D1_RECT_F>> GetTextInputRangeRects(const ControlHost& host,
                                                                                 size_t controlTextStartIndex,
                                                                                 size_t controlTextEndIndex) const override;
    [[nodiscard]] std::optional<size_t> HitTestTextInputPoint(const ControlHost& host, D2D1_POINT_2F point) const noexcept override;
    bool ExportTextInputState(TextInputState& outState) const override;
    bool ImportTextInputState(ControlHost& host, const TextInputState& state, bool notifyChange) override;
    // True when this class does not override ExportTextInputState or ImportTextInputState, so text input may share the
    // document with it instead of copying it through those virtuals (Shared input text). The default is true only for the
    // exact class; a derived class that keeps both virtuals may override it to return true and keep sharing.
    [[nodiscard]] virtual bool KeepsDefaultTextInputState() const noexcept;

private:
    // One undo or redo step, as TextField's (src/Controls/DxUi.TextEditHistory.h).
    struct EditHistoryState
    {
        std::shared_ptr<const std::wstring> text;
        size_t position       = 0u;
        size_t replacedLength = 0u;
        bool sealed           = false;
        size_t caretIndex     = 0u;
        std::optional<size_t> selectionAnchorIndex;
        float horizontalScrollDip = 0.0f;
    };

    [[nodiscard]] const std::wstring& Text() const noexcept;
    // Writable text for one edit that leaves it at most requiredUnits long (see MutableSharedText); valid until the text is next
    // replaced or shared.
    [[nodiscard]] std::wstring& MutableText(size_t requiredUnits);
    // Imports `state` with `text` as the document, adopting the buffer; state.text is not read.
    [[nodiscard]] bool ImportTextInputText(ControlHost& host, std::shared_ptr<const std::wstring> text, const TextInputState& state, bool notifyChange);
    // The text the popup filters by and the selection matches: the committed text while a composition preview shows.
    [[nodiscard]] const std::wstring& FilterText() const noexcept;
    // Takes the shown text as committed when a composition ended without restoring its preview.
    void SettlePreview(const ControlHost* host) noexcept;
    [[nodiscard]] std::optional<size_t> GetHighlightedPopupIndex() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetEditableTextRect() const noexcept;
    [[nodiscard]] wil::com_ptr<IDWriteTextLayout> GetOrCreateSingleLineLayout(
        const ControlHost* host, std::wstring_view text, float minimumWidthDip, float heightDip, DWRITE_READING_DIRECTION readingDirection) const noexcept;
    friend struct RetainedResourceAccess;
    void InvalidateSingleLineLayoutCache() const noexcept;
    float EnsureEditableCaretVisible(const ControlHost* host, float availableWidthDip) const noexcept;
    void ResetEditableCaretBlink(ControlHost& host) noexcept;
    void SetEditableCaretIndex(size_t caretIndex, bool extendSelection) noexcept;
    [[nodiscard]] bool HasEditableSelection() const noexcept;
    [[nodiscard]] bool DeleteEditableSelection() noexcept;
    void SelectAllEditableText() noexcept;
    void SelectEditableWordAt(size_t hitIndex) noexcept;
    [[nodiscard]] bool NotifyTextChanged() const;
    void RefreshAccessibilitySnapshot() const noexcept;
    [[nodiscard]] EditHistoryState CaptureEditHistoryState() const;
    void RestoreEditHistoryState(const EditHistoryState& state) noexcept;
    void RecordUndoStateForEditableEdit();
    [[nodiscard]] bool TryUndoEditableEdit() noexcept;
    [[nodiscard]] bool TryRedoEditableEdit() noexcept;
    void RefreshEditableTextAfterMutation(ControlHost& host);
    void OpenPopup(ControlHost& host) noexcept;
    void ClosePopup() noexcept;
    bool RequestPopup(ControlHost& host);
    void MaybeAutoOpenPopup(ControlHost& host) noexcept;
    void RebuildPopupItems(const ControlHost* host = nullptr) noexcept;
    void CommitSelection(ControlHost& host, size_t itemIndex, bool closePopup);
    void SyncEditableSelectionFromText() noexcept;
    void EnsurePopupSelectionVisible(const ControlHost* host = nullptr) noexcept;
    void ScrollPopupBy(int deltaItems, const ControlHost* host = nullptr) noexcept;
    void ResetPopupLayout() noexcept;
    // Places the popup (_popupBounds, _popupVisibleItemCount) from its inputs; an unchanged set of inputs keeps the last
    // placement. Paint, hit testing and input handlers call it once; the row getters below only read its result.
    void UpdatePopupLayout(const ControlHost* host = nullptr) const noexcept;
    // The popup width before a scrollbar is added: the field width, each filtered item's measured width with its padding
    // and insets, or the no-matches text. Reads the retained widths; measures only when they are stale.
    [[nodiscard]] float ComputePopupContentWidthDip(const ControlHost* host) const noexcept;
    // Drops the retained item widths and the popup placement (the retained-cache registry's ComboBox rows).
    void InvalidatePopupLayoutCaches() const noexcept;
    [[nodiscard]] bool HasPopupScrollbar() const noexcept;
    [[nodiscard]] size_t GetPopupItemCount() const noexcept;
    [[nodiscard]] size_t GetPopupVisibleItemCount() const noexcept;
    [[nodiscard]] size_t GetPopupRenderRowCount() const noexcept;
    [[nodiscard]] std::optional<size_t> GetPopupItemIndexAt(size_t popupListIndex) const noexcept;
    [[nodiscard]] std::optional<size_t> FindPopupListIndexForItem(size_t itemIndex) const noexcept;
    [[nodiscard]] std::optional<size_t> FindTypeaheadMatch(std::wstring_view prefix) const noexcept;
    [[nodiscard]] std::optional<size_t> HitTestPopupItem(D2D1_POINT_2F point) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupBounds() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupItemRect(size_t popupListIndex, const ControlHost* host = nullptr) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupItemTextRect(size_t popupListIndex, const ControlHost* host = nullptr) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupScrollbarRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupScrollbarThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetPopupScrollbarThumbHitRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetDropButtonRect() const noexcept;
    void DragPopupScrollbarThumb(D2D1_POINT_2F point) noexcept;

    // Motion (W5.4): the field's hover, open and focus progress, one spring.micro field each, and the open popup's fading item
    // highlights (spring.micro, a few slots), defined in src/Controls/DxUi.ComboBox.cpp. Allocated by the first state change
    // that moves on a host and released by the Tick that lands its last field; _motionRest always holds each field's target
    // (bit per MotionField).
    enum class MotionField : uint8_t
    {
        Hover,
        Open,
        Focus,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    friend struct ComboBoxMotionAccess;
    // The field's progress at the host's animation clock (its target without the block).
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    // The field's target: 1 or 0.
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // Moves the field toward `on` (1) or off (0) under spring.micro: at once with no motion without a host, before the
    // first paint on it, when hidden or disabled, under MotionMode::Remove, in High Contrast, and for the open look of the Edit
    // variant (which draws none).
    void MoveMotion(MotionField field, bool on) noexcept;
    // Lands every field (a disabled or hidden box, or one leaving its host); the block goes at the next tick.
    void LandMotion() noexcept;
    // The field's look as this box shows it at the host's clock, resolved for `variant`: the resolved style itself at rest,
    // its frame colors mixed by the hover, open and focus progress while they move (ComboBoxMotionAccess reads it).
    [[nodiscard]] ComboBoxVisualStyle ResolveShownStyle(const ControlHost& host, ComboBoxVariant variant, bool enabled) const noexcept;
    // A frame of that motion repaints the field alone (its bounds and reach), the popup open or not.
    void InvalidateFieldFrame(ControlHost& host) const noexcept;
    // A rectangle of the box or of its open popup (the box's parent's DIPs) repainted alone: declared, as a look that is drawn and
    // never published.
    void InvalidateOverlayRect(ControlHost& host, D2D1_RECT_F rect) const noexcept;
    // W5.4: the popup's item highlight fades out of the item it leaves and into the item it reaches (spring.micro), each a
    // progress in a slot of the motion block with its item, from `before` (the highlighted item before the change) to the item
    // highlighted now; their rows repaint alone. At once when the change lands (HighlightLandsAtOnce).
    void MoveHighlight(ControlHost& host, std::optional<size_t> before) noexcept;
    [[nodiscard]] bool HighlightLandsAtOnce(const ControlHost& host) const noexcept;
    // Lands every fading highlight (the popup closes or opens, its rows change); the caller repaints the popup.
    void LandHighlights() noexcept;
    // Repaints the row an item shows on, or a row of the list, as far as the open popup shows it.
    void InvalidatePopupItemRow(ControlHost& host, size_t itemIndex) const noexcept;
    void InvalidatePopupRow(ControlHost& host, size_t popupListIndex) const noexcept;
    // Asks the frames of the highlights the last paint drew fading.
    void RequestHighlightFrames(ControlHost& host) const noexcept;

    std::vector<Item> _items;
    friend struct SharedTextInputAccess;

    std::vector<size_t> _popupItemIndices;
    // Never null. Shared with the host's text-input cache, the TSF store and undo history; replaced, never written, while
    // shared.
    std::shared_ptr<const std::wstring> _text;
    // The committed text while a non-notifying (composition preview) import shows other text; null otherwise.
    std::shared_ptr<const std::wstring> _committedText;
    std::wstring _placeholder;
    std::wstring _noMatchesText;
    std::shared_ptr<const std::function<void(std::wstring_view)>> _onTextChanged;
    std::shared_ptr<const std::function<void(size_t)>> _onSelectionChanged;
    std::shared_ptr<const std::function<void()>> _onSubmitted;
    std::shared_ptr<const std::function<bool()>> _onPopupRequested;
    // Selection-only mode lookup prefix.
    std::wstring _typeaheadBuffer;
    std::vector<EditHistoryState> _undoHistory;
    std::vector<EditHistoryState> _redoHistory;
    std::optional<size_t> _selectedIndex;
    std::optional<size_t> _activePopupIndex;
    std::optional<size_t> _hoveredPopupIndex;
    size_t _caretIndex = 0u;
    std::optional<size_t> _selectionAnchorIndex;
    size_t _popupScrollIndex                   = 0u;
    float _popupWheelRemainder                 = 0.0f; // the part of an item's wheel share turned so far (W5.7)
    uint64_t _lastTypeaheadTickMs              = 0u;
    mutable float _editableHorizontalScrollDip = 0.0f;
    // As TextField::_caretInkDip (W4.7).
    mutable D2D1_RECT_F _caretInkDip = {};
    mutable bool _caretInkKnown      = false;
    friend struct RetainedCacheAccess;
    mutable SingleLineTextLayoutCache _singleLineLayoutCache;
    mutable D2D1_RECT_F _popupBounds      = D2D1::RectF();
    mutable size_t _popupVisibleItemCount = 0u;
    // The width of every item's display text (Body role, the single-line measure), measured once per items change and
    // per host typography revision; the maximum over the filtered items once per filter; the no-matches text once.
    struct PopupItemWidthCache
    {
        bool valid                  = false;
        const ControlHost* host     = nullptr;
        uint64_t typographyRevision = 0u;
        std::vector<float> itemWidthsDip;
        bool filteredValid = false;
        std::optional<float> filteredMaximum; // empty when no item passes the filter
        bool noMatchesValid     = false;
        float noMatchesWidthDip = 0.0f;
    };
    mutable PopupItemWidthCache _popupItemWidthCache;
    // Every input of the last placement UpdatePopupLayout computed; an equal set leaves the placement as it is.
    struct PopupLayoutCache
    {
        bool valid              = false;
        const ControlHost* host = nullptr;
        bool open               = false;
        size_t renderRowCount   = 0u;
        size_t popupItemCount   = 0u;
        size_t maximumRows      = 0u;
        // Field bounds, client bounds (scroll-adjusted), gap, row height and content width.
        std::array<float, 11u> geometry{};
        [[nodiscard]] bool operator==(const PopupLayoutCache&) const noexcept = default;
    };
    mutable PopupLayoutCache _popupLayoutCache;
    // The open popup's retained surface (W2.4): shadow passes, the backdrop's clip geometry and gradients (its blur is the view's
    // own surface, W5.12). Made at the first paint of an open popup, released when it closes.
    mutable std::unique_ptr<PopupSurfaceCache, Detail::PopupSurfaceCacheDeleter> _popupSurfaceCache;
    std::unique_ptr<Motion, MotionDeleter> _motion; // W5.4: held only while a field moves
    bool _dragPopupScrollbar = false;
    bool _dragSelecting      = false;
    bool _chromeVisible      = true;
    SingleLineSelectionClickSequence _selectionClickSequence;
    float _popupScrollbarDragOffsetDip = 0.0f;
    ComboBoxVariant _variant           = ComboBoxVariant::Modern;
    bool _editable                     = false;
    bool _autoOpenOnTextInput          = false;
    bool _open                         = false;
    uint8_t _motionRest                = 0u; // W5.4: bit per MotionField, its target
    // W5.4: the open popup has been painted since it opened (a highlight change before lands at once).
    mutable bool _popupPainted                     = false;
    wchar_t _pendingLeadSurrogate                  = 0;
    size_t _maxVisibleItemsOverride                = 0u;
    float _minimumPopupItemHeightDip               = 0.0f;
    static constexpr size_t kMaxEditHistoryEntries = 64u;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class TagPicker : public Panel
{
public:
    TagPicker();

    void SetOptions(std::wstring allLabel, std::vector<std::wstring> options);
    [[nodiscard]] std::span<const std::wstring> GetOptions() const noexcept;
    void SetSelectedValues(std::vector<std::wstring> values);
    [[nodiscard]] std::span<const std::wstring> GetSelectedValues() const noexcept;
    void SetInputText(std::wstring text);
    [[nodiscard]] std::wstring_view GetInputText() const noexcept;
    [[nodiscard]] bool SelectOption(std::wstring_view value);
    [[nodiscard]] bool CommitInput();
    [[nodiscard]] bool RemoveDisplayTag(size_t displayTagIndex);
    [[nodiscard]] size_t GetDisplayTagCount() const noexcept;
    [[nodiscard]] std::wstring_view GetDisplayTagText(size_t displayTagIndex) const noexcept;
    [[nodiscard]] float GetPreferredHeightDip(float widthDip) const noexcept;
    void SetOnSelectionChanged(std::function<void(std::span<const std::wstring>)> onSelectionChanged);

    void Paint(ControlHost& host) const override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    // The input box is the picker's own part and stays; other children (a derived picker's) can be taken or cleared.
    [[nodiscard]] std::unique_ptr<Control> TakeChild(size_t index) noexcept override;
    void ClearChildren() noexcept override;

#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] size_t DebugGetLaidOutDisplayTagCount() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetDisplayTagRect(size_t displayTagIndex) const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetInputRect() const noexcept;
    [[nodiscard]] ComboBox* DebugGetEmbeddedCombo() noexcept;
    [[nodiscard]] const ComboBox* DebugGetEmbeddedCombo() const noexcept;
#endif

protected:
    void OnBoundsChanged() noexcept override;
    [[nodiscard]] Control* HitTest(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTest(D2D1_POINT_2F point) const override;

private:
    struct DisplayTag
    {
        std::wstring text;
        std::wstring value;
        bool all = false;
    };

    void RefreshComboItems();
    void RebuildDisplayTags();
    void LayoutParts() noexcept;
    [[nodiscard]] float ComputePreferredHeightDip(float widthDip, const ControlHost* host) const noexcept;
    [[nodiscard]] float MeasureDisplayTagWidthDip(const DisplayTag& tag, float rowHeightDip, const ControlHost* host) const noexcept;
    [[nodiscard]] bool NotifySelectionChanged();
    [[nodiscard]] bool ContainsOption(std::wstring_view value) const noexcept;
    [[nodiscard]] bool ContainsSelectedValue(std::wstring_view value) const noexcept;
    [[nodiscard]] bool IsAllSelectionActive() const noexcept;
    [[nodiscard]] std::optional<size_t> FindOptionIndex(std::wstring_view value) const noexcept;
    [[nodiscard]] std::optional<size_t> FindBestInputMatch(std::wstring_view input) const noexcept;
    void PruneSelectedValues();

    // W5.4: the frame's fill and border move between their resting looks under spring.micro. Its hover is the picker's own
    // progress for the pointer over a tag, the padding or the inner box (one field, in a block held only while it moves); its
    // focus is the inner box's own focus field (ComboBoxMotionAccess), whose frames the picker follows.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnHidden() noexcept override;
    void PropagateHost(ControlHost* host) noexcept override;
    friend struct TagPickerHoverAccess;
    [[nodiscard]] bool FrameHoverWanted() const noexcept;
    void MoveFrameHover(bool hovered) noexcept;
    void LandFrameMotion() noexcept;
    // A frame of the frame's motion: the picker's bounds and the library's paint reach, one rectangle, the list open or not.
    void InvalidateFrameMotion(ControlHost& host) const noexcept;

    ComboBox* _combo = nullptr;
    std::wstring _allLabel;
    std::vector<std::wstring> _options;
    std::vector<std::wstring> _selectedValues;
    std::vector<DisplayTag> _displayTags;
    std::vector<D2D1_RECT_F> _tagRects;
    std::vector<D2D1_RECT_F> _tagRemoveRects;
    std::shared_ptr<const std::function<void(std::span<const std::wstring>)>> _onSelectionChanged;
    std::unique_ptr<Motion, MotionDeleter> _motion; // W5.4: held only while the frame's hover moves
    bool _syncingCombo = false;
    bool _frameHovered = false; // W5.4: the frame hover's target
    // A hover change the picker resolves at its next tick: one leaving the picker may be the pointer moving onto the inner box,
    // whose hover the host gives it after, and the box's own hover changes reach the picker at its paint (one that lands: at
    // once, TagPickerHoverAccess).
    mutable bool _frameHoverCheck   = false;
    mutable bool _frameFollowsFocus = false; // the picker repaints the frames of the inner box's focus motion
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class StatusStrip final : public Control
{
public:
    explicit StatusStrip(std::wstring text = {});

    struct Section
    {
        std::wstring text;
        float widthDip                  = 0.0f; // 0 = stretch to fill remaining space
        DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING;
        bool leadingEllipsis            = false;
    };

    void SetText(std::wstring text);
    [[nodiscard]] std::wstring_view GetText() const noexcept;
    void SetFontRole(FontRole fontRole) noexcept;
    void SetBlendWithWindowBackground(bool blend) noexcept;
    [[nodiscard]] bool GetBlendWithWindowBackground() const noexcept;
    void SetSections(std::vector<Section> sections);
    void SetSectionText(size_t index, std::wstring text);
    [[nodiscard]] size_t GetSectionCount() const noexcept;
    [[nodiscard]] std::wstring_view GetSectionText(size_t index) const noexcept;
    [[nodiscard]] DWRITE_TEXT_ALIGNMENT GetSectionAlignment(size_t index) const noexcept;
    [[nodiscard]] bool GetSectionLeadingEllipsis(size_t index) const noexcept;
    [[nodiscard]] static std::wstring DebugElideLeadingForWidth(
        const ControlHost* host, std::wstring_view text, FontRole fontRole, float widthDip, float heightDip) noexcept;

    void Paint(ControlHost& host) const override;

private:
    [[nodiscard]] static std::wstring ElideLeadingForWidth(
        const ControlHost* host, std::wstring_view text, FontRole fontRole, float widthDip, float heightDip) noexcept;

    std::wstring _text;
    std::vector<Section> _sections;
    FontRole _fontRole              = FontRole::Small;
    bool _blendWithWindowBackground = false;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class PopupLayer final : public Panel
{
public:
    void Paint(ControlHost& host) const override;
    void PaintOverlay(ControlHost& host) const override;

protected:
    [[nodiscard]] Control* HitTestOverlay(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTestOverlay(D2D1_POINT_2F point) const override;
};
#pragma warning(pop)

enum class StackOrientation : uint8_t
{
    Vertical,
    Horizontal,
};

struct LayoutConstraint
{
    float minExtent       = 0.0f;
    float preferredExtent = 0.0f;
    float maxExtent       = (std::numeric_limits<float>::max)();
};

[[nodiscard]] float ResolveConstrainedExtent(const LayoutConstraint& constraint, float availableExtent) noexcept;

// Layout helper that computes and applies SetBounds for children automatically.
// Children are arranged sequentially in the specified orientation. Each child gets
// the full cross-axis extent and a configurable main-axis extent (fixed height or
// auto-measured). Call ApplyLayout() after adding/removing children or when bounds change.
//
// Usage:
//   auto* stack = root->AddChild<StackPanel>();
//   stack->SetOrientation(StackOrientation::Vertical);
//   stack->SetGap(8.0f);
//   stack->SetPadding(12.0f, 12.0f, 12.0f, 12.0f);
//   auto* label = stack->AddChild<Label>(L"Title");
//   stack->SetChildExtent(label, 24.0f);  // 24 DIP tall
//   auto* edit = stack->AddChild<TextField>();
//   stack->SetChildExtent(edit, 32.0f);
//   stack->ApplyLayout();
//
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class StackPanel : public Panel
{
public:
    StackPanel() = default;

    void SetOrientation(StackOrientation orientation) noexcept;
    [[nodiscard]] StackOrientation GetOrientation() const noexcept;
    void SetGap(float gapDip) noexcept;
    [[nodiscard]] float GetGap() const noexcept;
    void SetPadding(float left, float top, float right, float bottom) noexcept;

    // Set the main-axis extent for a child (height for Vertical, width for Horizontal).
    // Must be called for each child before ApplyLayout().
    void SetChildExtent(const Control* child, float extentDip);

    // Compute and apply SetBounds on all children based on current bounds, orientation,
    // gap, padding, and child extents. Call after modifying children or this panel's bounds.
    void ApplyLayout();

    // Returns the total content extent (main axis) needed to fit all children + gaps + padding.
    [[nodiscard]] float GetContentExtent() const noexcept;

    // Layout transition (off by default). When on, a layout change made by ApplyLayout glides the children it moves from
    // where they were drawn to their new places on the design system's spatial spring, and a child shown for the first time
    // fades in and grows from 92 % at its place. Only the drawing moves: every child's bounds are final at the change, so hit
    // testing, focus, keyboard navigation and UI Automation use the final layout during the glide. Nothing glides at the
    // panel's first layout, when its size, the DPI, the flow direction or the density changed since the previous layout (the
    // new layout is drawn at once), nor while the panel is hidden or in no host. A child taken out (TakeChild) leaves a picture
    // of itself, made in that call, which the next ApplyLayout fades out where the child was drawn while the others glide; it
    // takes no input and is not in UI Automation, and the child may be destroyed at once. Where no picture can be made (before
    // the first glide, a picture over 16 MiB of the panel's pictures, a transform that is not a translation) the child
    // disappears at once. Under MotionMode::Remove every change is drawn at once and asks for no frame; under MotionMode::Reduce
    // a child added fades in at its final place and size, the others are at theirs at once, and a child taken out is gone at
    // once. Turning it off lands a glide in flight.
    void SetLayoutTransitionEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsLayoutTransitionEnabled() const noexcept;

private:
    void OnBoundsChanged() noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;

    StackOrientation _orientation = StackOrientation::Vertical;
    bool _layoutTransitionEnabled = false; // fills padding after the orientation: sizeof(StackPanel) does not grow
    float _gapDip                 = 0.0f;
    float _padLeft                = 0.0f;
    float _padTop                 = 0.0f;
    float _padRight               = 0.0f;
    float _padBottom              = 0.0f;
    uint64_t _layoutRevision      = 0u;
    // A child's extent lives as long as the child: a control created at a destroyed child's address never inherits it.
    struct ChildExtent final
    {
        const Control* child = nullptr;
        std::weak_ptr<int> lifetime;
        float extentDip = 0.0f;
    };
    std::vector<ChildExtent> _childExtents;
    [[nodiscard]] float FindChildExtent(const Control& child) const noexcept;
};
#pragma warning(pop)

enum class LabelPlacement : uint8_t
{
    Above,
    Beside,
};

enum class ValidationState : uint8_t
{
    None,
    Error,
};

// A presentation field owns stable label/editor/help/error controls. It never changes application values.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FormField final : public Panel
{
public:
    FormField();
    FormField(std::wstring id, std::wstring label);
    [[nodiscard]] std::wstring_view GetFieldId() const noexcept;
    void SetLabel(std::wstring text);
    void SetDescription(std::wstring text);
    HRESULT SetValidation(ValidationState state, std::wstring explanation) noexcept;
    HRESULT SetRequired(bool required) noexcept;
    HRESULT SetEditorPreferredSize(D2D1_SIZE_F sizeDip) noexcept;
    [[nodiscard]] Control* GetEditor() const noexcept;
    [[nodiscard]] Control* GetSemanticEditor() const noexcept;
    [[nodiscard]] Label* GetLabelControl() const noexcept;
    [[nodiscard]] ValidationState GetValidationState() const noexcept;
    template <typename TControl, typename... TArgs> TControl* AddEditor(TArgs&&... args)
    {
        if (GetEditor())
            return nullptr;
        const auto lifetime = GetLifetimeToken();
        auto* editor        = AddChild<TControl>(std::forward<TArgs>(args)...);
        if (! editor || lifetime.expired())
            return nullptr;
        if (FAILED(BindEditor(*editor)))
        {
            if (! lifetime.expired())
                RemoveFailedEditor(editor);
            return nullptr;
        }
        return editor;
    }
    HRESULT ApplyLayout(const ControlHost& host) noexcept;
    [[nodiscard]] uint64_t DebugGetMeasureCount() const noexcept;
    [[nodiscard]] std::unique_ptr<Control> TakeChild(size_t index) noexcept override;
    void ClearChildren() noexcept override;

protected:
    HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& desired) const noexcept override;
    HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept override;
    void OnBoundsChanged() noexcept override;

private:
    friend class FormPanel;
    HRESULT BindEditor(Control& editor) noexcept;
    void RemoveFailedEditor(Control* editor) noexcept;
    // An editor that left takes none of the field's semantics with it: no label relation, help text or automation id.
    static void ForgetEditor(Control& editor) noexcept;
    [[nodiscard]] bool IsPart(const Control* child) const noexcept;
    HRESULT SyncAccessibility() noexcept;
    // A text part is used only while the field still owns it, as the editor is: one moved out through GetChildren()
    // or destroyed is forgotten, never dereferenced. Re-resolved after every call that can run callbacks.
    [[nodiscard]] Label* LabelPart() const noexcept;
    [[nodiscard]] Label* DescriptionPart() const noexcept;
    [[nodiscard]] Label* ValidationPart() const noexcept;
    struct PartColumns
    {
        float labelLeft   = 0.0f;
        float labelRight  = 0.0f;
        float editorLeft  = 0.0f;
        float editorRight = 0.0f;
    };
    static HRESULT ResolvePartColumns(
        const D2D1_RECT_F& bounds, LabelPlacement placement, float labelWidthDip, bool rtl, float minimumEditorWidthDip, PartColumns& columns) noexcept;
    HRESULT MeasurePart(const Control* control, const MeasureContext& context, float widthDip, DesiredSize& desired) const noexcept;
    HRESULT MeasureSharedLabel(const MeasureContext& context, float widthDip, DesiredSize& desired) const noexcept;
    HRESULT MeasureParts(const MeasureContext& context,
                         const D2D1_RECT_F& bounds,
                         LabelPlacement placement,
                         float labelWidthDip,
                         std::array<DesiredSize, 4>& parts,
                         PartColumns* columns = nullptr) const noexcept;
    HRESULT MeasureForLayout(
        const MeasureContext& context, const D2D1_RECT_F& bounds, LabelPlacement placement, float labelWidthDip, DesiredSize& desired) const noexcept;
    struct PartLayout
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        uint64_t revision  = 0;
        bool visible       = false;
        D2D1_RECT_F before = {};
        D2D1_RECT_F bounds = {};
    };
    HRESULT StageLayout(const MeasureContext& context,
                        const D2D1_RECT_F& bounds,
                        LabelPlacement placement,
                        float labelWidthDip,
                        std::array<PartLayout, 4>& staged) const noexcept;
    bool ArePartsCurrent(const std::array<PartLayout, 4>& parts, size_t completed) const noexcept;
    HRESULT ApplyLayoutFor(const ControlHost& host, LabelPlacement placement, float labelWidthDip, const std::array<PartLayout, 4>* staged = nullptr) noexcept;
    friend struct LayoutScopeAccess; // the Debug layout verification keeps its measure count (W6.3)
    // The editor's last measured width (before the preferred size applies), which FormPanel reads to bound a shared label.
    mutable float _editorMeasuredWidthDip = 0.0f;
    mutable uint64_t _measureCount        = 0;
    mutable bool _measuring               = false;
    uint64_t _layoutRevision              = 0;
    std::wstring _fieldId;
    Label* _label       = nullptr;
    Label* _description = nullptr;
    Label* _validation  = nullptr;
    Control* _editor    = nullptr;
    std::weak_ptr<int> _labelLifetime;
    std::weak_ptr<int> _descriptionLifetime;
    std::weak_ptr<int> _validationLifetime;
    std::weak_ptr<int> _editorLifetime;
    D2D1_SIZE_F _editorPreferredSize = D2D1::SizeF(180.0f, 32.0f);
    LabelPlacement _labelPlacement   = LabelPlacement::Above;
    float _labelWidthDip             = 0.0f;
    ValidationState _validationState = ValidationState::None;
    bool _required                   = false;
};
#pragma warning(pop)

// Opt-in one/two-column form body. Fixed footer actions remain a separate sibling.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FormPanel final : public Panel
{
public:
    FormPanel();
    FormField* AddField(std::wstring id, std::wstring label);
    HRESULT SetColumns(size_t columns) noexcept;
    [[nodiscard]] size_t GetColumns() const noexcept;
    HRESULT SetLabelPlacement(LabelPlacement placement) noexcept;
    HRESULT SetGap(float horizontalDip, float verticalDip) noexcept;
    HRESULT SetPadding(float paddingDip) noexcept;
    HRESULT ApplyLayout(const ControlHost& host) noexcept;
    [[nodiscard]] D2D1_SIZE_F GetContentSize() const noexcept;
    [[nodiscard]] bool GetLayoutOverflow() const noexcept;
    [[nodiscard]] uint64_t DebugGetMeasureCount() const noexcept;

    // Layout transition (off by default). The same contract as StackPanel::SetLayoutTransitionEnabled: when on, a layout change
    // made by ApplyLayout glides the fields it moves (a field whose height grows moves the fields below it; with several columns,
    // the fields of the rows below its row, and a field that changes column) from where they were drawn to their new places
    // on the design system's spatial spring, and a field shown for the first time fades in and grows from 92 % at its place. Only
    // the drawing moves: every field's bounds are final at the change, so hit testing, focus, keyboard navigation and UI
    // Automation use the final layout during the glide. Nothing glides at the panel's first layout, when its size, the DPI, the flow
    // direction or the density changed since the previous layout (the new layout is drawn at once), nor while the panel is hidden
    // or in no host. A field taken out fades out where it was drawn, as a StackPanel's removed child does. Under
    // MotionMode::Remove every change is drawn at once and asks for no frame; under MotionMode::Reduce a field added fades in at
    // its final place and size, the others are at theirs at once, and a field taken out is gone at once. Turning it off lands a
    // glide in flight.
    void SetLayoutTransitionEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsLayoutTransitionEnabled() const noexcept;

protected:
    HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& desired) const noexcept override;
    HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept override;
    void OnBoundsChanged() noexcept override;

private:
    struct FieldLayout
    {
        FormField* field = nullptr;
        std::weak_ptr<int> lifetime;
        size_t logicalIndex = 0;
        uint64_t revision   = 0;
        D2D1_RECT_F before  = {};
        D2D1_RECT_F bounds  = {};
        std::array<FormField::PartLayout, 4> parts;
    };
    HRESULT BuildLayout(
        const MeasureContext& context, float widthDip, D2D1_POINT_2F origin, D2D1_SIZE_F& content, float& labelWidthDip, bool& overflow) const noexcept;
    friend struct LayoutScopeAccess; // the Debug layout verification sets the column memo aside for its fresh pass (W6.3)
    size_t _columns                = 1;
    LabelPlacement _labelPlacement = LabelPlacement::Above;
    float _horizontalGapDip        = 12.0f;
    float _verticalGapDip          = 12.0f;
    float _paddingDip              = 0.0f;
    mutable std::vector<FieldLayout> _scratch;
    mutable bool _buildingLayout            = false;
    mutable uint64_t _scratchRevision       = 0;
    mutable uint64_t _columnMeasureRevision = 0;
    mutable uint64_t _columnTypography      = 0;
    mutable const ControlHost* _columnHost  = nullptr;
    mutable float _columnContextWidth       = -1.0f;
    mutable float _columnOriginLeft         = 0.0f;
    mutable float _measuredColumnWidth      = 0.0f;
    uint64_t _layoutRevision                = 0;
    D2D1_SIZE_F _contentSize                = {};
    bool _overflow                          = false;
    bool _layoutTransitionEnabled           = false;
};
#pragma warning(pop)

struct MeasuredActionLayout
{
    float heightDip = 0.0f;
    size_t rowCount = 0;
};

enum class LayoutAlignment : uint8_t
{
    Start,
    Center,
    End,
    Stretch,
};

struct FlexChildOptions
{
    LayoutConstraints constraints;
    // An explicit measurement fallback, independent of the last arranged bounds. Required for an unsupported custom control.
    std::optional<D2D1_SIZE_F> explicitSizeDip;
    float grow                = 0.0f;
    LayoutAlignment alignment = LayoutAlignment::Stretch;
};

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class FlexPanel final : public Panel
{
public:
    static constexpr size_t kMaxLayoutChildren = 1'024u;
    FlexPanel();
    [[nodiscard]] HRESULT SetOrientation(StackOrientation orientation) noexcept;
    [[nodiscard]] StackOrientation GetOrientation() const noexcept;
    [[nodiscard]] HRESULT SetGap(float gapDip) noexcept;
    [[nodiscard]] float GetGap() const noexcept;
    [[nodiscard]] HRESULT SetPadding(float leftDip, float topDip, float rightDip, float bottomDip) noexcept;
    [[nodiscard]] HRESULT SetWrap(bool wrap) noexcept;
    [[nodiscard]] bool IsWrapping() const noexcept;
    [[nodiscard]] HRESULT SetChildOptions(const Control* child, const FlexChildOptions& options) noexcept;
    [[nodiscard]] HRESULT ApplyLayout(const ControlHost& host) noexcept;
    [[nodiscard]] D2D1_SIZE_F GetContentSize() const noexcept;
    [[nodiscard]] bool HasLayoutOverflow() const noexcept;
    [[nodiscard]] uint64_t DebugGetMeasureCount() const noexcept;
    void ClearChildren() noexcept override;
    // Each child keeps its options.
    size_t CompactChildren() noexcept override;

    // Layout transition (off by default). The same contract as StackPanel::SetLayoutTransitionEnabled: when on, a layout change
    // made by ApplyLayout glides the children it moves (also from one line to the next when wrapping) from where they were drawn to
    // their new places on the design system's spatial spring, and a child shown for the first time fades in and grows from 92 % at
    // its place. Only the drawing moves: every child's bounds are final at the change, so hit testing, focus, keyboard navigation
    // and UI Automation use the final layout during the glide. Nothing glides at the panel's first layout, when its size, the DPI,
    // the flow direction or the density changed since the previous layout (the new layout is drawn at once), nor while the panel
    // is hidden or in no host. A child taken out fades out where it was drawn, as a StackPanel's removed child does. Under
    // MotionMode::Remove every change is drawn at once and asks for no frame; under MotionMode::Reduce a child added fades in at
    // its final place and size, the others are at theirs at once, and a child taken out is gone at once. Turning it off lands a
    // glide in flight.
    void SetLayoutTransitionEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsLayoutTransitionEnabled() const noexcept;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] HRESULT PrepareIntrinsicLayout(const MeasureContext& context) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnHidden() noexcept override;
    void PropagateHost(ControlHost* host) noexcept override;

private:
    friend struct LayoutScopeAccess; // reads whether a child is arranged at a declared size (W6.3)
    struct ChildRecord
    {
        const Control* child = nullptr;
        std::weak_ptr<int> lifetime;
        FlexChildOptions options;
        // The child's desired size in the current pass; the child's own measure cache keeps it between passes.
        DesiredSize measured;
        bool visible = false;
        D2D1_RECT_F bounds{};
        D2D1_RECT_F entryBounds{};
        size_t line        = 0u;
        float arrangedMain = 0.0f;
    };
    struct LineRecord
    {
        float extent      = 0.0f;
        float crossExtent = 0.0f;
        size_t count      = 0u;
    };
    [[nodiscard]] HRESULT SynchronizeRecords() const noexcept;
    [[nodiscard]] HRESULT BuildLayout(const MeasureContext& context,
                                      const LayoutConstraints& constraints,
                                      DesiredSize& result,
                                      const std::optional<D2D1_RECT_F>& arrangementBounds = std::nullopt) const noexcept;
    StackOrientation _orientation = StackOrientation::Vertical;
    float _gapDip                 = 0.0f;
    D2D1_RECT_F _padding{};
    bool _wrap                    = false;
    bool _layoutTransitionEnabled = false;
    mutable std::vector<ChildRecord> _records;
    mutable std::vector<LineRecord> _lines;
    mutable uint64_t _measureCount    = 0u;
    mutable bool _buildingLayout      = false;
    mutable uint64_t _scratchRevision = 0;
    uint64_t _layoutRevision          = 0u;
    D2D1_SIZE_F _contentSize{};
    bool _layoutOverflow = false;
};
#pragma warning(pop)

// A collapsible section (UI_ControlsAndLayout.md, "Expander"): a header row (title, optional leading icon, optional trailing
// summary, the disclosure chevron) above one content child. The Expander itself is the header: focusable, toggled by a click
// on the header, Enter or Space, and exposed to UI Automation as a group with ExpandCollapse alone, named from its title,
// whose children are the content while it is expanded. The state changes at the toggle: the Expander's measured height is
// final at once (its header, plus the content's height when expanded) and the content leaves or joins navigation, input and
// UI Automation then; only the picture moves: the content is revealed or hidden by a clip and an opacity on spring.spatial,
// and the chevron turns with it. A collapsed content that has landed is hidden (the Expander owns its visibility): it is not
// measured, arranged, ticked, painted, hit, focused or in UI Automation. Collapsing moves the focus from the content to the
// header. The application lays the Expander out again in its changed callback, or a panel measures it; siblings below glide
// only in a panel whose layout transition is on (StackPanel, FlexPanel, FormPanel::SetLayoutTransitionEnabled), and move at
// once otherwise.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Expander final : public Panel
{
public:
    static constexpr float kHeaderHeightDip = 40.0f;

    explicit Expander(std::wstring title = {});

    // Replaces the content (the previous one is destroyed) with a new child the Expander owns as a Panel owns a child, and
    // returns it (null on failure). A content added while collapsed is hidden at once.
    template <typename TControl, typename... TArgs> TControl* SetContent(TArgs&&... args)
    {
        const std::weak_ptr<int> lifetime = GetLifetimeToken();
        ClearChildren();
        if (lifetime.expired())
            return nullptr;
        TControl* const content = Panel::AddChild<TControl>(std::forward<TArgs>(args)...);
        if (! content)
            return nullptr;
        // Arranging the content runs its OnBoundsChanged, which may destroy it or the Expander.
        const std::weak_ptr<int> contentLifetime = GetControlLifetimeToken(*content);
        if (! lifetime.expired())
            AdoptContent();
        return lifetime.expired() || contentLifetime.expired() ? nullptr : content;
    }
    [[nodiscard]] Control* GetContent() noexcept;
    [[nodiscard]] const Control* GetContent() const noexcept;

    void SetTitle(std::wstring title);
    [[nodiscard]] std::wstring_view GetTitle() const noexcept;
    // A Fluent glyph drawn before the title; empty for none.
    void SetLeadingIcon(std::wstring glyph);
    [[nodiscard]] std::wstring_view GetLeadingIcon() const noexcept;
    // Subdued text at the header's trailing side, before the chevron; empty for none.
    void SetSummary(std::wstring summary);
    [[nodiscard]] std::wstring_view GetSummary() const noexcept;
    // The content's height. Without one (the default) the content is measured at the Expander's width when it expands, when
    // GetLayoutHeight is asked and when a parent measures the Expander; a content that does not measure itself then takes 0. A finite height of 0 or more is
    // kept; another value is refused (E_INVALIDARG).
    [[nodiscard]] HRESULT SetContentHeight(std::optional<float> heightDip) noexcept;
    [[nodiscard]] std::optional<float> GetContentHeight() const noexcept;
    // The height of the final state: the header, plus the content's height when expanded (the measured height when no height
    // was set). What an application gives a StackPanel for this child in its changed callback.
    [[nodiscard]] float GetLayoutHeight() const noexcept;

    // The application's state: changes it, and moves the picture there (at once under reduced motion, before the first paint,
    // on a hidden or disabled Expander or without a host). It calls no callback.
    void SetExpanded(bool expanded) noexcept;
    [[nodiscard]] bool IsExpanded() const noexcept;
    // Caller-acknowledged mode (the disclosure contract): a toggle by the user or UI Automation calls the changed callback with
    // the state asked for and changes nothing; the application calls SetExpanded to accept it. Off by default: the Expander
    // changes its state itself, then calls the callback with the new state.
    void SetCallerAcknowledged(bool acknowledged) noexcept;
    [[nodiscard]] bool IsCallerAcknowledged() const noexcept;
    void SetOnExpandedChanged(std::function<void(bool expanded)> onExpandedChanged);
    // A toggle as the user asks it (a click, Enter, Space, UI Automation Expand or Collapse) through host, the host the user acts
    // in: refused (false) on a disabled or hidden Expander, through a host it is not in, and when the application moved it out
    // of its host during the toggle; a request for the current state does nothing and returns true.
    bool RequestExpanded(ControlHost& host, bool expanded);
#if DXUI_ENABLE_DIAGNOSTICS
    // The reveal progress at the host's clock (0 collapsed, 1 expanded) and whether it moves.
    [[nodiscard]] float DebugGetRevealProgress(const ControlHost& host) const noexcept;
    [[nodiscard]] bool DebugIsRevealMoving() const noexcept;
#endif

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    // The content (the first child) while expanded; none while collapsed (it leaves navigation and UI Automation at the toggle).
    [[nodiscard]] size_t GetLogicalChildCount() const noexcept override;
    [[nodiscard]] Control* GetLogicalChild(size_t index) noexcept override;
    [[nodiscard]] const Control* GetLogicalChild(size_t index) const noexcept override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    [[nodiscard]] Control* HitTest(D2D1_POINT_2F point) override;
    [[nodiscard]] const Control* HitTest(D2D1_POINT_2F point) const override;
    // The host, flow direction, density, hiding and DPI reach the content in every state (a collapsed content is no logical
    // child, so the panel's walks do not reach it).
    void PropagateHost(ControlHost* host) noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnDensityChanged() noexcept override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;
    void OnBoundsChanged() noexcept override;
    void OnHidden() noexcept override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    void OnCaptureLost(ControlHost& host) override;

private:
    using Panel::AddChild; // the content is set with SetContent
    // Motion (W5.15): the header's hover and focus ring on spring.micro, as a Button's; the reveal (clip, opacity and chevron) on
    // spring.spatial. Allocated by the first change that moves on a host, released by the Tick that lands the last field.
    enum class MotionField : uint8_t
    {
        Hover,
        Focus,
        Reveal,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The title's and the summary's trimmed text layouts, made at the first paint and kept while their text, width and DPI hold.
    struct HeaderTexts;
    struct HeaderTextsDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(HeaderTexts* texts) const noexcept;
    };
    void AdoptContent() noexcept;
    // Hides every child but the content (one added through the Panel base): at a content, a host joined and a toggle.
    void HideOtherChildren() noexcept;
    void PaintHeaderRow(ControlHost& host, const D2D1_RECT_F& header, const ButtonVisualStyle& style, float reveal) const noexcept;
    // Measures a content with no set height at the Expander's width while expanded (MeasureOverride measures it otherwise).
    void MeasureContentHeight() const noexcept;
    // Calls the function on every child from the index walked on: those the panel's walk of the logical children did not visit.
    template <typename Function> void ReachUnwalkedChildren(size_t walked, Function&& function) noexcept;
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // `landAtOnce`: the change lands with no motion whatever the host's policy (a collapse that does not move, CollapseMoves).
    void MoveMotion(MotionField field, bool on, bool landAtOnce = false) noexcept;
    // Whether a collapse moves: only in a direct parent whose layout transition is on.
    [[nodiscard]] bool CollapseMoves() const noexcept;
    void LandMotion() noexcept;
    // Hides the content once its hide has landed, shows it while it is expanded or moving.
    void SyncContentVisibility() noexcept;
    void ArrangeContent() noexcept;
    [[nodiscard]] D2D1_RECT_F HeaderRect() const noexcept;
    // Repaints the header alone (its hover, press or focus ring), with the focus ring's reach when `ring`.
    void InvalidateHeader(ControlHost& host, bool ring) const noexcept;
    [[nodiscard]] float ContentHeight() const noexcept;
    [[nodiscard]] bool ContentHoldsFocus(const ControlHost& host) const noexcept;

    std::wstring _title;
    std::wstring _leadingIcon;
    std::wstring _summary;
    std::shared_ptr<const std::function<void(bool)>> _onExpandedChanged;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    mutable std::unique_ptr<HeaderTexts, HeaderTextsDeleter> _headerTexts;
    std::optional<float> _contentHeightDip;
    mutable float _measuredContentHeightDip = 0.0f;
    bool _expanded                          = false;
    bool _callerAcknowledged                = false;
    bool _pressed                           = false;
    uint8_t _motionRest                     = 0u; // bit per MotionField, its target
};
#pragma warning(pop)

// Allocation-free ordered flow, in local DIPs. Call on layout invalidation, then apply the same
// rectangles to the controls. Text measurement and minimum target sizes belong to the caller.
// Sizes must fit availableWidthDip; measure an overlong label wrapped before arranging it.
// {0,0} omits a hidden action without changing its array index. Rows are top-aligned.
// Invalid/nonfinite sizes, overflow or insufficient output capacity leave ALL outputs unchanged.
[[nodiscard]] HRESULT ArrangeMeasuredActions(std::span<const D2D1_SIZE_F> sizes,
                                             float availableWidthDip,
                                             D2D1_SIZE_F gapsDip,
                                             std::span<D2D1_RECT_F> bounds,
                                             MeasuredActionLayout& result,
                                             FlowDirection direction = FlowDirection::LeftToRight) noexcept;

// Scrollable container with a vertical scrollbar. Children are positioned in "content space"
// starting at the panel's top. When content exceeds the viewport, a scrollbar appears and the
// visible portion is clipped. ScrollPanel intercepts all mouse events and translates coordinates
// to content space before dispatching to children.
//
// Usage:
//   auto* scroll = root->AddChild<ScrollPanel>();
//   auto* stack = scroll->AddChild<StackPanel>();
//   stack->SetOrientation(StackOrientation::Vertical);
//   stack->SetGap(8.0f);
//   auto* label = stack->AddChild<Label>(L"Title");
//   stack->SetChildExtent(label, 24.0f);
//   // After layout:
//   scroll->SetBounds(viewportRect);
//   D2D1_RECT_F contentRect = { viewportRect.left, viewportRect.top,
//       viewportRect.right - scroll->GetScrollbarThickness(), viewportRect.top + 99999.0f };
//   stack->SetBounds(contentRect);
//   stack->ApplyLayout();
//   scroll->SetContentHeight(stack->GetContentExtent());
//
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ScrollPanel : public Panel
{
    friend struct ControlCaptureAccess;
    friend struct HeldPressAccess;

public:
    ScrollPanel() = default;

    void ClearChildren() noexcept override;

    void SetContentHeight(float heightDip) noexcept;
    [[nodiscard]] float GetContentHeight() const noexcept;

    [[nodiscard]] float GetScrollOffset() const noexcept;
    void SetScrollOffset(float offsetDip) noexcept;
    void ScrollToTop() noexcept;

    void SetScrollStepDip(float stepDip) noexcept;
    void SetInternalScrollbarEnabled(bool enabled) noexcept;
    void SetOnScrollChanged(std::function<void(float)> callback) noexcept;

    [[nodiscard]] bool NeedsScrollbar() const noexcept;
    [[nodiscard]] float GetScrollbarThickness() const noexcept;
    [[nodiscard]] bool IsInternalScrollbarEnabled() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetViewportRect() const noexcept;
    [[nodiscard]] bool DebugGetScrollbarThumbHitRect(D2D1_RECT_F& out) const noexcept;

    // Control overrides
    void Paint(ControlHost& host) const override;
    void PaintOverlay(ControlHost& host) const override;
    Control* HitTest(D2D1_POINT_2F point) override;
    const Control* HitTest(D2D1_POINT_2F point) const override;
    Control* HitTestOverlay(D2D1_POINT_2F point) override;
    const Control* HitTestOverlay(D2D1_POINT_2F point) const override;
    bool DismissOverlayOnPointerDown(ControlHost& host, D2D1_POINT_2F point) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseTripleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseMiddleUp(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    void OnCaptureLost(ControlHost& host) override;
    // The cursor of the child the pointer's events would go to (the captured inner child, else the overlay child, else the
    // child under the point), asked at that child's own point; the panel's scrollbar and empty content give the default.
    [[nodiscard]] WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept override;
    // W5.7: advances the wheel spring, the fling and the rubber band's bounce (through Panel::Tick). A subclass that overrides
    // Tick must call its base class's Tick (ScrollPanel::Tick or Panel::Tick); one that calls neither stops the panel's
    // scroll motion: a wheel notch, a fling or a bounce then never moves the content and never lands.
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

protected:
    // A viewport resize re-clamps the scroll offset (and reports a moved offset) whoever sets the content height afterwards.
    void OnBoundsChanged() noexcept override;
    // End the forwarded gesture before refusal checks and hover after committed removal.
    void OnDescendantDetaching(Control& subtree) noexcept override;
    void OnDescendantDetached(Control& subtree) noexcept override;

private:
    float _contentHeightDip        = 0.0f;
    float _scrollOffsetDip         = 0.0f;
    float _scrollStepDip           = 40.0f;
    bool _internalScrollbarEnabled = true;

    bool _dragThumb           = false;
    float _dragThumbOffsetDip = 0.0f;

    enum class HotPart : uint8_t
    {
        None,
        Track,
        Thumb
    };
    HotPart _scrollbarHotPart = HotPart::None;

    // Inner observers keep the lifetime they were taken with: a child that leaves by any path (TakeChild, a callback
    // that clears the panel, destruction) is forgotten, never dereferenced.
    Control* _innerHoveredChild  = nullptr;
    Control* _innerCapturedChild = nullptr;
    std::weak_ptr<int> _innerHoveredLifetime;
    std::weak_ptr<int> _innerCapturedLifetime;
    // The button whose press began the forwarded gesture; only its release ends it.
    bool _innerCaptureRightButton  = false;
    uint64_t _innerCaptureRevision = 0u;

    void SetInnerHovered(Control* child) noexcept;
    void SetInnerCaptured(Control* child, bool rightButton = false) noexcept;
    [[nodiscard]] Control* LiveInnerHovered() noexcept;
    [[nodiscard]] Control* LiveInnerCaptured() const noexcept;
    // Whether the host's pointer capture still carries this panel's gesture: it is this panel's, or an enclosing
    // panel's that forwards to it. A capture released without a capture-loss callback (a child's Escape) ended it.
    [[nodiscard]] bool HostCaptureCarriesGesture(const ControlHost& host) const noexcept;
    // A press and a double-click take one path: the child under the pointer receives its own kind of event, and the
    // scrollbar treats both as a press.
    bool DispatchPress(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers, unsigned clickCount);

    [[nodiscard]] float GetScrollableExtent() const noexcept;
    [[nodiscard]] bool UsesInternalScrollbar() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetScrollbarTrackRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetScrollbarThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetScrollbarThumbHitRect() const noexcept;
    void ClampScrollOffset() noexcept;
    [[nodiscard]] bool NotifyScrollChanged(float previousOffsetDip, bool reportChange = true) noexcept;
    [[nodiscard]] D2D1_POINT_2F ToContentSpace(D2D1_POINT_2F viewportPoint) const noexcept;
    Control* FindChildAtContent(D2D1_POINT_2F contentPoint);
    Control* FindOverlayChildAtContent(D2D1_POINT_2F contentPoint);
    [[nodiscard]] const Control* FindOverlayChildAtContent(D2D1_POINT_2F contentPoint) const;
    void UpdateInnerHover(ControlHost& host, D2D1_POINT_2F viewportPoint);

    // Scrolling feel (W5.7; UI_InputAndAccessibility.md, "Scrolling feel"): the wheel spring, a touch or pen pan with its
    // fling and rubber band. Each hook runs before the existing handling and returns true when it consumed the event.
    friend struct Detail::ScrollFeelAccess;
    std::unique_ptr<Detail::ScrollFeel, Detail::ScrollFeelDeleter> _scrollFeel;
    void ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton) noexcept;
    void AfterScrollPanPress(ControlHost& host) noexcept;
    [[nodiscard]] bool ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept;
    [[nodiscard]] bool FinishScrollPan(ControlHost& host, bool lifted) noexcept;
    [[nodiscard]] bool WheelScrollMotion(ControlHost& host, float wheelDelta) noexcept;
    // Writes the motion's offset at the host's clock (rubber band included), reports it and asks for the next frame while
    // it moves.
    void ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept;

    std::shared_ptr<const std::function<void(float)>> _onScrollChanged;
    [[msvc::no_unique_address]] Detail::AccessibilityKindTag _accessibilityKindTag{*this, Detail::AccessibilityControlKind::ScrollPanel};
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class TooltipLayer final : public Control
{
public:
    TooltipLayer() = default;
    bool SetTooltip(std::wstring text, const D2D1_POINT_2F& originDip);
    bool Inspect(std::wstring text, const D2D1_POINT_2F& originDip);
    [[nodiscard]] bool IsInspecting() const noexcept;
    [[nodiscard]] bool IsDismissGestureActive() const noexcept;
    bool HandleInspectionKey(ControlHost& host, UINT virtualKey) noexcept;
    bool HandleInspectionPointer(ControlHost& host, UINT message, D2D1_POINT_2F point, float wheelDelta = 0.0f) noexcept;
    bool SetTooltipDelayed(std::wstring text, const D2D1_POINT_2F& originDip, uint64_t nowTickMs, uint64_t delayMs);
    bool BeginHideDelay(uint64_t nowTickMs, uint64_t delayMs = 100u) noexcept;
    bool CancelHideDelay() noexcept;
    bool Clear() noexcept;
    [[nodiscard]] bool HasTooltip() const noexcept;
    [[nodiscard]] std::wstring_view GetTooltipText() const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] std::wstring_view DebugGetPendingTooltipText() const noexcept;
    [[nodiscard]] D2D1_RECT_F DebugGetBoundsDip(const ControlHost& host) const noexcept;
    [[nodiscard]] bool DebugIsInspectionFinalGlyphVisible(const ControlHost& host) const noexcept;
#endif

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    void OnHostDpiChanged(ControlHost& host) noexcept override;

private:
    struct LayoutCache final
    {
        wil::com_ptr<IDWriteTextLayout> layout;
        D2D1_RECT_F bounds          = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
        D2D1_RECT_F clientBounds    = D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f);
        float textHeightDip         = 0.0f;
        FlowDirection flowDirection = FlowDirection::LeftToRight;
        bool valid                  = false;
    };

    friend struct RetainedResourceAccess;
    // Deadlines (W3.3; Specs/Rendering/Rendering_Win32Host.md, "Tooltip deadlines"). The layer waits for at most one
    // deadline at a time: the show of a pending tooltip or the hide of a shown one. The host that owns the layer reads it
    // from here; it is never stored anywhere else, so a deadline whose waiting mode has ended no longer exists.
    friend class ControlHost;
    friend class EmbeddedHost; // its paint pass draws the layer while its picture shows (HasPicture)
    struct PendingDeadline final
    {
        bool show          = false; // the show of a pending tooltip; false: the hide of a shown one
        uint64_t dueTickMs = 0u;
    };
    [[nodiscard]] std::optional<PendingDeadline> GetPendingDeadline() const noexcept;
    // The picture's fade (W5.4; Specs/UI/UI_ControlsAndLayout.md, "The tooltip's fade"): the host's own layer alone fades what it
    // draws in at a show and out at a hide, under curve.fade, while its state changes at once. A layer placed in a control tree
    // has no owner and shows and hides at once. The block exists only while a fade moves: it holds the opacity and, for a fade
    // out, the picture the hide took from the state (its text and its layout cache), released when the fade lands.
    explicit TooltipLayer(ControlHost& owner) noexcept : _fadeOwner(&owner)
    {
    }
    struct Fade;
    struct FadeDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Fade* fade) const noexcept;
    };
    // Whether the fade animates now: the owner's motion policy allows it and the owner presents frames.
    [[nodiscard]] bool FadeAnimates() const noexcept;
    // A hide of the shown text: keeps the picture for the fade out when the fade animates; returns whether it did.
    bool KeepLeavingPicture() noexcept;
    // The picture follows the state (HasTooltip) from the opacity it shows: a start under curve.fade, or a landing.
    void FollowPicture(bool land = false) noexcept;
    // Lands a moving fade at its target and releases the block (a hidden or detached owner, a DPI change).
    void LandFade() noexcept;
    [[nodiscard]] bool IsFading() const noexcept;
    // Whether anything is drawn: the state shows, or a fade out still draws the picture it kept.
    [[nodiscard]] bool HasPicture() const noexcept;
    // The drawn opacity at the host's clock (sampled for paint).
    [[nodiscard]] float PictureOpacity(const ControlHost& host) const noexcept;
    // A fade out's kept layout and the length of its text (retained-resource statistics); null otherwise.
    [[nodiscard]] IDWriteTextLayout* LeavingLayout(size_t& textLength) const noexcept;
    // The rectangle the picture draws in (DIPs of the view); empty when nothing is drawn.
    [[nodiscard]] D2D1_RECT_F PictureBoundsDip(const ControlHost& host) const noexcept;
    // One frame of a moving fade at `nowTickMs`, which lands it at its end: returns the rectangle the frame repaints (the
    // picture's, the same before and after it), which the host adds to its paint region.
    [[nodiscard]] D2D1_RECT_F AdvanceFade(ControlHost& host, uint64_t nowTickMs) noexcept;
    void InvalidateLayoutCache() noexcept;
    [[nodiscard]] bool EnsureLayoutCache(const ControlHost& host) const noexcept;
    [[nodiscard]] D2D1_RECT_F ComputeBoundsDip(const ControlHost& host) const noexcept;
    void ScrollInspection(ControlHost& host, float offsetDip) noexcept;
    std::wstring _text              = std::wstring(0u, L' ');
    std::wstring _pendingText       = std::wstring(0u, L' ');
    D2D1_POINT_2F _originDip        = D2D1::Point2F();
    D2D1_POINT_2F _pendingOriginDip = D2D1::Point2F();
    enum class Mode : uint8_t
    {
        Hidden,
        ShowScheduled,
        VisiblePassive,
        VisibleHideScheduled,
        Inspecting,
        InspectingDrag,
        AwaitingDismissUp,
    };

    friend struct RetainedCacheAccess;
    mutable LayoutCache _layoutCache{};
    mutable float _scrollOffsetDip = 0.0f;
    Mode _mode                     = Mode::Hidden;
    bool _pictureShown             = false; // the picture at rest: shown (opacity 1) or not; read while no fade moves
    UINT _dismissGestureUpMessage  = 0u;
    float _inspectionDragY         = 0.0f;
    uint64_t _deadlineTickMs       = 0u;
    ControlHost* _fadeOwner        = nullptr;
    std::unique_ptr<Fade, FadeDeleter> _fade;
};
#pragma warning(pop)

#if DXUI_ENABLE_DIAGNOSTICS
// Replaces the user's lines-per-notch setting (SPI_GETWHEELSCROLLLINES) that Grid, Tree and TextField read, so a test
// never changes the real setting. It takes effect when a window host next receives WM_SETTINGCHANGE or an embedded host
// next dispatches a wheel event, as a real change does; nullopt reads the system setting again.
void DebugSetWheelScrollLinesForTest(std::optional<UINT> lines) noexcept;

// The user's font-smoothing setting as a test replaces it (SPI_GETFONTSMOOTHING off, or on with SPI_GETFONTSMOOTHINGTYPE
// Standard or ClearType), so a test never changes the real setting.
enum class FontSmoothingForTest : uint8_t
{
    Off,
    Standard,
    ClearType,
};
// Replaces the font-smoothing setting the hosts read; nullopt reads the system setting again. The process value changes at
// once and each host applies it to its next frame; a window host repaints when it next receives WM_SETTINGCHANGE, as on
// a real change.
void DebugSetFontSmoothingForTest(std::optional<FontSmoothingForTest> smoothing) noexcept;
#endif

struct TreeAppearance final
{
    bool drawBackground                                   = true;
    bool drawBorder                                       = true;
    bool showExpanders                                    = true;
    bool reserveExpanderSpace                             = false;
    bool neutralDecorations                               = false;
    bool operator==(const TreeAppearance&) const noexcept = default;
};

namespace Detail
{
// W5.5: a Tree's expand and collapse glide, held only while it moves (src/Controls/DxUi.Tree.cpp).
struct TreeLayoutTransition;
struct TreeCollapsePicture; // a collapse's picture before the glide adopts it
struct TreeLayoutTransitionDeleter final
{
    void operator()(TreeLayoutTransition* transition) const noexcept;
};
// W10.3: the text a failed Tree or Grid row draws, laid out once by its control (src/Controls/DxUi.Internal.h).
struct FailedRowText;
// Not final: an empty deleter that is not final keeps the owning pointer one pointer wide.
struct FailedRowTextDeleter
{
    void operator()(FailedRowText* text) const noexcept;
};
} // namespace Detail

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Tree final : public Control
{
    friend struct HeldPressAccess;

public:
    struct TypographyOverride final
    {
        float fontSizeDip                                                                     = 13.0f;
        DWRITE_FONT_WEIGHT fontWeight                                                         = DWRITE_FONT_WEIGHT_NORMAL;
        DWRITE_FONT_WEIGHT currentFontWeight                                                  = DWRITE_FONT_WEIGHT_SEMI_BOLD;
        friend bool operator==(const TypographyOverride&, const TypographyOverride&) noexcept = default;
    };

    Tree();
    void SetAppearance(const TreeAppearance& appearance) noexcept;
    [[nodiscard]] const TreeAppearance& GetAppearance() const noexcept;

    // Non-owning model pointer. Caller manages model lifetime from SetModel() until Tree destruction.
    // Model state accessed only on UI thread — no synchronization needed.
    void SetModel(ITreeModel* model) noexcept;
    // Owned per-instance translation; empty restores the English default.
    void SetEmptyStateText(std::wstring text);
    [[nodiscard]] std::wstring_view GetEmptyStateText() const noexcept;
    void SetDelegate(ITreeDelegate* delegate) noexcept;
    // Opt in to invoking the clicked row on pointer release. Expander clicks still only expand/collapse; Enter invokes
    // the focused row, Space does not invoke in this mode, and a double-click does not invoke an already-clicked leaf twice.
    void SetInvokeOnSingleClick(bool enabled) noexcept;
    // Optional row typography; current/focused rows use currentFontWeight. Nullopt preserves role defaults.
    HRESULT SetTypographyOverride(std::optional<TypographyOverride> typography) noexcept;
    [[nodiscard]] std::optional<TypographyOverride> GetTypographyOverride() const noexcept;
    // Pointer drag of a row. Release reports one `OnTreeReorder`; Escape and capture loss cancel.
    void SetReorderEnabled(bool enabled) noexcept;
    [[nodiscard]] bool ReorderEnabled() const noexcept
    {
        return _reorderEnabled;
    }
    void SetRowHeightDip(float rowHeightDip) noexcept;
    void SetIndentDip(float indentDip) noexcept;
    void NotifyDataChanged();
    // Publishes a badge-only change for a currently visible row of a legacy mutable model. IDs, order, text, depth,
    // child/expanded state and visible membership must be unchanged. It invalidates the row's retained badge metrics,
    // paint and accessibility status without reconciling selection, focus, reorder state or scroll. Returns false without
    // publication when the row is absent or the model supplies a prepared accessibility-row source; prepared sources
    // publish immutable row status with NotifyDataChanged instead.
    [[nodiscard]] bool NotifyItemPresentationChanged(uint64_t itemId) noexcept;
    [[nodiscard]] ITreeModel* GetModel() const noexcept
    {
        return _model;
    }
    // W10.3, for a model that is also an ITreeRowAvailability (found once by SetModel). Visible rows [firstVisibleIndex,
    // firstVisibleIndex + count) changed state (arrived, failed, or evicted back to pending) for `generation`, the Tree's
    // latest (GetRowRequestGeneration()): marks the Tree's UI Automation record, repaints the tree when the range meets the
    // rows in view (or during an expansion glide), begins the hide of the hovered row's tooltip when that row is in the
    // range, and calls nothing on the model. False, with nothing done, for another generation, a model that is not an
    // ITreeRowAvailability, or a call from another thread than the one that assigned the model (refused with
    // ERROR_INVALID_THREAD_ID and reported).
    bool NotifyRowStatesChanged(size_t firstVisibleIndex, size_t count, uint64_t generation) noexcept;
    // The generation the Tree's row requests carry now: it moves with every model assignment, delegate assignment and published
    // data change.
    [[nodiscard]] uint64_t GetRowRequestGeneration() const noexcept
    {
        return _modelRevision;
    }
    // Per-instance accessible status of pending rows; empty restores the English default "Loading".
    void SetPendingStateText(std::wstring text);
    // Per-instance accessible status of failed rows; empty restores the English default "Unavailable".
    void SetFailedStateText(std::wstring text);
    // Opt-in multiple selection, off by default: the tree then keeps exactly one selected item, as before. On, it keeps a
    // set of selected items and, separately, the focused (current) item that GetFocusedItemId reports. Plain click or
    // key selects one item and is the anchor; Ctrl+click toggles one; Shift+click (or Shift with Up, Down, Home, End,
    // Page Up, Page Down) selects the visible range from the anchor; Ctrl with those keys moves the focus alone,
    // Ctrl+Space toggles the focused item and Ctrl+A selects every visible item. The call is silent: enabling starts with
    // the selected item alone, disabling keeps the focused item if it is selected, else the last selected one.
    void SetMultiSelectEnabled(bool enabled) noexcept;
    [[nodiscard]] bool MultiSelectEnabled() const noexcept
    {
        return _multiSelect;
    }
    // The selected item (the primary member in multi-select); focus is reported separately by GetFocusedItemId.
    // `SetSelectedItemId` is silent and selects that item alone (none clears the selection).
    void SetSelectedItemId(std::optional<uint64_t> itemId) noexcept;
    [[nodiscard]] std::optional<uint64_t> GetSelectedItemId() const noexcept;
    // The focused (current) item owns the focus ring and is where the keys start. It may be outside the selection in
    // either mode. `SetFocusedItemId` is silent and moves focus alone; UIA SetFocus uses the notifying request.
    void SetFocusedItemId(std::optional<uint64_t> itemId) noexcept;
    [[nodiscard]] std::optional<uint64_t> GetFocusedItemId() const noexcept;
    bool RequestFocusVisibleItem(size_t visibleIndex);
    // The selected items in visible order: the set with multi-select, else the selected item alone or nothing.
    [[nodiscard]] std::vector<uint64_t> GetSelectedItemIds() const;
    [[nodiscard]] bool IsItemSelected(uint64_t itemId) const noexcept;
    // Silent. Selects the listed items that are visible rows, keeps the last of them as the focused item and the anchor.
    // Without multi-select only that last visible item is selected.
    void SetSelectedItemIds(std::span<const uint64_t> itemIds) noexcept;
    // Selection by the user's action, as UI Automation does: Select replaces the selection with the item; with
    // Add and Remove change only that item's membership, preserve the gesture anchor and succeed idempotently.
    // In single mode Add refuses a different item while occupied; Remove may clear the optional selection.
    // Changed membership notifies the selection delegate, and changed focus notifies the focus delegate separately.
    // False for an invalid, disabled or retired item. Each is also false when the tree did not survive the request: its delegate, or a
    // message dispatched while the tree published the new selection to UI Automation, destroyed it.
    bool RequestSelectVisibleItem(size_t visibleIndex) noexcept;
    bool RequestAddVisibleItemToSelection(size_t visibleIndex) noexcept;
    bool RequestRemoveVisibleItemFromSelection(size_t visibleIndex) noexcept;
    bool RequestExpandedState(size_t visibleIndex, bool expanded) noexcept;
    [[nodiscard]] size_t GetFirstVisibleItemIndex() const noexcept;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetVisibleItemHitRect(size_t visibleIndex) const noexcept;
    [[nodiscard]] std::optional<size_t> FindVisibleItemAtPoint(D2D1_POINT_2F pointDip) const noexcept;
    [[nodiscard]] TreeItemLayoutMetrics GetItemLayoutMetrics(const ControlHost& host, size_t visibleIndex) const;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] bool DebugGetRowVisualState(const ThemePalette& theme,
                                              size_t visibleIndex,
                                              bool keyboardFocusVisible,
                                              TreeDebugRowVisualState& out) const noexcept;
    [[nodiscard]] TreeScrollbarVisualState DebugGetScrollbarVisualState(const ThemePalette& theme) const noexcept;
    [[nodiscard]] float DebugGetVerticalScrollDip() const noexcept;
    // The vertical offset in full precision (W5.7), for content beyond 2^24 DIP, and a pixel offset placed as given (clamped).
    [[nodiscard]] double DebugGetVerticalScrollOffsetDip() const noexcept;
    void DebugSetVerticalScrollOffset(double verticalScrollDip) noexcept;
    // The drop a reorder drag shows now (the row and place its indicator marks), if any.
    [[nodiscard]] std::optional<TreeDrop> DebugGetReorderDrop() const noexcept
    {
        return _reorderDrop;
    }
    [[nodiscard]] size_t DebugGetTooltipGeometryCount() const noexcept
    {
        return _debugTooltipGeometryCount;
    }
    [[nodiscard]] size_t DebugGetFirstVisibleIndex() const noexcept;
    [[nodiscard]] std::optional<size_t> DebugGetSelectedVisibleIndex() const noexcept;
    // The item whose rows are sliding open or closed, while that animation runs.
    [[nodiscard]] std::optional<uint64_t> DebugGetExpansionAnimationItemId() const noexcept;
    [[nodiscard]] size_t DebugGetExpansionCaptureCount() const noexcept
    {
        return _debugExpansionCaptureCount;
    }
    // The rows' slide and an item's chevron at a time of the host's animation clock; at rest, the slide reads 1 and the
    // chevron its item's state. Since W5.5 the slide is how far the newest glide's rows have travelled (1 - |offset| / extent,
    // clamped: a spring's overshoot reads 1).
    [[nodiscard]] float DebugGetExpansionProgress(uint64_t nowTickMs) const noexcept;
    [[nodiscard]] float DebugGetExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept;
    // W5.4: the rows whose hover fill moves, and an item's hover fill on the host's animation clock while it moves.
    [[nodiscard]] size_t DebugGetFadingHoverRowCount() const noexcept;
    [[nodiscard]] std::optional<float> DebugGetHoverFillProgress(uint64_t itemId) const noexcept;
    // W5.4: the rows whose selection look moves, and an item's selection progress (0 unselected, 1 selected) on the host's
    // animation clock while it moves.
    [[nodiscard]] size_t DebugGetFadingSelectionRowCount() const noexcept;
    [[nodiscard]] std::optional<float> DebugGetSelectionProgress(uint64_t itemId) const noexcept;
    // The whole row records the running expansion or collapse keeps: always empty since W5.5, which copies no row record (a
    // collapse's removed rows are drawn from one picture made before the model changes). Kept for source compatibility.
    [[nodiscard]] std::span<const TreeItemData> DebugGetExpansionRecords() const noexcept;
    // How every tree on any thread resolves an item id for a model that keeps ITreeModel's default lookup
    // (Specs/UI/UI_ControlsAndLayout.md, "Tree item lookup and model notifications"). Index (the default) answers from the
    // tree's id index; Verified also asks the model, returns the model's answer and counts each difference; Model asks only
    // the model, as before the index existed. A model that overrides FindVisibleItemById is always asked.
    enum class DebugIdLookup : uint8_t
    {
        Index,
        Verified,
        Model,
    };
    static void DebugSetIdLookup(DebugIdLookup mode) noexcept;
    [[nodiscard]] static DebugIdLookup DebugGetIdLookup() noexcept;
    [[nodiscard]] static size_t DebugGetIdLookupMismatchCount() noexcept;
    // Distinct ids the id index holds (0 when the model answers lookups itself or no index is built).
    [[nodiscard]] size_t DebugGetIdIndexRowCount() const noexcept
    {
        return _visibleIdIndexCache.ids.size();
    }
    // W10.3: whether the asynchronous-row block is allocated (an ITreeRowAvailability model, or a state text set).
    [[nodiscard]] bool DebugHasRowAvailabilityState() const noexcept
    {
        return _rowState != nullptr;
    }
#endif

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    // W5.7: a middle press stops a moving list where it is drawn, then is not handled (as before).
    bool OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnChar(ControlHost& host, wchar_t ch, UINT modifiers) override;
    bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) override;
    // Multi-select only: selects every visible item (Ctrl+A); the focused item stays, or is the first item.
    bool OnSelectAll(ControlHost& host) override;
    void OnDensityChanged() noexcept override;
    void OnBoundsChanged() noexcept override;
    void PropagateHost(ControlHost* host) noexcept override;
    // A hidden tree is not ticked: an expand or collapse in flight lands, and releases its picture, when it is hidden.
    void OnHidden() noexcept override;
    // Nothing keeps moving on a disabled tree (W5.4): the scrollbar's hot colour lands.
    void OnEnabledChanged(bool enabled) noexcept override;

private:
    enum class HitZone : uint8_t
    {
        None,
        Item,
        Expander,
        VerticalScrollbar,
    };

    // How a selection gesture lands on an item. Without multi-select every gesture replaces the selection.
    enum class SelectMode : uint8_t
    {
        Replace,   // The item alone is selected and becomes the anchor.
        Toggle,    // The item's membership flips; the anchor stays unless the selection was empty.
        Range,     // The visible range from the anchor (or the focused item) to the item replaces the selection.
        FocusOnly, // The item becomes the focused item and the selection stays as it is.
    };

    struct HitInfo
    {
        HitZone zone          = HitZone::None;
        size_t visibleIndex   = 0u;
        D2D1_RECT_F rectDip   = D2D1::RectF();
        bool onScrollbarThumb = false;
    };

    struct TreeBadgeWidthCacheEntry
    {
        std::wstring text;
        wil::com_ptr<IDWriteTextFormat> textFormat; // held: see SingleLineTextLayoutCache::textFormat
        float widthDip = 0.0f;
    };

    struct TreeTooltipOverflowCache
    {
        bool valid          = false;
        size_t visibleIndex = 0u;
        uint64_t itemId     = 0u;
        std::wstring text;
        std::wstring tooltipText;
        wil::com_ptr<IDWriteTextFormat> textFormat; // held: see SingleLineTextLayoutCache::textFormat
        float availableWidthDip = 0.0f;
        std::wstring resolvedTooltipText;
        const ControlHost* host = nullptr;
        uint64_t interactionRevision{}, typographyRevision{}, resourceGeneration{};
    };

    enum class ScrollbarHotPart : uint8_t
    {
        None,
        Track,
        Thumb,
    };

    [[nodiscard]] HitInfo HitTestPoint(const ControlHost& host, PointDip pointDip) const noexcept;
    [[nodiscard]] static bool IsSameHitTarget(const HitInfo& before, const HitInfo& after) noexcept;
    [[nodiscard]] double GetVerticalScrollableExtent() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetContentRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalScrollbarRect() const noexcept;
    // Scrolling feel (W5.7): the wheel's spring, the touch and pen pan with its fling and rubber band, as in Grid.
    friend struct Detail::ScrollFeelAccess;
    std::unique_ptr<Detail::ScrollFeel, Detail::ScrollFeelDeleter> _scrollFeel;
    void ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept;
    void SyncScrollMotion() noexcept;
    // A touch or pen press on a row waits for its release (a tap) or becomes a pan past the slop.
    [[nodiscard]] bool ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept;
    [[nodiscard]] bool ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept;
    // 0: not the pan's contact; 1: the pan ended; 2: a tap, whose press the caller replays before its release.
    [[nodiscard]] int FinishScrollPan(ControlHost& host, bool lifted) noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalThumbHitRect() const noexcept;
    // A declared scrollbar repaint, marking the scroll when the offset moved (W8.3).
    void InvalidateScrollbar(ControlHost& host, bool scrolled) noexcept;
    // A change of the hovered row alone: a declared repaint of the row that lost the hover and of the row that gained it, each
    // as Paint clips it (a row out of view repaints nothing); the whole Tree during a glide.
    void InvalidateHoverRows(ControlHost& host, std::optional<size_t> previousRow, std::optional<size_t> row) const noexcept;
    // W5.4: the hover fill of the row left fades out and of the row entered fades in (spring.micro), each in a slot of the motion
    // block with its item (`previousItem`, `item`); a row whose item is unknown shows its state at once, and `land` lands them all.
    [[nodiscard]] bool HoverFillLandsAtOnce(const ControlHost& host) const noexcept;
    [[nodiscard]] std::optional<uint64_t> FadingInHoverItem() const noexcept;
    void MoveHoverFill(ControlHost& host,
                       std::optional<size_t> previousRow,
                       std::optional<uint64_t> previousItem,
                       std::optional<size_t> row,
                       std::optional<uint64_t> item,
                       bool land) noexcept;
    // Lands the hover fills that move (only the one fading in when `fadingInOnly`); with a host, repaints the rows they were on.
    void LandHoverFills(ControlHost* host, bool fadingInOnly) noexcept;
    // W5.4: what a selection change is compared with, held on the change's own stack, never in the Tree: the selected item
    // before it, and with a multiple selection the rows around the view before it (those the paint visits and one more on each
    // side, at most kRows), each row's item and whether it was selected. MoveSelectionLooks compares the rows in view after the
    // change: each row whose selection changed fades its look in or out (spring.micro) in a slot of the motion block with its
    // item, or every row lands at once (more rows in view than slots, rows around the view beyond the record, or a change that
    // moves nothing). Neither copies the selection: their work is bounded by the rows in view.
    struct SelectionBefore final
    {
        static constexpr size_t kRows = 128u;
        std::array<uint64_t, kRows> itemIds{};
        std::array<bool, kRows> wasSelected{};
        size_t firstRow  = 0u; // the visible index of the first row recorded
        size_t rowCount  = 0u;
        size_t itemCount = 0u; // the model's visible rows at the capture
        std::optional<uint64_t> primary;
        bool multiSelect = false;
        bool recorded    = false; // a multiple selection's rows around the view are recorded (else its change lands at once)
    };
    // `visibleIds`: every visible row's item in order, where the change has collected them (no row is read again).
    [[nodiscard]] SelectionBefore CaptureSelectionBefore(std::span<const uint64_t> visibleIds = {}) const noexcept;
    void MoveSelectionLooks(const SelectionBefore& before) noexcept;
    // Lands every moving selection look (the caller repaints the whole Tree).
    void LandSelectionLooks() noexcept;
    void InvalidateTreeTextMeasurementCaches() const noexcept;
    [[nodiscard]] float MeasureCachedBadgeTextWidthDip(const ControlHost& host, std::wstring_view badgeText) const noexcept;
    [[nodiscard]] std::wstring ResolveCachedTreeTooltipText(const ControlHost& host,
                                                            size_t visibleIndex,
                                                            const TreeItemData& item,
                                                            const TreeItemLayoutMetrics& layout) const;
    [[nodiscard]] TreeItemLayoutMetrics ComputeItemLayoutMetrics(const ControlHost& host, size_t visibleIndex, const TreeItemData& item) const noexcept;
    [[nodiscard]] TreeItemLayoutMetrics ComputeItemLayoutMetrics(const ControlHost& host, float rowTopDip, const TreeItemData& item) const noexcept;
    [[nodiscard]] TreeItemLayoutMetrics ComputeItemLayoutMetrics(const ControlHost& host,
                                                                 const D2D1_RECT_F& contentRect,
                                                                 float rowTopDip,
                                                                 const TreeItemData& item) const noexcept;
    void ClampScrollOffset() noexcept;
    void UpdateScrollbarHotState(const HitInfo& hit) noexcept;
    void SyncScrollbarAnimation(ControlHost& host) noexcept;
    // The visible row of an item id: the tree's id index for a model that keeps ITreeModel's default lookup, else the model's
    // own FindVisibleItemById (Specs/UI/UI_ControlsAndLayout.md, "Tree item lookup and model notifications").
    [[nodiscard]] std::optional<size_t> LookupVisibleIndex(uint64_t itemId) const noexcept;
    // Makes the id index answer for the model's current rows, reading every row when it does not; false when it cannot.
    [[nodiscard]] bool EnsureVisibleIdIndex() const;
    // Replaces the id index with the ids of the visible rows in order (no model read).
    void BuildVisibleIdIndex(std::span<const uint64_t> orderedIds) const;
    // Drops the id index if it was built for `revision`: an application callback may have changed rows without publishing.
    void ForgetVisibleIdIndexBuiltAt(uint64_t revision) const noexcept;
    void ReleaseVisibleIdIndex() const noexcept;
    [[nodiscard]] std::optional<size_t> FindFocusedVisibleIndex() const noexcept;
    void EnsureVisibleIndex(size_t visibleIndex) noexcept;
    [[nodiscard]] bool SelectVisibleIndex(size_t visibleIndex, bool notifyDelegate);
    // Lands a selection gesture on a visible row: updates the focused item and, with multi-select, the selection set by
    // `mode`, then notifies the delegate (OnTreeSelectionChanged for changed nonempty membership, then OnTreeSelectionSetChanged once
    // if the set changed). False when the index is not a row, or when the delegate or the accessibility publish that
    // follows it (UI Automation event delivery dispatches messages) destroyed the tree.
    [[nodiscard]] bool SelectVisibleIndex(size_t visibleIndex, SelectMode mode, bool notifyDelegate);
    [[nodiscard]] std::vector<uint64_t> CollectVisibleItemIds() const;
    // Drops selected items that are no longer visible rows and puts the rest in visible order (multi-select only).
    void ReconcileSelectionWithModel();
    // The delegate's OnTreeSelectionSetChanged, for a change from `previous`; false when the tree is gone after it.
    [[nodiscard]] bool NotifySelectionSetChanged(const std::vector<uint64_t>& previous);
    // The release of a click on a row of a multi-selection: the row becomes the whole selection (set callback only).
    [[nodiscard]] bool CollapseSelectionToItem(uint64_t itemId);
    [[nodiscard]] bool ToggleExpanded(size_t visibleIndex);
    void RefreshAccessibilitySnapshot() const noexcept;
    [[nodiscard]] float ComputeExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept;
    void StartExpanderAnimation(uint64_t itemId, bool fromExpanded, bool toExpanded) noexcept;
    // An expand or collapse whose chevron does not turn (W5.4): a chevron turning for `itemId` lands; `changed` notes one
    // landing for the change.
    void LandExpanderTurn(uint64_t itemId, bool changed) noexcept;
    [[nodiscard]] std::optional<size_t> FindNextTypeaheadMatch(std::wstring_view prefix) const noexcept;
    [[nodiscard]] float GetExpanderProgress(uint64_t itemId, bool expanded, uint64_t nowTickMs) const noexcept;
    // W5.5: the rows' glide after an expand or collapse of the item at `row` (Specs/UI/UI_ControlsAndLayout.md, "Layout
    // transitions"): the rows below move by the rows the change inserted or removed, on the shared recorder's band rule. A
    // collapse's ghost is one picture of its visible removed rows, made before the model changes (MakeCollapseGhost) into
    // `picture`, which the glide adopts only when the collapse glides.
    [[nodiscard]] bool MakeCollapseGhost(ControlHost& host, size_t row, uint32_t depth, Detail::TreeCollapsePicture& picture);
    void BeginTreeExpansionAnimation(ControlHost& host,
                                     uint64_t itemId,
                                     size_t row,
                                     size_t countBefore,
                                     size_t countAfter,
                                     double scrollBeforeDip,
                                     Detail::TreeCollapsePicture* picture) noexcept;
    void ClearTreeExpansionAnimation() noexcept;
    [[nodiscard]] bool HasActiveTreeExpansionAnimation() const noexcept;
    [[nodiscard]] float GetTreeExpansionProgress(uint64_t nowTickMs) const noexcept;
    void ClearReorderDrag() noexcept;
    // Re-resolves the dragged row and its visible subtree by id; false once the row is gone.
    [[nodiscard]] bool ResolveReorderSource() noexcept;
    [[nodiscard]] std::optional<TreeDrop> ResolveReorderDrop(D2D1_POINT_2F point, size_t& targetIndex) const noexcept;
    void UpdateReorderDrop(ControlHost& host, D2D1_POINT_2F point) noexcept;

    std::wstring _emptyStateText;
    // Non-owning. Caller manages model lifetime. Valid from SetModel() until Tree destruction.
    // Invalidation validated at message entry by PruneStaleInteractionState().
    friend struct ControlModelQueryAccess;
    uint64_t _modelRevision        = 0u;
    uint64_t _modelBindingRevision = 0u;
    ITreeModel* _model             = nullptr;
    ITreeDelegate* _delegate       = nullptr;
    // W10.3: the asynchronous rows, as the Grid's. A want: visible rows [first, first + count) for a generation.
    struct RowWant final
    {
        size_t first        = 0u;
        size_t count        = 0u;
        uint64_t generation = 0u;
    };
    // The pending episode: none; its first 150 ms, in which pending rows draw no placeholder; or shown, their placeholders drawn.
    enum class PendingEpisode : uint8_t
    {
        None,
        Grace,
        Shown,
    };
    // Everything the asynchronous rows need, in one block behind one pointer: allocated by SetModel when the model is an
    // ITreeRowAvailability (or by SetPendingStateText or SetFailedStateText with a text), so a Tree without such a model pays
    // one pointer and makes no extra call per row.
    struct RowAvailabilityState final
    {
        ITreeRowAvailability* availability = nullptr; // _model as an availability, found once by SetModel
        DWORD ownerThreadId                = 0u;      // the thread that assigned it: the only one NotifyRowStatesChanged accepts
        PendingEpisode episode             = PendingEpisode::None;
        uint64_t episodeStartMs            = 0u; // on the host's animation clock: the grace's start, then the pulse's origin
        uint64_t pulseDueMs                = 0u; // the pulse step asked of the schedule (0: none), served by the Tree's Tick
        RowWant want;                            // the last want sent
        std::wstring pendingStateText;
        std::wstring failedStateText;
        // The failed rows' text as the paint lays it out, made once and kept while its text, format, DPI and box fit.
        std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter> failedText;
        // The pending rows whose placeholders the last paint drew, each once: what a pulse step repaints alone.
        std::vector<D2D1_RECT_F> placeholderRowRects;
    };
    std::unique_ptr<RowAvailabilityState> _rowState;
    [[nodiscard]] ITreeRowAvailability* RowAvailability() const noexcept
    {
        return _rowState ? _rowState->availability : nullptr;
    }
    // Whether the model reports the visible row Ready, Pending or Failed (one GetRowRun); Ready at once, with no call, for a
    // model that is not an availability. A row that is not Ready has its content ignored (W10.3).
    [[nodiscard]] ModelRowState GetRowContentState(size_t visibleIndex) const;
    void SendRowWant(const RowWant& want) const noexcept;
    void CancelRowWant() const noexcept;
    void AdvanceRowAvailability(ControlHost& host, uint64_t nowTickMs);
    // The accessibility snapshot and providers ask the rows' states and read the pending-state text (W10.3).
    friend struct EmbeddedAccessibilityAccess;
    // The selected item, or with multi-select the focused (current) item.
    std::optional<uint64_t> _selectedItemId;
    std::optional<uint64_t> _focusedItemId;
    // Multi-select only: the selected items and their anchor. Unused (empty) while `_multiSelect` is off.
    GridSelectionModel _selection;
    bool _multiSelect         = false;
    bool _invokeOnSingleClick = false;
    std::optional<TypographyOverride> _typographyOverride;
    TreeAppearance _appearance;
    enum class RowPointerGestureKind : uint8_t
    {
        None,
        ReorderArmed,
        ReorderDragging,
        SingleClickInvoke,
    };

    [[nodiscard]] bool HasReorderArmed() const noexcept
    {
        return _rowGesture == RowPointerGestureKind::ReorderArmed || _rowGesture == RowPointerGestureKind::ReorderDragging;
    }

    [[nodiscard]] bool IsReorderDragging() const noexcept
    {
        return _rowGesture == RowPointerGestureKind::ReorderDragging;
    }

    void CancelRowPointerGesture(ControlHost* host = nullptr) noexcept;

    std::optional<uint64_t> _singleClickInvokeItemId;
    RowPointerGestureKind _rowGesture = RowPointerGestureKind::None;
    std::optional<size_t> _hoveredVisibleIndex;
    D2D1_POINT_2F _hoveredRowTooltipOriginDip{};
    float _rowHeightBaseDip   = 28.0f;
    float _rowHeightDip       = 28.0f;
    float _indentDip          = 16.0f;
    double _verticalScrollDip = 0.0; // double: content beyond 2^24 DIP keeps every pixel (W5.7)
    // Scroll anchoring (W10.1): the first row Paint drew, by id and row, under the model binding it was read from.
    // NotifyDataChanged looks the id up once and moves the offset by the distance the row moved.
    struct ScrollAnchor
    {
        uint64_t itemId          = 0u;
        size_t visibleIndex      = 0u;
        uint64_t bindingRevision = 0u;
    };
    mutable std::optional<ScrollAnchor> _scrollAnchor;
    float _dragThumbOffsetDip = 0.0f;
    std::wstring _typeaheadBuffer;
    uint64_t _lastTypeaheadTickMs = 0u;
    // W5.5: the rows' glide (recorder, toggled item, collapse ghost), held only while it moves; null at rest.
    std::unique_ptr<Detail::TreeLayoutTransition, Detail::TreeLayoutTransitionDeleter> _layoutTransition;
    // W5.5: the rows' glide after a reorder drop, defined in src/Controls/DxUi.Tree.cpp: the rows the paints of a reorder drag
    // drew (item id, drawn top), the drop's mark and the rows that glide. Held from a reorder drag's first whole paint to the
    // glide's landing (or the first whole paint after a drop that no data change answered): a Tree at rest holds this pointer only.
    struct ReorderGlide;
    struct ReorderGlideDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(ReorderGlide* glide) const noexcept;
    };
    mutable std::unique_ptr<ReorderGlide, ReorderGlideDeleter> _reorderGlide;
    [[nodiscard]] bool IsReorderGliding() const noexcept;
    // Every row at rest at once, the mark and the record forgotten, the block released unless a reorder drag still records into it.
    // `repaint`: a glide in flight repaints the rows' area, which can run the application's code (a caller that passes it checks
    // the Tree's lifetime after); without it the caller repaints the whole Tree after.
    void LandReorderGlide(bool repaint = false) const noexcept;
    // The glide's frame: lands it where it must land, else advances it and repaints the rows' area. Returns whether it still moves.
    [[nodiscard]] bool AdvanceReorderGlide(ControlHost& host, uint64_t nowTickMs) noexcept;
    // The translation of the world transform the Tree was last painted under (a collapse's ghost is rendered at the change,
    // outside paint, at that place); unset before the first paint or under a transform that is not a translation.
    mutable std::optional<D2D1_POINT_2F> _lastPaintTranslation;
    friend struct TreeTransitionAccess;
    friend struct PageTransitionAccess; // W10.1: a native window's unseen release lands the collapse's ghost
    // Unseen motion inside the Tree (W3.4): whether the last paint drew a row whose chevron still turns. A chevron of a row
    // collapsed away or scrolled out of the Tree's viewport asks for no frames; the paint that shows it again asks for them.
    mutable bool _paintedTurningChevron = false;
    // The ticks of the Tree's motion: chevrons, the rows' expansion slide and the scrollbar, landing when the last settles.
    void RequestMotionTicks(ControlHost& host) const noexcept;
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    friend struct RetainedCacheAccess;
    mutable std::vector<TreeBadgeWidthCacheEntry> _badgeWidthCache;
    mutable TreeTooltipOverflowCache _tooltipOverflowCache;
    // The id index for a model that keeps ITreeModel's default lookup: each distinct visible id, ascending, with the first
    // row that carries it. Valid for one model revision and row count; 12 bytes per entry.
    struct VisibleIdIndex final
    {
        VisibleIdIndex() : ids(0u), rows(0u)
        {
        }
        std::vector<uint64_t> ids;
        std::vector<uint32_t> rows;
        uint64_t revision = 0u;
        size_t rowCount   = 0u;
        bool valid        = false;
    };
    mutable VisibleIdIndex _visibleIdIndexCache;
    // Which lookup the model uses, learned on the first lookup after SetModel.
    enum class ModelLookupKind : uint8_t
    {
        Unknown,
        Default,
        Own,
    };
    mutable ModelLookupKind _modelLookupKind = ModelLookupKind::Unknown;
#if DXUI_ENABLE_DIAGNOSTICS
    size_t _debugTooltipGeometryCount{};
    mutable size_t _debugExpansionCaptureCount{};
#endif
    ScrollbarHotPart _verticalScrollbarHotPart = ScrollbarHotPart::None;
    // The scrollbar's hot strengths (track, thumb) the last change left (W5.4): what Paint shows while no field of the motion
    // block moves them.
    struct ScrollbarHotRest final
    {
        float track = 0.0f;
        float thumb = 0.0f;
    };
    ScrollbarHotRest _verticalScrollbarHotRest{};
    // Motion (W5.4): the scrollbar's hot strengths (spring.micro), the turning expander chevrons (spring.control, a few
    // slots), the rows' moving hover fills and selection looks (spring.micro, a few slots each), defined in
    // src/Controls/DxUi.Tree.cpp. Allocated by the first change that moves on a host; released once every field rests.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    std::unique_ptr<Motion, MotionDeleter> _motion;
    Motion& EnsureMotion() noexcept;
    bool _dragVerticalThumb = false;
    bool _reorderEnabled    = false;
    // The press landed on a row of a multi-selection: it keeps the selection while pointer is down, and a release that
    // never became a drag collapses the selection to that row (`_reorderSourceId`).
    bool _reorderCollapsesSelection = false;
    uint64_t _reorderSourceId       = 0u;
    // Visible rows (source, subtreeEnd) are the dragged row's own descendants: a drop there would make the row
    // its own ancestor. The drop index names the target row for painting while the model is unchanged.
    size_t _reorderSourceIndex = 0u;
    size_t _reorderSubtreeEnd  = 0u;
    size_t _reorderDropIndex   = 0u;
    D2D1_POINT_2F _reorderPress{};
    // Where the pointer last placed the drop: a scroll that moves rows under a still pointer re-resolves the drop there.
    D2D1_POINT_2F _reorderPointer{};
    std::optional<TreeDrop> _reorderDrop;
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Grid final : public Control
{
    friend struct HeldPressAccess;

public:
    Grid();

    // Non-owning model pointer. Caller manages model lifetime from SetModel() until Grid destruction. Every assignment,
    // including the same pointer value again, advances GetModelAssignmentGeneration().
    // Model state accessed only on UI thread — no synchronization needed.
    void SetModel(IGridModel* model) noexcept;
    void SetDelegate(IGridDelegate* delegate) noexcept;
    void SetSelectionMode(GridSelectionMode mode) noexcept;
    [[nodiscard]] GridSelectionMode GetSelectionMode() const noexcept
    {
        return _selectionMode;
    }
    void SetVisualMode(GridVisualMode mode) noexcept;
    [[nodiscard]] GridVisualMode GetVisualMode() const noexcept
    {
        return _visualMode;
    }
    void SetRowHeightDip(float rowHeightDip) noexcept;
    void SetEffectiveRowHeightDip(float rowHeightDip) noexcept;
    void SetHeaderHeightDip(float headerHeightDip) noexcept;
    void SetCellTextFontRole(FontRole fontRole) noexcept;
    [[nodiscard]] FontRole GetCellTextFontRole() const noexcept
    {
        return _cellTextFontRole;
    }
    void SetIconSizeDip(float iconSizeDip) noexcept;
    [[nodiscard]] float GetIconSizeDip() const noexcept
    {
        return _iconSizeDip;
    }
    void SetLineClamp(uint32_t lineClamp) noexcept;
    void SetEmptyStateText(std::wstring text);
    [[nodiscard]] std::wstring_view GetEmptyStateText() const noexcept;
    void SetHeaderBusy(bool busy) noexcept;
    void SetHeaderBusyColumn(std::optional<size_t> columnIndex) noexcept;
    void SetSortSpec(const GridSortSpec& sortSpec) noexcept;
    [[nodiscard]] GridSortSpec GetSortSpec() const noexcept;
    void ApplyColumnLayout(std::span<const GridColumnLayoutEntry> layout) noexcept;
    [[nodiscard]] std::vector<GridColumnLayoutEntry> CaptureColumnLayout() const;
    void ApplyGroupLayout(std::span<const GridGroupLayoutEntry> layout) noexcept;
    [[nodiscard]] std::vector<GridGroupLayoutEntry> CaptureGroupLayout() const;
    void NotifyDataChanged();
    // Layout transition (off by default). The same contract as StackPanel::SetLayoutTransitionEnabled, for the rows: when on,
    // after NotifyDataChanged (a sort, an insert, a removal) each Ready row that the last paint drew and that the next paint draws
    // at another place glides from where it was drawn to its new place on the design system's spatial spring. Only the drawing
    // moves: the hit test, the hover, the selection, the focus, the keyboard, the scroll offset and UI Automation use the rows at
    // rest from the change on. A row that was not in view appears at its place, a row that leaves the view disappears, and a row
    // that is not Ready takes its place, at once; rows are known by GetStableRowId only (the default ids are the row indices, so
    // nothing glides). Nothing glides, the change being drawn at once, before the first paint, under reduced motion, while the Grid
    // is hidden, disabled, out of view or in no host, after a new model, a change of the columns, the groups, the row or header
    // heights, the size, the DPI, the density, the flow direction or the scroll offset since the last paint, or with more than 128
    // rows in view; each of these, and turning it off, also lands a glide in flight. With it off the Grid holds nothing for it.
    void SetLayoutTransitionEnabled(bool enabled) noexcept;
    [[nodiscard]] bool IsLayoutTransitionEnabled() const noexcept;
    [[nodiscard]] IGridModel* GetModel() const noexcept
    {
        return _model;
    }
    // Changes on every SetModel call, including assigning the same address again, and on nothing else (a new delegate
    // keeps the rows). Accessibility providers use it with the non-owning model pointer so a recycled model address
    // cannot keep an old row provider alive.
    [[nodiscard]] uint64_t GetModelAssignmentGeneration() const noexcept
    {
        return _modelAssignment;
    }
    // W10.3, for a model that is also an IGridRowAvailability (found once by SetModel). Rows [firstRow, firstRow + count)
    // changed state (arrived, failed, or evicted back to pending) for `generation`, the Grid's latest
    // (GetRowRequestGeneration()): marks the Grid's UI Automation record, repaints those of them in view, begins the hide of
    // the hovered row's tooltip and ends a keyboard inspection of the focused row when that row is among them. It reads no
    // row's state or content; it may ask the model for the row count, the groups and, while an inspection is open, the
    // focused row's index. False, with nothing done, for another generation, a model that is not an IGridRowAvailability,
    // or a call from another thread than the one that assigned the model (refused with ERROR_INVALID_THREAD_ID and reported).
    bool NotifyRowStatesChanged(size_t firstRow, size_t count, uint64_t generation) noexcept;
    // The generation the Grid's row requests carry now: it moves with every model assignment and published data change.
    [[nodiscard]] uint64_t GetRowRequestGeneration() const noexcept
    {
        return _modelRevision;
    }
    // Per-instance accessible status of pending rows; empty restores the English default "Loading".
    void SetPendingStateText(std::wstring text);
    // Per-instance accessible status of failed rows; empty restores the English default "Unavailable".
    void SetFailedStateText(std::wstring text);

    [[nodiscard]] GridSelectionModel& GetSelectionModel() noexcept;
    [[nodiscard]] const GridSelectionModel& GetSelectionModel() const noexcept;
    // Silent, as Tree's: selects the listed rows that are visible (only the last of them in single selection), and makes
    // the last one the focused row and the range anchor, revealed. A selection published through GetSelectionModel and
    // NotifyDataChanged leaves the focus as it is; with no row focused, the keys start from its last row.
    void SetSelectedRowIds(std::span<const uint64_t> rowIds) noexcept;
    // Independent keyboard/current-row identity. SetFocusedRowId is silent and preserves selected membership.
    void SetFocusedRowId(std::optional<uint64_t> rowId) noexcept;
    [[nodiscard]] std::optional<uint64_t> GetFocusedRowId() const noexcept;
    bool RequestFocusRow(size_t rowIndex);
    // Also makes the column current for keyboard navigation and full-cell inspection; preserves selection.
    bool RequestFocusCell(size_t rowIndex, size_t columnIndex);
    // The focused cell is the focused row's cell in the current column (the one last clicked, chosen with Ctrl+Left and
    // Ctrl+Right, or named by RequestFocusCell; the first displayed column otherwise). InspectFocusedCell reveals it and
    // opens the persistent, scrollable inspection surface on its full value; false when there is nothing to inspect (no
    // focused visible row, no column, an empty value, or a grid outside a host). The grid binds no key to it: an
    // application offers it as a command, typically in its context menu (which a touch press-and-hold also opens) while
    // IsFocusedCellClipped reports that the cell draws less than its whole value.
    bool InspectFocusedCell() noexcept;
    [[nodiscard]] bool IsFocusedCellClipped() const noexcept;
    void RefreshAccessibilitySnapshot() const noexcept;
    [[nodiscard]] GridVisibleWorkMetrics GetVisibleWorkMetrics() const;
    [[nodiscard]] GridCellLayoutMetrics GetCellLayoutMetrics(const ControlHost& host, size_t rowIndex, size_t columnIndex) const;
    [[nodiscard]] size_t GetVisibleRowCount() const;
    [[nodiscard]] std::optional<size_t> GetVisibleRowAt(size_t visibleRowIndex) const;
    [[nodiscard]] std::optional<size_t> FindVisibleRowOrdinal(size_t rowIndex) const;
    void EnsureRowVisible(size_t rowIndex) noexcept;
    [[nodiscard]] size_t GetVisibleColumnCount() const;
    [[nodiscard]] std::optional<size_t> GetVisibleColumnAt(size_t visibleColumnIndex) const;
    [[nodiscard]] std::optional<size_t> FindVisibleColumnOrdinal(size_t columnIndex) const;
    [[nodiscard]] std::optional<size_t> FindHeaderColumnAtPoint(PointDip pointDip) const noexcept;
    [[nodiscard]] std::optional<size_t> FindRowAtPoint(PointDip pointDip) const noexcept;
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> FindCellAtPoint(PointDip pointDip) const noexcept;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetVisibleColumnHeaderRect(size_t columnIndex) const;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetVisibleDisplayColumnHeaderRect(size_t displayIndex) const;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetVisibleRowRect(size_t rowIndex) const;
    [[nodiscard]] std::optional<D2D1_RECT_F> GetVisibleCellRect(size_t rowIndex, size_t columnIndex) const;
    [[nodiscard]] bool IsRowSelected(size_t rowIndex) const noexcept;
    [[nodiscard]] std::optional<size_t> GetPrimarySelectedRow() const noexcept;
    [[nodiscard]] std::wstring BuildSelectionTsv() const;
#if DXUI_ENABLE_DIAGNOSTICS
    struct GridDebugHitInfo
    {
        uint32_t zone         = 0u;
        size_t rowIndex       = 0u;
        size_t groupIndex     = 0u;
        size_t columnIndex    = 0u;
        D2D1_RECT_F rectDip   = D2D1::RectF();
        bool onScrollbarThumb = false;
        bool isHeaderResize   = false;
    };
    struct GridDebugPointerState
    {
        uint64_t headerResizeDownCount                       = 0u;
        uint64_t resizeMoveCount                             = 0u;
        bool resizeActive                                    = false;
        float lastResizeDeltaDip                             = 0.0f;
        float lastResizeWidthDip                             = 0.0f;
        bool pressedHeaderActive                             = false;
        size_t pressedHeaderColumn                           = 0u;
        bool reorderActive                                   = false;
        size_t reorderColumn                                 = 0u;
        size_t reorderTargetDisplayIndex                     = 0u;
        uint64_t headerReorderStartCount                     = 0u;
        uint64_t headerReorderCommitCount                    = 0u;
        uint64_t headerReorderNoOpCount                      = 0u;
        size_t lastHeaderReorderColumn                       = 0u;
        size_t lastHeaderReorderFromDisplayIndex             = 0u;
        size_t lastHeaderReorderRawTargetDisplayIndex        = 0u;
        size_t lastHeaderReorderNormalizedTargetDisplayIndex = 0u;
    };

    [[nodiscard]] bool DebugGetRowVisualState(const ThemePalette& theme, size_t rowIndex, GridDebugRowVisualState& out) const noexcept;
    [[nodiscard]] bool DebugGetRowVisualState(const ThemePalette& theme,
                                              size_t rowIndex,
                                              bool keyboardFocusVisible,
                                              GridDebugRowVisualState& out) const noexcept;
    [[nodiscard]] bool DebugGetCellVisualState(const ThemePalette& theme, size_t rowIndex, size_t columnIndex, GridDebugCellVisualState& out) const noexcept;
    [[nodiscard]] GridSortGlyphVisualState DebugGetSortGlyphVisualState(const ThemePalette& theme, size_t columnIndex, uint64_t nowTickMs) const noexcept;
    [[nodiscard]] GridScrollbarVisualState DebugGetScrollbarVisualState(const ThemePalette& theme) const noexcept;
    [[nodiscard]] uint64_t DebugGetPaintCount() const noexcept;
    [[nodiscard]] bool DebugHitTestPoint(PointDip pointDip, GridDebugHitInfo& out) const noexcept;
    [[nodiscard]] GridDebugPointerState DebugGetPointerState() const noexcept;
    void DebugSetScrollOffsets(float verticalScrollDip, float horizontalScrollDip) noexcept;
    // The vertical offset in full precision (W5.7), for content beyond 2^24 DIP; clamped as DebugSetScrollOffsets clamps.
    // The getter reads the drawn offset (past the range while the rubber band shows it).
    [[nodiscard]] double DebugGetVerticalScrollOffsetDip() const noexcept;
    [[nodiscard]] std::optional<size_t> DebugGetHoveredRow() const noexcept;
    // W5.4: the rows whose hover fill moves, and a row's hover fill (by its stable id) on the host's animation clock while it moves.
    [[nodiscard]] size_t DebugGetFadingHoverRowCount() const noexcept;
    [[nodiscard]] std::optional<float> DebugGetHoverFillProgress(uint64_t rowId) const noexcept;
    // W5.4: the rows whose selection look moves, and a row's selection look (by its stable id) on the host's animation clock
    // while it moves (0 unselected, 1 selected).
    [[nodiscard]] size_t DebugGetFadingSelectionRowCount() const noexcept;
    [[nodiscard]] std::optional<float> DebugGetSelectionProgress(uint64_t rowId) const noexcept;
    void DebugSetVerticalScrollOffset(double verticalScrollDip) noexcept;
    struct GridDebugTextLayoutStatistics
    {
        uint64_t lookups         = 0u; // Retained multiline layout requests from paint and hover.
        uint64_t hits            = 0u;
        uint64_t layoutCreations = 0u; // DirectWrite layouts created for multiline cells, temporary ones included.
        uint64_t shapedUnits     = 0u; // UTF-16 units handed to those layouts.
        size_t retainedLayouts   = 0u; // Live layouts in the value table, and its entries.
        size_t capacity          = 0u;
        size_t displayLayouts    = 0u; // The same for the omitted-tail table: the value entries share its layouts and it lets go at the next paint that hits.
        size_t displayCapacity   = 0u;
        size_t textUnits         = 0u;    // UTF-16 units of heap storage the two tables' key strings and the scratch string hold.
        size_t tableBytes        = 0u;    // Storage for both layout tables and the spare glyph-run pointers.
        bool ellipsis            = false; // The ellipsis trimming sign of the omitted tails, or its text format, is held.
        size_t glyphRunCells     = 0u;    // Single-line entries drawn from captured glyph runs, their layouts released (W9.4).
        size_t glyphRunRefusals  = 0u;    // Single-line entries whose layout could not be captured and is kept.
        uint64_t glyphRunBytes   = 0u;    // Heap bytes of the captured runs and the spares, by capacity.
        size_t glyphRunSpares    = 0u;    // Cleared run storage kept for the next captures (at most 64).
    };
    [[nodiscard]] GridDebugTextLayoutStatistics DebugGetTextLayoutStatistics() const noexcept;
    // W10.1: what a whole paint keeps for the next ones (review M1): its text generation, advanced by each whole paint, and
    // whether an animated cell is shown (none: unknown, for the next tick to ask the model).
    struct GridDebugPaintBookkeeping
    {
        uint64_t textGeneration = 0u;
        std::optional<bool> animatedVisibleCells;
    };
    [[nodiscard]] GridDebugPaintBookkeeping DebugGetPaintBookkeeping() const noexcept;
    // W10.3: the rows whose placeholders the paints drew (clipped to the body), kept without reading the model.
    [[nodiscard]] std::span<const D2D1_RECT_F> DebugGetPlaceholderRowRects() const noexcept
    {
        return _rowState ? std::span<const D2D1_RECT_F>(_rowState->placeholderRowRects) : std::span<const D2D1_RECT_F>();
    }
    // W10.1 review L4: whether the cell whose buffers a paint or a pointer move reuses holds model data (any text, or an icon
    // bitmap reference) between them; false once each has returned it.
    [[nodiscard]] bool DebugHoldsCellData() const noexcept;
    // W10.1 re-review finding 8: the capacity, in characters, of the cell's four strings that the Grid keeps between uses.
    [[nodiscard]] size_t DebugCellDataCapacity() const noexcept;
    // Test seam for this thread's grids (W9.4): false draws single-line cells from their retained layouts, as before the
    // glyph-run cells, so a test compares both draws in one binary. Set it before the grids paint; true by default.
    static void DebugSetGlyphRunCellsEnabled(bool enabled) noexcept;
    [[nodiscard]] static bool DebugGlyphRunCellsEnabled() noexcept;
    // The entry ceiling of the layout tables: 16,384 by default, which no test window holds enough distinct cells to
    // reach. A smaller one (rounded down to a power of two of at least 32, the sizes the tables take) lets a few hundred
    // cells reach it; 0 restores the default. Tables already larger than the new ceiling keep their size until they halve.
    void DebugSetTextLayoutEntryLimit(size_t maxEntries) noexcept;
    [[nodiscard]] size_t DebugGetTextLayoutEntryLimit() const noexcept;
    // Data-path verification for this thread's grids (plan W2.5; Specs/UI/UI_ControlsAndLayout.md, "Grid data caches"). Off by
    // default. Otherwise every cached group layout and column description a grid reads, and every row position, keyboard target,
    // Shift range, membership answer and selection change it derives from them, is computed again the uncached way and compared:
    // a model that changed its groups or columns without NotifyDataChanged is caught here instead of painting stale rows. A
    // mismatch is counted and logged; Fatal also ends the process through the failure policy. The Grid suite runs Fatal.
    enum class DataPathVerification : uint8_t
    {
        Off,
        Count,
        Fatal,
    };
    static void DebugSetDataPathVerification(DataPathVerification mode) noexcept;
    [[nodiscard]] static DataPathVerification DebugGetDataPathVerification() noexcept;
    // Mismatches this thread's grids found since the thread started.
    [[nodiscard]] static uint64_t DebugGetDataPathMismatches() noexcept;
#endif
    bool RequestSelectRow(size_t rowIndex, UINT modifiers);
    bool RequestAddRowSelection(size_t rowIndex);
    bool RequestRemoveRowSelection(size_t rowIndex);
    bool RequestToggleCheckboxCell(ControlHost& host, size_t rowIndex, size_t columnIndex);

    void Paint(ControlHost& host) const override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseLeave(ControlHost& host) override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseDoubleClick(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    // W5.7: a middle press stops a moving list where it is drawn, then is not handled (as before).
    bool OnMouseMiddleDown(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool OnMouseWheel(ControlHost& host, D2D1_POINT_2F point, float wheelDelta, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    bool OnContextMenu(ControlHost& host, bool keyboardInvocation, D2D1_POINT_2F pointDip) override;
    bool OnCopy(ControlHost& host) override;
    bool OnSelectAll(ControlHost& host) override;
    [[nodiscard]] WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept override;
    void OnDensityChanged() noexcept override;

protected:
    void PropagateHost(ControlHost* host) noexcept override;
    void OnHidden() noexcept override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnBoundsChanged() noexcept override;

private:
    enum class HitZone : uint8_t
    {
        None,
        Header,
        HeaderResize,
        GroupHeader,
        Cell,
        VerticalScrollbar,
        HorizontalScrollbar,
    };

    struct HitInfo
    {
        HitZone zone          = HitZone::None;
        size_t rowIndex       = 0;
        size_t groupIndex     = 0;
        size_t columnIndex    = 0;
        uint64_t stableId     = 0u; // The model id of a cell's row or of a group header's group.
        D2D1_RECT_F rectDip   = D2D1::RectF();
        bool onScrollbarThumb = false;
    };

    enum class ScrollbarHotPart : uint8_t
    {
        None,
        Track,
        Thumb,
    };

    struct VisibleBodyItem
    {
        enum class Kind : uint8_t
        {
            GroupHeader,
            Row,
        };

        Kind kind           = Kind::Row;
        size_t rowIndex     = 0u;
        size_t groupIndex   = 0u;
        D2D1_RECT_F rectDip = D2D1::RectF();
    };

    struct VisibleColumnSpan
    {
        size_t beginIndex = 0;
        size_t endIndex   = 0;
        float beginXDip   = 0.0f;
    };

    [[nodiscard]] HitInfo HitTestPoint(PointDip pointDip) const noexcept;
    [[nodiscard]] static bool IsSameHitTarget(const HitInfo& before, const HitInfo& after) noexcept;
    void ClampScrollOffsets(bool normalizeVertical = true) noexcept;
    // A declared scrollbar repaint, marking the scroll when an offset moved (W8.3).
    void InvalidateScrollbar(ControlHost& host, bool scrolled) noexcept;
    void EnsureColumnWidths() const;
    // False when the selection's delegate, or the accessibility publish that follows it, destroyed this grid, which its
    // caller then leaves alone.
    [[nodiscard]] bool SelectRow(size_t rowIndex, UINT modifiers);
    // The delegate's menu for the row at the anchor (control DIPs). False without a delegate.
    bool OpenRowContextMenu(ControlHost& host, size_t rowIndex, D2D1_POINT_2F anchorDip);
    // The selection before a gesture: its epoch, and under data-path verification a copy of its ids to check the epoch against.
    struct SelectionSnapshot
    {
        uint64_t epoch = 0u;
        bool copied    = false;
        std::vector<uint64_t> ids;
    };
    [[nodiscard]] SelectionSnapshot CaptureSelection() const;
    // Reports a committed change: the selection delegate when the ordered selection differs from `previousSelection` (its
    // epoch moved), then the focus delegate when the focused row differs from `previousFocus`. False when a callback threw, or
    // retired this grid or replaced its model or delegate; the caller then stops. Otherwise its own guard resumes after the
    // callbacks.
    [[nodiscard]] bool NotifySelectionAndFocusChanges(const SelectionSnapshot& previousSelection, std::optional<uint64_t> previousFocus);
    // The row the keys start from: the focused row while it is visible, else the last selected row while it is visible. `groups`
    // is the group layout ResolveOrderedGroups returned.
    [[nodiscard]] std::optional<size_t> FindKeyboardStartRow(std::span<const GridGroupDesc> groups) const;
    // The focused cell (row, column) while its row is visible; the column is the current one or the first displayed.
    [[nodiscard]] std::optional<std::pair<size_t, size_t>> FindFocusedCell() const;
    // Scrolls the column horizontally into view; false when a callback retired the grid or its model.
    [[nodiscard]] bool RevealColumn(size_t columnIndex);
    // Ctrl+Left/Right: moves the current column one place in display order (`forward` is toward its end).
    bool MoveCurrentColumn(ControlHost& host, bool forward);
    [[nodiscard]] std::optional<size_t> ResolveCheckboxToggleColumn(size_t rowIndex) const;
    [[nodiscard]] bool ToggleCheckboxCell(ControlHost& host, size_t rowIndex, size_t columnIndex);
    [[nodiscard]] std::optional<size_t> FindNearestVisibleRow(std::span<const GridGroupDesc> groups, size_t preferredRowIndex) const noexcept;
    void ReconcileSelectionForVisibleRows(std::span<const GridGroupDesc> groups);
    [[nodiscard]] size_t CountGroupHeadersBeforeRow(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept;
    [[nodiscard]] size_t CountCollapsedRowsBeforeRow(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept;
    [[nodiscard]] double GetRowTopDip(std::span<const GridGroupDesc> groups, size_t rowIndex) const noexcept;
    [[nodiscard]] double GetBodyContentHeight(std::span<const GridGroupDesc> groups) const noexcept;
    [[nodiscard]] double GetRawVerticalScrollableExtent(std::span<const GridGroupDesc> groups) const noexcept;
    // The visible items' extents for `groups` (W10.1): the cached group layout's, built again only when the groups, the row
    // count or a row or header height changed; for any other list of groups (none, or a copy) built into `scratch`.
    [[nodiscard]] const Detail::GridRowExtents& ResolveRowExtents(std::span<const GridGroupDesc> groups,
                                                                  size_t rowCount,
                                                                  Detail::GridRowExtents& scratch) const;
    [[nodiscard]] double NormalizeVerticalScrollOffset(double offsetDip) const noexcept;
    [[nodiscard]] double NormalizeVerticalScrollOffset(double offsetDip, std::span<const GridGroupDesc> groups) const noexcept;
    [[nodiscard]] std::vector<VisibleBodyItem> BuildVisibleBodyItems(std::span<const GridGroupDesc> groups) const;
    [[nodiscard]] std::vector<VisibleBodyItem> BuildVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect) const;
    // W10.1: the same items into `items`, emptied first: a paint collects them into storage it reuses.
    void CollectVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect, std::vector<VisibleBodyItem>& items) const;
    [[nodiscard]] double GetVerticalScrollableExtent() const;
    [[nodiscard]] double GetVerticalScrollableExtent(std::span<const GridGroupDesc> groups) const;
    [[nodiscard]] float GetHorizontalScrollableExtent() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetContentRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetContentRect(std::span<const GridGroupDesc> groups) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalScrollbarRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHorizontalScrollbarRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHorizontalThumbRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetVerticalThumbHitRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHorizontalThumbHitRect() const noexcept;
    [[nodiscard]] float GetColumnLeftDip(size_t columnIndex) const noexcept;
    [[nodiscard]] GridCellLayoutMetrics ComputeCellLayoutMetrics(const ControlHost& host,
                                                                 const D2D1_RECT_F& cellRect,
                                                                 const GridColumnDesc& columnDesc,
                                                                 const GridCellData& cellData) const noexcept;
    // Visible multiline cells keep their layouts in a set-associative table keyed by value (see
    // PrepareCellTextLayout). An entry holds the text its layout was built from: the value's content, or the prefix
    // shaped for a value longer than the cell can show, which any value starting with it shares. A layout needing more
    // than a bounded key (a whole long right-to-left line) is temporary, so a scrolling grid cannot retain unbounded
    // text.
    struct CellTextLayoutCache
    {
        std::wstring text;
        wil::com_ptr<IDWriteTextFormat> format;
        wil::com_ptr<IDWriteTextLayout> layout;
        // A single-line entry's glyph runs (W9.4): captured from its layout at its first paint, which then releases the
        // layout. A released or re-keyed entry clears them and keeps their storage.
        std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter> glyphRuns;
        uint64_t keyHash       = 0u;
        uint64_t lastUse       = 0u; // Paint generation of the latest paint or hover that used the entry.
        float width            = 0.0f;
        float height           = 0.0f;
        float paintHeight      = 0.0f;
        uint32_t lineClamp     = 0u;
        uint32_t shapedUnits   = 0u;    // Single-line entry may shape only the part that can show.
        bool truncated         = false; // Paint cannot show the whole value; hover offers it in full.
        bool prefixOnly        = false; // text is the shaped prefix of a longer value.
        uint8_t breakShape     = 0u;    // With prefixOnly: how that value continues (none, a line break, a CR LF pair).
        bool glyphRunsCaptured = false; // glyphRuns draw the cell; layout is released.
        // The layout is not plain glyph runs (a colour font, an inline object, an underline, a drawing effect, sideways
        // text): the entry keeps its layout and DrawTextLayout until it is released or re-keyed.
        bool glyphRunsRefused = false;
        // Live: the entry draws its cell, from its layout or from its captured runs. A moved-from entry has no runs.
        [[nodiscard]] bool IsLive() const noexcept
        {
            return layout != nullptr || (glyphRunsCaptured && glyphRuns != nullptr);
        }
    };
    // The layout of an omitted tail (the visible lines and the omission marker), shared by the values whose visible
    // text is the same.
    struct CellDisplayLayoutCache
    {
        std::wstring text;
        wil::com_ptr<IDWriteTextFormat> format;
        wil::com_ptr<IDWriteTextLayout> layout;
        uint64_t keyHash  = 0u;
        uint64_t lastUse  = 0u;
        float width       = 0.0f;
        float paintHeight = 0.0f;
    };
    // Paint and the hover tooltip share one prepared multiline layout, so the
    // omission marker and the full-value tooltip cannot disagree. Returns the
    // retained or temporary entry, or nullptr when no text can be painted.
    [[nodiscard]] const CellTextLayoutCache* PrepareCellTextLayout(
        const ControlHost& host, const GridCellData& cellData, float width, float height, std::optional<CellTextLayoutCache>& temporary) const;
    [[nodiscard]] bool IsMultilineCellTextClipped(const ControlHost& host,
                                                  const GridCellData& cellData,
                                                  const D2D1_RECT_F& textRect,
                                                  const D2D1_RECT_F& viewportRect) const;
    // A single-line cell's caption layout, as DrawCenteredText lays it out, kept between paints in the same table as
    // multiline layouts; paint and the hover check share it. Returns the retained or temporary entry, or nullptr. A
    // retained entry that paint drew from its glyph runs holds no layout (W9.4): the runs and the width they record.
    [[nodiscard]] CellTextLayoutCache* PrepareSingleLineCellLayout(const ControlHost& host,
                                                                   const GridCellData& cellData,
                                                                   const D2D1_RECT_F& textRect,
                                                                   std::optional<CellTextLayoutCache>& temporary) const;
    // The layout of a cell drawn from glyph runs, rebuilt on demand for a draw the runs cannot make (a transform that is
    // not axis-aligned); never retained.
    [[nodiscard]] wil::com_ptr<IDWriteTextLayout> RebuildSingleLineCellLayout(const ControlHost& host, const CellTextLayoutCache& entry) const;
    // An entry's runs no longer draw it: they are cleared, and returned to _cellGlyphRunSpares (or freed when it is full).
    void RecycleCellGlyphRuns(CellTextLayoutCache& entry) const noexcept;
    [[nodiscard]] bool IsSingleLineCellTextClipped(const ControlHost& host,
                                                   const GridCellData& cellData,
                                                   const D2D1_RECT_F& textRect,
                                                   const D2D1_RECT_F& viewportRect) const;
    void DrawCellText(ControlHost& host, const GridCellData& cellData, const D2D1_RECT_F& bounds, const D2D1_COLOR_F& color) const;
    // Returns every retained layout, its string storage and the tables themselves, for a grid that stops painting (hidden,
    // detached from its host or given another model): the next paint, if any, rebuilds what it shows.
    void ReleaseCellTextResources() noexcept;
    friend struct RetainedResourceAccess;
    friend struct RetainedCacheAccess;
    mutable std::vector<CellTextLayoutCache> _cellTextLayouts;
    mutable std::vector<CellDisplayLayoutCache> _cellDisplayLayouts;
    // Cleared run storage of released entries, at most kCellGlyphRunSpareLimit (W9.4): a newly shown cell captures into
    // one without allocating, and a released entry keeps none of its own.
    mutable std::vector<std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter>> _cellGlyphRunSpares;
    mutable std::wstring _cellVisibleText; // Scratch for an omitted tail's visible text.
    // W10.1: storage a paint (its visible items, the buffers of the cell it asks the model for) and a pointer move (the
    // buffers of the cell under the pointer) reuse instead of allocating it each time. The visible items are lent to one use
    // at a time; a use nested in another (a model callback that re-enters the Grid) takes storage of its own. The cell handed
    // to the model is always a local of its caller: only its buffers are swapped in and back, emptied (its strings keep their
    // capacity, never their text, and its icon bitmap is released).
    mutable std::vector<VisibleBodyItem> _paintBodyItems;
    mutable GridCellData _scratchCellData;
    mutable uint32_t _cellDataReleases        = 0u; // counts the releases of the scratch cell: a use that saw one ends without giving back
    mutable bool _paintBodyItemsLent          = false;
    mutable uint64_t _cellTextPaintGeneration = 1u;
    mutable wil::com_ptr<IDWriteTextFormat> _cellEllipsisFormat;
    mutable wil::com_ptr<IDWriteInlineObject> _cellEllipsis;
    [[nodiscard]] VisibleColumnSpan ComputeVisibleColumnSpan(float clipRightDip) const noexcept;
    [[nodiscard]] bool HasAnimatedVisibleCells() const;
    // The sort glyphs of a column at a cross-fade progress (1: at rest, as the sort column rests).
    [[nodiscard]] GridSortGlyphVisualState ResolveSortGlyphVisualState(const ThemePalette& theme, size_t columnIndex, float progress) const noexcept;
    // The sort glyph's cross-fade progress as Paint shows it (W5.4: the motion block's field on the host's clock; 1 at rest).
    [[nodiscard]] float GetShownSortGlyphProgress(const ControlHost& host) const noexcept;
    // W5.4: the loop of the spinners, busy header and indeterminate marquees (curve.loop) as Paint shows it (its phase in
    // [0, 1); 0 at rest), and its tick: started, stopped and woken as what shows it needs. Returns whether it asks the next frame.
    [[nodiscard]] float GetShownLoopPhase(const ControlHost& host) const noexcept;
    bool AdvanceLoop(ControlHost& host, uint64_t nowTickMs, bool shown, bool frames) noexcept;
    [[nodiscard]] std::optional<size_t> ResolveHeaderBusyColumn() const noexcept;
    bool UpdateScrollbarHotState(const HitInfo& hit) noexcept;
    void SyncScrollbarAnimation(ControlHost& host) noexcept;
    void InvalidateHoverRows(ControlHost& host, std::optional<uint64_t> previousRow, std::optional<uint64_t> row) const;
    // W5.4: the hover fill of the row left fades out and of the row entered fades in (spring.micro), each in a slot of the motion
    // block with its stable row id (`previousId`, `id`); a row whose id is unknown shows its state at once, and `land` lands them all.
    [[nodiscard]] bool HoverFillLandsAtOnce(const ControlHost& host) const noexcept;
    [[nodiscard]] std::optional<uint64_t> FadingInHoverRowId() const noexcept;
    void MoveHoverFill(ControlHost& host,
                       std::optional<uint64_t> previousRow,
                       std::optional<uint64_t> previousId,
                       std::optional<uint64_t> row,
                       std::optional<uint64_t> id,
                       bool land);
    // Lands the hover fills that move (only the one fading in when `fadingInOnly`); with a host, repaints the rows they were on.
    void LandHoverFills(ControlHost* host, bool fadingInOnly);
    // W5.4: what a selection change is compared with, held on the change's own stack, never in the Grid: the rows around the
    // view before it (the visible rows the paint visits and one more on each side, at most kRows), each row's stable id and
    // whether it was selected (a row that is not Ready is not read and takes no look). MoveSelectionLooks compares the rows in
    // view after the change: each row whose selection changed moves its look in or out (spring.micro) in a slot of the motion
    // block with its id, or every row lands at once (more rows than slots, a view taller than the record, or a change of a
    // Grid that moves nothing). Neither copies the selection: their work is bounded by the rows in view.
    struct SelectionLooksBefore final
    {
        static constexpr size_t kRows = 128u;
        std::array<uint64_t, kRows> rowIds{};
        std::array<bool, kRows> wasSelected{};
        std::array<bool, kRows> read{}; // the row was Ready and its id read
        size_t firstOrdinal = 0u;       // the visible ordinal of the first row recorded
        size_t rowCount     = 0u;
        bool recorded       = false; // the rows around the view are recorded (else the change lands at once)
    };
    [[nodiscard]] SelectionLooksBefore CaptureSelectionLooks() const noexcept;
    void MoveSelectionLooks(const SelectionLooksBefore& before) noexcept;
    // Lands every moving selection look (the caller repaints the whole Grid).
    void LandSelectionLooks() noexcept;
    [[nodiscard]] bool SelectionLooksLandAtOnce() const noexcept;
    // The latest settle of a moving hover fill or selection look the last paint did not draw (0 if none).
    [[nodiscard]] uint64_t UnseenMotionSettleMs() const noexcept;
    void RequestMotionTicks(ControlHost& host) const noexcept;
    [[nodiscard]] size_t GetModelColumnIndexForDisplayIndex(size_t displayIndex) const noexcept;
    [[nodiscard]] size_t ResolveHeaderReorderTargetDisplayIndex(float xDip) const noexcept;
    void MoveColumnToDisplayIndex(size_t columnIndex, size_t targetDisplayIndex) noexcept;
    void RebuildColumnDisplayIndexLookup() const noexcept;

    // Non-owning. Caller manages model lifetime. Valid from SetModel() until Grid destruction.
    // Invalidation validated at message entry by PruneStaleInteractionState().
    friend struct ControlModelQueryAccess;
    uint64_t _modelRevision        = 0u;
    uint64_t _modelBindingRevision = 0u; // Model or delegate replaced: operations in progress stop.
    uint64_t _modelAssignment      = 0u; // Model assigned: UI Automation peers of the old rows retire.
    IGridModel* _model             = nullptr;
    // W10.3: asynchronous rows. The want is one range of rows with its generation (count 0: none).
    struct RowWant final
    {
        size_t first        = 0u;
        size_t count        = 0u;
        uint64_t generation = 0u;
    };
    // The pending episode: none; its first 150 ms, in which pending cells draw nothing; or shown, their placeholders drawn.
    enum class PendingEpisode : uint8_t
    {
        None,
        Grace,
        Shown,
    };
    // Everything the asynchronous rows need, in one block behind one pointer: allocated by SetModel when the model is an
    // IGridRowAvailability (or by SetPendingStateText or SetFailedStateText with a text), so a Grid without such a model pays
    // one pointer. The block outlives a model that is not an availability only to keep a pending-state or failed-state text
    // set before any model.
    struct RowAvailabilityState final
    {
        IGridRowAvailability* availability = nullptr; // _model as an availability, found once by SetModel
        DWORD ownerThreadId                = 0u;      // the thread that assigned it: the only one NotifyRowStatesChanged accepts
        PendingEpisode episode             = PendingEpisode::None;
        uint64_t episodeStartMs            = 0u; // on the host's animation clock: the grace's start, then the pulse's origin
        uint64_t pulseDueMs                = 0u; // the pulse step asked of the schedule (0: none), served by the Grid's Tick
        RowWant want;                            // the last want sent
        RowWant deferredWant;                    // a want held while the list moves fast, sent once it has rested 50 ms
        uint64_t deferredWantAtMs    = 0u;
        double deferredWantOffsetDip = 0.0; // the vertical offset the held want was made at
        std::wstring pendingStateText;
        std::wstring failedStateText;
        // The failed rows' text as the paint lays it out, made once and kept while its text, format, DPI and box fit.
        std::unique_ptr<Detail::FailedRowText, Detail::FailedRowTextDeleter> failedText;
        // The pending rows whose placeholders the paints drew, clipped to the body, each once: what a pulse step repaints alone
        // (W10.3; a failed row has no bars and is not kept).
        std::vector<D2D1_RECT_F> placeholderRowRects;
    };
    std::unique_ptr<RowAvailabilityState> _rowState;
    // Whether the model reports the row Pending or Failed (one GetRowRun); false at once, with no call, for a model that is not
    // an availability. A pending row's content is never read (W10.3).
    [[nodiscard]] bool IsRowContentPending(size_t rowIndex) const;
    // The same question with its answer: Ready without a call for a model that is not an availability.
    [[nodiscard]] ModelRowState GetRowContentState(size_t rowIndex) const;
    // The accessibility snapshot and providers ask the rows' states and read the pending-state text (W10.3).
    friend struct EmbeddedAccessibilityAccess;
    // The model's availability, or null: the one test of every reader that walks rows.
    [[nodiscard]] IGridRowAvailability* RowAvailability() const noexcept
    {
        return _rowState ? _rowState->availability : nullptr;
    }
    // The placeholders' opacity, taken from this one place: full, except a pending row's bars in a shown episode, which pulse
    // (curve.loop, in 50 ms steps from the instant the episode was shown) unless motion is reduced.
    [[nodiscard]] float PlaceholderOpacity(const ControlHost& host, bool failed) const noexcept;
    // A pending or failed row's cells as Paint draws them: a pending row's column separators, and a placeholder per cell when
    // showBars; a failed row's failed-state text across its cells (W10.3).
    struct PlaceholderRow final
    {
        D2D1_RECT_F rowRect         = D2D1::RectF();
        D2D1_RECT_F visibleItemRect = D2D1::RectF();
        D2D1_RECT_F bodyRect        = D2D1::RectF();
        uint64_t rowId              = 0u;
        D2D1_COLOR_F opaqueFill     = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
        D2D1_COLOR_F text           = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
        D2D1_COLOR_F separator      = D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f);
        size_t beginDisplay         = 0u;
        size_t endDisplay           = 0u;
        bool selected               = false;
        bool failed                 = false;
        bool showBars               = false;
        bool record                 = false; // keep the row's rectangle among _placeholderRowRects
    };
    void PaintPlaceholderCells(ControlHost& host, const PlaceholderRow& row) const;
    void SendRowWant(const RowWant& want) const noexcept;
    void CancelRowWant() const noexcept;
    void InvalidateArrivedRows(ControlHost& host, size_t firstRow, size_t count) const;
    void AdvanceRowAvailability(ControlHost& host, uint64_t nowTickMs);
    IGridDelegate* _delegate = nullptr;
    mutable std::vector<std::wstring> _columnIds;
    mutable std::vector<float> _columnWidths;
    mutable std::vector<size_t> _columnDisplayOrder;
    mutable std::vector<size_t> _columnDisplayIndexByModel;
    // The model's data as the grid reads it (plan W2.5; Specs/UI/UI_ControlsAndLayout.md, "Grid data caches"). The groups,
    // sorted and sanitized, with the rows of collapsed groups before each (rows have one height, so a row's top is a binary
    // search), and the column descriptions by model index. Each is filled once per data revision: SetModel, SetDelegate and
    // NotifyDataChanged move it, a group toggle refills the groups (a delegate need not publish it), ApplyColumnLayout refills the
    // columns, and a changed row, group or column count refills them too. O(groups) and O(columns), never O(rows).
    struct GroupLayoutCache
    {
        std::vector<GridGroupDesc> groups;
        std::vector<size_t> collapsedRowsBefore; // [g]: rows of the collapsed groups before group g; [groups.size()]: all of them.
        size_t rowCount        = 0u;
        size_t modelGroupCount = 0u;
        uint64_t revision      = 0u;
        bool valid             = false;
        // The visible items of these groups on the list extents (W10.1): a row's top, the body, the scroll extents and the
        // items in view are O(log groups) queries of it, so a paint, hit test, key or fling frame walks no group. Built when
        // the groups, the row count or the row or header height change (ResolveRowExtents), never per query; O(groups).
        std::unique_ptr<Detail::GridRowExtents, Detail::GridRowExtentsDeleter> rows;
    };
    struct ColumnDescCache
    {
        std::vector<GridColumnDesc> columns;
        uint64_t revision = 0u;
        bool valid        = false;
    };
    // The model's groups from the cache, refilled first when stale; empty without a model or when a model getter retired the
    // query (the caller's guard then reads stale). The span stays valid until the data revision moves or a toggle refills it.
    [[nodiscard]] std::span<const GridGroupDesc> ResolveOrderedGroups() const;
    // The model's description of a column from the cache, refilled first when stale; nullptr for a column the model does not
    // have or when a model getter retired the query.
    [[nodiscard]] const GridColumnDesc* ResolveColumnDesc(size_t columnIndex) const;
    // Whether `groups` is the cached group layout (so its collapsed-row prefix applies).
    [[nodiscard]] bool IsCachedGroupLayout(std::span<const GridGroupDesc> groups) const noexcept;
    void InvalidateGroupLayout() noexcept;
    // Returns both caches' storage, for a new model and the retained-cache drop.
    void ReleaseDataCaches() noexcept;
    // Calls visit(const VisibleBodyItem&) for the group headers and rows the body rectangle shows, in order, until it returns
    // false; BuildVisibleBodyItems collects them, hit testing stops at the first under the point and allocates nothing.
    template <typename Visit>
    void VisitVisibleBodyItems(std::span<const GridGroupDesc> groups, const D2D1_RECT_F& bodyRect, size_t rowCount, Visit&& visit) const;
    mutable GroupLayoutCache _groupLayoutCache;
    mutable ColumnDescCache _columnDescCache;
    GridSelectionModel _selectionModel;
    // The last selected row in visible/model order is not necessarily the row a Shift range reached.
    std::optional<uint64_t> _currentRowId;
    std::optional<size_t> _focusedRowIndex;
    GridSelectionMode _selectionMode = GridSelectionMode::Extended;
    GridVisualMode _visualMode       = GridVisualMode::Standard;
    GridSortSpec _sortSpec{};
    std::optional<size_t> _headerBusyColumn;
    float _rowHeightBaseDip         = 28.0f;
    float _groupHeaderHeightBaseDip = 28.0f;
    float _headerHeightBaseDip      = 32.0f;
    float _rowHeightDip             = 28.0f;
    float _groupHeaderHeightDip     = 28.0f;
    float _headerHeightDip          = 32.0f;
    // W5.7: in double, so rows beyond 2^24 DIP keep every pixel; a paint or hit-test coordinate subtracts it in double and
    // narrows only the small on-screen result.
    double _verticalScrollDip  = 0.0;
    float _horizontalScrollDip = 0.0f;
    // Scrolling feel (W5.7): the wheel spring and the touch or pen pan, fling and rubber band of the vertical offset.
    friend struct Detail::ScrollFeelAccess;
    std::unique_ptr<Detail::ScrollFeel, Detail::ScrollFeelDeleter> _scrollFeel;
    // Writes the motion's offset, marks the scroll and asks for the next frame while it moves.
    void ApplyScrollMotion(ControlHost& host, uint64_t nowUs) noexcept;
    void SyncScrollMotion() noexcept;
    // A touch or pen press on the body waits for its release (a tap) or becomes a pan past the slop.
    [[nodiscard]] bool ArmScrollPan(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) noexcept;
    [[nodiscard]] bool ContinueScrollPan(ControlHost& host, D2D1_POINT_2F point) noexcept;
    // 0: not the pan's contact; 1: the pan ended; 2: a tap, whose press the caller replays before its release.
    [[nodiscard]] int FinishScrollPan(ControlHost& host, bool lifted) noexcept;
    std::optional<float> _effectiveRowHeightDip;
    FontRole _cellTextFontRole = FontRole::Body;
    float _iconSizeDip         = 18.0f;
    uint32_t _lineClamp        = 2;
    std::optional<size_t> _hoveredRow;
    std::optional<size_t> _hoveredColumn;
    std::optional<size_t> _activeColumn;
    // The keyboard chose the current column (Ctrl+Left/Right, or RequestFocusCell): the focused row then outlines its cell.
    bool _showCurrentCell         = false;
    bool _layoutTransitionEnabled = false; // fills padding after _showCurrentCell: sizeof(Grid) does not grow for it
    struct GridPointerGesture
    {
        enum class Kind : uint8_t
        {
            None,
            HeaderPress,
            HeaderReorderDrag,
            ColumnResize,
            VerticalThumbDrag,
            HorizontalThumbDrag,
        };

        Kind kind                 = Kind::None;
        size_t column             = 0u;
        size_t targetDisplayIndex = 0u;
        float originXDip          = 0.0f;
        float initialWidthDip     = 0.0f;

        [[nodiscard]] bool IsActive() const noexcept
        {
            return kind != Kind::None;
        }
        [[nodiscard]] bool IsHeaderPress() const noexcept
        {
            return kind == Kind::HeaderPress;
        }
        [[nodiscard]] bool IsHeaderReorder() const noexcept
        {
            return kind == Kind::HeaderReorderDrag;
        }
        [[nodiscard]] bool IsColumnResize() const noexcept
        {
            return kind == Kind::ColumnResize;
        }
        [[nodiscard]] bool IsVerticalThumbDrag() const noexcept
        {
            return kind == Kind::VerticalThumbDrag;
        }
        [[nodiscard]] bool IsHorizontalThumbDrag() const noexcept
        {
            return kind == Kind::HorizontalThumbDrag;
        }
        [[nodiscard]] bool IsDragActive() const noexcept
        {
            return kind != Kind::None && kind != Kind::HeaderPress;
        }
        void Reset() noexcept
        {
            kind               = Kind::None;
            column             = 0u;
            targetDisplayIndex = 0u;
            originXDip         = 0.0f;
            initialWidthDip    = 0.0f;
        }
    };

    void CancelPointerGesture() noexcept
    {
        _pointerGesture.Reset();
        _dragThumbOffsetDip = 0.0f;
    }

    GridPointerGesture _pointerGesture;
    ScrollbarHotPart _verticalScrollbarHotPart   = ScrollbarHotPart::None;
    ScrollbarHotPart _horizontalScrollbarHotPart = ScrollbarHotPart::None;
    // The scrollbars' hot strengths (track, thumb) the last change left (W5.4): what Paint shows while no field of the motion
    // block moves them.
    struct ScrollbarHotRest final
    {
        float track = 0.0f;
        float thumb = 0.0f;
    };
    ScrollbarHotRest _verticalScrollbarHotRest{};
    ScrollbarHotRest _horizontalScrollbarHotRest{};
    float _dragThumbOffsetDip = 0.0f;
    bool _headerBusy          = false;
    mutable std::optional<bool> _animatedVisibleCells;
    // W5.4: an indeterminate marquee in view (or one that may be: the answer came from the model, not a whole paint), so the
    // loop moves every frame; spinners alone step (Grid::AdvanceLoop).
    mutable bool _marqueeShown = false;
    void StateMotion(const ControlHost& host, bool& loop, uint64_t& settleTickMs) const noexcept;
    friend struct MotionScheduleAccess;
    std::wstring _emptyStateText;
    // Keep test counters in the layout for all builds so ENABLE_TESTS only
    // affects helper APIs, not the object ABI across project boundaries.
    mutable uint64_t _debugPaintCount                          = 0u;
    mutable uint64_t _debugTextLayoutLookups                   = 0u;
    mutable uint64_t _debugTextLayoutHits                      = 0u;
    mutable uint64_t _debugTextLayoutCreations                 = 0u;
    mutable uint64_t _debugTextLayoutShapedUnits               = 0u;
    size_t _debugTextLayoutEntryLimit                          = 0u; // 0: the default ceiling.
    uint64_t _debugHeaderResizeDownCount                       = 0u;
    uint64_t _debugResizeMoveCount                             = 0u;
    float _debugLastResizeDeltaDip                             = 0.0f;
    float _debugLastResizeWidthDip                             = 0.0f;
    uint64_t _debugHeaderReorderStartCount                     = 0u;
    uint64_t _debugHeaderReorderCommitCount                    = 0u;
    uint64_t _debugHeaderReorderNoOpCount                      = 0u;
    size_t _debugLastHeaderReorderColumn                       = 0u;
    size_t _debugLastHeaderReorderFromDisplayIndex             = 0u;
    size_t _debugLastHeaderReorderRawTargetDisplayIndex        = 0u;
    size_t _debugLastHeaderReorderNormalizedTargetDisplayIndex = 0u;
    // Motion (W5.4): the sort glyph's cross-fade (spring.micro) with the two sort states it fades between, the scrollbars'
    // hot strengths (spring.micro), the loop of the spinners and marquees (curve.loop) and the rows' moving hover fills and
    // selection looks (spring.micro, a few slots each), defined in src/Controls/DxUi.Grid.cpp. Allocated by the first change
    // that moves on a host; released once every field rests.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    std::unique_ptr<Motion, MotionDeleter> _motion;
    Motion& EnsureMotion() noexcept;
    // The rows' glide after a data change (W5.5; SetLayoutTransitionEnabled), defined in src/Controls/DxUi.Grid.cpp: the rows the
    // last whole paint drew (stable id, drawn top) and the rows that glide. Allocated by the first whole paint with the transition
    // on and released when it is turned off or the Grid is hidden: a Grid with it off holds this empty pointer only.
    struct RowGlide;
    struct RowGlideDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(RowGlide* glide) const noexcept;
    };
    mutable std::unique_ptr<RowGlide, RowGlideDeleter> _rowGlide;
    friend struct GridRowGlideAccess;
    // Every row at rest at once; `forgetDrawn` also forgets the last paint's rows (the next change then lands at once).
    void LandRowGlide(bool forgetDrawn) const noexcept;
    // The glide's frame: lands it where it must land, else advances it and repaints the body. Returns whether it still moves.
    bool AdvanceRowGlide(ControlHost& host, uint64_t nowTickMs) noexcept;
};
#pragma warning(pop)

ThemePalette MakeDefaultThemePalette(bool dark) noexcept;
ThemePalette MakeThemePalette(const ThemeColors& viewerTheme) noexcept;
void RefreshAccentVariants(ThemePalette& palette, bool darkBase) noexcept;

[[nodiscard]] ButtonVisualStyle ResolveButtonVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool primary, bool toggled = false) noexcept;
[[nodiscard]] ButtonVisualStyle ResolveButtonVisualStyle(const ThemePalette& theme,
                                                         bool enabled,
                                                         bool hovered,
                                                         bool pressed,
                                                         bool focused,
                                                         bool keyboardFocused,
                                                         bool primary,
                                                         float hoverStrength,
                                                         float focusStrength,
                                                         bool toggled = false) noexcept;
[[nodiscard]] LabelVisualStyle ResolveLabelVisualStyle(const ThemePalette& theme, const std::optional<D2D1_COLOR_F>& textColorOverride) noexcept;
[[nodiscard]] ButtonVisualStyle ResolveButtonAppearanceVisualStyle(const ThemePalette& theme,
                                                                   ButtonVisualStyle style,
                                                                   ButtonAppearance appearance,
                                                                   bool enabled,
                                                                   bool pressed,
                                                                   bool primary,
                                                                   bool checked,
                                                                   float hoverStrength) noexcept;
[[nodiscard]] ToggleVisualStyle ResolveToggleVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool checked) noexcept;
[[nodiscard]] ToggleVisualStyle ResolveToggleVisualStyle(const ThemePalette& theme,
                                                         bool enabled,
                                                         bool hovered,
                                                         bool pressed,
                                                         bool focused,
                                                         bool keyboardFocused,
                                                         bool checked,
                                                         float hoverStrength,
                                                         float focusStrength) noexcept;
[[nodiscard]] CheckboxVisualStyle ResolveCheckboxVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool checked) noexcept;
[[nodiscard]] CheckboxVisualStyle ResolveCheckboxVisualStyle(const ThemePalette& theme,
                                                             bool enabled,
                                                             bool hovered,
                                                             bool pressed,
                                                             bool focused,
                                                             bool keyboardFocused,
                                                             bool checked,
                                                             float hoverStrength,
                                                             float focusStrength) noexcept;
[[nodiscard]] RadioButtonVisualStyle ResolveRadioButtonVisualStyle(
    const ThemePalette& theme, bool enabled, bool hovered, bool pressed, bool focused, bool keyboardFocused, bool checked) noexcept;
[[nodiscard]] RadioButtonVisualStyle ResolveRadioButtonVisualStyle(const ThemePalette& theme,
                                                                   bool enabled,
                                                                   bool hovered,
                                                                   bool pressed,
                                                                   bool focused,
                                                                   bool keyboardFocused,
                                                                   bool checked,
                                                                   float hoverStrength,
                                                                   float focusStrength) noexcept;
[[nodiscard]] ProgressBarVisualStyle ResolveProgressBarVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] ToolbarVisualStyle ResolveToolbarVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] ColorSwatchVisualStyle ResolveColorSwatchVisualStyle(const ThemePalette& theme,
                                                                   bool enabled,
                                                                   bool hovered,
                                                                   bool pressed,
                                                                   bool focused,
                                                                   bool keyboardFocused                      = false,
                                                                   const std::optional<uint32_t>& swatchArgb = std::nullopt) noexcept;
[[nodiscard]] CardPanelVisualStyle ResolveCardPanelVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] TooltipVisualStyle ResolveTooltipVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] TextFieldVisualStyle ResolveTextFieldVisualStyle(const ThemePalette& theme,
                                                               bool enabled,
                                                               bool hovered,
                                                               bool focused,
                                                               bool keyboardFocused,
                                                               std::optional<D2D1_COLOR_F> caretColorOverride = std::nullopt) noexcept;
[[nodiscard]] GridSurfaceVisualStyle ResolveGridSurfaceVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] TreeSurfaceVisualStyle ResolveTreeSurfaceVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] GridHeaderVisualStyle ResolveGridHeaderVisualStyle(const ThemePalette& theme) noexcept;
[[nodiscard]] GridCheckboxVisualStyle ResolveGridCheckboxVisualStyle(
    const ThemePalette& theme, const D2D1_COLOR_F& rowFill, const D2D1_COLOR_F& rowText, bool enabled, bool hovered, bool selected, bool checked) noexcept;
[[nodiscard]] GridSwatchVisualStyle ResolveGridSwatchVisualStyle(
    const ThemePalette& theme, const D2D1_COLOR_F& rowFill, const D2D1_COLOR_F& rowText, bool selected, const GridCellData& cellData) noexcept;
[[nodiscard]] GridBadgeVisualStyle ResolveGridBadgeVisualStyle(
    const ThemePalette& theme, const D2D1_COLOR_F& rowFill, const D2D1_COLOR_F& rowText, bool selected, AdornmentTone tone) noexcept;
[[nodiscard]] TreeBadgeVisualStyle ResolveTreeBadgeVisualStyle(const ThemePalette& theme, AdornmentTone tone) noexcept;
[[nodiscard]] ComboBoxVisualStyle ResolveComboBoxVisualStyle(
    const ThemePalette& theme, ComboBoxVariant variant, bool enabled, bool hovered, bool popupOpen, bool focused, bool keyboardFocused) noexcept;
[[nodiscard]] float EvaluateEasing(EasingCurve curve, float t) noexcept;
[[nodiscard]] SortDirection NextSortDirection(SortDirection current) noexcept;
[[nodiscard]] VisibleSpan ComputeVisibleSpan(uint64_t totalItems, float itemExtentDip, float scrollOffsetDip, float viewportExtentDip) noexcept;
[[nodiscard]] std::optional<size_t> FindMnemonicTextIndex(std::wstring_view text, wchar_t mnemonic) noexcept;
void ShutdownAllWindowHostsForProcessExit() noexcept;
void ShutdownNativeTextInputForCurrentThread() noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
[[nodiscard]] size_t DebugGetAttachedWindowHostCount() noexcept;
[[nodiscard]] uint32_t DebugGetSharedWindowHostAttachmentCountForThread(DWORD threadId) noexcept;
void DebugClearClipboardFallbackText() noexcept;
[[nodiscard]] bool DebugSetClipboardFallbackText(std::wstring_view text) noexcept;
[[nodiscard]] std::optional<std::wstring> DebugReadClipboardFallbackText() noexcept;
[[nodiscard]] bool DebugWriteClipboardUnicodeText(HWND ownerWindow, std::wstring_view text) noexcept;
#endif

// ── Editor consumer controls ─────────────────────────────────────────────
// Generic controls an editor-class consumer composes into its own chrome (split panes, numeric inspectors, a
// color picker). None of them knows about documents, layers, brushes or application settings.

enum class SplitterOrientation : uint8_t
{
    Vertical,   // The separator is a vertical bar: first pane left, second pane right (mirrored in RTL).
    Horizontal, // The separator is a horizontal bar: first pane above, second pane below.
};

enum class SplitterChangePhase : uint8_t
{
    Preview,
    Commit,
    Cancel,
};

struct SplitterChange
{
    SplitterChangePhase phase;
    float position;
};

// A draggable separator between two panes whose bounds the consumer applies. Position is the DIP offset of the
// separator's leading edge from the control's leading edge, clamped by the pane minimums. Dragging previews,
// releasing commits, Escape or capture loss restores the drag start. Left/Right (Up/Down) step, Shift steps
// further, Home/End go to the limits; keyboard changes commit. The persistable position is consumer state.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class Splitter final : public Control
{
    friend struct HeldPressAccess;

public:
    static constexpr float kDefaultThicknessDip   = 6.0f;
    static constexpr float kDefaultMinimumPaneDip = 48.0f;
    static constexpr float kKeyboardStepDip       = 8.0f;
    static constexpr float kKeyboardLargeStepDip  = 32.0f;
    static constexpr float kHitSlopDip            = 2.0f;

    Splitter();
    // A quiet idle divider keeps the full resize hit target; hover/drag/focus/contrast retain the handle.
    void SetSubtle(bool subtle) noexcept;
    [[nodiscard]] bool IsSubtle() const noexcept;

    void SetOrientation(SplitterOrientation orientation) noexcept;
    [[nodiscard]] SplitterOrientation GetOrientation() const noexcept;
    void SetThickness(float thicknessDip) noexcept;
    [[nodiscard]] float GetThickness() const noexcept;
    void SetMinimumFirstPane(float minimumDip) noexcept;
    [[nodiscard]] float GetMinimumFirstPane() const noexcept;
    void SetMinimumSecondPane(float minimumDip) noexcept;
    [[nodiscard]] float GetMinimumSecondPane() const noexcept;
    // Clamps and repaints without notifying; use it to apply persisted or resize-derived positions.
    void SetPosition(float positionDip) noexcept;
    [[nodiscard]] float GetPosition() const noexcept;
    // One committed programmatic change; false while dragging, when disabled, or for a non-finite value.
    bool RequestPosition(ControlHost& host, float positionDip) noexcept;
    void SetOnChange(std::function<void(SplitterChange)> onChange);
    [[nodiscard]] bool IsDragging() const noexcept;
    [[nodiscard]] float ClampPosition(float positionDip) const noexcept;
    [[nodiscard]] D2D1_RECT_F GetFirstPaneBounds() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetSecondPaneBounds() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetSeparatorBounds() const noexcept;

    [[nodiscard]] D2D1_RECT_F GetHitBounds() const noexcept override;
    void Paint(ControlHost& host) const override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;

protected:
    void OnBoundsChanged() noexcept override;
    [[nodiscard]] WindowHostCursorKind ResolveCursorKind(ControlHost& host, D2D1_POINT_2F pointDip) const noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;
    void OnHoverChanged(ControlHost& host, bool hovered) override;
    // Lands the separator's motion when it is disabled (W5.4).
    void OnEnabledChanged(bool enabled) noexcept override;

private:
    // Motion (W5.4): the hover, drag (press) and focus-ring progress, one spring.micro field each, defined in
    // src/Controls/DxUi.EditorControls.cpp. Allocated by the first state change that moves on a host and released by the
    // Tick that lands its last field; _motionRest always holds each field's target (bit per MotionField).
    enum class MotionField : uint8_t
    {
        Hover,
        Press,
        Focus,
        Count,
    };
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The field's progress at the host's animation clock (its target without the block).
    [[nodiscard]] float MotionProgress(const ControlHost& host, MotionField field) const noexcept;
    // The field's target: 1 or 0.
    [[nodiscard]] float MotionRestProgress(MotionField field) const noexcept;
    // Moves the field toward `on` (1) or off (0) under spring.micro: at once with no motion without a host, before the
    // first paint on it, when hidden or disabled, under MotionMode::Remove, and in High Contrast.
    void MoveMotion(MotionField field, bool on) noexcept;
    void NotifyChange(SplitterChangePhase phase) noexcept;
    bool _subtle        = false;
    uint8_t _motionRest = 0u; // W5.4: bit per MotionField, its target
    [[nodiscard]] float Extent() const noexcept;
    [[nodiscard]] float PointerAxis(D2D1_POINT_2F point) const noexcept;

    std::shared_ptr<const std::function<void(SplitterChange)>> _onChange;
    std::unique_ptr<Motion, MotionDeleter> _motion;
    SplitterOrientation _orientation = SplitterOrientation::Vertical;
    float _thicknessDip              = kDefaultThicknessDip;
    float _minimumFirstDip           = kDefaultMinimumPaneDip;
    float _minimumSecondDip          = kDefaultMinimumPaneDip;
    float _positionDip               = kDefaultMinimumPaneDip;
    float _dragStartPositionDip      = 0.0f;
    float _dragPointerOffsetDip      = 0.0f;
    bool _dragging                   = false;
};
#pragma warning(pop)

enum class NumericStepperChangePhase : uint8_t
{
    Preview,
    Commit,
    Cancel,
};

struct NumericStepperChange
{
    NumericStepperChangePhase phase;
    double value;
};

// A labeled numeric field with step buttons and keyboard nudge for inspectors and dialogs. Typing previews as soon
// as the text parses; Enter, focus loss, the buttons, Up/Down (Shift: large step) commit; Escape cancels the edit
// and restores the committed value. Values clamp to [minimum, maximum] and format with a fixed number of decimals.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class NumericStepper final : public Panel
{
public:
    static constexpr float kDefaultHeightDip = 32.0f;
    static constexpr float kButtonWidthDip   = 22.0f;
    static constexpr float kGapDip           = 4.0f;

    NumericStepper();

    void SetLabel(std::wstring label, float widthDip);
    [[nodiscard]] std::wstring_view GetLabel() const noexcept;
    void SetUnit(std::wstring unit, float widthDip);
    [[nodiscard]] std::wstring_view GetUnit() const noexcept;
    // Names the step buttons for UI Automation (their glyphs say nothing to a screen reader). The defaults are the
    // English "Increase" and "Decrease"; a consumer supplies complete localized names ("Augmenter la largeur").
    void SetStepButtonNames(std::wstring increaseName, std::wstring decreaseName);
    void SetMinimum(double minimum) noexcept;
    [[nodiscard]] double GetMinimum() const noexcept;
    void SetMaximum(double maximum) noexcept;
    [[nodiscard]] double GetMaximum() const noexcept;
    void SetStep(double step) noexcept;
    [[nodiscard]] double GetStep() const noexcept;
    void SetLargeStep(double step) noexcept;
    [[nodiscard]] double GetLargeStep() const noexcept;
    void SetDecimals(uint8_t decimals) noexcept;
    [[nodiscard]] uint8_t GetDecimals() const noexcept;
    // Clamps, updates the text and repaints without notifying.
    void SetValue(double value) noexcept;
    [[nodiscard]] double GetValue() const noexcept;
    // One committed change; false when disabled or for a non-finite value.
    bool RequestValue(ControlHost& host, double value) noexcept;
    // One step (large: the large step) in `direction` (+1 / -1), committed; false when disabled or at the limit.
    bool Nudge(ControlHost& host, int direction, bool large) noexcept;
    void SetOnChange(std::function<void(NumericStepperChange)> onChange);
    [[nodiscard]] bool IsEditing() const noexcept;
    [[nodiscard]] TextField& Field() noexcept;
    [[nodiscard]] const TextField& Field() const noexcept;
    [[nodiscard]] Button& IncrementButton() noexcept;
    [[nodiscard]] Button& DecrementButton() noexcept;
    [[nodiscard]] std::wstring FormatValue(double value) const;
    // Accepts an optional sign, digits, and one '.' or ',' fraction; surrounding whitespace is ignored. Full-width and
    // Arabic-Indic digits, signs and separators read as their ASCII equivalents.
    [[nodiscard]] static std::optional<double> ParseValue(std::wstring_view text) noexcept;

    void Paint(ControlHost& host) const override;
    // Every child is one of the stepper's own parts (Field() and the step buttons): none can be taken out or cleared.
    [[nodiscard]] std::unique_ptr<Control> TakeChild(size_t index) noexcept override;
    void ClearChildren() noexcept override;

protected:
    [[nodiscard]] HRESULT MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const override;
    void OnBoundsChanged() noexcept override;
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnFlowDirectionChanged() noexcept override;

private:
    void Arrange() noexcept;
    void SyncText();
    [[nodiscard]] double ClampValue(double value) const noexcept;
    bool CommitEdit(ControlHost* host) noexcept;
    void CancelEdit(ControlHost* host) noexcept;
    void ApplyValue(ControlHost* host, double value, NumericStepperChangePhase phase) noexcept;
    void NotifyChange(NumericStepperChangePhase phase) noexcept;

    std::shared_ptr<const std::function<void(NumericStepperChange)>> _onChange;
    TextField* _field  = nullptr;
    Button* _increment = nullptr;
    Button* _decrement = nullptr;
    std::wstring _label;
    std::wstring _unit;
    float _labelWidthDip = 0.0f;
    float _unitWidthDip  = 0.0f;
    double _minimum      = -1.0e9;
    double _maximum      = 1.0e9;
    double _step         = 1.0;
    double _largeStep    = 10.0;
    double _value        = 0.0;
    double _editStart    = 0.0;
    uint8_t _decimals    = 0;
    bool _editing        = false;
    bool _editPreviewed  = false; // The open edit sent a preview, so it must end with Commit or Cancel.
    bool _syncing        = false;
};
#pragma warning(pop)

struct HsvColor
{
    float hue        = 0.0f; // degrees, 0 ≤ hue < 360
    float saturation = 0.0f; // 0…1
    float value      = 0.0f; // 0…1
};

// Grays and black have no hue of their own; `previous` keeps the last hue (and saturation for black) so a picker
// field does not jump while the user drags through the gray axis.
[[nodiscard]] HsvColor HsvFromArgb(uint32_t argb, const HsvColor* previous = nullptr) noexcept;
[[nodiscard]] uint32_t ArgbFromHsv(const HsvColor& hsv, uint8_t alpha = 255u) noexcept;
// "#RRGGBB", "RRGGBB", "#RGB" or "RGB" (case-insensitive, surrounding whitespace ignored); alpha is opaque.
[[nodiscard]] std::optional<uint32_t> ParseHexColor(std::wstring_view text) noexcept;
[[nodiscard]] std::wstring FormatHexColor(uint32_t argb);

enum class ColorPickerChangePhase : uint8_t
{
    Preview,
    Commit,
    Cancel,
};

struct ColorPickerChange
{
    ColorPickerChangePhase phase;
    uint32_t argb;
};

// HSV field, hue strip, R/G/B steppers, hex field, new/current swatches, OK and Cancel. Pointer drags and typed
// values preview; OK or Enter commit; Escape, Cancel, or capture loss during a drag cancel and restore the current
// color. Eyedropping outside the picker is the host's job: it feeds `SampleColor`. Strings are consumer-supplied.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class ColorPicker final : public Panel
{
    friend struct HeldPressAccess;

public:
    static constexpr float kDefaultWidthDip  = 316.0f;
    static constexpr float kDefaultHeightDip = 236.0f;
    static constexpr float kFieldDip         = 160.0f;
    static constexpr float kHueStripWidthDip = 20.0f;
    static constexpr float kGapDip           = 8.0f;
    static constexpr float kSwatchDip        = 28.0f; // swatch height
    static constexpr float kSwatchWidthDip   = 44.0f; // wide enough for a short caption beneath
    static constexpr float kRowDip           = 28.0f;
    static constexpr float kButtonWidthDip   = 72.0f;

    struct Labels
    {
        std::wstring newColor     = L"New";
        std::wstring currentColor = L"Current";
        std::wstring hex          = L"Hex";
        std::wstring red          = L"R";
        std::wstring green        = L"G";
        std::wstring blue         = L"B";
        std::wstring ok           = L"OK";
        std::wstring cancel       = L"Cancel";
        // The names assistive technologies read for the R/G/B fields' step buttons (whole phrases, as word order
        // varies between languages).
        std::wstring increaseRed   = L"Increase red";
        std::wstring decreaseRed   = L"Decrease red";
        std::wstring increaseGreen = L"Increase green";
        std::wstring decreaseGreen = L"Decrease green";
        std::wstring increaseBlue  = L"Increase blue";
        std::wstring decreaseBlue  = L"Decrease blue";
        // Room for translated captions: the R/G/B caption slot, the hex caption slot and each swatch (which its
        // caption fits beneath), each at most kMaxLabelWidthDip. A picker wider than kDefaultWidthDip leaves room for
        // wider swatches.
        float channelLabelWidthDip = 14.0f;
        float hexLabelWidthDip     = 26.0f;
        float swatchWidthDip       = kSwatchWidthDip;
    };
    static constexpr float kMaxLabelWidthDip = 4096.0f;

    ColorPicker();

    void SetLabels(Labels labels);
    [[nodiscard]] const Labels& GetLabels() const noexcept;
    // The editing color and the current (reference) swatch, without notifying.
    void SetColor(uint32_t argb) noexcept;
    [[nodiscard]] uint32_t GetColor() const noexcept;
    void SetCurrentColor(uint32_t argb) noexcept;
    [[nodiscard]] uint32_t GetCurrentColor() const noexcept;
    [[nodiscard]] HsvColor GetHsv() const noexcept;
    // A host-sampled color (eyedropper) becomes the editing color and previews.
    void SampleColor(ControlHost& host, uint32_t argb) noexcept;
    void Commit(ControlHost& host) noexcept;
    void Cancel(ControlHost& host) noexcept;
    void SetOnChange(std::function<void(ColorPickerChange)> onChange);
    [[nodiscard]] bool IsDragging() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetFieldRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetHueStripRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetNewSwatchRect() const noexcept;
    [[nodiscard]] D2D1_RECT_F GetCurrentSwatchRect() const noexcept;
    // Its field, strip and swatches keep their sizes in a smaller box and are drawn past it: the reach covers them.
    [[nodiscard]] PaintOverhang GetPaintOverhang(const ControlHost& host) const noexcept override;
    [[nodiscard]] NumericStepper& RedField() noexcept;
    [[nodiscard]] NumericStepper& GreenField() noexcept;
    [[nodiscard]] NumericStepper& BlueField() noexcept;
    [[nodiscard]] TextField& HexField() noexcept;
    [[nodiscard]] Button& OkButton() noexcept;
    [[nodiscard]] Button& CancelButton() noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] bool DebugHasCachedBrushes() const noexcept;
#endif

    void Paint(ControlHost& host) const override;
    bool OnMouseDown(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnMouseMove(ControlHost& host, D2D1_POINT_2F point, UINT modifiers) override;
    bool OnMouseUp(ControlHost& host, D2D1_POINT_2F point, bool rightButton, UINT modifiers) override;
    bool OnKeyDown(ControlHost& host, UINT virtualKey, UINT modifiers) override;
    void OnCaptureLost(ControlHost& host) override;
    bool Tick(ControlHost& host, uint64_t nowTickMs) override;
    // Every child is one of the picker's own parts (the channel steppers, the hex field and the buttons): none can be
    // taken out or cleared.
    [[nodiscard]] std::unique_ptr<Control> TakeChild(size_t index) noexcept override;
    void ClearChildren() noexcept override;

protected:
    void PropagateHost(ControlHost* host) noexcept override;
    void OnBoundsChanged() noexcept override;
    // Also lands the focus ring's motion when the picker is disabled (W5.4).
    void OnEnabledChanged(bool enabled) noexcept override;
    void OnFlowDirectionChanged() noexcept override;
    void OnFocusChanged(ControlHost& host, bool focused) override;

private:
    enum class Drag : uint8_t
    {
        None,
        Field,
        Hue,
    };
    // Motion (W5.4): the focus ring's opacity, one spring.micro field, defined in src/Controls/DxUi.EditorControls.cpp.
    // Allocated by the first focus change that moves on a host and released by the Tick that lands it; _focusShown always
    // holds its target.
    struct Motion;
    struct MotionDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(Motion* motion) const noexcept;
    };
    // The ring's opacity at the host's animation clock (its target without the block; its target in High Contrast).
    [[nodiscard]] float FocusRingProgress(const ControlHost& host) const noexcept;

    void Arrange() noexcept;
    void ApplyHsv(ControlHost* host, HsvColor hsv, bool notify) noexcept;
    // `source` is the child whose edit produced the color; it keeps its text, caret and undo history.
    void ApplyArgb(ControlHost* host, uint32_t argb, bool notify, const Control* source = nullptr) noexcept;
    void SyncChildren(const Control* source = nullptr) noexcept;
    void NotifyChange(ColorPickerChangePhase phase) noexcept;
    void UpdateFromPoint(ControlHost& host, D2D1_POINT_2F point) noexcept;
    void EnsureBrushes(ControlHost& host) const noexcept;

    std::shared_ptr<const std::function<void(ColorPickerChange)>> _onChange;
    Labels _labels;
    D2D1_RECT_F _hexCaptionRect = D2D1::RectF(); // Arranged beside the hex field; Paint draws the caption there.
    NumericStepper* _red        = nullptr;
    NumericStepper* _green      = nullptr;
    NumericStepper* _blue       = nullptr;
    TextField* _hex             = nullptr;
    Button* _ok                 = nullptr;
    Button* _cancel             = nullptr;
    HsvColor _hsv;
    uint32_t _argb    = 0xFF000000u;
    uint32_t _current = 0xFF000000u;
    Drag _drag        = Drag::None;
    bool _syncing     = false;
    bool _focusShown  = false; // W5.4: the focus ring's target
    std::unique_ptr<Motion, MotionDeleter> _motion;
    // Hue-independent unit-space gradients, placed by a brush transform: neither a hue change nor a layout move
    // recreates them. The retained device reference keeps a recreated device from aliasing the cached one. They
    // belong to the host being painted for, so a host change releases them (PropagateHost). The arrangement follows
    // the flow direction through OnFlowDirectionChanged, which a move announces (Control::Reparent).
    friend struct RetainedCacheAccess;
    mutable wil::com_ptr<ID2D1Device> _brushDevice;
    mutable wil::com_ptr<ID2D1LinearGradientBrush> _saturationBrush;
    mutable wil::com_ptr<ID2D1LinearGradientBrush> _valueBrush;
    mutable wil::com_ptr<ID2D1LinearGradientBrush> _hueBrush;
};
#pragma warning(pop)

// Borrowed scheduler (Specs/Core/Core_PerformanceAndResources.md, "Borrowed scheduler"; W10.2). DxUi owns no worker thread:
// an application that has one may lend it to a host through ControlHost::SetWorkScheduler, exactly as it lends the device.
// What moves is exactly this: a RichTextEditor's Markdown parse and semantic build, after the first slice of each request. The
// owner thread begins every request and runs its first slice (one cooperative budget) exactly as without a scheduler; only
// the work that slice leaves is handed to the scheduler as a work item. Everything else stays on the owner thread: DirectWrite
// text layout, painting, UI Automation and the rest of preparation. Image decoding is the application's own work (it receives
// image requests and decodes them where it chooses); the library decodes nothing. Without a scheduler every host keeps its
// cooperative owner-thread slicing, unchanged.
//
// Waiting holds the whole host's frame. While an item is away the host presents no new frame, as during a cooperative
// preparation, for as long as the scheduler takes: a window host does not paint the frame, and an embedded view's Prepare
// returns S_FALSE. Meanwhile the last frame stays, text and keyboard input stay open, and edits are accepted. An item that is
// never completed holds the frame until the scheduler is replaced or removed. (An embedded view also refuses pointer input
// and cancels a gesture captured over the waiting control, as while a cooperative preparation continues. An edit cancels the
// item: an unstarted one is taken back at once, a running one stops at its next step and its result is discarded; the new
// request's own leftover work goes to the same scheduler.) The host asks for no turn of its own while it waits: an embedded
// view's NeedsPreparation is false until something else changes or the item completes, and a window host schedules no frame
// for it. The item's Complete asks for the turn as that host's cooperative continuation does: an embedded view calls
// requestPreparation, with no whole repaint and no UI Automation invalidation of its own; a window host invalidates for a
// continuation frame, which repaints the whole window and raises an undeclared UI Automation invalidation, as every window
// host continuation does. A one-character edit is prepared in its first slice and submits nothing; a request larger than its
// first slice takes one round trip for the rest of its parse and one for the rest of its build.
//
// A work item reads and writes only state it owns. Execute does the work, on any thread, at most once, and never touches a
// host, a control, Direct2D, Direct3D, DirectWrite or UI Automation. Complete returns the item to its host: it is called
// exactly once, on the thread that submitted the item (the host's UI thread), after Execute has returned, or instead of
// Execute when the scheduler drops the item (the host then does that work cooperatively). The host publishes a result at its
// next preparation after Complete, never earlier, and only when the request it was made for is still current; a stale or
// cancelled result is discarded. An item may be completed, executed or destroyed after its host and control are gone: it
// then publishes nothing and touches nothing it does not own.
class WorkItem
{
public:
    virtual ~WorkItem()              = default;
    virtual void Execute() noexcept  = 0;
    virtual void Complete() noexcept = 0;
};
// The application's scheduler. Submit is called on the host's UI thread during a preparation, and returns at once. S_OK
// accepts the item (the scheduler then owns its Execute and Complete calls as WorkItem says); any failure refuses it, the
// scheduler never calls it, and the host does that work cooperatively. Submit may run the item synchronously, Execute and
// even Complete, before it returns. A scheduler that never completes an accepted item holds the whole host's frame (see
// "Waiting" above) and the host asks for no further turn; replacing or removing the scheduler (SetWorkScheduler) gives the
// work back to the host. The host keeps its own reference to every item it submitted until the item comes back: a scheduler
// that lets go of an item without calling it frees nothing while the host waits for it.
class IWorkScheduler
{
public:
    virtual ~IWorkScheduler()                                                     = default;
    [[nodiscard]] virtual HRESULT Submit(std::shared_ptr<WorkItem> item) noexcept = 0;
};
// Header capability: WorkItem, IWorkScheduler and ControlHost::SetWorkScheduler (borrowed scheduler, W10.2).
#define DXUI_HAS_WORK_SCHEDULER 1

namespace Detail
{
// The record marks of incremental UI Automation publication, private to the library (DxUi.Internal.h).
struct AccessibilityRecordMarks;
// Not final: an empty deleter that is not final keeps the owning pointer one pointer wide.
struct AccessibilityRecordMarksDeleter
{
    void operator()(AccessibilityRecordMarks* marks) const noexcept;
};
// A native host's frame pacer (W3.6; src/Controls/DxUi.FramePacer.h): private to the library.
class FramePacer;
// Not final, as above: the owning pointer stays one pointer wide.
struct FramePacerDeleter
{
    void operator()(FramePacer* pacer) const noexcept;
};
} // namespace Detail

class ControlHost final
{
public:
    enum class PresentationMode : uint8_t
    {
        HwndSwapChain,
        CompositionSwapChain,
    };

    struct AttachOptions final
    {
        PresentationMode presentationMode = PresentationMode::HwndSwapChain;
        // Select WARP before the owner thread's native graphics pool is in use.
        // Default attachments inherit that policy. Conflicting forced requests
        // fail with ERROR_INVALID_STATE without changing existing peers.
        bool forceWarp = false;
        // Submit bounded batches only while painting the first full native swap-chain frame after a reset.
        bool batchInitialRootChildren = false;
    };

    ControlHost();
    ~ControlHost();

    ControlHost(const ControlHost&)            = delete;
    ControlHost(ControlHost&&)                 = delete;
    ControlHost& operator=(const ControlHost&) = delete;
    ControlHost& operator=(ControlHost&&)      = delete;

    [[nodiscard]] bool Attach(HWND hwnd) noexcept;
    [[nodiscard]] bool Attach(HWND hwnd, const AttachOptions& options) noexcept;
    void Detach() noexcept;

    void SetTheme(const ThemePalette& palette) noexcept;
    [[nodiscard]] const ThemePalette& GetTheme() const noexcept;

    void SetRoot(std::unique_ptr<Control> root);
    [[nodiscard]] Control* GetRoot() noexcept;
    [[nodiscard]] const Control* GetRoot() const noexcept;

    bool SetTooltip(std::wstring text, const D2D1_POINT_2F& originDip);
    // Persistent full-value inspection: keyboard scrolling, wheel or touch drag, Escape/outside press to dismiss.
    // It uses the existing logical focus and never activates the native window.
    bool InspectTooltip(std::wstring text, const D2D1_POINT_2F& originDip);
    [[nodiscard]] bool IsTooltipInspectionActive() const noexcept;
    bool HandleTooltipInspectionKey(UINT virtualKey) noexcept;
    bool HandleTooltipInspectionPointer(UINT message, D2D1_POINT_2F point, float wheelDelta = 0.0f) noexcept;
    bool SetTooltipDelayed(std::wstring text, const D2D1_POINT_2F& originDip);
    bool BeginTooltipHideDelay(uint64_t delayMs = 100u) noexcept;
    bool ClearTooltip() noexcept;
    [[nodiscard]] bool HasTooltip() const noexcept;
    [[nodiscard]] std::wstring_view GetTooltipText() const noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] std::wstring_view DebugGetPendingTooltipText() const noexcept;
    [[nodiscard]] bool DebugAdvanceTooltipDelayForTest() noexcept;
    // Tests only. Replaces the mouse hover time this host reads, as SPI_GETMOUSEHOVERTIME reports it (the host still clamps
    // it), so a test never changes the user's setting; nullopt reads the system setting again. It takes effect as a real
    // change does: at the host's next RefreshUserSettings (a window host's WM_SETTINGCHANGE), or when the host first
    // schedules a tooltip.
    void DebugSetTooltipHoverTimeForTest(std::optional<UINT> hoverTimeMs) noexcept;
    // Tests only. The show delay the host's next scheduled tooltip waits for.
    [[nodiscard]] uint64_t DebugGetTooltipShowDelayMsForTest() noexcept;
#endif

    void SetSmokeOverlayVisible(bool visible) noexcept;
    [[nodiscard]] bool IsSmokeOverlayVisible() const noexcept;

    // Mica/Acrylic backdrop hint — sets DWM system backdrop type on the supported Windows 11 baseline.
    // Returns true if the backdrop was applied (host HWND exists and API succeeds).
    enum class BackdropType : int
    {
        None    = 1, // DWMSBT_NONE
        Mica    = 2, // DWMSBT_MAINWINDOW
        Acrylic = 3, // DWMSBT_TRANSIENTWINDOW
        MicaAlt = 4  // DWMSBT_TABBEDWINDOW
    };
    bool SetSystemBackdrop(BackdropType type) noexcept;

    void Invalidate() const noexcept;
    void RefreshAccessibilitySnapshot() noexcept;
    // Application-owned native presentation visibility (for example known occlusion).
    // False suppresses drawing and animation subscriptions until explicitly restored.
    // Requires an attached native host; embedded callers use EmbeddedHost::SetVisible.
    [[nodiscard]] HRESULT SetNativePresentationVisible(bool visible) noexcept;
    [[nodiscard]] bool IsNativePresentationVisible() const noexcept;
    [[nodiscard]] bool PrimeForShow() noexcept;
    [[nodiscard]] bool RenderInitialFrameForShow() noexcept;
    // Frame schedule. A control asks for its own ticks: the host ticks only the controls holding a due request, never
    // the tree. RequestAnimation(control) ticks it on the next frame and on every frame while its Tick returns true;
    // RequestAnimationAt(control, dueTickMs) ticks it once when the animation clock reaches dueTickMs (a caret blink, a
    // delay), and nothing wakes before; CancelAnimation(control) withdraws its request. One request per control: every
    // frame wins over a deadline, and a new deadline replaces the previous one. Whatever a scheduled Tick returns, true asks for the next frame. Requests of a
    // control that leaves the host, is destroyed or is hidden are dropped; requests of a hidden or minimized host wait for its show.
    void RequestAnimation(const Control& control) noexcept;
    void RequestAnimationAt(const Control& control, uint64_t dueTickMs) noexcept;
    void CancelAnimation(const Control& control) noexcept;
    // Re-reads every user setting the host keeps (Specs/Rendering/Rendering_Win32Host.md, "User settings"), never changing
    // them: the caret blink time and caret timeout (GetCaretBlinkTime, SPI_GETCARETTIMEOUT; a focused caret restarts its
    // blink when either changed) and the mouse hover time that delays tooltips (SPI_GETMOUSEHOVERTIME; the next tooltip
    // waits for it). A window host calls it itself on WM_SETTINGCHANGE. An embedded host has no window: its application
    // calls it when its own window receives WM_SETTINGCHANGE. Reduced motion comes from the theme (SetTheme), embedded text
    // rendering parameters from EmbeddedHost::SetTextRenderingMonitor. UI thread only.
    void RefreshUserSettings() noexcept;
    // Tests only (DebugSetCaretBlinkSettingsForTest): the two settings as GetCaretBlinkTime and SPI_GETCARETTIMEOUT report
    // them. blinkTimeMs is one phase, INFINITE a steady caret; timeoutMs 0 or INFINITE never stops blinking.
    struct CaretBlinkSettingsForTest final
    {
        UINT blinkTimeMs = 530u;
        UINT timeoutMs   = 5000u;
    };
    // Compatibility: a request that names no control ticks the whole visible tree once on the next frame, and every
    // control whose Tick returns true then keeps a request of its own. A derived control should call
    // RequestAnimation(*this) instead; the library's own controls never use this form.
    void RequestAnimation() noexcept;
    // The animation clock, in milliseconds: a transition stamps its start with it and Tick receives it. Natively it is
    // the UI thread's dispatcher timeline. Embedded, it is a timeline that the application's AdvanceAnimation ticks
    // advance by their differences, standing still while the view is idle, hidden or zero-sized, so an application epoch
    // (zero, or near the top of the range) never matters. Only differences mean anything, and it is no wall clock: input
    // timing such as double clicks and typeahead uses real time. UI thread only.
    [[nodiscard]] uint64_t GetAnimationTickMs() const noexcept;
    void SetDefaultButton(Button* button) noexcept;
    [[nodiscard]] Button* GetDefaultButton() const noexcept;
    void SetCancelButton(Button* button) noexcept;
    [[nodiscard]] Button* GetCancelButton() const noexcept;
    void SetOnTabBoundary(std::function<bool(bool reverse)> onTabBoundary);
    void SetOnEscape(std::function<bool()> onEscape);
    void SetOnFocusChanged(std::function<void(Control* control)> onFocusChanged);
    void ResetInteractionState() noexcept;
    // Native command menus may track a non-text logical focus while their owner
    // retains Win32 focus. Ordinary controls keep the default native transfer.
    void SetFocusControl(Control* control, bool transferNativeFocus = true) noexcept;
    [[nodiscard]] Control* GetFocusControl() const noexcept;
    [[nodiscard]] bool HandleMnemonic(wchar_t mnemonic) noexcept;
    void SetTextInputBackend(TextInputBackend backend) noexcept;
    [[nodiscard]] TextInputBackend GetTextInputBackend() const noexcept;
    [[nodiscard]] bool HasActiveNativeTextInputSession() const noexcept;
    [[nodiscard]] bool TryReadNativeTextInputState(const Control* control, NativeTextInputState& outState) const noexcept;
    // Read only the cached composition marker without copying native text.
    [[nodiscard]] std::optional<bool> GetNativeTextCompositionActive(const Control* control) const noexcept;
    void CommitFocusedTextInput() noexcept;
    [[nodiscard]] bool TryReadTextInputState(const Control* control, TextInputState& outState) const noexcept;
    void SyncTextInput(Control* control) noexcept;
    void NotifyTextInputLayoutChanged(Control* control) noexcept;
    [[nodiscard]] bool HasActiveTextInput() const noexcept;
    [[nodiscard]] HWND GetTextInputHwnd() const noexcept;
    void CaptureMouse(Control* control) noexcept;
    [[nodiscard]] Control* GetCapturedControl() const noexcept;
    void ReleaseMouseCapture() noexcept;
    [[nodiscard]] HWND GetHwnd() const noexcept;
    [[nodiscard]] bool IsEmbedded() const noexcept
    {
        return _embedded;
    }
    [[nodiscard]] D2D1_RECT_F GetClientBoundsDip() const noexcept;
    // The host's whole-number DPI; paint code uses GetPaintScale.
    [[nodiscard]] float GetDpi() const noexcept;
    // Device pixels per DIP of the surface being painted, exact: on a window host GetDpi() / 96; on an embedded host the DPI of
    // its last preparation over 96 (96 DPI before the first). Inside a translated subtree it is still the surface's scale, never the
    // context's 96 DPI. Paint code sizes bitmaps and snaps lines with it.
    [[nodiscard]] float GetPaintScale() const noexcept;
    // Uses the host's whole-number DPI (GetDpi); paint code uses GetPaintScale.
    [[nodiscard]] float PixelsToDip(float pixels) const noexcept;
    // Uses the host's whole-number DPI (GetDpi); paint code uses GetPaintScale.
    [[nodiscard]] float DipsToPixels(float dips) const noexcept;
    [[nodiscard]] PointDip PixelsToDipPoint(POINT pointPx) const noexcept;
    [[nodiscard]] std::optional<PointDip> ScreenPointToDipPoint(POINT screenPointPx) const noexcept;
    [[nodiscard]] POINT DipPointToScreenPoint(D2D1_POINT_2F pointDip) const noexcept;
    [[nodiscard]] InputModality GetInputModality() const noexcept;
    // The device of the pointer event being handled, kept until the next one: the window host reads it from each mouse
    // message or touch and pen WM_POINTER message, an embedded host from PointerEvent::pointer. GetPointerDetails().device.
    [[nodiscard]] PointerDevice GetPointerDevice() const noexcept;
    // The pointer of the event being handled, kept until the next one: its device, contact identity, pen pressure, tilt and
    // flags (API revision 6).
    [[nodiscard]] const PointerDetails& GetPointerDetails() const noexcept;
    [[nodiscard]] bool IsKeyboardFocusVisible() const noexcept;
    [[nodiscard]] PresentationMode GetPresentationMode() const noexcept
    {
        return _presentationMode;
    }
    // During paint, draw in DIPs into the world transform found and take the pixel scale from GetPaintScale, never from the context's
    // DPI: inside a translated subtree at 125, 150 or 175% the context is at 96 DPI with the scale in its world (W5.13).
    [[nodiscard]] ID2D1DeviceContext* GetDeviceContext() const noexcept;
    [[nodiscard]] IDWriteFactory* GetWriteFactory() const noexcept;
    [[nodiscard]] uint64_t GetTypographyRevision() const noexcept;
    // Monotonic owner resource epoch, including retirement/replacement even
    // when a COM interface later has the same address.
    [[nodiscard]] uint64_t GetResourceGeneration() const noexcept;
    [[nodiscard]] bool HasPendingContentPreparation() const noexcept;
    // W10.2: the application's scheduler this host hands the Markdown parse and semantic build to after a request's first slice
    // (IWorkScheduler), or null (the default) for cooperative owner-thread preparation. Owner thread only once the host has
    // one: a call from another thread is refused and reported (Debug::Error). A host without an owner thread (a window host
    // before Attach or after Detach, an embedded view before its first Attach) accepts the call from any thread; the
    // application then orders it before the attachment. It may be called from inside Submit. Replacing or removing it gives every outstanding item's work
    // back to the host: its controls prepare that work again, through the new scheduler or cooperatively, and an outstanding
    // item's later completion publishes nothing. An embedded host sets it through EmbeddedHost::Controls().
    void SetWorkScheduler(std::shared_ptr<IWorkScheduler> scheduler) noexcept;
    [[nodiscard]] const std::shared_ptr<IWorkScheduler>& GetWorkScheduler() const noexcept;
    [[nodiscard]] uint64_t GetInteractionRevision() const noexcept;
    // View-local DIP routing; applications own OLE registration and screen conversion.
    [[nodiscard]] bool PreviewFileDrop(D2D1_POINT_2F point) noexcept;
    [[nodiscard]] bool CommitFileDrop(D2D1_POINT_2F point,
                                      IDataObject& dataObject,
                                      bool (*validate)(void*) noexcept = nullptr,
                                      void* context                    = nullptr) noexcept;
    [[nodiscard]] IDWriteTextFormat* GetTextFormat(FontRole role) const noexcept;
    [[nodiscard]] IDWriteTextFormat* GetTextFormat(FontRole role,
                                                   float fontSizeDip,
                                                   DWRITE_FONT_WEIGHT fontWeight,
                                                   DWRITE_TEXT_ALIGNMENT alignment,
                                                   DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                                                   bool wrap,
                                                   DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) const noexcept;
    [[nodiscard]] IDWriteTextFormat* GetTextFormat(FontRole role,
                                                   DWRITE_TEXT_ALIGNMENT alignment,
                                                   DWRITE_PARAGRAPH_ALIGNMENT paragraphAlignment,
                                                   bool wrap,
                                                   DWRITE_READING_DIRECTION readingDirection = DWRITE_READING_DIRECTION_LEFT_TO_RIGHT) const noexcept;
    [[nodiscard]] bool HasFluentIconFont() const noexcept;
    [[nodiscard]] ID2D1SolidColorBrush* GetSolidBrush(const D2D1_COLOR_F& color) const;
    // Bounds of the per-host solid-brush and configured-text-format caches. At the start of a paint or preparation a cache
    // beyond its bound releases the entries neither of the last two frames used; entries in use stay (the bound is soft for
    // them). Nothing is released while a borrowed pointer is in use.
    static constexpr size_t kSolidBrushCacheLimit           = 256;
    static constexpr size_t kConfiguredTextFormatCacheLimit = 256;

    [[nodiscard]] bool CopyTextToClipboard(std::wstring_view text) const noexcept;
    [[nodiscard]] std::optional<std::wstring> ReadTextFromClipboard() const noexcept;
    [[nodiscard]] bool ReadClipboardContent(TextClipboardContent& content) const noexcept;
    [[nodiscard]] bool ReadClipboardContent(TextClipboardContent& content, bool includeHtml) const noexcept;
    [[nodiscard]] bool ReadClipboardContent(TextClipboardContent& content, bool includeHtml, bool includeBitmap) const noexcept;
    void SetClipboardPreference(TextClipboardPreference preference) noexcept;
    [[nodiscard]] TextClipboardPreference GetClipboardPreference() const noexcept;

    // Call after accelerator/TSF pretranslation and before TranslateMessage. For Return/Space key-down
    // directed at this attached HWND, dispatches once through the real window procedure, then translates
    // only an explicitly permitted character still owned by the original text-input control. Returns
    // true when it dispatched the message; other messages/foreign HWNDs retain the ordinary pump path.
    [[nodiscard]] bool DispatchKeyboardMessage(const MSG& message) noexcept;
    // A key handler that consumes Return/Space but needs its translated character calls this before
    // returning. Permission belongs only to the current dispatch frame; nested handlers are isolated.
    void AllowTranslatedCharacter() noexcept;
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, bool& handled) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    // The device of the pointer events a test dispatches straight to a control, which no message or PointerEvent carries.
    void DebugSetPointerDevice(PointerDevice device) noexcept;
    // The whole pointer of the events a test dispatches straight to a control (a contact's id, its sample time), as a host
    // sets it from a message; a timeUs of 0 is stamped at the call (W5.7).
    void DebugSetPointerDetails(const PointerDetails& details) noexcept;
    [[nodiscard]] uint64_t DebugGetInvalidateCount() const noexcept;
    // UI Automation focus-changed events this host raised itself (the window's own focus event is the system's).
    [[nodiscard]] uint64_t DebugGetFocusAnnouncementCount() const noexcept;
    // Focus moves the host left to the system's focus event rather than announce: moves made in the message-loop turn in
    // which the window gained focus while no call of the fragment root's GetFocus had ever begun (see OnSetFocus).
    [[nodiscard]] uint64_t DebugGetFocusMovesLeftToSystemCount() const noexcept;
    // Whether the window gained focus in the message-loop turn still running (see OnSetFocus).
    [[nodiscard]] bool DebugIsInFocusGainTurn() const noexcept;
    // Gains of a window whose fragment root had been asked for its focus before, whose focused element the host announced
    // when the gain's turn ended because UI Automation reports nothing for them (see BeginFocusGainTurn). Counted when the
    // host decides, whether or not the window holds the foreground for the announcement to reach a client.
    [[nodiscard]] uint64_t DebugGetReactivationAnnouncementCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetRenderCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetResizeCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetResizeFailureCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetSwapChainPrepareD2DFlushFailureCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetPresentFailureCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetFullPresentAttemptCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetPartialPresentAttemptCount() const noexcept;
    [[nodiscard]] uint64_t DebugGetInitialRootChildBatchFlushCount() const noexcept;
    void DebugSetNextInitialRootChildBatchFlushResultForTest(HRESULT result) noexcept;
    void DebugSetNextInitialRootChildBatchEndDrawResultForTest(HRESULT result) noexcept;
    [[nodiscard]] HRESULT DebugGetLastPresentResult() const noexcept;
    [[nodiscard]] uint64_t DebugGetMessagePrunePassCount() const noexcept
    {
        return _messagePrunePassSerial;
    }
    [[nodiscard]] uint64_t DebugGetMessagePruneResolverNodeVisitCount() const noexcept
    {
        return _debugMessagePruneResolverNodeVisitCount;
    }
    void DebugResetMessagePruneResolverNodeVisitCountForTest() noexcept
    {
        _debugMessagePruneResolverNodeVisitCount = 0u;
    }
    // Directly drives the native renderer with a partial invalidation for lifecycle regression tests.
    void DebugRenderDirtyRectForTest(const RECT& dirtyRectPx) noexcept;
    // The same partial render, also reading the back buffer after drawing and before Present. Outside the dirty rectangle
    // that buffer holds an older frame: only the presented image (Present1 with the rectangle) is current there.
    [[nodiscard]] bool DebugRenderDirtyRectForTest(const RECT& dirtyRectPx, WindowHostBitmapCapture& prePresentBackBuffer) noexcept;
    // Tests only. Drops every registered retained cache of this host and its controls (DxUi.RetainedCaches.h) and asks for a
    // full preparation, so the next frame is drawn as a freshly built host would draw it (incremental-versus-fresh oracle).
    void DebugDropRetainedStateForTest() noexcept;
    // Tests only (W2.1). Off: host-drawn plain text is drawn through DrawText as before the host's layout table, the
    // equivalence oracle's reference. The ceiling of the table (0 restores 2,048), its live layouts and its entries.
    void DebugSetTextLayoutCacheEnabledForTest(bool enabled) noexcept;
    void DebugSetTextLayoutCacheLimitForTest(size_t maxEntries) noexcept;
    [[nodiscard]] size_t DebugGetTextLayoutCacheEntries() const noexcept;
    [[nodiscard]] size_t DebugGetTextLayoutCacheCapacity() const noexcept;
    // Of the live layouts, those a captured glyph run could replace (plan item W6.5): one line, no trimming, and only
    // basic-plane text (no colour glyph from a supplementary-plane emoji).
    [[nodiscard]] size_t DebugCountGlyphRunEligibleTextLayouts() const noexcept;
    [[nodiscard]] bool DebugHasActiveAnimationSubscription() const noexcept;
    // Tests only (W3.6, native frame pacing). The pacer's state: whether the swap chain is paced, holds a credit, has its
    // wait armed, serves every-frame requests, holds a deferred paint and has its skip timer armed.
    struct DebugFramePacerState final
    {
        bool paced              = false;
        bool credit             = false;
        bool waitArmed          = false;
        bool continuous         = false;
        bool deferred           = false;
        bool skipTimerArmed     = false;
        uint64_t armedRequest   = 0u;
        bool pointerMovePending = false; // W3.7: a pointer move waits for the next paced frame
    };
    [[nodiscard]] DebugFramePacerState DebugGetFramePacerStateForTest() const noexcept;
    // Tests only (W2.4): the frame RenderInitialFrameForShow presented is still current, so the next show renders nothing.
    [[nodiscard]] bool DebugIsFrameReadyForShowForTest() const noexcept;
    // Tests only. Replaces the frame-latency object the pacer waits on with a test-owned one (duplicated; nullptr makes the
    // chain unpaced) and the wait's timeout (0: the default). The real chain keeps presenting.
    void DebugSetFramePacerWaitableForTest(HANDLE waitable, DWORD waitTimeoutMs = 0u) noexcept;
    // Tests only. Replaces the compositor statistics a paced frame samples (nullopt reads DCompositionGetStatistics again):
    // a target time and refresh period in QueryPerformanceCounter ticks, or a failure.
    struct CompositorStatsForTest final
    {
        uint64_t targetQpc = 0u;
        uint64_t periodQpc = 0u;
        HRESULT result     = S_OK;
    };
    void DebugSetCompositorStatsForTest(std::optional<CompositorStatsForTest> stats) noexcept;
    // Tests only. Posts a paced-frame message with the given request identity, as a late or foreign pool callback would.
    void DebugPostPacedFrameForTest(uint64_t request) noexcept;
    // Tests only. Takes a frame-latency credit, waiting at most timeoutMs, so the next WM_PAINT renders at once instead of
    // deferring: a harness that paints with UpdateWindow and counts one render per step stays deterministic. True when the
    // host holds a credit or is unpaced.
    [[nodiscard]] bool DebugWaitForFrameCreditForTest(DWORD timeoutMs) noexcept;
    // Tests only. The swap chain's buffer size in device pixels (0 x 0 without a chain).
    [[nodiscard]] SIZE DebugGetSwapChainSizeForTest() const noexcept;
    // Tests only. The count of the chain's last present and the statistics of the last present it displayed (DXGI); false
    // without a chain or statistics.
    [[nodiscard]] bool DebugGetPresentStatisticsForTest(UINT& lastPresentCount, DXGI_FRAME_STATISTICS& displayed) const noexcept;
    // Tests only. Runs one frame-schedule wake at nowTickMs as the dispatcher would; true while the schedule still waits
    // for something (and the host is not hidden).
    [[nodiscard]] bool DebugAnimationTickForTest(uint64_t nowTickMs) noexcept;
    // Tests only. The host's next wake as its schedule computes it (kind 0 none, 1 every frame, 2 deadline), the number
    // of requests it holds, and whether any request or wake snapshot still names an address.
    struct DebugFrameScheduleWake final
    {
        uint8_t kind       = 0u;
        uint64_t dueTickMs = 0u;
    };
    [[nodiscard]] DebugFrameScheduleWake DebugGetFrameScheduleWakeForTest() const noexcept;
    // Tests only. Replaces the caret blink time and caret timeout this host reads, so a test never changes the user's
    // settings (CaretBlinkSettingsForTest; nullopt reads the system settings again). It takes effect as a real change does:
    // at the host's next RefreshUserSettings (a window host's WM_SETTINGCHANGE), or when a caret next starts.
    void DebugSetCaretBlinkSettingsForTest(std::optional<CaretBlinkSettingsForTest> settings) noexcept;
    // Tests only. Whether the host's caret clock shows the caret now (true when no caret blinks).
    [[nodiscard]] bool DebugIsCaretClockVisibleForTest() const noexcept;
    [[nodiscard]] size_t DebugGetTickRequestCountForTest() const noexcept;
    [[nodiscard]] bool DebugScheduleHoldsControlForTest(const void* controlAddress) const noexcept;
    // Tests only. A native host's animation clock reads nowTickMs until reset with nullopt, while ticks still carry the time a
    // test passes; an embedded host's clock jumps to nowTickMs and its next ticks continue from there.
    void DebugSetAnimationClockForTest(std::optional<uint64_t> nowTickMs) noexcept;
    // Tests only. While true, a native host with a test clock is ticked by its dispatcher's wakes at that clock too, never at
    // the dispatcher's real time: pumping messages then advances nothing (the incremental-versus-fresh oracle with motion on).
    void DebugSetAnimationClockOwnsWakesForTest(bool owns) noexcept;
    [[nodiscard]] IRawElementProviderFragmentRoot* DebugCreateAccessibilityProvider() const noexcept;
    void DebugSimulateDeviceLoss() noexcept;
    // Stage 1 = swap-chain creation, 2 = back buffer, 3 = target bitmap, 4 = ResizeBuffers, 5 = MakeWindowAssociation.
    // An embedded host applies stage 3 to the target bitmap of its surface.
    void DebugSetNextSizeResourceFailureForTest(unsigned stage, HRESULT failure) noexcept;
    // Tests only. While set, a native host's recovery retry is armed against this clock instead of a timer on its window;
    // DebugAdvanceRecoveryRetryClockForTest moves the clock and fires a retry that has come due. Reset with nullopt.
    void DebugSetRecoveryRetryClockForTest(std::optional<uint64_t> nowTickMs) noexcept;
    void DebugAdvanceRecoveryRetryClockForTest(uint64_t elapsedMs) noexcept;
    // The delay of the armed recovery retry in milliseconds, 0 when none is armed.
    [[nodiscard]] uint32_t DebugGetArmedRecoveryRetryDelayMs() const noexcept;
    // Solid-color brushes this host has created, its fallback brush included.
    [[nodiscard]] uint64_t DebugGetSolidBrushCreateCount() const noexcept;
    [[nodiscard]] size_t DebugGetBrushCacheSize() const noexcept;
    [[nodiscard]] bool DebugHasFallbackBrush() const noexcept;
    [[nodiscard]] bool DebugHasD2DContext() const noexcept;
    [[nodiscard]] size_t DebugGetConfiguredTextFormatCount() const noexcept;
    [[nodiscard]] UINT DebugGetModifierState() const noexcept;
    [[nodiscard]] bool DebugHasActiveNativeTextInputSession() const noexcept;
    [[nodiscard]] bool DebugHasActiveNativeTextInputTsfDocument() const noexcept;
    [[nodiscard]] bool DebugGetNativeTextInputState(NativeTextInputState& outState) const noexcept;
    [[nodiscard]] bool DebugGetNativeTextInputCaretRect(D2D1_RECT_F& outRectDip, RECT& outScreenRectPx) const noexcept;
    [[nodiscard]] NativeTextInputEventCounters DebugGetNativeTextInputEventCounters() const noexcept;
    void DebugSetNativeTextInputImePayloadForTest(NativeTextInputImePayload payload);
    void DebugDetachForProcessExit() noexcept;
    void DebugSetForceNullSolidBrushes(bool force) noexcept;
    // The uncached hit test: a tree walk that neither reads nor fills the pointer event's hit result.
    [[nodiscard]] const Control* DebugHitTestControl(D2D1_POINT_2F pointDip) noexcept;
    // What WM_SETCURSOR runs: opens a pointer event and answers the cursor query; the next mouse message reuses its hit result.
    [[nodiscard]] WindowHostCursorKind DebugResolveCursorKindForPoint(D2D1_POINT_2F pointDip) noexcept;
    // Off: every hit test walks the tree (the W2.9 differential's uncached baseline).
    void DebugSetPointerHitResultEnabled(bool enabled) noexcept;
    [[nodiscard]] bool DebugHasPointerHitResult() const noexcept;
    [[nodiscard]] Control* DebugGetHoveredControl() const noexcept;
    [[nodiscard]] uint64_t DebugGetHitRevision() const noexcept;
    // Why a host reuses no hit result: how many attached controls it cannot see hit testing of, and the type name of the
    // first one in tree order (nullptr when none).
    [[nodiscard]] uint32_t DebugGetUnreportedHitControlCount() const noexcept;
    [[nodiscard]] const char* DebugGetFirstUnreportedHitControlType() const noexcept;
    [[nodiscard]] UINT DebugGetWidthPx() const noexcept
    {
        return _widthPx;
    }
    [[nodiscard]] UINT DebugGetHeightPx() const noexcept
    {
        return _heightPx;
    }
    [[nodiscard]] D2D1_RECT_F DebugGetTooltipBoundsDip() const noexcept;
    [[nodiscard]] bool DebugIsTooltipInspectionAtEnd() const noexcept;
    [[nodiscard]] bool DebugCaptureBitmap(WindowHostBitmapCapture& out) noexcept;
    // Hidden harnesses opt in explicitly; pixels are staged before swap-chain presentation.
    [[nodiscard]] bool DebugCaptureBitmap(WindowHostBitmapCapture& out, bool allowHidden) noexcept;
    [[nodiscard]] ITextStoreACP* DebugCreateNativeTextInputTextStoreForTest() noexcept;
    void DebugSetTextStoreLayoutObserverForTest(ITextStoreACP* store) noexcept;
    [[nodiscard]] bool DebugPostActiveNativeTextStoreWorkForTest() noexcept;
    [[nodiscard]] UINT_PTR DebugGetNativeTextStoreDispatchCookieForTest() const noexcept;
    [[nodiscard]] bool DebugHasPostedNativeTextStoreWorkForTest() const noexcept;
    void DebugGetActiveNativeTextStoreNotificationCountsForTest(uint64_t& textChanges, uint64_t& selectionChanges, uint64_t& layoutChanges) const noexcept;
    [[nodiscard]] HRESULT DebugAdviseNativeTextInputThreadMgrEventSinkForTest(ITfThreadMgrEventSink* sink, DWORD* cookie) noexcept;
    [[nodiscard]] HRESULT DebugUnadviseNativeTextInputThreadMgrEventSinkForTest(DWORD cookie) noexcept;
    [[nodiscard]] HRESULT DebugCreateFocusedNativeTextInputDocumentForTest(IUnknown** documentMgr) noexcept;
    [[nodiscard]] HRESULT DebugGetFocusedNativeTextInputDocumentForTest(IUnknown** documentMgr) noexcept;
    [[nodiscard]] HRESULT DebugSwapNativeTextInputAssociationForTest(ITfDocumentMgr* replacement, ITfDocumentMgr** previous) noexcept;
    void DebugDeactivateNativeTextInputTsfForTest() noexcept;
#endif

private:
    friend class EmbeddedHost;
    friend class RichTextEditor;
    bool CommitFileDropCore(D2D1_POINT_2F point, IDataObject& dataObject, bool (*validate)(void*) noexcept, void* context) noexcept;
    friend struct ControlModelQueryAccess;
    friend class PageHost;
    friend class Control;
    friend class Panel;
    friend class TabControl;
    friend class FlexPanel;
    friend class FormField;
    friend class FormPanel;
    friend class NativeTextStoreTarget;
    friend struct EmbeddedAccessibilityAccess;
    friend struct RetainedCacheAccess;
    friend class TransitionBrushScope;
    friend struct PointerContactAccess; // library-internal (src/Controls/DxUi.PointerContacts.h): W5.8 contact state; not API
    friend struct ControlCaptureAccess; // library-internal (src/Controls/DxUi.Internal.h): contact captures for controls; not API
    struct InitialRootChildBatchFrame final
    {
        Panel* root                  = nullptr;
        uint64_t interactionRevision = 0u;
        uint8_t flushesRemaining     = 0u;
        HRESULT firstFlushFailure    = S_OK;
    };
    [[nodiscard]] bool IsInitialRootChildBatchActive(const Panel& root) const noexcept;
    void FlushInitialRootChildBatch(const Panel& root) noexcept;
    void NotifyRetainedTreeMutation() noexcept;
    void* _embeddedAccessibilityTarget = nullptr;
    // Incremental UI Automation publication (W8.2): made on the owner thread by the first publication of a snapshot.
    mutable std::unique_ptr<Detail::AccessibilityRecordMarks, Detail::AccessibilityRecordMarksDeleter> _accessibilityMarks;
    struct FocusGainTurnState final
    {
        ULONGLONG startedMs     = 0u;    // From OnSetFocus until the message loop turns: the event may still report.
        WPARAM turnId           = 0u;    // The turn the posted end message names; an earlier turn's message ends nothing.
        uint64_t resolutions    = 0u;    // Fragment-root GetFocus calls begun when the latest gain began.
        bool gainingWindowFocus = false; // In OnSetFocus: the system's focus event reports the element.
        bool announced          = false; // The host announced a focus move of the gain's turn itself.

        [[nodiscard]] bool IsActive() const noexcept
        {
            return startedMs != 0u;
        }
        [[nodiscard]] bool IsInTurn() const noexcept
        {
            constexpr ULONGLONG kFocusGainTurnLimitMs = 500u;
            return startedMs != 0u && GetTickCount64() - startedMs < kFocusGainTurnLimitMs;
        }
        void Reset() noexcept
        {
            startedMs = 0u;
        }
    };

    bool _resettingInteractionState = false;
    bool _replacingRoot             = false;
    struct KeyCharacterDispatch final
    {
        KeyCharacterDispatch* previous = nullptr;
        UINT virtualKey                = 0u;
        bool messageRoute              = false;
        bool allowCharacter            = false;
    };
    FocusGainTurnState _focusGainTurn;
    struct MessagePruneObserverSnapshot final
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        struct LogicalPath final
        {
            std::array<uint16_t, 64u> reverseChildIndices{};
            size_t depth = 0u;
            bool valid   = false;
        } path;
    };
    struct MessagePruneSnapshot final
    {
        Control* root = nullptr;
        std::weak_ptr<int> rootLifetime;
        uint64_t interactionRevision = 0u;
        std::array<MessagePruneObserverSnapshot, 5u> observers{};
        bool valid = false;
    };
    struct MessagePrunePass final
    {
        MessagePruneSnapshot entry;
        std::array<std::weak_ptr<int>, 5u> validatedObserverLifetimes{};
        std::array<MessagePruneObserverSnapshot::LogicalPath, 5u> validatedObserverPaths{};
        uint64_t resolverNodeVisits = 0u;
        uint64_t serial             = 0u;
    };
    [[nodiscard]] MessagePruneSnapshot CaptureMessagePruneSnapshot() const noexcept;
    [[nodiscard]] bool CanReuseMessagePruneSnapshot(const MessagePruneSnapshot& current) const noexcept;
    // The stale-capture cancel and interaction prune a native message runs at its entry, skipped while its snapshot holds.
    void PruneStaleInteractionStateForMessage() noexcept;
    [[nodiscard]] bool CanPublishMessagePrunePass(const MessagePrunePass& pass) const noexcept;
    MessagePruneSnapshot _messagePruneSnapshot;
    uint64_t _messagePrunePassSerial             = 0u;
    uint64_t _interactionRevision                = 0;
    TextClipboardPreference _clipboardPreference = TextClipboardPreference::TextFirst;
    struct FileDropState;
    std::shared_ptr<FileDropState> _fileDropState;
    InitialRootChildBatchFrame* _initialRootChildBatchFrame = nullptr;
    struct PreparationStages final
    {
        bool page            = false;
        bool intrinsic       = false;
        mutable bool content = false;
        bool visual          = false;

        [[nodiscard]] bool AnyPending() const noexcept
        {
            return page || intrinsic || content || visual;
        }
        void ClearAll() noexcept
        {
            page      = false;
            intrinsic = false;
            content   = false;
            visual    = false;
        }
    };
    PreparationStages _pendingStages;
    bool _contentPreparationContinues = false;
    // W10.2: a visible control waits for a work item its scheduler holds. The pass is not prepared, and asks for no turn.
    bool _contentPreparationWaiting           = false;
    HRESULT _contentPreparationFailure        = S_OK;
    bool _contentGeometryChanged              = false;
    uint64_t _preparedContentResources        = 0u;
    uint64_t _preparedContentTypography       = 0u;
    uint64_t _preparedVisualResources         = 0u;
    uint64_t _preparedVisualTypography        = 0u;
    mutable uint64_t _typographyRevision      = 0u;
    const Control* _intrinsicArrangeBranch    = nullptr;
    uint64_t _intrinsicArrangeForeignRevision = 0u;
    uint64_t _intrinsicArrangeBoundsRevision  = 0u;
    // The latest intrinsic layout failure the host reported, so a failure that repeats is reported once.
    const Control* _reportedLayoutFailureControl = nullptr;
    HRESULT _reportedLayoutFailure               = S_OK;
    uint64_t _intrinsicLayoutFailureCount        = 0u;
    // Layout invalidation scopes (W6.3, LayoutScopeAccess): measure invalidations of an assignment waiting for their cutoff
    // check, resolved before the next preparation pass and before any measure is read.
    struct DeferredMeasure
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
    };
    std::vector<DeferredMeasure> _deferredMeasures;
    bool _resolvingDeferredMeasures = false;
    friend struct LayoutScopeAccess;
    // Debug builds: the whole-layout comparison Detail::SetLayoutScopeVerificationForTest enables.
    void VerifyLayoutScopesForTest(Control& root) noexcept;
    void BeginIntrinsicArrange(const Control& owner) noexcept;
    // Prepares pending intrinsic layout before a frame. A control whose layout fails keeps its previous geometry, which
    // the frame paints, and is reported once; false only when a callback changed the tree mid-pass, whose geometry the
    // next frame prepares again.
    [[nodiscard]] bool PreparePendingPageLayout() noexcept;
    void PublishPreparedContent() noexcept;
    void CancelPreparedContent() noexcept;
    void CancelPreparedVisualContent(Control* subtree = nullptr) noexcept;
    bool _embedded                  = false;
    bool _embeddedViewHiddenOrEmpty = false; // the EmbeddedHost's view is hidden (SetVisible) or has no size (Prepare)
    friend struct PageTransitionAccess;      // library-internal: whether a page change is made while not shown; not API
    // Whether the native window shows nothing now, asked of the window itself: the suspend latches below follow it only at a message,
    // a wake or a schedule change. It is not visible when it or an ancestor is hidden or in a redraw block, or when its top-level
    // window is minimized (a minimized child window is not counted). Its own redraw switch is read apart: a show inside the block
    // makes the window visible again. False for an embedded host; a host with no window is judged by its own switches alone.
    [[nodiscard]] bool IsNativeWindowNotShown() const noexcept;
    void* _embeddedContext                      = nullptr;
    void (*_embeddedInvalidate)(void*) noexcept = nullptr;
    friend void ShutdownAllWindowHostsForProcessExit() noexcept;

    void Detach(bool processExit) noexcept;
    void DetachForProcessExit() noexcept;
    void AbandonRetainedControlObserversForProcessExit() noexcept;
    [[nodiscard]] bool EnsureDeviceIndependentResources() const noexcept;
    [[nodiscard]] bool EnsureDeviceResources() noexcept;
    [[nodiscard]] bool EnsureSizeDependentResources(bool allowHidden = false) noexcept;
    void PrepareForSwapChainResize() noexcept;
    void DiscardSizeDependentResources(std::wstring_view reason = {}) noexcept;
    // W9.2: a native host whose own window was minimized or hidden releases its swap chain, then trims the thread's shared
    // device stack once no native host of the thread holds a swap chain (Rendering_Win32Host.md, "Video memory").
    void ReleaseVideoMemoryWhileUnseen(std::wstring_view reason) noexcept;
    // W9.2: the release itself (the compositor content, the chain, the trim), once per unseen spell; a hide reaches it from
    // the WindowHost.HiddenRelease message it posted.
    void ReleaseUnseenVideoMemoryNow(std::wstring_view reason) noexcept;
    void CommitPendingCompositionContent() noexcept;
    // True when it trimmed (no native host of the thread held a swap chain).
    static bool TrimSharedDeviceStackWhileUnseen() noexcept;
    // W9.2: the trim a release skipped beside another chain, given once no native host of the thread holds a chain.
    static void GiveOwedUnseenTrim() noexcept;
    // W9.2: the frame in flight has ended: what a message delivered during it asked to release, discard or resize is done now.
    void EndFrameInFlight() noexcept;
    void DiscardDeviceResources(bool cancelPrepared = true) noexcept;
    void RecreateBrushCache() const;
    // A frame that paints only a region (W4.10) passes false: it neither starts a new cache frame nor trims, so the entries
    // of the controls outside the region stay.
    void TrimCaches(bool fullFrame = true) noexcept;
    // The end of a painted frame (W5.4 fixes 2, M2): returns the transition-brush pool to its rest size when the frame drew no
    // transition color and was whole, or left no motion pending, or was the kTransitionBrushIdleFrames-th such frame in a row.
    void EndTransitionBrushFrame(bool wholeFrame) noexcept;
    // The next transition brush of this frame set to color (see _transitionBrushes); nullptr when none can be made, or with
    // orFallback the fallback brush set to color.
    [[nodiscard]] ID2D1SolidColorBrush* GetTransitionBrush(const D2D1_COLOR_F& color, bool orFallback) const;
    // Releases every keyed and transition brush and the fallback brush's warnings record (device or theme replacement).
    void ReleaseBrushes() const noexcept;
    void Render(const RECT* dirtyRectPx = nullptr, bool allowHidden = false) noexcept;
    // Invalidate, naming why the frame is requested for the trace provider (src/Support/Trace.h, FrameReason). The next frame
    // repaints the whole view.
    void InvalidateFor(uint8_t traceFrameReason) const noexcept;
    // W4.9 (Rendering_Win32Host.md, "Partial present"): the window's update region becomes the paint region's rectangles (the
    // whole client area when it is full or empty); WM_PAINT reads the update region before BeginPaint and folds its rectangles
    // into the paint region; RequireWholeFrame makes the next presented frame whole for `reason` (WindowHost.cpp, WholeFrame).
    void InvalidatePaintRegion() const noexcept;
    [[nodiscard]] int ReadUpdateRegion(HWND hwnd) noexcept;
    void FoldUpdateRegion(int updateRegionType) noexcept;
    void RequireWholeFrame(uint8_t reason) noexcept;
    // Paint region (W4.10; Core_PerformanceAndResources.md, "Paint region"): at most kPaintRegionRects rectangles in device
    // pixels of the view, snapped outward, that the next frame repaints; `full` repaints everything. Fixed storage: adding,
    // merging and clearing do no heap work. An embedded preparation paints only the region; a native render paints and
    // presents it (W4.9).
    static constexpr size_t kPaintRegionRects = 8u;
    struct PaintRegion final
    {
        std::array<RECT, kPaintRegionRects> rects{};
        uint8_t count = 0u;
        bool full     = true;
    };
    mutable PaintRegion _paintRegion;
    // W4.9: drawings whose pixels depend on the paint clip (an effect drawn for each paint: a popup's shadow passes, a per-paint
    // blur), recorded in device pixels of the view where they last drew. A region rectangle that meets one grows to it before a
    // frame paints, so the clip never cuts such a drawing. Past kClipDependentExtents a drawing is merged into the extent whose
    // union with it is the smallest: a union encloses both, so a rectangle that meets it grows to it and cuts neither, and
    // rectangles that meet none stay a region frame however many drawings there are. A whole frame records them afresh. While a
    // region rectangle paints, `_paintAreaPx` is it; a clip-dependent drawing it does not enclose sets `_paintClipDependentCut`,
    // and the frame repaints whole.
    static constexpr size_t kClipDependentExtents = 16u;
    struct ClipDependentExtents final
    {
        std::array<RECT, kClipDependentExtents> rects{};
        uint8_t count = 0u;
    };
    ClipDependentExtents _clipDependentExtents;
    RECT _paintAreaPx{};
    bool _paintAreaBounded      = false;
    bool _paintClipDependentCut = false;
    // W5.12: the scratch in which each blurred pane of an in-window or embedded overlay copies, downsamples and blurs its own read
    // extent of the view's surface at its own paint (SurfaceBackdropAccess, DxUi.Internal.h). Made at the first blurred pane;
    // released at the end of a frame that leaves no pane that asked for it unpainted-over, when a native host is hidden or
    // minimised, at device loss and surface release.
    std::unique_ptr<SurfaceBackdropCache, Detail::SurfaceBackdropCacheDeleter> _surfaceBackdropCache;
    // W5.9: the compositor layers of a native host in composition mode (CompositionLayersAccess, DxUi.CompositionLayers.h). Made
    // at the first promotion, never by an embedded host or a host in HwndSwapChain mode; released with the device, the swap
    // chain's size, the unseen release and the detach. Null: Panel::Paint diverts nothing.
    std::unique_ptr<CompositionLayers, Detail::CompositionLayersDeleter> _compositionLayers;
    friend struct CompositionLayersAccess;
    // How many layers the library pushed are open on the target while a frame paints (W5.3 render effects, a PageHost's
    // transition, a popup's backdrop; SurfaceBackdropAccess::PushLayer): a blurred pane painted inside one cannot read the
    // layer's content and is the Solid surface (W5.12, reviews M4 and N2).
    uint32_t _paintLayersOpen = 0u;
    // The target of the paint pass under way (identity only; SurfaceBackdropAccess::BeginPass): a blurred pane is drawn only
    // while the device context's target is still this one (W5.12, review N2: not in a snapshot or an off-screen bitmap).
    const ID2D1Image* _surfaceBackdropPassTarget = nullptr;
    // The paint clip in DIPs of the target (before the world transform), bounded only while a frame paints; Panel::Paint culls
    // children whose painted extent misses it. The control whose own Paint runs and its bounds plus reach, for text that
    // escapes it (ink escape, DxUi.Internal.h).
    D2D1_RECT_F _paintClipDip       = D2D1::RectF();
    bool _paintClipBounded          = false;
    bool _paintInkEscapedNew        = false;
    bool _paintingInkEscaped        = false;
    bool _paintingLimitBounded      = false;
    const Control* _paintingControl = nullptr;
    D2D1_RECT_F _paintingLimitDip   = D2D1::RectF();
#if defined(_DEBUG)
    // Debug builds only: the controls that paint outside their bounds and the marks drawn over them (Diagnostics::paintBoundsMark;
    // PaintExtentAccess, DxUi.cpp). Null until the first one.
    struct PaintMarks;
    struct PaintMarksDeleter // not final: an empty deleter keeps the pointer at 8 bytes
    {
        void operator()(PaintMarks* marks) const noexcept;
    };
    std::unique_ptr<PaintMarks, PaintMarksDeleter> _paintMarks;
    const ID2D1DeviceContext* _paintFrameContext = nullptr; // identity only: the context the last frame started on
#endif
    // Where a region paint that meets text drawn now makes the control drawing it paint again (W9.5), in device pixels of the
    // view: the ScrollPanel viewports and the clipping controls (kClipsText) the paint is inside, unbounded outside them. A
    // retained text layout's place on screen never reaches beyond it (TextLayoutCacheAccess).
    RECT _paintTextBoundPx{LONG_MIN, LONG_MIN, LONG_MAX, LONG_MAX};
    uint32_t _paintTopologyRevision = 1u;
    // The DPI the paint region and the cull snap to device pixels with: an embedded view's own float DPI (its integer _dpi
    // rounds 150.5 down), 0 on a window host, whose DPI is an integer.
    float _paintDpi = 0.0f;
    // W5.13: the device context a translated subtree is painted on at device scale (RenderEffectsAccess::Push: the context
    // set to 96 DPI, the pixel scale moved into its world transform), the exact DPI it had and that scale; no context while
    // none is. Set by the outermost Push, cleared by its Pop, suspended by PaintExtentAccess::HostScaleScope. Kept, never
    // inferred from the context's DPI: a context at 96 DPI for another reason (a reduced snapshot) is not in this state.
    const ID2D1DeviceContext* _deviceScaleContext = nullptr;
    float _deviceScaleDpi                         = 0.0f;
    float _deviceScale                            = 0.0f;
    friend struct PaintExtentAccess;
    friend struct RenderEffectsAccess;   // W5.3: a clip narrows the paint clip
    friend struct SurfaceBackdropAccess; // W5.12: the shared backdrop pyramid
    // Requests a frame for the region alone (the region was added to first); InvalidateFor marks it full.
    void RequestRegionFrame() const noexcept;
    // Trace provider correlation (src/Support/Trace.h): read and written only while a trace session or test sink listens.
    struct TraceCorrelation final
    {
        uint32_t hostId             = 0u;
        bool frameRequested         = false;
        uint64_t inputSequence      = 0u;
        uint64_t frameSequence      = 0u;
        uint64_t frameInputSequence = 0u;
    };
    mutable TraceCorrelation _trace{};
    // A failed recreation or a device loss arms one retry on this host's window, backing off on repeated failure;
    // a successful Present resets the backoff and disarms it (Win32 host contract).
    void ScheduleRecoveryRetry() noexcept;
    void CancelRecoveryRetry() noexcept;
    void OnRecoveryRetryDue() noexcept;
    static void CALLBACK RecoveryRetryTimerProc(HWND hwnd, UINT message, UINT_PTR timerId, DWORD tickMs) noexcept;
    // Native frame pacing (W3.6; Specs/Rendering/Rendering_Win32Host.md, "Frame pacing").
    void BindFramePacer() noexcept;
    void ReleaseFramePacerChain() noexcept;
    [[nodiscard]] bool PacedPaintMayRender(const RECT& paintRectPx) noexcept;
    [[nodiscard]] bool AcquirePresentCredit(const RECT* dirtyRectPx) noexcept;
    void OnPacedFrameMessage(WPARAM request) noexcept;
    void RunPacedFrame() noexcept;
    [[nodiscard]] uint64_t SamplePacedFrameTime() noexcept;
    void StartPacedContinuous() noexcept;
    void StopPacedContinuous(bool hidden) noexcept;
    void DropDeferredPacedFrame() noexcept;
    void AfterPacedPresent() noexcept;
    void ArmPacedSkipTimer() noexcept;
    void KillPacedSkipTimer() noexcept;
    static void CALLBACK PacedSkipTimerProc(HWND hwnd, UINT message, UINT_PTR timerId, DWORD tickMs) noexcept;
#if DXUI_ENABLE_DIAGNOSTICS
    void Render(const RECT* dirtyRectPx, WindowHostBitmapCapture* capture, bool allowHidden = false) noexcept;
    [[nodiscard]] bool CaptureCurrentBackBuffer(WindowHostBitmapCapture& out) noexcept;
    // The window host's frame verifier (W4.9; RetainedCaches.Tests.Hooks.h): after a region frame drew and before it presents,
    // the scene painted whole (`paintWhole`) with regions and culling off into a scratch target equals the back buffer inside
    // `rects`; the back buffer outside them equals `before` (nothing outside was touched); and outside them the image the frame
    // will present equals it too, where the verifier knows the previous presented image (else a visible change had no
    // invalidation). A frame that differs is painted again (`paintRegion`, its rectangles) and checked once more first.
    // `drawn` receives the image the frame will present, empty where it is not known.
    void VerifyRegionFrame(const WindowHostBitmapCapture& before,
                           std::span<const RECT> rects,
                           bool (*paintWhole)(void*),
                           bool (*paintRegion)(void*),
                           void* context,
                           WindowHostBitmapCapture& drawn) noexcept;
    // The verifier's record of what the window presents, after a frame that called Present: `drawn` is the image it presents
    // (a whole frame's back buffer, or a region frame's prediction from VerifyRegionFrame), empty when it is not known.
    void NotePresentedForVerifier(bool presentedOk, bool whole, std::span<const RECT> rects, WindowHostBitmapCapture& drawn) noexcept;
#endif
    void OnDpiChanged(HWND hwnd, UINT newDpi, const RECT* suggestedRect) noexcept;
    // Text antialiasing and rendering parameters (theme and typography contract): applied to the device context before a
    // frame draws, only when the font-smoothing setting, the monitor or the context changed since the last application;
    // returns whether it changed anything.
    bool ApplyTextRendering() noexcept;
    void ResetTextRenderingBinding() noexcept;
    // Window host: WM_SETTINGCHANGE re-reads the setting; WM_MOVE and the DPI messages re-resolve the window's monitor.
    void RefreshTextRenderingSetting(WPARAM action) noexcept;
    void NoteTextRenderingMonitorMayHaveChanged(bool dpiChanged) noexcept;
    void OnSize(UINT widthPx, UINT heightPx) noexcept;
    void OnSetFocus() noexcept;
    void BeginFocusGainTurn() noexcept;
    [[nodiscard]] bool IsInFocusGainTurn() const noexcept;
    void OnKillFocus(bool clearRetainedFocus) noexcept;
    void ActivateTextInput(Control* control, bool transferNativeFocus = true) noexcept;
    void DeactivateTextInput() noexcept;
    void ActivateNativeTextInputSession(Control* control, bool transferNativeFocus = true) noexcept;
    void DeactivateNativeTextInputSession() noexcept;
    void SyncNativeTextInputSession(Control* control) noexcept;
    [[nodiscard]] bool ScheduleNativeTextStoreDeferredWork(Control* control, UINT_PTR sessionCookie) noexcept;
    void InvalidateNativeTextStoreDeferredWork() noexcept;
    void SecureClearNativeTextInputStateCache() noexcept;
    [[nodiscard]] bool ActivateNativeTextInputTsf(Control* control) noexcept;
    void DeactivateNativeTextInputTsf() noexcept;
    void ApplyNativeTextInputCompositionStateToCache() noexcept;
    void CancelNativeTextInputImeComposition() noexcept;
    void ClearNativeTextInputCompositionState() noexcept;
    [[nodiscard]] NativeTextInputImePayload ReadNativeTextInputImePayload(LPARAM compositionFlags) noexcept;
    void UpdateNativeTextInputImeWindows() noexcept;
    void UpdateNativeTextInputCaret() noexcept;
    [[nodiscard]] bool SetNativeTextInputCompositionRange(Control* control,
                                                          std::optional<size_t> start,
                                                          std::optional<size_t> end,
                                                          std::optional<size_t> cursor) noexcept;
    [[nodiscard]] bool SetNativeTextInputCompositionAttributes(Control* control,
                                                               std::optional<size_t> targetStart,
                                                               std::optional<size_t> targetEnd,
                                                               const std::vector<size_t>& clauseBoundaries) noexcept;
    void DestroyNativeTextInputCaret() noexcept;
    void RaiseNativeTextInputAccessibilityEvent(TextInputAutomationEventKind kind) noexcept;
    // previousText and previousSource are the cache document that previousState went with (the cache keeps it in
    // _nativeTextInputCacheText and _nativeTextInputCacheSource).
    void RaiseNativeTextInputAccessibilityEvents(const NativeTextInputState& previousState,
                                                 const std::shared_ptr<const std::wstring>& previousText,
                                                 const std::optional<RichText::SourceSnapshot>& previousSource) noexcept;
    // The cached document, shared with the session control; empty without a valid cache. A rich editor's revision is
    // materialized on first use and kept with the cache.
    [[nodiscard]] std::wstring_view GetNativeTextInputCacheText() const noexcept;
    // The cached document as shared text, materialized as GetNativeTextInputCacheText does; null without a valid cache.
    [[nodiscard]] const std::shared_ptr<const std::wstring>& MaterializeNativeTextInputCacheText() const noexcept;
    // The cached state without its document (outState.text stays empty), for readers of selection and composition only.
    [[nodiscard]] bool TryReadNativeTextInputStateWithoutText(const Control* control, NativeTextInputState& outState) const noexcept;
    // Whether the cached document is exactly `source`'s text; compares in place, the same revision without reading.
    [[nodiscard]] bool NativeTextInputCacheShowsSource(const RichText::SourceSnapshot& source) const noexcept;
    // After an input event's dispatch: whether the control synchronized itself during it (the synchronization count moved
    // past synchronizationsBefore) and still exports exactly the cached state, so the host's own synchronization would
    // change nothing. Only for a control whose state is shared; any doubt answers false.
    [[nodiscard]] bool NativeTextInputSyncedUnchanged(Control* control, uint64_t synchronizationsBefore) const noexcept;
    // The host's synchronization after an input event's dispatch: a full synchronization, or, when
    // NativeTextInputSyncedUnchanged holds, only the refreshes that depend on more than the cached state (caret geometry,
    // the text store's comparison).
    void SyncNativeTextInputAfterDispatch(Control* control, uint64_t synchronizationsBefore) noexcept;
    [[nodiscard]] bool TryGetNativeTextInputCaretRects(D2D1_RECT_F& outRectDip, RECT& outClientRectPx, RECT& outScreenRectPx) const noexcept;
    // Drops interaction state on controls that left the tree or became inert; a dropped focus is published.
    void PruneStaleInteractionState(MessagePrunePass* pass = nullptr) noexcept;
    // Message entry only, where no dispatched control is borrowed: a captured control that is still in the tree but
    // no longer interactive (it or an ancestor was hidden or disabled) cancels its drag, as EmbeddedHost does.
    void CancelStaleCapture(MessagePrunePass* pass = nullptr) noexcept;
    void CancelCapturedControlInteraction() noexcept;
    void NotifyControlFocusChanged(Control* control, bool focused) noexcept;
    void ResetRootInteractionState() noexcept;
    void UpdateSupplementalTooltipTarget(D2D1_POINT_2F pointDip) noexcept;
    void ValidateSupplementalTooltipTarget() noexcept;
    void InvalidateRichTitleTooltip(const Control* owner) noexcept;
    [[nodiscard]] Control* FindSupplementalTooltipTarget(Control* root, D2D1_POINT_2F pointDip) noexcept;
    [[nodiscard]] std::wstring_view SupplementalTooltipText(Control* target, D2D1_POINT_2F pointDip, bool* richTitle = nullptr) noexcept;
    [[nodiscard]] bool HandleTabNavigation(bool reverse) noexcept;
    [[nodiscard]] bool RouteFocusedCharInput(wchar_t ch, UINT modifiers, const wchar_t* perfDetail) noexcept;
    void RecordNativeTextInputKeyToStateMetric(
        std::chrono::steady_clock::time_point inputStartedAt, const wchar_t* detail, uint64_t value0, uint64_t value1, bool armPaintMetric = true) noexcept;
    void EmitPendingNativeTextInputPaintMetric(HRESULT hr) noexcept;
    [[nodiscard]] bool HandleNativeTextInputEditMessage(UINT msg, WPARAM wp, LPARAM lp, LRESULT& outResult) noexcept;
    [[nodiscard]] bool HandleNativeTextInputImeMessage(UINT msg, WPARAM wp, LPARAM lp) noexcept;
    // The control under a point for a pointer event: the event's hit result when it is current, else a tree walk
    // (HitTestControlUncached) whose result the open event keeps. Callers that must see the tree as it is now (file drop
    // revalidation, diagnostics) call HitTestControlUncached.
    [[nodiscard]] Control* HitTestControl(D2D1_POINT_2F pointDip) noexcept;
    [[nodiscard]] Control* HitTestControlUncached(D2D1_POINT_2F pointDip) noexcept;
    // The one internal entry that moves the hit revision (Control::InvalidateHitTest calls it; W2.10's Affects::Hit routes here).
    void AdvanceHitRevision() noexcept;
    // Opens a pointer event: `fresh` first drops any result an earlier event left. EndPointerHitEvent drops the result.
    void BeginPointerHitEvent(bool fresh) noexcept;
    void EndPointerHitEvent() noexcept;
    [[nodiscard]] WindowHostCursorKind ResolveCursorKindForPoint(D2D1_POINT_2F pointDip) noexcept;
    [[nodiscard]] HCURSOR ResolveCursorHandle(WindowHostCursorKind cursorKind) const noexcept;
    // Updates the hover and delivers the move to the hovered control (a pointer move's one delivery on either host when nothing
    // is captured). Returns whether that control handled the move: false when no control received it.
    bool UpdateHover(D2D1_POINT_2F pointDip, UINT modifiers) noexcept;
    // W5.3: a native mouse message's part in the resting mouse (a contact's frame, a leave and a non-client move forget it).
    void NoteRestingMouseMessage(UINT msg, WPARAM wParam, LPARAM lParam, bool contactFrame) noexcept;
    // W5.3: a transform or clip effect moved: the next tick stage resolves the hover again at the resting mouse. The mark only
    // sets its flag (true when newly set); a setter then asks AskEffectHoverWake after its writes and routing, while the
    // control is still alive, because the wake can run the application's code (an embedded host's preparation callback).
    [[nodiscard]] bool MarkEffectHoverDue() noexcept;
    void AskEffectHoverWake() noexcept;
    // Pointer-move pacing (W3.7; Specs/Rendering/Rendering_Win32Host.md, "Pointer-move pacing"): a paced native host keeps
    // the latest move that arrived while no frame-latency credit was free and dispatches it at the next paced frame, or
    // first, when any other input, a tick or a synchronous render comes before that frame.
    [[nodiscard]] bool DeferPointerMove(WPARAM wParam, LPARAM lParam) noexcept;
    void DispatchPointerMove(
        WPARAM wParam, LPARAM lParam, uint64_t firstInput, uint64_t lastInput, uint64_t firstArrivalQpc, uint64_t lastArrivalQpc, uint32_t moves) noexcept;
    void FlushPendingPointerMove() noexcept;
    void DropPendingPointerMove() noexcept;
    void EnsurePendingPointerMoveWake() noexcept;
    void PostPointerMoveFlush() noexcept;
    [[nodiscard]] bool MayRenderOwedFrameForPointerMove() const noexcept;
    void ClearPendingPointerDoubleClick() noexcept;
    [[nodiscard]] bool ShouldTreatButtonDownAsDoubleClick(Control* target, UINT buttonDownMessage, LPARAM lp) const noexcept;
    [[nodiscard]] bool ShouldTreatPointerDownAsDoubleClick(Control* target, D2D1_POINT_2F pointDip) const noexcept;
    void RememberPointerButtonDown(Control* target, UINT buttonDownMessage, LPARAM lp) noexcept;
    void RememberPointerDownDip(Control* target, D2D1_POINT_2F pointDip) noexcept;
    void UpdateModifierStateForKey(UINT virtualKey, bool keyDown, bool systemKey) noexcept;
    void SetInputModality(InputModality modality) noexcept;
    void SetPointerDevice(PointerDevice device) noexcept;
    void SetPointerDetails(const PointerDetails& details) noexcept;
    // W5.8 pointer input (UI_InputAndAccessibility.md, "Touch and pen contacts"). Native: a client WM_POINTER* message of a
    // touch or pen contact, translated in place into the mouse message its primary contact stands for (`msg`, `wp`, `lp`
    // rewritten) or handled here whole; returns false to leave the message to the application and DefWindowProc.
    struct PointerContacts;
    struct PointerContactsDeleter
    {
        void operator()(PointerContacts* contacts) const noexcept;
    };
    // A contact's role, decided at each of its presses (a hovering pen's role only matters once it presses).
    enum class ContactRole : uint8_t
    {
        Primary,   // the existing mouse path, with the contact's details
        Secondary, // its own capture slot: DispatchSecondaryContact
        Rejected,  // palm rejection or no room: never dispatched
    };
    enum class ContactEvent : uint8_t
    {
        Down,
        Move,
        Up,
        Cancel, // canceled by Windows (palm), capture taken by another window, or the application's Cancel
        Leave,
    };
    struct ContactRoute
    {
        ContactRole role    = ContactRole::Primary;
        bool tracked        = false; // false: a contact the host does not know (no Down seen), routed as the mouse was
        uint32_t generation = 0u;    // the tracked entry's identity: a reused pointer id starts a new one
    };
    enum class PointerMessageRoute : uint8_t
    {
        NotOurs,  // the mouse, a touchpad, an unreadable pointer: Windows' as before
        Consumed, // handled here whole; nothing left to dispatch
        Mouse,    // rewritten into the primary contact's mouse message: dispatch it as such, then FinishPointerContact
    };
    struct PointerMessagePlan
    {
        PointerMessageRoute route = PointerMessageRoute::NotOurs;
        PointerDetails details{};
        std::optional<ContactEvent> finish; // the contact event to finish after the rewritten message is handled
        uint32_t generation  = 0u;          // the contact's entry, for what the host records after the rewritten message
        bool recordPress     = false;       // a primary press: remember the capture it took (the long press checks it)
        bool longPressUp     = false;       // a long press: the rewritten secondary press is followed by its release
        WPARAM longPressKeys = 0u;          // that release's keys and point
        LPARAM longPressLp   = 0;
    };
    [[nodiscard]] PointerMessagePlan RoutePointerMessage(UINT& msg, WPARAM& wp, LPARAM& lp) noexcept;
    // After a primary contact's rewritten mouse message: records its press, completes a long press, finishes the contact.
    void FinishPrimaryContactMessage(HWND hwnd, const PointerMessagePlan& plan) noexcept;
    // The role of contact `details.id` for `event`; Down (and a hovering pen's first move, `inContact` false) starts tracking,
    // and each Down decides the role again. `checkLiveness`: a native host asks Windows whether the contacts a new press
    // depends on (a primary contact, a pen in range) still exist, and ends those that do not.
    [[nodiscard]] ContactRoute TrackPointerContact(
        const PointerDetails& details, ContactEvent event, bool inContact, D2D1_POINT_2F pointDip, bool checkLiveness) noexcept;
    // After the contact's Up, Cancel or Leave was dispatched: a pen's Up leaves it hovering, a Leave forgets only a contact no
    // longer pressed, anything else forgets it.
    void FinishPointerContact(uint32_t id, ContactEvent event) noexcept;
    // Ends one tracked contact as a cancel: the pending paced move first, then its control loses its capture; it is forgotten.
    void EndPointerContact(uint32_t id) noexcept;
    // Native: ends every tracked contact other than `except` that Windows no longer reports (pressed, or a pen in range).
    void EndDeadPointerContacts(uint32_t except) noexcept;
    // A secondary contact's event: its own captured control receives it, with the contact's capture slot as the capture.
    bool DispatchSecondaryContact(uint32_t id, ContactEvent event, D2D1_POINT_2F pointDip, UINT modifiers) noexcept;
    // Ends every tracked contact; live secondary captures get OnCaptureLost when `notify`, except `alreadyTold`.
    void ResetPointerContacts(bool notify, const Control* alreadyTold = nullptr) noexcept;
    // Every contact and the primary contact's host capture end (deactivation, WM_CANCELMODE, capture taken elsewhere).
    void EndEveryPointerContact() noexcept;
    // Secondary captures whose control left the tree: dropped silently (PruneStaleInteractionState).
    void PruneContactCaptures() noexcept;
    [[nodiscard]] bool IsDispatchingPointerContact() const noexcept;
    // Library control helpers (ControlCaptureAccess): whether `control` holds the host's capture or a contact's, and the
    // release or cancellation of contact captures, whichever capture a control query resolves to now.
    [[nodiscard]] bool HoldsAnyPointerCapture(const Control* control) const noexcept;
    [[nodiscard]] bool ReleaseContactCapturesOf(const Control* control) noexcept;
    void CancelContactCapturesInSubtree(const Control* subtree) noexcept;
    // The capture GetCapturedControl, CaptureMouse and ReleaseMouseCapture act on: the host's own (id 0: the mouse and the
    // primary contact), or, while the host calls a secondary contact's control, that contact's slot.
    struct ContactCaptureKey
    {
        uint32_t id         = 0u;
        uint32_t generation = 0u;
    };
    [[nodiscard]] D2D1_POINT_2F PointFromLParam(LPARAM lp) const noexcept;
    [[nodiscard]] UINT GetModifierState() const noexcept;
    // Frame schedule (W3.1; Specs/Rendering/Rendering_Win32Host.md, "Frame schedule").
    //
    // Ownership rule: the schedule owns no control and never dereferences an address it holds unless the control's own
    // lifetime token is alive and the control still names this host. Each request keeps the control's address, compared
    // only, beside that token. ForgetControl removes a control's request when it leaves this host (detach, move, root
    // replacement) and blanks it in the snapshot of a wake in progress (CancelAnimation blanks it too); the control then
    // asks the host it joins for one tick. A hidden control keeps its request, which neither wakes nor ticks until the
    // control is shown. Detach drops the whole schedule. A wake works on a snapshot of the due requests and rechecks token and host before every Tick, so
    // a Tick that removes itself, a sibling or the root, re-arms, hides the host or destroys it is safe; a host destroyed
    // or detached during a wake is detected through the wake's stack frame and is not touched again.
    enum class TickRequestKind : uint8_t
    {
        Continuous, // every frame while Tick returns true
        Once,       // the next frame
        Deadline,   // when the clock reaches dueTickMs
    };
    struct TickRequest final
    {
        Control* control = nullptr;
        std::weak_ptr<int> lifetime;
        uint64_t dueTickMs   = 0u;
        TickRequestKind kind = TickRequestKind::Deadline;
        // Unseen motion (W3.4; Specs/Rendering/Rendering_Win32Host.md, "Unseen motion"): a library control's pure visual
        // motion: a transition in flight settles at motionSettleTickMs (0: none), and motionLoop says whether it also loops, two
        // separate facts. While its control is unseen or hidden (motionHeld) it costs no frame: a transition is ticked once at
        // its settle time, loop or not; a loop, or the residue of a landed transition, not at all.
        uint64_t motionSettleTickMs = 0u;
        bool motion                 = false;
        bool motionLoop             = false;
        bool motionHeld             = false;
    };
    struct TickWakeFrame final
    {
        TickWakeFrame* previous = nullptr;
        bool abandoned          = false;
    };
    // The next wake the schedule needs, as the dispatcher and W3.5's embedded request see it.
    struct FrameScheduleWake final
    {
        enum class Kind : uint8_t
        {
            None,
            Continuous,
            Deadline,
        };
        Kind kind          = Kind::None;
        uint64_t dueTickMs = 0u;
    };
    void AddTickRequest(const Control& control, TickRequestKind kind, uint64_t dueTickMs) noexcept;
    // Adds or merges a request; `motion` tags it as pure visual motion that loops (`motionLoop`) and/or has a transition settling
    // at `motionSettleTickMs` (0: none) (W3.4).
    void AddScheduleRequest(const Control& control,
                            TickRequestKind kind,
                            uint64_t dueTickMs,
                            bool motion,
                            bool motionLoop,
                            uint64_t motionSettleTickMs,
                            const bool* knownHeld = nullptr) noexcept;
    // Puts back the request of a control whose Tick asked for more: a library control states its motion
    // (MotionScheduleAccess::State) and stays tagged; anything else is a plain request (W3.4).
    void RequestAfterTick(const Control& control, uint64_t nowTickMs, const bool* knownHeld) noexcept;
    // Puts back a request a wake took but did not tick, keeping its motion tag.
    void RestoreTickRequest(const TickRequest& request) noexcept;
    // Unseen motion (W3.4): whether the control's pixels can reach the view (MotionScheduleAccess::IsSeen), tested again for
    // every motion request only when something that can change it moved (MotionSeenSignature). Returns whether it tested.
    // `hostShown`: the native host is presenting again after it could not be seen, so every due motion request it shows is
    // collected too, as a request held by its own control would be.
    bool RefreshMotionSeen(bool collectShown, bool hostShown = false) noexcept;
    // Ticks, before a frame paints, every motion request that RefreshMotionSeen found shown again; false when the host was
    // destroyed or detached meanwhile. `ticked` reports whether any Tick ran.
    [[nodiscard]] bool CatchUpShownMotion(bool* ticked) noexcept;
    enum class DueTicksOutcome : uint8_t
    {
        Done,
        Interrupted, // the host was hidden or its presentation changed: what is left waits, held
        Abandoned,   // the host was destroyed or detached
    };
    // Ticks the snapshot in _tickDue (a wake's due requests, or the catch-up's shown motion).
    [[nodiscard]] DueTicksOutcome TickDueSnapshot(uint64_t nowTickMs, const TickWakeFrame& frame, uint64_t presentationRevision) noexcept;
    struct MotionSeenSignature final
    {
        uint64_t interactionRevision = 0u;
        uint64_t hitRevision         = 0u;
        uint64_t topologyRevision    = 0u;
        UINT widthPx                 = 0u;
        UINT heightPx                = 0u;
        bool valid                   = false;
    };
    MotionSeenSignature _motionSeenSignature;
    // A native host that stopped presenting (minimized, hidden, hidden through an ancestor, its presentation off) holds its
    // motion as a control outside every viewport does: nothing ticks it, and the first frame after the show catches it up
    // (W3.4). Set where the host is found unable to present; cleared by that frame's catch-up or by a wake that runs.
    bool _motionHostUnseen = false;
    // Test seam: a host whose root the oracle's fresh scene installed (SetRoot under IsFreshPreparationForTest) holds no motion for its life,
    // even when another window's pump renders it while the seam is off.
    mutable bool _motionHoldOffForTest = false;
    friend struct MotionScheduleAccess;
    // One tick on the next frame (the rich editor restarting its caret blink).
    void RequestAnimationOnce(const Control& control) noexcept;
    // Removes the control's request; true when it held one (a request or an entry of the wake in progress).
    bool ForgetControl(const Control& control) noexcept;
    void BlankDueControl(const Control& control) noexcept;
    [[nodiscard]] bool IsScheduleCallerOnOwnerThread() const noexcept;
    void ReleaseHiddenLatch() noexcept;
    void CountHeldDeadlines() noexcept;
    // How often a host hidden only through an ancestor looks whether it is visible again while it holds requests.
    static constexpr uint64_t kHiddenAncestorProbeMs = 1'000u;
    // Tooltip deadlines (W3.3; Specs/Rendering/Rendering_Win32Host.md, "Tooltip deadlines"). The host-owned tooltip layer is
    // not a request of the control schedule: its one deadline (show or hide) is read from the layer itself whenever the
    // schedule is computed, so no copy can outlive the waiting mode that armed it; a wake re-reads it after every control's
    // Tick and ticks the layer only when it is still due. Detach clears the layer after leaving the dispatcher, so nothing
    // fires after detach. A supplemental-tooltip resolve (Ctrl pressed over a rich title) is due at the next wake.
    [[nodiscard]] std::optional<uint64_t> GetTooltipWakeDueTickMs() const noexcept;
    // Tells the dispatcher the tooltip's deadline changed; a request from another thread or a detaching host changes nothing.
    void OnTooltipScheduleChanged() noexcept;
    // A change that can retire or alter the tooltip's target (a control's visibility, enabled state, host or parent, tooltip
    // text, or a model owner's data and geometry: a Grid's or Tree's rows) while a tooltip is pending or shown under a
    // hovered control or a supplemental target marks it stale: the next wake, due at once, resolves the hover again at the
    // resting pointer as a pointer move there would. Returns whether it marked, so the caller calls OnTooltipScheduleChanged
    // once it may run callbacks. Constant time; with no tooltip pending or shown it does nothing.
    [[nodiscard]] bool MarkTooltipTargetStale() noexcept;
    // A host that is hidden (presentation, window, minimized or an embedded view) drops a tooltip still waiting to show: the
    // pointer that asked for it is no longer known when the host returns. A shown tooltip's hide stays held and fires on show.
    void DropPendingTooltipShowWhileHidden() noexcept;
    [[nodiscard]] uint64_t GetTooltipShowDelayMs() noexcept;
    [[nodiscard]] FrameScheduleWake GetFrameScheduleWake() const noexcept;
    [[nodiscard]] bool HasScheduledTicks() const noexcept;
    [[nodiscard]] bool IsScheduleSuspended() const noexcept;
    // Runs the due requests; false when the host was destroyed or detached during the wake.
    [[nodiscard]] bool RunScheduledTicks(uint64_t nowTickMs) noexcept;
    [[nodiscard]] bool TickTreeForSchedule(Control& control, uint64_t nowTickMs, const TickWakeFrame& frame, uint64_t presentationRevision) noexcept;
    [[nodiscard]] bool IsControlTickable(const Control& control) const noexcept;
    void OnFrameScheduleChanged() noexcept;
    void SyncDispatcherSubscription(FrameScheduleWake wake) noexcept;
    void ResumeScheduleAfterShow() noexcept;
    friend struct FrameScheduleAccess;
    [[nodiscard]] FrameScheduleWake OnScheduledWake(uint64_t nowTickMs, bool* hostGone = nullptr) noexcept;
    std::vector<TickRequest> _tickRequests;
    std::vector<TickRequest> _tickDue; // the snapshot one wake runs; reused, never resized during a wake
    TickWakeFrame* _tickWakeFrame               = nullptr;
    bool _tickTreeRequested                     = false;
    bool _tickTreeDiscovery                     = false;
    FrameScheduleWake::Kind _dispatcherWakeKind = FrameScheduleWake::Kind::None;
    // Embedded (W3.5): the wake the application was last told of: what GetAnimationRequest or AdvanceAnimation last reported,
    // or the wake that a schedule change needing an earlier one announced through the preparation callback. Mutable because a
    // const read of the request records what it reported.
    mutable FrameScheduleWake _embeddedPublishedWake;
    // Whether `wake` needs the application sooner than `published`: something after nothing, every frame after a deadline, an
    // earlier deadline.
    [[nodiscard]] static bool IsEarlierWake(FrameScheduleWake wake, FrameScheduleWake published) noexcept;
    // The user's mouse hover time, read once and refreshed by RefreshTooltipHoverTime (from RefreshUserSettings); clamped
    // when the delay is used.
    void RefreshTooltipHoverTime() noexcept;
    UINT _tooltipHoverTimeMs        = 0u;
    bool _tooltipHoverTimeRead      = false;
    bool _tooltipHoverTimeForTestOn = false;
    UINT _tooltipHoverTimeForTestMs = 0u;

    // Caret clock (W3.2; Specs/Rendering/Rendering_Win32Host.md, "Caret clock"). One per host: it owns the blink phase of
    // the one focused caret (TextField, editable ComboBox, RichTextEditor) and arms that control's deadline for each phase
    // flip. The owner's address is compared only, beside its lifetime token, like a schedule request.
    struct CaretClock final
    {
        const Control* owner = nullptr;
        std::weak_ptr<int> ownerLifetime;
        uint64_t anchorTickMs = 0u;
        UINT blinkTimeMs      = 530u;
        UINT timeoutMs        = 5000u;
        bool settingsRead     = false;
        bool editable         = false;
        bool visible          = true;
        std::optional<CaretBlinkSettingsForTest> settingsForTest;
    };
    friend struct CaretClockAccess;
    // Focus gain and input: the caret shows now and, when it blinks, its first flip is one period later.
    void RestartCaret(const Control& owner, bool editable) noexcept;
    // Blur: the clock forgets the owner and withdraws its deadline.
    void StopCaret(const Control& owner) noexcept;
    // The owner's scheduled Tick: true when the caret's visibility changed (the owner invalidates).
    [[nodiscard]] bool TickCaret(const Control& owner, uint64_t nowTickMs) noexcept;
    [[nodiscard]] bool IsCaretShown(const Control& control) const noexcept;
    [[nodiscard]] bool IsCaretOwner(const Control& control) const noexcept;
    [[nodiscard]] bool CaretBlinks() const noexcept;
    // Restarts a focused owner's phase after a settings or theme change, or when a hidden host is shown.
    void RearmCaret() noexcept;
    void ArmCaret(const Control& owner) noexcept;
    void ReadCaretBlinkSettings() noexcept;
    // A caret owner that gained or lost its area (Control::SetBounds): a focused owner restarts, steady while it has none.
    void OnCaretOwnerAreaChanged(const Control& control) noexcept;
    // Re-reads the blink time and timeout (from RefreshUserSettings) and restarts a focused caret when either changed.
    void RefreshCaretBlinkSettings() noexcept;
    // Withdraws a control's deadline only, so a caret never cancels the same control's every-frame request.
    void CancelAnimationDeadline(const Control& control) noexcept;
    CaretClock _caretClock;

    struct NativeSystemCaret final
    {
        NativeSystemCaret() noexcept = default;
        ~NativeSystemCaret() noexcept;
        NativeSystemCaret(const NativeSystemCaret&)            = delete;
        NativeSystemCaret& operator=(const NativeSystemCaret&) = delete;
        NativeSystemCaret(NativeSystemCaret&&)                 = delete;
        NativeSystemCaret& operator=(NativeSystemCaret&&)      = delete;

        [[nodiscard]] bool Create(HWND ownerHwnd, int widthPx, int heightPx) noexcept;
        [[nodiscard]] bool Show() noexcept;
        void Hide() noexcept;
        void Reset() noexcept;
        [[nodiscard]] bool IsCreated() const noexcept
        {
            return _created;
        }
        [[nodiscard]] int WidthPx() const noexcept
        {
            return _widthPx;
        }
        [[nodiscard]] int HeightPx() const noexcept
        {
            return _heightPx;
        }

    private:
        HWND _ownerHwnd = nullptr;
        bool _created   = false;
        bool _visible   = false;
        int _widthPx    = 0;
        int _heightPx   = 0;
    };

    HWND _hwnd            = nullptr;
    UINT _dpi             = USER_DEFAULT_SCREEN_DPI;
    ThemePalette _palette = MakeDefaultThemePalette(false);

    mutable wil::com_ptr_nothrow<IDWriteFactory> _dwriteFactory;
    mutable wil::com_ptr<IDWriteTextFormat> _bodyTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _bodyStrongTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _bodyLargeTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _listItemTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _titleTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _subtitleTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _titleLargeTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _displayTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _headerTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _smallTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _iconTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _heroIconTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _iconLargeTextFormat;
    mutable wil::com_ptr<IDWriteTextFormat> _monoTextFormat;
    // A configured text format and the frame that last asked for it (TrimCaches evicts by last use, W2.8).
    struct ConfiguredTextFormatEntry final
    {
        wil::com_ptr<IDWriteTextFormat> format;
        uint64_t lastUse = 0u;
    };
    mutable std::unordered_map<uint64_t, ConfiguredTextFormatEntry> _configuredTextFormats = std::unordered_map<uint64_t, ConfiguredTextFormatEntry>(0u);
    // Retained layouts of the plain text this host's controls draw (DrawCenteredText and the other host-aware DrawText
    // replacements, plan item W2.1): one entry per string, format and box the last paint drew, in the set-associative table
    // the Grid's cell layouts use (DxUi.Internal.h). A key holds its format, so a freed format's address never matches.
    struct RetainedTextLayout final
    {
        std::wstring text;
        wil::com_ptr<IDWriteTextFormat> format;
        // Its layout, or (plan item W6.5) the glyph runs captured from it when the layout draws nothing but plain glyph runs
        // on one line: the layout is then released, and rebuilt only for a draw the runs cannot make.
        Detail::RetainedTextInk ink;
        uint64_t keyHash = 0u;
        uint64_t lastUse = 0u; // the paint generation that last drew the entry
        float width      = 0.0f;
        float height     = 0.0f;
        // How far the layout's ink reaches beyond its box (IDWriteTextLayout::GetOverhangMetrics), read once when it is made.
        DWRITE_OVERHANG_METRICS overhang{};
        // Where the entry's string is on screen (W9.5): up to two places, each the device pixels of its ink in the host's view,
        // and the host paint that last drew it. A place is the union of several when the string was drawn at more than two since
        // its place was last renewed (drawnTwice, or a flag of placeFlags for the second place). A region paint
        // drops a place it painted over twice in a row without drawing the string there, and releases the entry when it has no
        // place left (TextLayoutCacheAccess).
        RECT drawnPx{};
        RECT secondPx{}; // the second place, empty when the string is at one place only
        uint32_t lastPaint     = 0u;
        bool drawnTwice        = false; // drawnPx is a union of places, or unknown: only a rectangle enclosing it paints it over
        bool releasedByRegion  = false; // released by a region paint, its key and place kept: a later miss there is counted
        uint8_t regionAbsences = 0u;    // region paints in a row that painted over drawnPx without drawing it there (dropped at 2)
        // Which places the last paint drew it at, whether its last draw showed no ink, whether secondPx is a union, and the region
        // paints in a row that painted over secondPx without drawing it there (TextLayoutCacheAccess, DxUi.WindowHost.cpp).
        uint8_t placeFlags = 0u;
#if defined(_DEBUG)
        // Debug builds only: a hash of the properties of the format the entry was laid out with that its key does not hash
        // (trimming, line spacing, flow direction, tab stop, locale, family). Every hit compares it with the format drawn
        // with, which must not have changed; it serves entries held as glyph runs, which keep no layout to compare (W6.5).
        uint64_t debugFormatHash = 0u;
#endif
        RetainedTextLayout() noexcept                                = default;
        RetainedTextLayout(const RetainedTextLayout&)                = delete;
        RetainedTextLayout& operator=(const RetainedTextLayout&)     = delete;
        RetainedTextLayout(RetainedTextLayout&&) noexcept            = default;
        RetainedTextLayout& operator=(RetainedTextLayout&&) noexcept = default;
        ~RetainedTextLayout()                                        = default;
        // Live: the entry draws its string, from its layout or from its captured runs.
        [[nodiscard]] bool IsLive() const noexcept
        {
            return static_cast<bool>(ink);
        }
    };
    friend struct TextLayoutCacheAccess;
    mutable std::vector<RetainedTextLayout> _textLayoutCache;
    // W6.5: the cleared glyph-run storage of released entries, kept (bounded) for the table's next captures; counted in the
    // table's resident bytes and released with it.
    mutable std::vector<std::unique_ptr<Detail::CellGlyphRuns, Detail::CellGlyphRunsDeleter>> _textGlyphRunSpares;
    uint64_t _textLayoutPaintGeneration = 1u;
    uint64_t _textLayoutCacheTypography = 0u;    // the typography revision the table's layouts were made under
    uint32_t _textLayoutPaintDepth      = 0u;    // host paints in progress; the table serves only inside one
    uint32_t _textLayoutPaintSerial     = 0u;    // every outermost host paint, whole or region (W9.5)
    bool _textLayoutPaintPartial        = false; // the outermost paint covers only a region: no new generation
    bool _textLayoutRegionCompleted     = false; // that region paint painted every rectangle of its region
    uint8_t _textLayoutRegionCount      = 0u;    // the rectangles it paints, in device pixels of the view
    std::array<RECT, kPaintRegionRects> _textLayoutRegionRects{};
    size_t _debugTextLayoutCacheLimit               = 0u; // 0: the bound of DxUi.Internal.h
    bool _debugTextLayoutCacheDisabled              = false;
    mutable bool _fluentIconFontAvailabilityChecked = false;
    mutable bool _fluentIconFontAvailable           = false;

    wil::com_ptr_nothrow<ID3D11Device> _d3dDevice;
    wil::com_ptr_nothrow<ID3D11DeviceContext> _d3dContext;
    wil::com_ptr_nothrow<ID2D1Factory1> _d2dFactory;
    wil::com_ptr_nothrow<ID2D1Device> _d2dDevice;
    wil::com_ptr_nothrow<ID2D1DeviceContext> _d2dContext;
    // The rendering parameters for _textRenderingMonitor (window host: its window's monitor; embedded: the application's,
    // or none), what is bound to _d2dContext, and the font smoothing and antialias mode last applied to it.
    wil::com_ptr_nothrow<IDWriteRenderingParams> _textRenderingParams;
    IDWriteRenderingParams* _textRenderingParamsBound  = nullptr;
    HMONITOR _textRenderingMonitor                     = nullptr;
    D2D1_TEXT_ANTIALIAS_MODE _textAntialiasModeApplied = D2D1_TEXT_ANTIALIAS_MODE_DEFAULT;
    uint8_t _textRenderingSmoothingApplied             = 0u;
    bool _textRenderingApplied                         = false;
    bool _textRenderingParamsStale                     = true;
    wil::com_ptr_nothrow<IDXGISwapChain1> _swapChain;
    // The flags the swap chain was created with; ResizeBuffers passes the same (DXGI rejects a changed waitable flag).
    UINT _swapChainFlags = 0u;
    // The application's borrowed scheduler (W10.2, SetWorkScheduler), or null for cooperative preparation.
    std::shared_ptr<IWorkScheduler> _workScheduler;
    // Native frame pacing (W3.6): declared after the chain, so it is destroyed first (its wait drained, its handle closed)
    // on every path, a destructor on a foreign thread included.
    std::unique_ptr<Detail::FramePacer, Detail::FramePacerDeleter> _framePacer;
    // How the render in progress may present: as the pacer allows (a paint), after a bounded wait for a credit (a caller
    // that reads the presented result) or not at all (a capture).
    enum class RenderPresentMode : uint8_t
    {
        Paced,
        WaitForCredit,
        CaptureOnly,
    };
    RenderPresentMode _renderPresentMode = RenderPresentMode::Paced;
    // Test-only compositor statistics (DebugSetCompositorStatsForTest), unconditional so the layout is the same in every
    // configuration.
    bool _debugCompositorStatsSet       = false;
    HRESULT _debugCompositorStatsResult = S_OK;
    uint64_t _debugCompositorTargetQpc  = 0u;
    uint64_t _debugCompositorPeriodQpc  = 0u;
    wil::com_ptr_nothrow<IDCompositionDesktopDevice> _dcompDevice;
    wil::com_ptr_nothrow<IDCompositionTarget> _dcompTarget;
    wil::com_ptr_nothrow<IDCompositionVisual2> _dcompVisual;
    wil::com_ptr_nothrow<ID2D1Bitmap1> _targetBitmap;
    D3D_FEATURE_LEVEL _featureLevel        = D3D_FEATURE_LEVEL_11_0;
    UINT _widthPx                          = 0;
    UINT _heightPx                         = 0;
    UINT _swapChainWidthPx                 = 0;
    UINT _swapChainHeightPx                = 0;
    uint64_t _sharedGraphicsGeneration     = 0u;
    uint64_t _resourceGeneration           = 1u;
    bool _forceFullPresentAfterBufferReset = false;
    uint8_t _wholeFrameReason              = 0u; // W4.9: the first reason the next frame is whole (WindowHost.cpp, WholeFrame)
    bool _initialRootChildBatchPending     = false;
    // W9.2: a new composition chain becomes its visual's content (and is committed) only after its first presented frame.
    enum class CompositionContent : uint8_t
    {
        None,
        AwaitingPresent,
        AwaitingCommit,
    };
    CompositionContent _compositionContent = CompositionContent::None;
    // W9.2: the host released its swap chain (and trimmed once) for being minimized or hidden and has had no chain since.
    bool _releasedWhileUnseen = false;
    // W9.2: the identity of the WindowHost.HiddenRelease message a hide posted and the host has not yet received; 0 when none
    // is pending. A hide releases at that message, never inside the hide (Rendering_Win32Host.md, "Video memory").
    uint64_t _hiddenReleaseRequest = 0u;
    // W9.2: that release skipped the trim (another host of the thread held a chain); the trim is given once, when the last
    // window of the thread holding a chain closes.
    bool _unseenTrimOwed = false;
    // W9.2: the host is inside its frame (Render, from its resources being ensured to its end). A release, discard or resize a
    // message delivered meanwhile asks for is recorded in _frameEndWork and carried out when the frame has ended.
    bool _frameInFlight   = false;
    uint8_t _frameEndWork = 0u;
    // W9.2: a root detached while the frame painting it was in flight, destroyed when that frame has ended.
    std::unique_ptr<Control> _rootDetachedInFrame;
    wil::unique_hrgn _updateRegion; // W4.9: WM_PAINT reads the window's update region into it (made once)
    // The delay of the next recovery retry (0 = the first, one frame) and whether one is armed.
    uint32_t _recoveryRetryNextDelayMs  = 0u;
    uint32_t _recoveryRetryArmedDelayMs = 0u;
    UINT_PTR _recoveryRetryTimerId      = 0u;

    // A color key (8 bits per channel), the exact color it was first asked for with, which every later request of the key
    // draws, its keyed brush (none while only transitions drew the color) and the frame that last asked for it. A keyed
    // brush keeps its color for its whole life.
    struct SolidBrushEntry final
    {
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        D2D1_COLOR_F color{};
        uint64_t lastUse = 0u;
    };
    mutable std::unordered_map<uint32_t, SolidBrushEntry> _brushCache = std::unordered_map<uint32_t, SolidBrushEntry>(0u);
    // Brushes for the colors of a transition in progress (TransitionBrushScope, DxUi.Internal.h): the n-th such request of a
    // frame takes the n-th brush and sets its color, so none is given two colors within one frame. The pool grows to a frame's
    // need, at most kTransitionBrushPoolLimit (W5.4: about 140 Button-family controls moving in one frame), returns to
    // kTransitionBrushLimit at the end of a painted frame that drew none when that frame was whole, when no motion is pending
    // in the frame schedule then, or after kTransitionBrushIdleFrames such frames in a row, and is released with the keyed
    // brushes.
    static constexpr size_t kTransitionBrushLimit                              = 64;
    static constexpr size_t kTransitionBrushPoolLimit                          = 1024;
    static constexpr uint32_t kTransitionBrushIdleFrames                       = 8u;
    mutable std::vector<wil::com_ptr<ID2D1SolidColorBrush>> _transitionBrushes = std::vector<wil::com_ptr<ID2D1SolidColorBrush>>(0u);
    mutable size_t _transitionBrushesUsed                                      = 0u;
    mutable uint32_t _transitionBrushScopes                                    = 0u;
    uint32_t _framesWithoutTransitionBrush                                     = 0u;
    // W5.5: the colors a plain scope (a Tree row's fade) took transition brushes for in this frame, each with its brush. A
    // later plain request of the frame for exactly that color takes the same brush, so the rows of one fade, which share
    // their colors, need one brush per color, not one per row: a row coming into view takes none. Emptied with the frame's
    // transition brushes; past kSharedTransitionColors colors a request takes a brush of its own, as before.
    struct SharedTransitionColor final
    {
        ID2D1SolidColorBrush* brush = nullptr;
        size_t slot                 = 0u;
    };
    static constexpr size_t kSharedTransitionColors                                            = 16;
    mutable std::array<SharedTransitionColor, kSharedTransitionColors> _sharedTransitionColors = {};
    mutable size_t _sharedTransitionColorCount                                                 = 0u;
    // The host's frame: one per TrimCaches call (a native render pass or an embedded preparation that paints). Format and
    // brush entries record the frame that last used them.
    uint64_t _paintFrame = 1u;
    mutable wil::com_ptr<ID2D1SolidColorBrush> _fallbackBrush;
    mutable std::vector<uint32_t> _brushFailureLogKeys = std::vector<uint32_t>(0u);
    // Keep test-only storage unconditional so ControlHost layout stays stable
    // even when ENABLE_TESTS differs between a DxUi producer and consumer.
    bool _debugForceNullSolidBrushes         = false;
    TextInputBackend _textInputBackend       = TextInputBackend::Native;
    Control* _nativeTextInputControl         = nullptr;
    uint64_t _nativeTextInputFocusId         = 0;
    uint64_t _nativeTextInputSessionRevision = 0u;
    std::weak_ptr<int> _nativeTextInputControlLifetime;
    // The cache keeps its document in _nativeTextInputCacheText, shared with the control and the TSF store; its own text
    // member stays empty. Readers that hand the state out copy the shared text into it.
    NativeTextInputState _nativeTextInputStateCache;
    // Filled lazily for a rich editor's revision (MaterializeNativeTextInputCacheText), hence mutable.
    mutable std::shared_ptr<const std::wstring> _nativeTextInputCacheText;
    // A rich editor's cached document as its immutable source revision (W7.4); _nativeTextInputCacheText, when set, has
    // exactly its content. Empty for every other control.
    std::optional<RichText::SourceSnapshot> _nativeTextInputCacheSource;
    bool _nativeTextInputStateCacheValid = false;
    NativeTextInputEventCounters _nativeTextInputEventCounters;
    struct TsfSessionState final
    {
        wil::com_ptr_nothrow<IUnknown> threadMgr;
        wil::com_ptr_nothrow<IUnknown> documentMgr;
        wil::com_ptr_nothrow<IUnknown> previousFocusDocumentMgr;
        wil::com_ptr_nothrow<IUnknown> context;
        wil::com_ptr_nothrow<IUnknown> textStore;
        std::weak_ptr<int> controlLifetime;
        Control* control            = nullptr;
        uint64_t transitionRevision = 0u;
        DWORD clientId              = 0u;
        bool active                 = false;
    };
    struct ImeSessionState final
    {
        std::vector<size_t> compositionClauseBoundaries = std::vector<size_t>(0u);
        std::optional<size_t> compositionStartIndex;
        std::optional<size_t> compositionEndIndex;
        std::optional<size_t> conversionTargetStartIndex;
        std::optional<size_t> conversionTargetEndIndex;
        std::optional<size_t> compositionCursorIndex;
        std::optional<TextInputState> baseState;
        std::optional<std::wstring> previewText;
        uint64_t revision        = 0u;
        bool composing           = false;
        bool cancelledUntilStart = false;
        bool tsfComposing        = false;
    };
    TsfSessionState _tsfSession;
#if DXUI_ENABLE_DIAGNOSTICS
    wil::com_ptr_nothrow<ITextStoreACP> _debugTextStoreLayoutObserver;
#endif
    UINT_PTR _nativeTextStoreDispatchCookie = 1u;
    bool _nativeTextStoreNotificationPosted = false;
    ImeSessionState _imeSession;
    std::optional<NativeTextInputImePayload> _debugNativeTextInputImePayload;
    NativeSystemCaret _nativeTextInputCaret;
    bool _nativeTextInputCaretRectValid      = false;
    D2D1_RECT_F _nativeTextInputCaretRectDip = D2D1::RectF();
    RECT _nativeTextInputCaretClientRectPx{};
    RECT _nativeTextInputCaretScreenRectPx{};
    struct PendingNativeTextInputPaintMetric final
    {
        std::chrono::steady_clock::time_point inputStartedAt{};
        const wchar_t* detail = L"";
        uint64_t value0       = 0u;
        uint64_t value1       = 0u;
    };
    std::optional<PendingNativeTextInputPaintMetric> _pendingNativeTextInputPaintMetric;

    std::unique_ptr<Control> _root;
    TooltipLayer _tooltipLayer{*this};
    uint64_t _tooltipInspectionRevision                         = 0u;
    bool _releasingTooltipDismissCapture                        = false;
    mutable uint64_t _debugInvalidateCount                      = 0u;
    uint64_t _debugFocusAnnouncementCount                       = 0u;
    uint64_t _debugFocusMovesLeftToSystemCount                  = 0u;
    uint64_t _debugReactivationAnnouncementCount                = 0u;
    mutable uint64_t _debugRenderCount                          = 0u;
    mutable uint64_t _debugResizeCount                          = 0u;
    unsigned _debugSizeResourceFailureStage                     = 0u;
    HRESULT _debugSizeResourceFailure                           = S_OK;
    std::optional<uint64_t> _debugRecoveryRetryClockMs          = std::nullopt;
    uint64_t _debugRecoveryRetryDueMs                           = 0u;
    mutable uint64_t _debugSolidBrushCreateCount                = 0u;
    mutable uint64_t _debugResizeFailureCount                   = 0u;
    mutable uint64_t _debugSwapChainPrepareD2DFlushFailureCount = 0u;
    mutable uint64_t _debugPresentFailureCount                  = 0u;
    mutable uint64_t _debugFullPresentAttemptCount              = 0u;
    mutable uint64_t _debugPartialPresentAttemptCount           = 0u;
    mutable uint64_t _debugInitialRootChildBatchFlushCount      = 0u;
    HRESULT _debugNextInitialRootChildBatchFlushResult          = S_OK;
    HRESULT _debugNextInitialRootChildBatchEndDrawResult        = S_OK;
    mutable uint64_t _debugMessagePruneResolverNodeVisitCount   = 0u;
    mutable HRESULT _debugLastPresentResult                     = E_PENDING;
    // Non-owning observers into the current retained control tree. Ownership stays with
    // `_root` / `Panel::_children`, so these pointers must be cleared or ignored before
    // the observed tree is replaced or destroyed.
    struct PointerDoubleClickCandidate
    {
        Control* target  = nullptr;
        UINT downMessage = 0u;
        POINT pointPx{};
        uint64_t tickMs  = 0u;
        bool doubleClick = false;
    };

    // The hit result of the current pointer event (UI_InputAndAccessibility.md, "Pointer hit result"): the control a hit
    // test found at one client point, kept for the cursor query, hover and dispatch of that event while the root, the
    // interaction revision and the hit revision hold. A native WM_SETCURSOR opens the event and the mouse message it
    // announces ends it; a move a paced host holds (W3.7) carries its event's result to its dispatch; an embedded
    // DispatchPointer is one event. Never kept while an unreported control is attached.
    struct PointerHitCache
    {
        Control* root   = nullptr;
        Control* target = nullptr;
        std::weak_ptr<int> targetLifetime;
        D2D1_POINT_2F pointDip       = D2D1::Point2F();
        uint64_t interactionRevision = 0u;
        uint64_t hitRevision         = 0u;
        bool valid                   = false;
    };
    PointerHitCache _pointerHitCache;
    uint64_t _hitRevision           = 0u; // moves on hit-relevant changes the interaction revision does not cover
    uint32_t _unreportedHitControls = 0u; // attached controls whose hit testing the host cannot see
    POINT _nonClientHitPoint{};           // screen point of the last WM_NCHITTEST, for the WM_SETCURSOR of the same delivery
    bool _nonClientHitPointValid         = false;
    bool _pointerHitEventOpen            = false;
    bool _pointerHitResultEnabled        = true; // false only in tests: the uncached hit test for the differential
    Control* _hoveredControl             = nullptr;
    Control* _capturedControl            = nullptr;
    uint64_t _captureRequestRevision     = 0u;
    D2D1_RECT_F _capturedBounds          = {};
    Control* _focusedControl             = nullptr;
    uint64_t _focusRequestRevision       = 0u;
    Control* _supplementalTooltipControl = nullptr;
    std::weak_ptr<int> _supplementalTooltipLifetime;
    std::wstring _supplementalTooltipText      = std::wstring(0u, L' ');
    D2D1_POINT_2F _supplementalTooltipPointDip = D2D1::Point2F();
    UINT _supplementalTooltipModifiers         = 0u;
    bool _supplementalTooltipIsRichTitle = false, _supplementalTooltipNeedsResolve = false;
    // Set by MarkTooltipTargetStale: the next wake resolves the hover again at the resting pointer.
    bool _tooltipTargetStale = false;
    // W5.3: the mouse at rest over the host, for the hover a moved transform or clip effect resolves again at the next tick
    // (UI_ControlsAndLayout.md, "Render effects"). A touch or pen contact's input, the mouse's leave and a non-client move make
    // it Away; Held while a mouse button is down.
    enum class RestingMouse : uint8_t
    {
        Away,
        Free,
        Held,
    };
    RestingMouse _restingMouse = RestingMouse::Away;
    // Set when a transform or clip effect moved; the next tick stage reads and clears it.
    bool _effectHoverDue                = false;
    UINT _restingMouseModifiers         = 0u;
    D2D1_POINT_2F _restingMousePointDip = D2D1::Point2F();
    // The last rich title SupplementalTooltipText resolved, with the editor, point, modifiers and the editor's hover key
    // it was resolved for. An unmoved pointer reuses it until one of them changes.
    struct RichTitleHover
    {
        const RichTextEditor* editor = nullptr;
        std::weak_ptr<int> lifetime;
        D2D1_POINT_2F pointDip = D2D1::Point2F();
        UINT modifiers         = 0u;
        RichTextEditor::HoveredTitleKey key{};
        std::wstring title = std::wstring(0u, L' ');
        bool valid         = false;
    };
    RichTitleHover _richTitleHoverCache;
    Button* _defaultButton = nullptr;
    Button* _cancelButton  = nullptr;
    PointerDoubleClickCandidate _pendingPointerDoubleClick;
    // W3.7: the latest client pointer move a paced native host has not dispatched yet (pending while the frame pacer's
    // pointerMovePending is set), and what the trace reports of the moves it stands for.
    struct PendingPointerMove final
    {
        WPARAM wParam = 0u;
        LPARAM lParam = 0;
        PointerDetails pointer{};
        uint64_t firstInput   = 0u; // trace input numbers of the first and the latest move it absorbed (0: nothing listened)
        uint64_t lastInput    = 0u;
        uint64_t firstArrival = 0u; // and their arrival times, QueryPerformanceCounter ticks (0: nothing listened)
        uint64_t lastArrival  = 0u;
        uint32_t moves        = 0u;
        uint64_t flushRequest = 0u; // identity of the posted WindowHost.PointerMoveFlush message; 0 when none is posted
        // W2.9: the hit result of the latest move's pointer event (its cursor query's walk), which the dispatch reuses while
        // its key holds; not valid when that move had no cursor query.
        PointerHitCache hit;
    };
    PendingPointerMove _pendingPointerMove;
    uint64_t _pointerMoveRevision{};
    // A dispatched move left a frame owed since the last present: a second move before that frame renders it first.
    bool _pointerMoveOwesFrame = false;
    // HandleMessage frames of this host on the stack: above 1, a handler of this host is pumping messages.
    uint32_t _messageDepth = 0u;
    std::shared_ptr<const std::function<bool(bool reverse)>> _onTabBoundary;
    std::shared_ptr<const std::function<bool()>> _onEscape;
    std::shared_ptr<const std::function<void(Control* control)>> _onFocusChanged;
    UINT _modifierState          = 0u;
    InputModality _inputModality = InputModality::Pointer;
    PointerDetails _pointerDetails{};
    // W5.8: touch and pen contacts being tracked (allocated at the first contact), whether a primary contact's mouse message
    // is being handled, whether a mouse press is still held, and which capture a control's capture calls act on (every entry
    // point sets the host's own).
    std::unique_ptr<PointerContacts, PointerContactsDeleter> _pointerContacts;
    enum class ContactDispatch : uint8_t
    {
        None,
        Primary,     // a primary contact's mouse message is being handled
        PrimaryNext, // the next HandleMessage is a primary contact's mouse message the host made itself (a long press)
    };
    ContactDispatch _contactDispatch = ContactDispatch::None;
    // A mouse button pressed in this host is still down: a contact pressed meanwhile is secondary (no table needed).
    bool _mouseHeld = false;
    ContactCaptureKey _contactCaptureScope{};
    PresentationMode _presentationMode = PresentationMode::HwndSwapChain;
    bool _batchInitialRootChildren     = false;
    bool _smokeOverlayVisible          = false;
    std::atomic_bool _detachInProgress{false};
    DWORD _attachmentOwnerThreadId    = 0u;
    uint64_t _animationSubscriptionId = 0;
    // The embedded animation clock: AdvanceAnimation adds the difference between consecutive supplied ticks, except that the
    // first tick after a pause in ticking (idle, hidden, zero-sized, a new attachment) only sets the baseline. Between
    // advances a stamp reads the application's clock (_embeddedNowTickMs) and moves the timeline forward the same way, never
    // back and never across a pending baseline (W3.5 finding F1); mutable because GetAnimationTickMs is const.
    mutable uint64_t _animationTimelineMs          = 0;
    mutable uint64_t _lastSuppliedAnimationTickMs  = 0;
    bool _animationTimelineRebase                  = true;
    uint64_t (*_embeddedNowTickMs)(void*) noexcept = nullptr;
    void* _embeddedClockContext                    = nullptr;
    // Moves the embedded timeline to the application's current time, as an advance at that tick would, ticking nothing.
    void FollowEmbeddedApplicationClock() const noexcept;
    std::optional<uint64_t> _animationClockForTest;
    bool _animationClockOwnsWakesForTest = false;
    enum class AnimationSuspendReason : uint8_t
    {
        None                     = 0u,
        WindowHiddenOrIconic     = 1u << 0u,
        AncestorHidden           = 1u << 1u,
        NativePresentationHidden = 1u << 2u,
        NativeRedrawSuppressed   = 1u << 3u,
    };

    [[nodiscard]] uint8_t GetAnimationSuspendReasons() const noexcept
    {
        uint8_t reasons = 0u;
        if (_animationSuspendedWhileHidden)
            reasons |= static_cast<uint8_t>(AnimationSuspendReason::WindowHiddenOrIconic);
        if (_hiddenThroughAncestor)
            reasons |= static_cast<uint8_t>(AnimationSuspendReason::AncestorHidden);
        if (! _nativePresentationVisible)
            reasons |= static_cast<uint8_t>(AnimationSuspendReason::NativePresentationHidden);
        if (_nativeRedrawSuppressed)
            reasons |= static_cast<uint8_t>(AnimationSuspendReason::NativeRedrawSuppressed);
        return reasons;
    }

    bool _animationSuspendedWhileHidden = false;
    // Seen hidden only through an ancestor at a wake (W3.2 review): the first wake that finds the window visible again resumes
    // as a show does (the caret restarts, held deadlines are counted).
    bool _hiddenThroughAncestor     = false;
    bool _nativePresentationVisible = true;
    uint64_t _nativePresentationRevision{};
    uint64_t _nativeAttachmentRevision{};
    bool _nativeRedrawSuppressed                    = false;
    ID2D1DeviceContext* _embeddedActivePaintContext = nullptr;
    // W2.4: the frame RenderInitialFrameForShow presented, while it is still what the window would show: no invalidation since
    // (_frameInvalidationEpoch, advanced by every host invalidation), the same chain, size and DPI. The window's first show then
    // raises no visibility invalidation and its first WM_PAINT validates without rendering; any later paint clears it.
    struct FrameReadyForShow
    {
        bool valid                 = false;
        uint64_t invalidationEpoch = 0u;
        const void* swapChain      = nullptr;
        UINT widthPx               = 0u;
        UINT heightPx              = 0u;
        UINT dpi                   = 0u;
    };
    FrameReadyForShow _frameReadyForShow{};
    mutable uint64_t _frameInvalidationEpoch = 0u;
    uint64_t _presentsSucceeded              = 0u; // presents that returned S_OK
    [[nodiscard]] bool IsFrameReadyForShowCurrent() const noexcept;
    friend struct PresentedFrameAccess; // library-internal (DxUi.Internal.h): an invalidation made outside the host; not API
    friend struct WindowHostFactoryAccess;
    friend struct PaintTreeAccess;
    struct ActivePaintTreeFrame final
    {
        const Control* root            = nullptr;
        uint64_t attachmentRevision    = 0u;
        uint64_t interactionRevision   = 0u;
        ActivePaintTreeFrame* previous = nullptr;

        void RetireRoot(std::unique_ptr<Control>&& retired)
        {
            if (! _retiredRoots)
                _retiredRoots.emplace();
            _retiredRoots.value().push_back(std::move(retired));
        }

    private:
        // Checked STL iterators allocate a proxy even for an empty vector. Create it on the first root replacement.
        std::optional<std::vector<std::unique_ptr<Control>>> _retiredRoots;
    };
    ActivePaintTreeFrame* _activePaintTree = nullptr;
    uint64_t _paintAttachmentEpoch         = 0u;
    void ReleaseTopLevelDxgiFactory() noexcept;
    HWND _topLevelFactoryHwnd           = nullptr;
    uint64_t _topLevelFactoryGeneration = 0u;
    DWORD _topLevelFactoryThreadId      = 0u;
    // Logical input ownership, unlike a focus-request revision, survives idempotent focus refreshes.
    uint64_t _keyboardOwnerEpoch                = 0u;
    KeyCharacterDispatch* _keyCharacterDispatch = nullptr; // Synchronous borrowed stack frame only.
};

struct TransientSurfaceBackdrop final
{
    void SetCapture(WindowHostBitmapCapture capture) noexcept;
    void Reset() noexcept;
    [[nodiscard]] bool HasCapture() const noexcept;

    // Drops the retained blur below (PaintTransientSurface makes it again at its next paint). SetCapture and Reset call it.
    void ReleaseRetainedBlur() noexcept;

    WindowHostBitmapCapture capture;
    mutable wil::com_ptr<ID2D1Bitmap1> cachedBitmap;
    mutable wil::com_ptr<ID2D1Device> cachedDevice;
    // Retained by PaintTransientSurface (W2.4): the clip of the backdrop's layer, and the capture blurred once with cachedBlurDip,
    // both made from cachedBlurSource. A new capture or device releases them; a new shape, blur or DPI replaces what it changes.
    mutable wil::com_ptr<ID2D1RoundedRectangleGeometry> cachedClipGeometry;
    mutable D2D1_ROUNDED_RECT cachedClipShape{};
    mutable wil::com_ptr<ID2D1Bitmap1> cachedBlurredBitmap;
    mutable wil::com_ptr<ID2D1Bitmap1> cachedBlurSource;
    mutable float cachedBlurDip = 0.0f;
};

struct TransientSurfaceOptions final
{
    float cornerRadiusDip              = 18.0f;
    bool drawShadow                    = true;
    bool pressed                       = false;
    TransientSurfaceBackdrop* backdrop = nullptr;
};

// Canonical material for small owned transient surfaces such as passive status
// popups. The caller owns placement, transforms, opacity, and content; this
// helper owns the shared app-rendered backdrop, fill, border, and shadow policy.
// A backdrop without a capture (W5.12) blurs the host's own surface behind the surface while it paints, so content that changes
// behind it shows at once. CaptureTransientSurfaceBackdrop is kept for source compatibility only and does nothing: it takes no
// screen capture, resets `outBackdrop` to a backdrop without a capture and returns true, so a surface painted with its result
// blurs the host's own surface like one painted without a capture; a surface no longer shows anything from outside the view
// (for example the desktop behind the window). An application that fills TransientSurfaceBackdrop's capture fields itself
// keeps that picture. A surface in a window of its own may instead take DWM's transient backdrop
// (ControlHost::SetSystemBackdrop(BackdropType::Acrylic)) and paint without a backdrop.
[[nodiscard]] bool CaptureTransientSurfaceBackdrop(const RECT& surfaceScreenRect,
                                                   TransientSurfaceBackdrop& outBackdrop,
                                                   std::wstring_view componentName) noexcept;
void PaintTransientSurface(ControlHost& host, const D2D1_RECT_F& surfaceRect, const TransientSurfaceOptions& options = {}) noexcept;

// Releases the calling thread's native device stack that DxUi keeps between native popups while an EmbeddedHost is attached
// on the thread (Specs/Rendering/Rendering_Win32Host.md, "Shared device stack"). Does nothing, and returns false, while a
// native host or popup is attached on the thread or when none is kept. The next native popup creates a stack again. DxUi also
// releases a kept stack by itself 30 seconds after the thread's last native host or popup detached, on a thread that
// dispatches messages; this call releases it earlier.
bool ReleaseRetainedNativeDeviceStack() noexcept;

// The video memory the process uses on the adapter of the calling thread's native device stack, as
// IDXGIAdapter3::QueryVideoMemoryInfo reports it (Specs/Rendering/Rendering_Win32Host.md, "Video memory"). Local is the
// adapter's dedicated memory, non-local the shared system memory it uses. A software adapter (WARP) reports zero usage.
struct NativeVideoMemory
{
    bool softwareAdapter         = false;
    uint64_t localUsageBytes     = 0u;
    uint64_t localBudgetBytes    = 0u;
    uint64_t nonLocalUsageBytes  = 0u;
    uint64_t nonLocalBudgetBytes = 0u;
};
// False, leaving memory unchanged, when the thread has no native device stack or the adapter cannot report.
[[nodiscard]] bool QueryNativeVideoMemory(NativeVideoMemory& memory) noexcept;

// Acquires the canonical native root for an attached HWND in this process. The returned COM reference
// belongs to the caller (adopt with wil::com_ptr::attach). Returns null for an invalid/unattached HWND.
// Foreign-thread calls synchronously marshal to the window owner, which must be pumping messages.
// Surviving references remain callable after detach without accessing the retired control tree; keep
// the module containing DxUi mapped for their lifetime. No DxUi C++ object crosses a plugin ABI.
[[nodiscard]] IRawElementProviderFragmentRoot* CreateWindowHostAccessibilityProvider(HWND hwnd) noexcept;

[[nodiscard]] bool RaiseWindowHostAccessibilityNotification(HWND hwnd, std::wstring_view notification, std::wstring_view activityId) noexcept;
} // namespace DxUi
