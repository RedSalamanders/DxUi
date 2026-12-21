#include <DxUi/Failure.h>

#include "DxUi.Internal.h"
#include "Support/Diagnostics.h"
#include "Support/LayoutScopes.Tests.Hooks.h"

#include "Support/MeasureCache.Tests.Hooks.h"
#include <atomic>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <dwrite_1.h>
#include <exception>
#include <limits>
#include <new>
#include <span>
#include <type_traits>
#include <typeinfo>
#include <utility>

namespace DxUi
{
namespace
{
[[nodiscard]] bool IsExtent(float value) noexcept
{
    return std::isfinite(value) && value >= 0.0f;
}

[[nodiscard]] bool SameRect(const D2D1_RECT_F& a, const D2D1_RECT_F& b) noexcept
{
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

void ApplyMinimum(const LayoutConstraints& constraints, DesiredSize& result) noexcept
{
    result.sizeDip.width  = (std::max)(result.sizeDip.width, constraints.minimumDip.width);
    result.sizeDip.height = (std::max)(result.sizeDip.height, constraints.minimumDip.height);
    result.overflow       = result.overflow || (constraints.maximumWidthDip && result.sizeDip.width > *constraints.maximumWidthDip) ||
                            (constraints.maximumHeightDip && result.sizeDip.height > *constraints.maximumHeightDip);
}

// The first line's metrics (its baseline is the measured baseline), with no heap allocation for up to kStackLineMetrics
// lines; a layout with more lines reads them into a heap buffer, counted as text.lineMetricsHeapFallbacks.
inline constexpr UINT32 kStackLineMetrics = 16u;
[[nodiscard]] HRESULT ReadFirstLineMetrics(IDWriteTextLayout& layout, DWRITE_LINE_METRICS& first)
{
    std::array<DWRITE_LINE_METRICS, kStackLineMetrics> lines{};
    UINT32 lineCount = 0u;
    HRESULT hr       = layout.GetLineMetrics(lines.data(), kStackLineMetrics, &lineCount);
    if (SUCCEEDED(hr))
    {
        if (lineCount == 0u)
            return E_FAIL;
        first = lines.front();
        return S_OK;
    }
    if (hr != E_NOT_SUFFICIENT_BUFFER)
        return hr;
    if (lineCount == 0u || lineCount > kMaxIntrinsicTextUnits + 1u)
        return E_FAIL;
    ++Detail::Work().text.lineMetricsHeapFallbacks;
    std::vector<DWRITE_LINE_METRICS> heap(lineCount);
    hr = layout.GetLineMetrics(heap.data(), lineCount, &lineCount);
    if (FAILED(hr))
        return hr;
    first = heap.front();
    return S_OK;
}

// Measurement uses the same host formats as paint, but retains only numbers in its owning container. A missing
// public maximum is unbounded; DirectWrite requires a finite layout extent, so FLT_MAX is confined to this adapter.
[[nodiscard]] HRESULT MeasureText(const MeasureContext& context,
                                  const LayoutConstraints& constraints,
                                  std::wstring_view text,
                                  FontRole role,
                                  FlowDirection flow,
                                  bool wrap,
                                  float horizontalChrome,
                                  float verticalChrome,
                                  float baselineInset,
                                  float minimumHeight,
                                  DesiredSize& result,
                                  IDWriteTextFormat* configuredFormat = nullptr)
{
    if (text.size() > kMaxIntrinsicTextUnits)
        return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    const size_t shapedUnits = text.empty() ? 2u : text.size();
    if (context.remainingTextUnits)
    {
        if (*context.remainingTextUnits < shapedUnits)
            return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
        *context.remainingTextUnits -= shapedUnits;
    }
    auto* const factory = context.host.GetWriteFactory();
    auto* const format  = configuredFormat ? configuredFormat : context.host.GetTextFormat(role);
    if (! factory || ! format)
        return E_FAIL;
    const bool empty = text.empty();
    if (empty)
        text = L"Ag";
    const float width =
        wrap && constraints.maximumWidthDip ? (std::max)(0.0f, *constraints.maximumWidthDip - horizontalChrome) : (std::numeric_limits<float>::max)();
    wil::com_ptr<IDWriteTextLayout> layout;
    HRESULT hr =
        CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, (std::numeric_limits<float>::max)(), layout.put());
    if (FAILED(hr) || ! layout)
        return FAILED(hr) ? hr : E_FAIL;
    hr = layout->SetWordWrapping(wrap && ! empty ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    if (FAILED(hr))
        return hr;
    hr = layout->SetReadingDirection(ResolveReadingDirection(flow));
    if (FAILED(hr))
        return hr;
    hr = layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    if (FAILED(hr))
        return hr;
    hr = layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    if (FAILED(hr))
        return hr;
    DWRITE_TEXT_METRICS metrics{};
    hr = layout->GetMetrics(&metrics);
    if (FAILED(hr))
        return hr;
    DWRITE_LINE_METRICS firstLine{};
    hr = ReadFirstLineMetrics(*layout, firstLine);
    if (FAILED(hr))
        return hr;
    // A wrapped line's trailing space hangs past the width it wrapped to, so wrapped text is as wide as its ink; one line
    // keeps its trailing space, which separates it from what follows.
    const float textWidth = wrap ? metrics.width : metrics.widthIncludingTrailingWhitespace;
    result.sizeDip        = D2D1::SizeF((empty ? 0.0f : textWidth) + horizontalChrome, (std::max)(minimumHeight, metrics.height + verticalChrome));
    result.baselineDip    = baselineInset + firstLine.baseline;
    ApplyMinimum(constraints, result);
    return S_OK;
}

[[nodiscard]] float InteractiveHeight(const Control& control) noexcept
{
    return control.GetDensity() == Density::Compact ? 24.0f : 32.0f;
}

[[nodiscard]] bool ValidOptions(const FlexChildOptions& options) noexcept
{
    return AreValidLayoutConstraints(options.constraints) && IsExtent(options.grow) &&
           (! options.explicitSizeDip || (IsExtent(options.explicitSizeDip->width) && IsExtent(options.explicitSizeDip->height))) &&
           (options.alignment == LayoutAlignment::Start || options.alignment == LayoutAlignment::Center || options.alignment == LayoutAlignment::End ||
            options.alignment == LayoutAlignment::Stretch);
}

// A line consumes each returned edge as its next anchor, so an outward correction cannot overlap later children.
HRESULT AdvanceLayoutEdge(float anchor,
                          float extent,
                          bool reverse,
                          const std::optional<float>& maximum,
                          float& edge,
                          const std::optional<float>& intrinsicMinimum = std::nullopt) noexcept
{
    const float required = intrinsicMinimum ? *intrinsicMinimum : extent;
    if (! std::isfinite(anchor) || ! IsExtent(extent) || ! IsExtent(required) || required > extent)
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    float staged = reverse ? anchor - extent : anchor + extent;
    double span  = reverse ? static_cast<double>(anchor) - staged : static_cast<double>(staged) - anchor;
    if (! std::isfinite(span) || span < 0.0 || span > (std::numeric_limits<float>::max)() || (required > 0.0f && span <= 0.0))
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    if (span < required)
    {
        staged = std::nextafter(staged, reverse ? -(std::numeric_limits<float>::infinity)() : (std::numeric_limits<float>::infinity)());
        span   = reverse ? static_cast<double>(anchor) - staged : static_cast<double>(staged) - anchor;
    }
    // Grow and Stretch are optional additions above an intrinsic minimum. Floor their endpoint within the
    // requested allocation/cap instead of making that extra space an impossible authoritative minimum.
    if (required < extent && span > extent)
    {
        const float inward      = std::nextafter(staged, anchor);
        const double inwardSpan = reverse ? static_cast<double>(anchor) - inward : static_cast<double>(inward) - anchor;
        if (inwardSpan >= required)
        {
            staged = inward;
            span   = inwardSpan;
        }
    }
    // An intrinsic extent may already exceed a maximum. A maximum that actually caps this extent cannot be exceeded
    // to repair endpoint rounding by more than one representable step of the endpoint: a fixed extent (its minimum
    // equal to its maximum) at an inexact anchor has no endpoint exactly at its span. That step is accepted only while
    // it is far below the extent, so coordinates too coarse for the extent still fail.
    bool exceedsMaximum = maximum && *maximum >= extent && span > *maximum;
    if (exceedsMaximum && std::isfinite(staged))
    {
        const double step = std::abs(static_cast<double>(staged) - std::nextafter(staged, anchor));
        exceedsMaximum    = span - *maximum > step || step > static_cast<double>(extent) / 1024.0;
    }
    if (! std::isfinite(staged) || ! std::isfinite(span) || span < required || span > (std::numeric_limits<float>::max)() || exceedsMaximum)
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    edge = staged;
    return S_OK;
}

#if defined(_DEBUG)
// Debug verification of measure-cache hits (Detail::SetMeasureCacheVerificationForTest): off unless a test enables it.
thread_local bool g_verifyMeasureCacheHits = false;
#endif

[[nodiscard]] bool SameDesired(const DesiredSize& a, const DesiredSize& b) noexcept
{
    return a.sizeDip.width == b.sizeDip.width && a.sizeDip.height == b.sizeDip.height && a.baselineDip == b.baselineDip && a.overflow == b.overflow;
}

// W6.3 test seams (Support/LayoutScopes.Tests.Hooks.h).
// Debug builds only: DXUI_LAYOUT_SCOPES=0 turns layout scopes off for a test program (an A/B comparison).
[[nodiscard]] bool LayoutScopesFromEnvironment() noexcept
{
#if defined(_DEBUG)
    wchar_t value[8]{};
    const DWORD length = GetEnvironmentVariableW(L"DXUI_LAYOUT_SCOPES", value, static_cast<DWORD>(std::size(value)));
    return ! (length == 1u && value[0] == L'0');
#else
    return true;
#endif
}
thread_local bool g_layoutScopePruning    = LayoutScopesFromEnvironment();
thread_local bool g_layoutCutoffUnchecked = false;
#if defined(_DEBUG)
[[nodiscard]] bool LayoutVerifyFromEnvironment() noexcept
{
    wchar_t value[8]{};
    const DWORD length = GetEnvironmentVariableW(L"DXUI_LAYOUT_VERIFY", value, static_cast<DWORD>(std::size(value)));
    return length == 1u && value[0] == L'1';
}
thread_local bool g_verifyLayoutScopes = LayoutVerifyFromEnvironment();
#endif

thread_local Detail::MeasureProbeObserver g_measureProbeObserver = nullptr;
thread_local void* g_measureProbeContext                         = nullptr;

// Measurements and arrangements record which child slots they read (W6.3). A deferred cutoff check suspends the current
// reader so its probes are not attributed to the interrupted computation. The active stack still matters to the check:
// a slot an interrupted computation was building may already have read results its owner has not yet stored.
struct LayoutConsumerFrame;
thread_local const LayoutConsumerFrame* g_layoutConsumer       = nullptr;
thread_local const LayoutConsumerFrame* g_activeLayoutConsumer = nullptr;

struct LayoutConsumerFrame final
{
    LayoutConsumerFrame(const Control& owner, const std::weak_ptr<int>& ownerLifetime, uint8_t slotBit) noexcept
        : control(&owner),
          lifetime(ownerLifetime),
          bit(slotBit),
          activeBefore(g_activeLayoutConsumer),
          consumerBefore(g_layoutConsumer)
    {
        g_activeLayoutConsumer = this;
        g_layoutConsumer       = this;
    }
    LayoutConsumerFrame(const LayoutConsumerFrame&)            = delete;
    LayoutConsumerFrame& operator=(const LayoutConsumerFrame&) = delete;
    LayoutConsumerFrame(LayoutConsumerFrame&&)                 = delete;
    LayoutConsumerFrame& operator=(LayoutConsumerFrame&&)      = delete;
    ~LayoutConsumerFrame() noexcept
    {
        g_layoutConsumer       = consumerBefore;
        g_activeLayoutConsumer = activeBefore;
    }

    const Control* control;
    const std::weak_ptr<int>& lifetime;
    uint8_t bit;
    const LayoutConsumerFrame* activeBefore;
    const LayoutConsumerFrame* consumerBefore;
};

[[nodiscard]] uint8_t ActiveLayoutConsumerBits(const Control& control) noexcept
{
    uint8_t bits = 0u;
    for (const LayoutConsumerFrame* frame = g_activeLayoutConsumer; frame; frame = frame->activeBefore)
        if (frame->control == &control && ! frame->lifetime.expired())
            bits = static_cast<uint8_t>(bits | frame->bit);
    return bits;
}

[[nodiscard]] uint8_t CurrentLayoutConsumerBit(const Control* parent) noexcept
{
    if (g_layoutConsumer && g_layoutConsumer->control == parent && ! g_layoutConsumer->lifetime.expired())
        return g_layoutConsumer->bit;
    return 0u;
}
} // namespace

namespace Detail
{
MeasureProbeObserver SetMeasureProbeObserverForTest(MeasureProbeObserver observer, void* context, void** previousContext) noexcept
{
    const MeasureProbeObserver previous = g_measureProbeObserver;
    if (previousContext)
        *previousContext = g_measureProbeContext;
    g_measureProbeObserver = observer;
    g_measureProbeContext  = context;
    return previous;
}

bool SetMeasureCacheVerificationForTest(bool enabled) noexcept
{
#if defined(_DEBUG)
    g_verifyMeasureCacheHits = enabled;
    return true;
#else
    static_cast<void>(enabled);
    return false;
#endif
}

bool LayoutScopePruningEnabled() noexcept
{
    return g_layoutScopePruning;
}
void SetLayoutScopePruningForTest(bool enabled) noexcept
{
    g_layoutScopePruning = enabled;
}
bool SetLayoutScopeVerificationForTest(bool enabled) noexcept
{
#if defined(_DEBUG)
    g_verifyLayoutScopes = enabled;
    return true;
#else
    static_cast<void>(enabled);
    return false;
#endif
}
namespace
{
std::atomic<uint64_t> g_layoutVerifiedPasses{0u};
std::atomic<uint64_t> g_layoutVerifyMismatches{0u};
std::atomic<uint64_t> g_layoutNotVerifiedPasses{0u};
std::atomic<uint64_t> g_layoutExcludedOwners{0u};
std::atomic<LayoutScopeMismatchObserver> g_layoutMismatchObserver{nullptr};
} // namespace
LayoutScopeVerificationTotals ReadLayoutScopeVerificationTotals() noexcept
{
    return {g_layoutVerifiedPasses.load(std::memory_order_relaxed),
            g_layoutVerifyMismatches.load(std::memory_order_relaxed),
            g_layoutNotVerifiedPasses.load(std::memory_order_relaxed),
            g_layoutExcludedOwners.load(std::memory_order_relaxed)};
}
void NoteLayoutScopeVerification(bool verified, uint64_t mismatches, uint64_t excludedOwners) noexcept
{
    if (! verified)
    {
        g_layoutNotVerifiedPasses.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
    g_layoutVerifiedPasses.fetch_add(1u, std::memory_order_relaxed);
    g_layoutExcludedOwners.fetch_add(excludedOwners, std::memory_order_relaxed);
    g_layoutVerifyMismatches.fetch_add(mismatches, std::memory_order_relaxed);
    if (const LayoutScopeMismatchObserver observer = g_layoutMismatchObserver.load(std::memory_order_acquire); observer && mismatches != 0u)
        observer(mismatches);
}
LayoutScopeMismatchObserver SetLayoutScopeMismatchObserverForTest(LayoutScopeMismatchObserver observer) noexcept
{
    return g_layoutMismatchObserver.exchange(observer, std::memory_order_acq_rel);
}
bool LayoutScopeVerificationEnabled() noexcept
{
#if defined(_DEBUG)
    return g_verifyLayoutScopes;
#else
    return false;
#endif
}
void SetLayoutCutoffUncheckedForTest(bool enabled) noexcept
{
    g_layoutCutoffUnchecked = enabled;
}
bool LayoutCutoffUncheckedForTest() noexcept
{
    return g_layoutCutoffUnchecked;
}
bool LayoutArrangementIncompleteForTest(const Control& control) noexcept
{
    return LayoutScopeAccess::IsArrangementIncomplete(control);
}
void InvalidateMeasureForTest(Control& control) noexcept
{
    LayoutScopeAccess::InvalidateMeasureForTest(control);
}
} // namespace Detail

// The measure cache of one control (Specs/UI/UI_ControlsAndLayout.md, "Measure cache"). It holds results for one
// context, the control's measure revision with the host, its typography revision, DPI and the control's resolved flow and
// density; a context change empties every slot, so the slots key only the constraints. Slots are kept most recently used
// first. A slot filled while the control declared MeasureDependsOnMaximum() == false matches any maximum and recomputes
// only its overflow flag. The slots follow the 32-byte context in one allocation: two for a control whose size does not
// depend on the maximum (its keys differ only by minimum), four for any other, which a container asks once while it is
// measured and once while it is arranged, at each of two widths when a width returns (receipt W6.2).
struct Control::MeasureCache final
{
    static constexpr uint8_t kMaximumIndependentSlots = 2u;
    static constexpr uint8_t kMaximumDependentSlots   = 4u;
    static constexpr uint8_t kValid                   = 1u;
    static constexpr uint8_t kOverflow                = 2u;
    static constexpr uint8_t kMaximumIndependent      = 4u;
    static constexpr uint8_t kNotImplemented          = 8u;
    struct Slot final
    {
        float minimumWidth  = 0.0f;
        float minimumHeight = 0.0f;
        float maximumWidth  = -1.0f; // -1: unbounded (valid maxima are nonnegative)
        float maximumHeight = -1.0f;
        float width         = 0.0f;
        float height        = 0.0f;
        float baseline      = -1.0f; // -1: none
        uint8_t flags       = 0u;
        // W6.3, in the slot's padding: a stable id (0 to capacity - 1, kept through reordering and resets), and which
        // computations of the control's parent read this result: bit `id` of a parent slot whose MeasureOverride read it,
        // LayoutScopeAccess::kArrangedConsumer for the parent's latest arrangement.
        uint8_t id        = 0u;
        uint8_t consumers = 0u;
    };
    const ControlHost* host = nullptr;
    uint64_t revision       = 0u;
    uint64_t typography     = 0u;
    float dpi               = 0.0f;
    FlowDirection flow      = FlowDirection::LeftToRight;
    Density density         = Density::Standard;
    uint8_t capacity        = 0u;
    // W6.3, in the header's last padding byte: kEvicted, a valid slot was displaced since the last Reset (the slots no longer
    // hold every constraint the control was asked); kSnapshot, the slots are the results a queued invalidation compares with.
    static constexpr uint8_t kEvicted  = 1u;
    static constexpr uint8_t kSnapshot = 2u;
    uint8_t state                      = 0u;

