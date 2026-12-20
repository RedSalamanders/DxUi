#pragma once
// W10.2 Borrowed scheduler (plan item W10.2; Specs/Core/Core_PerformanceAndResources.md, "Borrowed scheduler"), on the
// embedded host with a test scheduler that the test drives: it holds every item it accepts, executes the held ones on its
// own worker thread and completes them on the owner thread, in an order the test chooses. The owner thread begins every
// request and runs its first slice exactly as without a scheduler (the developer's decision of 6 December 2026); only what that
// slice leaves is handed to the scheduler. The documents of the small scenes are long enough that their parse needs several
// slices, so each scene really hands work over (every test checks that it did).
//   - FX8 gate: the scheduled run and a cooperative run in lockstep, each step settled, their surfaces compared pixel for pixel
//     (the W0.5 surface read): 0 differences; on the owner thread no Markdown parse step and no semantic build step after the
//     first slice of a request (at most one of each per step: rich.markdownAdvances, rich.semanticAdvances), and no more whole
//     repaints, invalidations or undeclared UI Automation invalidations than cooperative preparation (a completion asks for a
//     turn as a cooperative continuation does); the library creates no thread and submits no thread-pool work (every thread
//     and thread-pool entry of the executable and of the C++ runtime counted through their import tables, and every thread
//     start recorded). The fixture's application decodes its images in its own work item: 0 decodes on the owner thread is a
//     property of that fixture, checked as such, not of the library, which never decodes;
//   - an item that executes on the worker while the owner thread prepares, edits and cancels (held between two steps by a
//     test seam, never by time): the owner does no parse work meanwhile, the cancellation stops the item at its next step, and
//     the view ends as cooperative preparation;
//   - an edit while an item is held, executed or running, and two edits in a row: the stale result is never published, and the
//     edit begins a new request whose first slice runs on the owner (one parse step) before anything is submitted; a
//     one-character edit made in the middle of a request submits nothing;
//   - a completion delivered during the host's walk is not swallowed; an item left to finish alone releases its object on
//     the owner thread; the scheduler replaced by another while items are away; an editor moved to another host while its
//     item is away; a scheduler whose destructor completes its items inline; heading demotion while an item is away and
//     after the scheduler was replaced while it ran; a collapsed section across an adoption after a partial change;
//   - teardown with an item held, executed or running: its later Execute and Complete touch nothing freed, and it is freed;
//   - a scheduler that runs items inside Submit, one that never runs them, one that drops them, one that refuses them, one whose
//     Submit edits or destroys the editor, and one whose Submit replaces the scheduler;
//   - three editors with items outstanding at once, completed in every order: each run equals the cooperative one;
//   - PrepareInteraction while content waits or is pending keeps text input and asks for no preparation; SetWorkScheduler in
//     the Source view; a gesture captured over a waiting editor is cancelled; SetWorkScheduler off the owner thread is refused;
//     a disclosure state never attaches to another block after a running item's parser is replaced;
//   - the scheduler round trips of a one-character edit and of a 100,000-character paste.
// Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.PerformanceFixtures.h; uses its Check and Hr.
#include "Controls/DxUi.RichPreparationJobs.h"
#include "Embedded.Tests.AccessibilityBuildCost.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support.Tests.EmbeddedClock.h"
#include "Support/WorkCounters.h"

#include <DxUi/Embedded.h>
#include <DxUi/RichSemanticDocument.h>

#include <intrin.h>
#include <process.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <format>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <numeric>
#include <random>
#include <string>
#include <thread>
#include <vector>

// Every thread start in the process while recording: a TLS callback of this executable runs on each new thread before its
// start routine, and keeps the thread id and its Win32 start address.
namespace BorrowedSchedulerThreads
{
inline constexpr size_t kCapacity = 4096u;
inline std::atomic<bool> recording{false};
inline std::atomic<size_t> started{0u};
inline std::array<std::atomic<DWORD>, kCapacity> ids{};
inline std::array<std::atomic<uintptr_t>, kCapacity> entries{};
using QueryInformationThread                            = LONG(NTAPI*)(HANDLE thread, ULONG informationClass, PVOID information, ULONG length, PULONG returned);
inline QueryInformationThread queryInformationThread    = nullptr;
inline constexpr ULONG kThreadQuerySetWin32StartAddress = 9u;

inline void NTAPI OnThread(PVOID, DWORD reason, PVOID) noexcept
{
    if (reason != DLL_THREAD_ATTACH || ! recording.load(std::memory_order_acquire))
        return;
    const size_t index = started.fetch_add(1u, std::memory_order_acq_rel);
    if (index >= kCapacity)
        return;
    uintptr_t entry = 0u;
    if (queryInformationThread)
        static_cast<void>(queryInformationThread(GetCurrentThread(), kThreadQuerySetWin32StartAddress, &entry, sizeof(entry), nullptr));
    ids[index].store(GetCurrentThreadId(), std::memory_order_release);
    entries[index].store(entry, std::memory_order_release);
}
} // namespace BorrowedSchedulerThreads
// The process TLS directory (the C runtime's), and this callback in its callback array; BeginThreadRecording reads both, so the
// linker keeps them.
extern "C" const IMAGE_TLS_DIRECTORY _tls_used;
#pragma const_seg(push)
#pragma const_seg(".CRT$XLW")
extern "C" const PIMAGE_TLS_CALLBACK dxuiBorrowedSchedulerThreadStart = &BorrowedSchedulerThreads::OnThread;
#pragma const_seg(pop)

// Every call the library could make to start a thread or hand work to the system thread pool, counted while armed. DxUi is a
// static library linked into this executable, so its calls go through the executable's import table; the C++ runtime's own
// thread and pool use (std::async, the concurrency runtime) goes through msvcp140's and concrt140's. Those import slots are
// pointed at counting wrappers while the gate runs. System modules (Direct3D, WARP, DirectWrite, COM) keep their own tables:
// their threads are not the library's.
namespace BorrowedSchedulerImports
{
inline std::atomic<bool> counting{false};
inline std::atomic<size_t> calls{0u};

inline decltype(&::CreateThread) originalCreateThread                               = nullptr;
inline decltype(&::_beginthreadex) original_beginthreadex                           = nullptr;
inline decltype(&::_beginthread) original_beginthread                               = nullptr;
inline decltype(&::QueueUserWorkItem) originalQueueUserWorkItem                     = nullptr;
inline decltype(&::TrySubmitThreadpoolCallback) originalTrySubmitThreadpoolCallback = nullptr;
inline decltype(&::CreateThreadpoolWork) originalCreateThreadpoolWork               = nullptr;
inline decltype(&::CreateThreadpoolTimer) originalCreateThreadpoolTimer             = nullptr;
inline decltype(&::CreateThreadpoolWait) originalCreateThreadpoolWait               = nullptr;
inline decltype(&::CreateTimerQueueTimer) originalCreateTimerQueueTimer             = nullptr;
inline decltype(&::RegisterWaitForSingleObject) originalRegisterWaitForSingleObject = nullptr;
inline void Count() noexcept
{
    if (counting.load(std::memory_order_acquire))
        calls.fetch_add(1u, std::memory_order_acq_rel);
}
inline HANDLE WINAPI CountingCreateThread(LPSECURITY_ATTRIBUTES a, SIZE_T b, LPTHREAD_START_ROUTINE c, LPVOID d, DWORD e, LPDWORD f)
{
    Count();
    return originalCreateThread(a, b, c, d, e, f);
}
inline uintptr_t __cdecl Counting_beginthreadex(void* a, unsigned b, _beginthreadex_proc_type c, void* d, unsigned e, unsigned* f)
{
    Count();
    return original_beginthreadex(a, b, c, d, e, f);
}
inline uintptr_t __cdecl Counting_beginthread(_beginthread_proc_type a, unsigned b, void* c)
{
    Count();
    return original_beginthread(a, b, c);
}
inline BOOL WINAPI CountingQueueUserWorkItem(LPTHREAD_START_ROUTINE a, PVOID b, ULONG c)
{
    Count();
    return originalQueueUserWorkItem(a, b, c);
}
inline BOOL WINAPI CountingTrySubmitThreadpoolCallback(PTP_SIMPLE_CALLBACK a, PVOID b, PTP_CALLBACK_ENVIRON c)
{
    Count();
    return originalTrySubmitThreadpoolCallback(a, b, c);
}
inline PTP_WORK WINAPI CountingCreateThreadpoolWork(PTP_WORK_CALLBACK a, PVOID b, PTP_CALLBACK_ENVIRON c)
{
    Count();
    return originalCreateThreadpoolWork(a, b, c);
}
inline PTP_TIMER WINAPI CountingCreateThreadpoolTimer(PTP_TIMER_CALLBACK a, PVOID b, PTP_CALLBACK_ENVIRON c)
{
    Count();
    return originalCreateThreadpoolTimer(a, b, c);
}
inline PTP_WAIT WINAPI CountingCreateThreadpoolWait(PTP_WAIT_CALLBACK a, PVOID b, PTP_CALLBACK_ENVIRON c)
{
    Count();
    return originalCreateThreadpoolWait(a, b, c);
}
inline BOOL WINAPI CountingCreateTimerQueueTimer(PHANDLE a, HANDLE b, WAITORTIMERCALLBACK c, PVOID d, DWORD e, DWORD f, ULONG g)
{
    Count();
    return originalCreateTimerQueueTimer(a, b, c, d, e, f, g);
}
inline BOOL WINAPI CountingRegisterWaitForSingleObject(PHANDLE a, HANDLE b, WAITORTIMERCALLBACK c, PVOID d, ULONG e, ULONG f)
{
    Count();
    return originalRegisterWaitForSingleObject(a, b, c, d, e, f);
}

struct Hook
{
    const char* name;
    void* replacement;
    void** original;
};
inline const std::array kHooks{
    Hook{"CreateThread", reinterpret_cast<void*>(&CountingCreateThread), reinterpret_cast<void**>(&originalCreateThread)},
    Hook{"_beginthreadex", reinterpret_cast<void*>(&Counting_beginthreadex), reinterpret_cast<void**>(&original_beginthreadex)},
    Hook{"_beginthread", reinterpret_cast<void*>(&Counting_beginthread), reinterpret_cast<void**>(&original_beginthread)},
    Hook{"QueueUserWorkItem", reinterpret_cast<void*>(&CountingQueueUserWorkItem), reinterpret_cast<void**>(&originalQueueUserWorkItem)},
    Hook{"TrySubmitThreadpoolCallback",
         reinterpret_cast<void*>(&CountingTrySubmitThreadpoolCallback),
         reinterpret_cast<void**>(&originalTrySubmitThreadpoolCallback)},
    Hook{"CreateThreadpoolWork", reinterpret_cast<void*>(&CountingCreateThreadpoolWork), reinterpret_cast<void**>(&originalCreateThreadpoolWork)},
    Hook{"CreateThreadpoolTimer", reinterpret_cast<void*>(&CountingCreateThreadpoolTimer), reinterpret_cast<void**>(&originalCreateThreadpoolTimer)},
    Hook{"CreateThreadpoolWait", reinterpret_cast<void*>(&CountingCreateThreadpoolWait), reinterpret_cast<void**>(&originalCreateThreadpoolWait)},
    Hook{"CreateTimerQueueTimer", reinterpret_cast<void*>(&CountingCreateTimerQueueTimer), reinterpret_cast<void**>(&originalCreateTimerQueueTimer)},
    Hook{"RegisterWaitForSingleObject",
         reinterpret_cast<void*>(&CountingRegisterWaitForSingleObject),
         reinterpret_cast<void**>(&originalRegisterWaitForSingleObject)},
};

// Patches the import slots of the executable and the C++ runtime for as long as it lives, and counts while armed.
class Counter final
{
public:
    Counter()
    {
        Patch(GetModuleHandleW(nullptr));
        for (const wchar_t* runtime : {L"msvcp140.dll",
                                       L"msvcp140d.dll",
                                       L"msvcp140_1.dll",
                                       L"msvcp140_1d.dll",
                                       L"msvcp140_2.dll",
                                       L"msvcp140_2d.dll",
                                       L"concrt140.dll",
                                       L"concrt140d.dll"})
            if (const HMODULE module = GetModuleHandleW(runtime))
                Patch(module);
        Check(! _slots.empty(), "the thread import counter found the executable's thread and thread-pool imports");
        calls.store(0u, std::memory_order_release);
        counting.store(true, std::memory_order_release);
    }
    ~Counter()
    {
        counting.store(false, std::memory_order_release);
        for (const Slot& slot : _slots)
            Write(slot.address, slot.original);
    }
    Counter(const Counter&)            = delete;
    Counter& operator=(const Counter&) = delete;
    [[nodiscard]] size_t Calls() const noexcept
    {
        return calls.load(std::memory_order_acquire);
    }
    // Proves the counter sees a call the library would make: one thread-pool submission from this executable's code.
    void SelfTest()
    {
        const size_t before = Calls();
        Check(::TrySubmitThreadpoolCallback(&SelfTestCallback, nullptr, nullptr) != FALSE,
              "the thread import counter's self-test submits one thread-pool callback");
        Check(Calls() == before + 1u, "the thread import counter counts a thread-pool submission made by code linked into this executable");
        calls.store(before, std::memory_order_release);
    }

private:
    static void CALLBACK SelfTestCallback(PTP_CALLBACK_INSTANCE, PVOID) noexcept
    {
    }
    struct Slot
    {
        void** address;
        void* original;
    };
    static void Write(void** address, void* value) noexcept
    {
        DWORD protection = 0u;
        if (VirtualProtect(address, sizeof(void*), PAGE_READWRITE, &protection))
        {
            *address      = value;
            DWORD ignored = 0u;
            static_cast<void>(VirtualProtect(address, sizeof(void*), protection, &ignored));
        }
    }
    void Patch(HMODULE module)
    {
        auto* const base = reinterpret_cast<BYTE*>(module);
        const auto* dos  = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt   = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        const auto& dir  = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (! dir.VirtualAddress)
            return;
        for (auto* import = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); import->Name; ++import)
        {
            if (! import->OriginalFirstThunk)
                continue;
            auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + import->OriginalFirstThunk);
            auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(base + import->FirstThunk);
            for (; names->u1.AddressOfData; ++names, ++slots)
            {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                    continue;
                const auto* byName = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
                const char* name   = reinterpret_cast<const char*>(byName->Name);
                for (const Hook& hook : kHooks)
                    if (std::strcmp(name, hook.name) == 0)
                    {
                        auto** const address = reinterpret_cast<void**>(&slots->u1.Function);
                        if (! *hook.original)
                            *hook.original = *address;
                        _slots.push_back({address, *address});
                        Write(address, hook.replacement);
                    }
            }
        }
    }
    std::vector<Slot> _slots;
};
} // namespace BorrowedSchedulerImports

