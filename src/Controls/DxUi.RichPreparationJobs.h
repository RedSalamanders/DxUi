#pragma once
// Borrowed scheduler (W10.2; Specs/Core/Core_PerformanceAndResources.md, "Borrowed scheduler"): what is left of a
// RichTextEditor's Markdown parse or semantic build after the request's first slice, as a work item of the application's
// IWorkScheduler.
//
// The owner thread always begins the parse or the build and runs its first slice (one cooperative turn's budget), exactly as
// without a scheduler; only an object with work left is handed to an item. A parser or builder is owned by exactly one side
// at a time. While a work item holds it ("away"), the editor never touches it: it reads the publication captured when the item
// left, and every change it would make is either applied when the object comes back (Cancel), or made to a fresh object when
// the item is running and cannot be taken back (Clear and its kind). The item continues the preparation in bounded Advance
// steps on the scheduler's thread, and checks its cancellation between steps. Everything it touches is the object it owns, the
// immutable inputs that object already holds (source snapshots, a parsed syntax, labels: all immutable and safe to read from
// any thread), thread-local work counters and process-wide atomic identity counters. Nothing here creates a thread, a timer or
// a wait.
#include <DxUi/DxUi.h>
#include <DxUi/Failure.h>
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichSemanticDocument.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>

