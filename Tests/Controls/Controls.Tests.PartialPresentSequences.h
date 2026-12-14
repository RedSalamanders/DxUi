#pragma once

// Native partial present over sequences of frames (plan item W4.9; Rendering_Win32Host.md, "Partial present"). WARP, off-screen,
// non-activating; the window frame verifier is on for each test's scope.

// The verifier's missed-invalidation check, with a negative control: a cell changes a visible state without invalidating. The
// first region frame after the change reports exactly its pixels as stale (the presented image shows the old cell), and so
// does the next; a change in the previous frame's rectangle is reported too; after a capture between frames (a whole draw
// that presents nothing) the presented image is current and nothing is reported; a whole frame repairs the cell and nothing
// is reported. And the inside check's negative control: a region frame that culls a control painting inside the rectangle (past
// the extent it declares) is reported as exactly that control's 36 pixels differing inside the region. Both presentation modes.
void TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation();

// Random sequences of 1 to 20 cells per frame, changed through DxUi's invalidation or the application's InvalidateRect, disjoint,
// nested and over 8 rectangles, with captures between frames and two frames between reads: after every frame the presented image
// equals an independent model of the cells. Both presentation modes.
void TestPartialPresentRandomCellSequencesMatchAModel();

// Two window hosts on one thread alternate region frames; each presented image equals its own model.
void TestPartialPresentTwoHostsOnOneThreadKeepTheirOwnImages();

// Each whole-frame reason counts exactly once under its own counter, the next change is a region frame again, and nothing
// loops. A window hidden and shown with SetWindowPos has its chain released and made again (no WM_SHOWWINDOW is sent): that
// whole frame counts under the buffer reset, the first reason recorded.
void TestPartialPresentWholeFrameReasonsCountOnce();

// 5, 6, 16 and 64 clip-dependent drawings (Solid popup shadows): a change far from all of them stays a region frame, and a region
// rectangle that meets a merged extent still gives the whole frame's pixels (verifier and presented image).
void TestPartialPresentManyClipDependentDrawingsKeepRegionFrames();

// W10.1 review M2: a Grid on a window host, the pointer moving from row to row (WM_MOUSEMOVE handed to the host, never the
// real pointer). Each move presents one partial frame of at most the two rows concerned, every frame verified without a
// mismatch, and the presented image equals a whole draw.
void TestPartialPresentGridHoverRegionFrames();

// A whole-frame requirement raised while a frame paints (a show delivered by a nested message) survives that frame: the next
// frame is whole and counted under the show.
void TestPartialPresentWholeFrameRequirementRaisedDuringAPaintSurvives();

// Composition mode: a region rectangle over content with transparent and translucent pixels is cleared to transparent and gives
// the whole frame's pixels, in the back buffer before Present1 and in the presented image.
void TestPartialPresentTransparentContentInCompositionMode();

// A region frame of 8 small scattered rectangles against one whole frame, by the work counters (paint executions, controls a
// paint walk visited, draw calls), on FX5 and on FX12's 10,000-control form: printed. Each rectangle walks the tree again (no
// more than 8 whole walks) and the region frame paints no more than the whole frame; which one is faster is not judged.
void TestPartialPresentScatteredRectanglesWalkTheTreeOncePerRectangle();

// The negative control of the rule that a difference gone after one repaint is a failure: a control whose next paint, and only
// that one, adds a mark, repainted in one region frame on a window host (both presentation modes) and on an embedded host. Each
// verifier reports exactly one difference gone after one repaint, with its own message naming its known causes, apart from
// mismatches (collected here, so the test does not fail), and the host presents the frame as it drew it, mark and all: the
// repaint went into a scratch copy. (A difference that survives the repaint is the other negative controls' case: the 576
// stale and 36 inside pixels of TestPartialPresentVerifierReportsAVisibleChangeWithoutAnInvalidation.)
void TestPartialPresentVerifierFailsADifferenceGoneAfterOneRepaint();
