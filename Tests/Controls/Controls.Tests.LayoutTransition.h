#pragma once
// The layout transition recorder (performance and motion plan W5.5), alone and without a window: moved, inserted and removed
// items, a retarget mid-glide, stagger, reduced motion, buffer reuse and the band rule the Tree uses. Run in the Animation
// suite. Its allocation clause (0 allocations per animated frame) runs in the Embedded suite, which owns the C++ allocation
// sink, on the Tree that uses it (TestTreeGlideGateOnFx11 in Embedded.Tests.TreeDataPaths.h).

void TestLayoutTransitionMovedItemGlidesToItsLayout();
void TestLayoutTransitionInsertedItemFadesAndScalesIn();
void TestLayoutTransitionRemovedItemBecomesAGhost();
void TestLayoutTransitionRetargetKeepsPlaceAndVelocity();
void TestLayoutTransitionStaggerDelaysLaterItems();
void TestLayoutTransitionReducedMotionLandsAtOnce();
void TestLayoutTransitionReduceKeepsOnlyTheFadeOfAnItemThatAppears();
void TestLayoutTransitionGhostKeepsItsSizeAfterReduce();
void TestLayoutTransitionBuffersAreReused();
void TestLayoutTransitionBandsMoveAndMergeContinuously();
void TestLayoutTransitionBandsSettleWithinHalfAPixel();
void TestLayoutTransitionBandsInsertAtTheEndOfARevealedRange();
void TestLayoutTransitionBandsRemoveARunThatEndsAtAnEnclosingKey();
void TestLayoutTransitionBandsReversalsAndInnerBandsStillMerge();
void TestLayoutTransitionBandsRevealFromBelowItsPlace();
