#pragma once

// Native partial present (performance and motion plan item W4.9; Specs/Rendering/Rendering_Win32Host.md, "Partial present").
// A window host paints the paint region of W4.10 and presents it with Present1 dirty rectangles.

// The buffer model the partial present relies on, read on WARP / on the default hardware adapter in both presentation modes: a
// full frame, then four partial frames over four disjoint rectangles. Before each Present the back buffer is the frame before
// last, complete except in the rectangle the previous frame repainted; after each Present the presented image equals the model
// everywhere (0 differences). A capability skip without an interactive desktop or (hardware) without a hardware adapter.
void TestPartialPresentBufferHistoryOnWarp();
void TestPartialPresentBufferHistoryOnHardware();

// Gate (native FX1): FX1's editable and multiline fields focused on a window host, in both presentation modes, six blink flips each
// on the host's own caret clock (its deadlines run in real time; the test waits for each flip, bounded only by the watchdog): every flip is
// one partial present whose dirty-rectangle area is at most the caret's ink + 2 px (2 px added to each dimension of the bounding
// box of the presented pixels the flip changed), and after every partial present the presented image equals the whole frame
// the window frame verifier painted for it (0 differences). WARP / the default hardware adapter (a capability skip without one).
void TestPartialPresentFx1CaretFlipOnWarp();
void TestPartialPresentFx1CaretFlipOnHardware();

// The aliased clip of a region rectangle is exact at fractional scales (120, 144 and 168 DPI, both modes, WARP): rectangles at odd
// pixels through antialiased shapes; the window frame verifier finds the inside equal to the whole frame and nothing outside
// changed, and the presented image equals the whole frame.
void TestPartialPresentClipIsExactAtFractionalScales();

// A drawing whose pixels depend on the paint clip (W4.10's open point: a Solid popup's shadow passes over content, W2.4's
// evidence case): a region rectangle on the popup's corners grows to the shadow's extent, and the region frame equals the
// whole frame under the window frame verifier and in the presented image, at 96 and 144 DPI in both modes (WARP).
void TestPartialPresentSolidShadowRegionEqualsWholeFrame();

// The failing frame of the Rendering suite's unseen-motion script, rebuilt: a ThroughputGraph of two samples above a disclosure
// chevron held at that frame's rotation (82.5361023 degrees) in the Button's bounds, at 96 DPI on WARP. Every region frame of the
// graph, which culls the chevron, equals the whole frame under the window frame verifier. Drawn as before the fix (the glyph
// clipped to the whole box under the rotation), the verifier reported region frames that differ (observed, not kept as a case:
// an expected mismatch would fail the suite's verifier totals).
void TestPartialPresentDisclosureChevronStaysInItsReach();

// A menu popup (composition swap chain) under partial present, without the Menu suites: the gallery's split-button menu opened
// from a non-activated owner, on WARP and on the default adapter. After the open, the keyboard highlight moves to rows 0, 1
// and 2; each move changes the popup's whole frame, and each time the presented image (read repeatedly) equals that whole
// frame. Posted keys only; the popup opens away from the real pointer, whose position is printed. The pointer-hover path is
// covered only by the Menu suites.
void TestPartialPresentMenuPopupRowHighlightReachesThePresentedImage();

// W9.2 meets W4.9: a window minimized and restored, or hidden and shown, without activation (WARP, both modes). Its chain is
// released while unseen and made again; the first frame on the new chain is one whole frame, counted under the show (its first reason), and the
// next change of a declared control is one region frame again. Counters only; no presented image is read across the restore.
void TestPartialPresentWholeFrameAfterAnUnseenRelease();

// DX-10: disjoint dirty rectangles where the first triggers _paintInkEscapedNew or _paintClipDependentCut skip rect 1 and repaint whole.
void TestPartialPresentDisjointDirtyRectFallbackSkipsSecondRect();

// DX-11: deferred damage dropped while hidden or under WM_SETREDRAW(FALSE) forces a whole frame on restore without WM_SHOWWINDOW(TRUE).
void TestPartialPresentDeferredDamagePreservedAcrossRedrawSuppression();
// A Debug build's mark over a control that paints outside its bounds: its changes present whole frames, everything else as before.
void TestPartialPresentMarkOfAControlOutsideItsBounds();
