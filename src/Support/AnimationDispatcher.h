#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

#pragma warning(push)
// Windows headers: C4710 (not inlined), C4711 (auto inline), C4514 (unreferenced inline)
#pragma warning(disable : 4710 4711 4514)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma warning(pop)

#include "Diagnostics.h"
#include "Trace.h"
#include "WorkCounters.h"
#include <DxUi/Failure.h>
#include <DxUi/FrameRuntime.h>

#pragma warning(push)
// WIL: C4625 (copy ctor deleted), C4626 (copy assign deleted), C5026 (move ctor deleted), C5027 (move assign deleted)
#pragma warning(disable : 4625 4626 5026 5027 28182)
#include <wil/resource.h>
#include <wil/win32_helpers.h>
#pragma warning(pop)

namespace DxUi::Ui
{
// The UI thread's native wake source (W3.1). Two kinds of subscriber share one message-only window:
//  - a tick subscriber (Subscribe) is ticked on every frame until its callback returns false;
//  - a schedule subscriber (SubscribeSchedule; one per attached native ControlHost) names the next wake it needs:
//    none, every frame (Continuous) or once its deadline is due (Deadline). Its callback runs at that wake and returns
//    the next one; Reschedule changes it between wakes.
// One periodic timer runs only while some subscriber needs every frame; otherwise one coalescable one-shot timer is armed
// for the earliest deadline across the thread's subscribers, and nothing is armed when nobody waits. A paced native host
// (W3.6) takes its every-frame wakes from its own swap chain instead and does not ask for the periodic timer. The clock:
// while the periodic timer runs, the timeline advances by smoothed frame deltas from the real time of its first tick (no
// phantom first frame); while paced hosts animate, their frames advance it to each frame's predicted present time;
// otherwise it is GetTickCount64. It never reads less than a value it gave out before.
class AnimationDispatcher final
{
private:
    struct TickTiming
    {
        uint64_t rawDeltaUs      = 0u;
        uint64_t callbackDeltaUs = 0u;
        uint64_t legacyGapMs     = 0u;
        bool legacyOverrun       = false;
    };

public:
    enum class WakeKind : uint8_t
    {
        None,
        Continuous,
        Deadline,
    };
    struct Wake final
    {
        WakeKind kind      = WakeKind::None;
        uint64_t dueTickMs = 0u;
    };

    using TickCallback     = bool (*)(void* context, uint64_t nowTickMs) noexcept;
    using ScheduleCallback = Wake (*)(void* context, uint64_t nowTickMs) noexcept;

    AnimationDispatcher() noexcept = default;
    // Thread-local destruction (thread or process exit) may find a window that a host left behind. Drop every subscriber
    // without calling it and stop the timers first, so the window's teardown messages run no DxUi work (WndProcThunk).
    ~AnimationDispatcher()
    {
        // From here on the thread has no dispatcher: a host detached later on this thread (a static host destroyed after
        // the thread's thread-local objects) finds none through TryGetInstance and has nothing to leave.
        t_destroyed = true;
        _subscriptions.clear();
        _pendingAdds.clear();
        if (_hwnd)
        {
            KillTimer(_hwnd.get(), kTimerId);
            KillTimer(_hwnd.get(), kDeadlineTimerId);
            SetWindowLongPtrW(_hwnd.get(), GWLP_USERDATA, 0);
        }
    }

    AnimationDispatcher(const AnimationDispatcher&)            = delete;
    AnimationDispatcher(AnimationDispatcher&&)                 = delete;
    AnimationDispatcher& operator=(const AnimationDispatcher&) = delete;
    AnimationDispatcher& operator=(AnimationDispatcher&&)      = delete;

    [[nodiscard]] static AnimationDispatcher& GetInstance() noexcept
    {
        // Window-mode hosts are UI-thread scoped and detach before thread shutdown.
        static thread_local AnimationDispatcher instance;
        return instance;
    }

    // The thread's dispatcher, or null once thread-local destruction has destroyed it (never constructs one again).
    [[nodiscard]] static AnimationDispatcher* TryGetInstance() noexcept
    {
        return t_destroyed ? nullptr : &GetInstance();
    }

    // One monotonic clock for every wake: the periodic timeline while the periodic timer runs, else uptime less the time
    // the timeline lost to hitch clamping, so the clock never jumps when the periodic timer stops or starts and deadlines
    // computed on either side keep their place.
    [[nodiscard]] uint64_t GetCurrentTickMs() const noexcept
    {
        if (! _clockEpoch)
            return IdleTickMs();
        if (IsPeriodicTimerRunning() || _pacedTimelines == 0u)
            return (std::max)(_clockEpoch->lastTickMs, _floorTickMs);
        return ReadPacedClock(_clock.Now());
    }

