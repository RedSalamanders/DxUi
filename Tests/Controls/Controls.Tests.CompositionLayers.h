#pragma once

// Compositor layers, slice 1 (performance and motion plan W5.9): a native host in composition presentation mode holds one
// DirectComposition layer for a PopupLayer child promoted by a test hook (src/Controls/DxUi.CompositionLayers.h). On WARP.

// Promotion makes exactly one layer of width * height * 4 bytes; the layer's record holds the child's picture and the main back
// buffer the picture without it; demotion puts the child back into the main surface.
void TestCompositionLayerPromotesAPopupChildOnWarp();
// A host in HwndSwapChain mode and an embedded host make no layers object, whatever the hook is asked.
void TestCompositionLayersNeverInHwndOrEmbeddedHosts();
// A resize, a DPI change, a simulated device loss, the unseen release and the detach leave no layers object and 0 live layers;
// after each (but the detach) the next frame paints the child in the main surface and a new promotion works.
void TestCompositionLayersReleasedOnEveryReleasePath();
// The oracle at 96, 144 and 192 DPI: the composed read with the layer equals the frame painted with layers off, exactly where
// the layer's alpha is 0 or 255 and within 1 per channel elsewhere (design kill criterion K1); a layer whose picture is wrong
// is reported.
void TestCompositionLayerComposedReadEqualsLayersOffOnWarp();
// The image the system composes with the layer (the off-screen, non-activating presented-frame capture) equals the CPU composite
// within the same bound.
void TestCompositionLayerPresentedImageEqualsCompositeOnWarp();
