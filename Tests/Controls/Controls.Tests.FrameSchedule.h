#pragma once

// The frame schedule (plan item W3.1; Specs/Rendering/Rendering_Win32Host.md, "Frame schedule").
void TestFrameScheduleTicksOnlyDueRequesters();
void TestFrameScheduleLegacyRequestStillAnimatesDerivedControl();
void TestFrameScheduleHiddenHostHoldsItsSchedule();
void TestFrameScheduleDispatcherArmsOneTimerForTheEarliestDeadline();
void TestFrameScheduleFirstTickAfterIdleAddsNoPhantomFrame();
void TestFrameScheduleLifetimeFuzz();
void TestFrameScheduleNativeFx1CaretWakesInRealTime();
void TestFrameScheduleDispatcherThreadExitWithoutFailureHost();
void TestFrameScheduleHiddenHostResumesWhenVisibleAgain();
void TestFrameScheduleHiddenControlLandsWhenShown();
void TestFrameScheduleEmbeddedEmptiedScheduleRebases();
void TestFrameScheduleEmbeddedBlurInFlightEmptiesWhenTheLookLands();
void TestFrameScheduleEmbeddedTextFieldLooksInFlightAtDestroyDetachAndHide();
void TestFrameScheduleEmbeddedComboBoxLooksInFlightAtDestroyDetachHideAndDisable();
void TestFrameScheduleEmbeddedComboBoxPopupHighlightFadesFromRowToRow();
void TestFrameScheduleEmbeddedComboBoxPopupHighlightLandings();
void TestFrameScheduleRequestsBeforeAttachArmTheDispatcher();
void TestFrameScheduleWakeHonoursCancelsAndTicksOnce();
void TestFrameScheduleRefusesForeignThreadRequests();
void TestFrameScheduleClockContinuesWhenThePeriodicTimerStops();
void TestFrameScheduleLifetimeFuzzThroughDispatcher();
void TestFrameScheduleTimerRearmsAfterTheFailureHostReturns();
void TestFrameScheduleHostOutlivingItsThreadDispatcherDetachesSafely();
void TestFrameScheduleHiddenAncestorTooltipYieldsAndRestores();
// W5.3 (Specs/UI/UI_ControlsAndLayout.md, "Render effects"): the hover mark of a transform or clip change.
void TestFrameScheduleEffectHoverWakeSurvivesADestroyingCallback();
void TestFrameScheduleEffectHoverMarkOnHostsThatCannotTick();

// The child process of TestFrameScheduleDispatcherThreadExitWithoutFailureHost; -1 when the arguments name another mode.
int RunFrameScheduleThreadExitChild(int argc, wchar_t** argv);
