#pragma once

// Plan item W0.10 (performance and motion plan): three ways to scroll FX9, a measurement whose prototypes are never merged
// (src/Support/ScrollPrototype.Tests.Hooks.h). Both tests do nothing unless their environment variables are set, so an ordinary
// suite run is unchanged; Tools/Measure-ScrollPrototype.ps1 sets them.
//
// DXUI_W010_PIXELS=1: the presented image of the Band and Layer prototypes after every scroll step of FX9 equals a whole repaint
// of the same state (a second window stepped in lockstep), on WARP and on the default hardware adapter, in each presentation mode
// the prototype supports, read through the W0.6 presented-image capture.
void TestScrollPrototypePresentedImageEqualsWholeRepaint();

// The timed run's missed-frame count from canned frame statistics shaped like the judged run of 7 December 2026: both samples lie in
// the grid phase after its queue settled, so a run without a late frame reports 0. No window, always runs.
void TestScrollPrototypeMissedFrameWindow();

// DXUI_W010_RUN=<report.json>: one timed run of FX9's grid phase on a window host, one wheel notch (or, with DXUI_W010_STEP=large,
// more than the viewport) per paced frame, with the prototype DXUI_SCROLL_PROTOTYPE selected (unset: whole repaint, as today).
// DXUI_W010_PRESENTATION=hwnd|composition, DXUI_W010_ADAPTER=hardware|warp, DXUI_W010_FRAMES=<count> (default 1200).
// DXUI_W010_PLACEMENT=onscreen: the window is shown topmost, without activation, with its whole client area on a 120 Hz monitor in the
// corner of its work area farthest from the pointer (an off-screen window is displayed only while the compositor runs for another
// reason); unset, it sits off every monitor at the bottom of the z-order. The test fails with a sentence when no such place exists.
void TestScrollPrototypeTimedRun();
