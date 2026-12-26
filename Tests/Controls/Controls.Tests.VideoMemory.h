#pragma once

// W9.2 video memory (Specs/Rendering/Rendering_Win32Host.md, "Video memory"): a minimized or hidden native host releases its
// swap chain and trims DxUi's own device stack, and its restore presents a whole frame.
void TestVideoMemoryMinimizedWindowWithinBudgetOnHardware();
void TestVideoMemoryHiddenWindowReturnsItsSurfaceOnHardware();
void TestVideoMemoryRestorePresentsAWholeFrame();
void TestVideoMemoryRestoreToAnotherSize();
void TestVideoMemoryDpiChangeWhileMinimized();
void TestVideoMemoryDeviceLossWhileMinimized();
void TestVideoMemoryRestoreFailureRetries();
void TestVideoMemoryOtherHostKeepsTheDeviceUntrimmed();
void TestVideoMemoryPopupAfterMinimizeRendersOnce();
void TestVideoMemoryWarpReportsNoVideoMemory();
void TestVideoMemoryMinimizedWithEmbeddedHostAttachedOnHardware();
void TestVideoMemoryStatedLimitsOnHardware();
void TestVideoMemoryTextureCapAndIdleTrimOnHardware();
void TestVideoMemoryReleaseStepsOnHardware();
void TestVideoMemoryRemainderOwnerOnHardware();
void TestVideoMemoryKeptBySceneOnHardware();
void TestVideoMemoryUnseenBesideShownWindowsReturnsItsChainOnHardware();
void TestVideoMemoryUnseenTransitionsReleaseAndTrimOnce();
void TestVideoMemoryShowAfterHideCost();
void TestVideoMemoryCompositionCommitFailureRetries();
void TestVideoMemoryMessageOrdersPresentWholeFrames();
void TestVideoMemoryIdleWhileUnseen();
void TestVideoMemoryHideFromPaintReleasesAfterTheFrame();
void TestVideoMemoryTeardownFromPaintWaitsForTheFrame();
void TestVideoMemoryOwedTrimGivenWhenTheLastChainCloses();
void TestVideoMemoryUnseenWindowHoldsTheFloorOnHardware();
// W10.1: a window hidden or minimized in the middle of a motion that shows a picture lands it and holds no picture.
void TestVideoMemoryUnseenWindowLandsTransitionPictures();
void TestVideoMemoryPageChangeWhileUnseenLandsAtOnce();
void TestVideoMemoryPageChangeAsTheParentIsShownAgainAnimates();
void TestVideoMemoryPageChangeOverAHeldTransitionReleasesIt();
void TestVideoMemoryUnseenWindowLandsPicturesInACollapsingExpander();
void TestVideoMemoryUnseenLandingSurvivesApplicationCode();
