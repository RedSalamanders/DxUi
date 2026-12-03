#pragma once
// The heap-walk probe of the performance fixtures (plan item W9.5, "Heap retention"; Specs/Testing/Testing_Validation.md,
// "Performance fixtures"). Test code only: no product code calls it, and DxUi sets no heap policy (the process heap's policy
// is the application's). It walks, one heap at a time and under that heap's lock, every heap of the process whose lock is
// known to exclude other threads (below), and allocates nothing between HeapLock and HeapUnlock: the results go into fixed
// storage the caller owns.
//
// What it counts, per heap and in total (Windows NT heap, as HeapWalk reports it):
// - live bytes and blocks: busy entries, cbData (the size the caller asked for). Low-fragmentation heap (LFH) blocks are
//   reported one by one, like back-end blocks (validated by TestHeapWalkProbeMeasuresKnownAllocations: 4,000 blocks of 64 B
//   move the figure by exactly 256,000 B and 4,000 blocks). A block too large for a segment (a VirtualAlloc'd block, over
//   about 1 MB) is a busy entry outside every region: it is live and "large".
// - listed free bytes and blocks: entries that are neither busy, a region nor an uncommitted range, cbData. Free LFH slots
//   of a subsegment still in use are listed here.
// - committed bytes: the regions' committed size plus each large block (cbData + cbOverhead; its page rounding is not seen).
//   A block is large when it lies in no region of its heap: the heap is walked twice under its lock, first for the regions'
//   address ranges, because a block of a newer segment can be listed before that segment's region.
// - reserved bytes: committed plus the regions' uncommitted size. Uncommitted ranges are address space, never "free".
// - free-but-committed bytes, the figure of the gate: committed bytes minus live bytes minus the headers of live blocks. It
//   holds the listed free blocks and their headers, the regions' own headers, and committed pages HeapWalk lists as nothing
//   at all (an LFH subsegment emptied and kept by the LFH: freeing 2,000 blocks of 1,000 B left about 380 KB committed that
//   no entry lists). `unlistedCommittedBytes` is that last part with the region headers.
//
// Which heaps it walks, and what is guaranteed (documented API only; no heap structure is read):
// - HeapLock excludes other threads only from a serialized heap. Its behavior on HEAP_NO_SERIALIZE heaps is undefined.
//   Normal samples walk the process heap, which the system uses concurrently. A test may also supply a live private heap it
//   created with serialization enabled and whose callers serialize their accesses. HeapCompatibilityInformation describes
//   the front end of an admitted heap. Hosted ARM64 reported 2 for a heap created with HEAP_NO_SERIALIZE, so the value cannot
//   establish serialization. Every other heap is listed with its handle, never locked nor walked, and counted in `skipped`.
//   Its bytes are in no figure. The figures of a walked heap are those of a heap no other thread allocated in
//   or freed into during its walk.
// - Nothing is read from a skipped heap. No documented call reads a heap's size without its serialization: HeapWalk,
//   HeapCompact and HeapValidate take the lock a HEAP_NO_SERIALIZE heap does not have, and the documentation of HeapSummary
//   (Windows 10 build 20348) says nothing about locking or serialization, so it gives no guarantee either. A skipped heap can
//   therefore hold growth no heap figure shows (an unregistered serialized heap is one: the test
//   TestHeapWalkNamesEveryHeapItSkips holds 8 MB in one). What the probe gives instead: every sample carries the count and the
//   identity of the skipped heaps (skippedSet) beside its figures, and a run is not a valid measurement when that set changes
//   between two of its walks (a heap created or destroyed in the run, which then held or returned bytes unseen); a heap that
//   was skipped for the whole run is named in each sample, and its growth shows only in private bytes, sampled beside.
// - A walk with a debugger attached, more heaps than kHeapWalkMaximumHeaps, a heap faulted or bounded, or a walk that ended
//   with an error is not a valid measurement (HeapWalkInvalidReason): a gate fails on it and never judges its figures.
// - A heap another thread destroys between GetProcessHeaps and its walk, or while it is walked, is not kept alive by any
//   lock. The query, the lock, both walks and the unlock of each heap run under a structured exception handler: an access
//   fault there is caught, the lock is released if it was taken, the heap's figures are dropped and it is counted in
//   `faulted`. A walk that lists more than kHeapWalkMaximumEntries entries is stopped, its figures dropped and the heap
//   counted in `bounded`. Its test raises an access violation in the middle of the walk of a locked heap of its own, between
//   two calls of HeapWalk: that heap is counted faulted with no figure, its lock is free again, every other heap is still
//   walked and the process goes on. Not covered: a fault raised inside a call of HeapWalk itself (in the system's heap code
//   while it holds the heap's internal state); the handler then runs and calls HeapUnlock, but no test shows the heap is left
//   usable, and the probe cannot raise such a fault without corrupting a heap.
//   Not guaranteed: an access fault is the only failure caught (any other exception is not handled here); when the system's
//   heap code itself reports a heap corrupt (its fail-fast, which ends the process and which no handler catches), the probe
//   cannot prevent it, and a heap destroyed under the walk could be read so; and a heap destroyed while it is walked can make
//   the walk read memory reused by something else without faulting. The fixtures' processes destroy no heap while they sample,
//   and no sample of the receipts has counted a heap faulted or bounded.
// The heaps are locked one after another, so a sample is not one instant of the whole process; another thread's allocation
// between two heaps is in one of them. Under AddressSanitizer the C++ and CRT allocators and HeapAlloc itself (on any heap,
// measured on a heap of the test's own) are served by ASan's own allocator, which is not a process heap: the probe then sees
// only what system code allocates in the heaps, so its figures are not those of the system heap and no gate is judged on them.
#include <windows.h>