    // Whether GetCurrentTickMs reads `tickMs` because it holds at the last periodic tick: while the periodic timer runs,
    // every reading between two ticks is the earlier tick's time (W8.2 dates a deferral read so at the next wake).
    [[nodiscard]] bool HoldsAtPeriodicTick(uint64_t tickMs) const noexcept
    {
        return _clockEpoch.has_value() && IsPeriodicTimerRunning() && tickMs == (std::max)(_clockEpoch->lastTickMs, _floorTickMs);
    }

    // Native frame pacing (W3.6). While a paced host animates, its frames advance the same timeline as the periodic timer,
    // to the compositor's predicted present time instead of the time the tick runs. The timeline stays monotonic: a paced
    // sample may run up to one frame ahead of uptime, and the idle clock never reads less than the last sample.
    void BeginPacedTimeline() noexcept
    {
        ++_pacedTimelines;
    }
    void EndPacedTimeline() noexcept
    {
        if (_pacedTimelines == 0u)
            return;
        if (--_pacedTimelines == 0u && ! IsPeriodicTimerRunning())
            ResetClock();
    }
    struct PacedSample final
    {
        uint64_t tickMs    = 0u;    // the animation sample on the timeline
        uint64_t sampleQpc = 0u;    // the QueryPerformanceCounter time the sample stands for
        bool clamped       = false; // the hitch clamp shortened this step
    };
    // Advances the timeline to `presentQpc`, the time the frame being prepared is predicted to be shown. The first paced
    // frame after idle starts the timeline at the real time it runs, as the periodic timer's first tick does; a step longer
    // than the hitch clamp is clamped.
    [[nodiscard]] PacedSample AdvancePacedTimeline(uint64_t presentQpc, uint64_t periodUs = 0u) noexcept
    {
        if (! _clockEpoch)
        {
            const uint64_t epochMs = IdleTickMs();
            _clockEpoch.emplace(TickClockEpoch{epochMs, 0u, epochMs, _clock.Now()});
        }
        AdoptPublishedClockFloor();
        const DxUi::FrameTimestamp target{presentQpc <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)()) ? static_cast<int64_t>(presentQpc)
                                                                                                                     : (std::numeric_limits<int64_t>::max)()};
        const uint64_t rawDeltaUs = _clock.ElapsedUs(_clockEpoch->lastTickTimestamp, target);
        const TickTiming timing   = ComputeTickTiming(rawDeltaUs);
        // The same frame-timing metrics as a periodic tick, against the compositor's period when it reported one.
        Debug::Perf::EmitDurationUs(L"dxui.animation.tick_delta_us", timing.rawDeltaUs);
        Debug::Perf::EmitDurationUs(L"dxui.animation.jitter_us",
                                    AbsoluteDifference(timing.rawDeltaUs, periodUs != 0u ? periodUs : _frameBudget.refreshPeriodUs));
        PacedSample sample{};
        // A sample shorter than the raw step, or a target older than the published time, does not represent that target.
        sample.clamped   = timing.callbackDeltaUs < rawDeltaUs || target.qpc < _clockEpoch->lastTickTimestamp.qpc;
        sample.tickMs    = AddElapsedTickUs(timing.callbackDeltaUs);
        sample.sampleQpc = presentQpc;
        if (sample.clamped)
        {
            LARGE_INTEGER frequency{};
            static_cast<void>(QueryPerformanceFrequency(&frequency));
            const uint64_t freq    = frequency.QuadPart > 0 ? static_cast<uint64_t>(frequency.QuadPart) : 0u;
            const uint64_t baseQpc = _clockEpoch->lastTickTimestamp.qpc > 0 ? static_cast<uint64_t>(_clockEpoch->lastTickTimestamp.qpc) : 0u;
            uint64_t ticksDelta    = 0u;
            if (freq != 0u && timing.callbackDeltaUs != 0u)
            {
                if (timing.callbackDeltaUs <= (std::numeric_limits<uint64_t>::max)() / freq)
                    ticksDelta = (timing.callbackDeltaUs * freq) / 1'000'000u;
                else
                {
                    const uint64_t whole = timing.callbackDeltaUs / 1'000'000u;
                    const uint64_t rem   = timing.callbackDeltaUs % 1'000'000u;
                    const uint64_t hi    = whole <= (std::numeric_limits<uint64_t>::max)() / freq ? whole * freq : (std::numeric_limits<uint64_t>::max)();
                    const uint64_t lo =
                        rem <= (std::numeric_limits<uint64_t>::max)() / freq ? (rem * freq) / 1'000'000u : (std::numeric_limits<uint64_t>::max)();
                    ticksDelta = SaturatingAdd(hi, lo);
                }
            }
            sample.sampleQpc = SaturatingAdd(baseQpc, ticksDelta);
        }
        _clockEpoch->lastTickMs = sample.tickMs;
        _lastTickRealMs         = GetTickCount64();
        if (target.qpc > _clockEpoch->lastTickTimestamp.qpc)
            _clockEpoch->lastTickTimestamp = target;
        return sample;
    }

    void RetainIdleWindow() noexcept
    {
        _retainIdleWindow = true;
    }

    void RetireIdleWindow() noexcept
    {
        _retainIdleWindow = false;
        if (! IsTicking())
            EnsureTimerState();
    }

    void Shutdown() noexcept
    {
        StopTimer();
        StopDeadlineTimer();
        ++_dispatchEpoch;
        _subscriptions.clear();
        _pendingAdds.clear();
        // Identifiers keep counting: an owner still holding one from before finds nothing rather than a new subscriber.
        _runState = RunState::Stopped;
        _clockEpoch.reset();
        _pacedTimelines = 0u;
        _hwnd.reset();
    }

    // A tick subscriber: ticked on every frame until its callback returns false.
    [[nodiscard]] uint64_t Subscribe(TickCallback callback, void* context) noexcept
    {
        if (! callback)
            return 0;
        Subscription entry{};
        entry.tick = callback;
        entry.wake = Wake{WakeKind::Continuous, 0u};
        return Add(entry, context);
    }

    // A schedule subscriber: woken as its Wake asks, never removed by its callback. The owner unsubscribes it.
    [[nodiscard]] uint64_t SubscribeSchedule(ScheduleCallback callback, void* context, Wake wake) noexcept
    {
        if (! callback)
            return 0;
        Subscription entry{};
        entry.schedule = callback;
        entry.wake     = wake;
        return Add(entry, context);
    }

    // Changes what a schedule subscriber waits for. A change made during a wake takes effect when the wake ends.
    void Reschedule(uint64_t id, Wake wake) noexcept
    {
        if (id == 0u)
            return;
        Subscription* const entry = Find(id);
        if (! entry || (entry->wake.kind == wake.kind && entry->wake.dueTickMs == wake.dueTickMs))
            return;
        entry->wake = wake;
        if (! IsTicking())
            EnsureTimerState();
    }

    [[nodiscard]] bool IsSubscribed(uint64_t id) noexcept
    {
        return id != 0u && Find(id) != nullptr;
    }

    void Unsubscribe(uint64_t id) noexcept
    {
        if (id == 0)
        {
            return;
        }

        MarkPendingRemove(_subscriptions, id);
        MarkPendingRemove(_pendingAdds, id);

        if (! IsTicking())
        {
            GarbageCollect();
            EnsureTimerState();
        }
    }

