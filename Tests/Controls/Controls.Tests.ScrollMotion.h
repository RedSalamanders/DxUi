#pragma once
// Scrolling feel (performance and motion plan W5.7): the private scroll motion (src/Controls/DxUi.ScrollMotion.h) and the
// motion core's scrolling primitives on an injected clock. Run in the Animation suite.

void TestScrollWheelNotchesAccumulateAndRetargetWithContinuousVelocity();
void TestScrollFractionalWheelDeltasMoveByTheirSum();
void TestScrollReleaseVelocityIsTheLeastSquaresSlope();
void TestScrollFlingDecaysAndStops();
void TestScrollFlingStopsAtAnEdgeOrBounces();
void TestScrollRubberBandIsInvertibleAndReversalMovesAtOnce();
void TestScrollMotionUnderReducedMotion();
void TestScrollWheelDuringFlingContinuesFromItsMotion();
void TestScrollMotionAsksNothingAtRest();
void TestScrollWheelNotchesAccumulator();
void TestScrollWheelDuringABounceStartsWhereTheContentIsDrawn();
void TestScrollFlingOnAClockThatWentBackLandsWhereDrawn();
void TestScrollLongHeldWheelTargetsTheExactSum();
void TestScrollFeelFlingOnAClockThatWentBackLandsWhereDrawn();
void TestScrollFeelPressStopsARichTextEditorSpring();
void TestScrollFeelSubclassChainingToPanelTickStillScrolls();
// Control level (Controls.Tests.ScrollFeel.cpp).
void TestScrollFeelPanelPanCancelsTheChildPress();
void TestScrollFeelVerticalSliderKeepsItsDrag();
void TestScrollFeelPenPansAndNeitherABarrelPenNorTheMouseDoes();
void TestScrollFeelHostStampsTheContactTime();
void TestScrollFeelFlingSurvivesTheScrollerLeaving();
void TestScrollFeelEdgeFadeIsAThemeToken();
void TestScrollFeelPopupWheelLinesCarryTheirRemainder();
void TestScrollFeelPanelTakesNoCaptureAfterThePressLetGo();
void TestScrollFeelTapThatStopsAFlingReachesNoChild();
void TestScrollFeelSubclassesKeepTheirDrag();
void TestScrollFeelTextFieldSubclassKeepsAHorizontalTouchDrag();
void TestScrollFeelPanelReportsNoOverscroll();
void TestScrollFeelAnchorsFollowTheDrawnOffset();
void TestScrollFeelPanelDetachedInABounceRestsInItsRange();
void TestScrollFeelNativeTapSelectsAGridRow();
void TestScrollFeelPanelWheelSpringRunsOnTheHostsFrames();
void TestScrollFeelPanChainsToTheOuterPanelAtTheBound();
void TestScrollFeelPanAtTheBoundRubberBandsWhenNothingOuterMoves();
void TestScrollFeelScrollerLeavingMidPanEndsThePan();
void TestScrollFeelPanelHiddenInABounceRestsInItsRange();
void TestScrollFeelSetModelDropsThePendingTap();
void TestScrollFeelPanelReportsNoChangeThatChangedNothing();
void TestScrollFeelEveryMousePressStopsAMovingList();
void TestScrollFeelEveryKeyEndsAGridPan();
void TestScrollFeelUnhandledKeyLeavesAListSpringAlone();
void TestScrollFeelEndingAGestureAsksNoModel();
void TestScrollFeelWheelSpringStaysInsideARangeThatShrank();
