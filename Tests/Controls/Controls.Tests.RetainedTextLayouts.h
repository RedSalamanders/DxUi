#pragma once

// Retained text layouts of host-drawn plain text (Specs/Core/Core_PerformanceAndResources.md, "Retained text layouts"; plan
// item W2.1). The equivalence oracle draws every combination the callers use both through the host's layout table and
// through DrawText (the DebugSetTextLayoutCacheEnabledForTest seam) on WARP and requires identical BGRA; the lifetime test
// covers the key, the bound and what hiding, detaching, a device replacement and a DPI change do to the table.
void TestRetainedTextLayoutsDrawWhatDrawTextDraws();
void TestRetainedTextLayoutsKeyBoundAndLifetime();
void TestRetainedTextLayoutsReleasedWhenAChildHostCannotPaint();
// W9.5: a region paint releases the strings it painted over and did not draw, on the embedded host and on a window host (WARP):
// a string scrolled out of a region, one outside it through 23 region paints, one drawn at two places, a region that draws
// nothing, a string laid out again where it was released (counted), the ceiling, the same counts with the frame verifiers on and
// off, and the behaviour before W9.5 through the seam as the negative control.
void TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion();
void TestRetainedTextLayoutsWindowRegionPaintReleasesWhatLeftItsRegion();
// W6.3's stable layout box: a Tree row presented at many fractional positions creates one layout per string (its label and its
// expander glyph) and then only hits; with the old rectangle (the seam off, the negative control) it creates more.
void TestRetainedTextLayoutsSlidingTreeRowCreatesOneLayoutPerString();
