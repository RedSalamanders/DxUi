#pragma once
// W9.5 heap retention (plan item "W9.5 Heap retention"; Specs/Core/Core_PerformanceAndResources.md, "Heap retention"): the
// heap-walk probe's validation against known allocations, and gate clause 1, the growth of free-but-committed heap bytes after
// warm-up on FX9 (10 s of scrolling) and FX3. Clauses 2 and 3 need a native window in a fresh process and live in
// Tests/Controls/Controls.Tests.HeapRetention.cpp. Included once, from Embedded.Tests.Embedded.cpp, after the performance
// fixtures (RunEmbedded) and the counting allocator.
#include "Support.Tests.HeapWalk.h"
#include "Support/RetainedCaches.Tests.Hooks.h"

#include <format>

namespace HeapRetentionTests
{
using DxUi::TestSupport::HeapWalkFigures;
using DxUi::TestSupport::HeapWalkSample;

[[nodiscard]] inline int64_t Delta(uint64_t after, uint64_t before) noexcept
{
    return static_cast<int64_t>(after) - static_cast<int64_t>(before);
}

[[nodiscard]] inline const DxUi::TestSupport::HeapWalkHeap* FindHeap(const HeapWalkSample& sample, HANDLE heap) noexcept
{
    for (const DxUi::TestSupport::HeapWalkHeap& entry : sample.perHeap)
        if (entry.walked && entry.handle == reinterpret_cast<uintptr_t>(heap))
            return &entry;
    return nullptr;
}

// The probe against known amounts. On a heap of the test's own (no other thread touches it, so the figures are exact) with the
// low-fragmentation front end turned on: small blocks, a segment-sized retention case and blocks too large for a segment. Then
// on the process heap, through the C++ allocator, which is where DxUi's allocations go (inexact by what other threads do).
__declspec(noinline) inline void TestHeapWalkProbeMeasuresKnownAllocations()
{
    const auto walk = [](HANDLE ownedSerializedHeap = nullptr)
    {
        auto sample = std::make_unique<HeapWalkSample>();
        DxUi::TestSupport::WalkProcessHeaps(*sample, ownedSerializedHeap);
        Check(sample->taken && sample->failed == 0u && ! sample->truncated, "the admitted heap walks complete");
        return sample;
    };
#if defined(__SANITIZE_ADDRESS__)
    // AddressSanitizer serves HeapAlloc on every heap from its own allocator, as it does the C++ allocator: a known allocation
    // never reaches a heap the walk lists, so the exact checks below cannot hold here. The owned heap is still walked, and
    // 2,000 known blocks of 1,000 B move the walk's live bytes by less than a quarter of their size.
    {
        const wil::unique_hheap heap(HeapCreate(0u, 0u, 0u));
        Check(heap != nullptr, "the probe's private test heap");
        std::vector<void*> known(2'000u, nullptr);
        const auto before = walk(heap.get());
        for (void*& block : known)
            block = HeapAlloc(heap.get(), 0u, 1'000u);
        const auto after = walk(heap.get());
        Check(FindHeap(*before, heap.get()) && FindHeap(*after, heap.get()), "the probe walks the owned serialized heap under AddressSanitizer");
        for (void* block : known)
            static_cast<void>(HeapFree(heap.get(), 0u, block));
        const int64_t seen = Delta(after->total.liveBytes, before->total.liveBytes);
        std::cout << std::format("Heap walk probe under AddressSanitizer: 2,000 x 1,000 B through HeapAlloc move the walked live bytes by {} B over {} "
                                 "heaps: ASan's allocator is not a process heap, so no figure of the system heap is taken here\n",
                                 seen,
                                 after->walked);
        Check(seen < 500'000, "under AddressSanitizer known heap allocations do not reach the walked heaps");
    }
    return;
#else
    const wil::unique_hheap privateHeap(HeapCreate(0u, 0u, 0u));
    Check(privateHeap != nullptr, "the probe's private test heap");
    ULONG lowFragmentation = 2u;
    // Test code on the test's own heap: the product sets no heap policy.
    static_cast<void>(HeapSetInformation(privateHeap.get(), HeapCompatibilityInformation, &lowFragmentation, sizeof(lowFragmentation)));
    const auto figuresOf = [&](const HeapWalkSample& sample) -> HeapWalkFigures
    {
        const DxUi::TestSupport::HeapWalkHeap* heap = FindHeap(sample, privateHeap.get());
        Check(heap != nullptr, "the walk finds the private test heap");
        return heap->figures;
    };
    std::vector<void*> blocks;
    blocks.reserve(4'000u);
    const auto committedStorageCoversLiveBlocks = [](const HeapWalkFigures& figures) noexcept
    { return figures.reservedBytes >= figures.committedBytes && figures.committedBytes >= figures.liveBytes + figures.liveOverheadBytes; };
    const auto cycle = [&](size_t count, size_t bytes, const char* what)
    {
        const auto before = walk(privateHeap.get());
        for (size_t index = 0u; index < count; ++index)
        {
            blocks.push_back(HeapAlloc(privateHeap.get(), 0u, bytes));
            Check(blocks.back() != nullptr, "a known test block is allocated");
        }
        const auto allocated = walk(privateHeap.get());
        for (void* block : blocks)
            Check(HeapFree(privateHeap.get(), 0u, block) != FALSE, "a known test block is freed");
        blocks.clear();
        const auto freed            = walk(privateHeap.get());
        const HeapWalkFigures a     = figuresOf(*before);
        const HeapWalkFigures b     = figuresOf(*allocated);
        const HeapWalkFigures c     = figuresOf(*freed);
        const uint64_t expected     = static_cast<uint64_t>(count) * bytes;
        const int64_t freeCommitted = Delta(c.FreeCommittedBytes(), b.FreeCommittedBytes());
        std::cout << std::format("Heap walk probe, {} ({} x {} B = {} B, low-fragmentation {}): allocating moves live bytes by {} and blocks by {}, "
                                 "committed by {}, large blocks by {}; freeing moves live bytes by {}, free-but-committed by {} (listed free {}, "
                                 "unlisted {}), committed by {}\n",
                                 what,
                                 count,
                                 bytes,
                                 expected,
                                 FindHeap(*allocated, privateHeap.get())->lowFragmentation ? "on" : "off",
                                 Delta(b.liveBytes, a.liveBytes),
                                 Delta(b.liveBlocks, a.liveBlocks),
                                 Delta(b.committedBytes, a.committedBytes),
                                 Delta(b.largeBlocks, a.largeBlocks),
                                 Delta(c.liveBytes, b.liveBytes),
                                 freeCommitted,
                                 Delta(c.freeListedBytes, b.freeListedBytes),
                                 Delta(c.UnlistedCommittedBytes(), b.UnlistedCommittedBytes()),
                                 Delta(c.committedBytes, b.committedBytes));
        Check(b.liveBytes - a.liveBytes == expected && b.liveBlocks - a.liveBlocks == count,
              "allocating moves live bytes and blocks by exactly the known amount");
        Check(c.liveBytes == a.liveBytes && c.liveBlocks == a.liveBlocks, "freeing returns live bytes and blocks exactly");
        // What a free leaves committed is free-but-committed: the freed bytes and headers, less what the heap decommitted.
        Check(freeCommitted == static_cast<int64_t>(expected + (b.liveOverheadBytes - c.liveOverheadBytes)) + Delta(c.committedBytes, b.committedBytes),
              "freeing moves free-but-committed by the freed bytes and headers less what the heap decommitted");
        Check(committedStorageCoversLiveBlocks(a) && committedStorageCoversLiveBlocks(b) && committedStorageCoversLiveBlocks(c),
              "reserved >= committed >= live and headers before, during and after the allocation cycle");
        return std::tuple{a, b, c};
    };
    static_cast<void>(cycle(4'000u, 64u, "small blocks"));
    Check(FindHeap(*walk(privateHeap.get()), privateHeap.get())->lowFragmentation, "the private test heap has its low-fragmentation front end");
    const auto [retainBefore, retainAllocated, retainFreed] = cycle(2'000u, 1'000u, "1,000 B blocks");
    // The heap may decommit a page of its own bookkeeping meanwhile: 64 KB of tolerance on the committed figure.
    Check(retainFreed.committedBytes + 65'536u >= retainAllocated.committedBytes &&
              retainFreed.FreeCommittedBytes() >= retainBefore.FreeCommittedBytes() + 2'000'000u,
          "freed 1,000 B blocks stay committed and are counted free-but-committed");
    constexpr size_t kLargeBlockCount                    = 3u;
    constexpr size_t kLargeBlockBytes                    = 2u * 1024u * 1024u;
    const auto [largeBefore, largeAllocated, largeFreed] = cycle(kLargeBlockCount, kLargeBlockBytes, "2 MiB blocks");
    // A region-backed block can reuse committed free space from the earlier cycle. The live sample above checks that
    // the total commitment covers its occupied bytes without assuming a matching increase in commitment.
#if defined(_M_X64)
    // The x64 NT heap reports these blocks outside its regions. An ARM64 heap may report them within a region.
    Check(largeAllocated.largeBlocks == largeBefore.largeBlocks + kLargeBlockCount, "the blocks outside x64 heap regions are counted as large blocks");
#endif
    Check(largeFreed.committedBytes <= largeBefore.committedBytes + 65'536u && largeFreed.FreeCommittedBytes() <= largeBefore.FreeCommittedBytes() + 65'536u,
          "freeing the 2 MiB blocks returns heap commitment to its prior bounds (64 KB of bookkeeping tolerance)");

    // Through the C++ allocator, on the process heap, with other threads alive: inexact by their concurrent allocations.
    constexpr size_t kCount = 2'000u;
    constexpr size_t kBytes = 1'000u;
    std::vector<std::unique_ptr<char[]>> owned(kCount);
    const auto before = walk();
    for (auto& block : owned)
        block = std::make_unique_for_overwrite<char[]>(kBytes);
    const auto after = walk();
    owned.clear(); // the vector keeps its own storage: only the blocks are released
    const auto freed   = walk();
    const int64_t seen = Delta(after->total.liveBytes, before->total.liveBytes);
    std::cout << std::format("Heap walk probe, C++ allocator ({} x {} B = {} B, {} of {} heaps low-fragmentation): live bytes move by {} on allocation and {} "
                             "on release; free-but-committed by {} on release\n",
                             kCount,
                             kBytes,
                             kCount * kBytes,
                             DxUi::TestSupport::LowFragmentationHeaps(*after),
                             after->walked,
                             seen,
                             Delta(freed->total.liveBytes, after->total.liveBytes),
                             Delta(freed->total.FreeCommittedBytes(), after->total.FreeCommittedBytes()));
    // The Debug CRT adds its own header to every block, inside the heap block.
    Check(seen >= static_cast<int64_t>(kCount * kBytes) && seen <= static_cast<int64_t>(kCount * (kBytes + 64u) + 256u * 1024u),
          "C++ allocations are live heap bytes: the probe sees them");
#endif
}

// The probe lists a heap created with HEAP_NO_SERIALIZE and counts it as skipped without touching it. It also skips an
// unregistered private heap configured for low fragmentation and an unrecognized handle to reserved address space. An access
// violation raised while a heap of the test's own is locked and half walked is caught: that heap is counted faulted with no
// figure, its lock is released, every other heap is still walked and the process goes on.
__declspec(noinline) inline void TestHeapWalkWalksOnlyHeapsWhoseLockExcludesOthers()
{
    using DxUi::TestSupport::HeapWalkOutcome;
    const auto sample = std::make_unique<HeapWalkSample>();
    const auto find   = [&](HANDLE handle) -> const DxUi::TestSupport::HeapWalkHeap*
    {
        const uint32_t listed = (std::min)(sample->heaps, static_cast<uint32_t>(sample->perHeap.size()));
        for (uint32_t index = 0u; index < listed; ++index)
            if (sample->perHeap[index].handle == reinterpret_cast<uintptr_t>(handle))
                return &sample->perHeap[index];
        return nullptr;
    };
    {
        const wil::unique_hheap unserialized(HeapCreate(HEAP_NO_SERIALIZE, 0u, 0u));
        Check(unserialized != nullptr, "a HEAP_NO_SERIALIZE heap of the test's own");
        void* const block = HeapAlloc(unserialized.get(), 0u, 4'096u);
        Check(block != nullptr, "a block of that heap");
        DxUi::TestSupport::WalkProcessHeaps(*sample);
        const DxUi::TestSupport::HeapWalkHeap* const heap = find(unserialized.get());
        std::cout << std::format("Heap walk probe, a HEAP_NO_SERIALIZE heap: listed {}, outcome {}, walked {}, live bytes {}; heaps {}, walked {}, "
                                 "skipped {}, faulted {}, bounded {}\n",
                                 heap != nullptr,
                                 heap ? static_cast<int>(heap->outcome) : -1,
                                 heap && heap->walked,
                                 heap ? heap->figures.liveBytes : 0u,
                                 sample->heaps,
                                 sample->walked,
                                 sample->skipped,
                                 sample->faulted,
                                 sample->bounded);
        static_cast<void>(HeapFree(unserialized.get(), 0u, block));
        Check(heap != nullptr, "the HEAP_NO_SERIALIZE heap is among the process heaps");
        Check(heap->outcome == HeapWalkOutcome::Skipped && ! heap->walked && heap->figures.liveBytes == 0u && sample->skipped >= 1u,
              "a heap whose lock excludes nobody is never walked, is counted skipped and is in no figure");
        Check(sample->walked + sample->skipped + sample->faulted + sample->bounded == (std::min)(sample->heaps, static_cast<uint32_t>(sample->perHeap.size())),
              "every listed heap is walked, skipped, faulted or bounded");
        Check(find(GetProcessHeap()) && find(GetProcessHeap())->walked, "the process heap is walked");
    }
    {
        // Address space reserved and never committed: any read of it faults.
        void* const reserved = VirtualAlloc(nullptr, 64u * 1024u, MEM_RESERVE, PAGE_NOACCESS);
        Check(reserved != nullptr, "reserved address space for a handle that is no heap");
        DxUi::TestSupport::HeapWalkHeap heap;
        DxUi::TestSupport::HeapWalkHistograms histograms;
        DxUi::TestSupport::WalkOneHeap(static_cast<HANDLE>(reserved), heap, histograms);
        static_cast<void>(VirtualFree(reserved, 0u, MEM_RELEASE));
        std::cout << std::format("Heap walk probe, a handle that is no heap: outcome {}, walked {}, live bytes {}\n",
                                 static_cast<int>(heap.outcome),
                                 heap.walked,
                                 heap.figures.liveBytes);
        Check(! heap.walked && heap.figures.liveBytes == 0u && heap.figures.committedBytes == 0u && heap.outcome == HeapWalkOutcome::Skipped,
              "a handle that is no heap answers no query: it is skipped, never locked nor walked");
    }
    {
        // The test owns this serialized heap. Raise an access violation after the walk counts its first entry.
        wil::unique_hheap owned(HeapCreate(0u, 0u, 0u));
        Check(owned != nullptr, "a heap of the test's own for the fault");
        ULONG lowFragmentation = 2u;
        static_cast<void>(HeapSetInformation(owned.get(), HeapCompatibilityInformation, &lowFragmentation, sizeof(lowFragmentation)));
        void* const block = HeapAlloc(owned.get(), 0u, 4'096u);
        Check(block != nullptr, "a block of that heap");
        DxUi::TestSupport::WalkProcessHeaps(*sample);
        const auto* const unregistered = find(owned.get());
        Check(unregistered && unregistered->outcome == HeapWalkOutcome::Skipped && ! unregistered->walked,
              "a private heap needs explicit proof even when configured for low fragmentation");

        DxUi::TestSupport::HeapWalkDetail::g_raiseAccessViolationInWalkOf = owned.get();
        DxUi::TestSupport::WalkProcessHeaps(*sample, owned.get());
        DxUi::TestSupport::HeapWalkDetail::g_raiseAccessViolationInWalkOf = nullptr;
        const DxUi::TestSupport::HeapWalkHeap* const heap                 = find(owned.get());
        // The lock was released by the handler: another thread takes it (it would wait forever on a lock left held; the
        // heap and the thread are then left behind and the check below fails).
        const auto allocated = std::make_shared<std::atomic<bool>>(false);
        std::thread other([heapHandle = owned.get(), allocated]
        {
            void* const more = HeapAlloc(heapHandle, 0u, 64u);
            *allocated       = more != nullptr;
            static_cast<void>(HeapFree(heapHandle, 0u, more));
        });
        const bool joined = WaitForSingleObject(other.native_handle(), 10'000u) == WAIT_OBJECT_0;
        if (joined)
            other.join();
        else
        {
            other.detach();
            static_cast<void>(owned.release());
        }
        static_cast<void>(joined && HeapFree(owned.get(), 0u, block));
        std::cout << std::format("Heap walk probe, an access violation raised in the walk of a locked heap: outcome {}, walked {}, live bytes {}; heaps {}, "
                                 "walked {}, skipped {}, faulted {}, bounded {}; the lock taken again by another thread {}\n",
                                 heap ? static_cast<int>(heap->outcome) : -1,
                                 heap && heap->walked,
                                 heap ? heap->figures.liveBytes : 0u,
                                 sample->heaps,
                                 sample->walked,
                                 sample->skipped,
                                 sample->faulted,
                                 sample->bounded,
                                 joined && allocated->load());
        Check(heap != nullptr && heap->outcome == HeapWalkOutcome::Faulted && ! heap->walked && heap->figures.liveBytes == 0u &&
                  heap->figures.committedBytes == 0u && sample->faulted == 1u,
              "a fault in the walk of a locked heap is caught: that heap is counted faulted and its partial figures are dropped");
        Check(sample->walked + sample->skipped + sample->faulted + sample->bounded ==
                      (std::min)(sample->heaps, static_cast<uint32_t>(sample->perHeap.size())) &&
                  find(GetProcessHeap()) && find(GetProcessHeap())->walked && sample->walked >= 1u,
              "after the fault every other heap is still walked or skipped");
        Check(joined && allocated->load(), "the handler released the faulted heap's lock: another thread allocates in it");
    }
}

// One heap retention run: the fixture on the embedded host, a heap walk every kTraceSteps steps inside each phase.
inline constexpr size_t kTraceSteps = 20u;
inline PerformanceFixtures::RunRecord RunWithHeapTrace(const PerformanceFixtures::Definition& definition,
                                                       const PerformanceFixtures::Variant& variant,
                                                       bool hardware)
{
    PerformanceFixtures::RunOptions options;
    options.hardware            = hardware;
    options.heapTraceEverySteps = kTraceSteps;
    return PerformanceFixtures::RunEmbedded(definition, variant, options);
}

[[nodiscard]] inline std::string HeapCounts(const DxUi::TestSupport::HeapWalkCounts& counts)
{
    return std::format("heaps {}: walked {}, skipped {} (set {:016x}), faulted {}, bounded {}, failed {}{}{}",
                       counts.heaps,
                       counts.walked,
                       counts.skipped,
                       counts.skippedSet,
                       counts.faulted,
                       counts.bounded,
                       counts.failed,
                       counts.truncated ? ", truncated" : "",
                       counts.debuggerPresent ? ", debugger attached" : "");
}

// The verdict is judged on the hardware adapter only (the developer's decision of 30 November 2026); WARP's figures are
// recorded, not judged. An invalid measurement has no verdict.
inline void PrintRetention(const PerformanceFixtures::RunRecord& run, const PerformanceFixtures::HeapRetention& retention)
{
    const std::string verdict = ! retention.Valid() ? "NOT A VALID MEASUREMENT: " + retention.invalidReason
                                : ! run.hardware    ? std::string("recorded, not judged")
                                : retention.peakGrowthBytes <= static_cast<int64_t>(PerformanceFixtures::kHeapRetentionGrowthLimitBytes)
                                    ? std::string("met")
                                    : std::string("NOT MET");
    std::cout << std::format("{} {} ({}, {}): free-but-committed after warm-up '{}' {} B; growth after warm-up: peak {} B at {} {}, end {} B "
                             "(committed {} B, live {} B); {} points, {} walks; baseline {}; peak {}; bound {} B: {}\n",
                             run.definition->id,
                             run.variant->name,
                             run.hardware ? "hardware" : "WARP",
                             PerformanceFixtures::ConfigurationName(),
                             retention.baselinePhase,
                             retention.baselineFreeCommittedBytes,
                             retention.peakGrowthBytes,
                             retention.peakPhase,
                             retention.peakStep ? "step " + std::to_string(*retention.peakStep) : std::string("end"),
                             retention.endGrowthBytes,
                             retention.endCommittedGrowthBytes,
                             retention.endLiveGrowthBytes,
                             retention.points,
                             retention.walks,
                             HeapCounts(retention.baselineCounts),
                             HeapCounts(retention.peakCounts),
                             PerformanceFixtures::kHeapRetentionGrowthLimitBytes,
                             verdict);
    for (const PerformanceFixtures::MemorySample& sample : run.memory)
        if (sample.heap)
            std::cout << std::format(
                "  {}{}{}: private {} B; heap live {} B in {} blocks, free-but-committed {} B (listed free {}, unlisted {}), committed {} B, "
                "reserved {} B; {}{}\n",
                sample.at,
                sample.phase.empty() ? "" : " ",
                sample.phase,
                sample.privateBytes,
                sample.heap->total.liveBytes,
                sample.heap->total.liveBlocks,
                sample.heap->total.FreeCommittedBytes(),
                sample.heap->total.freeListedBytes,
                sample.heap->total.UnlistedCommittedBytes(),
                sample.heap->total.committedBytes,
                sample.heap->total.reservedBytes,
                HeapCounts(DxUi::TestSupport::CountsOf(*sample.heap)),
                sample.heapUnswept
                    ? std::format("; unswept: live {} B, free-but-committed {} B", sample.heapUnswept->liveBytes, sample.heapUnswept->FreeCommittedBytes())
                    : std::string());
}

// Gate clause 1 on WARP, in the suite: FX9 and FX3, default variants. The gate is judged on the hardware adapter (the W9.5
// receipt); here WARP's figures are printed, recorded, not judged, and no memory figure fails the suite (its margins on a
// shared machine are a few percent of the bound). Asserted: the measurement is valid (a warm-up baseline, later points, every
// walk of every sample and trace point valid, one set of skipped heaps throughout, no debugger). Under AddressSanitizer the
// figure is not the system heap's and is printed as such.
__declspec(noinline) inline void TestFx9AndFx3HeapRetentionAfterWarmup()
{
    for (const auto* definition : {&PerformanceFixtures::Fx9::kDefinition, &PerformanceFixtures::Fx3::kDefinition})
    {
        const PerformanceFixtures::RunRecord run        = RunWithHeapTrace(*definition, definition->variants.front(), false);
        const PerformanceFixtures::HeapRetention result = PerformanceFixtures::EvaluateHeapRetention(run);
        Check(result.measured && result.points > 2u, "the heap retention gate has a warm-up baseline and later points");
        if constexpr (! DxUi::TestSupport::HeapWalkUsesSystemHeap())
            std::cout << "AddressSanitizer: the C++ allocator is not a process heap; the figures below are not the system heap's and are not judged\n";
        PrintRetention(run, result);
        Check(result.Valid(), "every walk of the run is a valid measurement, with one set of skipped heaps throughout");
        Check(result.walks ==
                  run.heapTrace.size() + static_cast<size_t>(std::ranges::count_if(run.memory, [](const auto& sample) { return sample.heap.has_value(); })),
              "the validity covers every walk, the trace points between samples included");
    }
}

// The heaps the probe skips are named in every sample, and a run in which that set changes is not valid. A serialized heap of
// a fixed size (its low-fragmentation front end can never be on) holding 8 MB is skipped: nothing is read from it, its bytes
// are in no figure, its handle is in the sample's skipped set. A heap created between two walks of a run changes the set, which
// HeapRetention::Valid refuses; a fault or a debugger makes a walk invalid.
__declspec(noinline) inline void TestHeapWalkNamesEveryHeapItSkips()
{
    using DxUi::TestSupport::HeapWalkOutcome;
    const auto before = std::make_unique<HeapWalkSample>();
    const auto after  = std::make_unique<HeapWalkSample>();
    DxUi::TestSupport::WalkProcessHeaps(*before);
    const wil::unique_hheap fixed(HeapCreate(0u, 0u, 32u << 20u)); // serialized, 32 MB fixed size
    Check(fixed != nullptr, "a fixed-size serialized heap of the test's own");
    std::vector<void*> blocks;
    for (int index = 0; index < 4'000; ++index)
        blocks.push_back(HeapAlloc(fixed.get(), 0u, 2'048u)); // 8 MB
    Check(std::ranges::none_of(blocks, [](void* block) { return block == nullptr; }), "8 MB in the fixed-size heap");
    DxUi::TestSupport::WalkProcessHeaps(*after);
    const DxUi::TestSupport::HeapWalkHeap* heap = nullptr;
    for (const DxUi::TestSupport::HeapWalkHeap& entry : after->perHeap)
        if (entry.handle == reinterpret_cast<uintptr_t>(fixed.get()))
            heap = &entry;
    const int64_t liveSeen = Delta(after->total.liveBytes, before->total.liveBytes);
    std::cout << std::format(
        "Heap walk probe, a fixed-size serialized heap holding 8 MB: outcome {}, its live bytes in the figures {}, walked live bytes moved "
        "by {} B; before: {}; after: {}\n",
        heap ? static_cast<int>(heap->outcome) : -1,
        heap ? heap->figures.liveBytes : 0u,
        liveSeen,
        HeapCounts(DxUi::TestSupport::CountsOf(*before)),
        HeapCounts(DxUi::TestSupport::CountsOf(*after)));
    Check(heap != nullptr && heap->outcome == HeapWalkOutcome::Skipped && heap->figures.liveBytes == 0u,
          "an unregistered private heap is skipped and its bytes stay out of the figures");
    Check(after->skipped == before->skipped + 1u && after->skippedSet != before->skippedSet, "the skipped heap is counted and named in the sample");
    Check(liveSeen < 4'000'000, "its 8 MB are in no figure (the growth the skipped set exposes)");
    // The set changed between two walks: a run holding both is not a valid measurement.
    PerformanceFixtures::RunRecord run;
    run.definition = &PerformanceFixtures::Fx3::kDefinition;
    run.heapTrace.push_back(PerformanceFixtures::HeapTracePoint{"a", 0u, before->total, DxUi::TestSupport::CountsOf(*before)});
    run.heapTrace.push_back(PerformanceFixtures::HeapTracePoint{"a", 1u, after->total, DxUi::TestSupport::CountsOf(*after)});
    const PerformanceFixtures::HeapRetention changed = PerformanceFixtures::EvaluateHeapRetention(run);
    std::cout << "Heap walk probe, the skipped set changed between two walks of a run: " << changed.invalidReason << '\n';
    Check(! changed.invalidReason.empty() && changed.invalidReason.starts_with("the set of skipped heaps changed"),
          "a run whose set of skipped heaps changes is not a valid measurement");
    for (void* block : blocks)
        static_cast<void>(HeapFree(fixed.get(), 0u, block));
    // Each other reason, on the counts of a valid walk.
    DxUi::TestSupport::HeapWalkCounts counts = DxUi::TestSupport::CountsOf(*after);
    Check(DxUi::TestSupport::HeapWalkInvalidReason(counts) == nullptr || counts.debuggerPresent, "the walk itself is valid (no debugger attached)");
    for (const auto& [mutate, what] : std::initializer_list<std::pair<void (*)(DxUi::TestSupport::HeapWalkCounts&), const char*>>{
             {[](DxUi::TestSupport::HeapWalkCounts& c) { c.faulted = 1u; }, "a heap faulted"},
             {[](DxUi::TestSupport::HeapWalkCounts& c) { c.bounded = 1u; }, "a heap's walk did not end"},
             {[](DxUi::TestSupport::HeapWalkCounts& c) { c.failed = 1u; }, "a heap's walk ended with an error"},
             {[](DxUi::TestSupport::HeapWalkCounts& c) { c.truncated = true; }, "the process has more heaps than the probe lists"},
             {[](DxUi::TestSupport::HeapWalkCounts& c) { c.debuggerPresent = true; }, "a debugger is attached"}})
    {
        DxUi::TestSupport::HeapWalkCounts bad = counts;
        bad.debuggerPresent                   = false;
        mutate(bad);
        const char* const reason = DxUi::TestSupport::HeapWalkInvalidReason(bad);
        Check(reason != nullptr && std::string_view(reason) == what, "each invalid walk is refused with its reason");
    }
}

// DxUi.EmbeddedTests.exe --grid-hide-release Warp|Hardware Layouts|Runs FX5|FX9: the G13 Grid cell probe's swept hide figures
// (gridCellRelease) of one run, with the cells drawn from retained layouts (as before W9.4) or from glyph runs. W9.5 uses it to
// re-measure W9.1's "hiding a Grid returns about 3 KB" in fresh processes.
inline int RunGridHideCommand(int argc, wchar_t** argv)
{
    const auto is = [&](int index, std::wstring_view a, std::wstring_view b)
    { return argc > index && (std::wstring_view(argv[index]) == a || std::wstring_view(argv[index]) == b); };
    if (argc != 5 || ! is(2, L"Warp", L"Hardware") || ! is(3, L"Layouts", L"Runs") || ! is(4, L"FX5", L"FX9"))
    {
        std::fputs("--grid-hide-release requires Warp|Hardware, Layouts|Runs and FX5|FX9.\n", stderr);
        return 2;
    }
    const bool layouts = std::wstring_view(argv[3]) == L"Layouts";
    const PerformanceFixtures::Definition& fixture =
        std::wstring_view(argv[4]) == L"FX5" ? PerformanceFixtures::Fx5::kDefinition : PerformanceFixtures::Fx9::kDefinition;
    DxUi::Grid::DebugSetGlyphRunCellsEnabled(! layouts);
    PerformanceFixtures::RunOptions options;
    options.hardware                         = std::wstring_view(argv[2]) == L"Hardware";
    options.probeGridCells                   = true;
    const PerformanceFixtures::RunRecord run = PerformanceFixtures::RunEmbedded(fixture, fixture.variants.front(), options);
    DxUi::Grid::DebugSetGlyphRunCellsEnabled(true);
    Check(run.gridCells.has_value() && run.gridCells->cells > 0u, "the probe found Grid cells to release");
    std::cout << std::format("{} {} {} cells ({}): first hide returns {} B (swept), second show adds {} B, over {} cells ({} layouts, {} from glyph runs), "
                             "{} visible cells\n",
                             fixture.id,
                             options.hardware ? "hardware" : "WARP",
                             layouts ? "layout" : "glyph-run",
                             PerformanceFixtures::ConfigurationName(),
                             run.gridCells->releasedHeapBytes,
                             run.gridCells->rebuiltHeapBytes,
                             run.gridCells->cells,
                             run.gridCells->layouts,
                             run.gridCells->glyphRunCells,
                             run.gridCells->visibleCells);
    return 0;
}

// DxUi.EmbeddedTests.exe --heap-retention-receipt Warp|Hardware <directory> FX9|FX3 [TableLimit=<n>|TableOff]: the run of clause
// 1 on one fixture (one per fresh process: an earlier fixture's freed heap would be the next one's baseline), with its heap
// trace, written as a fixture receipt; the figures are printed. Not judged here: the receipt is evidence. The optional
// experiment sets the host text-layout table's test seam before the first phase (ControlHost::DebugSetTextLayoutCacheLimitForTest,
// DebugSetTextLayoutCacheEnabledForTest): what a smaller table, or none, would retain. It changes no product default.
inline int RunReceiptCommand(int argc, wchar_t** argv)
{
    // Clause 1 is FX9's and FX3's; the other embedded fixtures run for W9.5's same-binary comparison of text work (RegionKeep).
    const PerformanceFixtures::Definition* const found =
        argc >= 5 ? PerformanceFixtures::FindFixture(PerformanceFixtures::ParseSelection(argv[4]).id) : nullptr;
    const bool known = found && found->Built() && PerformanceFixtures::Supports(found->hosts, PerformanceFixtures::Host::Embedded) && ! found->variants.empty();
    if ((argc != 5 && argc != 6) || ! known || (std::wstring_view(argv[2]) != L"Warp" && std::wstring_view(argv[2]) != L"Hardware"))
    {
        std::fputs("--heap-retention-receipt requires Warp|Hardware, an output directory, an embedded FX<N> (FX9 and FX3 for clause 1) and optionally "
                   "TableLimit=<n>, TableOff, RegionKeep, DerivedBox or RegionKeep+DerivedBox.\n",
                   stderr);
        return 2;
    }
    const bool hardware                            = std::wstring_view(argv[2]) == L"Hardware";
    const PerformanceFixtures::Definition& fixture = *found;
    std::string experiment;
    PerformanceFixtures::RunOptions options;
    options.hardware            = hardware;
    options.heapTraceEverySteps = kTraceSteps;
    if (argc == 6)
    {
        const std::wstring_view argument(argv[5]);
        constexpr std::wstring_view kLimit = L"TableLimit=";
        if (argument == L"TableOff")
        {
            experiment           = "-table-off";
            options.beforePhases = [](PerformanceFixtures::EmbeddedInstance& instance)
            { instance.View().Controls().DebugSetTextLayoutCacheEnabledForTest(false); };
        }
        else if (argument.starts_with(kLimit) && _wtoi(argument.substr(kLimit.size()).data()) > 0)
        {
            const auto limit     = static_cast<size_t>(_wtoi(argument.substr(kLimit.size()).data()));
            experiment           = "-table-limit-" + std::to_string(limit);
            options.beforePhases = [limit](PerformanceFixtures::EmbeddedInstance& instance)
            { instance.View().Controls().DebugSetTextLayoutCacheLimitForTest(limit); };
        }
        else if (argument == L"RegionKeep" || argument == L"DerivedBox" || argument == L"RegionKeep+DerivedBox")
        {
            // W9.5's baseline: region paints release nothing from the host's text layout table, as before W9.5 (process-wide).
            // DerivedBox: a Tree draws its rows' text into boxes sized bottom - top of moved positions, as before the stable box (process-wide).
            if (argument.starts_with(L"RegionKeep"))
            {
                experiment += "-region-keep";
                DxUi::Detail::SetTextLayoutRegionReleaseForTest(false);
            }
            if (argument.ends_with(L"DerivedBox"))
            {
                experiment += "-derived-box";
                DxUi::Detail::SetTreeNominalTextBoxForTest(false);
            }
        }
        else
        {
            std::fputs("--heap-retention-receipt: the experiment is TableLimit=<n>, TableOff, RegionKeep, DerivedBox or RegionKeep+DerivedBox.\n", stderr);
            return 2;
        }
        std::cout << "Experiment" << experiment << " (test seam, set before the first phase)\n";
    }
    const PerformanceFixtures::RunRecord run           = PerformanceFixtures::RunEmbedded(fixture, fixture.variants.front(), options);
    const PerformanceFixtures::HeapRetention retention = PerformanceFixtures::EvaluateHeapRetention(run);
    PrintRetention(run, retention);
    PerformanceFixtures::WriteReceiptFile(
        run, std::filesystem::path(argv[3]) / (std::string(fixture.id) + "@default-embedded-" + (hardware ? "hardware" : "warp") + experiment + ".json"));
    // The receipt is written either way (it says "valid": false and why); a measurement that is not valid fails the command.
    if (! retention.invalidReason.empty())
    {
        std::fprintf(stderr, "--heap-retention-receipt: not a valid measurement: %s\n", retention.invalidReason.c_str());
        return 1;
    }
    return 0;
}
} // namespace HeapRetentionTests