namespace DxUi::RichText::Detail
{
// Where a completed item reports: the editor that owns the work, while it lives. Owner thread only. The editor owns the sink;
// items hold it weakly, so an item completed after its editor is gone reports nowhere.
struct PreparationSink final
{
    void* context                                              = nullptr;
    void (*wake)(void* context, const WorkItem& item) noexcept = nullptr;
};

// The steps one item takes per Advance: the cooperative turn's budget, so cancellation is observed as often as a turn ends.
inline constexpr std::size_t kScheduledAdvanceBudget = 4096u;

// Private test seam: set, it is called on the executing thread after each step of every item, before the item reads its
// cancellation, so a test can hold an item between two steps while the owner thread edits. Unset (the default), it costs one
// atomic load per step.
class PreparationStepObserver
{
public:
    virtual ~PreparationStepObserver()                    = default;
    virtual void StepTaken(const WorkItem& item) noexcept = 0;
};
inline std::atomic<PreparationStepObserver*> preparationStepObserverForTest{nullptr};

template <typename Work> class PreparationJob final : public WorkItem
{
public:
    PreparationJob(std::unique_ptr<Work> work, std::weak_ptr<PreparationSink> sink) noexcept
        : _work(std::move(work)),
          _sink(std::move(sink)),
          _owner(GetCurrentThreadId())
    {
    }
    PreparationJob(const PreparationJob&)            = delete;
    PreparationJob& operator=(const PreparationJob&) = delete;

    // Any thread, at most once; a no-op once the editor took the item back or the scheduler completed it without running it.
    void Execute() noexcept override
    {
        auto expected = Phase::Submitted;
        if (! _phase.compare_exchange_strong(expected, Phase::Running, std::memory_order_acquire, std::memory_order_relaxed))
            return;
        Run();
        _phase.store(Phase::Executed, std::memory_order_release);
    }
    // The submitting thread, exactly once, after Execute returned or instead of it.
    void Complete() noexcept override
    {
        if (GetCurrentThreadId() != _owner)
            Failure::FailContract(RPC_E_WRONG_THREAD);
        if (_completed)
            Failure::FailContract(E_ILLEGAL_METHOD_CALL);
        // An item completed without running is dropped: no later Execute may start it.
        auto expected = Phase::Submitted;
        if (! _phase.compare_exchange_strong(expected, Phase::Withdrawn, std::memory_order_acquire, std::memory_order_acquire) && expected == Phase::Running)
            Failure::FailContract(E_ILLEGAL_STATE_CHANGE);
        _completed = true;
        if (_submitting)
            return; // completed inside Submit: the editor reads it when Submit returns
        if (const auto sink = _sink.lock(); sink && sink->wake)
            sink->wake(sink->context, *this);
    }

    // Owner thread only, below.
    [[nodiscard]] bool Completed() const noexcept
    {
        return _completed;
    }
    // Takes the item back before it runs: true when Execute will never run its work (withdrawn now or before).
    [[nodiscard]] bool TryWithdraw() noexcept
    {
        auto expected = Phase::Submitted;
        return _phase.compare_exchange_strong(expected, Phase::Withdrawn, std::memory_order_acquire, std::memory_order_acquire) || expected == Phase::Withdrawn;
    }
    // Execute has returned: its object and result may be read (the acquire pairs with Execute's release).
    [[nodiscard]] bool HasExecuted() const noexcept
    {
        return _phase.load(std::memory_order_acquire) == Phase::Executed;
    }
    void RequestCancel() noexcept
    {
        _cancel.store(true, std::memory_order_relaxed);
    }
    void SetSubmitting(bool submitting) noexcept
    {
        _submitting = submitting;
    }
    // Valid once withdrawn, or once Execute has returned (HasExecuted).
    [[nodiscard]] std::unique_ptr<Work> TakeWork() noexcept
    {
        return std::move(_work);
    }
    [[nodiscard]] const MarkdownAdvance& Result() const noexcept
    {
        return _result;
    }

private:
    enum class Phase : uint8_t
    {
        Submitted,
        Running,
        Executed,
        Withdrawn,
    };
    void Run() noexcept
    {
        const Failure::Scope failureScope;
        try
        {
            MarkdownAdvance advance{};
            do
            {
                advance = _work->Advance(kScheduledAdvanceBudget);
                if (auto* const observer = preparationStepObserverForTest.load(std::memory_order_acquire)) [[unlikely]]
                    observer->StepTaken(*this);
            } while (advance.status == MarkdownPreparationStatus::Pending && ! _cancel.load(std::memory_order_relaxed));
            _result = advance;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
    }

    std::unique_ptr<Work> _work;
    std::weak_ptr<PreparationSink> _sink;
    MarkdownAdvance _result{};
    std::atomic<Phase> _phase{Phase::Submitted};
    std::atomic<bool> _cancel{false};
    DWORD _owner     = 0u;
    bool _completed  = false;
    bool _submitting = false;
};

// How an item's object came back.
enum class PreparationReturn : uint8_t
{
    Withdrawn, // taken back before Execute started (by the editor, or completed unstarted by the scheduler: dropped)
    Executed,  // Execute ran: advance is its last step
};
struct PreparationOutcome final
{
    PreparationReturn kind = PreparationReturn::Withdrawn;
    bool dropped           = false; // Withdrawn because the scheduler completed it without running it
    MarkdownAdvance advance{};
};
enum class PreparationSubmission : uint8_t
{
    Refused,    // Submit failed: the object is home again, untouched
    Waiting,    // accepted; Complete will wake the editor
    Completed,  // accepted and completed inside Submit: Reclaim it now
    Superseded, // Submit (application code) changed the editor, which took its object back: this turn ends
    Gone,       // Submit destroyed the editor: touch nothing
};

// A parser or builder that may be away in a work item. Owner thread only.
template <typename Work> class ScheduledWork
{
public:
    using Job         = PreparationJob<Work>;
    using Publication = decltype(std::declval<const Work&>().Published());

    ScheduledWork() : _work(std::make_unique<Work>())
    {
    }
    ~ScheduledWork()
    {
        if (! _job)
            return;
        // Teardown while away: an unstarted item is withdrawn and its object freed here; a running one finishes alone, owning
        // its object, and its completion reports nowhere.
        _job->RequestCancel();
        if (_job->TryWithdraw())
            static_cast<void>(_job->TakeWork());
    }
    ScheduledWork(const ScheduledWork&)            = delete;
    ScheduledWork& operator=(const ScheduledWork&) = delete;

    [[nodiscard]] bool Away() const noexcept
    {
        return static_cast<bool>(_job);
    }
    // Away, and its scheduler completed it: the next preparation reclaims it.
    [[nodiscard]] bool Returned() const noexcept
    {
        return _job && _job->Completed();
    }
    [[nodiscard]] bool Holds(const WorkItem& item) const noexcept
    {
        return _job.get() == &item;
    }
    // Whether the outstanding item went to this scheduler (the same object as when it left).
    [[nodiscard]] bool BelongsTo(const std::shared_ptr<IWorkScheduler>& scheduler) const noexcept
    {
        return scheduler && ! _scheduler.owner_before(scheduler) && ! scheduler.owner_before(_scheduler) && ! _scheduler.expired();
    }
    // The object; only while it is home.
    [[nodiscard]] Work& Home() noexcept
    {
        return *_work;
    }
    [[nodiscard]] Publication Published() const noexcept
    {
        return _job ? _departed : _work->Published();
    }
    [[nodiscard]] bool HasPendingPreparation() const noexcept
    {
        return _job ? true : _work->HasPendingPreparation();
    }
    // Stops the preparation: an item that is not running now is taken back and its object cancelled here; a running one is
    // asked to stop at its next step boundary, and its object is cancelled when it comes back.
    void Cancel() noexcept
    {
        if (TryReclaim())
            _work->Cancel();
        else
        {
            _job->RequestCancel();
            _cancelOnReturn = true;
        }
    }
    // Takes the object back unless the item's Execute is running now: an unstarted item is withdrawn (it never runs), an
    // executed one returns its object with its last step, completed or not. Nothing when home.
    [[nodiscard]] std::optional<PreparationOutcome> TryReclaim() noexcept
    {
        if (! _job)
            return PreparationOutcome{};
        PreparationOutcome outcome;
        if (_job->TryWithdraw())
            outcome.dropped = _job->Completed();
        else if (_job->HasExecuted())
        {
            outcome.kind    = PreparationReturn::Executed;
            outcome.advance = _job->Result();
        }
        else
            return std::nullopt; // running now
        _work = _job->TakeWork();
        _job.reset();
        _departed = {};
        _scheduler.reset();
        if (std::exchange(_cancelOnReturn, false))
            _work->Cancel();
        return outcome;
    }
    // Brings the object home, or leaves a running item to finish alone and starts again with a fresh object (as after Clear).
    // Returns true when the object was replaced.
    bool ReclaimOrReplace() noexcept
    {
        if (TryReclaim())
            return false;
        // Both constructors allocate nothing; the object itself is the only allocation.
        auto fresh = std::unique_ptr<Work>(new (std::nothrow) Work());
        if (! fresh)
            Failure::FailAllocation(sizeof(Work));
        _job->RequestCancel();
        _job.reset();
        _departed = {};
        _scheduler.reset();
        _work           = std::move(fresh);
        _cancelOnReturn = false;
        return true;
    }
    // Hands the home object, with the work its first slice left, to a new item and submits it to `scheduler`. `lifetime` is
    // the editor's: Submit is application code, which may destroy the editor (Gone: nothing of it is read again) or change it
    // (Superseded).
    [[nodiscard]] PreparationSubmission Submit(const std::shared_ptr<IWorkScheduler>& scheduler,
                                               std::weak_ptr<PreparationSink> sink,
                                               const std::weak_ptr<int>& lifetime)
    {
        Publication departed = _work->Published();
        // The item is allocated before it takes the object: a failed allocation leaves the object home.
        auto job   = std::make_shared<Job>(std::move(_work), std::move(sink));
        _departed  = std::move(departed);
        _job       = job;
        _scheduler = scheduler;
        job->SetSubmitting(true);
        const HRESULT submitted = scheduler->Submit(job);
        job->SetSubmitting(false);
        if (lifetime.expired())
            return PreparationSubmission::Gone; // the item owns its object and is freed with it
        // Submit may have changed the editor, which took the item back (Cancel, Clear).
        if (_job != job)
            return PreparationSubmission::Superseded;
        if (FAILED(submitted))
        {
            // A refused item is never called.
            if (job->Completed() || ! job->TryWithdraw())
                Failure::FailContract(E_ILLEGAL_METHOD_CALL);
            _work = job->TakeWork();
            _job.reset();
            _departed = {};
            _scheduler.reset();
            return PreparationSubmission::Refused;
        }
        return job->Completed() ? PreparationSubmission::Completed : PreparationSubmission::Waiting;
    }

protected:
    std::unique_ptr<Work> _work;
    std::shared_ptr<Job> _job;
    Publication _departed;
    std::weak_ptr<IWorkScheduler> _scheduler;
    bool _cancelOnReturn = false;
};

// The editor's MarkdownParser. Begin, Advance and adoption act on the object at home (after a reclaim or replacement).
class ScheduledMarkdownParser final : public ScheduledWork<MarkdownParser>
{
public:
    ScheduledMarkdownParser()                                          = default;
    ScheduledMarkdownParser(const ScheduledMarkdownParser&)            = delete;
    ScheduledMarkdownParser& operator=(const ScheduledMarkdownParser&) = delete;
    [[nodiscard]] MarkdownResult TryBegin(const SourceSnapshot& source,
                                          std::uint64_t revision,
                                          MarkdownProfile profile,
                                          std::optional<MarkdownExtensions> extensions)
    {
        ReclaimOrReplace();
        return _work->TryBegin(source, revision, profile, extensions);
    }
    [[nodiscard]] MarkdownResult TryBeginSourceRegion(const SourceSnapshot& source,
                                                      std::uint64_t revision,
                                                      MarkdownSourceRegion region,
                                                      MarkdownProfile profile,
                                                      std::optional<MarkdownExtensions> extensions)
    {
        ReclaimOrReplace();
        return _work->TryBeginSourceRegion(source, revision, region, profile, extensions);
    }
    MarkdownAdvance Advance(std::size_t maximumWorkUnits = kScheduledAdvanceBudget)
    {
        ReclaimOrReplace();
        return _work->Advance(maximumWorkUnits);
    }
    [[nodiscard]] bool TryAdoptParsedSnapshot(const SourceSnapshot& source,
                                              std::uint64_t revision,
                                              const std::shared_ptr<const MarkdownSyntax>& syntax,
                                              MarkdownProfile profile,
                                              std::optional<MarkdownExtensions> extensions)
    {
        ReclaimOrReplace();
        return _work->TryAdoptParsedSnapshot(source, revision, syntax, profile, extensions);
    }
    void Clear() noexcept
    {
        // A running item is left to finish alone: the parser it is replaced with is already empty.
        if (! ReclaimOrReplace())
            _work->Clear();
    }
};

// The editor's SemanticBuilder. Its labels and soft-break policy are kept here as well, so a builder replaced while an item
// runs carries them.
class ScheduledSemanticBuilder final : public ScheduledWork<SemanticBuilder>
{
public:
    ScheduledSemanticBuilder()                                           = default;
    ScheduledSemanticBuilder(const ScheduledSemanticBuilder&)            = delete;
    ScheduledSemanticBuilder& operator=(const ScheduledSemanticBuilder&) = delete;
    void SetAccessibilityLabels(std::shared_ptr<const AccessibilityLabels> labels) noexcept
    {
        _labels = labels;
        if (ReclaimOrReplace())
            Reapply();
        _work->SetAccessibilityLabels(std::move(labels));
    }
    [[nodiscard]] SourceResult TrySetSoftBreakPolicy(SoftBreakPolicy policy)
    {
        if (ReclaimOrReplace())
            Reapply();
        const SourceResult result = _work->TrySetSoftBreakPolicy(policy);
        if (result == SourceResult::Success)
            _softBreakPolicy = policy;
        return result;
    }
    [[nodiscard]] const std::shared_ptr<const AccessibilityLabels>& AccessibilityLabelSet() const noexcept
    {
        return _job ? _labels : _work->AccessibilityLabelSet();
    }
    [[nodiscard]] SourceResult TryBegin(std::shared_ptr<const MarkdownSyntax> syntax)
    {
        if (ReclaimOrReplace())
            Reapply();
        return _work->TryBegin(std::move(syntax));
    }
    MarkdownAdvance Advance(std::size_t maximumEvents = kScheduledAdvanceBudget)
    {
        if (ReclaimOrReplace())
            Reapply();
        return _work->Advance(maximumEvents);
    }
    // Replaces a builder whose item is running now (it finishes alone), carrying the labels and policy; home: nothing.
    void Replace() noexcept
    {
        if (ReclaimOrReplace())
            Reapply();
    }
    void Clear() noexcept
    {
        if (ReclaimOrReplace())
            Reapply();
        else
            _work->Clear();
    }

private:
    // A replaced builder takes the labels and policy its predecessor had.
    void Reapply() noexcept
    {
        try
        {
            if (_softBreakPolicy != SoftBreakPolicy::Space)
                static_cast<void>(_work->TrySetSoftBreakPolicy(_softBreakPolicy));
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        if (_labels)
            _work->SetAccessibilityLabels(_labels);
    }
    std::shared_ptr<const AccessibilityLabels> _labels;
    SoftBreakPolicy _softBreakPolicy = SoftBreakPolicy::Space;
};
} // namespace DxUi::RichText::Detail