namespace BorrowedSchedulerTests
{
// A thread the test owns: it runs posted calls one at a time, in the multithreaded COM apartment (WIC decodes there).
class Worker final
{
public:
    Worker()
    {
        _thread = std::thread([this] { Loop(); });
        _id     = GetThreadId(_thread.native_handle());
    }
    ~Worker()
    {
        {
            const std::lock_guard lock(_mutex);
            _stop = true;
        }
        _wake.notify_all();
        _thread.join();
    }
    Worker(const Worker&)            = delete;
    Worker& operator=(const Worker&) = delete;
    [[nodiscard]] DWORD Id() const noexcept
    {
        return _id;
    }
    // Starts `call` on the worker; Wait returns once it has finished.
    void Post(std::function<void()> call)
    {
        {
            const std::lock_guard lock(_mutex);
            Check(! _call, "the test worker runs one call at a time");
            _call = std::move(call);
        }
        _wake.notify_all();
    }
    void Wait()
    {
        std::unique_lock lock(_mutex);
        _wake.wait(lock, [&] { return ! _call; });
    }
    void Run(std::function<void()> call)
    {
        Post(std::move(call));
        Wait();
    }

private:
    void Loop()
    {
        const HRESULT apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (;;)
        {
            std::unique_lock lock(_mutex);
            _wake.wait(lock, [&] { return _stop || _call; });
            if (! _call)
                break;
            std::function<void()> call = _call;
            lock.unlock();
            call();
            lock.lock();
            _call = nullptr;
            lock.unlock();
            _wake.notify_all();
        }
        if (SUCCEEDED(apartment))
            CoUninitialize();
    }
    std::mutex _mutex;
    std::condition_variable _wake;
    std::function<void()> _call;
    bool _stop = false;
    std::thread _thread;
    DWORD _id = 0u;
};

// The library's step seam: while holding, an executing item stops after each step until the test releases it. The test waits
// for the step count it needs (a condition, never a time).
class StepGate final : public DxUi::RichText::Detail::PreparationStepObserver
{
public:
    StepGate() noexcept
    {
        DxUi::RichText::Detail::preparationStepObserverForTest.store(this, std::memory_order_release);
    }
    ~StepGate()
    {
        Release();
        DxUi::RichText::Detail::preparationStepObserverForTest.store(nullptr, std::memory_order_release);
    }
    StepGate(const StepGate&)            = delete;
    StepGate& operator=(const StepGate&) = delete;
    void StepTaken(const DxUi::WorkItem&) noexcept override
    {
        std::unique_lock lock(_mutex);
        ++_steps;
        if (_steps == _holdAt)
            _holding = true;
        _changed.notify_all();
        _changed.wait(lock, [&] { return ! _holding; });
    }
    void Hold()
    {
        const std::lock_guard lock(_mutex);
        _holding = true;
    }
    // Holds the item that takes step `step` (counted from this gate's creation) after that step, until Release.
    void HoldAt(size_t step)
    {
        const std::lock_guard lock(_mutex);
        _holdAt = step;
    }
    void Release()
    {
        {
            const std::lock_guard lock(_mutex);
            _holding = false;
        }
        _changed.notify_all();
    }
    void WaitForSteps(size_t steps)
    {
        std::unique_lock lock(_mutex);
        _changed.wait(lock, [&] { return _steps >= steps; });
    }
    [[nodiscard]] size_t Steps()
    {
        const std::lock_guard lock(_mutex);
        return _steps;
    }

private:
    std::mutex _mutex;
    std::condition_variable _changed;
    size_t _steps  = 0u;
    size_t _holdAt = 0u; // 0: no step is held by number
    bool _holding  = false;
};

// The work an item did on the worker thread, from the worker's thread-local counters.
struct WorkerWork
{
    uint64_t markdownAdvances = 0u, semanticAdvances = 0u, markdownUnits = 0u, elementsBuilt = 0u, imageDecodes = 0u;
    void Add(const DxUi::Detail::WorkCounters& work) noexcept
    {
        markdownAdvances += work.rich.markdownAdvances;
        semanticAdvances += work.rich.semanticAdvances;
        markdownUnits += work.rich.markdownBlockUnitsScanned + work.rich.markdownLexicalUnitsScanned + work.rich.markdownInlineUnitsScanned;
        elementsBuilt += work.rich.elementsBuilt;
        imageDecodes += work.rich.imageDecodes;
    }
};

enum class Mode : uint8_t
{
    Deferred,    // holds every item until the test runs it
    Synchronous, // Execute and Complete inside Submit, on the owner thread
    Refusing,    // Submit fails
};
enum class Order : uint8_t
{
    Fifo,
    Lifo,
    Seeded,
};

class TestScheduler final : public DxUi::IWorkScheduler
{
public:
    explicit TestScheduler(Mode mode, Worker* worker = nullptr) noexcept : _mode(mode), _worker(worker)
    {
    }
    TestScheduler(const TestScheduler&)            = delete;
    TestScheduler(TestScheduler&&)                 = delete;
    TestScheduler& operator=(const TestScheduler&) = delete;
    TestScheduler& operator=(TestScheduler&&)      = delete;
    HRESULT Submit(std::shared_ptr<DxUi::WorkItem> item) noexcept override
    try
    {
        ++submitted;
        submittedItems.push_back(item);
        if (onSubmit)
        {
            // Application code inside Submit: it may edit, destroy or replace, and reset onSubmit; the copy keeps the running
            // closure alive.
            const std::function<void()> call = onSubmit;
            call();
        }
        switch (_mode)
        {
            case Mode::Refusing: return E_FAIL;
            case Mode::Synchronous:
                item->Execute();
                item->Complete();
                return S_OK;
            case Mode::Deferred: _held.push_back(std::move(item)); return S_OK;
        }
        return E_UNEXPECTED;
    }
    catch (const std::bad_alloc&)
    {
        return E_OUTOFMEMORY;
    }
    [[nodiscard]] size_t Held() const noexcept
    {
        return _held.size();
    }
    // Takes the held items, in `order`.
    [[nodiscard]] std::vector<std::shared_ptr<DxUi::WorkItem>> Take(Order order)
    {
        std::vector<std::shared_ptr<DxUi::WorkItem>> items(_held.begin(), _held.end());
        _held.clear();
        if (order == Order::Lifo)
            std::ranges::reverse(items);
        else if (order == Order::Seeded)
            std::ranges::shuffle(items, _random);
        return items;
    }
    // Executes `item` on the worker, the owner thread waiting, and adds what it did there. (The tests in which the two threads
    // run at the same time use Start instead.)
    void Execute(const std::shared_ptr<DxUi::WorkItem>& item)
    {
        if (! _worker)
        {
            item->Execute(); // a scheduler without a worker executes on the calling thread
            return;
        }
        Start(item);
        _worker->Wait();
    }
    // Starts `item` on the worker and returns at once; the worker adds what it did when it ends (Worker::Wait).
    void Start(const std::shared_ptr<DxUi::WorkItem>& item)
    {
        _worker->Post([this, item]
        {
            const DxUi::Detail::WorkCounterScope scope;
            item->Execute();
            const std::lock_guard lock(_mutex);
            worker.Add(scope.Delta());
        });
    }
    // Executes every held item on the worker, then completes each here, in `order`; `between` runs after each completion.
    // Returns the items run: one round trip through the scheduler for all of them.
    size_t RunAll(Order order, const std::function<void()>& between = {})
    {
        const auto items = Take(order);
        for (const auto& item : items)
            Execute(item);
        for (const auto& item : items)
        {
            item->Complete();
            ++completed;
            if (between)
                between();
        }
        return items.size();
    }
    // Completes every held item without running it (a dropping scheduler).
    void DropAll()
    {
        for (const auto& item : Take(Order::Fifo))
        {
            item->Complete();
            ++completed;
        }
    }
    void Seed(uint32_t seed) noexcept
    {
        _random.seed(seed);
    }
    [[nodiscard]] bool AllSubmittedFreed() const noexcept
    {
        return std::ranges::all_of(submittedItems, [](const auto& item) { return item.expired(); });
    }

    size_t submitted = 0u, completed = 0u;
    std::vector<std::weak_ptr<DxUi::WorkItem>> submittedItems;
    WorkerWork worker;
    std::function<void()> onSubmit;

private:
    Mode _mode;
    Worker* _worker;
    std::deque<std::shared_ptr<DxUi::WorkItem>> _held;
    std::mt19937 _random{0x57A1'0002u};
    std::mutex _mutex;
};

// Threads started while recording, from the executable or a C runtime module, other than the test's own workers.
struct ThreadReport
{
    size_t started = 0u, ownWorkers = 0u, library = 0u, system = 0u;
    std::vector<std::wstring> libraryModules;
};
inline void BeginThreadRecording()
{
    if (! BorrowedSchedulerThreads::queryInformationThread)
        if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
            BorrowedSchedulerThreads::queryInformationThread =
                reinterpret_cast<BorrowedSchedulerThreads::QueryInformationThread>(reinterpret_cast<void*>(GetProcAddress(ntdll, "NtQueryInformationThread")));
    Check(BorrowedSchedulerThreads::queryInformationThread != nullptr, "the thread recorder reads thread start addresses");
    // Keep the linker reference to the callback slot with one explicit load, independent of MSVC's /volatile mode (C4746).
    static_assert(sizeof(dxuiBorrowedSchedulerThreadStart) == sizeof(__int64));
    const auto callback = __iso_volatile_load64(reinterpret_cast<const volatile __int64*>(&dxuiBorrowedSchedulerThreadStart));
    Check(_tls_used.AddressOfCallBacks != 0u && callback != 0, "the thread recorder's callback is registered");
    BorrowedSchedulerThreads::started.store(0u, std::memory_order_release);
    BorrowedSchedulerThreads::recording.store(true, std::memory_order_release);
}
inline ThreadReport EndThreadRecording(std::span<const DWORD> workers)
{
    BorrowedSchedulerThreads::recording.store(false, std::memory_order_release);
    ThreadReport report;
    report.started = std::min(BorrowedSchedulerThreads::started.load(std::memory_order_acquire), BorrowedSchedulerThreads::kCapacity);
    Check(BorrowedSchedulerThreads::started.load() <= BorrowedSchedulerThreads::kCapacity, "the thread recorder kept every thread start");
    const HMODULE executable = GetModuleHandleW(nullptr);
    for (size_t index = 0u; index < report.started; ++index)
    {
        const DWORD id    = BorrowedSchedulerThreads::ids[index].load(std::memory_order_acquire);
        const auto entry  = BorrowedSchedulerThreads::entries[index].load(std::memory_order_acquire);
        HMODULE module    = nullptr;
        wchar_t path[512] = {};
        if (entry && GetModuleHandleExW(
                         GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(entry), &module))
            static_cast<void>(GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path))));
        std::wstring name(path);
        name = name.substr(name.find_last_of(L"\\/") == std::wstring::npos ? 0u : name.find_last_of(L"\\/") + 1u);
        std::ranges::transform(name, name.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        const bool runtime = name.starts_with(L"ucrtbase") || name.starts_with(L"vcruntime") || name.starts_with(L"msvcp");
        if (std::ranges::find(workers, id) != workers.end())
            ++report.ownWorkers;
        else if (module == executable || runtime || ! entry)
        {
            ++report.library;
            report.libraryModules.push_back(name.empty() ? L"(unknown start)" : name);
        }
        else
            ++report.system;
    }
    return report;
}

[[nodiscard]] inline uint64_t DifferingPixels(const DxUi::WindowHostBitmapCapture& a, const DxUi::WindowHostBitmapCapture& b)
{
    if (a.widthPx != b.widthPx || a.heightPx != b.heightPx || a.bgraPixels.size() != b.bgraPixels.size())
        return std::max<uint64_t>(1u, uint64_t(a.widthPx) * a.heightPx);
    uint64_t differing = 0u;
    for (size_t at = 0u; at + 4u <= a.bgraPixels.size(); at += 4u)
        differing += std::memcmp(a.bgraPixels.data() + at, b.bgraPixels.data() + at, 4u) != 0 ? 1u : 0u;
    return differing;
}
[[nodiscard]] inline DxUi::WindowHostBitmapCapture Surface(DxUi::EmbeddedHost& view)
{
    DxUi::WindowHostBitmapCapture capture;
    Hr(view.DebugReadSurfaceForTest(capture), "borrowed scheduler surface read");
    return capture;
}