    // One allocation: the context, then `slots` value-initialized slots. Throws std::bad_alloc like operator new.
    [[nodiscard]] static MeasureCache* Create(uint8_t slots)
    {
        void* const storage = ::operator new(Bytes(slots));
        auto* const cache   = new (storage) MeasureCache();
        cache->capacity     = slots;
        for (uint8_t index = 0u; index < slots; ++index)
            new (static_cast<std::byte*>(storage) + sizeof(MeasureCache) + index * sizeof(Slot)) Slot{.id = index};
        return cache;
    }
    [[nodiscard]] static constexpr size_t Bytes(uint8_t slots) noexcept
    {
        return sizeof(MeasureCache) + slots * sizeof(Slot);
    }
    [[nodiscard]] std::span<Slot> Slots() noexcept
    {
        return {std::launder(reinterpret_cast<Slot*>(reinterpret_cast<std::byte*>(this) + sizeof(MeasureCache))), capacity};
    }
    [[nodiscard]] std::span<const Slot> Slots() const noexcept
    {
        return {std::launder(reinterpret_cast<const Slot*>(reinterpret_cast<const std::byte*>(this) + sizeof(MeasureCache))), capacity};
    }
    [[nodiscard]] static float Maximum(const std::optional<float>& maximum) noexcept
    {
        return maximum ? *maximum : -1.0f;
    }
    [[nodiscard]] bool Holds(const ControlHost* h, uint64_t r, uint64_t t, float d, FlowDirection f, Density n) const noexcept
    {
        return host == h && revision == r && typography == t && dpi == d && flow == f && density == n;
    }
    void Reset(const ControlHost* h, uint64_t r, uint64_t t, float d, FlowDirection f, Density n) noexcept
    {
        host       = h;
        revision   = r;
        typography = t;
        dpi        = d;
        flow       = f;
        density    = n;
        state      = 0u;
        for (Slot& slot : Slots())
            slot = Slot{.id = slot.id};
    }
    // The slot answering these constraints, moved to the front; nullptr when none does.
    [[nodiscard]] Slot* Find(const LayoutConstraints& constraints, bool maximumIndependent) noexcept
    {
        const std::span<Slot> slots = Slots();
        for (size_t index = 0u; index < slots.size(); ++index)
        {
            const Slot& slot = slots[index];
            if ((slot.flags & kValid) == 0u || slot.minimumWidth != constraints.minimumDip.width || slot.minimumHeight != constraints.minimumDip.height)
                continue;
            const bool anyMaximum = maximumIndependent && (slot.flags & kMaximumIndependent) != 0u;
            if (! anyMaximum && (slot.maximumWidth != Maximum(constraints.maximumWidthDip) || slot.maximumHeight != Maximum(constraints.maximumHeightDip)))
                continue;
            std::rotate(slots.begin(), slots.begin() + static_cast<std::ptrdiff_t>(index), slots.begin() + static_cast<std::ptrdiff_t>(index) + 1);
            return &slots.front();
        }
        return nullptr;
    }
    // Stores a result in front; returns whether it displaced a valid slot.
    bool Store(const LayoutConstraints& constraints, const DesiredSize* result, bool maximumIndependent) noexcept
    {
        const std::span<Slot> slots = Slots();
        const bool evicted          = (slots.back().flags & kValid) != 0u;
        if (evicted)
            state = static_cast<uint8_t>(state | kEvicted);
        std::rotate(slots.begin(), slots.end() - 1, slots.end());
        Slot& slot         = slots.front();
        slot.minimumWidth  = constraints.minimumDip.width;
        slot.minimumHeight = constraints.minimumDip.height;
        slot.maximumWidth  = Maximum(constraints.maximumWidthDip);
        slot.maximumHeight = Maximum(constraints.maximumHeightDip);
        slot.width         = result ? result->sizeDip.width : 0.0f;
        slot.height        = result ? result->sizeDip.height : 0.0f;
        slot.baseline      = result && result->baselineDip ? *result->baselineDip : -1.0f;
        slot.flags =
            static_cast<uint8_t>(kValid | (result ? (result->overflow ? kOverflow : 0u) : kNotImplemented) | (maximumIndependent ? kMaximumIndependent : 0u));
        slot.consumers = 0u;
        return evicted;
    }
    [[nodiscard]] static DesiredSize Result(const Slot& slot, const LayoutConstraints& constraints) noexcept
    {
        DesiredSize result{.sizeDip = D2D1::SizeF(slot.width, slot.height)};
        if (slot.baseline >= 0.0f)
            result.baselineDip = slot.baseline;
        // A maximum-independent result exceeds the maximum exactly when its size does; any other slot was filled at these
        // very constraints.
        result.overflow = (slot.flags & kMaximumIndependent) != 0u ? (constraints.maximumWidthDip && slot.width > *constraints.maximumWidthDip) ||
                                                                         (constraints.maximumHeightDip && slot.height > *constraints.maximumHeightDip)
                                                                   : (slot.flags & kOverflow) != 0u;
        return result;
    }
};

void Control::MeasureCacheDeleter::operator()(MeasureCache* cache) const noexcept
{
    // Context and slots are trivially destructible: the storage Create took is released as one block.
    ::operator delete(static_cast<void*>(cache));
}

size_t Control::GetMeasureCacheEntries() const noexcept
{
    if (! _measureCache)
        return 0u;
    return static_cast<size_t>(std::ranges::count_if(std::as_const(*_measureCache).Slots(),
                                                     [](const MeasureCache::Slot& slot) noexcept { return (slot.flags & MeasureCache::kValid) != 0u; }));
}

size_t Control::GetMeasureCacheBytes() const noexcept
{
    return _measureCache ? MeasureCache::Bytes(_measureCache->capacity) : 0u;
}

void Control::DropMeasureCache() const noexcept
{
    static_assert(sizeof(_measureCache) == sizeof(void*), "the empty deleter must add nothing to every control");
    static_assert(std::is_trivially_destructible_v<MeasureCache> && std::is_trivially_destructible_v<MeasureCache::Slot> &&
                  alignof(MeasureCache::Slot) <= alignof(MeasureCache) && sizeof(MeasureCache) % alignof(MeasureCache::Slot) == 0u);
    static_assert(MeasureCache::Bytes(MeasureCache::kMaximumIndependentSlots) == 96u && MeasureCache::Bytes(MeasureCache::kMaximumDependentSlots) == 160u,
                  "a measured control's cache: a 32-byte context and two or four 32-byte slots (W6.2 receipt)");
    _measureCache.reset();
}
bool Control::MeasureDependsOnMaximum() const noexcept
{
    return true;
}

bool AreValidLayoutConstraints(const LayoutConstraints& constraints) noexcept
{
    return IsExtent(constraints.minimumDip.width) && IsExtent(constraints.minimumDip.height) &&
           (! constraints.maximumWidthDip || (IsExtent(*constraints.maximumWidthDip) && *constraints.maximumWidthDip >= constraints.minimumDip.width)) &&
           (! constraints.maximumHeightDip || (IsExtent(*constraints.maximumHeightDip) && *constraints.maximumHeightDip >= constraints.minimumDip.height));
}

HRESULT Control::Measure(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const noexcept
{
    return MeasureCounted(context, constraints, result, nullptr);
}

HRESULT Control::MeasureCounted(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result, bool* executed) const noexcept
{
    const Failure::Scope outerFailureScope;
    if (executed)
        *executed = false;
    if (! AreValidLayoutConstraints(constraints))
        return E_INVALIDARG;
    if (IsRenderStageActiveForDebug())
    {
        EmitRenderMutationBlockedForDebug();
        return E_UNEXPECTED;
    }
    if (_host && _host != &context.host)
        return E_INVALIDARG;
    // W6.3: an assignment's deferred invalidations reach the ancestors they concern before any measurement is read, so a
    // cache hit never answers with a size from before the assignment.
    // The checks can run application code even when this measurement hits its cache. Tell a caller that holds staged
    // geometry to revalidate it, as it does after MeasureOverride.
    if (LayoutScopeAccess::HasQueued(context.host))
    {
        const auto resolving = GetLifetimeToken();
        const bool ran       = LayoutScopeAccess::Resolve(const_cast<ControlHost&>(context.host));
        if (executed)
            *executed = ran;
        if (resolving.expired())
            return E_ABORT;
        if (_host && _host != &context.host)
            return E_INVALIDARG;
    }
    // Resolve the host's lazy device-independent typography before capturing a measurement epoch. This is
    // opt-in preparation; unsupported controls still return E_NOTIMPL if the host has no font resources.
    static_cast<void>(context.host.GetWriteFactory());
    const auto lifetime      = GetLifetimeToken();
    const auto* const parent = _parent;
    const auto* const host   = _host;
    const auto revision      = _measureRevision;
    const auto geometry      = context.host.GetInteractionRevision();
    const auto focus         = context.host._focusRequestRevision;
    const auto typography    = context.host.GetTypographyRevision();
    const auto bounds        = GetBounds();
    // The cache context: everything a library measurement reads besides the control's own revisioned inputs.
    const float dpi               = context.host.GetDpi();
    const FlowDirection flow      = GetFlowDirection();
    const Density density         = GetDensity();
    const bool maximumIndependent = ! MeasureDependsOnMaximum();
    auto& work                    = Detail::Work().layout;
    const auto observe            = [&](bool ran) noexcept
    {
        if (const Detail::MeasureProbeObserver observer = g_measureProbeObserver)
            observer({this, &context.host, revision, typography, dpi, flow, density, constraints, ran}, g_measureProbeContext);
    };
    if (MeasureCache* const cache = _measureCache.get(); cache && cache->Holds(&context.host, revision, typography, dpi, flow, density))
    {
        if (MeasureCache::Slot* const slot = cache->Find(constraints, maximumIndependent))
        {
            ++work.measureCacheHits;
            observe(false);
            slot->consumers           = static_cast<uint8_t>(slot->consumers | CurrentLayoutConsumerBit(_parent));
            const bool notImplemented = (slot->flags & MeasureCache::kNotImplemented) != 0u;
            const DesiredSize cached  = MeasureCache::Result(*slot, constraints);
#if defined(_DEBUG)
            if (g_verifyMeasureCacheHits)
            {
                // The rule (InvalidateMeasure on every input change) checked: an unbudgeted re-run must agree with the hit.
                DesiredSize fresh;
                HRESULT verified = E_FAIL;
                try
                {
                    verified = MeasureOverride(MeasureContext{context.host}, constraints, fresh);
                }
                catch (const std::bad_alloc&)
                {
                    Failure::FailAllocation();
                }
                catch (const std::exception&)
                {
                    Failure::FailUnexpected();
                }
                if (lifetime.expired())
                    return E_ABORT;
                if (SUCCEEDED(verified))
                    ApplyMinimum(constraints, fresh);
                if (notImplemented ? verified != E_NOTIMPL : (FAILED(verified) || ! SameDesired(fresh, cached)))
                    ++work.measureCacheVerifyMismatches;
            }
#endif
            if (notImplemented)
                return E_NOTIMPL;
            result = cached;
            return S_OK;
        }
    }
    ++work.measureCacheMisses;
    observe(true);
    DesiredSize staged;
    HRESULT hr = E_FAIL;
    // W6.3: the result lands in the slot that is last now (Store rotates it to the front; a new cache numbers its slots from 0).
    // The children this measurement reads record that slot's id, after the id's earlier readers are forgotten.
    const uint8_t capacity = maximumIndependent ? MeasureCache::kMaximumIndependentSlots : MeasureCache::kMaximumDependentSlots;
    const uint8_t slotId   = _measureCache && _measureCache->capacity >= capacity ? _measureCache->Slots().back().id : static_cast<uint8_t>(capacity - 1u);
    const auto slotBit     = static_cast<uint8_t>(1u << slotId);
    // A reentrant measurement of the same slot cannot erase a read the suspended outer measurement already made.
    if ((ActiveLayoutConsumerBits(*this) & slotBit) == 0u)
        LayoutScopeAccess::ForgetConsumer(*this, slotBit);
    // W6.3, the invariant of erased records (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation scopes"): the children no
    // longer record that the slot `slotId` names read them, so from here a measurement that does not store its result in that
    // slot leaves nothing servable that rested on them. Every exit below that stores nothing (a failure, a superseded
    // measurement, a refused result) drops that slot and marks the record incomplete; one that stores it elsewhere (a
    // callback replaced or reordered the cache meanwhile) drops it too. An exception is fatal (Failure::FailAllocation,
    // FailUnexpected), and an expired lifetime took the cache and the children with it.
    bool storedInSlot     = false;
    const auto dropErased = wil::scope_exit([&]() noexcept
    {
        if (storedInSlot || lifetime.expired())
            return;
        if (MeasureCache* const cache = _measureCache.get())
        {
            cache->state = static_cast<uint8_t>(cache->state | MeasureCache::kEvicted);
            for (MeasureCache::Slot& slot : cache->Slots())
                if (slot.id == slotId)
                    slot.flags = 0u;
        }
    });
    {
        const LayoutConsumerFrame consumer(*this, lifetime, slotBit);
        try
        {
            ++work.measureOverrideExecutions;
            if (executed)
                *executed = true;
            hr = MeasureOverride(context, constraints, staged);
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
    if (lifetime.expired())
        return E_ABORT;
    if (_parent != parent || _host != host || GetMeasureRevision() != revision || context.host.GetInteractionRevision() != geometry ||
        context.host._focusRequestRevision != focus || context.host.GetTypographyRevision() != typography || ! SameRect(GetBounds(), bounds))
        return E_ABORT;
    if (FAILED(hr) && hr != E_NOTIMPL)
        return hr;
    if (SUCCEEDED(hr))
    {
        if (! IsExtent(staged.sizeDip.width) || ! IsExtent(staged.sizeDip.height) ||
            (staged.baselineDip && (! IsExtent(*staged.baselineDip) || *staged.baselineDip > staged.sizeDip.height)))
            return E_INVALIDARG;
        ApplyMinimum(constraints, staged);
    }
    // Only a result whose context and revision held through the measurement reaches here: store it.
    try
    {
        if (! _measureCache || _measureCache->capacity < capacity)
            _measureCache.reset(MeasureCache::Create(capacity));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    if (! _measureCache->Holds(&context.host, revision, typography, dpi, flow, density))
        _measureCache->Reset(&context.host, revision, typography, dpi, flow, density);
    if (_measureCache->Store(constraints, SUCCEEDED(hr) ? &staged : nullptr, maximumIndependent))
        ++work.measureCacheEvictions;
    MeasureCache::Slot& stored = _measureCache->Slots().front();
    // Its children recorded another id (the cache was replaced or reordered meanwhile): the slots no longer say who read what,
    // and the slot that id names is dropped on the way out.
    storedInSlot = stored.id == slotId;
    if (! storedInSlot)
        _measureCache->state = static_cast<uint8_t>(_measureCache->state | MeasureCache::kEvicted);
    stored.consumers = static_cast<uint8_t>(stored.consumers | CurrentLayoutConsumerBit(_parent));
    if (FAILED(hr))
        return hr;
    result = staged;
    return hr;
}

uint64_t Control::GetMeasureRevision() const noexcept
{
    // W6.3: a revision read after an assignment below this control already reflects it, as before the queue existed. Only the
    // entries at or below this control matter, and they are resolved without a check: a read runs no application code (its
    // callers, a layout in progress among them, read their own state right after it), and an unchecked propagation is the eager
    // invalidation's.
    if (_host && LayoutScopeAccess::HasQueuedAtOrBelow(*_host, *this))
        LayoutScopeAccess::ResolveBelowWithoutChecks(*_host, *this);
    return _measureRevision;
}

bool LayoutScopeAccess::Resolve(ControlHost& host) noexcept
{
    if (host._resolvingDeferredMeasures || host._deferredMeasures.empty())
        return false;
    host._resolvingDeferredMeasures         = true;
    const LayoutConsumerFrame* const reader = std::exchange(g_layoutConsumer, nullptr);
    const auto done                         = wil::scope_exit([&host, reader]() noexcept
    {
        g_layoutConsumer                = reader;
        host._resolvingDeferredMeasures = false;
    });
    bool ran                                = false;
    // Take out each entry before calling application code, which may queue more changes or retire the control.
    while (! host._deferredMeasures.empty())
    {
        ControlHost::DeferredMeasure entry = std::move(host._deferredMeasures.back());
        host._deferredMeasures.pop_back();
        if (entry.lifetime.expired() || ! entry.control)
            continue;
        Control* const control = entry.control;
        // A control's old host must not consume an entry that its new host has queued.
        if ((control->_layoutFlags & kMeasureDeferred) == 0u || control->_host != &host)
            continue;
        control->_layoutFlags = static_cast<uint8_t>(control->_layoutFlags & ~kMeasureDeferred);
        ran                   = PropagateEntry(host, *control, true) || ran;
    }
    return ran;
}

bool LayoutScopeAccess::TakeMeasureSnapshot(const Control& control) noexcept
{
    Control::MeasureCache* const cache = control._measureCache.get();
    if (! cache || ! control._host || cache->host != control._host || cache->revision != control._measureRevision ||
        (cache->state & Control::MeasureCache::kEvicted) != 0u)
        return false;
    cache->state = static_cast<uint8_t>(cache->state | Control::MeasureCache::kSnapshot);
    return true;
}

bool LayoutScopeAccess::IsArrangedAtDeclaredSize(const Control& control) noexcept
{
    // The parent's records are read as they are: a child with no record yet is measured, so it is not a layout root. Exactly a
    // FlexPanel: a derived class may read the child's measure regardless of its options.
    if (! control._parent || ! IsTrackedConsumer(*control._parent))
        return false;
    for (const auto& record : static_cast<const FlexPanel*>(control._parent)->_records)
        if (record.child == &control && ! record.lifetime.expired())
            return record.options.explicitSizeDip.has_value();
    return false;
}

bool LayoutScopeAccess::IsTrackedConsumer(const Control& parent) noexcept
{
    // Exactly the library's FlexPanel (final): it reads a child only through Control::Measure, within its MeasureOverride or
    // its arrangement, both of which record their reads. Every other container reads its children some other way or not
    // at all, or is outside the library (Specs/UI/UI_ControlsAndLayout.md, "Layout invalidation scopes").
    return typeid(parent) == typeid(FlexPanel);
}

void LayoutScopeAccess::ForgetConsumer(const Control& consumer, uint8_t bit) noexcept
{
    const uint8_t keep = static_cast<uint8_t>(~bit);
    for (size_t index = 0u, count = consumer.GetLogicalChildCount(); index < count; ++index)
        if (const Control* const child = consumer.GetLogicalChild(index); child && child->_measureCache)
            for (Control::MeasureCache::Slot& slot : child->_measureCache->Slots())
                slot.consumers = static_cast<uint8_t>(slot.consumers & keep);
}

uint8_t LayoutScopeAccess::LiveSlots(Control& control, bool asSnapshot, bool prune) noexcept
{
    using Cache                   = Control::MeasureCache;
    Cache* const cache            = control._measureCache.get();
    const ControlHost* const host = control._host;
    // An in-progress slot is a reader of this control's children, never a result to compare on this control.
    const uint8_t active = asSnapshot ? 0u : ActiveLayoutConsumerBits(control);
    if (! cache || ! host || cache->host != host || (! asSnapshot && cache->revision != control._measureRevision) ||
        cache->typography != host->GetTypographyRevision() || cache->dpi != host->GetDpi() || cache->flow != control.GetFlowDirection() ||
        cache->density != control.GetDensity())
        return active;
    Control* const parent = control._parent;
    const bool tracked    = parent && IsTrackedConsumer(*parent);
    const uint8_t readers = tracked ? static_cast<uint8_t>(kArrangedConsumer | LiveSlots(*parent, false, prune)) : 0u;
    uint8_t live          = 0u;
    for (Cache::Slot& slot : cache->Slots())
    {
        if ((slot.flags & Cache::kValid) == 0u)
            continue;
        if (! tracked || (slot.consumers & readers) != 0u)
            live = static_cast<uint8_t>(live | (1u << slot.id));
        else if (prune)
            slot.flags = 0u;
    }
    return static_cast<uint8_t>(live | active);
}

bool LayoutScopeAccess::MeasureUnchanged(Control& control, ControlHost& host, bool& measured) noexcept
{
    measured                 = false;
    using Cache              = Control::MeasureCache;
    const Cache* const cache = control._measureCache.get();
    if (! cache || (cache->state & Cache::kSnapshot) == 0u || (cache->state & Cache::kEvicted) != 0u || cache->host != &host ||
        cache->typography != host.GetTypographyRevision() || cache->dpi != host.GetDpi() || cache->flow != control.GetFlowDirection() ||
        cache->density != control.GetDensity())
        return false;
    // A control is a cutoff point only when its cache records what its parent consumed: its parent reads it only through
    // Control::Measure, in computations that record their reads (W6.3 audit, class 3).
    Control* const parent = control._parent;
    if (! parent || ! IsTrackedConsumer(*parent))
        return false;
    // Only the slots the current layout consumed are checked; the others are left behind with the revision, and every ancestor
    // slot that is not live is dropped below. Results a parent measure read go first, the eager pass reads those before the
    // parent's arrangement, and within each group the least recently used first: the slots are kept most recently used
    // first, so that is the constraint the top-down eager pass asked first in the last layout, the one an outer, unchanged
    // ancestor passed down. A check that finds a change has measured once at a constraint the new layout may not ask again;
    // starting where the eager pass starts keeps that measurement one the eager pass also makes (receipt in the W6.3 tests:
    // a chain of four FlexPanels measured 110 against 100 over ten edits when the check started with the most recent slot).
    const uint8_t live = LiveSlots(control, true, false);
    std::array<Cache::Slot, Cache::kMaximumDependentSlots> slots{};
    size_t count                            = 0u;
    const std::span<const Cache::Slot> held = cache->Slots();
    for (const bool measureRead : {true, false})
        for (auto slot = held.rbegin(); slot != held.rend(); ++slot)
            if ((slot->flags & Cache::kValid) != 0u && (live & (1u << slot->id)) != 0u &&
                ((slot->consumers & static_cast<uint8_t>(~kArrangedConsumer)) != 0) == measureRead && count < slots.size())
                slots[count++] = *slot;
    // Nothing the current layout consumed is on record (every reader was erased: an arrangement that failed before it read this
    // control, or the parent's record was dropped): there is nothing to compare, so the control is no cutoff point.
    if (count == 0u)
        return false;
    // A slot filled while the result did not depend on the maximum answered every maximum its parent asked, but stores only
    // the first: once the control depends on the maximum, the slot is no record of what was consumed (class 1).
    const bool dependsOnMaximum = control.MeasureDependsOnMaximum();
    for (size_t index = 0u; index < count; ++index)
        if ((slots[index].flags & Cache::kMaximumIndependent) != 0u && dependsOnMaximum)
            return false;
    const auto lifetime = control.GetLifetimeToken();
    for (size_t index = 0u; index < count; ++index)
    {
        const Cache::Slot& slot = slots[index];
        LayoutConstraints constraints;
        constraints.minimumDip = D2D1::SizeF(slot.minimumWidth, slot.minimumHeight);
        if (slot.maximumWidth >= 0.0f)
            constraints.maximumWidthDip = slot.maximumWidth;
        if (slot.maximumHeight >= 0.0f)
            constraints.maximumHeightDip = slot.maximumHeight;
        size_t budget = kMaxIntrinsicTextUnits;
        DesiredSize result;
        bool executed    = false;
        const HRESULT hr = control.MeasureCounted(MeasureContext{host, &budget}, constraints, result, &executed);
        measured         = measured || executed;
        // The measurement ran application code: the control's lifetime first, then everything read again (the slots were
        // copied above; a parent that changed made the measurement abort).
        if (lifetime.expired())
            return false;
        if ((slot.flags & Cache::kNotImplemented) != 0u)
        {
            if (hr != E_NOTIMPL)
                return false;
        }
        else if (FAILED(hr) || ! SameDesired(result, Cache::Result(slot, constraints)))
            return false;
        // The new result keeps its readers: they consumed a size it equals.
        if (Cache* const current = control._measureCache.get(); current && current->revision == control._measureRevision)
            if (Cache::Slot* const fresh = current->Find(constraints, ! dependsOnMaximum))
                fresh->consumers = static_cast<uint8_t>(fresh->consumers | slot.consumers);
    }
    // The ancestors keep what the current layout consumed; their other slots may hold results computed from a slot of this
    // control that was not checked (an earlier width), so none of them stays servable. The parent is read again after the
    // measurements: a measurement whose parent changed aborted above, so it is the one the records name.
    Control* const current = control._parent;
    if (! current || control._host != &host || ! IsTrackedConsumer(*current))
        return false;
    static_cast<void>(LiveSlots(*current, false, true));
    return true;
}

uint64_t* LayoutScopeAccess::DebugMeasureCount(Control& control) noexcept
{
    if (auto* const flex = dynamic_cast<FlexPanel*>(&control))
        return &flex->_measureCount;
    if (auto* const field = dynamic_cast<FormField*>(&control))
        return &field->_measureCount;
    return nullptr;
}

void LayoutScopeAccess::DebugSetDerivedLayoutAside(Control& control, DebugDerivedLayout& saved) noexcept
{
    if (auto* const flex = dynamic_cast<FlexPanel*>(&control))
    {
        saved.flex     = true;
        saved.content  = flex->_contentSize;
        saved.overflow = flex->_layoutOverflow;
    }
    if (auto* const form = dynamic_cast<FormPanel*>(&control))
    {
        saved.form                = true;
        saved.columnRevision      = form->_columnMeasureRevision;
        saved.columnTypography    = form->_columnTypography;
        saved.columnHost          = form->_columnHost;
        saved.columnContextWidth  = form->_columnContextWidth;
        saved.columnOriginLeft    = form->_columnOriginLeft;
        saved.measuredColumnWidth = form->_measuredColumnWidth;
        form->_columnHost         = nullptr; // the fresh pass settles its columns from nothing
    }
}

bool LayoutScopeAccess::DebugRestoreDerivedLayout(Control& control, const DebugDerivedLayout& saved) noexcept
{
    bool differs = false;
    if (saved.flex)
    {
        auto& flex = static_cast<FlexPanel&>(control);
        differs = flex._contentSize.width != saved.content.width || flex._contentSize.height != saved.content.height || flex._layoutOverflow != saved.overflow;
        flex._contentSize    = saved.content;
        flex._layoutOverflow = saved.overflow;
    }
    if (saved.form)
    {
        auto& form                  = static_cast<FormPanel&>(control);
        form._columnMeasureRevision = saved.columnRevision;
        form._columnTypography      = saved.columnTypography;
        form._columnHost            = saved.columnHost;
        form._columnContextWidth    = saved.columnContextWidth;
        form._columnOriginLeft      = saved.columnOriginLeft;
        form._measuredColumnWidth   = saved.measuredColumnWidth;
    }
    return differs;
}

uint64_t LayoutScopeAccess::DebugStaleSlots(Control& control, const Control::MeasureCache* saved, ControlHost& host, bool warn, bool& unverified) noexcept
{
    using Cache = Control::MeasureCache;
    if (! saved ||
        ! saved->Holds(&host, control._measureRevision, host.GetTypographyRevision(), host.GetDpi(), control.GetFlowDirection(), control.GetDensity()))
        return 0u;
    // Copied first: measuring below may not touch `saved` (it is set aside), but stays independent of it.
    std::array<Cache::Slot, Cache::kMaximumDependentSlots> slots{};
    size_t count = 0u;
    for (const Cache::Slot& slot : saved->Slots())
        if ((slot.flags & Cache::kValid) != 0u && count < slots.size())
            slots[count++] = slot;
    uint64_t stale      = 0u;
    const auto lifetime = control.GetLifetimeToken();
    for (size_t index = 0u; index < count && ! lifetime.expired(); ++index)
    {
        const Cache::Slot& slot = slots[index];
        LayoutConstraints constraints;
        constraints.minimumDip = D2D1::SizeF(slot.minimumWidth, slot.minimumHeight);
        if (slot.maximumWidth >= 0.0f)
            constraints.maximumWidthDip = slot.maximumWidth;
        if (slot.maximumHeight >= 0.0f)
            constraints.maximumHeightDip = slot.maximumHeight;
        DesiredSize fresh;
        const HRESULT hr = control.MeasureCounted(MeasureContext{host}, constraints, fresh, nullptr);
        if (FAILED(hr) && hr != E_NOTIMPL)
        {
            // The measurement failed here (a callback changed the tree, content over the budget, a control that cannot measure
            // now): it is no reference for the slot, which is not compared; the caller excludes the control from the comparison.
            unverified = true;
            continue;
        }
        const bool same = (slot.flags & Cache::kNotImplemented) != 0u ? hr == E_NOTIMPL : SUCCEEDED(hr) && SameDesired(fresh, Cache::Result(slot, constraints));
        if (! same)
        {
            ++stale;
            if (warn)
                Debug::Warning(L"DxUi: layout scope verification: a servable measure-cache slot differs from a fresh measurement (maximum width {}: {} x {} "
                               L"against {} x {})",
                               slot.maximumWidth,
                               slot.width,
                               slot.height,
                               fresh.sizeDip.width,
                               fresh.sizeDip.height);
        }
    }
    return stale;
}

HRESULT Control::MeasureOverride(const MeasureContext& /*context*/, const LayoutConstraints& /*constraints*/, DesiredSize& /*result*/) const
{
    return E_NOTIMPL;
}

HRESULT Label::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    const Failure::Scope outerFailureScope;
    if (_typographyOverride)
    {
        const size_t shapedUnits = _text.empty() ? 2u : _text.size();
        if (_text.size() > kMaxIntrinsicTextUnits || (context.remainingTextUnits && *context.remainingTextUnits < shapedUnits))
            return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
        if (context.remainingTextUnits)
            *context.remainingTextUnits -= shapedUnits;
        auto* const factory = context.host.GetWriteFactory();
        auto* const format  = context.host.GetTextFormat(_fontRole,
                                                         _typographyOverride->fontSizeDip,
                                                         _typographyOverride->fontWeight,
                                                         DWRITE_TEXT_ALIGNMENT_LEADING,
                                                         DWRITE_PARAGRAPH_ALIGNMENT_NEAR,
                                                         _multiline,
                                                         ResolveReadingDirection(GetFlowDirection()));
        if (! factory || ! format)
            return E_FAIL;
        const std::wstring_view text = _text.empty() ? std::wstring_view(L"Ag") : std::wstring_view(_text);
        const float width            = _multiline && constraints.maximumWidthDip ? *constraints.maximumWidthDip : (std::numeric_limits<float>::max)();
        wil::com_ptr<IDWriteTextLayout> layout;
        HRESULT hr =
            CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format, width, (std::numeric_limits<float>::max)(), layout.put());
        if (FAILED(hr) || ! layout)
            return FAILED(hr) ? hr : E_FAIL;
        const DWRITE_TEXT_RANGE range{0u, static_cast<UINT32>(text.size())};
        const float halfSpacing = _typographyOverride->characterSpacingDip * 0.5f;
        if (halfSpacing != 0.0f)
        {
            wil::com_ptr<IDWriteTextLayout1> layout1;
            hr = layout->QueryInterface(IID_PPV_ARGS(layout1.put()));
            if (FAILED(hr))
                return hr;
            hr = layout1->SetCharacterSpacing(halfSpacing, halfSpacing, 0.0f, range);
            if (FAILED(hr))
                return hr;
        }
        DWRITE_TEXT_METRICS metrics{};
        hr = layout->GetMetrics(&metrics);
        if (FAILED(hr))
            return hr;
        DWRITE_LINE_METRICS firstLine{};
        hr = ReadFirstLineMetrics(*layout, firstLine);
        if (FAILED(hr))
            return hr;
        result.sizeDip     = D2D1::SizeF((_text.empty() ? 0.0f : (_multiline ? metrics.width : metrics.widthIncludingTrailingWhitespace)), metrics.height);
        result.baselineDip = firstLine.baseline;
        ApplyMinimum(constraints, result);
        return S_OK;
    }
    return MeasureText(context, constraints, _text, _fontRole, GetFlowDirection(), _multiline, 0.0f, 0.0f, 0.0f, 0.0f, result);
}

// Single-line text lays out at an unbounded width: only the overflow flag reads the maximum.
bool Label::MeasureDependsOnMaximum() const noexcept
{
    return _multiline;
}

bool Button::MeasureDependsOnMaximum() const noexcept
{
    return IsMultiline() && GetVariant() == ButtonVariant::Standard;
}

bool Toggle::MeasureDependsOnMaximum() const noexcept
{
    return false;
}

bool Checkbox::MeasureDependsOnMaximum() const noexcept
{
    return IsMultiline();
}

bool RadioButton::MeasureDependsOnMaximum() const noexcept
{
    return false;
}

bool TextField::MeasureDependsOnMaximum() const noexcept
{
    return _multiline;
}

bool ComboBox::MeasureDependsOnMaximum() const noexcept
{
    return false;
}

HRESULT Button::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    const auto variant = GetVariant();
    float chrome       = 24.0f;
    if (variant == ButtonVariant::DropDown)
        chrome += kButtonDropDownChevronWidthDip;
    else if (variant == ButtonVariant::Split)
        chrome += kButtonSplitDropDownSegmentDip;
    else if (variant == ButtonVariant::Selector)
        chrome += kButtonSelectorChevronWidthDip;
    const bool decorated = variant == ButtonVariant::Standard || variant == ButtonVariant::DropDown || variant == ButtonVariant::Repeat;
    if (decorated && ! GetLeadingIcon().empty())
        chrome += 28.0f;
    if (decorated && ! GetShortcutText().empty())
    {
        DesiredSize hint;
        const HRESULT measured = MeasureText(context, {}, GetShortcutText(), FontRole::Small, GetFlowDirection(), false, 10.0f, 0.0f, 0.0f, 20.0f, hint);
        if (FAILED(measured))
            return measured;
        chrome += hint.sizeDip.width + 10.0f;
    }
    const bool icon            = variant == ButtonVariant::IconOnly || variant == ButtonVariant::Disclosure;
    const bool wrap            = IsMultiline() && variant == ButtonVariant::Standard;
    const bool overrideContent = GetContentFontSizeDip().has_value() && ! GetDisclosureExpanded().has_value();
    const auto role =
        icon ? (variant == ButtonVariant::IconOnly && overrideContent && ! context.host.HasFluentIconFont() ? FontRole::Body : FontRole::Icon) : FontRole::Body;
    const HRESULT hr = MeasureText(context,
                                   constraints,
                                   GetText(),
                                   role,
                                   GetFlowDirection(),
                                   wrap,
                                   icon ? 16.0f : chrome,
                                   16.0f,
                                   8.0f,
                                   InteractiveHeight(*this),
                                   result,
                                   overrideContent ? ResolveContentTextFormat(context.host, role, wrap) : nullptr);
    if (SUCCEEDED(hr) && icon)
    {
        result.sizeDip.width = (std::max)(result.sizeDip.width, InteractiveHeight(*this));
        ApplyMinimum(constraints, result);
    }
    return hr;
}

HRESULT Toggle::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    const auto measure = [&](std::wstring_view text, DesiredSize& size)
    {
        return MeasureText(context,
                           constraints,
                           text,
                           FontRole::Body,
                           GetFlowDirection(),
                           false,
                           kToggleTrackWidthDip + kToggleRowPaddingXDip + kToggleTextTrackGapDip + kToggleTrackTrailingPaddingDip + 2.0f,
                           6.0f,
                           3.0f,
                           InteractiveHeight(*this),
                           size);
    };
    if (! GetText().empty())
        return measure(GetText(), result);
    if (_uncheckedText.empty() && _checkedText.empty())
    {
        result.sizeDip = D2D1::SizeF(kToggleTrackWidthDip + 16.0f, (std::max)(InteractiveHeight(*this), kToggleTrackHeightDip + 12.0f));
        ApplyMinimum(constraints, result);
        return S_OK;
    }
    DesiredSize unchecked;
    DesiredSize checked;
    HRESULT hr = measure(_uncheckedText, unchecked);
    if (FAILED(hr))
        return hr;
    hr = measure(_checkedText, checked);
    if (FAILED(hr))
        return hr;
    result                = unchecked;
    result.sizeDip.width  = (std::max)(unchecked.sizeDip.width, checked.sizeDip.width);
    result.sizeDip.height = (std::max)(unchecked.sizeDip.height, checked.sizeDip.height);
    result.overflow       = unchecked.overflow || checked.overflow;
    return S_OK;
}

HRESULT Checkbox::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    return MeasureText(context, constraints, GetText(), FontRole::Body, GetFlowDirection(), IsMultiline(), 36.0f, 6.0f, 3.0f, InteractiveHeight(*this), result);
}

HRESULT RadioButton::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    // Paint draws the label from 35 DIP after the leading edge (inset, circle and gap) to 5 DIP before the trailing one.
    return MeasureText(context, constraints, GetText(), FontRole::Body, GetFlowDirection(), false, 40.0f, 6.0f, 3.0f, InteractiveHeight(*this), result);
}

HRESULT TextField::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    const float vertical = IsCompactDensity() ? 2.0f : 4.0f;
    const float top      = _hasExplicitVerticalTextPadding ? _textPaddingTopDip : vertical;
    const float bottom   = _hasExplicitVerticalTextPadding ? _textPaddingBottomDip : vertical;
    // Reserve the potential trailing action even while it is hidden, so editing/focus cannot resize the field.
    const bool action = ! _multiline && (_clearButtonEnabled || (_masked && _passwordRevealMode == PasswordRevealMode::Peek));
    const float right = action ? (std::max)(38.0f, _textPaddingRightDip) : _textPaddingRightDip;
    std::shared_ptr<const std::wstring> display;
    if (_multiline && UsesMaskedDisplayText())
    {
        if (_text->size() > kMaxIntrinsicTextUnits)
            return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
        display = GetDisplayText();
    }
    const std::wstring_view text = _multiline ? (display ? std::wstring_view(*display) : GetText()) : std::wstring_view{};
    return MeasureText(context,
                       constraints,
                       text,
                       _fontRole,
                       GetFlowDirection(),
                       _multiline,
                       _textPaddingLeftDip + right,
                       top + bottom,
                       top,
                       InteractiveHeight(*this),
                       result);
}

