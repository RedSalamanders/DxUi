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
// W9.5: a region paint ends a generation of the host's text layout table for the strings inside its region (on by default,
// process-wide). Off, a region paint releases nothing and one that turns whole releases nothing either, as before W9.5: the
// same-binary baseline of the W9.5 receipt and the negative control of its tests. Set it between paints.
void SetTextLayoutRegionReleaseForTest(bool enabled) noexcept;
[[nodiscard]] bool TextLayoutRegionReleaseEnabled() noexcept;
// A Tree draws a row's text, icon, badge and expander glyph at the row's origin with the row's nominal box size (on by default,
// process-wide). Off, it draws them into rectangles whose size is bottom - top of the row's positions, as before: a row sliding
// over fractional positions then lands on neighbouring float sizes, each a new key of the host's layout table. The same-binary
// baseline of the stable-box measurements and the old computation of its pixel proof. Set it between paints.
void SetTreeNominalTextBoxForTest(bool enabled) noexcept;
// The frame verifier of paint regions and culling (W4.10), dormant until a test program turns it on (the Debug test programs
// do, for every suite). While on, every embedded preparation that painted a region, culled a child or skipped a clip paints
// the same scene again, at the same time, whole and with regions and culling off, into a scratch surface it creates and
// releases on the spot, and compares the two exactly. The second paint changes nothing a test can see: work counters, the
// host's retained caches and their ages, the paint observer, ink escape, the paint region and allocation counts (through
// verificationScopeObserver) are as the first left them. A mismatch is counted, described (count, bounding box, first pixel)
// and passed to the observer, which a test program uses to fail the running test.
using PaintRegionMismatchObserver = void (*)(const char* description) noexcept;
void SetPaintRegionVerificationForTest(bool verify) noexcept;
[[nodiscard]] bool GetPaintRegionVerificationForTest() noexcept;
// Totals since the process started, never reset: what a test program verified and how many differed.
void GetPaintRegionVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept;
void SetPaintRegionMismatchObserverForTest(PaintRegionMismatchObserver observer) noexcept;
// Both verifiers check a frame that differs once more before reporting it: the frame's rectangles (the whole frame for a culled
// whole frame) are painted again and compared with a new reference. Windows rasterizes some faces differently for a moment
// after their first use on the machine, so a switch between the frame's paint and its reference paint makes them differ
// without a defect; a real difference is deterministic and survives. A difference gone after the repaint is a transient: it
// is counted here and passed to its own observer (never to the mismatch observer), and is not a mismatch.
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
// The schedule requests and invalidations the verifiers' reference paints made and the host dropped (a reference paint changes
// nothing of the run it verifies), since the process started.
void GetReferencePaintDropsForTest(uint64_t& requests, uint64_t& invalidations) noexcept;
// The window frames checked and those that differed, since the process started.
void GetWindowFrameVerificationTotalsForTest(uint64_t& verified, uint64_t& mismatches) noexcept;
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