inline constexpr std::array<std::wstring_view, 3u> kParagraphs{
    L"# First\n\nA paragraph with **strong** and *emphasis*, `code` and a [link](https://example.com).\n\n- one\n- two\n- three\n\n",
    L"| A | B |\n| --- | --- |\n| 1 | 2 |\n| 3 | 4 |\n\nAfter the table, $x^2 + y^2$ inline.\n\n",
    L"> A quote\n> over two lines\n\n```cpp\nint main() { return 0; }\n```\n\nThe end.\n\n",
};
// A document whose parse needs several slices: one of the paragraphs above, repeated.
inline std::wstring LongDocument(size_t index, size_t repeats = 160u)
{
    std::wstring text;
    for (size_t repeat = 0u; repeat < repeats; ++repeat)
        text += kParagraphs[index % kParagraphs.size()];
    return text;
}

// ---- The FX8 gate ---------------------------------------------------------------------------------------------------------

inline constexpr size_t kMaximumTurns = 1u << 20u;

struct Fx8Lockstep
{
    size_t steps = 0u, differingSteps = 0u, slicedSteps = 0u, stepsOverOneParseStep = 0u, stepsOverOneBuildStep = 0u;
    uint64_t differingPixels = 0u, items = 0u, roundTrips = 0u;
    uint64_t ownerParseSteps = 0u, ownerBuildSteps = 0u, ownerParseBegins = 0u, ownerUnits = 0u, ownerElements = 0u, ownerDecodes = 0u;
    uint64_t cooperativeParseSteps = 0u, cooperativeBuildSteps = 0u, cooperativeUnits = 0u, cooperativeElements = 0u, cooperativeDecodes = 0u;
    uint64_t scheduledWhole = 0u, cooperativeWhole = 0u, scheduledInvalidations = 0u, cooperativeInvalidations = 0u;
    uint64_t scheduledUndeclared = 0u, cooperativeUndeclared = 0u;
    size_t importCalls = 0u;
    WorkerWork worker;
    ThreadReport threads;
};

inline Fx8Lockstep RunFx8Lockstep(const PerformanceFixtures::Variant& variant, Order order, bool frameBetweenCompletions)
{
    using namespace PerformanceFixtures;
    const auto& definition = Fx8::kDefinition;
    Fx8Lockstep result;
    GraphicsFixture cooperativeGpu, scheduledGpu;
    cooperativeGpu.width = scheduledGpu.width = variant.width;
    cooperativeGpu.height = scheduledGpu.height = variant.height;
    Hr(cooperativeGpu.Create(true), "FX8 cooperative device");
    Hr(scheduledGpu.Create(true), "FX8 scheduled device");
    Worker worker;
    const auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    scheduler->Seed(0x57A1'0000u + static_cast<uint32_t>(variant.width));
    {
        EmbeddedInstance cooperative, scheduled;
        cooperative.Instantiate(definition);
        scheduled.Instantiate(definition);
        static_cast<Fx8::Scene&>(scheduled.GetScenario()).UseWorkScheduler(scheduler);
        Hr(cooperative.Create(cooperativeGpu.device.get(), variant), "FX8 cooperative build");
        Hr(scheduled.Create(scheduledGpu.device.get(), variant), "FX8 scheduled build");
        BorrowedSchedulerImports::Counter imports;
        imports.SelfTest();
        BeginThreadRecording();
        const auto units = [](const DxUi::Detail::WorkCounters& work)
        { return work.rich.markdownBlockUnitsScanned + work.rich.markdownLexicalUnitsScanned + work.rich.markdownInlineUnitsScanned; };
        // One request on each view, each settled: `change` makes it (nothing for the first build). Each is one request: the
        // owner takes its first slice, at most one parse step and one build step.
        const auto measure = [&](std::string_view phaseName, size_t step, const std::function<void(EmbeddedInstance&)>& change)
        {
            DxUi::Detail::WorkCounters coop{}, owner{};
            {
                const DxUi::Detail::WorkCounterScope scope;
                change(cooperative);
                HRESULT framed = cooperative.Frame(cooperativeGpu);
                for (size_t turn = 1u; SUCCEEDED(framed) && cooperative.View().NeedsPreparation(); ++turn)
                {
                    Check(turn < kMaximumTurns, "a cooperative FX8 step settles");
                    framed = cooperative.Frame(cooperativeGpu);
                }
                Hr(framed, "FX8 cooperative frame");
                coop = scope.Delta();
            }
            {
                // Only the owner thread's counters: the items execute on the worker, whose counters are its own.
                const DxUi::Detail::WorkCounterScope scope;
                change(scheduled);
                HRESULT framed = scheduled.Frame(scheduledGpu);
                for (size_t turn = 1u; SUCCEEDED(framed); ++turn)
                {
                    Check(turn < kMaximumTurns, "a scheduled FX8 step settles");
                    if (scheduler->Held() != 0u)
                    {
                        const std::function<void()> frame = [&] { framed = scheduled.Frame(scheduledGpu); };
                        static_cast<void>(scheduler->RunAll(order, frameBetweenCompletions ? frame : std::function<void()>{}));
                        ++result.roundTrips;
                        Hr(framed, "FX8 scheduled frame between completions");
                    }
                    else if (! scheduled.View().NeedsPreparation())
                        break;
                    framed = scheduled.Frame(scheduledGpu);
                }
                Hr(framed, "FX8 scheduled frame");
                owner = scope.Delta();
            }
            result.items += owner.rich.scheduledWorkItems;
            result.ownerParseSteps += owner.rich.markdownAdvances;
            result.ownerBuildSteps += owner.rich.semanticAdvances;
            result.ownerParseBegins += owner.rich.markdownParses;
            result.ownerUnits += units(owner);
            result.ownerElements += owner.rich.elementsBuilt;
            result.ownerDecodes += owner.rich.imageDecodes;
            result.cooperativeParseSteps += coop.rich.markdownAdvances;
            result.cooperativeBuildSteps += coop.rich.semanticAdvances;
            result.cooperativeUnits += units(coop);
            result.cooperativeElements += coop.rich.elementsBuilt;
            result.cooperativeDecodes += coop.rich.imageDecodes;
            result.scheduledWhole += owner.frame.paintRegionFull;
            result.cooperativeWhole += coop.frame.paintRegionFull;
            result.scheduledInvalidations += owner.frame.invalidations;
            result.cooperativeInvalidations += coop.frame.invalidations;
            result.scheduledUndeclared += owner.accessibility.undeclaredInvalidations;
            result.cooperativeUndeclared += coop.accessibility.undeclaredInvalidations;
            result.stepsOverOneParseStep += owner.rich.markdownAdvances > 1u ? 1u : 0u;
            result.stepsOverOneBuildStep += owner.rich.semanticAdvances > 1u ? 1u : 0u;
            result.slicedSteps += coop.rich.markdownAdvances + coop.rich.semanticAdvances > 2u ? 1u : 0u;
            const uint64_t differing = DifferingPixels(Surface(cooperative.View()), Surface(scheduled.View()));
            ++result.steps;
            result.differingPixels += differing;
            result.differingSteps += differing != 0u ? 1u : 0u;
            if (differing != 0u && result.differingSteps <= 3u)
                std::cout << "  FX8 " << variant.name << " phase " << phaseName << " step " << step << ": " << differing << " pixels differ\n";
            if ((owner.rich.markdownAdvances > 1u || owner.rich.semanticAdvances > 1u) && result.stepsOverOneParseStep + result.stepsOverOneBuildStep <= 3u)
                std::cout << "  FX8 " << variant.name << " phase " << phaseName << " step " << step << ": " << owner.rich.markdownAdvances << " parse and "
                          << owner.rich.semanticAdvances << " build steps on the owner\n";
        };
        // The first build, which needs more than a first slice. Then one UI Automation client on each view, published once:
        // from then on an invalidation that declares nothing counts as undeclared on both.
        measure("build", 0u, [](EmbeddedInstance&) {});
        AccessibilityBuildCost::Client cooperativeClient(cooperative.View(), 0x57A1'0001u, variant.width, variant.height);
        AccessibilityBuildCost::Client scheduledClient(scheduled.View(), 0x57A1'0002u, variant.width, variant.height);
        static_cast<void>(cooperativeClient.Publish());
        static_cast<void>(scheduledClient.Publish());
        for (size_t phase = 0u; phase < definition.phases.size(); ++phase)
            for (size_t step = 0u; step < definition.phases[phase].steps; ++step)
                measure(definition.phases[phase].name, step, [&](EmbeddedInstance& instance) { instance.Step(phase, step); });
        // A paste at the top that needs more than a first slice again, now with the clients attached: its completions' wakes
        // are measured against UI Automation's undeclared invalidations too.
        measure("paste",
                0u,
                [&](EmbeddedInstance& instance)
        {
            auto& editor = static_cast<Fx8::Scene&>(instance.GetScenario()).Editor();
            editor.SetSelection({0u, 0u});
            Check(editor.ReplaceSelection(LongDocument(0u, 80u)), "the FX8 paste is accepted");
        });
        result.importCalls = imports.Calls();
        // Both views are destroyed here, with every item completed.
        Check(scheduler->Held() == 0u, "the scheduled FX8 run ends with no item held");
    }
    const std::array workers{worker.Id()};
    result.threads = EndThreadRecording(workers);
    result.worker  = scheduler->worker;
    Check(scheduler->AllSubmittedFreed(), "every FX8 work item is freed once its view is gone");
    return result;
}

inline void TestFx8ScheduledMatchesCooperative()
{
    struct Run
    {
        std::string_view variant;
        Order order;
        bool frameBetween;
    };
    // The rendered semantic view (parse and build in items) and the Source view (the parse runs in the visual preparation).
    constexpr std::array runs{Run{"default", Order::Seeded, true}, Run{"source", Order::Lifo, false}};
    for (const Run& run : runs)
    {
        const auto variant = std::ranges::find(PerformanceFixtures::Fx8::kVariants, run.variant, &PerformanceFixtures::Variant::name);
        Check(variant != PerformanceFixtures::Fx8::kVariants.end(), "FX8 holds the variant the borrowed scheduler gate runs");
        const Fx8Lockstep result = RunFx8Lockstep(*variant, run.order, run.frameBetween);
        std::cout << "  W10.2 FX8 " << run.variant << ": " << result.steps << " steps (" << result.slicedSteps << " needing more than one cooperative slice), "
                  << result.differingPixels << " differing pixels in " << result.differingSteps << " steps; " << result.items << " work items in "
                  << result.roundTrips << " round trips; owner thread: " << result.ownerParseBegins << " parse begins, " << result.ownerParseSteps
                  << " parse steps, " << result.ownerBuildSteps << " build steps, " << result.ownerUnits << " parse units, " << result.ownerElements
                  << " semantic elements, " << result.ownerDecodes << " fixture decodes; worker: " << result.worker.markdownAdvances << " parse steps, "
                  << result.worker.semanticAdvances << " build steps, " << result.worker.markdownUnits << " parse units, " << result.worker.elementsBuilt
                  << " semantic elements, " << result.worker.imageDecodes << " fixture decodes; cooperative owner: " << result.cooperativeParseSteps
                  << " parse steps, " << result.cooperativeBuildSteps << " build steps, " << result.cooperativeUnits << " parse units, "
                  << result.cooperativeElements << " semantic elements, " << result.cooperativeDecodes << " decodes; whole repaints " << result.scheduledWhole
                  << " (cooperative " << result.cooperativeWhole << "), invalidations " << result.scheduledInvalidations << " ("
                  << result.cooperativeInvalidations << "), undeclared " << result.scheduledUndeclared << " (" << result.cooperativeUndeclared
                  << "); thread and pool calls of the executable and the C++ runtime: " << result.importCalls << "; threads started: " << result.threads.started
                  << " (" << result.threads.ownWorkers << " test worker, " << result.threads.system << " system, " << result.threads.library
                  << " from the executable or a C runtime)\n";
        for (const std::wstring& module : result.threads.libraryModules)
            std::wcout << L"    thread started in " << module << L'\n';
        Check(result.differingPixels == 0u, "W10.2: FX8 with a borrowed scheduler paints every step exactly as cooperative preparation does");
        Check(result.stepsOverOneParseStep == 0u && result.worker.markdownAdvances != 0u,
              "W10.2: FX8 with a borrowed scheduler runs no Markdown parse step on the owner thread after the first slice of a request");
        if (run.variant == "default")
            Check(result.stepsOverOneBuildStep == 0u && result.worker.semanticAdvances != 0u && result.worker.elementsBuilt != 0u,
                  "W10.2: FX8 with a borrowed scheduler runs no semantic build step on the owner thread after the first slice of a request");
        Check(result.items != 0u && result.slicedSteps != 0u, "W10.2: FX8 with a borrowed scheduler hands the work left after a first slice to the scheduler");
        Check(result.scheduledWhole <= result.cooperativeWhole && result.scheduledInvalidations <= result.cooperativeInvalidations &&
                  result.scheduledUndeclared <= result.cooperativeUndeclared,
              "W10.2: a completion asks for a turn as a cooperative continuation does: no whole repaint, invalidation or undeclared UI Automation "
              "invalidation beyond cooperative preparation's");
        Check(result.ownerDecodes == 0u && result.worker.imageDecodes != 0u,
              "W10.2 (fixture): the FX8 application decodes its images in its own work item, off the owner thread");
        Check(result.importCalls == 0u, "W10.2: the library creates no thread and submits no thread-pool work (executable and C++ runtime imports)");
        Check(result.threads.library == 0u, "W10.2: no thread but the test's worker starts in the executable or a C runtime");
    }
}

// ---- Small scenes ----------------------------------------------------------------------------------------------------------

inline constexpr UINT kSceneWidth = 480u, kSceneHeight = 360u;
class EditorScene final
{
public:
    EditorScene(size_t editors, std::shared_ptr<DxUi::IWorkScheduler> scheduler, bool source = false, std::vector<std::wstring> documents = {})
    {
        Hr(_gpu.Create(true), "borrowed scheduler scene device");
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(_gpu.device.get(), graphics), "borrowed scheduler scene pool");
        Hr(view.Attach(std::move(graphics), StoppedTestClock(DxUi::EmbeddedCallbacks{this, &Wake, nullptr})), "borrowed scheduler scene attach");
        auto theme          = DxUi::MakeDefaultThemePalette(true);
        theme.reducedMotion = true;
        view.Controls().SetTheme(theme);
        view.Controls().SetWorkScheduler(std::move(scheduler));
        auto stack       = std::make_unique<DxUi::Panel>();
        const float band = static_cast<float>(kSceneHeight) / static_cast<float>(std::max<size_t>(editors, 1u));
        for (size_t index = 0u; index < editors; ++index)
        {
            auto* editor = stack->AddChild<DxUi::RichTextEditor>(index < documents.size() ? documents[index] : LongDocument(index));
            Configure(*editor, source);
            editor->SetBounds(D2D1::RectF(0.0f, band * static_cast<float>(index), static_cast<float>(kSceneWidth), band * static_cast<float>(index + 1u)));
            this->editors.push_back(editor);
        }
        panel = stack.get();
        view.Controls().SetRoot(std::move(stack));
    }
    static void Configure(DxUi::RichTextEditor& editor, bool source = false)
    {
        editor.SetMarkdownAnalysisProfile(DxUi::RichText::MarkdownProfile::RichMarkdown);
        editor.SetMarkdownRenderingEnabled(true);
        if (source)
            editor.SetViewMode(DxUi::RichText::ViewMode::Source);
    }
    ~EditorScene()
    {
        view.Detach();
    }
    EditorScene(const EditorScene&)            = delete;
    EditorScene& operator=(const EditorScene&) = delete;
    HRESULT Prepare() noexcept
    {
        return view.Prepare(kSceneWidth, kSceneHeight, 96.0f);
    }
    // Prepares until the view needs nothing and the scheduler holds nothing: held items run in `order`. Returns the round
    // trips: the times held items went through the scheduler.
    size_t Settle(TestScheduler* scheduler, Order order = Order::Fifo)
    {
        size_t rounds = 0u;
        for (size_t turn = 0u;; ++turn)
        {
            Check(turn < kMaximumTurns, "a borrowed scheduler scene settles");
            Hr(Prepare(), "borrowed scheduler scene preparation");
            if (scheduler && scheduler->Held() != 0u)
            {
                static_cast<void>(scheduler->RunAll(order));
                ++rounds;
            }
            else if (! view.NeedsPreparation())
                break;
        }
        return rounds;
    }
    void Type(size_t editor, std::wstring_view text, std::optional<size_t> at = std::nullopt)
    {
        auto* const target = editors.at(editor);
        const size_t where = at.value_or(target->GetText().size());
        target->SetSelection({where, where});
        Check(target->ReplaceSelection(std::wstring(text)), "the scene types into its editor");
    }

    DxUi::EmbeddedHost view;
    DxUi::Panel* panel = nullptr; // the root, holding the editors in order
    std::vector<DxUi::RichTextEditor*> editors;
    size_t wakes = 0u;

private:
    static void Wake(void* context) noexcept
    {
        ++static_cast<EditorScene*>(context)->wakes;
    }
    GraphicsFixture _gpu;
};

// The cooperative reference for a script of edits: settled after the build and after each edit.
inline std::vector<DxUi::WindowHostBitmapCapture> CooperativeFrames(size_t editors, std::span<const std::wstring_view> edits, bool source = false)
{
    EditorScene scene(editors, nullptr, source);
    std::vector<DxUi::WindowHostBitmapCapture> frames;
    scene.Settle(nullptr);
    frames.push_back(Surface(scene.view));
    for (const std::wstring_view edit : edits)
    {
        scene.Type(0u, edit);
        scene.Settle(nullptr);
        frames.push_back(Surface(scene.view));
    }
    return frames;
}
[[nodiscard]] inline uint64_t OwnerParseSteps(const DxUi::Detail::WorkCounterScope& scope)
{
    return scope.Delta().rich.markdownAdvances;
}

// The two threads at the same time: the item executes on the worker, held between its steps by the step seam, while the owner
// prepares, edits and cancels. The owner does no parse step meanwhile; the cancellation stops the item at its next step.
inline void TestItemRunsWhileOwnerPrepares()
{
    constexpr std::array<std::wstring_view, 1u> edits{L"x"};
    const auto expected = CooperativeFrames(1u, edits);
    Worker worker;
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(1u, scheduler);
    {
        const DxUi::Detail::WorkCounterScope first;
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u && OwnerParseSteps(first) == 1u,
              "the owner runs the request's first slice, one parse step, and hands the rest to an item");
    }
    auto items = scheduler->Take(Order::Fifo);
    StepGate gate;
    gate.Hold();
    scheduler->Start(items[0]);
    gate.WaitForSteps(1u); // the item is executing on the worker, between its first and second step
    {
        const DxUi::Detail::WorkCounterScope owner;
        for (int turn = 0; turn < 4; ++turn)
            Check(scene.Prepare() == S_FALSE && ! scene.view.NeedsPreparation(), "while the item executes, the view waits");
        scene.Type(0u, edits[0]); // cancels the running item at its next step
        for (int turn = 0; turn < 4; ++turn)
            Check(scene.Prepare() == S_FALSE, "after the edit the view waits for the running item to stop");
        Check(OwnerParseSteps(owner) == 0u && scheduler->Held() == 0u, "the owner runs no parse step while the item executes, and submits nothing");
    }
    gate.Release();
    worker.Wait();
    Check(gate.Steps() == 1u, "the cancelled item stopped at its next step boundary");
    items[0]->Complete();
    scene.Settle(scheduler.get());
    Check(scheduler->submitted >= 2u && DifferingPixels(Surface(scene.view), expected.back()) == 0u,
          "an item executing while the owner prepares, edits and cancels ends as cooperative preparation");
    // Several items of several editors executing while the owner prepares between their steps, completed in reverse.
    const auto expected3 = CooperativeFrames(3u, {});
    auto scheduler3      = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene3(3u, scheduler3);
    for (size_t round = 0u;; ++round)
    {
        Check(round < kMaximumTurns, "three editors settle");
        Hr(scene3.Prepare(), "three editors prepare");
        if (scheduler3->Held() == 0u)
        {
            if (! scene3.view.NeedsPreparation())
                break;
            continue;
        }
        auto held = scheduler3->Take(Order::Lifo);
        for (const auto& item : held)
        {
            gate.Hold();
            const size_t steps = gate.Steps();
            scheduler3->Start(item);
            gate.WaitForSteps(steps + 1u);
            // Every editor's request is away (taken, running or not yet started) and none has completed: the owner prepares and
            // waits, and runs no parse step of its own.
            const DxUi::Detail::WorkCounterScope owner;
            Hr(scene3.Prepare(), "three editors prepare while an item executes");
            Check(OwnerParseSteps(owner) == 0u, "the owner prepares while an item executes, and runs no parse step meanwhile");
            gate.Release();
            worker.Wait();
        }
        for (const auto& item : held)
            item->Complete();
    }
    Check(scheduler3->submitted >= 3u && DifferingPixels(Surface(scene3.view), expected3.back()) == 0u,
          "three editors whose items execute while the owner prepares end as cooperative preparation");
    std::cout << "  W10.2 concurrency: an item executes between held steps while the owner prepares, edits and cancels; it stops at the next step\n";
}

// An edit while the item is held (not started), executed (not completed) or running, and two edits in a row.
inline void TestStaleResultsAreNeverPublished()
{
    constexpr std::array<std::wstring_view, 2u> edits{L"x", L"y"};
    const auto expected = CooperativeFrames(1u, edits);
    Worker worker;
    {
        // Held: the edit withdraws the item, which then never runs.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        Hr(scene.Prepare(), "held: first preparation");
        Check(scheduler->Held() == 1u && scene.Prepare() == S_FALSE && ! scene.view.NeedsPreparation(),
              "held: the parse waits in its item, asking for no turn");
        scene.Type(0u, edits[0]);
        scene.Type(0u, edits[1]);
        Hr(scene.Prepare(), "held: preparation after two edits");
        Check(! scene.editors[0]->GetSemanticDocument(), "held: nothing stale is published after two edits");
        scheduler->RunAll(Order::Fifo); // the withdrawn item's Execute and Complete do nothing
        scene.Settle(scheduler.get());
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, "held: two edits while the item was held end as cooperative preparation");
    }
    {
        // Executed, not completed: the edit takes the executed parser back at once, cancelled; its stale result is discarded.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        Hr(scene.Prepare(), "executed: first preparation");
        auto items = scheduler->Take(Order::Fifo);
        Check(items.size() == 1u, "executed: one parse item");
        scheduler->Execute(items[0]);
        scene.Type(0u, edits[0]);
        const size_t submitted = scheduler->submitted;
        const DxUi::Detail::WorkCounterScope turn;
        uint64_t stepsAtSubmit = ~uint64_t{0u};
        scheduler->onSubmit    = [&]
        {
            scheduler->onSubmit = nullptr;
            stepsAtSubmit       = OwnerParseSteps(turn);
        };
        Check(scene.Prepare() == S_FALSE && scheduler->submitted == submitted + 1u && stepsAtSubmit == 1u && OwnerParseSteps(turn) == 1u,
              "executed: the edit does not wait for the stale item: its request's first slice runs and the rest goes to a new item");
        // GetMarkdownSyntax admits only a syntax of the current revision, so the stale parse can never show there; what the turn
        // may publish is the current request's own parse (a one-character edit's reparse can complete in its first slice, and
        // the item then holds its build). Nothing is built from the stale parse.
        Check(! scene.editors[0]->GetSemanticDocument(), "executed: nothing built from the stale parse is published");
        const size_t wakes = scene.wakes;
        items[0]->Complete();
        Check(scene.wakes == wakes, "executed: the stale item's late completion wakes nothing");
        scene.Type(0u, edits[1]);
        scene.Settle(scheduler.get());
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, "executed: two edits around a stale item end as cooperative preparation");
    }
    std::cout << "  W10.2 stale results: held and executed items with one and two edits match cooperative preparation\n";
}

