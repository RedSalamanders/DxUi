#include <DxUi/Diagnostics.h>
#include <DxUi/FrameRuntime.h>
#include <cstdio>
#include <limits>
#include <memory>
#include <string_view>
#include <windows.h>

#include "Support.Tests.FailureHost.h"
#include "Support.Tests.FailureReports.h"

bool TestPublicHelpers();
bool TestFontAvailabilityInvalidation();
bool TestTsfFocusAssociationRestorationControls();
bool TestCheckedControlFactory();
bool TestControlAllocation();
bool TestListExtents();

namespace
{
int failures = 0;
void Check(bool condition, const char* message)
{
    if (! condition)
    {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}
struct Metrics
{
    unsigned calls = 0;
    uint64_t last  = 0;
};
void Record(void* context, std::wstring_view, uint64_t value) noexcept
{
    auto& metrics = *static_cast<Metrics*>(context);
    ++metrics.calls;
    metrics.last = value;
}
#if defined(__SANITIZE_ADDRESS__)
// Only the isolated --asan-probe child reaches this deliberate defect. Its parent
// requires the specific sanitizer diagnosis; a crash alone is not a passing probe.
// This test deliberately forces an observable access (ICF/timing or the isolated ASan defect).
// No volatile access provides synchronization. MSVC codegen needs the scope before the function.
// Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4746)
__declspec(noinline) int ProbeAddressSanitizer()
{
    auto allocation         = std::make_unique<char[]>(8);
    volatile char* borrowed = allocation.get();
    allocation.reset();
    return borrowed[0];
}
#pragma warning(pop)
#endif
} // namespace
int main(int argc, char** argv)
{
    DxUi::Diagnostics::paintBoundsMark.store(false); // controls laid out tiny on purpose, and pictures compared
    DxUiTestFailureReports::RouteAwayFromDialogs();
    if (const auto child = DxUiFailureTests::RunFailureChild(argc, argv); child >= 0)
        return child;
    if (argc == 2 && std::string_view(argv[1]) == "--asan-probe")
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#if defined(__SANITIZE_ADDRESS__)
        return ProbeAddressSanitizer();
#else
        std::fprintf(stderr, "AddressSanitizer instrumentation is missing.\n");
        return 2;
#endif
    }
    if (FAILED(DxUiFailureTests::ConfigureFailureEvidence()) || ! DxUiFailureTests::TestFailurePolicy() || FAILED(DxUiFailureTests::InstallFailureHost()))
        return 1;
    const auto failureHost = wil::scope_exit([] { static_cast<void>(DxUiFailureTests::UninstallFailureHost()); });
    Check(TestCheckedControlFactory(), "checked control construction and allocation policy");
    Check(TestControlAllocation(), "control object storage keeps a 16-byte prefix and exact accounting");
    Check(TestListExtents(), "list extents: queries equal a per-item reference, exact boundaries, helpers, memory and cost (W10.1)");
    Check(TestPublicHelpers(), "public consumer helpers compile, link and retain their policies");
    Check(TestFontAvailabilityInvalidation(), "font availability invalidation refreshes one factory or all factories without stale negative answers");
    Check(TestTsfFocusAssociationRestorationControls(), "TSF association restoration preserves independent focus and respects newer owners");
    DxUi::FrameClock clock;
    LARGE_INTEGER frequency{};
    Check(QueryPerformanceFrequency(&frequency) != 0, "QPC frequency available");
    Check(clock.ElapsedUs({0}, {frequency.QuadPart}) == 1'000'000, "one second converts exactly");
    Check(clock.ElapsedUs({7}, {6}) == 0, "reversed timestamps fail safely");
    Check(clock.ElapsedUs({7}, {7}) == 0, "equal timestamps have zero duration");
    Check(clock.ElapsedUs({0}, {frequency.QuadPart / 2}) <= 500'000, "fractional conversion floors");
    Check(clock.SmoothDeltaUs(90'000, {16'667, 50'000}) == 50'000, "hitch clamp");
    Check(clock.SmoothDeltaUs(90'000, {16'667, 0}) == 90'000, "zero disables clamp");
    auto stage = DxUi::FrameStage::Idle;
    {
        DxUi::FrameStageScope outer(stage, DxUi::FrameStage::Render);
        Check(stage == DxUi::FrameStage::Render, "scope enters render");
        Check(DxUi::IsRenderStageActiveForDebug(), "API revision 2 preserves render guards in every configuration");
        {
            DxUi::FrameStageScope inner(stage, DxUi::FrameStage::Layout);
            Check(stage == DxUi::FrameStage::Layout, "nested stage");
            Check(! DxUi::IsRenderStageActiveForDebug(), "nested guard");
        }
        Check(stage == DxUi::FrameStage::Render, "nested restore");
    }
    Check(stage == DxUi::FrameStage::Idle, "outer restore");
    Check(! DxUi::IsRenderStageActiveForDebug(), "guard restored");
    DxUi::MotionPolicy motion;
    Check(motion.ShouldAnimate() && motion.ResolveProgress(0.25f, 1.0f) == 0.25f, "normal motion");
    motion.reducedMotion = true;
    Check(! motion.ShouldAnimate() && motion.ResolveProgress(0.25f, 1.0f) == 1.0f, "reduced motion");
    Metrics metrics;
    DxUi::SetFrameMetricSink(&Record, &metrics);
    DxUi::EmitFrameMetric(L"fixture", 42);
    Check(metrics.calls == 1 && metrics.last == 42, "explicit diagnostics sink");
    DxUi::EmitRenderMutationBlockedForDebug();
    Check(metrics.calls == 2 && metrics.last == 1, "render mutation metric");
    DxUi::SetFrameMetricSink(nullptr, nullptr);
    DxUi::EmitFrameMetric(L"fixture", 99);
    Check(metrics.calls == 2, "reset removes borrowed sink");
    std::printf("Foundation tests: %s\n", failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