#include <array>
#include <cstdint>

namespace DxUi::TestSupport
{
inline constexpr size_t kHeapWalkMaximumHeaps = 64u;
// Regions (segments) recorded per heap to classify large blocks; a heap with more counts every busy block as a segment block
// and reports regionsOverflowed.
inline constexpr size_t kHeapWalkMaximumRegions = 256u;
// Entries one walk of one heap may list before it is stopped and the heap's figures dropped: a walk that lists more is
// treated as one that does not end.
inline constexpr uint64_t kHeapWalkMaximumEntries = 64u * 1024u * 1024u;
// The NT heap serves blocks up to about 508 KB from its segments on 64-bit Windows; a block outside every region and larger
// than this is a VirtualAlloc'd large block.
inline constexpr uint64_t kHeapWalkLargeBlockMinimumBytes = 64u * 1024u;
// Size classes of the histograms: class 0 holds blocks of at most 16 B, class n blocks of (8 << n, 16 << n] B, the last
// class everything larger than 8 MiB.
inline constexpr size_t kHeapWalkSizeClasses = 21u;

[[nodiscard]] constexpr size_t HeapWalkSizeClass(uint64_t bytes) noexcept
{
    size_t index = 0u;
    for (uint64_t limit = 16u; bytes > limit && index + 1u < kHeapWalkSizeClasses; limit <<= 1u)
        ++index;
    return index;
}
[[nodiscard]] constexpr uint64_t HeapWalkSizeClassLimit(size_t index) noexcept
{
    return index + 1u < kHeapWalkSizeClasses ? uint64_t{16u} << index : UINT64_MAX;
}

struct HeapWalkFigures
{
    uint64_t liveBytes             = 0u;
    uint64_t liveBlocks            = 0u;
    uint64_t liveOverheadBytes     = 0u;
    uint64_t freeListedBytes       = 0u;
    uint64_t freeListedBlocks      = 0u;
    uint64_t freeOverheadBytes     = 0u;
    uint64_t committedBytes        = 0u;
    uint64_t reservedBytes         = 0u;
    uint64_t largeBytes            = 0u; // busy blocks outside every region (VirtualAlloc'd)
    uint64_t largeBlocks           = 0u;
    uint64_t uncommittedRangeBytes = 0u;
    // Committed bytes that hold no live block and no header of one.
    [[nodiscard]] constexpr uint64_t FreeCommittedBytes() const noexcept
    {
        const uint64_t occupied = liveBytes + liveOverheadBytes;
        return committedBytes > occupied ? committedBytes - occupied : 0u;
    }
    // Committed bytes HeapWalk lists as no entry: region headers and pages an emptied LFH subsegment keeps.
    [[nodiscard]] constexpr uint64_t UnlistedCommittedBytes() const noexcept
    {
        const uint64_t listed = liveBytes + liveOverheadBytes + freeListedBytes + freeOverheadBytes;
        return committedBytes > listed ? committedBytes - listed : 0u;
    }
};

// What became of one listed heap.
enum class HeapWalkOutcome : uint8_t
{
    NotWalked, // not reached: more heaps than kHeapWalkMaximumHeaps
    Walked,    // walked under its lock; its figures are in the totals
    Skipped,   // its serialization is not established: never locked nor walked
    Faulted,   // an access fault in its query, lock, walk or unlock, or a refused lock: figures dropped
    Bounded,   // a walk listed more than kHeapWalkMaximumEntries entries: figures dropped
};

struct HeapWalkHeap
{
    uintptr_t handle        = 0u;
    HeapWalkOutcome outcome = HeapWalkOutcome::NotWalked;
    bool processHeap        = false; // GetProcessHeap
    bool lowFragmentation   = false; // HeapCompatibilityInformation is 2
    bool walked             = false; // outcome == Walked
    bool regionsOverflowed  = false;
    DWORD error             = ERROR_SUCCESS; // the last error of HeapWalk when it ended other than ERROR_NO_MORE_ITEMS
    HeapWalkFigures figures;
};

// The size-class histograms of one heap's walk.
struct HeapWalkHistograms
{
    std::array<uint64_t, kHeapWalkSizeClasses> liveBytesByClass{};
    std::array<uint64_t, kHeapWalkSizeClasses> freeListedBytesByClass{};
};

// What became of the heaps of one walk, kept beside every figure the walk feeds (a memory sample, a trace point between two
// samples): the counts, whether a debugger was attached, and the identity of the skipped heaps.
struct HeapWalkCounts
{
    uint32_t heaps       = 0u;
    uint32_t walked      = 0u;
    uint32_t skipped     = 0u;
    uint32_t faulted     = 0u;
    uint32_t bounded     = 0u;
    uint32_t failed      = 0u;
    bool truncated       = false;
    bool debuggerPresent = false;
    uint64_t skippedSet  = 0u; // HeapWalkSample::skippedSet
};

struct HeapWalkSample
{
    bool taken       = false;
    uint32_t heaps   = 0u; // GetProcessHeaps
    uint32_t walked  = 0u;
    uint32_t skipped = 0u;    // serialization not established: not locked, not walked, in no figure
    uint32_t faulted = 0u;    // an access fault was caught: figures dropped
    uint32_t bounded = 0u;    // a walk did not end within kHeapWalkMaximumEntries: figures dropped
    uint32_t failed  = 0u;    // the walk ended with an error other than ERROR_NO_MORE_ITEMS (figures kept, as listed)
    bool truncated   = false; // more heaps than kHeapWalkMaximumHeaps: the rest are not walked
    // IsDebuggerPresent when the walk began. Under a debugger the system turns the low-fragmentation front end off on the heaps
    // it creates, so every heap but the process heap is skipped: the sample is not a valid measurement.
    bool debuggerPresent = false;
    // The identity of the skipped heaps: a sum of a mix of each skipped handle, the same whatever the order of the list. Two
    // samples of one run with different sets have heaps that came or went unseen between them.
    uint64_t skippedSet = 0u;
    HeapWalkFigures total; // the walked heaps only
    std::array<uint64_t, kHeapWalkSizeClasses> liveBytesByClass{};
    std::array<uint64_t, kHeapWalkSizeClasses> freeListedBytesByClass{};
    std::array<HeapWalkHeap, kHeapWalkMaximumHeaps> perHeap{};
};

namespace HeapWalkDetail
{
// The fault the probe's own test raises (TestHeapWalkWalksOnlyHeapsWhoseLockExcludesOthers): when set to a heap of that test's
// own, the second walk of that heap raises an access violation after its first entry is counted, while the heap is locked, so
// the handler of WalkOneHeap runs on that path. Null everywhere else.
inline HANDLE g_raiseAccessViolationInWalkOf = nullptr;

// The two walks of one locked heap. Trivial locals only: it runs inside the structured exception handler of WalkOneHeap.
// Returns false when a walk listed more than kHeapWalkMaximumEntries entries.
[[nodiscard]] inline bool WalkLockedHeap(HANDLE handle, HeapWalkHeap& heap, HeapWalkHistograms& histograms) noexcept
{
    struct Range
    {
        const BYTE* first = nullptr;
        const BYTE* last  = nullptr;
    };
    std::array<Range, kHeapWalkMaximumRegions> regions{};
    size_t regionCount = 0u;
    uint64_t entries   = 0u;
    PROCESS_HEAP_ENTRY entry{};
    while (HeapWalk(handle, &entry) != FALSE)
    {
        if (++entries > kHeapWalkMaximumEntries)
            return false;
        if ((entry.wFlags & PROCESS_HEAP_REGION) != 0u)
        {
            if (regionCount < regions.size())
                regions[regionCount] = Range{static_cast<const BYTE*>(entry.Region.lpFirstBlock), static_cast<const BYTE*>(entry.Region.lpLastBlock)};
            ++regionCount;
        }
    }
    heap.regionsOverflowed   = regionCount > regions.size();
    HeapWalkFigures& figures = heap.figures;
    entries                  = 0u;
    entry                    = PROCESS_HEAP_ENTRY{};
    while (HeapWalk(handle, &entry) != FALSE)
    {
        if (++entries > kHeapWalkMaximumEntries)
            return false;
        if (entries > 1u && handle == g_raiseAccessViolationInWalkOf) [[unlikely]]
            RaiseException(EXCEPTION_ACCESS_VIOLATION, 0u, 0u, nullptr);
        if ((entry.wFlags & PROCESS_HEAP_REGION) != 0u)
        {
            figures.committedBytes += entry.Region.dwCommittedSize;
            figures.reservedBytes += static_cast<uint64_t>(entry.Region.dwCommittedSize) + entry.Region.dwUnCommittedSize;
            continue;
        }
        if ((entry.wFlags & PROCESS_HEAP_UNCOMMITTED_RANGE) != 0u)
        {
            figures.uncommittedRangeBytes += entry.cbData;
            continue;
        }
        if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0u)
        {
            figures.liveBytes += entry.cbData;
            ++figures.liveBlocks;
            figures.liveOverheadBytes += entry.cbOverhead;
            histograms.liveBytesByClass[HeapWalkSizeClass(entry.cbData)] += entry.cbData;
            // A few small busy entries of the heap's own header sit before its first region's first block; they are on
            // committed pages the region counts, so only a block larger than any segment allocation is large.
            bool inRegion = heap.regionsOverflowed; // not classified: counted as a segment block
            for (size_t region = 0u; region < regionCount && ! inRegion; ++region)
                inRegion = static_cast<const BYTE*>(entry.lpData) >= regions[region].first && static_cast<const BYTE*>(entry.lpData) < regions[region].last;
            if (entry.cbData > kHeapWalkLargeBlockMinimumBytes && ! inRegion)
            {
                figures.largeBytes += entry.cbData;
                ++figures.largeBlocks;
                const uint64_t committed = static_cast<uint64_t>(entry.cbData) + entry.cbOverhead;
                figures.committedBytes += committed;
                figures.reservedBytes += committed;
            }
            continue;
        }
        figures.freeListedBytes += entry.cbData;
        ++figures.freeListedBlocks;
        figures.freeOverheadBytes += entry.cbOverhead;
        histograms.freeListedBytesByClass[HeapWalkSizeClass(entry.cbData)] += entry.cbData;
    }
    const DWORD ended = GetLastError();
    if (ended != ERROR_NO_MORE_ITEMS)
        heap.error = ended;
    return true;
}

// Whether a heap's lock is known to exclude other threads (Support.Tests.HeapWalk.h, top). Under the caller's handler.
[[nodiscard]] inline bool SerializationEstablished(HANDLE handle, HANDLE ownedSerializedHeap, HeapWalkHeap& heap) noexcept
{
    heap.processHeap = handle == GetProcessHeap();
    if (! heap.processHeap && (ownedSerializedHeap == nullptr || handle != ownedSerializedHeap))
        return false;

    ULONG compatibility = 0u;
    SIZE_T returned     = 0u;
    if (HeapQueryInformation(handle, HeapCompatibilityInformation, &compatibility, sizeof(compatibility), &returned) != FALSE)
        heap.lowFragmentation = compatibility == 2u;
    return true;
}
} // namespace HeapWalkDetail

