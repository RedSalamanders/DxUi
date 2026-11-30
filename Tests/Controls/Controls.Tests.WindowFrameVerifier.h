#pragma once

// What the frame verifiers (plan items W4.9 and W4.10; Testing_Validation.md, "Frame verifier") may and may not do to the run
// they check, and the limits of the window verifier's outside check. WARP, off-screen, non-activating.

// A verifier never changes what a frame presents: a control whose paint shows the value its previous paint took (a paint with a
// side effect, so the frame, its reference and the repaint of a differing frame each draw something else) presents the same
// image with the verifier on as with it off, on a window host in both presentation modes and on an embedded host; with it on,
// the verifier reports one difference gone after one repaint (collected here).
void TestPartialPresentVerifierLeavesThePresentedImageAsWithoutIt();

// A whole-frame requirement raised during the verifier's reference paint (a show delivered by a message pump a Paint runs) is
// dropped and counted, like the reference paint's invalidations and schedule requests: the next frames are the region frames
// the same program presents with the verifier off.
void TestPartialPresentWholeFrameRequirementRaisedDuringAReferencePaintIsDropped();

// Content that draws from the animation clock is not stale between its own frames: a Grid's busy header spinner, an
// indeterminate ProgressBar and a Slider's value animation run while 24 region frames of a marker elsewhere present, in both
// presentation modes, and the outside check reports nothing (what it skipped inside their extents is printed); a cell changed
// without an invalidation in the same frame, outside those extents, is still reported as stale.
void TestPartialPresentVerifierSkipsContentAnimatingFromTheClock();

// 17, 24, 48, 100 and 200 clip-dependent drawings (Solid popup shadows) scattered over an 800 x 480 view, 40 seeded steps of
// moves and marker repaints each: the verifier reports nothing and the presented image equals a whole draw every 8 steps. The
// share of whole frames (merged unions grow a region past half the view) is printed as figures, without a rule. One test per
// presentation mode.
void TestPartialPresentScatteredClipDependentDrawingsMatchWholeFramesInHwndMode();
void TestPartialPresentScatteredClipDependentDrawingsMatchWholeFramesInCompositionMode();