HRESULT ComboBox::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    return MeasureText(context,
                       constraints,
                       {},
                       FontRole::Body,
                       GetFlowDirection(),
                       false,
                       16.0f + kButtonSelectorChevronWidthDip,
                       8.0f,
                       4.0f,
                       InteractiveHeight(*this),
                       result);
}

HRESULT NumericStepper::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    if (! _field)
        return E_UNEXPECTED;
    const float chrome =
        kButtonWidthDip + kGapDip + (_labelWidthDip > 0.0f ? _labelWidthDip + kGapDip : 0.0f) + (_unitWidthDip > 0.0f ? _unitWidthDip + kGapDip : 0.0f);
    LayoutConstraints fieldConstraints = constraints;
    fieldConstraints.minimumDip.width  = (std::max)(0.0f, constraints.minimumDip.width - chrome);
    if (constraints.maximumWidthDip)
        fieldConstraints.maximumWidthDip = (std::max)(fieldConstraints.minimumDip.width, *constraints.maximumWidthDip - chrome);
    const HRESULT hr = _field->Measure(context, fieldConstraints, result);
    if (FAILED(hr))
        return hr;
    result.sizeDip.width += chrome;
    ApplyMinimum(constraints, result);
    return S_OK;
}

FlexPanel::FlexPanel()
{
    EnableIntrinsicLayout();
}

