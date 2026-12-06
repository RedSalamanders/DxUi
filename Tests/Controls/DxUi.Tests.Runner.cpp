#include "Controls.Tests.AccessibilityClientGate.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.FrameSchedule.h"
#include "Controls.Tests.HeapRetention.h"
#include "Controls.Tests.PerformanceFixtureColdStart.h"
#include "Controls.Tests.PerformanceFixtures.h"
#include "Controls.Tests.PresentationModes.h"
#include "Controls/DxUi.RichSemanticValues.h"
#include "Controls/TextClipboard.h"
#include "Support/AnimationDispatcher.h"
#include "Support/LayoutScopes.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/ScrollPrototype.Tests.Hooks.h"

#include "Support.Tests.FailureHost.h"
#include "Support.Tests.FailureReports.h"
#include "Support.Tests.ForegroundThief.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support.Tests.PerformanceCapture.h"
#include "Support.Tests.PreparedTreeSemanticFixture.h"
#include <array>
#include <optional>
#include <string>
#include <string_view>

void RunGridTests();
void RunThemeTests();
void RunControlTests();
void RunComboBoxTests();
void RunWindowHostTests();
void RunTreeTests();
void RunTextFieldTests();
void RunNativeTextInputTests();
void RunMultilineTextTests();
void RunReadOnlyTests();
void RunTooltipTests();
void RunRenderingTests();
void RunAnimationTests();
void RunAccessibilityTests();
void RunMenuTests();
void RunMenuResourceTests();
void RunMenuResourceScalingTests();
void RunMenuTextLayoutResourceTests();
void RunMenuExitLifetimeTests();
void RunNewControlTests();
void RunEditorControlTests();
void RunInteractiveLeaseTests();
void RunGalleryGenerator(const std::filesystem::path& outputPath);
void RunGalleryGeneratorPerTheme(const std::filesystem::path& outputDirectory);
void RunGalleryTileCaptures(const std::filesystem::path& outputDirectory,
                            const std::vector<UINT>& scalePercents,
                            const std::vector<std::wstring>& tileFilters,
                            const std::vector<std::wstring>& themeSlugs,
                            bool forceWarp);
[[nodiscard]] bool IsSupportedGalleryScalePercent(UINT percent) noexcept;
void RunGalleryScaleTests();
void RunButtonContrastAuditGenerator(const std::filesystem::path& outputPath);

namespace
{
// Suites that are one fixture each, with no test functions a name could select: --test cannot select within them, and the
// watchdog bounds each as one unit (the resource fixtures report every cycle with NoteDxUiTestProgress). The last two belong
// to the watchdog's self-test.
constexpr std::array<const char*, 8> kFixtureSuites{"MenuTextLayoutResources",
                                                    "MenuResourceScaling",
                                                    "MenuResources",
                                                    "Gallery",
                                                    "ButtonContrast",
                                                    "MenuExitLifetime",
                                                    "WatchdogSelfTestFixture",
                                                    "WatchdogSelfTestProgress"};

// The watchdog's self-test, reachable only through --watchdog-self-test[=test|fixture|progress], which
// Tools/tests/Test-TestWatchdog.ps1 runs with a two-second deadline: without the watchdog the first two never return.
[[nodiscard]] wil::unique_event_nothrow MakeEventNobodySets()
{
    wil::unique_event_nothrow never(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Require(static_cast<bool>(never), "the watchdog self-test creates its event");
    return never;
}

// A test that never returns, as the hung Menu test did.
void TestWatchdogSelfTestBlocksForever()
{
    const wil::unique_event_nothrow never = MakeEventNobodySets();
    static_cast<void>(WaitForSingleObject(never.get(), INFINITE));
}

void RunWatchdogSelfTest()
{
    DXUI_RUN_TEST(TestWatchdogSelfTestBlocksForever);
}

// A fixture suite that never returns. It has no named test for DXUI_RUN_TEST to arm, so the runner arms the suite.
void RunWatchdogSelfTestFixture()
{
    const wil::unique_event_nothrow never = MakeEventNobodySets();
    static_cast<void>(WaitForSingleObject(never.get(), INFINITE));
}

// A fixture whose run outlives the deadline as a whole but whose cycles do not: each waits a second on an event nobody
// sets, then reports its progress, so the deadline starts over and the run ends by itself.
void RunWatchdogSelfTestProgress()
{
    const wil::unique_event_nothrow never = MakeEventNobodySets();
    for (int cycle = 0; cycle < 4; ++cycle)
    {
        Require(WaitForSingleObject(never.get(), 1000u) == WAIT_TIMEOUT, "the watchdog self-test's event is never set");
        NoteDxUiTestProgress();
    }
}

} // namespace

bool SelectDxUiTest(const char* name)
{
    DxUiTestFilter& filter = GetDxUiTestFilter();
    if (! filter.active)
        return true;
    bool selected = false;
    for (size_t index = 0u; index < filter.names.size(); ++index)
    {
        if (filter.names[index] == name)
        {
            filter.matched[index] = true;
            selected              = true;
        }
    }
    return selected;
}

void BeginDxUiTestRun(const char* name, DxUiTestRun& run)
{
    std::cerr << "  [START] " << name << '\n' << std::flush;
    run.started        = std::chrono::steady_clock::now();
    run.layoutVerified = DxUi::Detail::ReadLayoutScopeVerificationTotals().mismatches;
}

void CheckDxUiTestRun(const char* name, const DxUiTestRun& run)
{
    if (const uint64_t mismatches = DxUi::Detail::ReadLayoutScopeVerificationTotals().mismatches - run.layoutVerified; mismatches != 0u)
    {
        std::cerr << std::format("FAILED: {}: {} layout scope verification mismatches (a pruned pass differs from a whole layout)\n", name, mismatches);
        DxUiTestFailureReports::EndRunAfterFailedCheck();
    }
    DxUiTestFailureReports::CurrentTestName().store(nullptr);
}

void EndDxUiTestRun(const char* name, const DxUiTestRun& run)
{
    std::cerr << std::format("  [DONE] {} ({:.3f} s)\n", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - run.started).count())
              << std::flush;
}

