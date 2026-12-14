#pragma once

// Retained text layouts of host-drawn plain text (Specs/Core/Core_PerformanceAndResources.md, "Retained text layouts"; plan
// item W2.1). The equivalence oracle draws every combination the callers use both through the host's layout table and
// through DrawText (the DebugSetTextLayoutCacheEnabledForTest seam) on WARP and requires identical BGRA; the lifetime test
// covers the key, the bound and what hiding, detaching, a device replacement and a DPI change do to the table.
void TestRetainedTextLayoutsDrawWhatDrawTextDraws();
// W6.5: a retained string whose layout draws only plain glyph runs on one line is held as those runs and its layout released.
// Embedded on WARP at 96, 144 and 192 DPI: Latin, right-to-left, CJK, combining marks and fallback fonts, every alignment, a box
// the text fits and one it overflows, with kTextDrawOptions, CLIP alone and no option, drawn from runs byte-identical to
// DrawText and to the table's layouts; a colour emoji, two lines and a trimming sign are refused and keep their layouts; a
// rotated or mirrored first draw is not captured; an entry held as runs drawn under a rotation rebuilds its layout once.
void TestRetainedTextGlyphRunsDrawWhatDrawTextLayoutDraws();
// W6.5: one host, one entry held as runs drawn again under another draw state, each frame byte-identical (WARP) to DrawTextLayout
// in that state and its counters proving which path drew: captured at the identity and drawn under scales 1.25 and 2 and a
// fractional translation the transform carries, and the reverse; captured at 96 DPI and drawn at 144 and 192 DPI (the table is
// kept across the DPI change); another brush colour and opacity; NO_SNAP and a mirror (the layout rebuilt once, then kept).
void TestRetainedTextGlyphRunsKeepDrawingAcrossDrawStates();
// W6.5: the same comparison with the box 10,000, 100,000 and 1,000,000 DIP down and the transform scrolling it back (as a
// scrolled list draws), at the identity and under scale 1.25, at 96, 144 and 192 DPI: created there, and scrolled there. Every
// frame exact but those a million DIPs out under the scale, which are reported (the baseline's float arithmetic matches
// DirectWrite's pixel there but not always its last bits).
void TestRetainedTextGlyphRunsDrawFarFromTheOrigin();
void TestRetainedTextLayoutsKeyBoundAndLifetime();
void TestRetainedTextLayoutsReleasedWhenAChildHostCannotPaint();
// W9.5: a region paint releases the strings it painted over and did not draw, on the embedded host and on a window host (WARP):
// a string scrolled out of a region, one outside it through 23 region paints, one drawn at two places, a region that draws
// nothing, a string laid out again where it was released (counted), the ceiling, the same counts with the frame verifiers on and
// off, and the behaviour before W9.5 through the seam as the negative control.
void TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion();
void TestRetainedTextLayoutsWindowRegionPaintReleasesWhatLeftItsRegion();
// W9.5: text cut by a clipping control (Tree labels longer than the Tree, Grid cells cut at its edge, strings crossing a
// ScrollPanel's viewport edge) stays retained while a neighbour its ink reaches repaints its own pixels (a repainting control, a
// focused field's blinking caret on the fixture's clock): no region release, no layout created again, the same pixels with the
// region release on and off; at 100 and 150 % and right to left (embedded), and on a window host in both presentation modes.
// Strings a control in a ScrollPanel draws wholly below the viewport stay too, while a neighbour outside the ScrollPanel or
// one beside the control in the same viewport (a repainting control, a blinking caret) repaints. The window scenes, one test
// per presentation mode and per group: text cut by a Tree, a Grid and ScrollPanel viewports; by a TextField, a ComboBox, a
// RichTextEditor and a TabControl; under a scale, a translation and an application control that clips.
void TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints();
void TestRetainedTextLayoutsWindowTextCutByTreeGridAndViewportsStaysOnHwndSwapChain();
void TestRetainedTextLayoutsWindowTextCutByTreeGridAndViewportsStaysOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnHwndSwapChain();
void TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowTextCutUnderTransformsAndAppClippingStaysOnHwndSwapChain();
void TestRetainedTextLayoutsWindowTextCutUnderTransformsAndAppClippingStaysOnCompositionSwapChain();
// W9.5: a control in a ScrollPanel that draws rows in overscans wholly outside the viewport, stepped by region paints of itself
// through ever new strings: the rows that leave its overscan are released, and the resident entries do not grow with the steps.
void TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded();
// W6.3's stable layout box: a Tree row presented at many fractional positions creates one layout per string (its label and its
// expander glyph) and then only hits; with the old rectangle (the seam off, the negative control) it creates more.
void TestRetainedTextLayoutsSlidingTreeRowCreatesOneLayoutPerString();
// No draw leaves an entry that only a whole paint releases: a ScrollPanel of Labels scrolled by fractional steps with region
// paints only keeps the table bounded by the labels it shows. On the embedded host 1,500 steps of 2.6, 7.3 and 13 DIP and of
// half a pixel at 96, 120 and 144 DPI (one test per DPI), and 7.3 DIP reversing every 37 steps at 120 DPI; on a window host
// 600 steps of 2.6, 7.3, 13 and a third of a DIP and the reversing session, in both presentation modes (one test per session),
// its region frames counted after their present.
void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt96Dpi();
void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt120Dpi();
void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt144Dpi();
void TestRetainedTextLayoutsReversingScrolledLabelsStayBounded();
void TestRetainedTextLayoutsWindowLabelsScrolledBy2Point6DipStayBounded();
void TestRetainedTextLayoutsWindowLabelsScrolledBy7Point3DipStayBounded();
void TestRetainedTextLayoutsWindowLabelsScrolledBy13DipStayBounded();
void TestRetainedTextLayoutsWindowLabelsScrolledByAThirdOfADipStayBounded();
void TestRetainedTextLayoutsWindowLabelsScrolledBackAndForthStayBounded();
// Long sessions of region paints: a Tree, a Grid, Labels and a RichTextEditor scrolled, overscan rows beside small repaints, a
// Tree under pointer moves and selection: bounded on the embedded host (2,000 steps) and on a window host (400 steps, one test
// per session and presentation mode; the window Labels session is WindowLabelsScrolledBy2Point6DipStayBounded).
void TestRetainedTextLayoutsLongRegionSessionsStayBounded();
void TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnHwndSwapChain();
void TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowGridWheelSessionStaysBoundedOnHwndSwapChain();
void TestRetainedTextLayoutsWindowGridWheelSessionStaysBoundedOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowRichTextScrollSessionStaysBoundedOnHwndSwapChain();
void TestRetainedTextLayoutsWindowRichTextScrollSessionStaysBoundedOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowOverscanRowsBesideARepaintingNeighbourStayBoundedOnHwndSwapChain();
void TestRetainedTextLayoutsWindowOverscanRowsBesideARepaintingNeighbourStayBoundedOnCompositionSwapChain();
void TestRetainedTextLayoutsWindowTreeHoverAndSelectionSessionStaysBoundedOnHwndSwapChain();
void TestRetainedTextLayoutsWindowTreeHoverAndSelectionSessionStaysBoundedOnCompositionSwapChain();
// The overscan strip of RowsDrawnOutsideAViewportStayBounded on a window host, both presentation modes.
void TestRetainedTextLayoutsWindowRowsDrawnOutsideAViewportStayBounded();
// A region frame whose present reports the device removed releases nothing.
void TestRetainedTextLayoutsFailedRegionFrameReleasesNothing();
// A string drawn at two places far apart: kept while one place still shows it, released by region paints of each place once
// neither does, without a whole paint and without a rectangle enclosing both.
void TestRetainedTextLayoutsStringAtTwoPlacesLeavesByRegionsOfEach();