// One heap, guarded: decides, locks, walks and unlocks it under a structured exception handler (no object with a destructor
// lives in this frame). `heap.outcome` says what became of it. Usable on any handle, a stale one included.
inline void WalkOneHeap(HANDLE handle, HeapWalkHeap& heap, HeapWalkHistograms& histograms, HANDLE ownedSerializedHeap = nullptr) noexcept
{
    heap         = HeapWalkHeap{};
    heap.handle  = reinterpret_cast<uintptr_t>(handle);
    histograms   = HeapWalkHistograms{};
    heap.outcome = HeapWalkOutcome::Faulted; // until the walk ends
    bool locked  = false;
    __try
    {
        if (! HeapWalkDetail::SerializationEstablished(handle, ownedSerializedHeap, heap))
            heap.outcome = HeapWalkOutcome::Skipped;
        else if (HeapLock(handle) != FALSE) // a serialized heap that refuses its lock is gone or no heap: Faulted
        {
            locked               = true;
            const bool completed = HeapWalkDetail::WalkLockedHeap(handle, heap, histograms);
            locked               = false;
            static_cast<void>(HeapUnlock(handle));
            heap.outcome = completed ? HeapWalkOutcome::Walked : HeapWalkOutcome::Bounded;
        }
    }
    __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION || GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR ? EXCEPTION_EXECUTE_HANDLER
                                                                                                                : EXCEPTION_CONTINUE_SEARCH)
    {
        heap.outcome = HeapWalkOutcome::Faulted;
        if (locked)
        {
            __try
            {
                static_cast<void>(HeapUnlock(handle));
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
            }
        }
    }
    if (heap.outcome != HeapWalkOutcome::Walked)
    {
        // Dropped: a partial walk is in no figure.
        heap.figures           = HeapWalkFigures{};
        heap.regionsOverflowed = false;
        heap.error             = ERROR_SUCCESS;
        histograms             = HeapWalkHistograms{};
        return;
    }
    heap.walked = true;
}