// Cancellation, on the editor's own parser wrapper: an unstarted item is withdrawn and never runs; an executed one is taken back
// at once; a running one stops at its next step boundary (held there by the step seam, so the cancel lands while it runs).
inline void TestCancelledItemStopsAtItsNextStep()
{
    namespace Rich          = DxUi::RichText;
    const std::wstring text = PerformanceFixtures::Fx8::BuildSource(PerformanceFixtures::Fx8::kFullShape);
    const Rich::Document document(text);
    Worker worker;
    const auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    const auto sink      = std::make_shared<Rich::Detail::PreparationSink>();
    const auto lifetime  = std::make_shared<int>(0);
    // A parser begun on the owner, with its first slice taken there: what is left of it is what an item takes.
    const auto begin = [&](Rich::Detail::ScheduledMarkdownParser& parser)
    {
        Check(parser.TryBegin(document.Snapshot(), 1u, Rich::MarkdownProfile::RichMarkdown, std::nullopt) == Rich::MarkdownResult::Success,
              "the owner begins the parse");
        Check(parser.Advance().status == Rich::MarkdownPreparationStatus::Pending, "FX8's parse needs more than its first slice");
        Check(parser.Submit(scheduler, sink, lifetime) == Rich::Detail::PreparationSubmission::Waiting && parser.Away(), "the rest waits in an item");
    };
    {
        Rich::Detail::ScheduledMarkdownParser parser;
        begin(parser);
        parser.Cancel();
        Check(! parser.Away() && ! parser.HasPendingPreparation(), "cancelling an unstarted item withdraws it");
        const DxUi::Detail::WorkCounterScope scope;
        for (const auto& item : scheduler->Take(Order::Fifo))
        {
            item->Execute();
            item->Complete();
        }
        Check(scope.Delta().rich.markdownAdvances == 0u, "a withdrawn item never parses");
    }
    {
        Rich::Detail::ScheduledMarkdownParser parser;
        begin(parser);
        auto items = scheduler->Take(Order::Fifo);
        scheduler->Execute(items[0]);
        parser.Cancel();
        Check(! parser.Away() && ! parser.HasPendingPreparation(), "cancelling an executed item takes its parser back at once, cancelled");
        items[0]->Complete(); // late: reports nowhere, the parser is home
        Check(! parser.Away(), "an executed item's late completion changes nothing");
    }
    size_t uncancelledSteps = 0u;
    for (const bool cancel : {false, true})
    {
        Rich::Detail::ScheduledMarkdownParser parser;
        begin(parser);
        auto items = scheduler->Take(Order::Fifo);
        StepGate gate;
        gate.Hold();
        scheduler->Start(items[0]);
        gate.WaitForSteps(1u); // executing, between its first and second step
        if (cancel)
        {
            parser.Cancel();
            Check(parser.Away() && ! parser.Returned(), "a running item cannot be taken back: it is asked to stop");
        }
        gate.Release();
        worker.Wait();
        items[0]->Complete();
        Check(parser.Returned(), "the completed item returns");
        const auto outcome = parser.TryReclaim();
        Check(outcome && outcome->kind == Rich::Detail::PreparationReturn::Executed, "the executed item's parser comes home");
        if (! cancel)
        {
            uncancelledSteps = gate.Steps();
            Check(outcome->advance.status == Rich::MarkdownPreparationStatus::Complete && uncancelledSteps > 1u,
                  "an uncancelled item parses to the end, over several steps");
        }
        else
            Check(gate.Steps() == 1u && outcome->advance.status == Rich::MarkdownPreparationStatus::Pending && ! parser.HasPendingPreparation(),
                  "a running item cancelled between two steps stops at the next one, and its parser comes home cancelled");
    }
    std::cout << "  W10.2 cancellation: an unstarted item is withdrawn, an executed one taken back, a running one stops after 1 of " << uncancelledSteps
              << " steps\n";
}