namespace
{
// What the runner's command line selects. Parsed by ParseRunnerOptions, kept on the heap (RunnerSession) for the run.
struct RunnerOptions final
{
    std::optional<std::wstring> suiteFilter;
    std::vector<std::string> testNames;
    std::optional<std::pair<DWORD, DWORD>> foregroundThiefDelayMs;
    std::optional<std::filesystem::path> perfJsonlPath;
    std::optional<std::filesystem::path> galleryOutputPath;
    std::optional<std::filesystem::path> galleryOutputDirectory;
    // Scaled tile captures (gallery.ps1 -Scale/-Tiles/-Theme/-Warp): any of these turns the per-theme sheets into tiles.
    std::vector<UINT> galleryScalePercents;
    std::vector<std::wstring> galleryTileFilters;
    std::vector<std::wstring> galleryThemeSlugs;
    bool galleryForceWarp     = false;
    bool galleryTileRequested = false;
    std::optional<std::filesystem::path> buttonAuditOutputPath;
    std::optional<std::wstring> watchdogSelfTest;
    unsigned testTimeoutSeconds = DxUi::TestSupport::kDefaultTestTimeoutSeconds;
    bool writeBaselines         = false;
    bool blockActivation        = false;
};

class TestClipboard final : public DxUi::TextClipboard
{
    std::optional<std::wstring> _text;

public:
    TestClipboard()                                = default;
    TestClipboard(const TestClipboard&)            = delete;
    TestClipboard& operator=(const TestClipboard&) = delete;
    TestClipboard(TestClipboard&&)                 = delete;
    TestClipboard& operator=(TestClipboard&&)      = delete;
    ~TestClipboard() override                      = default;

    HRESULT Read(HWND, std::wstring& text) noexcept override
    {
        const DxUi::Failure::Scope failureScope;
        text.clear();
        if (! _text)
            return S_FALSE;
        try
        {
            text = *_text;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            DxUi::Failure::FailAllocation();
        }
    }
    HRESULT Write(HWND, std::wstring_view text) noexcept override
    {
        const DxUi::Failure::Scope failureScope;
        try
        {
            _text = std::wstring(text);
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            DxUi::Failure::FailAllocation();
        }
    }
};

// Everything a suite run keeps alive from its set-up to its end, on the heap: the main thread's stack under every test holds
// only the frames of wmain, RunSuitesCommand, RunSelectedSuites and RunSuite, each a few pointers (the Debug stack-headroom test
// of EditorControls runs below them). Torn down in the order the scopes of the former single wmain ended.
struct RunnerSession final
{
    RunnerOptions options;
    TestClipboard clipboard;
    std::optional<DxUi::TestSupport::ScopedWindowActivationBlocker> activationBlocker;
    std::optional<DxUi::TestSupport::ForegroundThief> foregroundThief;
    bool performanceCaptureScope = false; // the run passed the point after which the performance capture is stopped at its end