// Samples the heap roster without allocating. The caller owns the storage and any explicitly admitted serialized heap.
inline void WalkProcessHeaps(HeapWalkSample& sample, HANDLE ownedSerializedHeap = nullptr) noexcept
{
    sample                 = HeapWalkSample{};
    sample.debuggerPresent = IsDebuggerPresent() != FALSE;
    std::array<HANDLE, kHeapWalkMaximumHeaps> heaps{};
    const DWORD count = GetProcessHeaps(static_cast<DWORD>(heaps.size()), heaps.data());
    sample.heaps      = count;
    sample.truncated  = count > heaps.size();
    const DWORD walk  = sample.truncated ? static_cast<DWORD>(heaps.size()) : count;
    for (DWORD index = 0u; index < walk; ++index)
    {
        HeapWalkHeap& heap = sample.perHeap[index];
        HeapWalkHistograms histograms;
        WalkOneHeap(heaps[index], heap, histograms, ownedSerializedHeap);
        switch (heap.outcome)
        {
            case HeapWalkOutcome::Skipped:
            {
                ++sample.skipped;
                // splitmix64 of the handle: an order-independent sum identifies the set.
                uint64_t mixed = heap.handle + 0x9E3779B97F4A7C15ull;
                mixed          = (mixed ^ (mixed >> 30u)) * 0xBF58476D1CE4E5B9ull;
                mixed          = (mixed ^ (mixed >> 27u)) * 0x94D049BB133111EBull;
                sample.skippedSet += mixed ^ (mixed >> 31u);
                continue;
            }
            case HeapWalkOutcome::Faulted: ++sample.faulted; continue;
            case HeapWalkOutcome::Bounded: ++sample.bounded; continue;
            case HeapWalkOutcome::NotWalked: continue;
            case HeapWalkOutcome::Walked: break;
        }
        ++sample.walked;
        if (heap.error != ERROR_SUCCESS)
            ++sample.failed;
        const HeapWalkFigures& figures = heap.figures;
        HeapWalkFigures& total         = sample.total;
        total.liveBytes += figures.liveBytes;
        total.liveBlocks += figures.liveBlocks;
        total.liveOverheadBytes += figures.liveOverheadBytes;
        total.freeListedBytes += figures.freeListedBytes;
        total.freeListedBlocks += figures.freeListedBlocks;
        total.freeOverheadBytes += figures.freeOverheadBytes;
        total.committedBytes += figures.committedBytes;
        total.reservedBytes += figures.reservedBytes;
        total.largeBytes += figures.largeBytes;
        total.largeBlocks += figures.largeBlocks;
        total.uncommittedRangeBytes += figures.uncommittedRangeBytes;
        for (size_t sizeClass = 0u; sizeClass < kHeapWalkSizeClasses; ++sizeClass)
        {
            sample.liveBytesByClass[sizeClass] += histograms.liveBytesByClass[sizeClass];
            sample.freeListedBytesByClass[sizeClass] += histograms.freeListedBytesByClass[sizeClass];
        }
    }
    sample.taken = true;
}

