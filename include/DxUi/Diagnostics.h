#pragma once
#include <atomic>
#include <cstdint>
#include <string_view>
#include <windows.h>
// Sinks and their string views are borrowed synchronously on the calling UI thread. Do not re-enter controls.
namespace DxUi::Diagnostics
{
// Counts the checked native control-object heap beside ordinary C++ allocation
// instrumentation. Synchronous, borrowed and non-reentrant, like the sinks below.
struct NativeAllocationRecord
{
    bool allocating;
    size_t requestedBytes;
    size_t reservedBytes;
};
using NativeAllocationSink                                    = void (*)(const NativeAllocationRecord&) noexcept;
inline thread_local NativeAllocationSink nativeAllocationSink = nullptr;
struct PerformanceRecord
{
    std::wstring_view name;
    std::wstring_view detail;
    uint64_t durationUs;
    uint64_t value0;
    uint64_t value1;
    HRESULT result;
};
using Sink                                          = void (*)(std::wstring_view level, std::wstring_view message) noexcept;
using PerformanceSink                               = void (*)(const PerformanceRecord&) noexcept;
inline thread_local Sink sink                       = nullptr;
inline thread_local PerformanceSink performanceSink = nullptr;
// The mark a Debug build of the library draws in the window over a control that paints outside its bounds (docs/layout.md): an
// outline and one line of text, for as long as the control does. One switch for each module: an executable and a DLL that both
// link the library each have their own, which the hosts of that module read. Any thread may set it; it is read at the start of each
// host's frame: turned off, the marks go at the host's next frame. It does not stop the text report, which goes to `sink` and the
// debugger's output. A Release build of the library draws no mark and does not read it.
inline std::atomic<bool> paintBoundsMark{true};
} // namespace DxUi::Diagnostics
