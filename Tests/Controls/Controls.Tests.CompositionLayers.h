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