HRESULT FlexPanel::SetOrientation(StackOrientation orientation) noexcept
{
    if (orientation != StackOrientation::Horizontal && orientation != StackOrientation::Vertical)
        return E_INVALIDARG;
    Assign(_orientation, orientation, Affects::Layout, [this]() noexcept { ++_layoutRevision; });
    return S_OK;
}

StackOrientation FlexPanel::GetOrientation() const noexcept
{
    return _orientation;
}

HRESULT FlexPanel::SetGap(float gapDip) noexcept
{
    if (! IsExtent(gapDip))
        return E_INVALIDARG;
    Assign(_gapDip, gapDip, Affects::Layout, [this]() noexcept { ++_layoutRevision; });
    return S_OK;
}

float FlexPanel::GetGap() const noexcept
{
    return _gapDip;
}

HRESULT FlexPanel::SetPadding(float leftDip, float topDip, float rightDip, float bottomDip) noexcept
{
    if (! IsExtent(leftDip) || ! IsExtent(topDip) || ! IsExtent(rightDip) || ! IsExtent(bottomDip) || ! IsExtent(leftDip + rightDip) ||
        ! IsExtent(topDip + bottomDip))
        return E_INVALIDARG;
    Assign(_padding, D2D1::RectF(leftDip, topDip, rightDip, bottomDip), Affects::Layout, [this]() noexcept { ++_layoutRevision; });
    return S_OK;
}

