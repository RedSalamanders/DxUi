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
//
// What runs or is released on the scheduler's thread: Execute runs the object's Advance steps there, inside DxUi's failure
// scope (MarkdownParser::Advance and SemanticBuilder::Advance open their own, as on any thread that calls them), so the
// application's registered failure services are entered from that thread. The object itself is never released there while
// the scheduler keeps the contract: the editor takes it back on the owner thread, and an item nobody holds any more (its
// editor left it to finish alone, or is gone) releases its object in Complete, on the owner thread. The item also keeps the
// publication its object had when it left, so a publication that Advance replaces is never released there for the last time.
// Only what Advance itself allocates and frees while it works (its own temporaries) is freed on the scheduler's thread.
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
    using Publication = decltype(std::declval<const Work&>().Published());

    PreparationJob(std::unique_ptr<Work> work, Publication departed, std::weak_ptr<PreparationSink> sink) noexcept
        : _work(std::move(work)),
          _departed(std::move(departed)),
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
        if (! _held)
        {
            // Nobody holds the item any more (its wrapper left it to finish alone: replaced, or destroyed with its editor, also
            // inside Submit): its object, and the publication it left with, are released here on the owner thread, not wherever
            // the scheduler lets the item go.
            static_cast<void>(TakeWork());
            return;
        }
        if (_submitting)
            return; // completed inside Submit: the editor reads it when Submit returns
        // The editor's wrapper holds the item and takes its object back at its next preparation.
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
    // The wrapper lets go of a running item, which finishes alone: its Complete releases the object.
    void LetGo() noexcept
    {
        _held = false;
    }
    // Valid once withdrawn, or once Execute has returned (HasExecuted). The item lets go of the publication it left with too.
    [[nodiscard]] std::unique_ptr<Work> TakeWork() noexcept
    {
        _departed = {};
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
    Publication _departed; // the object's publication when the item left; released on the owner thread with the object
    std::weak_ptr<PreparationSink> _sink;
    MarkdownAdvance _result{};
    std::atomic<Phase> _phase{Phase::Submitted};
    std::atomic<bool> _cancel{false};
    DWORD _owner     = 0u;
    bool _completed  = false;
    bool _submitting = false;
    bool _held       = true; // a wrapper holds the item (owner thread): false once it left the item to finish alone
};

// How an item's object came back (TryReclaim).
enum class PreparationReturn : uint8_t
{
    Home,      // nothing was away: the object was home already
    Withdrawn, // taken back before Execute started, by the editor
    Dropped,   // the scheduler completed it without running it: the editor does that work itself
    Executed,  // Execute ran: advance is its last step
};
struct PreparationOutcome final
{
    PreparationReturn kind = PreparationReturn::Home;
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
        if (_custody == Custody::Home)
            return;
        // Teardown while away: an unstarted or executed item gives its object back and it is freed here; a running one is asked
        // to stop and finishes alone, owning its object, which its Complete releases on the owner thread (it reports nowhere).
        _job->RequestCancel();
        if (! TryReclaim())
            _job->LetGo();
    }
    ScheduledWork(const ScheduledWork&)            = delete;
    ScheduledWork& operator=(const ScheduledWork&) = delete;

    [[nodiscard]] bool Away() const noexcept
    {
        return _custody != Custody::Home;
    }
    // Away, and its scheduler completed it: the next preparation reclaims it.
    [[nodiscard]] bool Returned() const noexcept
    {
        return Away() && _job->Completed();
    }
    [[nodiscard]] bool Holds(const WorkItem& item) const noexcept
    {
        return Away() && _job.get() == &item;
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
    // What the editor shows: while away, the publication captured when the item left; at home, the object's own, or, after a
    // running item was left to finish alone and until the fresh object publishes, the publication the left item started from
    // (as a cooperative parser or builder keeps its publication while it prepares the next one).
    [[nodiscard]] Publication Published() const noexcept
    {
        if (Away())
            return _departed;
        auto own = _work->Published();
        return own ? own : _predecessor;
    }
    [[nodiscard]] bool HasPendingPreparation() const noexcept
    {
        return Away() || _work->HasPendingPreparation();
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
            _custody = Custody::AwayCancelled;
        }
    }
    // Takes the object back unless the item's Execute is running now: an unstarted item is withdrawn (it never runs) or was
    // dropped, an executed one returns its object with its last step, completed or not. Home when nothing was away.
    [[nodiscard]] std::optional<PreparationOutcome> TryReclaim() noexcept
    {
        PreparationOutcome outcome;
        if (Away())
        {
            if (_job->TryWithdraw())
                outcome.kind = _job->Completed() ? PreparationReturn::Dropped : PreparationReturn::Withdrawn;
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
            if (std::exchange(_custody, Custody::Home) == Custody::AwayCancelled)
                _work->Cancel();
        }
        if (_work->Published())
            _predecessor = {};
        return outcome;
    }
    // Brings the object home, or leaves a running item to finish alone and starts again with a fresh object (as after Clear,
    // except that the left item's publication stands until the fresh object publishes). Returns true when the object was
    // replaced: a replaced parser numbers its nodes afresh, under a new document identity.
    bool ReclaimOrReplace() noexcept
    {
        if (TryReclaim())
            return false;
        // Both constructors allocate nothing; the object itself is the only allocation.
        auto fresh = std::unique_ptr<Work>(new (std::nothrow) Work());
        if (! fresh)
            Failure::FailAllocation(sizeof(Work));
        _job->RequestCancel();
        _job->LetGo();
        _job.reset();
        _predecessor = std::exchange(_departed, {});
        _scheduler.reset();
        _work    = std::move(fresh);
        _custody = Custody::Home;
        return true;
    }
    // Hands the home object, with the work its first slice left, to a new item and submits it to `scheduler`. `lifetime` is
    // the editor's: Submit is application code, which may destroy the editor (Gone: nothing of it is read again) or change it
    // (Superseded).
    [[nodiscard]] PreparationSubmission Submit(const std::shared_ptr<IWorkScheduler>& scheduler,
                                               std::weak_ptr<PreparationSink> sink,
                                               const std::weak_ptr<int>& lifetime)
    {
        Publication departed = Published();
        // The item is allocated before it takes the object: a failed allocation leaves the object home.
        auto job     = std::make_shared<Job>(std::move(_work), departed, std::move(sink));
        _departed    = std::move(departed);
        _predecessor = {};
        _job         = job;
        _scheduler   = scheduler;
        _custody     = Custody::Away;
        job->SetSubmitting(true);
        const HRESULT submitted = scheduler->Submit(job);
        job->SetSubmitting(false);
        if (lifetime.expired())
            return PreparationSubmission::Gone; // its destruction took the object back, or left a running item to release it
        // Submit may have changed the editor, which took the item back (Cancel, Clear), or asked the item, running then, to stop
        // (Cancel: AwayCancelled). Either way the item no longer serves the current request, even when Submit also completed
        // it: its result is never used here, and a still-away item is reclaimed, cancelled, at the next preparation.
        if (_job != job || _custody == Custody::AwayCancelled)
            return PreparationSubmission::Superseded;
        if (FAILED(submitted))
        {
            // A refused item is never called.
            if (job->Completed() || ! job->TryWithdraw())
                Failure::FailContract(E_ILLEGAL_METHOD_CALL);
            _work = job->TakeWork();
            _job.reset();
            _predecessor = std::exchange(_departed, {});
            _scheduler.reset();
            _custody = Custody::Home;
            return PreparationSubmission::Refused;
        }
        return job->Completed() ? PreparationSubmission::Completed : PreparationSubmission::Waiting;
    }

