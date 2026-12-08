#pragma once

// Touch and pen contacts on the WindowHost (plan W5.8; Specs/UI/UI_InputAndAccessibility.md, "Touch and pen contacts").
// Every WM_POINTER* message here is sent to the host's own window procedure (or to a host without a window), and the
// pointer details it reads come from the private pointer seam's test reader: no input is injected into the desktop.
void TestPointerContactsTouchDragMessagesAreAllHandled();
void TestPointerContactsFx9NativeTouchDragLeavesNoMessageToWindows();
void TestPointerContactsTwoContactsKeepSeparateCapture();
void TestPointerContactsPenPressureAndTiltReachTheControl();
void TestPointerContactsCanceledContactEndsAsCaptureLoss();
void TestPointerContactsTouchUnderAHoveringPenIsRejected();
void TestPointerContactsLongPressEndsAsASecondaryClickOnLift();
void TestPointerContactsOnlyTheHoverOwnersLeaveEndsHover();
void TestPointerContactsNestedLoopInASecondaryHandlerKeepsEachCapture();
void TestPointerContactsRoleIsDecidedAtEachPress();
void TestPointerContactsStaleAndReusedContactsEndProperly();
void TestPointerContactsRemovedControlIsToldAndNeverTouched();
void TestPointerContactsButtonIsDecidedAtThePress();
void TestPointerContactsMouseAndTouchAtOnce();
void TestPointerContactsControlsSeeContactCapturesOutsideAPointerEvent();
void TestPointerContactsOnANonActivatingWindow();
void TestPointerContactsTouchAndMouseRaiseTheSameAutomationEvents();
void TestPointerContactsPressThatLiftedInANestedLoopTakesNoCapture();
void TestPointerContactsSecondaryPenBarrelPressThroughAScrollPanel();
void TestPointerContactsHeldGestureRefusesTheLongPress();
void TestPointerContactsLongPressOnANonActivatingWindow();
void TestPointerContactsMouseOnAControlATouchHolds();
void TestPointerContactsScrollPanelUnderTwoPointers();
void TestPointerContactsEndedContactEndsItsHover();
void TestPointerContactsContactWithoutAPressReachesNoControl();
void TestPointerContactsMouseNeverDrivesAPrimaryContactsGesture();
void TestPointerContactsConsumedPressStaysConsumedUntilItEnds();
void TestPointerContactsSecondaryContactLiftedInANestedLoopHoldsNoSlot();
void TestPointerContactsHeldGesturesOfEveryKind();
void TestPointerContactsRefusedPenHoversAgainAfterItsLift();
void TestPointerContactsOpeningContactIsTheOneBeingDelivered();
void TestPointerContactsRefusedPenLiftedElsewhereHoversAgain();
void TestPointerContactsDeadPrimaryContactFreesTheMouse();
void TestPointerContactsContactDuringAHeldMousePressIsSecondary();
void TestPointerContactsUnhandledMousePressLeavesTheNextContactPrimary();
void TestPointerContactsDeactivationForgetsAHeldMousePress();
void TestPointerContactsOwnCaptureLossForgetsAHeldMousePress();
void TestPointerContactsMouseLeaveForgetsAHeldMousePress();
void TestPointerContactsButtonlessMoveAfterAConsumedPressStaysConsumed();
void TestPointerContactsMouseAloneAllocatesNoContactTable();
