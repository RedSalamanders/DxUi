#pragma once

// The duty to invalidate on a window host (plan item W4.9; Rendering_Win32Host.md, "Partial present"). Each test makes one
// programmatic or UI Automation change, lets the frames it asked for paint, then repaints a small marker far from it (an
// unrelated region frame) and reads the PRESENTED image: it must equal a whole draw of the current state. A change made without
// an invalidation fails here, because a region frame elsewhere does not repaint it (Controls.Tests.RegionFrameProbe.h). WARP,
// both presentation modes, off-screen and non-activating.

// Tree: selection by visible index (RequestSelectVisibleItem, which repainted nothing before), adding and removing a visible
// item to a multiple selection, focus by id and by visible index, selection by id and ids, and expansion with reduced motion.
void TestInvalidationDutyTreeProgrammaticChangesReachThePresentedImage();

// Grid: row selection, added and removed rows, focus by row and cell, a row scrolled into view, a column layout applied and
// the selection mode changed.
void TestInvalidationDutyGridProgrammaticChangesReachThePresentedImage();

// UI Automation pattern methods that change something visible, through the test program's own provider calls: Tree item and
// Grid row Select, AddToSelection, RemoveFromSelection, SetFocus, Expand and Collapse; Grid cell SetFocus and ScrollIntoView;
// Button Invoke; Checkbox and Toggle Toggle; RadioButton and tab item Select; Slider RangeValue SetValue; TextField Value
// SetValue and text range Select; disclosure Button Expand and Collapse; a control's SetFocus.
void TestInvalidationDutyUiAutomationActionsReachThePresentedImage();

// RichTextEditor: a code tokenizer set, removed and replaced; the presented image is read right after the frames the change
// asked for (the code colouring changes at once) and again after a region frame elsewhere.
void TestInvalidationDutyRichTextEditorCodeTokenizerReachesThePresentedImage();

// A TooltipLayer placed in a control tree (it paints at its origin, outside its bounds): shown, given new text, moved and
// cleared through its own setters, read as above.
void TestInvalidationDutyTooltipLayerInAControlTreeReachesThePresentedImage();

// RichTextEditor: a link's source opened while the editor holds the mouse capture; the capture's release runs an
// application hover handler that replaces the text (the presentation change's early return after that re-entry), read as above.
void TestInvalidationDutyRichTextEditorSourceEditReenteredFromCaptureReleaseReachesThePresentedImage();