#if DXUI_ENABLE_DIAGNOSTICS
    [[nodiscard]] size_t DebugGetActiveSubscriptionCountForTest() const noexcept
    {
        return CountActiveSubscriptions(_subscriptions) + CountActiveSubscriptions(_pendingAdds);
    }
    // Whether the periodic (every-frame) timer or the one-shot deadline timer is armed, and the deadline it is armed for.
    [[nodiscard]] bool DebugIsPeriodicTimerRunningForTest() const noexcept
    {
        return IsPeriodicTimerRunning();
    }
    [[nodiscard]] bool DebugIsDeadlineTimerArmedForTest() const noexcept
    {
        return _deadlineArmed;
    }
    [[nodiscard]] uint64_t DebugGetArmedDeadlineTickMsForTest() const noexcept
    {
        return _armedDeadlineTickMs;
    }
    // Paced native hosts advancing the timeline (W3.6).
    [[nodiscard]] uint32_t DebugGetPacedTimelineCountForTest() const noexcept
    {
        return _pacedTimelines;
    }
    struct DebugTimingForTest
    {
        uint64_t callbackDeltaUs = 0u;
        uint64_t legacyGapMs     = 0u;
        bool legacyOverrun       = false;
    };

    [[nodiscard]] uint64_t DebugGetTargetFrameUsForTest() const noexcept
    {
        return _frameBudget.refreshPeriodUs;
    }

    [[nodiscard]] uint64_t DebugGetHitchClampUsForTest() const noexcept
    {
        return _frameBudget.hitchClampUs;
    }

    [[nodiscard]] DebugTimingForTest DebugComputeTimingForTest(uint64_t rawDeltaUs) noexcept
    {
        const TickTiming timing = ComputeTickTiming(rawDeltaUs);
        return DebugTimingForTest{
            timing.callbackDeltaUs,
            timing.legacyGapMs,
            timing.legacyOverrun,
        };
    }

    [[nodiscard]] uint64_t DebugReadClockForTest(DxUi::FrameTimestamp timestamp) const noexcept
    {
        return ReadPacedClock(timestamp);
    }

    [[nodiscard]] uint64_t DebugAdvancePeriodicClockForTest(DxUi::FrameTimestamp timestamp) noexcept
    {
        return AdvancePeriodicClock(timestamp);
    }