protected:
    // An away item whose completion is not yet taken back may not be advanced past: a home-only operation reached while away is
    // a contract failure of the editor's own flow (it resolves an away item first).
    void RequireHome() const noexcept
    {
        if (Away())
            Failure::FailContract(E_ILLEGAL_STATE_CHANGE);
    }
    // Clear: the object, and what the editor shows, start empty.
    void ForgetPredecessor() noexcept
    {
        _predecessor = {};
    }

    // Where the object is (explicit state, Specs/Plans/WIP/ExplicitStateMachines_2026-11-10.md). `_job` is set exactly while
    // the object is away.
    enum class Custody : uint8_t
    {
        Home,          // the object is here
        Away,          // an item holds it
        AwayCancelled, // an item holds it and was asked to stop: the object is cancelled when it comes back
    };
    std::unique_ptr<Work> _work;
    std::shared_ptr<Job> _job;
    Publication _departed;    // while away: the publication when the item left
    Publication _predecessor; // at home after a replacement: the left item's publication, until the fresh object publishes
    std::weak_ptr<IWorkScheduler> _scheduler;
    Custody _custody = Custody::Home;
};

// The editor's MarkdownParser. A parser replaced while its item runs numbers its nodes afresh, under a new document identity, so
// every replacement is reported to the editor, which drops the disclosure states it kept for the old numbering. Begin and
// Advance never replace: the editor resolves an away item at its preparation start (PrepareMarkdownSyntax, told by
// ReclaimOrReplace) before it begins or advances, and they require the parser at home (a contract failure otherwise).
// Adoption may replace a running parser and says so (`replaced`); Clear replaces too and starts over, as without a scheduler.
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
        RequireHome();
        return _work->TryBegin(source, revision, profile, extensions);
    }
    [[nodiscard]] MarkdownResult TryBeginSourceRegion(const SourceSnapshot& source,
                                                      std::uint64_t revision,
                                                      MarkdownSourceRegion region,
                                                      MarkdownProfile profile,
                                                      std::optional<MarkdownExtensions> extensions)
    {
        RequireHome();
        return _work->TryBeginSourceRegion(source, revision, region, profile, extensions);
    }
    MarkdownAdvance Advance(std::size_t maximumWorkUnits = kScheduledAdvanceBudget)
    {
        RequireHome();
        return _work->Advance(maximumWorkUnits);
    }
    // `replaced`: the parser was replaced because its item runs now (it finishes alone), whatever the adoption's result.
    [[nodiscard]] bool TryAdoptParsedSnapshot(const SourceSnapshot& source,
                                              std::uint64_t revision,
                                              const std::shared_ptr<const MarkdownSyntax>& syntax,
                                              MarkdownProfile profile,
                                              std::optional<MarkdownExtensions> extensions,
                                              bool& replaced)
    {
        replaced = ReclaimOrReplace();
        return _work->TryAdoptParsedSnapshot(source, revision, syntax, profile, extensions);
    }
    void Clear() noexcept
    {
        // A running item is left to finish alone: the parser it is replaced with is already empty, and shows nothing.
        if (! ReclaimOrReplace())
            _work->Clear();
        ForgetPredecessor();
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
    void SetPaperHeading(std::shared_ptr<const PaperHeading> paperHeading) noexcept
    {
        _paperHeading = paperHeading;
        if (ReclaimOrReplace())
            Reapply();
        _work->SetPaperHeading(std::move(paperHeading));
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
        return Away() ? _labels : _work->AccessibilityLabelSet();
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
        ForgetPredecessor();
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
        if (_paperHeading)
            _work->SetPaperHeading(_paperHeading);
    }
    std::shared_ptr<const AccessibilityLabels> _labels;
    std::shared_ptr<const PaperHeading> _paperHeading;
    SoftBreakPolicy _softBreakPolicy = SoftBreakPolicy::Space;
};
} // namespace DxUi::RichText::Detail
