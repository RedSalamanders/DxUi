#pragma once
#include <windows.h>

namespace DxUi::Detail
{
// Private deterministic test seam of native frame pacing (W3.6), declared only here, never in include/DxUi: the next Present or
// Present1 a native host on the calling thread makes reports `result` instead of what the call returned (the call itself still
// happens). It lets a test give the host a success status such as DXGI_STATUS_OCCLUDED, which flip-model chains on the
// supported baseline never return. One present only; S_OK clears it.
void SetNextPresentResultForTest(HRESULT result) noexcept;
// W4.9: the next present a native host on the calling thread makes passes one dirty rectangle reaching 50 px past the buffer's
// right edge (a partial frame's first rectangle extended, or a whole frame's buffer as one rectangle), so DXGI itself fails the
// call (DXGI_ERROR_INVALID_CALL) and queues nothing: the clamped rectangles the host passes otherwise never fail that way. One
// present only.
void SetNextPresentRectOutOfBufferForTest() noexcept;
// For the next wait armed for this window, take the same fallback as a failed PostMessageW. nullptr clears the seam.
void FailNextPacedFramePostForTest(HWND hwnd) noexcept;
} // namespace DxUi::Detail
