#pragma once
// The heap-walk probe of the performance fixtures (plan item W9.5, "Heap retention"; Specs/Testing/Testing_Validation.md,
// "Performance fixtures"). Test code only: no product code calls it, and DxUi sets no heap policy (the process heap's policy
// is the application's). It walks every heap of the process with HeapWalk, one heap at a time under that heap's lock, and
// allocates nothing between HeapLock and HeapUnlock: the results go into fixed storage on the caller's stack.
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
// A heap that cannot be locked (one created with HEAP_NO_SERIALIZE) is skipped and counted, never walked unlocked. The heaps
// are locked one after another, so a sample is not one instant of the whole process; another thread's allocation between
// two heaps is in one of them. Under AddressSanitizer the C++ and CRT allocators and HeapAlloc itself (on any heap, measured
// on a heap of the test's own) are served by ASan's own allocator, which is not a process heap: the probe then sees only
// what system code allocates in the heaps, so its figures are not those of the system heap and no gate is judged on them.
#include <windows.h>

#include <array>
#include <cstdint>

namespace DxUi::TestSupport
{
inline constexpr size_t kHeapWalkMaximumHeaps = 64u;
// Regions (segments) recorded per heap to classify large blocks; a heap with more counts every busy block as a segment block
// and reports regionsOverflowed.
inline constexpr size_t kHeapWalkMaximumRegions = 256u;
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

struct HeapWalkHeap
{
    uintptr_t handle       = 0u;
    bool lowFragmentation  = false; // HeapCompatibilityInformation is 2
    bool walked            = false;
    bool regionsOverflowed = false;
    DWORD error            = ERROR_SUCCESS; // the last error of HeapWalk when it ended other than ERROR_NO_MORE_ITEMS
    HeapWalkFigures figures;
};

struct HeapWalkSample
{
    bool taken       = false;
    uint32_t heaps   = 0u; // GetProcessHeaps
    uint32_t walked  = 0u;
    uint32_t skipped = 0u;    // could not be locked
    uint32_t failed  = 0u;    // the walk ended with an error
    bool truncated   = false; // more heaps than kHeapWalkMaximumHeaps: the rest are not walked
    HeapWalkFigures total;
    std::array<uint64_t, kHeapWalkSizeClasses> liveBytesByClass{};
    std::array<uint64_t, kHeapWalkSizeClasses> freeListedBytesByClass{};
    std::array<HeapWalkHeap, kHeapWalkMaximumHeaps> perHeap{};
};

// Walks every heap of the process into `sample`. Allocates nothing; the caller owns the storage (about 10 KB).
inline void WalkProcessHeaps(HeapWalkSample& sample) noexcept
{
    sample = HeapWalkSample{};
    std::array<HANDLE, kHeapWalkMaximumHeaps> heaps{};
    const DWORD count = GetProcessHeaps(static_cast<DWORD>(heaps.size()), heaps.data());
    sample.heaps      = count;
    sample.truncated  = count > heaps.size();
    const DWORD walk  = sample.truncated ? static_cast<DWORD>(heaps.size()) : count;
    for (DWORD index = 0u; index < walk; ++index)
    {
        HeapWalkHeap& heap  = sample.perHeap[index];
        heap.handle         = reinterpret_cast<uintptr_t>(heaps[index]);
        ULONG compatibility = 0u;
        SIZE_T returned     = 0u;
        if (HeapQueryInformation(heaps[index], HeapCompatibilityInformation, &compatibility, sizeof(compatibility), &returned) != FALSE)
            heap.lowFragmentation = compatibility == 2u;
        if (HeapLock(heaps[index]) == FALSE)
        {
            ++sample.skipped;
            continue;
        }
        // Between the lock and the unlock: arithmetic into fixed storage only. Two walks: the first records every region's
        // address range, so the second can tell a block outside all of them (a large block) from one in a region that is
        // listed after it (a low-fragmentation block of a newer segment).
        HeapWalkFigures& figures = heap.figures;
        PROCESS_HEAP_ENTRY entry{};
        struct Range
        {
            const BYTE* first = nullptr;
            const BYTE* last  = nullptr;
        };
        std::array<Range, kHeapWalkMaximumRegions> regions{};
        size_t regionCount = 0u;
        while (HeapWalk(heaps[index], &entry) != FALSE)
            if ((entry.wFlags & PROCESS_HEAP_REGION) != 0u)
            {
                if (regionCount < regions.size())
                    regions[regionCount] = Range{static_cast<const BYTE*>(entry.Region.lpFirstBlock), static_cast<const BYTE*>(entry.Region.lpLastBlock)};
                ++regionCount;
            }
        heap.regionsOverflowed = regionCount > regions.size();
        const auto inRegion    = [&](const void* data) noexcept
        {
            if (heap.regionsOverflowed)
                return true; // not classified: counted as a segment block
            const BYTE* const address = static_cast<const BYTE*>(data);
            for (size_t region = 0u; region < regionCount; ++region)
                if (address >= regions[region].first && address < regions[region].last)
                    return true;
            return false;
        };
        entry = PROCESS_HEAP_ENTRY{};
        while (HeapWalk(heaps[index], &entry) != FALSE)
        {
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
                sample.liveBytesByClass[HeapWalkSizeClass(entry.cbData)] += entry.cbData;
                // A few small busy entries of the heap's own header sit before its first region's first block; they are on
                // committed pages the region counts, so only a block larger than any segment allocation is large.
                if (entry.cbData > kHeapWalkLargeBlockMinimumBytes && ! inRegion(entry.lpData))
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
            sample.freeListedBytesByClass[HeapWalkSizeClass(entry.cbData)] += entry.cbData;
        }
        const DWORD ended = GetLastError();
        HeapUnlock(heaps[index]);
        heap.walked = true;
        ++sample.walked;
        if (ended != ERROR_NO_MORE_ITEMS)
        {
            heap.error = ended;
            ++sample.failed;
        }
        HeapWalkFigures& total = sample.total;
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
    }
    sample.taken = true;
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
