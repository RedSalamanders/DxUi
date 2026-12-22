#pragma once
#include "Configuration.h"

#include <cstdint>
#include <string_view>

namespace DxUi
{
enum class FrameStage : uint8_t
{
    Idle,
    Input,
    Update,
    Layout,
    Render,
    Present,
};

enum class FrameMode : uint8_t
{
    Idle,
    EventDriven,
    ActiveAnimation,
    Occluded,
};

struct FrameBudget
{
    uint64_t refreshPeriodUs = 16667;
    uint64_t hitchClampUs    = 50000;
};

struct FrameTimestamp
{
    int64_t qpc = 0;
};

class FrameClock final
{
public:
    FrameClock() noexcept;
    [[nodiscard]] FrameTimestamp Now() const noexcept;
    [[nodiscard]] uint64_t ElapsedUs(FrameTimestamp start, FrameTimestamp end) const noexcept;
    [[nodiscard]] uint64_t SmoothDeltaUs(uint64_t rawDeltaUs, const FrameBudget& budget) noexcept;

private:
    int64_t _frequency            = 1;
    uint64_t _lastSmoothedDeltaUs = 16667;
};

class FrameStageScope final
{
public:
    FrameStageScope(FrameStage& currentStage, FrameStage nextStage) noexcept;
    ~FrameStageScope() noexcept;
    FrameStageScope(const FrameStageScope&)            = delete;
    FrameStageScope& operator=(const FrameStageScope&) = delete;

private:
    FrameStage& _currentStage;
    FrameStage _previousStage      = FrameStage::Idle;
    FrameStage _previousDebugStage = FrameStage::Idle;
};

// How much motion the user's reduced-motion setting leaves. Full: every motion plays. Reduce: fades play; spatial
// movement and loops land. Remove: every motion lands at once.
enum class MotionMode : uint8_t
{
    Full,
    Reduce,
    Remove,
};

// The kind of a motion, which decides whether it plays under MotionMode::Reduce.
enum class MotionClass : uint8_t
{
    Fade,    // color and opacity changes
    Spatial, // offsets, sizes, glides, slides and turns
    Loop,    // repeating motion: sweeps, pulses, caret blink
};

struct MotionPolicy
{
    // Kept first so MotionPolicy{true} is MotionMode::Remove and MotionPolicy{false} is MotionMode::Full.
    bool reducedMotion = false;
    // The form reducedMotion takes: Reduce or Remove (Full is read as Remove).
    MotionMode reducedForm = MotionMode::Remove;
    [[nodiscard]] MotionMode Mode() const noexcept;
    [[nodiscard]] bool Allows(MotionClass motion) const noexcept;
    // True only under MotionMode::Full: a caller that does not name a motion class lands under Reduce and Remove.
    [[nodiscard]] bool ShouldAnimate() const noexcept;
    // targetProgress whenever reducedMotion is on, also under Reduce for a fade that Allows permits; else animatedProgress.
    [[nodiscard]] float ResolveProgress(float animatedProgress, float targetProgress) const noexcept;
};

// Set on the owning UI thread; the sink is borrowed until reset. It must be noexcept and non-reentrant.
using FrameMetricSink = void (*)(void* context, std::wstring_view metric, uint64_t value) noexcept;
void SetFrameMetricSink(FrameMetricSink sink, void* context) noexcept;
[[nodiscard]] bool IsRenderStageActiveForDebug() noexcept;
void EmitRenderMutationBlockedForDebug() noexcept;
void EmitFrameMetric(std::wstring_view metric, uint64_t valueUs) noexcept;
} // namespace DxUi
