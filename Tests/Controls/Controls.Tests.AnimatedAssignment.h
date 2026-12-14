#pragma once
// Animated assignment (performance and motion plan W5.2): AssignAnimated and AdvanceAnimated on an embedded host, and the
// animated color (premultiplied channels, the perceptual OKLab path) on the injected clock. Run in the Animation suite. The
// allocation clause on FX11 and the accessibility geometry check run in the Embedded suite (Embedded.Tests.MotionValueFx11.h),
// which owns the C++ allocation sink and an accessibility client.

void TestAnimatedColorPairsTakeThePerceptualPathAboveThreshold();
void TestAnimatedColorTransparentToOpaqueHasNoDarkFringe();
void TestAnimatedColorRetargetKeepsItsSpaceAndVelocity();
void TestAnimatedColorAtRestIgnoresItsOwnTarget();
void TestAnimatedColorLoopsAndStepsAsAWhole();
void TestAnimatedColorIgnoresNonFiniteTargets();
void TestAnimatedMotionStateFoldsTheFields();
void TestAnimatedAssignmentNoOpMakesNoInvalidation();
void TestAnimatedAssignmentRoutesPaintEachFrameNeverLayout();
void TestAnimatedAssignmentLandsAtOnceUnderReducedMotion();
void TestAnimatedAssignmentLandsWhenReducedMotionTurnsOn();
void TestAnimatedAssignmentNonFiniteTarget();
void TestAnimatedAssignmentStepsTokenWaitsForItsJumps();
void TestAnimatedAssignmentSurvivesLeavingItsHost();
void TestAnimatedColorSameInstantAndPastSettleChooseTheSpaceAgain();
void TestAnimatedColorOkLabHasNoDarkFringe();
void TestAnimatedFieldsSolveNoSettleBoundPerFrame();
void TestAnimatedAssignmentStatedClassTagsItsWakes();
void TestAnimatedBrushesInOnePaintAndTheirOverflow();
void TestTransitionBrushPoolShrinksAfterRegionFrames();
void TestTransitionBrushPoolShrinksOnTheLandingFrame();
void TestNotedColorsPastTheScopeLimit();
void TestAnimatedAssignmentMovesAcrossHostsAndInsideRouting();
void TestAnimatedFloatEntersLoopsAndStepsInFlight();
void TestAnimatedAssignmentTwoStepsFieldsKeepTheEarlierJump();
void TestAnimatedAssignmentMovedToAHostBehindAsksForAFrame();
