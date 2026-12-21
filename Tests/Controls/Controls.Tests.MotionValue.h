#pragma once
// The motion core (performance and motion plan W5.1): the private MotionValue and MotionSequence on the injected clock. Run in
// the Animation suite. The allocation clause on FX11 runs in the Embedded suite (Embedded.Tests.MotionValueFx11.h), which owns
// the C++ allocation sink.

void TestMotionSpringRegimesFollowTheirClosedForms();
void TestMotionRetargetKeepsValueAndVelocityContinuous();
void TestMotionSamplesMatchAtEveryFrameRate();
void TestMotionSpringSettlesWithinItsBound();
void TestMotionTimedCurvesStepsRepeatAndReverse();
void TestMotionBezierSolverKeepsEasingCallers();
void TestMotionSequenceAndStagger();
void TestMotionValueAsksNoTickAfterSettle();
void TestMotionValueAsksNoTickUnderReducedMotion();
void TestMotionPolicyModesAndClasses();
void TestMotionValuesUnderReduceFollowTheirClass();
void TestMotionTimedRetargetLimitsCarriedVelocity();
void TestMotionTimedToSpringLimitsCarriedVelocity();
void TestMotionSpecChangeInFlightKeepsValueAndVelocity();
void TestMotionSpringSettleBoundIsTrueAndTight();
void TestMotionNonFiniteInputSnaps();
void TestMotionSameInstantRetargetsAndAlternatingTarget();
void TestMotionSameInstantChangesOfEveryKind();
void TestMotionRestartRetargetUnlandedAndSampleUnlanded();
void TestMotionSequencePlayOnMovingValue();
void TestMotionTimeAndPolicyRules();
