#pragma once
#include "DxUi.NativeFlowchart.h"
#include <array>
#include <span>

namespace DxUi::RichText::Detail
{
struct FlowchartSize
{
    double width{}, height{};
};
struct FlowchartPoint
{
    double x{}, y{};
};
struct FlowchartConnector
{
    static constexpr std::size_t Capacity = 8u;
    std::array<FlowchartPoint, Capacity> points{};
    std::size_t count{6u};

    auto begin() noexcept
    {
        return points.data();
    }
    auto begin() const noexcept
    {
        return points.data();
    }
    auto end() noexcept
    {
        return begin() + count;
    }
    auto end() const noexcept
    {
        return begin() + count;
    }
    auto& operator[](std::size_t index) noexcept
    {
        return points[index];
    }
    const auto& operator[](std::size_t index) const noexcept
    {
        return points[index];
    }
    auto& front() noexcept
    {
        return points.front();
    }
    const auto& front() const noexcept
    {
        return points.front();
    }
    auto& back() noexcept
    {
        return points[count - 1u];
    }
    const auto& back() const noexcept
    {
        return points[count - 1u];
    }
    std::size_t size() const noexcept
    {
        return count;
    }
};
struct FlowchartRect
{
    double x{}, y{}, width{}, height{};
};
enum class FlowchartRoute
{
    Forward,
    Back,
    Self
};
enum class FlowchartLayoutIssue
{
    None,
    NodeExtent,
    DiagramExtent
};
struct FlowchartPlacedNode
{
    FlowchartShape shape{};
    std::size_t rank{};
    FlowchartRect bounds, label;
    double pieStart{}, pieEnd{};
};
struct FlowchartPlacedEdge
{
    FlowchartRoute route{};
    FlowchartRelation relation{};
    FlowchartLineStyle style{};
    ErMultiplicity erFrom{}, erTo{};
    // Orthogonal vertices include the exact shape attachment points.
    // A sequence note stores its rectangle's top-left/bottom-right in the first
    // two slots instead; it has no connecting route or arrow.
    // Dense ranks keep separate channels. The prepared drawing can add a
    // gap at a proper crossing without changing the route or its attachments.
    FlowchartConnector path{};
    std::array<FlowchartPoint, 3u> arrow{};
    std::array<FlowchartPoint, 4u> diamond{};
    FlowchartRect label;
    FlowchartRect fromCardinality, toCardinality;
    bool hasArrow{}, hasLabel{}, openArrow{}, sequenceNote{}, separateCrossings{}, bridgeCrossings{};
};
struct FlowchartPlacedGroup
{
    FlowchartRect bounds, label;
};
struct GanttDays
{
    std::array<std::int64_t, 5u> values{};
    std::size_t count{};
};
GanttDays GetGanttDays(const FlowchartModel& graph) noexcept;
struct FlowchartLayoutPlan
{
    FlowchartLayoutPlan() : nodes(0u), edges(0u), groups(0u)
    {
    }
    FlowchartLayoutIssue issue{};
    FlowchartSize extent;
    FlowchartRect pieCircle, pieTitle, ganttTitle, ganttAxis;
    FlowchartRect timelineAxis;
    std::array<FlowchartRect, 5u> ganttTickLabels{};
    // Source-independent geometry: no source strings, graph ownership, device,
    // SDK layout, host, theme brush or raster resource is retained here.
    // Stable vector positions identify the corresponding model label slots.
    // A capacity result publishes no partially placed nodes or edges.
    std::vector<FlowchartPlacedNode> nodes;
    std::vector<FlowchartPlacedEdge> edges;
    std::vector<FlowchartPlacedGroup> groups;
};
// Best tries the layered solver after the corridor router and publishes the
// plan that reads better. Corridors stops after the first, so its own rules can
// be verified on graphs the solver would rearrange.
enum class FlowchartStrategy
{
    Best,
    Corridors
};
class NativeFlowchartLayout
{
public:
    static constexpr double MaximumExtent       = 65536.0;
    static constexpr double SequenceActorHeight = 40.0;
    NativeFlowchartLayout() noexcept;
    ~NativeFlowchartLayout() noexcept;
    NativeFlowchartLayout(const NativeFlowchartLayout&)            = delete;
    NativeFlowchartLayout& operator=(const NativeFlowchartLayout&) = delete;
    // Labels must already have been measured by the caller. This CPU service
    // creates no SDK layouts and cannot hide label shaping inside one work unit.
    // Invalid graph/metric input or failed admission preserves pending work.
    // Successful Begin replaces pending work; the old publication stays valid.
    SourceResult Begin(std::shared_ptr<const FlowchartModel> graph,
                       std::span<const FlowchartSize> nodeLabels,
                       std::span<const FlowchartSize> edgeLabels,
                       std::span<const FlowchartSize> fromCardinalities = {},
                       std::span<const FlowchartSize> toCardinalities   = {},
                       std::span<const FlowchartSize> groupLabels       = {},
                       std::span<const FlowchartSize> ganttTickLabels   = {},
                       FlowchartStrategy strategy                       = FlowchartStrategy::Best);
    // An event handles one node, edge, DFS transition, rank or routing grid row. A stable Kahn
    // choice scans at most 256 nodes; a shared-endpoint route may scan up to
    // 512 edges per endpoint. Units are not elapsed-time guarantees.
    // Begin copies at most 768 measurements into fixed bounded staging arrays.
    MarkdownAdvance Advance(std::size_t maximumWorkUnits = 256u);
    bool HasPendingPreparation() const noexcept;
    std::shared_ptr<const FlowchartLayoutPlan> Published() const noexcept;
    void Cancel() noexcept;
    void Clear() noexcept;

private:
    struct Preparation;
    struct Attempts;
    std::unique_ptr<Attempts> _preparation;
    std::shared_ptr<const FlowchartLayoutPlan> _published;
};
} // namespace DxUi::RichText::Detail