// Teardown with an item held, executed or running. Run under ASan Debug as well: nothing freed is touched.
inline void TestTeardownWhileItemsAreOutstanding()
{
    Worker worker;
    for (int stage = 0; stage < 3; ++stage)
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        std::vector<std::shared_ptr<DxUi::WorkItem>> items;
        {
            auto scene = std::make_unique<EditorScene>(2u, scheduler);
            Hr(scene->Prepare(), "teardown: first preparation");
            items = scheduler->Take(Order::Fifo);
            Check(items.size() == 2u, "teardown: one parse item per editor");
            if (stage == 1)
                for (const auto& item : items)
                    scheduler->Execute(item);
            if (stage == 2)
            {
                // Running: the worker parses, held between two steps, while the owner destroys the editors and their host.
                StepGate gate;
                gate.Hold();
                scheduler->Start(items[0]);
                gate.WaitForSteps(1u);
                scene.reset();
                gate.Release();
                worker.Wait();
            }
        }
        // The host and its editors are gone. A held item runs now, on the worker; every item completes on the owner.
        for (const auto& item : items)
            scheduler->Execute(item);
        for (const auto& item : items)
            item->Complete();
        items.clear();
        Check(scheduler->AllSubmittedFreed(), "teardown: every item is freed, with the parser it held, once the scheduler lets it go");
    }
    std::cout << "  W10.2 teardown: held, executed and running items outlive their editors and host without touching them, and are freed\n";
}

// Schedulers that misbehave or call back: inside Submit, never, dropping, refusing, and a Submit that edits, destroys or replaces.
inline void TestMisbehavingSchedulers()
{
    const auto expected = CooperativeFrames(1u, {});
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Synchronous);
        EditorScene scene(1u, scheduler);
        scene.Settle(nullptr);
        Check(scheduler->submitted != 0u && DifferingPixels(Surface(scene.view), expected.back()) == 0u,
              "synchronous scheduler: items run inside Submit and the view equals cooperative preparation");
    }
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Refusing);
        EditorScene scene(1u, scheduler);
        scene.Settle(nullptr);
        Check(scheduler->submitted != 0u && scheduler->submitted <= 2u && DifferingPixels(Surface(scene.view), expected.back()) == 0u,
              "refusing scheduler: the work runs cooperatively, the request is offered once, and the view equals cooperative preparation");
    }
    {
        // Dropping: every item completed without running; the owner then does each request itself.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduler);
        for (size_t turn = 0u;; ++turn)
        {
            Check(turn < kMaximumTurns, "dropping scheduler: the view settles");
            Hr(scene.Prepare(), "dropping scheduler preparation");
            if (scheduler->Held() != 0u)
                scheduler->DropAll();
            else if (! scene.view.NeedsPreparation())
                break;
        }
        Check(scheduler->submitted != 0u && scheduler->submitted <= 2u && DifferingPixels(Surface(scene.view), expected.back()) == 0u,
              "dropping scheduler: each request is dropped at most once and the view equals cooperative preparation");
    }
    {
        // Never runs: the view waits without asking for turns; removing the scheduler gives the work back.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduler);
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "never-running scheduler: the parse waits in its item");
        const size_t wakes = scene.wakes;
        Check(! scene.view.NeedsPreparation(), "never-running scheduler: a waiting view needs no preparation (no busy turns)");
        for (int repeat = 0; repeat < 16; ++repeat)
            Check(scene.Prepare() == S_FALSE, "never-running scheduler: the frame stays withheld");
        Check(scene.wakes == wakes, "never-running scheduler: a waiting view asks the application for no turn");
        scene.view.Controls().SetWorkScheduler(nullptr);
        Check(scene.view.NeedsPreparation() && scene.wakes > wakes, "removing the scheduler wakes the waiting view");
        scene.Settle(nullptr);
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, "never-running scheduler: once removed, the view equals cooperative preparation");
        // The abandoned item, run and completed late, changes nothing and wakes nothing.
        const size_t settledWakes = scene.wakes;
        for (const auto& item : scheduler->Take(Order::Fifo))
        {
            item->Execute();
            item->Complete();
        }
        Check(scene.wakes == settledWakes && ! scene.view.NeedsPreparation(), "an abandoned item completed late wakes nothing");
    }
    {
        // Submit edits the editor (application code inside Submit): the turn ends and the edit is prepared as cooperative.
        constexpr std::array<std::wstring_view, 1u> edits{L"q"};
        const auto edited = CooperativeFrames(1u, edits);
        auto scheduler    = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduler);
        scheduler->onSubmit = [&]
        {
            scheduler->onSubmit = nullptr;
            scene.Type(0u, edits[0]);
        };
        scene.Settle(scheduler.get());
        Check(DifferingPixels(Surface(scene.view), edited.back()) == 0u, "a Submit that edits the editor ends as cooperative preparation of the edit");
    }
    {
        // Submit destroys the editor and its host's tree: nothing of the editor is read afterwards (ASan Debug), and the item
        // is freed once the scheduler lets it go.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduler);
        scheduler->onSubmit = [&]
        {
            scheduler->onSubmit = nullptr;
            scene.view.Controls().SetRoot(std::make_unique<DxUi::Panel>());
        };
        static_cast<void>(scene.Prepare());
        Check(scheduler->submitted == 1u, "the destroying Submit ran");
        scene.Settle(scheduler.get());
        Check(scheduler->AllSubmittedFreed(), "a Submit that destroys the editor leaves nothing touched, and its item is freed");
    }
    {
        // Submit replaces the scheduler (SetWorkScheduler inside Submit): the editor does not wait on the replaced one.
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduler);
        scheduler->onSubmit = [&]
        {
            scheduler->onSubmit = nullptr;
            scene.view.Controls().SetWorkScheduler(nullptr);
        };
        scene.Settle(nullptr);
        Check(scene.editors[0]->GetSemanticDocument() && DifferingPixels(Surface(scene.view), expected.back()) == 0u,
              "a Submit that removes the scheduler leaves no editor waiting on it: the view ends as cooperative preparation");
    }
    std::cout << "  W10.2 misbehaving schedulers: synchronous, refusing, dropping, never-running, editing, destroying and replacing Submits\n";
}

// Three editors with items outstanding at once, completed in every order, in the Rich and the Source view.
inline void TestEveryCompletionOrderMatchesCooperative()
{
    for (const bool source : {false, true})
    {
        constexpr std::array<std::wstring_view, 1u> edits{L"z"};
        const auto expected = CooperativeFrames(3u, edits, source);
        Worker worker;
        std::array<size_t, 3u> permutation{0u, 1u, 2u};
        size_t orders = 0u, mostOutstanding = 0u;
        do
        {
            auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
            EditorScene scene(3u, scheduler, source);
            const auto settle = [&]
            {
                for (size_t turn = 0u;; ++turn)
                {
                    Check(turn < kMaximumTurns, "an ordered scene settles");
                    Hr(scene.Prepare(), "ordered scene preparation");
                    if (scheduler->Held() != 0u)
                    {
                        auto items      = scheduler->Take(Order::Fifo);
                        mostOutstanding = std::max(mostOutstanding, items.size());
                        // Execute in reverse, complete in the permutation's order, a frame between completions.
                        for (auto item = items.rbegin(); item != items.rend(); ++item)
                            scheduler->Execute(*item);
                        for (const size_t index : permutation)
                            if (index < items.size())
                            {
                                items[index]->Complete();
                                Hr(scene.Prepare(), "ordered scene frame between completions");
                            }
                        for (size_t index = permutation.size(); index < items.size(); ++index)
                            items[index]->Complete();
                    }
                    else if (! scene.view.NeedsPreparation())
                        break;
                }
            };
            settle();
            Check(DifferingPixels(Surface(scene.view), expected[0]) == 0u, "every completion order paints the build as cooperative preparation");
            scene.Type(0u, edits[0]);
            settle();
            Check(DifferingPixels(Surface(scene.view), expected[1]) == 0u, "every completion order paints the edit as cooperative preparation");
            ++orders;
        } while (std::ranges::next_permutation(permutation).found);
        // The contract: the host's preparation pass prepares every visible editor's content, each with its own first slice, so
        // in the Rich view the three requests are outstanding at once and all six orders of three completions are run. In the
        // Source view, which parses in the visual preparation, how many items are outstanding at once is an observation (two
        // on this scene), not a contract: the test only needs more than one for the orders to differ.
        Check(orders == 6u && (source ? mostOutstanding >= 2u : mostOutstanding == 3u),
              source ? "every completion order of the outstanding items was run, with more than one outstanding at once"
                     : "every completion order of three items outstanding at once was run");
        std::cout << "  W10.2 determinism (" << (source ? "Source" : "Rich") << " view): 6 completion orders of " << mostOutstanding
                  << " outstanding items each equal cooperative preparation" << (source ? " (count observed)" : "") << "\n";
    }
}

// PrepareInteraction while content waits for an item (and, without a scheduler, while it is pending): text input stays open and
// the waiting view needs no preparation.
inline void TestPrepareInteractionKeepsWaitingContent()
{
    for (const bool scheduled : {true, false})
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduled ? scheduler : nullptr);
        scene.Settle(scheduled ? scheduler.get() : nullptr);
        // A click focuses the editor and opens text input.
        Check(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f}), "a press on the editor");
        static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Up, 40.0f, 40.0f}));
        scene.Settle(scheduled ? scheduler.get() : nullptr);
        const auto textInput = [&]
        {
            DxUi::EmbeddedTextInputSnapshot snapshot;
            return scene.view.ReadTextInput(snapshot) == S_OK;
        };
        Check(textInput(), "the focused editor takes text input");
        scene.Type(0u, LongDocument(1u, 120u)); // more than a first slice
        Check(scene.Prepare() == S_FALSE, "the paste is not prepared in one turn");
        Check(textInput(), "text input stays open while content is pending or waiting");
        const bool needed = scene.view.NeedsPreparation();
        Check(scheduled ? (! needed && scheduler->Held() == 1u) : needed, "a waiting view needs no preparation; a pending one does");
        Check(scene.view.PrepareInteraction(kSceneWidth, kSceneHeight, 96.0f) == S_FALSE, "PrepareInteraction finds no interaction layout");
        Check(textInput(),
              scheduled ? "PrepareInteraction keeps text input open while content waits for an item"
                        : "PrepareInteraction keeps text input open while content is pending (behaviour of main before pull request 388)");
        Check(scene.view.NeedsPreparation() == needed, "PrepareInteraction leaves a waiting view needing no preparation");
        scene.Settle(scheduled ? scheduler.get() : nullptr);
    }
    std::cout << "  W10.2 PrepareInteraction keeps pending and waiting content's text input and asks for no preparation\n";
}

// SetWorkScheduler in the Source view, which parses in its visual preparation: the editor resumes on the owner.
inline void TestSourceViewResumesWhenTheSchedulerIsRemoved()
{
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
    EditorScene scene(1u, scheduler, true);
    scene.Settle(nullptr); // the item is never run
    Check(scheduler->Held() == 1u && ! scene.editors[0]->GetMarkdownSyntax(), "the Source view's parse waits in its item");
    scene.view.Controls().SetWorkScheduler(nullptr);
    scene.Settle(nullptr);
    Check(scene.editors[0]->GetMarkdownSyntax() != nullptr, "removing the scheduler resumes the Source view's parse on the owner");
    std::cout << "  W10.2 SetWorkScheduler resumes the Source view's parse\n";
}

// A gesture captured over an editor whose content then waits for an item is cancelled, as over pending content.
inline void TestCapturedGestureOverWaitingContentIsCancelled()
{
    for (const bool scheduled : {false, true})
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene scene(1u, scheduled ? scheduler : nullptr);
        scene.Settle(scheduled ? scheduler.get() : nullptr);
        static_cast<void>(scene.view.DispatchPointer({DxUi::PointerAction::Down, 40.0f, 40.0f}));
        Check(scene.view.Controls().GetCapturedControl() == scene.editors[0], "a press on the editor captures it");
        scene.Type(0u, LongDocument(2u, 120u));
        Check(scene.Prepare() == S_FALSE && (! scheduled || scheduler->Held() == 1u), "the paste waits or continues");
        Check(scene.view.Controls().GetCapturedControl() == nullptr,
              scheduled ? "a gesture over content waiting for an item is cancelled" : "a gesture over pending content is cancelled");
        scene.Settle(scheduled ? scheduler.get() : nullptr);
    }
    std::cout << "  W10.2 a gesture captured over waiting content is cancelled\n";
}

// SetWorkScheduler off the owner thread is refused once the host is attached (it has an owner thread then); before it is
// attached there is no owner thread yet, and the call is accepted from any thread, as documented.
inline void TestSetWorkSchedulerOffTheOwnerThread()
{
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
    Worker worker;
    {
        EditorScene scene(1u, nullptr);
        worker.Run([&] { scene.view.Controls().SetWorkScheduler(scheduler); });
        Check(scene.view.Controls().GetWorkScheduler() == nullptr, "SetWorkScheduler off the owner thread of an attached host is refused");
    }
    {
        DxUi::EmbeddedHost detached;
        worker.Run([&] { detached.Controls().SetWorkScheduler(scheduler); });
        Check(detached.Controls().GetWorkScheduler() == scheduler, "before the host is attached there is no owner thread: any thread may set the scheduler");
        detached.Controls().SetWorkScheduler(nullptr);
    }
    std::cout << "  W10.2 SetWorkScheduler off the owner thread is refused once attached, and accepted from any thread before\n";
}

