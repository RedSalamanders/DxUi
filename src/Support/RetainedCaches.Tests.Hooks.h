#pragma once
#include <cstdint>

#include <windows.h>
namespace DxUi
{
class Control;
struct WindowHostBitmapCapture;
} // namespace DxUi
namespace DxUi::Detail
{
// Called with every control whose Paint a Panel dispatches, while set (W4.10's gate names the controls a frame paints);
// nullptr clears it. UI thread only; it must not change the tree.
using PaintObserverForTest = void (*)(const Control& control, void* context) noexcept;
void SetPaintObserverForTest(PaintObserverForTest observer, void* context) noexcept;
[[nodiscard]] PaintObserverForTest GetPaintObserverForTest(void*& context) noexcept;
// Called each time a host's paint region becomes the whole view, while set (W4.10 diagnostics: a test can say why).
void SetFullRegionObserverForTest(void (*observer)() noexcept) noexcept;
// Private deterministic test seam for the incremental-versus-fresh oracle's negative control: while enabled on the calling
// thread, Label::SetText keeps the label's retained layout current, so an incremental frame paints the old text and a
// fresh one (after DebugDropRetainedStateForTest) the new text. Declared only here, never in include/DxUi.
void SetStaleLabelLayoutInjectionForTest(bool enabled) noexcept;
// While enabled on the calling thread, preparation that would reuse a previous publication (block-incremental semantic
// projection) builds from scratch: the oracle's fresh scene sets it around its own steps and captures.
void SetFreshPreparationForTest(bool enabled) noexcept;
// Paint regions and culling (W4.10), on by default, process-wide and present in every configuration: off, every invalidation
// repaints the whole view and no child is culled, as before W4.10. The same-binary comparison of performance-timing.ps1
// (-CandidateEnvironment DXUI_PAINT_REGIONS=0, read by the test executables) and the oracle's reference use it. Set it on the UI
// thread before attaching hosts, not while a frame paints.
void SetPaintRegionsEnabledForTest(bool enabled) noexcept;
// W5.12: while enabled on the calling thread, every copy of the view for an overlay backdrop fails (as a refused
// CopyFromBitmap would), so the pane is not ready and the overlay paints its Solid surface.
void SetSurfaceBackdropCopyFailureForTest(bool enabled) noexcept;
// W5.12 (review N8): while set on the calling thread, a pyramid build does not make its padding run, so the corner block padded
// at both edges is copied pixel by pixel, as before N8: the reference of the padding's pixel test.
void SetSurfaceBackdropPaddingRunRefusedForTest(bool refused) noexcept;
// W5.12 (review M6): while set on the calling thread, the named step of ApplyPopupWindowSystemBackdrop fails as a refused DWM
// call would (that step sets nothing; the others run), so the function returns false and a menu popup resolves its material
// to Solid. None: every step runs.
enum class PopupWindowBackdropStep : uint8_t
{
    None,
    DarkMode, // DWMWA_USE_IMMERSIVE_DARK_MODE
    Backdrop, // DWMWA_SYSTEMBACKDROP_TYPE
    Corners,  // DWMWA_WINDOW_CORNER_PREFERENCE
    Frame,    // DwmExtendFrameIntoClientArea
};
void SetPopupWindowSystemBackdropFailureForTest(PopupWindowBackdropStep failing) noexcept;
// W9.5: a region paint ends a generation of the host's text layout table for the strings inside its region (on by default,
// process-wide). Off, a region paint releases nothing and one that turns whole releases nothing either, as before W9.5: the
// same-binary baseline of the W9.5 receipt and the negative control of its tests. Set it between paints.
void SetTextLayoutRegionReleaseForTest(bool enabled) noexcept;
[[nodiscard]] bool TextLayoutRegionReleaseEnabled() noexcept;
// W6.5: the host's text table keeps the glyph runs captured from a new string's layout and releases the layout (on by default,
// process-wide). Off, every retained string keeps its layout and is drawn with DrawTextLayout, as before W6.5: the same-binary
// baseline of the W6.5 receipt and of performance-timing.ps1 (-CandidateEnvironment DXUI_TEXT_GLYPH_RUNS=0, read by the embedded
// test executable). Only new captures follow it; set it before a paint, or release the table.
void SetTextGlyphRunsEnabledForTest(bool enabled) noexcept;
[[nodiscard]] bool TextGlyphRunsEnabled() noexcept;
// W9.5: draws that showed none of their string's ink, since the process started, by what became of the entry's place: kept where
// its ink was last on screen, given the visible part of the drawing control, or nowhere (TextLayoutCacheAccess::BeginPaint).
void GetTextLayoutPlaceTotalsForTest(uint64_t& kept, uint64_t& control, uint64_t& nowhere) noexcept;
// A Tree draws a row's text, icon, badge and expander glyph at the row's origin with the row's nominal box size (on by default,
// process-wide). Off, it draws them into rectangles whose size is bottom - top of the row's positions, as before: a row sliding
// over fractional positions then lands on neighbouring float sizes, each a new key of the host's layout table. The same-binary
// baseline of the stable-box measurements and the old computation of its pixel proof. Set it between paints.
void SetTreeNominalTextBoxForTest(bool enabled) noexcept;
// W5.13: a subtree under a snapped pure translation is painted at 96 DPI with the pixel scale in its world transform, where the
// surface's pixels per DIP is not whole (on by default, on the calling thread). Off, it is painted at the surface's DPI with
// the translation in DIPs, as before: the reference of the pixel-identity test. Set it between paints.
void SetTranslatedSubtreeAtDeviceScaleForTest(bool enabled) noexcept;
// The frame verifier of paint regions and culling (W4.10), dormant until a test program turns it on (the Debug test programs
// do, for every suite). While on, every embedded preparation that painted a region, culled a child or skipped a clip paints
// the same scene again, at the same time, whole and with regions and culling off, into a scratch surface it creates and
// releases on the spot, and compares the two exactly. The second paint never changes what the frame presents, and work
// counters, the host's retained caches and their ages, the paint observer, ink escape, the paint region, allocation counts
// (through verificationScopeObserver), schedule requests, invalidations and whole-frame requirements are as the first paint
// left them; the one exception is a Paint with a side effect on its control's own state, which runs again in a verified frame.
// A mismatch is counted, described (count, bounding box, first pixel) and passed to the observer, which a test program uses to
// fail the running test.
using PaintRegionMismatchObserver = void (*)(const char* description) noexcept;
void SetPaintRegionVerificationForTest(bool verify) noexcept;
[[nodiscard]] bool GetPaintRegionVerificationForTest() noexcept;
// Totals since the process started, never reset: what a test program verified and how many differed.
void GetPaintRegionVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept;
void SetPaintRegionMismatchObserverForTest(PaintRegionMismatchObserver observer) noexcept;
// Both verifiers check a frame that differs once more before reporting it: the frame's rectangles (the whole frame for a culled
// whole frame) are painted again into a scratch copy of the frame, never into what the host presents, and compared with a new
// reference. A difference gone after that repaint is a failure of its own kind, counted here apart from mismatches and passed to
// its own observer (never to the mismatch observer); its description names its two known causes: a Paint that changes what the
// next paint draws, and a font face and size first used moments before (observed once, not reproduced on demand). The test
// programs fail the test that made it, print the count per suite and fail a suite whose count is not zero.
void SetPaintRegionTransientObserverForTest(PaintRegionMismatchObserver observer) noexcept;
[[nodiscard]] uint64_t GetPaintRegionTransientsForTest() noexcept;
// The window host's frame verifier (W4.9), on the same switch: every native frame that painted and presents a region is checked
// after it drew and before it presents. The scene painted whole with regions and culling off into a scratch target equals the
// back buffer inside the region's rectangles, and outside them the back buffer equals what it held before the frame drew
// (the clip is exact: nothing there is touched). A checked frame counts in the totals above, a difference goes to the same
// observer. The library calls NotePaintRegionVerificationForTest (nullptr: one frame verified).
void NotePaintRegionVerificationForTest(const char* mismatch) noexcept;
// A difference gone after one repaint (see SetPaintRegionTransientObserverForTest); the library calls it.
void NotePaintRegionTransientForTest(const char* description) noexcept;
// The window verifier's check of the duty to invalidate (outside a region frame's rectangles the image it presents equals the
// whole frame), on by default; a test that changes the scene outside the rectangles it repaints on purpose turns it off on its
// thread for its scope.
void SetMissedInvalidationCheckForTest(bool enabled) noexcept;
[[nodiscard]] bool GetMissedInvalidationCheckForTest() noexcept;
// The schedule requests and invalidations the verifiers' reference paints and repaints made and the host dropped (they change
// nothing of the run they verify), since the process started.
void GetReferencePaintDropsForTest(uint64_t& requests, uint64_t& invalidations) noexcept;
// The whole-frame requirements they raised (a show delivered by a message pump a Paint ran) and the host dropped likewise.
[[nodiscard]] uint64_t GetReferencePaintDroppedWholeFramesForTest() noexcept;
// The window frames checked and those that differed, since the process started.
void GetWindowFrameVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept;
// The window verifier's outside check, since the process started: region frames checked, those in which the outside check ran
// (the verifier knew the previous presented image), and the frames in which, and the pixels at which, it skipped a difference
// inside the extent of content that animates from the animation clock (a control whose paint reads the clock in the reference
// paint while it holds a request on its host's frame schedule: the reference draws it at the frame's time, the screen shows its
// last tick). A missed invalidation inside such an extent is not seen by the outside check.
struct WindowFrameCheckTotals final
{
    uint64_t regionFrames        = 0u;
    uint64_t outsideChecked      = 0u;
    uint64_t timeDependentFrames = 0u;
    uint64_t timeDependentPixels = 0u;
};
[[nodiscard]] WindowFrameCheckTotals GetWindowFrameCheckTotalsForTest() noexcept;
// The whole reference of the last region frame the verifier checked on `hwnd` (this thread), premultiplied BGRA as the back buffer
// holds it: after that frame presents, the presented image must equal it (the second check, which tests make with the
// presented-image capture). False when the last checked frame was another window's, or none was.
[[nodiscard]] bool GetLastWindowFrameReferenceForTest(HWND hwnd, WindowHostBitmapCapture& reference);
// W2.4's pixel oracle: while enabled on the calling thread, popup surfaces (ComboBox list, menu popup, transient-surface
// backdrop) create every object for each paint, draw both shadow passes and blur the capture directly, and push a created
// layer: exactly the code before W2.4. Their retained objects are neither used nor changed.
void SetPopupSurfacesUncachedForTest(bool enabled) noexcept;
[[nodiscard]] bool ArePopupSurfacesUncachedForTest() noexcept;
} // namespace DxUi::Detail