[[nodiscard]] constexpr HeapWalkCounts CountsOf(const HeapWalkSample& sample) noexcept
{
    return HeapWalkCounts{sample.heaps,
                          sample.walked,
                          sample.skipped,
                          sample.faulted,
                          sample.bounded,
                          sample.failed,
                          sample.truncated,
                          sample.debuggerPresent,
                          sample.skippedSet};
}

// Why a walk is not a valid measurement, or nullptr when it is: a debugger was attached, more heaps than the probe lists, a
// heap faulted, a walk did not end or ended with an error. A gate fails on an invalid walk; it never judges its figures.
[[nodiscard]] constexpr const char* HeapWalkInvalidReason(const HeapWalkCounts& counts) noexcept
{
    if (counts.debuggerPresent)
        return "a debugger is attached";
    if (counts.truncated)
        return "the process has more heaps than the probe lists";
    if (counts.faulted != 0u)
        return "a heap faulted";
    if (counts.bounded != 0u)
        return "a heap's walk did not end";
    if (counts.failed != 0u)
        return "a heap's walk ended with an error";
    if (counts.walked + counts.skipped != counts.heaps)
        return "a listed heap was neither walked nor skipped";
    return nullptr;
}

[[nodiscard]] constexpr uint32_t LowFragmentationHeaps(const HeapWalkSample& sample) noexcept
{
    uint32_t count = 0u;
    for (const HeapWalkHeap& heap : sample.perHeap)
        count += heap.walked && heap.lowFragmentation ? 1u : 0u;
    return count;
}

[[nodiscard]] constexpr bool HeapWalkUsesSystemHeap() noexcept
{
#if defined(__SANITIZE_ADDRESS__)
    return false;
#else
    return true;
#endif
}
} // namespace DxUi::TestSupport