// A disclosure state set before a running item's parser is replaced never attaches to another block: the replacement parses
// with node identities of a new document identity.
inline void TestDisclosureSurvivesNoParserReplacement()
{
    using DxUi::RichText::SemanticRole;
    constexpr std::wstring_view details = L"<details open>\n<summary>Block</summary>\nText.\n</details>\n\n";
    std::wstring text;
    for (int paragraph = 0; paragraph < 5; ++paragraph)
        text += L"Paragraph " + std::to_wstring(paragraph) + L" of filler.\n\n";
    text += details;
    Worker worker;
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(1u, scheduler, false, {text});
    auto* const editor = scene.editors[0];
    scene.Settle(scheduler.get());
    scene.Type(0u, details, 0u); // a new block first: its node identity is the next one after the first parse's
    scene.Settle(scheduler.get());
    const auto disclosures = [&]
    {
        std::vector<bool> expanded;
        if (const auto document = editor->GetAcknowledgedSemanticDocument(scene.view.Controls()))
            for (const auto& element : document->Elements())
                if (element.role == SemanticRole::Disclosure)
                    expanded.push_back(element.disclosureExpanded);
        return expanded;
    };
    {
        const auto document  = editor->GetAcknowledgedSemanticDocument(scene.view.Controls());
        const auto& elements = document->Elements();
        const auto first     = std::ranges::find_if(elements, [](const auto& value) { return value.role == SemanticRole::Disclosure; });
        Check(first != elements.end() && first->disclosureExpanded, "the first disclosure starts open");
        Check(editor->SetSemanticDisclosure(scene.view.Controls(), document, static_cast<size_t>(first - elements.begin()), false),
              "the first disclosure closes");
    }
    scene.Settle(scheduler.get());
    Check(disclosures() == std::vector<bool>{false, true}, "one disclosure is closed");
    // A long paste of disclosures right after the first block: its parse runs in an item, held between two steps, while the
    // scheduler is removed. The running item is left to finish alone and the request parses again on a fresh parser.
    std::wstring paste;
    for (int block = 0; block < 200; ++block)
        paste += details;
    scene.Type(0u, paste, details.size());
    Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "the paste's parse waits in an item");
    StepGate gate;
    gate.Hold();
    auto items = scheduler->Take(Order::Fifo);
    scheduler->Start(items[0]);
    gate.WaitForSteps(1u);
    scene.view.Controls().SetWorkScheduler(nullptr);
    scene.Settle(nullptr);
    gate.Release();
    worker.Wait();
    items[0]->Complete();
    const auto states = disclosures();
    Check(states.size() == 202u, "every disclosure is built");
    const auto closed = static_cast<size_t>(std::ranges::count(states, false));
    if (closed != 0u)
    {
        std::cout << "  W10.2 disclosure: closed at";
        for (size_t index = 0u; index < states.size(); ++index)
            if (! states[index])
                std::cout << ' ' << index;
        std::cout << '\n';
    }
    Check(std::ranges::all_of(states.begin() + 1, states.end(), [](bool open) { return open; }),
          "no disclosure state attaches to another block after the parser is replaced");
    std::cout << "  W10.2 disclosure after a parser replacement: " << closed << " closed of " << states.size()
              << " (the first block's own state is reset with the identities)\n";
}

// The scheduler round trips of a one-character edit and a rich paste at the source limit.
inline void TestRoundTrips()
{
    Worker worker;
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(1u, scheduler);
    scene.Settle(scheduler.get());
    const size_t before = scheduler->submitted;
    scene.Type(0u, L"x", 40u);
    const size_t oneCharacter = scene.Settle(scheduler.get());
    const size_t oneItems     = scheduler->submitted - before;

    // Include the mixed Markdown blocks and longer prose so the paste reaches the source
    // limit inside the independent rich paragraph budget.
    std::wstring block;
    for (const auto markdown : kParagraphs)
        block += markdown;
    for (size_t sentence = 0u; sentence < 64u; ++sentence)
        block += L"The authors repeated the measurement at each sampling interval and recorded the result. ";
    block += L"\n\n";

    auto* const editor = scene.editors[0];
    const size_t limit = DxUi::RichText::Document::MaximumUnits;
    const size_t room  = limit - editor->Snapshot().Length();
    std::wstring paste;
    paste.reserve(room + block.size());
    while (paste.size() < room)
        paste += block;
    paste.resize(room);
    const size_t beforePaste = scheduler->submitted;
    scene.Type(0u, paste, 40u);
    const size_t pasteRounds = scene.Settle(scheduler.get());
    const size_t pasteItems  = scheduler->submitted - beforePaste;
    std::cout << "  W10.2 round trips: a one-character edit " << oneCharacter << " (" << oneItems << " items), a " << room
              << "-unit paste filling the document to its " << limit << "-unit limit " << pasteRounds << " (" << pasteItems << " items)\n";
    Check(oneCharacter == 0u && oneItems == 0u, "a one-character edit is prepared in its first slice on the owner: no item, no round trip");
    Check(editor->Snapshot().Length() == limit, "the paste fills the source to its current capacity");
    Check(editor->GetAcknowledgedSemanticDocument(scene.view.Controls()) != nullptr, "the full-size paste publishes a rich document");
    Check(pasteRounds == 2u && pasteItems == 2u, "the largest paste takes two round trips: the rest of the parse, then the rest of the build");
}

// Decision A holds per request: an edit made while an item is held (not started), executed (not completed) or running begins
// a new request, whose first slice runs on the owner, exactly one parse step, before the rest is submitted; and a request that
// its first slice completes submits nothing, even when it is made in the middle of another request.
inline void TestEditMidRequestRunsItsFirstSliceOnTheOwner()
{
    constexpr std::array<std::wstring_view, 1u> edits{L"x"};
    const auto expected = CooperativeFrames(1u, edits);
    Worker worker;
    enum class Stage : uint8_t
    {
        Held,
        Executed,
        Running,
    };
    for (const Stage stage : {Stage::Held, Stage::Executed, Stage::Running})
    {
        const std::string name = stage == Stage::Held ? "held" : stage == Stage::Executed ? "executed" : "running";
        auto scheduler         = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, (name + ": the first request's rest waits in an item").c_str());
        auto items = scheduler->Take(Order::Fifo);
        std::unique_ptr<StepGate> gate;
        if (stage == Stage::Executed)
            scheduler->Execute(items[0]);
        if (stage == Stage::Running)
        {
            gate = std::make_unique<StepGate>();
            gate->Hold();
            scheduler->Start(items[0]);
            gate->WaitForSteps(1u);
        }
        scene.Type(0u, edits[0]);
        if (stage == Stage::Running)
        {
            Check(scene.Prepare() == S_FALSE && scheduler->submitted == 1u, "running: the view waits for the cancelled item to stop");
            gate->Release();
            worker.Wait();
            items[0]->Complete();
        }
        const size_t submitted = scheduler->submitted;
        const DxUi::Detail::WorkCounterScope turn;
        uint64_t stepsAtSubmit = ~uint64_t{0u};
        scheduler->onSubmit    = [&]
        {
            scheduler->onSubmit = nullptr;
            stepsAtSubmit       = OwnerParseSteps(turn);
        };
        Check(scene.Prepare() == S_FALSE, (name + ": the edit's request is not prepared in one turn").c_str());
        std::cout << "  W10.2 edit mid-request (" << name << "): " << OwnerParseSteps(turn) << " owner parse steps, " << scheduler->submitted - submitted
                  << " submitted, " << (stepsAtSubmit == ~uint64_t{0u} ? 0u : stepsAtSubmit) << " owner parse steps before the submission\n";
        Check(scheduler->submitted == submitted + 1u && stepsAtSubmit == 1u && OwnerParseSteps(turn) == 1u,
              (name + ": an edit in the middle of a request begins a new one: exactly one owner parse step runs before its rest is submitted").c_str());
        gate.reset();
        static_cast<void>(scheduler->RunAll(Order::Fifo));
        scene.Settle(scheduler.get());
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, (name + ": the edit ends as cooperative preparation").c_str());
    }
    {
        // The middle of a large request: a paste waits in its item. The paste is then replaced by one character: against what
        // is published that is a one-character edit, prepared in its first slice on the owner, and it submits nothing.
        const std::wstring paste = LongDocument(1u, 80u);
        constexpr size_t at      = 40u;
        const auto reference     = [&]
        {
            EditorScene cooperative(1u, nullptr);
            cooperative.Settle(nullptr);
            cooperative.Type(0u, L"x", at);
            cooperative.Settle(nullptr);
            return Surface(cooperative.view);
        }();
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        scene.Settle(scheduler.get());
        scene.Type(0u, paste, at);
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "the paste's parse waits in an item");
        scene.editors[0]->SetSelection({at, at + paste.size()});
        Check(scene.editors[0]->ReplaceSelection(L"x"), "the pending paste is replaced by one character");
        static_cast<void>(scheduler->RunAll(Order::Fifo)); // the withdrawn item: its Execute and Complete do nothing
        const size_t submitted = scheduler->submitted;
        const size_t rounds    = scene.Settle(scheduler.get());
        std::cout << "  W10.2 one-character edit in the middle of a request: " << scheduler->submitted - submitted << " items, " << rounds << " round trips\n";
        Check(scheduler->submitted == submitted && rounds == 0u,
              "a one-character edit made in the middle of a request is prepared in its first slice on the owner and submits nothing");
        Check(DifferingPixels(Surface(scene.view), reference) == 0u, "the one-character edit ends as cooperative preparation");
    }
}

// A completion delivered during the host's walk, after its editor was visited waiting, is not swallowed while another editor
// still waits: when the pass ends unprepared, the view reports the woken content pending (against the revision it observed
// before the walk), still needs preparation, and the woken editor publishes before the other item returns. A control after the
// editors delivers the completion from its own PrepareContent and fails once: an embedded view isolates no content failure,
// so the pass ends incomplete without any layout change (no intrinsic owner pending, no supersession), which is the only
// state in which the view's readiness was chosen from the waiting flag alone.
inline void TestCompletionDuringTheWalkIsNotSwallowed()
{
    class CompletingControl final : public DxUi::Control
    {
    public:
        CompletingControl()
        {
            EnableContentPreparation();
        }
        CompletingControl(const CompletingControl&)            = delete;
        CompletingControl& operator=(const CompletingControl&) = delete;
        CompletingControl(CompletingControl&&)                 = delete;
        CompletingControl& operator=(CompletingControl&&)      = delete;
        ~CompletingControl() override                          = default;
        void Arm(std::function<void()> action)
        {
            _action = std::move(action);
            RequestContentPreparation(true);
        }
        void Paint(DxUi::ControlHost& /*host*/) const override
        {
        }
        HRESULT PrepareContent(DxUi::ControlHost& /*host*/) noexcept override
        {
            if (! _action)
                return S_OK;
            std::exchange(_action, nullptr)();
            return E_FAIL; // once: the pass ends incomplete
        }

    private:
        std::function<void()> _action;
    };
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
    EditorScene scene(2u, scheduler);
    auto* const completing = scene.panel->AddChild<CompletingControl>();
    completing->SetBounds(D2D1::RectF(0.0f, 0.0f, 1.0f, 1.0f));
    Check(scene.Prepare() == S_FALSE && scheduler->Held() == 2u, "both editors' parses wait in items");
    Check(! scene.view.NeedsPreparation(), "the view waits for the items and asks for nothing");
    auto items        = scheduler->Take(Order::Fifo);
    auto* const first = scene.editors[0];
    bool ran          = false;
    completing->Arm([&]
    {
        ran = true;
        items[0]->Execute();
        items[0]->Complete(); // the first editor's completion, during the walk: that editor was visited waiting
    });
    const size_t wakes     = scene.wakes;
    const HRESULT prepared = scene.Prepare();
    Check(ran && prepared == S_FALSE, "the walk delivered the completion and ended incomplete");
    std::cout << "  W10.2 completion during the walk while another editor waits: needs preparation " << scene.view.NeedsPreparation() << ", wakes "
              << scene.wakes - wakes << '\n';
    Check(scene.view.NeedsPreparation(), "a completion delivered during the walk leaves the view needing preparation while another editor waits");
    for (size_t turn = 0u; scene.view.NeedsPreparation() && first->GetSemanticDocument() == nullptr; ++turn)
    {
        Check(turn < kMaximumTurns, "the woken editor settles");
        static_cast<void>(scene.Prepare());
        if (scheduler->Held() != 0u)
            static_cast<void>(scheduler->RunAll(Order::Fifo)); // the woken editor's own later items; the second's stays away
    }
    Check(first->GetSemanticDocument() != nullptr, "the woken editor publishes its document while the second editor's item is still away");
    items[1]->Execute();
    items[1]->Complete();
    scene.Settle(scheduler.get());
    Check(scene.editors[1]->GetSemanticDocument() != nullptr, "the second editor publishes once its item returns");
}

// An item nobody holds any more (left to finish alone when its scheduler was removed while it ran) releases its object on the
// owner thread, in Complete, not where the scheduler lets the item go: an application object it holds (here accessibility
// labels with a deleter of the application's) is never released on the scheduler's thread.
inline void TestAbandonedItemReleasesItsWorkOnTheOwner()
{
    using DxUi::RichText::AccessibilityLabels;
    Worker worker;
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(1u, scheduler);
    std::atomic<DWORD> releasedOn{0u};
    scene.editors[0]->SetAccessibilityLabels(std::shared_ptr<const AccessibilityLabels>(new AccessibilityLabels(),
                                                                                        [&](const AccessibilityLabels* labels)
    {
        releasedOn.store(GetCurrentThreadId(), std::memory_order_release);
        delete labels;
    }));
    Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "the parse waits in an item");
    static_cast<void>(scheduler->RunAll(Order::Fifo));
    Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "the build waits in an item");
    auto items = scheduler->Take(Order::Fifo);
    {
        StepGate gate;
        gate.Hold();
        scheduler->Start(items[0]);
        gate.WaitForSteps(1u); // the build runs on the worker, between two steps
        scene.view.Controls().SetWorkScheduler(nullptr);
        scene.Settle(nullptr); // the running build is left to finish alone; a fresh builder builds here
        scene.editors[0]->SetAccessibilityLabels(nullptr);
        scene.Settle(nullptr); // the editor lets go of the labels: the left item holds the last reference
        Check(releasedOn.load(std::memory_order_acquire) == 0u, "the left item still holds the application's labels");
        gate.Release();
        worker.Wait();
    }
    items[0]->Complete();
    worker.Run([&] { items.clear(); }); // the scheduler lets the item go on its own thread
    const DWORD thread = releasedOn.load(std::memory_order_acquire);
    std::cout << "  W10.2 a left item's object is released on "
              << (thread == GetCurrentThreadId() ? "the owner thread"
                  : thread == worker.Id()        ? "the scheduler's thread"
                                                 : "no thread")
              << '\n';
    Check(thread == GetCurrentThreadId(), "an item left to finish alone releases its object on the owner thread, in Complete");
}

