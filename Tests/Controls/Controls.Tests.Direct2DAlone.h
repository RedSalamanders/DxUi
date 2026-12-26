#pragma once

// "Direct2D alone" (plan item W5.13, rest). Without the library: on a bare Direct2D device context the same content is drawn
// moved down by whole device pixels and compared with itself unmoved, shifted by the move, in two ways: (1) with the context's
// DPI at scale * 96 and the move in DIPs, (2) at 96 DPI under the world [s 0 0 s 0 k]. The library's tests of the paint at device scale name two small
// differences as Direct2D's own (the selected tab's border stroke where its top-right arc meets the top edge, 4 pixels by at most 2 levels at 144 DPI; the
// Checkbox's indicator corner); this test shows them without any DxUi object. Registered in the Rendering suite.
void TestDirect2DAloneDeviceDpiAgainstWorldScaleOnWarp();

// The same on the default hardware adapter; a capability skip (printed) where there is none.
void TestDirect2DAloneDeviceDpiAgainstWorldScaleOnHardware();
