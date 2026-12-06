#pragma once
// Animated assignment (performance and motion plan W5.2): AssignAnimated and AdvanceAnimated on an embedded host, and the
// animated color (premultiplied channels, the perceptual OKLab path) on the injected clock. Run in the Animation suite. The
// allocation clause on FX11 runs in the Embedded suite (Embedded.Tests.MotionValueFx11.h), which owns the C++ allocation sink.

void TestAnimatedColorPairsTakeThePerceptualPathAboveThreshold();
void TestAnimatedColorTransparentToOpaqueHasNoDarkFringe();
void TestAnimatedColorRetargetKeepsVelocityAcrossSpaces();
void TestAnimatedAssignmentNoOpMakesNoInvalidation();
void TestAnimatedAssignmentRoutesPaintEachFrameNeverLayout();
void TestAnimatedAssignmentLandsAtOnceUnderReducedMotion();