// The same inside Submit: the application's Submit starts the build on its worker, then (still inside Submit) clears the editor
// (a profile change replaces the running builder) or destroys it, waits for its worker and completes the item there, on the
// owner thread. Nobody holds the item any more, so its Complete releases the builder, and the application's labels it holds,
// on the owner thread, not where the scheduler lets the item go afterwards.
inline void TestItemLetGoInsideSubmitReleasesItsWorkOnTheOwner()
{
    using DxUi::RichText::AccessibilityLabels;
    for (const bool destroy : {false, true})
    {
        const std::string name = destroy ? "destroyed" : "cleared";
        Worker worker;
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        auto* const editor = scene.editors[0];
        std::atomic<DWORD> releasedOn{0u};
        editor->SetAccessibilityLabels(std::shared_ptr<const AccessibilityLabels>(new AccessibilityLabels(),
                                                                                  [&](const AccessibilityLabels* labels)
        {
            releasedOn.store(GetCurrentThreadId(), std::memory_order_release);
            delete labels;
        }));
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, (name + ": the parse waits in an item").c_str());
        static_cast<void>(scheduler->RunAll(Order::Fifo));
        bool ran = false;
        {
            StepGate gate;
            scheduler->onSubmit = [&]
            {
                if (std::exchange(ran, true))
                    return; // once; the closure is not reset while it runs
                const auto item = scheduler->submittedItems.back().lock();
                gate.Hold();
                scheduler->Start(item);
                gate.WaitForSteps(1u); // the build runs on the worker
                if (destroy)
                    static_cast<void>(scene.panel->TakeChild(0u));
                else
                {
                    editor->SetMarkdownAnalysisProfile(std::nullopt); // replaces the running builder: it is left to finish alone
                    editor->SetAccessibilityLabels(nullptr);
                }
                Check(releasedOn.load(std::memory_order_acquire) == 0u, (name + ": the left build still holds the application's labels").c_str());
                gate.Release();
                worker.Wait();
                item->Complete(); // inside Submit, on the owner thread
            };
            static_cast<void>(scene.Prepare());
        }
        Check(ran, (name + ": the build's Submit ran the application's code").c_str());
        if (destroy)
            scene.editors.clear();
        worker.Run([&] { static_cast<void>(scheduler->Take(Order::Fifo)); }); // the scheduler lets the item go on its own thread
        const DWORD thread = releasedOn.load(std::memory_order_acquire);
        std::cout << "  W10.2 an item let go inside Submit (" << name << ") releases its object on "
                  << (thread == GetCurrentThreadId() ? "the owner thread"
                      : thread == worker.Id()        ? "the scheduler's thread"
                                                     : "no thread")
                  << '\n';
        Check(thread == GetCurrentThreadId(), (name + ": an item let go and completed inside Submit releases its object on the owner thread").c_str());
    }
}

// An edit made inside Submit after the item has run to its end: the application's Submit runs the item on its worker, held
// after its last step, edits the editor (which asks the running item to stop: too late, its result is complete) and completes
// it, all inside Submit. The completed result was made for the request the edit replaced: it is discarded, never used as the
// current request's (no layout from it in that turn), and the view ends as cooperative preparation of the edited text.
inline void TestEditInsideSubmitAfterItsItemRanToItsEnd()
{
    constexpr std::array<std::wstring_view, 1u> edits{L"x"};
    const auto expected = CooperativeFrames(1u, edits);
    for (const bool build : {false, true})
    {
        const std::string name = build ? "build" : "parse";
        // The steps the item takes, measured on an identical scene.
        size_t steps = 0u;
        {
            Worker worker;
            auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
            EditorScene scene(1u, scheduler);
            Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, (name + ": calibration: the parse waits in an item").c_str());
            if (build)
            {
                static_cast<void>(scheduler->RunAll(Order::Fifo));
                Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, (name + ": calibration: the build waits in an item").c_str());
            }
            StepGate gate;
            auto items = scheduler->Take(Order::Fifo);
            scheduler->Execute(items[0]);
            steps = gate.Steps();
            items[0]->Complete();
        }
        Check(steps != 0u, (name + ": the item takes steps").c_str());
        Worker worker;
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, scheduler);
        if (build)
        {
            Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, (name + ": the parse waits in an item").c_str());
            static_cast<void>(scheduler->RunAll(Order::Fifo));
        }
        bool ran            = false;
        uint64_t chunksLaid = 0u;
        {
            StepGate gate;
            scheduler->onSubmit = [&]
            {
                if (std::exchange(ran, true))
                    return; // once; the closure is not reset while it runs
                const auto item = scheduler->submittedItems.back().lock();
                gate.HoldAt(steps);
                scheduler->Start(item);
                gate.WaitForSteps(steps); // held after its last step: its result is complete
                scene.Type(0u, edits[0]); // asks the running item to stop: too late
                gate.Release();
                worker.Wait();
                item->Complete();
            };
            const DxUi::Detail::WorkCounterScope turn;
            static_cast<void>(scene.Prepare());
            chunksLaid = turn.Delta().rich.chunksLaid;
        }
        std::cout << "  W10.2 edit inside Submit after the " << name << " item ran to its end: " << chunksLaid << " chunks laid in that turn\n";
        Check(ran, (name + ": the Submit ran the application's code").c_str());
        Check(chunksLaid == 0u, (name + ": the stale result completed inside Submit is not used as the current request's").c_str());
        static_cast<void>(scheduler->Take(Order::Fifo)); // the item completed inside Submit: the scheduler lets it go uncalled
        scene.Settle(scheduler.get());
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, (name + ": an edit inside Submit ends as cooperative preparation").c_str());
    }
}

// A read-only Source view whose parse item runs while the application offers a syntax the view refuses: the adoption replaces
// the running parser (the item is left to finish alone) and is refused, so the next parse numbers its nodes afresh, in source
// order. A section typed before the collapsed one would take its old identity; the disclosure states kept for the old
// numbering are dropped instead, as at a preparation start that replaces the parser.
inline void TestRefusedAdoptionWhileAnItemRunsDropsDisclosureStates()
{
    namespace Rich = DxUi::RichText;
    using Rich::SemanticRole;
    const std::wstring text = L"<details open>\n<summary>Second</summary>\nText.\n</details>\n\n" + LongDocument(0u, 60u);
    Worker worker;
    auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(1u, scheduler, false, {text});
    auto* const editor     = scene.editors[0];
    const auto disclosures = [&]
    {
        std::vector<bool> expanded;
        if (const auto document = editor->GetAcknowledgedSemanticDocument(scene.view.Controls()))
            for (const auto& element : document->Elements())
                if (element.role == SemanticRole::Disclosure)
                    expanded.push_back(element.disclosureExpanded);
        return expanded;
    };
    scene.Settle(scheduler.get());
    {
        const auto document = editor->GetAcknowledgedSemanticDocument(scene.view.Controls());
        Check(document != nullptr, "the Rich view builds its document");
        const auto& elements = document->Elements();
        const auto found     = std::ranges::find_if(elements, [](const auto& value) { return value.role == SemanticRole::Disclosure; });
        Check(found != elements.end() && found->disclosureExpanded, "the disclosure starts open");
        Check(editor->SetSemanticDisclosure(scene.view.Controls(), document, static_cast<size_t>(found - elements.begin()), false), "the user collapses it");
    }
    scene.Settle(scheduler.get());
    Check(disclosures() == std::vector<bool>{false}, "the disclosure is collapsed");
    // A section typed before it: its parse (the rest of it in an item) runs on the worker while the view becomes a read-only
    // Source view, and the application offers that view a syntax it refuses.
    // (Long enough that its parse needs more than the first slice.)
    const std::wstring typed = L"<details open>\n<summary>First</summary>\nText.\n</details>\n\n" + LongDocument(1u, 40u);
    Check(text.size() + typed.size() < 65536u, "the typed section keeps the document below the editor's cap");
    scene.Type(0u, typed, 0u);
    Check(scene.Prepare() == S_FALSE && scheduler->Held() == 1u, "the edit's parse waits in an item");
    auto items = scheduler->Take(Order::Fifo);
    {
        StepGate gate;
        gate.Hold();
        scheduler->Start(items[0]);
        gate.WaitForSteps(1u); // the parse runs on the worker
        editor->SetReadOnly(true);
        editor->SetViewMode(Rich::ViewMode::Source);
        const auto primarySnapshot = editor->Snapshot();
        // A syntax of other text: the view refuses it, after the adoption replaced the running parser.
        Rich::Document other(L"Other text.\n");
        Rich::MarkdownParser parser;
        Check(parser.TryBegin(other.Snapshot(), 1u, Rich::MarkdownProfile::RichMarkdown, std::nullopt) == Rich::MarkdownResult::Success,
              "the application begins a parse of other text");
        for (size_t turn = 0u; parser.HasPendingPreparation(); ++turn)
        {
            Check(turn < kMaximumTurns, "the application's parse finishes");
            static_cast<void>(parser.Advance(4096u));
        }
        Check(editor->TryAdoptReadOnlyMarkdownSyntax(primarySnapshot, parser.Published()) == S_FALSE, "the view refuses a syntax of other text");
        gate.Release();
        worker.Wait();
    }
    items[0]->Complete(); // late: the parser it held was replaced
    items.clear();
    scene.Settle(scheduler.get());
    editor->SetViewMode(Rich::ViewMode::Rich);
    scene.Settle(scheduler.get());
    // The fresh parser numbers the sections in source order: the first section may take the identity the collapsed state names.
    const auto states = disclosures();
    std::cout << "  W10.2 disclosure after a refused adoption replaced a running parser:";
    for (const bool open : states)
        std::cout << (open ? " open" : " collapsed");
    std::cout << '\n';
    Check(states == std::vector<bool>{true, true},
          "a refused adoption that replaced a running parser drops the disclosure states kept for the old numbering (no section collapses)");
}

// A read-only Source view that adopts the application's parse keeps the disclosure states of the Rich view across an adoption
// after a partial change (a streaming append): adoption wraps the application's parse in a new document identity, but its node
// identities are the application parser's, stable here because every adoption comes from that same parser. Without a
// scheduler; the rule is the same with one.
inline void TestDisclosureSurvivesAdoptionAfterPartialChange()
{
    namespace Rich = DxUi::RichText;
    using Rich::SemanticRole;
    std::wstring text = L"Intro paragraph.\n\n<details open>\n<summary>Block</summary>\nText.\n</details>\n\n";
    Rich::Document primary(text);
    Rich::MarkdownParser parser;
    const auto parse = [&](const Rich::SourceSnapshot& source, uint64_t revision)
    {
        Check(parser.TryBegin(source, revision, Rich::MarkdownProfile::RichMarkdown, std::nullopt) == Rich::MarkdownResult::Success,
              "the application begins its parse");
        for (size_t turn = 0u; parser.HasPendingPreparation(); ++turn)
        {
            Check(turn < kMaximumTurns, "the application's parse finishes");
            static_cast<void>(parser.Advance(4096u));
        }
        return parser.Published();
    };
    EditorScene scene(1u, nullptr, false, {text});
    auto* const editor = scene.editors[0];
    editor->SetReadOnly(true);
    const auto adopt = [&](const Rich::SourceSnapshot& source, uint64_t revision)
    {
        editor->SetViewMode(Rich::ViewMode::Source);
        scene.Settle(nullptr);
        Check(editor->SynchronizeReadOnlySourceSnapshot(source, {0u, 0u}), "the read-only view takes the application's snapshot");
        Check(editor->TryAdoptReadOnlyMarkdownSyntax(source, parse(source, revision)) == S_OK, "the read-only view adopts the application's parse");
        scene.Settle(nullptr);
        editor->SetViewMode(Rich::ViewMode::Rich);
        scene.Settle(nullptr);
    };
    const auto disclosures = [&]
    {
        std::vector<bool> expanded;
        if (const auto document = editor->GetAcknowledgedSemanticDocument(scene.view.Controls()))
            for (const auto& element : document->Elements())
                if (element.role == SemanticRole::Disclosure)
                    expanded.push_back(element.disclosureExpanded);
        return expanded;
    };
    adopt(primary.Snapshot(), 1u);
    {
        const auto document = editor->GetAcknowledgedSemanticDocument(scene.view.Controls());
        Check(document != nullptr, "the adopted syntax is built in the Rich view");
        const auto& elements = document->Elements();
        const auto found     = std::ranges::find_if(elements, [](const auto& value) { return value.role == SemanticRole::Disclosure; });
        Check(found != elements.end() && found->disclosureExpanded, "the disclosure starts open");
        Check(editor->SetSemanticDisclosure(scene.view.Controls(), document, static_cast<size_t>(found - elements.begin()), false), "the user collapses it");
    }
    scene.Settle(nullptr);
    Check(disclosures() == std::vector<bool>{false}, "the disclosure is collapsed");
    // The application appends to its document and parses the change incrementally, then the view adopts that parse.
    Check(primary.Replace(primary.Length(), primary.Length(), L"Appended paragraph.\n\n", {0u, 0u}), "the application appends");
    adopt(primary.Snapshot(), 2u);
    const auto states = disclosures();
    std::cout << "  W10.2 disclosure across an adoption after an append: " << (states.size() == 1u && ! states[0] ? "still collapsed" : "reopened") << '\n';
    Check(states == std::vector<bool>{false}, "a collapsed section stays collapsed across an adoption after a partial change");
}