#endif

private:
    static constexpr wchar_t kWindowClassName[] = L"DxUi.AnimationDispatcher";
    static constexpr UINT_PTR kTimerId          = 1;
    static constexpr UINT_PTR kDeadlineTimerId  = 2;
    static constexpr UINT kFrameIntervalMs      = 8u;
    // GetTickCount64 advances in steps of up to one system tick (15.6 ms), so a one-shot timer armed for exactly the
    // remaining time can wake while the clock still reads a little before the deadline. Arming one tick later makes
    // the wake see the deadline as due instead of costing a second wake.
    static constexpr uint64_t kDeadlineSlackMs = 16u;
    static constexpr uint64_t kTargetFrameUs   = 1'000'000u / 120u;
    static constexpr uint64_t kHitchClampUs    = 50'000u;

    struct Subscription
    {
        uint64_t id               = 0;
        TickCallback tick         = nullptr;
        ScheduleCallback schedule = nullptr;
        void* context             = nullptr;
        Wake wake{};
        bool pendingRemove = false;
    };

    [[nodiscard]] uint64_t Add(Subscription entry, void* context) noexcept
    {
        const Failure::Scope failureScope;
        EnsureWindow();
        if (! _hwnd)
        {
            return 0;
        }

        entry.id            = _nextSubscriptionId;
        entry.context       = context;
        entry.pendingRemove = false;
        _nextSubscriptionId += 1u;

        if (IsTicking())
        {
            _pendingAdds.push_back(entry);
        }
        else
        {
            _subscriptions.push_back(entry);
            EnsureTimerState();
        }
        return entry.id;
    }

    [[nodiscard]] Subscription* Find(uint64_t id) noexcept
    {
        for (auto& entry : _subscriptions)
            if (entry.id == id && ! entry.pendingRemove)
                return &entry;
        for (auto& entry : _pendingAdds)
            if (entry.id == id && ! entry.pendingRemove)
                return &entry;
        return nullptr;
    }

    static void MarkPendingRemove(std::vector<Subscription>& list, uint64_t id) noexcept
    {
        for (auto& entry : list)
        {
            if (entry.id == id)
            {
                entry.pendingRemove = true;
                return;
            }
        }
    }

    [[nodiscard]] static bool IsActive(const Subscription& entry) noexcept
    {
        return ! entry.pendingRemove && (entry.tick != nullptr || entry.schedule != nullptr);
    }

    [[nodiscard]] static uint64_t AbsoluteDifference(uint64_t lhs, uint64_t rhs) noexcept
    {
        return lhs >= rhs ? lhs - rhs : rhs - lhs;
    }

    [[nodiscard]] static size_t CountActiveSubscriptions(const std::vector<Subscription>& list) noexcept
    {
        size_t count = 0u;
        for (const auto& entry : list)
        {
            if (IsActive(entry))
            {
                ++count;
            }
        }

        return count;
    }

    [[nodiscard]] uint64_t AddElapsedTickUs(uint64_t deltaUs) noexcept
    {
        _clockEpoch->elapsedTickUs = SaturatingAdd(_clockEpoch->elapsedTickUs, deltaUs);
        return SaturatingAdd(_clockEpoch->tickEpochMs, _clockEpoch->elapsedTickUs / 1'000u);
    }

    [[nodiscard]] static constexpr uint64_t SaturatingAdd(uint64_t value, uint64_t delta) noexcept
    {
        constexpr auto maximum = std::numeric_limits<uint64_t>::max();
        return value + (std::min)(delta, maximum - value);
    }

    [[nodiscard]] uint64_t ReadPacedClock(DxUi::FrameTimestamp now) const noexcept
    {
        // Between paced samples the clock runs from the last sample at real time, so deadlines still come due.
        const uint64_t sinceUs = SaturatingAdd(_clockEpoch->elapsedTickUs % 1'000u, _clock.ElapsedUs(_clockEpoch->lastTickTimestamp, now));
        const uint64_t tickMs  = SaturatingAdd(_clockEpoch->lastTickMs, sinceUs / 1'000u);
        if (tickMs > _floorTickMs)
        {
            _floorTickMs          = tickMs;
            _floorTickRemainderUs = sinceUs % 1'000u;
            _floorTickTimestamp   = now;
        }
        return _floorTickMs;
    }

    void AdoptPublishedClockFloor() noexcept
    {
        if (! _clockEpoch || _floorTickMs <= _clockEpoch->lastTickMs)
            return;
        // An intervening clock read already published the real time since the last frame. Move both the
        // accumulator and its anchor there, including the fraction the millisecond reading could not publish.
        _clockEpoch->tickEpochMs       = _floorTickMs;
        _clockEpoch->elapsedTickUs     = _floorTickRemainderUs;
        _clockEpoch->lastTickMs        = _floorTickMs;
        _clockEpoch->lastTickTimestamp = _floorTickTimestamp;
    }

    [[nodiscard]] TickTiming ComputeTickTiming(uint64_t rawDeltaUs) noexcept
    {
        const uint64_t callbackDeltaUs = _clock.SmoothDeltaUs(rawDeltaUs, _frameBudget);
        const uint64_t legacyGapMs     = rawDeltaUs / 1'000u;
        return TickTiming{
            rawDeltaUs,
            callbackDeltaUs,
            legacyGapMs,
            legacyGapMs > 20u,
        };
    }

    // The window procedure enters DxUi work only under an active failure scope. Its own teardown (WM_DESTROY and
    // WM_NCDESTROY, including the destruction of a window left alive until thread-local destruction) and a timer message
    // that arrives after the module's failure host has gone do allocation-free, callback-free cleanup without one, so a
    // window outliving its hosts can never turn an ordinary thread or process exit into a MissingHost failure.
    static LRESULT CALLBACK WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) noexcept
    {
        if (msg == WM_NCCREATE)
        {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lp);
            auto* self     = static_cast<AnimationDispatcher*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }

        auto* self = reinterpret_cast<AnimationDispatcher*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCDESTROY)
        {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            if (self)
                self->OnWindowDestroyed();
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        if (msg != WM_TIMER)
            return DefWindowProcW(hwnd, msg, wp, lp);

        const Failure::Scope failureScope(std::nothrow);
        if (! self || ! failureScope.IsActive())
        {
            KillTimer(hwnd, static_cast<UINT_PTR>(wp));
            // The timer is gone: say so, so a later subscriber (a failure host installed again) arms it again.
            if (self)
                self->OnTimerKilledWithoutHost(static_cast<UINT_PTR>(wp));
            return 0;
        }
        const auto timerId = static_cast<UINT_PTR>(wp);
        if (timerId == kTimerId || timerId == kDeadlineTimerId)
        {
            self->OnTimerTick(timerId == kDeadlineTimerId);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    void OnTimerKilledWithoutHost(UINT_PTR timerId) noexcept
    {
        if (timerId == kTimerId)
        {
            _runState = IsTicking() ? RunState::TickingFromStopped : RunState::Stopped;
            ResetClock();
        }
        else if (timerId == kDeadlineTimerId)
        {
            _deadlineArmed       = false;
            _armedDeadlineTickMs = 0u;
        }
    }

    void OnWindowDestroyed() noexcept
    {
        _runState      = IsTicking() ? RunState::TickingFromStopped : RunState::Stopped;
        _deadlineArmed = false;
        ResetClock();
        _hwnd.release();
    }

    void EnsureWindow() noexcept
    {
        if (_hwnd && IsWindow(_hwnd.get()))
        {
            return;
        }

        const HINSTANCE instance = wil::GetModuleInstanceHandle();
        WNDCLASSEXW wc{};
        wc.cbSize        = sizeof(wc);
        wc.lpfnWndProc   = &AnimationDispatcher::WndProcThunk;
        wc.hInstance     = instance;
        wc.lpszClassName = kWindowClassName;
        // The class belongs to this archive's consuming module. Multiple UI threads may
        // register it concurrently; an existing registration needs no shared atom cache.
        if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        {
            return;
        }

        HWND hwnd = CreateWindowExW(0, kWindowClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, instance, this);

        if (! hwnd)
        {
            return;
        }

        _hwnd.reset(hwnd);
        _runState      = IsTicking() ? RunState::TickingFromStopped : RunState::Stopped;
        _deadlineArmed = false;
    }

    // Uptime less what the timeline lost to hitch clamping, never less than the last tick the timeline gave out.
    [[nodiscard]] uint64_t IdleTickMs() const noexcept
    {
        const uint64_t uptime = GetTickCount64();
        return (std::max)(uptime > _lagMs ? uptime - _lagMs : 0u, _floorTickMs);
    }

    void ResetClock() noexcept
    {
        // Keep what the timeline lost to hitch clamping, so the idle clock continues from the last periodic tick. A paced
        // timeline may stand ahead of uptime by up to a frame: the idle clock then holds at its last sample until uptime
        // catches up, so no tick ever reads an earlier time than one before it.
        if (_clockEpoch)
        {
            _lagMs       = _lastTickRealMs > _clockEpoch->lastTickMs ? _lastTickRealMs - _clockEpoch->lastTickMs : 0u;
            _floorTickMs = (std::max)(_floorTickMs, _clockEpoch->lastTickMs);
            _clockEpoch.reset();
        }
    }

    void EnsureTimerRunning() noexcept
    {
        if (IsPeriodicTimerRunning() || ! _hwnd)
        {
            return;
        }

        const UINT_PTR timer = SetCoalescableTimer(_hwnd.get(), kTimerId, kFrameIntervalMs, nullptr, TIMERV_DEFAULT_COALESCING);
        if (timer != 0)
        {
            _runState = IsTicking() ? RunState::TickingFromPeriodic : RunState::PeriodicArmed;
        }
    }

    void StopTimer() noexcept
    {
        if (IsPeriodicTimerRunning() && _hwnd)
        {
            KillTimer(_hwnd.get(), kTimerId);
        }
        _runState = IsTicking() ? RunState::TickingFromStopped : RunState::Stopped;
        // A paced host still advances the timeline: it keeps running until the last one ends it.
        if (_pacedTimelines == 0u)
            ResetClock();
    }

    void StopDeadlineTimer() noexcept
    {
        if (_deadlineArmed && _hwnd)
        {
            KillTimer(_hwnd.get(), kDeadlineTimerId);
        }
        _deadlineArmed       = false;
        _armedDeadlineTickMs = 0u;
    }

    void ArmDeadlineTimer(uint64_t dueTickMs) noexcept
    {
        if (! _hwnd || (_deadlineArmed && _armedDeadlineTickMs == dueTickMs))
        {
            return;
        }
        const uint64_t nowTickMs = GetCurrentTickMs();
        const uint64_t delayMs   = dueTickMs > nowTickMs ? SaturatingAdd(dueTickMs - nowTickMs, kDeadlineSlackMs) : 0u;
        const UINT elapseMs      = static_cast<UINT>((std::min)(delayMs, static_cast<uint64_t>(USER_TIMER_MAXIMUM)));
        if (SetCoalescableTimer(_hwnd.get(), kDeadlineTimerId, elapseMs, nullptr, TIMERV_DEFAULT_COALESCING) != 0)
        {
            _deadlineArmed       = true;
            _armedDeadlineTickMs = dueTickMs;
        }
    }

    // One timer arrangement for every subscriber of the thread: the periodic timer while any of them needs every frame,
    // else the deadline timer for the earliest deadline, else nothing (and the window goes when nobody is subscribed).
    void EnsureTimerState() noexcept
    {
        if (_subscriptions.empty() && _pendingAdds.empty())
        {
            StopTimer();
            StopDeadlineTimer();
            // Native hosts keep the window warm between gestures. The final host
            // releases it while the module and process failure reporter are alive.
            // A tick that detaches its host reaches this point only after callbacks.
            if (! _retainIdleWindow)
                _hwnd.reset();
            return;
        }

        bool continuous      = false;
        bool hasDeadline     = false;
        uint64_t earliestDue = 0u;
        const auto visit     = [&](const std::vector<Subscription>& list) noexcept
        {
            for (const auto& entry : list)
            {
                if (! IsActive(entry))
                    continue;
                if (entry.wake.kind == WakeKind::Continuous)
                    continuous = true;
                else if (entry.wake.kind == WakeKind::Deadline && (! hasDeadline || entry.wake.dueTickMs < earliestDue))
                {
                    hasDeadline = true;
                    earliestDue = entry.wake.dueTickMs;
                }
            }
        };
        visit(_subscriptions);
        visit(_pendingAdds);

        if (continuous)
        {
            // Every periodic tick also serves the deadlines that have come due.
            StopDeadlineTimer();
            EnsureTimerRunning();
            return;
        }
        StopTimer();
        if (hasDeadline)
            ArmDeadlineTimer(earliestDue);
        else
            StopDeadlineTimer();
    }

    void GarbageCollect() noexcept
    {
        std::erase_if(_subscriptions, [](const Subscription& entry) noexcept { return ! IsActive(entry); });
        std::erase_if(_pendingAdds, [](const Subscription& entry) noexcept { return ! IsActive(entry); });
    }

    void AppendPendingAdds() noexcept
    {
        if (_pendingAdds.empty())
        {
            return;
        }

        _subscriptions.reserve(_subscriptions.size() + _pendingAdds.size());
        for (const auto& entry : _pendingAdds)
        {
            if (IsActive(entry))
            {
                _subscriptions.push_back(entry);
            }
        }

        _pendingAdds.clear();
    }

    [[nodiscard]] uint64_t AdvancePeriodicClock() noexcept
    {
        return AdvancePeriodicClock(_clock.Now());
    }

    [[nodiscard]] uint64_t AdvancePeriodicClock(const DxUi::FrameTimestamp timestamp) noexcept
    {
        const bool hadPreviousTick = _clockEpoch.has_value();
        if (! _clockEpoch)
        {
            // The first tick after idle starts the timeline at the real time it runs: no frame is assumed to have passed.
            // On the idle clock's base, so starting the periodic timer never moves the clock either.
            const uint64_t epochMs = IdleTickMs();
            _clockEpoch.emplace(TickClockEpoch{epochMs, 0u, epochMs, timestamp});
        }

        AdoptPublishedClockFloor();
        const uint64_t rawDeltaUs = hadPreviousTick ? _clock.ElapsedUs(_clockEpoch->lastTickTimestamp, timestamp) : 0u;
        const TickTiming timing   = ComputeTickTiming(rawDeltaUs);
        const uint64_t now        = AddElapsedTickUs(timing.callbackDeltaUs);
        if (hadPreviousTick)
        {
            Debug::Perf::EmitDurationUs(L"dxui.animation.tick_delta_us", timing.rawDeltaUs);
            Debug::Perf::EmitDurationUs(L"dxui.animation.jitter_us", AbsoluteDifference(timing.rawDeltaUs, _frameBudget.refreshPeriodUs));
            Debug::Perf::EmitValue(L"dxui.animation.tick_gap_ms", timing.legacyGapMs);
            if (timing.legacyOverrun)
            {
                Debug::Perf::EmitCounter(L"dxui.animation.tick_overrun");
            }
        }
        _clockEpoch->lastTickMs = now;
        _lastTickRealMs         = GetTickCount64();
        // A paced frame may have advanced the timeline to a present time still ahead: never step the timestamp back.
        if (timestamp.qpc > _clockEpoch->lastTickTimestamp.qpc)
            _clockEpoch->lastTickTimestamp = timestamp;
        return now;
    }

    void OnTimerTick(bool deadlineTimer) noexcept
    {
        const Failure::Scope failureScope;
        // A callback running a modal loop dispatches the next timer messages: those wakes are refused (about one per
        // periodic interval) until the callback returns, and the wake in progress arranges the timers when it ends.
        if (IsTicking())
        {
            if (deadlineTimer && _hwnd)
            {
                KillTimer(_hwnd.get(), kDeadlineTimerId);
                _deadlineArmed       = false;
                _armedDeadlineTickMs = 0u;
            }
            return;
        }
        if (deadlineTimer)
        {
            // One-shot: the arrangement after this wake arms the next deadline, if any.
            ++::DxUi::Detail::Work().wakes.deadlineTimer;
            if (_hwnd)
                KillTimer(_hwnd.get(), kDeadlineTimerId);
            _deadlineArmed       = false;
            _armedDeadlineTickMs = 0u;
            if (::DxUi::Detail::Trace::Listening()) [[unlikely]]
                ::DxUi::Detail::Trace::Wake(::DxUi::Detail::Trace::WakeSource::AnimationTimer);
        }
        else
        {
            ++::DxUi::Detail::Work().wakes.animationTimer;
            if (::DxUi::Detail::Trace::Listening()) [[unlikely]]
                ::DxUi::Detail::Trace::Wake(::DxUi::Detail::Trace::WakeSource::AnimationTimer);
        }
        if (_subscriptions.empty())
        {
            GarbageCollect();
            AppendPendingAdds();
            EnsureTimerState();
            return;
        }

        // A deadline wake reads the idle clock; a periodic tick advances the frame timeline.
        const uint64_t now = (deadlineTimer && ! IsPeriodicTimerRunning()) ? GetCurrentTickMs() : AdvancePeriodicClock();

        const uint64_t epoch = _dispatchEpoch;
        _runState            = (_runState == RunState::PeriodicArmed) ? RunState::TickingFromPeriodic : RunState::TickingFromStopped;
        // Index loop: a callback may unsubscribe (marking entries), subscribe (deferred to _pendingAdds), or Shutdown()
        // (bumping _dispatchEpoch and clearing subscriptions; exit immediately so newer post-Shutdown work stays intact).
        for (size_t index = 0u; _dispatchEpoch == epoch && index < _subscriptions.size(); ++index)
        {
            Subscription& entry = _subscriptions[index];
            if (! IsActive(entry))
            {
                continue;
            }
            if (entry.tick)
            {
                const TickCallback callback = entry.tick;
                void* const context         = entry.context;
                const uint64_t id           = entry.id;
                const bool keep             = callback(context, now);
                if (_dispatchEpoch != epoch)
                    return;
                if (! keep)
                    MarkPendingRemove(_subscriptions, id);
                continue;
            }
            const bool due = entry.wake.kind == WakeKind::Continuous || (entry.wake.kind == WakeKind::Deadline && entry.wake.dueTickMs <= now);
            if (! due)
                continue;
            const ScheduleCallback callback = entry.schedule;
            void* const context             = entry.context;
            const uint64_t id               = entry.id;
            const Wake next                 = callback(context, now);
            if (_dispatchEpoch != epoch)
                return;
            // The vector may have been cleared or moved; look the entry up again.
            if (Subscription* const current = Find(id))
                current->wake = next;
        }
        if (_dispatchEpoch != epoch)
            return;
        _runState = (_runState == RunState::TickingFromPeriodic) ? RunState::PeriodicArmed : RunState::Stopped;

        GarbageCollect();
        AppendPendingAdds();
        Debug::Perf::EmitValue(L"dxui.animation.active_count", static_cast<uint64_t>(CountActiveSubscriptions(_subscriptions)));
        EnsureTimerState();
    }

private:
    enum class RunState : uint8_t
    {
        Stopped,
        PeriodicArmed,
        TickingFromStopped,
        TickingFromPeriodic,
    };

    struct TickClockEpoch final
    {
        uint64_t tickEpochMs   = 0u;
        uint64_t elapsedTickUs = 0u;
        uint64_t lastTickMs    = 0u;
        DxUi::FrameTimestamp lastTickTimestamp{};
    };

    [[nodiscard]] bool IsTicking() const noexcept
    {
        return _runState == RunState::TickingFromStopped || _runState == RunState::TickingFromPeriodic;
    }

    [[nodiscard]] bool IsPeriodicTimerRunning() const noexcept
    {
        return _runState == RunState::PeriodicArmed || _runState == RunState::TickingFromPeriodic;
    }

    wil::unique_hwnd _hwnd;
    bool _retainIdleWindow        = false;
    bool _deadlineArmed           = false;
    RunState _runState            = RunState::Stopped;
    uint64_t _dispatchEpoch       = 0u;
    uint64_t _armedDeadlineTickMs = 0u;
    uint64_t _nextSubscriptionId  = 1;
    std::optional<TickClockEpoch> _clockEpoch;
    DxUi::FrameClock _clock;
    DxUi::FrameBudget _frameBudget{kTargetFrameUs, kHitchClampUs};
    uint64_t _lagMs                        = 0u; // uptime minus the timeline, kept across idle periods
    uint64_t _lastTickRealMs               = 0u;
    mutable uint64_t _floorTickMs          = 0u; // the last tick a timeline gave out: the idle clock never reads less
    mutable uint64_t _floorTickRemainderUs = 0u;
    mutable DxUi::FrameTimestamp _floorTickTimestamp{};
    uint32_t _pacedTimelines                    = 0u; // paced native hosts advancing the timeline (W3.6)
    static inline thread_local bool t_destroyed = false;
    std::vector<Subscription> _subscriptions;
    std::vector<Subscription> _pendingAdds;
};
} // namespace DxUi::Ui