HRESULT FlexPanel::SetWrap(bool wrap) noexcept
{
    Assign(_wrap, wrap, Affects::Layout, [this]() noexcept { ++_layoutRevision; });
    return S_OK;
}

bool FlexPanel::IsWrapping() const noexcept
{
    return _wrap;
}

HRESULT FlexPanel::SynchronizeRecords() const noexcept
{
    const Failure::Scope outerFailureScope;
    const auto children = GetChildren();
    // The cap counts live children: a slot TakeChild emptied holds nothing to lay out.
    if (static_cast<size_t>(std::ranges::count_if(children, [](const auto& child) noexcept { return child != nullptr; })) > kMaxLayoutChildren)
        return HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
    // Even a pure nested measure replaces these reusable arrangement records. Retire any caller's scratch
    // before resizing/resetting it, including synchronization for an unsuccessful option lookup.
    ++_scratchRevision;
    try
    {
        _records.resize(children.size());
        _lines.resize(children.size());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    for (size_t index = 0u; index < children.size(); ++index)
    {
        auto& record            = _records[index];
        const auto* const child = children[index].get();
        if (record.child != child || (child && record.lifetime.expired()))
        {
            record       = {};
            record.child = child;
            if (child)
                record.lifetime = GetControlLifetimeToken(*child);
        }
    }
    return S_OK;
}

size_t FlexPanel::CompactChildren() noexcept
{
    // A child's options live in the record at its index, which SynchronizeRecords matches by index: move each live child's
    // record to the child's new index before the slots close, so no option moves to another child or resets.
    const auto children = GetChildren();
    size_t kept         = 0u;
    for (size_t index = 0u; index < children.size(); ++index)
    {
        const Control* const child = children[index].get();
        if (! child)
            continue;
        if (kept < _records.size())
        {
            if (index < _records.size() && _records[index].child == child)
            {
                if (kept != index)
                    _records[kept] = std::move(_records[index]);
            }
            else
            {
                _records[kept] = {};
            }
        }
        ++kept;
    }
    if (kept < _records.size())
        _records.erase(_records.begin() + static_cast<std::ptrdiff_t>(kept), _records.end());
    ++_scratchRevision;
    return Panel::CompactChildren();
}

HRESULT FlexPanel::SetChildOptions(const Control* child, const FlexChildOptions& options) noexcept
{
    if (! child || ! ValidOptions(options))
        return E_INVALIDARG;
    HRESULT hr = SynchronizeRecords();
    if (FAILED(hr))
        return hr;
    for (auto& record : _records)
    {
        if (record.child == child)
        {
            Assign(record.options, options, Affects::Layout, [this]() noexcept { ++_layoutRevision; });
            return S_OK;
        }
    }
    return E_INVALIDARG;
}

HRESULT FlexPanel::BuildLayout(const MeasureContext& context,
                               const LayoutConstraints& constraints,
                               DesiredSize& result,
                               const std::optional<D2D1_RECT_F>& arrangementBounds) const noexcept
{
    const Failure::Scope outerFailureScope;
    if (_buildingLayout)
        return E_ABORT;
    const auto origin = arrangementBounds ? D2D1::Point2F(arrangementBounds->left, arrangementBounds->top) : D2D1::Point2F();
    if (! std::isfinite(origin.x) || ! std::isfinite(origin.y))
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    const auto lifetime = GetLifetimeToken();
    _buildingLayout     = true;
    const auto building = wil::scope_exit([this, lifetime]() noexcept
    {
        if (! lifetime.expired())
            _buildingLayout = false;
    });
    HRESULT hr          = SynchronizeRecords();
    if (FAILED(hr))
        return hr;
    size_t remainingTextUnits     = kMaxIntrinsicTextUnits;
    MeasureContext boundedContext = context;
    if (! boundedContext.remainingTextUnits)
        boundedContext.remainingTextUnits = &remainingTextUnits;
    const bool horizontal     = _orientation == StackOrientation::Horizontal;
    const float paddingWidth  = _padding.left + _padding.right;
    const float paddingHeight = _padding.top + _padding.bottom;
    const auto contentMaximum = [](const std::optional<float>& maximum, float padding) noexcept -> std::optional<float>
    { return maximum ? std::optional<float>((std::max)(0.0f, *maximum - padding)) : std::nullopt; };
    const auto widthMaximum        = contentMaximum(constraints.maximumWidthDip, paddingWidth);
    const auto heightMaximum       = contentMaximum(constraints.maximumHeightDip, paddingHeight);
    const auto mainMaximum         = horizontal ? widthMaximum : heightMaximum;
    const auto crossMaximum        = horizontal ? heightMaximum : widthMaximum;
    const auto revision            = GetMeasureRevision();
    const auto layoutRevision      = _layoutRevision;
    const auto scratchRevision     = _scratchRevision;
    const auto geometry            = context.host.GetInteractionRevision();
    const auto focus               = context.host._focusRequestRevision;
    const auto* const attachedHost = GetHost();
    const size_t count             = _records.size();
    size_t lineCount               = 0u;
    bool overflow                  = false;
    for (auto& line : _lines)
        line = {};
    for (size_t index = 0u; index < count; ++index)
    {
        const auto* const child     = GetChildren()[index].get();
        _records[index].visible     = child && child->IsVisible();
        _records[index].entryBounds = child ? child->GetBounds() : D2D1::RectF();
    }
    const auto childrenUnchanged = [&]() noexcept
    {
        if (_scratchRevision != scratchRevision || GetChildren().size() != count)
            return false;
        for (size_t index = 0u; index < count; ++index)
        {
            const auto* const child = GetChildren()[index].get();
            if (child != _records[index].child || (child && (_records[index].lifetime.expired() || child->IsVisible() != _records[index].visible ||
                                                             ! SameRect(child->GetBounds(), _records[index].entryBounds))))
                return false;
        }
        return true;
    };
    for (size_t index = 0u; index < count; ++index)
    {
        auto* const child       = GetChildren()[index].get();
        _records[index].visible = child && child->IsVisible();
        if (! _records[index].visible)
            continue;
        const auto childLifetime           = _records[index].lifetime;
        const auto options                 = _records[index].options;
        LayoutConstraints childConstraints = options.constraints;
        const auto boundAxis               = [](std::optional<float>& maximum, float minimum, const std::optional<float>& available) noexcept
        {
            if (available)
                maximum = (std::max)(minimum, maximum ? (std::min)(*maximum, *available) : *available);
        };
        boundAxis(childConstraints.maximumWidthDip, childConstraints.minimumDip.width, widthMaximum);
        boundAxis(childConstraints.maximumHeightDip, childConstraints.minimumDip.height, heightMaximum);
        DesiredSize measured;
        if (options.explicitSizeDip)
        {
            measured.sizeDip = *options.explicitSizeDip;
            ApplyMinimum(childConstraints, measured);
        }
        else
        {
            // The child's own measure cache answers an unchanged key; only an actual measurement runs callbacks.
            bool executed = false;
            hr            = ControlModelQueryAccess::MeasureCounted(*child, boundedContext, childConstraints, measured, executed);
            if (executed)
            {
                // The measurement can run callbacks that retire this panel: nothing of it is touched before the check.
                if (lifetime.expired())
                    return E_ABORT;
                ++_measureCount;
                if (GetMeasureRevision() != revision || _layoutRevision != layoutRevision || _scratchRevision != scratchRevision || GetHost() != attachedHost ||
                    context.host.GetInteractionRevision() != geometry || context.host._focusRequestRevision != focus || childLifetime.expired() ||
                    GetChildren().size() != count || GetChildren()[index].get() != child || ! child->IsVisible())
                    return E_ABORT;
                if (! childrenUnchanged())
                    return E_ABORT;
            }
            if (FAILED(hr))
                return hr;
        }
        auto& record      = _records[index];
        record.measured   = measured;
        overflow          = overflow || measured.overflow;
        const float main  = horizontal ? measured.sizeDip.width : measured.sizeDip.height;
        const float cross = horizontal ? measured.sizeDip.height : measured.sizeDip.width;
        if (lineCount == 0u)
            lineCount = 1u;
        auto* line        = &_lines[lineCount - 1u];
        const double next = static_cast<double>(line->extent) + (line->count != 0u ? _gapDip : 0.0f) + main;
        if (_wrap && mainMaximum && line->count != 0u && next > *mainMaximum)
            line = &_lines[lineCount++];
        const double extent = static_cast<double>(line->extent) + (line->count != 0u ? _gapDip : 0.0f) + main;
        if (extent > (std::numeric_limits<float>::max)())
            return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        line->extent      = static_cast<float>(extent);
        line->crossExtent = (std::max)(line->crossExtent, cross);
        ++line->count;
        record.line         = lineCount - 1u;
        record.arrangedMain = main;
    }
    double naturalMain  = 0.0;
    double naturalCross = 0.0;
    for (size_t lineIndex = 0u; lineIndex < lineCount; ++lineIndex)
    {
        naturalMain = (std::max)(naturalMain, static_cast<double>(_lines[lineIndex].extent));
        naturalCross += _lines[lineIndex].crossExtent + (lineIndex != 0u ? _gapDip : 0.0f);
    }
    const double desiredWidth  = (horizontal ? naturalMain : naturalCross) + paddingWidth;
    const double desiredHeight = (horizontal ? naturalCross : naturalMain) + paddingHeight;
    if (desiredWidth > (std::numeric_limits<float>::max)() || desiredHeight > (std::numeric_limits<float>::max)())
        return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
    DesiredSize staged{.sizeDip = D2D1::SizeF(static_cast<float>(desiredWidth), static_cast<float>(desiredHeight)), .overflow = overflow};
    ApplyMinimum(constraints, staged);
    const bool reverseMain  = horizontal && IsRightToLeft();
    const bool reverseCross = ! horizontal && IsRightToLeft();
    float paddedX           = 0.0f;
    float paddedY           = 0.0f;
    hr                      = AdvanceLayoutEdge(origin.x, _padding.left, false, std::nullopt, paddedX);
    if (FAILED(hr))
        return hr;
    hr = AdvanceLayoutEdge(origin.y, _padding.top, false, std::nullopt, paddedY);
    if (FAILED(hr))
        return hr;
    const auto trailingEdge = [&](float start,
                                  const std::optional<float>& maximum,
                                  const std::optional<float>& parentFar,
                                  float padding,
                                  std::optional<float>& edge) noexcept -> HRESULT
    {
        if (! maximum)
            return S_OK;
        // The captured parent endpoint is a bound, not a minimum reconstructed from a rounded width.
        const float outer = parentFar ? *parentFar : start + *maximum;
        float inner       = 0.0f;
        HRESULT edgeHr    = AdvanceLayoutEdge(outer, padding, true, std::nullopt, inner);
        if (SUCCEEDED(edgeHr))
            edge = inner;
        return edgeHr;
    };
    std::optional<float> paddedRight;
    std::optional<float> paddedBottom;
    hr = trailingEdge(
        origin.x, constraints.maximumWidthDip, arrangementBounds ? std::optional<float>(arrangementBounds->right) : std::nullopt, _padding.right, paddedRight);
    if (FAILED(hr))
        return hr;
    hr = trailingEdge(origin.y,
                      constraints.maximumHeightDip,
                      arrangementBounds ? std::optional<float>(arrangementBounds->bottom) : std::nullopt,
                      _padding.bottom,
                      paddedBottom);
    if (FAILED(hr))
        return hr;
    const float mainOrigin   = horizontal ? paddedX : paddedY;
    const float crossOrigin  = horizontal ? paddedY : paddedX;
    const auto mainFar       = horizontal ? paddedRight : paddedBottom;
    const auto crossFar      = horizontal ? paddedBottom : paddedRight;
    const auto availableSpan = [](float nearEdge, float farEdge) noexcept
    {
        const double exact = (std::max)(0.0, static_cast<double>(farEdge) - nearEdge);
        float span         = static_cast<float>(exact);
        if (span > exact)
            span = std::nextafter(span, 0.0f);
        return span;
    };
    const float mainAllocationLimit = mainFar ? availableSpan(mainOrigin, *mainFar) : static_cast<float>(naturalMain);
    const float crossAllocation     = crossFar ? availableSpan(crossOrigin, *crossFar) : static_cast<float>(naturalCross);
    float crossCursor               = crossOrigin;
    if (reverseCross)
    {
        if (crossFar && naturalCross <= crossAllocation)
            crossCursor = *crossFar;
        else
        {
            hr = AdvanceLayoutEdge(crossOrigin, (std::max)(crossAllocation, static_cast<float>(naturalCross)), false, std::nullopt, crossCursor);
            if (FAILED(hr))
                return hr;
        }
    }
    for (size_t lineIndex = 0u; lineIndex < lineCount; ++lineIndex)
    {
        auto& line = _lines[lineIndex];
        // Redistribute only among children that can still grow. The number of passes is bounded by this line's size.
        if (mainMaximum && line.extent < mainAllocationLimit)
        {
            float remaining = mainAllocationLimit - line.extent;
            for (size_t pass = 0u; pass < line.count && remaining > 0.0f; ++pass)
            {
                double weights = 0.0;
                for (const auto& record : _records)
                {
                    const auto cap = horizontal ? record.options.constraints.maximumWidthDip : record.options.constraints.maximumHeightDip;
                    if (record.visible && record.line == lineIndex && record.options.grow > 0.0f && (! cap || record.arrangedMain < *cap))
                        weights += record.options.grow;
                }
                if (weights == 0.0)
                    break;
                float distributed = 0.0f;
                for (auto& record : _records)
                {
                    if (! record.visible || record.line != lineIndex || record.options.grow == 0.0f)
                        continue;
                    const auto cap = horizontal ? record.options.constraints.maximumWidthDip : record.options.constraints.maximumHeightDip;
                    float share    = static_cast<float>(static_cast<double>(remaining) * record.options.grow / weights);
                    if (cap)
                        share = (std::min)(share, (std::max)(0.0f, *cap - record.arrangedMain));
                    record.arrangedMain += share;
                    distributed += share;
                }
                if (distributed <= 0.0f)
                    break;
                remaining = (std::max)(0.0f, remaining - distributed);
                line.extent += distributed;
            }
        }
        const float lineCross      = ! _wrap && crossMaximum ? (std::max)(line.crossExtent, crossAllocation) : line.crossExtent;
        const float mainAllocation = mainMaximum ? (std::max)(line.extent, mainAllocationLimit) : line.extent;
        float mainCursor           = mainOrigin;
        if (reverseMain)
        {
            if (mainFar && line.extent <= mainAllocationLimit)
                mainCursor = *mainFar;
            else
            {
                hr = AdvanceLayoutEdge(mainOrigin, mainAllocation, false, std::nullopt, mainCursor);
                if (FAILED(hr))
                    return hr;
            }
        }
        float crossEnd = 0.0f;
        if (! _wrap && crossFar && line.crossExtent <= crossAllocation)
            crossEnd = reverseCross ? crossOrigin : *crossFar;
        else
        {
            hr = AdvanceLayoutEdge(crossCursor, lineCross, reverseCross, std::nullopt, crossEnd);
            if (FAILED(hr))
                return hr;
        }
        const float lineCrossEnd = crossEnd;
        size_t remaining         = line.count;
        for (auto& record : _records)
        {
            if (! record.visible || record.line != lineIndex)
                continue;
            const float natural = horizontal ? record.measured.sizeDip.height : record.measured.sizeDip.width;
            float crossSize     = natural;
            if (record.options.alignment == LayoutAlignment::Stretch)
            {
                crossSize      = (std::max)(crossSize, lineCross);
                const auto cap = horizontal ? record.options.constraints.maximumHeightDip : record.options.constraints.maximumWidthDip;
                if (cap)
                    crossSize = (std::max)(natural, (std::min)(crossSize, *cap));
            }
            const float extra           = (std::max)(0.0f, lineCross - crossSize);
            const float alignmentOffset = record.options.alignment == LayoutAlignment::Center ? extra * 0.5f
                                          : record.options.alignment == LayoutAlignment::End  ? extra
                                                                                              : 0.0f;
            float mainEnd               = 0.0f;
            float crossStart            = 0.0f;
            float childCrossEnd         = 0.0f;
            hr = AdvanceLayoutEdge(mainCursor,
                                   record.arrangedMain,
                                   reverseMain,
                                   horizontal ? record.options.constraints.maximumWidthDip : record.options.constraints.maximumHeightDip,
                                   mainEnd,
                                   horizontal ? record.measured.sizeDip.width : record.measured.sizeDip.height);
            if (FAILED(hr))
                return hr;
            const auto childCrossMaximum = horizontal ? record.options.constraints.maximumHeightDip : record.options.constraints.maximumWidthDip;
            if (record.options.alignment == LayoutAlignment::End)
            {
                childCrossEnd = lineCrossEnd;
                hr            = AdvanceLayoutEdge(childCrossEnd, crossSize, ! reverseCross, childCrossMaximum, crossStart, natural);
            }
            else
            {
                hr = AdvanceLayoutEdge(crossCursor, alignmentOffset, reverseCross, std::nullopt, crossStart);
                if (SUCCEEDED(hr))
                    hr = AdvanceLayoutEdge(crossStart, crossSize, reverseCross, childCrossMaximum, childCrossEnd, natural);
            }
            if (FAILED(hr))
                return hr;
            const float mainLow   = reverseMain ? mainEnd : mainCursor;
            const float mainHigh  = reverseMain ? mainCursor : mainEnd;
            const float crossLow  = reverseCross ? childCrossEnd : crossStart;
            const float crossHigh = reverseCross ? crossStart : childCrossEnd;
            record.bounds         = horizontal ? D2D1::RectF(mainLow, crossLow, mainHigh, crossHigh) : D2D1::RectF(crossLow, mainLow, crossHigh, mainHigh);
            crossEnd              = reverseCross ? (std::min)(crossEnd, childCrossEnd) : (std::max)(crossEnd, childCrossEnd);
            mainCursor            = mainEnd;
            if (--remaining != 0u)
            {
                hr = AdvanceLayoutEdge(mainCursor, _gapDip, reverseMain, std::nullopt, mainCursor);
                if (FAILED(hr))
                    return hr;
            }
        }
        crossCursor = crossEnd;
        if (lineIndex + 1u < lineCount)
        {
            hr = AdvanceLayoutEdge(crossCursor, _gapDip, reverseCross, std::nullopt, crossCursor);
            if (FAILED(hr))
                return hr;
        }
    }
    result = staged;
    return S_OK;
}

HRESULT FlexPanel::MeasureOverride(const MeasureContext& context, const LayoutConstraints& constraints, DesiredSize& result) const
{
    return BuildLayout(context, constraints, result);
}

HRESULT FlexPanel::ApplyLayout(const ControlHost& host) noexcept
{
    const Failure::Scope outerFailureScope;
    // W6.3: until this arrangement succeeds (the last return below), its children's records are not those of applied geometry.
    LayoutScopeAccess::SetArrangementIncomplete(*this, true);
    if (GetHost() && GetHost() != &host)
        return E_INVALIDARG;
    if (IsRenderStageActiveForDebug())
        return E_UNEXPECTED;
    const auto lifetime            = GetLifetimeToken();
    const auto* const attachedHost = GetHost();
    const auto bounds              = GetBounds();
    const auto revision            = GetMeasureRevision();
    const auto focus               = host._focusRequestRevision;
    const auto pass                = ++_layoutRevision;
    if (! IsExtent(bounds.right - bounds.left) || ! IsExtent(bounds.bottom - bounds.top))
        return E_INVALIDARG;
    DesiredSize desired;
    HRESULT hr = E_FAIL;
    {
        // W6.3: the child results this arrangement reads are the ones its bounds rest on; an earlier arrangement's are not.
        LayoutScopeAccess::ForgetConsumer(*this, LayoutScopeAccess::kArrangedConsumer);
        const LayoutConsumerFrame consumer(*this, lifetime, LayoutScopeAccess::kArrangedConsumer);
        hr = BuildLayout({host}, LayoutConstraints::AtMost(bounds.right - bounds.left, bounds.bottom - bounds.top), desired, bounds);
    }
    if (lifetime.expired())
        return E_ABORT;
    if (FAILED(hr))
        return hr;
    const auto scratchRevision = _scratchRevision;
    const size_t count         = _records.size();
    // BuildLayout stages absolute endpoints in line order. Compute their occupied extent before any extensible
    // SetBounds; represented corrections, growth and padding must be reflected in the published content/overflow.
    bool occupied         = false;
    bool geometryOverflow = false;
    D2D1_RECT_F occupiedBounds{};
    for (const auto& record : _records)
    {
        if (! record.visible)
            continue;
        geometryOverflow = geometryOverflow || static_cast<double>(record.bounds.left) - _padding.left < bounds.left ||
                           static_cast<double>(record.bounds.top) - _padding.top < bounds.top ||
                           static_cast<double>(record.bounds.right) + _padding.right > bounds.right ||
                           static_cast<double>(record.bounds.bottom) + _padding.bottom > bounds.bottom;
        if (! occupied)
            occupiedBounds = record.bounds;
        else
        {
            occupiedBounds.left   = (std::min)(occupiedBounds.left, record.bounds.left);
            occupiedBounds.top    = (std::min)(occupiedBounds.top, record.bounds.top);
            occupiedBounds.right  = (std::max)(occupiedBounds.right, record.bounds.right);
            occupiedBounds.bottom = (std::max)(occupiedBounds.bottom, record.bounds.bottom);
        }
        occupied = true;
    }
    D2D1_SIZE_F content = desired.sizeDip;
    if (occupied)
    {
        const double width  = static_cast<double>(occupiedBounds.right) - occupiedBounds.left + _padding.left + _padding.right;
        const double height = static_cast<double>(occupiedBounds.bottom) - occupiedBounds.top + _padding.top + _padding.bottom;
        if (width > (std::numeric_limits<float>::max)() || height > (std::numeric_limits<float>::max)())
            return HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW);
        content.width  = (std::max)(content.width, static_cast<float>(width));
        content.height = (std::max)(content.height, static_cast<float>(height));
    }
    auto& mutableHost = const_cast<ControlHost&>(host);
    // W5.5: the children's places before the pass, when the glide is on; every exit below commits (a pass that stopped lands).
    const bool glide     = PaintExtentAccess::BeginLayoutGlide(*this, _layoutTransitionEnabled);
    bool glideCompleted  = false;
    const auto glideExit = wil::scope_exit([&]() noexcept
    {
        if (glide && ! lifetime.expired())
            PaintExtentAccess::CommitLayoutGlide(*this, glideCompleted);
    });
    mutableHost.BeginIntrinsicArrange(*this);
    for (size_t index = 0u; index < count; ++index)
    {
        if (! _records[index].visible)
            continue;
        auto* const child        = GetChildren()[index].get();
        const auto childLifetime = _records[index].lifetime;
        const auto childBounds   = _records[index].bounds;
        // A previous sibling's bounds callback can move this child. Check the captured entry before replacing
        // it with this pass's bounds, including when the FlexPanel is not attached to a host.
        if (child != _records[index].child || childLifetime.expired() || ! SameRect(child->GetBounds(), _records[index].entryBounds))
            return E_ABORT;
        const auto* const previousBranch    = mutableHost._intrinsicArrangeBranch;
        const auto foreign                  = mutableHost._intrinsicArrangeForeignRevision;
        const auto geometry                 = mutableHost._interactionRevision;
        const auto acceptedBounds           = mutableHost._intrinsicArrangeBoundsRevision;
        mutableHost._intrinsicArrangeBranch = child;
        ++Detail::Work().layout.arrangedChildren;
        child->SetBounds(childBounds);
        mutableHost._intrinsicArrangeBranch = previousBranch;
        if (lifetime.expired())
            return E_ABORT;
        if (_layoutRevision != pass || _scratchRevision != scratchRevision || GetMeasureRevision() != revision || host._focusRequestRevision != focus ||
            GetHost() != attachedHost || ! SameRect(GetBounds(), bounds) || mutableHost._intrinsicArrangeForeignRevision != foreign ||
            childLifetime.expired() || GetChildren().size() != count ||
            mutableHost._interactionRevision != geometry + (mutableHost._intrinsicArrangeBoundsRevision - acceptedBounds) ||
            GetChildren()[index].get() != child || ! child->IsVisible() || ! SameRect(child->GetBounds(), childBounds))
            return E_ABORT;
        _records[index].entryBounds = childBounds;
    }
    // Every sibling as this pass left it, checked once after the arrangement (W6.3; it was after each child: O(C^2)). A child's
    // SetBounds callback that moved, hid, replaced or retired a sibling aborts the pass as before; that change requested the
    // layout again, and the pass committed nothing beyond the bounds it set.
    for (size_t check = 0u; check < count; ++check)
    {
        const auto* const current = GetChildren()[check].get();
        if (current != _records[check].child || (current && (_records[check].lifetime.expired() || current->IsVisible() != _records[check].visible ||
                                                             ! SameRect(current->GetBounds(), _records[check].entryBounds))))
            return E_ABORT;
    }
    _contentSize    = content;
    _layoutOverflow = desired.overflow || geometryOverflow || content.width > bounds.right - bounds.left || content.height > bounds.bottom - bounds.top;
    LayoutScopeAccess::SetArrangementIncomplete(*this, false);
    glideCompleted = true;
    return S_OK;
}