    RunnerSession() noexcept
    {
        DxUi::testTextClipboard = &clipboard;
    }
    RunnerSession(const RunnerSession&)            = delete;
    RunnerSession& operator=(const RunnerSession&) = delete;
    RunnerSession(RunnerSession&&)                 = delete;
    RunnerSession& operator=(RunnerSession&&)      = delete;
    ~RunnerSession()
    {
        if (foregroundThief.has_value())
        {
            std::cerr << "[THIEF] foreground taken " << foregroundThief->TheftCount() << " times";
            if (! foregroundThief->OwnForegroundSeen())
                std::cerr << " (no window of this process ever held the foreground, so no takeover was exercised)";
            std::cerr << '\n' << std::flush;
        }
        foregroundThief.reset();
        activationBlocker.reset();
        if (performanceCaptureScope)
            TestPerformanceCapture::Stop();
        DxUi::testTextClipboard = nullptr;
    }
};

[[nodiscard]] bool ShouldRunSuite(const RunnerOptions& options, const char* name)
{
    if (! options.suiteFilter.has_value())
    {
        return true;
    }

    std::wstring wideName;
    while (*name != '\0')
    {
        wideName.push_back(static_cast<wchar_t>(*name));
        ++name;
    }
    return _wcsicmp(wideName.c_str(), options.suiteFilter->c_str()) == 0;
}

[[nodiscard]] bool SuiteCanActivate(const char* name) noexcept
{
    return _stricmp(name, "Menu") == 0 || _stricmp(name, "NativeTextInput") == 0 || _stricmp(name, "MenuResources") == 0 ||
           _stricmp(name, "MenuResourceScaling") == 0;
}

[[nodiscard]] bool IsFixtureSuite(const char* name) noexcept
{
    return std::any_of(kFixtureSuites.begin(), kFixtureSuites.end(), [name](const char* fixture) noexcept { return _stricmp(name, fixture) == 0; });
}

// The commands that run before the failure host is installed: -1 when the arguments are none of them, otherwise the exit code.
__declspec(noinline) int RunEarlyCommand(int argc, wchar_t** argv)
{
    if (const auto child = DxUiFailureTests::RunFailureChild(argc, argv); child >= 0)
        return child;
    if (const int subscriber = RunAccessibilityClientGateQueryChild(argc, argv); subscriber >= 0)
        return subscriber;
    // Installs and removes its own failure host: the worker thread it watches ends after the host is gone.
    if (const int threadExit = RunFrameScheduleThreadExitChild(argc, argv); threadExit >= 0)
        return threadExit;
    if (argc == 2 && std::wstring_view(argv[1]) == L"--ci-assertion-probe")
    {
        try
        {
            [[maybe_unused]] DxUi::Tests::ThreePreparedTreeModel missingSource({});
            std::fputs("CI_ASSERTION_PROBE_DISABLED: fixture precondition returned\n", stderr);
            return 0;
        }
        catch (const std::invalid_argument&)
        {
            // The real shared fixture guard must reject invalid input even with NDEBUG.
        }
        Require(false, "CI_ASSERTION_PROBE");
        std::fputs("CI_ASSERTION_PROBE_DISABLED\n", stderr);
        return 0;
    }
    // The failure-report self-test, reachable only through --failure-report-self-test, which Tools/tests/Test-TestWatchdog.ps1
    // runs: a failed runtime check must end the run with its report and exit code 3, never wait on a dialog.
    if (argc == 2 && std::wstring_view(argv[1]) == L"--failure-report-self-test")
    {
#if defined(_DEBUG)
        _ASSERTE(! L"the failure-report self-test fails this check on purpose");
        std::fputs("The failed check returned instead of ending the run.\n", stderr);
        return 1;
#else
        std::fputs("A Release build has no runtime checks to report.\n", stdout);
        return 0;
#endif
    }
    return -1;
}

// The commands that run under the failure host, before any suite: -1 when the arguments are none of them, otherwise the exit
// code.
__declspec(noinline) int RunHostedCommand(int argc, wchar_t** argv)
{
    // The failed-check self-test, reachable only through --failed-check-self-test, which Tools/tests/Test-TestWatchdog.ps1 runs: a
    // check that fails while a shown window host and a UI Automation provider are alive must end the run at once, with its message
    // and the test's name, exit code 1, and no dump or fail-fast from the static failure host's destructor.
    if (argc == 2 && std::wstring_view(argv[1]) == L"--failed-check-self-test")
    {
        AttachedHostWindow window;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
        provider.attach(DxUi::CreateWindowHostAccessibilityProvider(window.Hwnd()));
        DxUiTestFailureReports::CurrentTestName().store("FailedCheckSelfTest");
        Require(provider != nullptr, "the self-test holds a live UI Automation provider");
        Require(false, "the failed-check self-test fails this check on purpose");
        std::fputs("The failed check returned instead of ending the run.\n", stderr);
        return 0;
    }

    // W0.10: DXUI_SCROLL_PROTOTYPE=band|layer turns a scroll prototype on for the whole process (src/Support/ScrollPrototype.Tests.Hooks.h).
    if (wchar_t value[16]{}; GetEnvironmentVariableW(L"DXUI_SCROLL_PROTOTYPE", value, 16u) != 0u)
    {
        if (_wcsicmp(value, L"band") == 0)
            DxUi::Detail::SetScrollPrototypeForTest(DxUi::Detail::ScrollPrototypeForTest::Band);
        else if (_wcsicmp(value, L"layer") == 0)
            DxUi::Detail::SetScrollPrototypeForTest(DxUi::Detail::ScrollPrototypeForTest::Layer);
        else if (_wcsicmp(value, L"off") != 0)
        {
            std::wcerr << L"DXUI_SCROLL_PROTOTYPE must be band, layer or off.\n";
            return 2;
        }
    }
    // A performance fixture's WARP receipt on the window host (Tests/README.md, "Performance fixtures").
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--fixture-receipt")
        return RunWindowFixtureReceiptCommand(argc, argv);
    // One hash of a full window-host frame per fixture step: the W2.8 pixel receipt before and after a change.
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--fixture-frame-hashes")
        return RunWindowFixtureFrameHashCommand(argc, argv);
    // The window-host present pass of the hardware attribution method (performance-attribution.ps1, plan W0.7).
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--present-attribution")
        return RunWindowPresentAttributionCommand(argc, argv);
    // The presentation-mode comparison of one fixture on one adapter in both swap-chain modes (performance-presentation.ps1, W0.9).
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--presentation-modes")
        return RunPresentationModeCommand(argc, argv);
    // FX13's receipt-only cold start: fresh child processes timed to their first presented frame.
    if (const int coldStart = RunFx13ColdStartChild(argc, argv); coldStart >= 0)
        return coldStart;
    if (argc >= 2 && std::wstring_view(argv[1]) == L"--fx13-cold-start")
        return RunFx13ColdStartCommand(argc, argv);
    // W9.5: the native window clauses of heap retention, measured in fresh child processes.
    if (const int heapRetention = RunHeapRetentionCommandLine(argc, argv); heapRetention >= 0)
        return heapRetention;
    return -1;
}

// The suite run's command line: -1 when it parsed, otherwise the exit code (2) after the message.
__declspec(noinline) int ParseRunnerOptions(int argc, wchar_t** argv, RunnerOptions& options)
{
    // A whole number of at most `maximumDigits` decimal digits.
    const auto parseWholeNumber = [](std::wstring_view digits, size_t maximumDigits) -> std::optional<DWORD>
    {
        if (digits.empty() || digits.size() > maximumDigits ||
            ! std::all_of(digits.begin(), digits.end(), [](wchar_t ch) noexcept { return ch >= L'0' && ch <= L'9'; }))
            return std::nullopt;
        DWORD value = 0u;
        for (const wchar_t ch : digits)
            value = value * 10u + static_cast<DWORD>(ch - L'0');
        return value;
    };
    for (int argIndex = 1; argIndex < argc; ++argIndex)
    {
        const std::wstring_view arg                         = argv[argIndex] ? std::wstring_view(argv[argIndex]) : std::wstring_view{};
        constexpr std::wstring_view kSuitePrefix            = L"--suite=";
        constexpr std::wstring_view kTestPrefix             = L"--test=";
        constexpr std::wstring_view kTestTimeoutPrefix      = L"--test-timeout=";
        constexpr std::wstring_view kWatchdogSelfTestFlag   = L"--watchdog-self-test";
        constexpr std::wstring_view kWatchdogSelfTestPrefix = L"--watchdog-self-test=";
        constexpr std::wstring_view kForegroundThiefFlag    = L"--foreground-thief";
        constexpr std::wstring_view kForegroundThiefPrefix  = L"--foreground-thief=";
        constexpr std::wstring_view kPerfJsonlPrefix        = L"--perf-jsonl=";
        constexpr std::wstring_view kGalleryPrefix          = L"--gallery-output=";
        constexpr std::wstring_view kGalleryDirectoryPrefix = L"--gallery-output-directory=";
        constexpr std::wstring_view kButtonAuditPrefix      = L"--button-audit-output=";
        if (arg.rfind(kSuitePrefix, 0) == 0)
        {
            if (arg.size() == kSuitePrefix.size())
            {
                std::wcerr << L"Missing suite name for --suite.\n";
                return 2;
            }
            options.suiteFilter = std::wstring(arg.substr(kSuitePrefix.size()));
            continue;
        }
        if (arg.rfind(kTestPrefix, 0) == 0)
        {
            // A comma-separated list of test function names, each a C++ identifier. Repeating the option adds to the list.
            const auto isIdentifierChar = [](wchar_t ch) noexcept
            { return ch == L'_' || (ch >= L'0' && ch <= L'9') || (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z'); };
            std::wstring_view list = arg.substr(kTestPrefix.size());
            for (bool more = true; more;)
            {
                const size_t comma           = list.find(L',');
                const std::wstring_view name = list.substr(0, comma);
                if (name.empty() || ! std::all_of(name.begin(), name.end(), isIdentifierChar))
                {
                    std::wcerr << L"Expected --test=<Name>[,<Name>...] with test function names.\n";
                    return 2;
                }
                std::string narrowName;
                for (const wchar_t ch : name)
                    narrowName.push_back(static_cast<char>(ch));
                options.testNames.push_back(std::move(narrowName));
                more = comma != std::wstring_view::npos;
                if (more)
                    list.remove_prefix(comma + 1u);
            }
            continue;
        }
        if (arg.rfind(kTestTimeoutPrefix, 0) == 0)
        {
            // The seconds each test may run before the watchdog ends the run; 0 turns the watchdog off.
            const std::optional<DWORD> seconds = parseWholeNumber(arg.substr(kTestTimeoutPrefix.size()), 6u);
            if (! seconds)
            {
                std::wcerr << L"Expected --test-timeout=<seconds> with a whole number of seconds (0 turns the watchdog off).\n";
                return 2;
            }
            options.testTimeoutSeconds = seconds.value();
            continue;
        }
        if (arg == kWatchdogSelfTestFlag || arg.rfind(kWatchdogSelfTestPrefix, 0) == 0)
        {
            // Hidden: one test (or fixture suite) that never returns, for Tools/tests/Test-TestWatchdog.ps1 to prove the
            // watchdog ends it. It is in no suite and no run reaches it without this switch.
            const std::wstring_view mode = arg == kWatchdogSelfTestFlag ? std::wstring_view(L"test") : arg.substr(kWatchdogSelfTestPrefix.size());
            if (mode != L"test" && mode != L"fixture" && mode != L"progress")
            {
                std::wcerr << L"Expected --watchdog-self-test[=test|fixture|progress].\n";
                return 2;
            }
            options.watchdogSelfTest = std::wstring(mode);
            continue;
        }
        if (arg == kForegroundThiefFlag || arg.rfind(kForegroundThiefPrefix, 0) == 0)
        {
            // The delay range in milliseconds between a window of this process becoming the foreground window and the thief
            // taking the foreground; the bare flag reproduces the 30-95 ms of the desktop application that did so.
            options.foregroundThiefDelayMs = std::pair<DWORD, DWORD>{30u, 95u};
            if (arg != kForegroundThiefFlag)
            {
                const std::wstring_view range    = arg.substr(kForegroundThiefPrefix.size());
                const size_t comma               = range.find(L',');
                const std::optional<DWORD> first = parseWholeNumber(range.substr(0, comma), 5u);
                const std::optional<DWORD> last  = comma == std::wstring_view::npos ? std::nullopt : parseWholeNumber(range.substr(comma + 1u), 5u);
                if (! first || ! last || first.value() > last.value())
                {
                    std::wcerr << L"Expected --foreground-thief[=<minMs>,<maxMs>] with minMs <= maxMs.\n";
                    return 2;
                }
                options.foregroundThiefDelayMs = std::pair<DWORD, DWORD>{first.value(), last.value()};
            }
            continue;
        }
        if (arg == L"--write-baselines")
        {
            options.writeBaselines = true;
            continue;
        }
        if (arg == L"--no-activate")
        {
            options.blockActivation = true;
            continue;
        }
        if (arg.rfind(kPerfJsonlPrefix, 0) == 0)
        {
            if (arg.size() == kPerfJsonlPrefix.size())
            {
                std::wcerr << L"Missing perf JSONL path for --perf-jsonl.\n";
                return 2;
            }
            options.perfJsonlPath = std::filesystem::path(arg.substr(kPerfJsonlPrefix.size()));
            continue;
        }
        if (arg.rfind(kGalleryPrefix, 0) == 0)
        {
            if (arg.size() == kGalleryPrefix.size())
            {
                std::wcerr << L"Missing output path for --gallery-output.\n";
                return 2;
            }
            options.galleryOutputPath = std::filesystem::path(arg.substr(kGalleryPrefix.size()));
            continue;
        }
        if (arg.rfind(kGalleryDirectoryPrefix, 0) == 0)
        {
            if (arg.size() == kGalleryDirectoryPrefix.size())
            {
                std::wcerr << L"Missing output directory for --gallery-output-directory.\n";
                return 2;
            }
            options.galleryOutputDirectory = std::filesystem::path(arg.substr(kGalleryDirectoryPrefix.size()));
            continue;
        }
        constexpr std::wstring_view kGalleryScalePrefix  = L"--gallery-scale=";
        constexpr std::wstring_view kGalleryTilesPrefix  = L"--gallery-tiles=";
        constexpr std::wstring_view kGalleryThemesPrefix = L"--gallery-themes=";
        // A comma-separated list of non-empty entries; repeating the option adds to the list.
        const auto splitList = [](std::wstring_view list, std::vector<std::wstring>& entries) -> bool
        {
            for (bool more = true; more;)
            {
                const size_t comma = list.find(L',');
                if (comma == 0u || list.empty())
                    return false;
                entries.emplace_back(list.substr(0, comma));
                more = comma != std::wstring_view::npos;
                if (more)
                    list.remove_prefix(comma + 1u);
            }
            return true;
        };
        if (arg.rfind(kGalleryScalePrefix, 0) == 0)
        {
            std::vector<std::wstring> entries;
            bool valid = splitList(arg.substr(kGalleryScalePrefix.size()), entries);
            for (const std::wstring& entry : entries)
            {
                const std::optional<DWORD> percent = parseWholeNumber(entry, 3u);
                valid                              = valid && percent.has_value() && IsSupportedGalleryScalePercent(percent.value());
                if (valid)
                    options.galleryScalePercents.push_back(percent.value());
            }
            if (! valid)
            {
                std::wcerr << L"Expected --gallery-scale=<percent>[,<percent>...] with percents from 100 to 300 in steps of 25.\n";
                return 2;
            }
            options.galleryTileRequested = true;
            continue;
        }
        if (arg.rfind(kGalleryTilesPrefix, 0) == 0)
        {
            if (! splitList(arg.substr(kGalleryTilesPrefix.size()), options.galleryTileFilters))
            {
                std::wcerr << L"Expected --gallery-tiles=<tile>[,<tile>...] naming controls, captions or tile file names.\n";
                return 2;
            }
            options.galleryTileRequested = true;
            continue;
        }
        if (arg.rfind(kGalleryThemesPrefix, 0) == 0)
        {
            if (! splitList(arg.substr(kGalleryThemesPrefix.size()), options.galleryThemeSlugs))
            {
                std::wcerr << L"Expected --gallery-themes=<theme>[,<theme>...] with light, dark, rainbow-light, rainbow-dark or high-contrast.\n";
                return 2;
            }
            options.galleryTileRequested = true;
            continue;
        }
        if (arg == L"--gallery-warp")
        {
            options.galleryForceWarp     = true;
            options.galleryTileRequested = true;
            continue;
        }
        if (arg.rfind(kButtonAuditPrefix, 0) == 0)
        {
            if (arg.size() == kButtonAuditPrefix.size())
            {
                std::wcerr << L"Missing output path for --button-audit-output.\n";
                return 2;
            }
            options.buttonAuditOutputPath = std::filesystem::path(arg.substr(kButtonAuditPrefix.size()));
            continue;
        }
        if (! arg.empty() && arg[0] == L'-')
        {
            std::wcerr << L"Unknown argument: " << arg << L'\n';
            return 2;
        }
        if (! arg.empty())
        {
            options.suiteFilter = std::wstring(arg);
            continue;
        }
    }
    return -1;
}

// After parsing: baselines, the test filter, the performance capture, the combinations a run refuses, the activation guard, the
// foreground thief and the watchdog. -1 when the run goes on, otherwise the exit code (2) after the message.
__declspec(noinline) int StartRunnerSession(RunnerSession& session)
{
    const RunnerOptions& options = session.options;
    SetDxUiWriteBaselines(options.writeBaselines);
    if (! options.testNames.empty())
    {
        SetDxUiTestFilter(options.testNames);
    }
    if (options.perfJsonlPath.has_value())
    {
#if defined(NDEBUG)
        constexpr std::wstring_view kBuildFlavor = L"Release";
#else
        constexpr std::wstring_view kBuildFlavor = L"Debug";
#endif
        TestPerformanceCapture::Start(options.perfJsonlPath.value(), L"DxUiTests", kBuildFlavor);
    }
    session.performanceCaptureScope = true;

    // These suites are one fixture each, with no test functions a name could select.
    if (! options.testNames.empty() && options.suiteFilter.has_value())
    {
        for (const char* fixtureSuite : kFixtureSuites)
        {
            if (ShouldRunSuite(options, fixtureSuite))
            {
                std::wcerr << L"--test cannot select tests within the " << *options.suiteFilter << L" suite: it has no individually named tests.\n";
                return 2;
            }
        }
    }
    if (options.watchdogSelfTest.has_value() && (options.suiteFilter.has_value() || ! options.testNames.empty()))
    {
        std::wcerr << L"--watchdog-self-test cannot combine with --suite or --test.\n";
        return 2;
    }
    if (options.galleryTileRequested &&
        (! options.suiteFilter.has_value() || ! ShouldRunSuite(options, "Gallery") || ! options.galleryOutputDirectory.has_value()))
    {
        std::wcerr << L"--gallery-scale, --gallery-tiles, --gallery-themes and --gallery-warp need --suite=Gallery and --gallery-output-directory.\n";
        return 2;
    }

    const bool selectedSuiteCanActivate =
        options.suiteFilter.has_value() &&
        (_wcsicmp(options.suiteFilter->c_str(), L"Menu") == 0 || _wcsicmp(options.suiteFilter->c_str(), L"NativeTextInput") == 0 ||
         _wcsicmp(options.suiteFilter->c_str(), L"MenuResources") == 0 || _wcsicmp(options.suiteFilter->c_str(), L"MenuResourceScaling") == 0);
    if (options.blockActivation && (! options.suiteFilter.has_value() || selectedSuiteCanActivate))
    {
        std::wcerr << L"--no-activate cannot run a DxUi suite whose contract requires real focus.\n";
        return 2;
    }

    if (options.blockActivation && options.foregroundThiefDelayMs.has_value())
    {
        // The thief takes the foreground itself, which --no-activate promises no run does.
        std::wcerr << L"--foreground-thief cannot combine with --no-activate.\n";
        return 2;
    }

    session.activationBlocker.emplace();
    if (options.blockActivation && ! session.activationBlocker->Start())
    {
        std::wcerr << L"Failed to install the DxUi no-activation guard.\n";
        return 2;
    }

    if (options.foregroundThiefDelayMs.has_value())
    {
        session.foregroundThief.emplace(options.foregroundThiefDelayMs->first, options.foregroundThiefDelayMs->second);
    }

    // Every test runs under the watchdog's deadline, and so does a fixture suite, which has no named tests to arm it (see
    // Tests/Support/Support.Tests.TestWatchdog.h). The line says what a run allows, so a log shows the deadline that ended it.
    DxUi::TestSupport::TestWatchdog::Instance().SetTimeout(std::chrono::seconds(options.testTimeoutSeconds));
    if (options.testTimeoutSeconds != 0u)
        std::cerr << "[WATCHDOG] each test may run " << options.testTimeoutSeconds << " s; a test that outlives it ends the run with exit code "
                  << DxUi::TestSupport::kTestTimeoutExitCode << '\n'
                  << std::flush;
    else
        std::cerr << "[WATCHDOG] off (--test-timeout=0)\n" << std::flush;
    return -1;
}

// One suite's bookkeeping around its tests, on the heap (see RunnerSession).
struct SuiteRun final
{
    SuiteRun()                           = default;
    SuiteRun(const SuiteRun&)            = delete;
    SuiteRun& operator=(const SuiteRun&) = delete;
    SuiteRun(SuiteRun&&)                 = delete;
    SuiteRun& operator=(SuiteRun&&)      = delete;
    ~SuiteRun()                          = default;

    std::chrono::steady_clock::time_point started{};
    std::optional<DxUi::TestSupport::ScopedTestDeadline> fixtureDeadline;
    std::array<uint64_t, 3> placesBefore{}; // W9.5: draws with no ink on screen, by place (kept, the control's, nowhere)
#if DXUI_ENABLE_DIAGNOSTICS && defined(_DEBUG)
    uint64_t verifiedBefore   = 0u;
    uint64_t mismatchesBefore = 0u;
    FrameVerifier::Totals framesBefore{};
    std::optional<FrameVerifier::Scope> frameVerifier;
    DxUi::Detail::LayoutScopeVerificationTotals layoutsBefore{};
    DxUi::RichText::Detail::SemanticPairingTotals pairingsBefore{};
#endif
};

__declspec(noinline) std::unique_ptr<SuiteRun> BeginSuite(const char* name)
{
    SetDxUiTestWindowsCanActivate(SuiteCanActivate(name));
    std::cerr << "[START] " << name << '\n' << std::flush;
    auto run     = std::make_unique<SuiteRun>();
    run->started = std::chrono::steady_clock::now();
    DxUi::Detail::GetTextLayoutPlaceTotalsForTest(run->placesBefore[0], run->placesBefore[1], run->placesBefore[2]);
#if DXUI_ENABLE_DIAGNOSTICS && defined(_DEBUG)
    // W8.2: in Debug every incremental UI Automation publication of every suite is checked against a whole build.
    DxUi::DebugGetAccessibilityIncrementalVerificationTotalsForTest(run->verifiedBefore, run->mismatchesBefore);
    DxUi::DebugSetAccessibilityIncrementalVerificationForTest(true);
    // W4.10: every embedded preparation that paints a region or culls is checked against a whole repaint (DXUI_FRAME_VERIFY).
    run->framesBefore = FrameVerifier::Read();
    run->frameVerifier.emplace();
    // W6.3: with DXUI_LAYOUT_VERIFY=1, every pruned preparation pass is compared with a whole layout.
    run->layoutsBefore = DxUi::Detail::ReadLayoutScopeVerificationTotals();
    // W7.1: every incremental semantic publication checks its pairing of shared blocks; a failure fails the test under way.
    run->pairingsBefore = DxUi::RichText::Detail::ReadSemanticPairingTotals();
    static_cast<void>(DxUi::RichText::Detail::SetSemanticPairingObserverForTest([](std::uint64_t failed) noexcept
    {
        std::cerr << "[W7.1-VERIFY] a shared semantic block does not pair with the new syntax (" << failed << " failures)\n" << std::flush;
        DxUiTestFailureReports::EndRunAfterFailedCheck();
    }));
#endif
    if (IsFixtureSuite(name))
        run->fixtureDeadline.emplace(name);
    return run;
}

__declspec(noinline) void EndSuite(const char* name, SuiteRun& run)
{
    run.fixtureDeadline.reset();
    std::array<uint64_t, 3> places{};
    DxUi::Detail::GetTextLayoutPlaceTotalsForTest(places[0], places[1], places[2]);
    std::cerr << std::format("[W9.5-PLACE] {}: draws with no ink on screen: place kept {}, placed by its control {}, placed nowhere {}\n",
                             name,
                             places[0] - run.placesBefore[0],
                             places[1] - run.placesBefore[1],
                             places[2] - run.placesBefore[2]);
#if DXUI_ENABLE_DIAGNOSTICS && defined(_DEBUG)
    run.frameVerifier.reset();
    const FrameVerifier::Totals framesAfter = FrameVerifier::Read();
    std::cerr << "[W4.10-VERIFY] " << name << ": verified " << (framesAfter.verified - run.framesBefore.verified) << ", mismatches "
              << (framesAfter.mismatches - run.framesBefore.mismatches) << '\n'
              << std::flush;
    FrameVerifier::PrintRegionFrameFigures(name, run.framesBefore, framesAfter); // W4.9
    Require(framesAfter.mismatches == run.framesBefore.mismatches,
            "W4.10: every region or culled frame equals the same scene painted whole with regions and culling off");
    Require(framesAfter.transients == run.framesBefore.transients,
            "W4.9: no frame differs from the same scene painted whole, not even by a difference gone after one repaint");
    if (DxUi::Detail::LayoutScopeVerificationEnabled())
    {
        const DxUi::Detail::LayoutScopeVerificationTotals layoutsAfter = DxUi::Detail::ReadLayoutScopeVerificationTotals();
        std::cerr << "[W6.3-VERIFY] " << name << ": verified " << (layoutsAfter.verified - run.layoutsBefore.verified) << ", mismatches "
                  << (layoutsAfter.mismatches - run.layoutsBefore.mismatches) << ", not verified " << (layoutsAfter.notVerified - run.layoutsBefore.notVerified)
                  << ", excluded owners " << (layoutsAfter.excludedOwners - run.layoutsBefore.excludedOwners) << '\n'
                  << std::flush;
        Require(layoutsAfter.mismatches == run.layoutsBefore.mismatches, "W6.3: every pruned preparation pass equals a whole layout");
    }
    const auto pairingsAfter = DxUi::RichText::Detail::ReadSemanticPairingTotals();
    std::cerr << "[W7.1-VERIFY] " << name << ": shared-block pairings checked " << (pairingsAfter.checked - run.pairingsBefore.checked) << ", failed "
              << (pairingsAfter.failed - run.pairingsBefore.failed) << '\n'
              << std::flush;
    Require(pairingsAfter.failed == run.pairingsBefore.failed, "W7.1: every shared semantic block pairs with the new syntax");
    DxUi::DebugSetAccessibilityIncrementalVerificationForTest(false);
    uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
    DxUi::DebugGetAccessibilityIncrementalVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
    std::cerr << "[W8.2-VERIFY] " << name << ": verified " << (verifiedAfter - run.verifiedBefore) << ", mismatches "
              << (mismatchesAfter - run.mismatchesBefore) << '\n'
              << std::flush;
    if (mismatchesAfter != run.mismatchesBefore)
        std::wcerr << L"[W8.2-VERIFY] first difference from a whole build: " << DxUi::DebugGetAccessibilityFirstProgramMismatchForTest() << L'\n';
    Require(mismatchesAfter == run.mismatchesBefore, "every incremental publication equals a whole build of the same tree");
#endif
    DxUi::Ui::AnimationDispatcher::GetInstance().Shutdown();
    std::cerr << std::format("[DONE] {} ({:.3f} s)\n", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - run.started).count())
              << std::flush;
}

// Its frame stays under the suite's tests: one pointer beside the callable.
template <typename Suite> void RunSuite(const char* name, Suite&& suite)
{
    const std::unique_ptr<SuiteRun> run = BeginSuite(name);
    suite();
    EndSuite(name, *run);
}

// The two generator suites, with their output paths in frames of their own.
__declspec(noinline) void RunGallerySuite(RunnerOptions& options)
{
    const std::filesystem::path outputPath = options.galleryOutputPath.value_or(GetDxUiTestArtifactPath(L"DxUiControlGallery.png"));
    RunSuite("Gallery",
             [&]
    {
        if (options.galleryTileRequested)
        {
            if (options.galleryScalePercents.empty())
                options.galleryScalePercents.push_back(100u);
            RunGalleryTileCaptures(options.galleryOutputDirectory.value(),
                                   options.galleryScalePercents,
                                   options.galleryTileFilters,
                                   options.galleryThemeSlugs,
                                   options.galleryForceWarp);
        }
        else if (options.galleryOutputDirectory.has_value())
        {
            RunGalleryGeneratorPerTheme(options.galleryOutputDirectory.value());
        }
        else
        {
            RunGalleryGenerator(outputPath);
        }
    });
}

__declspec(noinline) void RunButtonContrastSuite(const RunnerOptions& options)
{
    const std::filesystem::path outputPath = options.buttonAuditOutputPath.value_or(GetDxUiTestArtifactPath(L"DxUiButtonContrast.png"));
    RunSuite("ButtonContrast", [&] { RunButtonContrastAuditGenerator(outputPath); });
}

__declspec(noinline) int FinishSelectedSuites(const RunnerOptions& options, bool ranAnySuite);

__declspec(noinline) int RunSelectedSuites(RunnerSession& session)
{
    RunnerOptions& options = session.options;
    if (options.watchdogSelfTest.has_value())
    {
        // Two of the three never return, so with the watchdog on the run ends inside them; returning from either is the failure.
        if (options.watchdogSelfTest.value() == L"progress")
        {
            RunSuite("WatchdogSelfTestProgress", RunWatchdogSelfTestProgress);
            std::cout << "The watchdog self-test ended by itself.\n";
            return 0;
        }
        if (options.watchdogSelfTest.value() == L"fixture")
            RunSuite("WatchdogSelfTestFixture", RunWatchdogSelfTestFixture);
        else
            RunSuite("WatchdogSelfTest", RunWatchdogSelfTest);
        std::cerr << "FAILED: the watchdog self-test returned, so nothing ended it.\n";
        return 1;
    }

    const auto shouldRunSuite = [&options](const char* name) { return ShouldRunSuite(options, name); };
    bool ranAnySuite          = false;
    if (options.suiteFilter.has_value() && shouldRunSuite("MenuTextLayoutResources"))
    {
        RunSuite("MenuTextLayoutResources", RunMenuTextLayoutResourceTests);
        ranAnySuite = true;
    }
    if (options.suiteFilter.has_value() && shouldRunSuite("MenuResourceScaling"))
    {
        RunSuite("MenuResourceScaling", RunMenuResourceScalingTests);
        ranAnySuite = true;
    }
    if (options.suiteFilter.has_value() && shouldRunSuite("MenuResources"))
    {
        RunSuite("MenuResources", RunMenuResourceTests);
        ranAnySuite = true;
    }
    if (options.suiteFilter.has_value() && shouldRunSuite("Gallery"))
    {
        RunGallerySuite(options);
        ranAnySuite = true;
    }
    if (options.suiteFilter.has_value() && shouldRunSuite("ButtonContrast"))
    {
        RunButtonContrastSuite(options);
        ranAnySuite = true;
    }
    if (options.suiteFilter.has_value() && shouldRunSuite("MenuExitLifetime"))
    {
        RunSuite("MenuExitLifetime", RunMenuExitLifetimeTests);
        return 1; // This probe succeeds only through the explicit CRT-exit path.
    }
    if (shouldRunSuite("Grid"))
    {
        RunSuite("Grid", RunGridTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Theme"))
    {
        RunSuite("Theme", RunThemeTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Control"))
    {
        RunSuite("Control", RunControlTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Menu"))
    {
        RunSuite("Menu", RunMenuTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("NewControls"))
    {
        RunSuite("NewControls", RunNewControlTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("EditorControls"))
    {
        RunSuite("EditorControls", RunEditorControlTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("TextField"))
    {
        RunSuite("TextField", RunTextFieldTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("NativeTextInput"))
    {
        RunSuite("NativeTextInput", RunNativeTextInputTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("ComboBox"))
    {
        RunSuite("ComboBox", RunComboBoxTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("WindowHost"))
    {
        RunSuite("WindowHost", RunWindowHostTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Tree"))
    {
        RunSuite("Tree", RunTreeTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("MultilineText"))
    {
        RunSuite("MultilineText", RunMultilineTextTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("ReadOnly"))
    {
        RunSuite("ReadOnly", RunReadOnlyTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Tooltip"))
    {
        RunSuite("Tooltip", RunTooltipTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Rendering"))
    {
        RunSuite("Rendering",
                 []
        {
            RunRenderingTests();
            RunGalleryScaleTests();
        });
        ranAnySuite = true;
    }
    if (shouldRunSuite("Animation"))
    {
        RunSuite("Animation", RunAnimationTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("Accessibility"))
    {
        RunSuite("Accessibility", RunAccessibilityTests);
        ranAnySuite = true;
    }
    if (shouldRunSuite("InteractiveLease"))
    {
        RunSuite("InteractiveLease", RunInteractiveLeaseTests);
        ranAnySuite = true;
    }

    return FinishSelectedSuites(options, ranAnySuite);
}

// The run's end: an unknown suite or test name, a failure deferred past fixture cleanup, or success.
__declspec(noinline) int FinishSelectedSuites(const RunnerOptions& options, bool ranAnySuite)
{
    if (! ranAnySuite)
    {
        std::wcerr << L"Unknown suite filter: " << options.suiteFilter.value_or(L"<empty>") << L'\n';
        return 2;
    }
    if (const std::vector<std::string> unknownTests = UnmatchedDxUiTestNames(); ! unknownTests.empty())
    {
        // A name no selected suite registers would otherwise pass with nothing run.
        std::cerr << "Unknown test name for the selected suites:";
        for (const std::string& name : unknownTests)
            std::cerr << ' ' << name;
        std::cerr << "\nNames are exact, case-sensitive test function names.\n";
        return 2;
    }

    if (DeferredDxUiTestFailure().load(std::memory_order_relaxed))
    {
        std::cerr << "DxUi tests failed after fixture cleanup.\n";
        return 1;
    }
    std::cout << "All DxUi tests passed.\n";
    return 0;
}

// The suite run: its session lives on the heap, so this frame holds one pointer while the suites run.
__declspec(noinline) int RunSuitesCommand(int argc, wchar_t** argv)
{
    const auto session = std::make_unique<RunnerSession>();
    if (const int parsed = ParseRunnerOptions(argc, argv, session->options); parsed >= 0)
        return parsed;
    if (const int started = StartRunnerSession(*session); started >= 0)
        return started;
    return RunSelectedSuites(*session);
}
} // namespace

// The main thread runs every test, so every byte of this frame and of the frames above (RunSuitesCommand and what it calls) is
// taken from each test's stack headroom; the commands and the suite run live in functions of their own.
int wmain(int argc, wchar_t** argv)
{
    // W9.5: process entry for the heap retention child, before any DxUi call of the runner.
    CaptureHeapRetentionProcessEntry();
    DxUiTestFailureReports::RouteAwayFromDialogs();
    // Tests drive their windows with UpdateWindow and SendMessage and seldom run a message loop. After five seconds
    // without one, Windows would mark such a window hung and ghost it, after which its invalidations leave no update
    // region: a slow (ASan) run then failed paint assertions at whichever step crossed that wall-clock line. No test
    // here wants the shell's stand-in for a hung window.
    DisableProcessWindowsGhosting();
    int exitCode = RunEarlyCommand(argc, argv);
    if (exitCode >= 0)
        return exitCode;

    if (FAILED(DxUiFailureTests::ConfigureFailureEvidence()) || FAILED(DxUiFailureTests::InstallFailureHost()))
        return 1;
    const auto failureHost = wil::scope_exit([]() noexcept
    {
        const HRESULT result = DxUiFailureTests::UninstallFailureHost();
        if (FAILED(result))
            DxUi::Failure::FailContract(result);
    });
    exitCode               = RunHostedCommand(argc, argv);
    if (exitCode >= 0)
        return exitCode;
    return RunSuitesCommand(argc, argv);
}