// The scheduler replaced by another, not removed, while items are away: an unstarted item's work is taken back and its request
// continues in the new scheduler; a running one is left to finish alone and its request begins again there. The old
// scheduler's late completions wake nothing, and the view ends as cooperative preparation.
inline void TestSchedulerReplacedByAnotherWhileItemsAreAway()
{
    const auto expected = CooperativeFrames(2u, {});
    Worker worker;
    auto first  = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    auto second = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
    EditorScene scene(2u, first);
    Check(scene.Prepare() == S_FALSE && first->Held() == 2u, "both editors' parses wait in the first scheduler's items");
    auto items = first->Take(Order::Fifo);
    {
        StepGate gate;
        gate.Hold();
        first->Start(items[1]);
        gate.WaitForSteps(1u); // the second editor's item runs; the first editor's has not started
        const size_t wakes = scene.wakes;
        scene.view.Controls().SetWorkScheduler(second);
        Check(scene.view.NeedsPreparation() && scene.wakes > wakes, "replacing the scheduler wakes the waiting view");
        Check(scene.Prepare() == S_FALSE && second->submitted == 2u && second->Held() == 2u,
              "both requests go to the new scheduler: the unstarted item's work continues there, the running one's request begins again");
        gate.Release();
        worker.Wait();
    }
    const size_t wakes = scene.wakes;
    for (const auto& item : items)
        item->Complete(); // the first scheduler's late completions (the unstarted item was withdrawn and never runs)
    Check(scene.wakes == wakes && ! scene.view.NeedsPreparation(), "the replaced scheduler's late completions wake nothing");
    items.clear();
    scene.Settle(second.get());
    Check(first->submitted == 2u && first->AllSubmittedFreed(), "the first scheduler's items are freed once it lets them go");
    Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u, "a scheduler replaced while items are away ends as cooperative preparation");
    std::cout << "  W10.2 scheduler replaced by another while one item is unstarted and one runs: " << second->submitted << " items in the new one\n";
}

// An editor moved to another host while its item is away: to a host without a scheduler, or with the same scheduler. The view
// it arrives in ends as cooperative preparation of the same editor, and the item is freed.
inline void TestEditorMovedToAnotherHostWhileAnItemIsAway()
{
    const auto expected = []
    {
        EditorScene cooperative(0u, nullptr);
        auto editor = std::make_unique<DxUi::RichTextEditor>(LongDocument(0u));
        EditorScene::Configure(*editor);
        cooperative.view.Controls().SetRoot(std::move(editor));
        cooperative.Settle(nullptr);
        return Surface(cooperative.view);
    }();
    for (const bool sameScheduler : {false, true})
    {
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred);
        EditorScene from(1u, scheduler);
        EditorScene to(0u, sameScheduler ? scheduler : nullptr);
        Check(from.Prepare() == S_FALSE && scheduler->Held() == 1u, "the editor's parse waits in an item");
        auto moved = from.panel->TakeChild(0u);
        from.editors.clear();
        Check(moved != nullptr, "the editor leaves its host with its item away");
        to.view.Controls().SetRoot(std::move(moved));
        to.Settle(sameScheduler ? scheduler.get() : nullptr);
        from.Settle(nullptr);
        static_cast<void>(scheduler->RunAll(Order::Fifo)); // whatever is still held, late
        Check(! to.view.NeedsPreparation() && DifferingPixels(Surface(to.view), expected) == 0u,
              sameScheduler ? "an editor moved to a host with the same scheduler ends as cooperative preparation"
                            : "an editor moved to a host without a scheduler ends as cooperative preparation");
        Check(scheduler->AllSubmittedFreed(), "the moved editor's items are freed once the scheduler lets them go");
    }
    std::cout << "  W10.2 an editor moved to another host while its item is away ends as cooperative preparation\n";
}

// A scheduler whose destructor completes its outstanding items inline (with or without running them), destroyed inside
// SetWorkScheduler because the host held its last reference: the completions wake the editors, the work comes back, and the
// view ends as cooperative preparation.
inline void TestSchedulerDestructorCompletesItsItems()
{
    class CompletingScheduler final : public DxUi::IWorkScheduler
    {
    public:
        explicit CompletingScheduler(bool execute) noexcept : _execute(execute)
        {
        }
        CompletingScheduler(const CompletingScheduler&)            = delete;
        CompletingScheduler& operator=(const CompletingScheduler&) = delete;
        ~CompletingScheduler() override
        {
            for (const auto& item : _held)
            {
                if (_execute)
                    item->Execute();
                item->Complete();
            }
        }
        HRESULT Submit(std::shared_ptr<DxUi::WorkItem> item) noexcept override
        try
        {
            _held.push_back(std::move(item));
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        [[nodiscard]] size_t Held() const noexcept
        {
            return _held.size();
        }

    private:
        bool _execute;
        std::vector<std::shared_ptr<DxUi::WorkItem>> _held;
    };
    const auto expected = CooperativeFrames(2u, {});
    for (const bool execute : {false, true})
    {
        auto scheduler                                 = std::make_shared<CompletingScheduler>(execute);
        const std::weak_ptr<CompletingScheduler> alive = scheduler;
        EditorScene scene(2u, scheduler);
        Check(scene.Prepare() == S_FALSE && scheduler->Held() == 2u, "both parses wait in items");
        scheduler.reset(); // the host holds the last reference
        const size_t wakes = scene.wakes;
        scene.view.Controls().SetWorkScheduler(nullptr);
        Check(alive.expired() && scene.wakes > wakes && scene.view.NeedsPreparation(),
              "the scheduler is destroyed inside SetWorkScheduler, its destructor completes the items, and the view prepares again");
        scene.Settle(nullptr);
        Check(DifferingPixels(Surface(scene.view), expected.back()) == 0u,
              execute ? "a destructor that runs and completes its items ends as cooperative preparation"
                      : "a destructor that completes its items without running them ends as cooperative preparation");
    }
    std::cout << "  W10.2 a scheduler destructor that completes its items inline ends as cooperative preparation\n";
}

// Heading demotion before preparation completes (main 6af35f2a2, ErasePendingMarkdownHeading) with a deferred scheduler: a
// Backspace at a heading's title start, arriving while the request of the erasure before it waits in an item, demotes the
// heading exactly as without a scheduler; also after the scheduler was replaced while that item ran (the left item's
// publication stands until the fresh parser publishes, as a cooperative parser keeps its publication while it prepares).
inline void TestHeadingDemotionWithADeferredScheduler()
{
    // The heading sits in a long block quote, so reparsing an erasure in its title needs more than a first slice (and the
    // document stays below the editor's 65,536-unit cap).
    std::wstring text = L"> # Title\n";
    for (size_t line = 0u; line < 900u; ++line)
        text += L"> quoted line " + std::to_wstring(line) + L" with **strong** words and `code`.\n";
    constexpr size_t title = 4u;
    enum class Variant : uint8_t
    {
        Cooperative,
        Waiting,
        Replaced,
    };
    std::wstring reference;
    for (const Variant variant : {Variant::Cooperative, Variant::Waiting, Variant::Replaced})
    {
        const std::string name = variant == Variant::Cooperative ? "cooperative" : variant == Variant::Waiting ? "waiting" : "replaced";
        Check(text.size() < 65536u, "the heading demotion document stays below the editor's cap");
        Worker worker;
        auto scheduler = std::make_shared<TestScheduler>(Mode::Deferred, &worker);
        EditorScene scene(1u, variant == Variant::Cooperative ? nullptr : scheduler, false, {text});
        auto* const editor = scene.editors[0];
        auto& host         = scene.view.Controls();
        host.SetFocusControl(editor, false);
        scene.Settle(scheduler.get());
        editor->SetSelection({title + 1u, title + 1u});
        Check(editor->OnKeyDown(host, VK_BACK, 0u) && editor->GetText().starts_with(L"> # itle\n"),
              (name + ": Backspace erases the title's first letter").c_str());
        Check(scene.Prepare() == S_FALSE, (name + ": the erasure is not prepared in one turn").c_str());
        std::unique_ptr<StepGate> gate;
        std::vector<std::shared_ptr<DxUi::WorkItem>> items;
        if (variant != Variant::Cooperative)
            Check(scheduler->Held() == 1u, (name + ": the erasure's parse waits in an item").c_str());
        if (variant == Variant::Replaced)
        {
            items = scheduler->Take(Order::Fifo);
            gate  = std::make_unique<StepGate>();
            gate->Hold();
            scheduler->Start(items[0]);
            gate->WaitForSteps(1u);
            host.SetWorkScheduler(std::make_shared<TestScheduler>(Mode::Deferred));
            Check(scene.Prepare() == S_FALSE, (name + ": the request begins again on a fresh parser for the new scheduler").c_str());
        }
        Check(! editor->GetAcknowledgedSemanticDocument(host), (name + ": the boundary Backspace arrives before the erasure is prepared").c_str());
        const bool handled       = editor->OnKeyDown(host, VK_BACK, 0u);
        const std::wstring after = editor->GetText();
        std::string start;
        for (size_t index = 0u; index < after.size() && index < 6u; ++index)
            start += after[index] < 0x80 ? static_cast<char>(after[index]) : '?';
        std::cout << "  W10.2 heading demotion (" << name << "): handled " << handled << ", starts '" << start << "'\n";
        if (variant == Variant::Cooperative)
        {
            Check(handled && after.starts_with(L"> itle\n"), "cooperative: the boundary Backspace demotes the heading");
            reference = after;
        }
        else
            Check(handled && after == reference, (name + ": the boundary Backspace demotes the heading exactly as cooperative preparation does").c_str());
        if (gate)
        {
            gate->Release();
            worker.Wait();
            items[0]->Complete();
        }
        host.SetWorkScheduler(nullptr);
        scene.Settle(nullptr);
    }
}

// Runs every test, or only the one named `only` (its function name without "Test").
inline void RunAll(std::wstring_view only = {})
{
    struct Entry
    {
        std::wstring_view name;
        void (*run)();
    };
    constexpr std::array tests{
        Entry{L"CancelledItemStopsAtItsNextStep", &TestCancelledItemStopsAtItsNextStep},
        Entry{L"ItemRunsWhileOwnerPrepares", &TestItemRunsWhileOwnerPrepares},
        Entry{L"StaleResultsAreNeverPublished", &TestStaleResultsAreNeverPublished},
        Entry{L"TeardownWhileItemsAreOutstanding", &TestTeardownWhileItemsAreOutstanding},
        Entry{L"MisbehavingSchedulers", &TestMisbehavingSchedulers},
        Entry{L"EveryCompletionOrderMatchesCooperative", &TestEveryCompletionOrderMatchesCooperative},
        Entry{L"PrepareInteractionKeepsWaitingContent", &TestPrepareInteractionKeepsWaitingContent},
        Entry{L"SourceViewResumesWhenTheSchedulerIsRemoved", &TestSourceViewResumesWhenTheSchedulerIsRemoved},
        Entry{L"CapturedGestureOverWaitingContentIsCancelled", &TestCapturedGestureOverWaitingContentIsCancelled},
        Entry{L"SetWorkSchedulerOffTheOwnerThread", &TestSetWorkSchedulerOffTheOwnerThread},
        Entry{L"DisclosureSurvivesNoParserReplacement", &TestDisclosureSurvivesNoParserReplacement},
        Entry{L"RoundTrips", &TestRoundTrips},
        Entry{L"EditMidRequestRunsItsFirstSliceOnTheOwner", &TestEditMidRequestRunsItsFirstSliceOnTheOwner},
        Entry{L"CompletionDuringTheWalkIsNotSwallowed", &TestCompletionDuringTheWalkIsNotSwallowed},
        Entry{L"AbandonedItemReleasesItsWorkOnTheOwner", &TestAbandonedItemReleasesItsWorkOnTheOwner},
        Entry{L"ItemLetGoInsideSubmitReleasesItsWorkOnTheOwner", &TestItemLetGoInsideSubmitReleasesItsWorkOnTheOwner},
        Entry{L"EditInsideSubmitAfterItsItemRanToItsEnd", &TestEditInsideSubmitAfterItsItemRanToItsEnd},
        Entry{L"RefusedAdoptionWhileAnItemRunsDropsDisclosureStates", &TestRefusedAdoptionWhileAnItemRunsDropsDisclosureStates},
        Entry{L"DisclosureSurvivesAdoptionAfterPartialChange", &TestDisclosureSurvivesAdoptionAfterPartialChange},
        Entry{L"SchedulerReplacedByAnotherWhileItemsAreAway", &TestSchedulerReplacedByAnotherWhileItemsAreAway},
        Entry{L"EditorMovedToAnotherHostWhileAnItemIsAway", &TestEditorMovedToAnotherHostWhileAnItemIsAway},
        Entry{L"SchedulerDestructorCompletesItsItems", &TestSchedulerDestructorCompletesItsItems},
        Entry{L"HeadingDemotionWithADeferredScheduler", &TestHeadingDemotionWithADeferredScheduler},
        Entry{L"Fx8ScheduledMatchesCooperative", &TestFx8ScheduledMatchesCooperative},
    };
    bool ran = false;
    for (const Entry& entry : tests)
        if (only.empty() || only == entry.name)
        {
            entry.run();
            ran = true;
        }
    Check(ran, "the borrowed scheduler test named on the command line exists");
}
} // namespace BorrowedSchedulerTests