HRESULT FlexPanel::PrepareIntrinsicLayout(const MeasureContext& context) noexcept
{
    return ApplyLayout(context.host);
}

D2D1_SIZE_F FlexPanel::GetContentSize() const noexcept
{
    return _contentSize;
}

bool FlexPanel::HasLayoutOverflow() const noexcept
{
    return _layoutOverflow;
}

uint64_t FlexPanel::DebugGetMeasureCount() const noexcept
{
    return _measureCount;
}

void FlexPanel::SetLayoutTransitionEnabled(bool enabled) noexcept
{
    // Read by the next ApplyLayout, never painted: Affects::None. Turned off, a glide in flight lands and its block is released.
    Assign(_layoutTransitionEnabled,
           enabled,
           Affects::None,
           [this, enabled]() noexcept
    {
        if (! enabled)
            PaintExtentAccess::LandLayoutGlide(*this, true, true); // W5.5: nothing else repaints, so it asks for the frame, last
    });
}

bool FlexPanel::IsLayoutTransitionEnabled() const noexcept
{
    return _layoutTransitionEnabled;
}

void FlexPanel::ClearChildren() noexcept
{
    const Failure::Scope outerFailureScope;
    // Retire only the entry snapshot. Panel keeps children added by detach callbacks, including their newer
    // options and any completed layout, so never clear the live scratch after those callbacks return.
    _records.clear();
    _lines.clear();
    ++_scratchRevision;
    ++_layoutRevision;
    Panel::ClearChildren();
}

void FlexPanel::OnBoundsChanged() noexcept
{
    if (_layoutTransitionEnabled) [[unlikely]]
        PaintExtentAccess::LandLayoutGlideIfResized(*this); // W5.5
    ++_layoutRevision;
    RequestIntrinsicLayout();
}

void FlexPanel::OnHidden() noexcept
{
    // A hidden container retires its children's numeric measurements; showing it measures them once more.
    for (const auto& child : GetChildren())
        if (child)
            ControlModelQueryAccess::DropMeasureCache(*child);
    // On an embedded host the request can run the application's code, which may destroy the panel.
    const std::weak_ptr<int> lifetime = GetLifetimeToken();
    RequestIntrinsicLayout();
    if (lifetime.expired())
        return;
    Panel::OnHidden();
}

void FlexPanel::PropagateHost(ControlHost* host) noexcept
{
    const auto lifetime = GetLifetimeToken();
    Panel::PropagateHost(host);
    if (! lifetime.expired())
        RequestIntrinsicLayout();
}
} // namespace DxUi
