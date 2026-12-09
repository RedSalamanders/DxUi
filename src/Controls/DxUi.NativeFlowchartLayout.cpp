#include "DxUi.NativeFlowchartLayout.h"
#include <DxUi/Failure.h>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace DxUi::RichText::Detail
{
namespace
{
constexpr auto NoIndex  = MarkdownNoNode;
constexpr double Margin = 8.0, NodeGap = 24.0, RankGap = 24.0, PortGap = 16.0;
constexpr double FeedbackClearance = 6.0;
using Connector                    = decltype(FlowchartPlacedEdge::path);

FlowchartRect SegmentBounds(FlowchartPoint first, FlowchartPoint last) noexcept
{
    return {std::min(first.x, last.x), std::min(first.y, last.y), std::abs(last.x - first.x), std::abs(last.y - first.y)};
}
bool Touches(FlowchartRect a, FlowchartRect b, double clearance) noexcept
{
    return a.x <= b.x + b.width + clearance && b.x <= a.x + a.width + clearance && a.y <= b.y + b.height + clearance && b.y <= a.y + a.height + clearance;
}
bool TouchesConnector(FlowchartRect box, const Connector& path, double clearance) noexcept
{
    for (std::size_t leg = 1u; leg < path.size(); ++leg)
    {
        const auto bounds = SegmentBounds(path[leg - 1u], path[leg]);
        if ((bounds.width > 0.0 || bounds.height > 0.0) && Touches(box, bounds, clearance))
            return true;
    }
    return false;
}
std::pair<double, double> ConnectorCost(const Connector& path) noexcept
{
    double length{}, bendCost{};
    bool hadLeg{}, vertical{};
    for (std::size_t leg = 1u; leg < path.size(); ++leg)
    {
        const auto bounds = SegmentBounds(path[leg - 1u], path[leg]);
        if (bounds.width == 0.0 && bounds.height == 0.0)
            continue;
        if (hadLeg && vertical != (bounds.width == 0.0))
            bendCost += 12.0;
        length += bounds.width + bounds.height;
        hadLeg   = true;
        vertical = bounds.width == 0.0;
    }
    return {length + bendCost, length};
}
bool Valid(FlowchartSize value) noexcept
{
    return std::isfinite(value.width) && std::isfinite(value.height) && value.width >= 0.0 && value.height >= 0.0 &&
           value.width <= NativeFlowchartLayout::MaximumExtent && value.height <= NativeFlowchartLayout::MaximumExtent;
}
void Shift(FlowchartPoint& point, FlowchartPoint delta) noexcept
{
    point.x += delta.x;
    point.y += delta.y;
}
void Shift(FlowchartRect& rect, FlowchartPoint delta) noexcept
{
    rect.x += delta.x;
    rect.y += delta.y;
}
} // namespace
GanttDays GetGanttDays(const FlowchartModel& graph) noexcept
{
    if (graph.family != NativeDiagramFamily::Gantt || graph.nodes.empty())
        return {};
    auto minimum = graph.nodes.front().ganttStart;
    auto maximum = graph.nodes.front().ganttEnd;
    for (const auto& task : graph.nodes)
    {
        minimum = std::min(minimum, task.ganttStart);
        maximum = std::max(maximum, task.ganttEnd);
    }
    const auto span = maximum - minimum;
    GanttDays days{};
    days.count           = static_cast<std::size_t>(std::min<std::int64_t>(static_cast<std::int64_t>(days.values.size()), span + 1));
    const auto divisions = static_cast<std::int64_t>(days.count) - 1;
    for (std::int64_t index = 0; index <= divisions; ++index)
        days.values[static_cast<std::size_t>(index)] = minimum + (span * index + divisions / 2) / divisions;
    return days;
}
struct NativeFlowchartLayout::Preparation
{
    Preparation(const Preparation&)            = delete;
    Preparation& operator=(const Preparation&) = delete;
    Preparation(Preparation&&)                 = delete;
    Preparation& operator=(Preparation&&)      = delete;
    static constexpr auto Nodes = NativeFlowchartParser::MaximumNodes, Edges = NativeFlowchartParser::MaximumEdges;
    static constexpr auto RankWords = (Nodes + 63u) / 64u;
    enum class Stage
    {
        Measure,
        SequenceNodes,
        SequenceEdges,
        PieNodes,
        GanttNodes,
        MindNodes,
        MindEdges,
        Adjacency,
        Dfs,
        Indegree,
        ChooseRank,
        RankEdges,
        BalanceChoose,
        BalanceEdges,
        OrderInitialize,
        OrderAccumulate,
        OrderSort,
        OrderPosition,
        OrderCompare,
        Corridors,
        Ports,
        Rows,
        RowPositions,
        NodesPosition,
        NotePositions,
        NoteCollision,
        GroupPositions,
        Routes,
        RouteCompare,
        RestoreNodes,
        ShortenRoutes,
        ClearStraightLabels,
        DenseLabels,
        TransformNodes,
        TransformGroups,
        TransformEdges,
        CardinalityCheck,
        NormalizeNodes,
        NormalizeGroups,
        NormalizeEdges,
        Finish
    };
    struct DfsFrame
    {
        std::size_t node{}, edge{};
    };
    std::shared_ptr<const FlowchartModel> graph;
    std::shared_ptr<FlowchartLayoutPlan> plan;
    std::array<FlowchartSize, Nodes> nodeLabels{};
    std::array<FlowchartSize, Edges> edgeLabels{};
    std::array<FlowchartSize, Edges> fromCardinalities{}, toCardinalities{};
    std::array<FlowchartSize, 16u> groupLabels{};
    std::array<FlowchartSize, 5u> ganttTickSizes{};
    std::array<std::size_t, Nodes> head{}, tail{}, rank{}, indegree{}, before{}, after{}, color{}, incoming{}, outgoing{}, rowCount{};
    std::array<std::size_t, Nodes> pairTargets{};
    std::array<std::size_t, Nodes> rankOrder{};
    std::size_t balanceRemaining{}, latestRank{};
    bool ranksBalanced{}, compactRouting{}, routeCycles{};
    // Candidate ordering is private to staging; model identities never move.
    std::array<std::size_t, Nodes> orderedNodes{}, orderPosition{}, originalPosition{}, neighborCount{};
    std::array<double, Nodes> neighborSum{}, originalX{};
    std::array<std::array<FlowchartPoint, 6u>, Edges> originalPaths{};
    std::size_t originalRouteCrossings{}, candidateRouteCrossings{};
    bool restoringRoutes{};
    std::size_t orderSweep{}, originalCrossings{}, candidateCrossings{};
    bool useOrdering{};
    std::array<std::size_t, Nodes> groupColumns{};
    std::array<int, Nodes> mindSide{};
    std::array<double, 16u> groupColumnWidth{};
    std::array<bool, Nodes> ranked{};
    std::array<bool, Nodes> denseRanks{}, labeledRanks{};
    std::array<double, Nodes> denseLabelHeight{}, denseLabelFallback{}, denseArrivalDepth{};
    std::array<std::size_t, Nodes> denseArrivals{};
    std::array<double, Edges> denseLabelOffset{};
    bool hasDenseRoutes{};
    std::array<std::size_t, Edges> next{}, startPort{}, endPort{};
    struct AttachmentSide
    {
        double width{}, labelWidth{};
        std::size_t count{};
    };
    struct RelationshipAttachments
    {
        struct EdgePorts
        {
            double from{}, to{};
        };
        RelationshipAttachments(std::size_t nodeCount, std::size_t edgeCount) : sides(nodeCount), ports(edgeCount)
        {
        }
        std::vector<std::array<AttachmentSide, 2u>> sides;
        std::vector<EdgePorts> ports;
    };
    // Reserve proportional scratch at admission, before incremental routing
    // discovers which endpoints need separate ports.
    std::optional<RelationshipAttachments> relationshipAttachments;
    std::array<double, Edges> laneOffset{}, laneWidth{};
    std::array<bool, Edges> direct{}, leftRoute{};
    std::bitset<Edges> canShorten{};
    std::array<std::array<std::uint64_t, RankWords>, Edges> laneRanks{};
    std::array<double, Edges> laneSlotOffset{};
    std::array<bool, Edges> laneSlotLeft{}, laneSlotReusable{};
    std::array<DfsFrame, Nodes> stack{};
    std::array<double, Nodes> rowWidth{}, rowHeight{}, rowTop{}, rowCursor{}, rowLabelGap{}, loopWidth{};
    std::array<std::size_t, Nodes> loopCount{};
    std::size_t cursor{}, roots{}, depth{}, rankedCount{}, active{}, activeEdge{}, maximumRank{}, laneCount{};
    double bandWidth{}, bandLeft{}, rowY{Margin}, leftWidth{}, rightWidth{}, nodeGap{NodeGap};
    double minX{}, minY{}, maxX{}, maxY{};
    double sequenceX{Margin}, sequenceY{}, sequenceWidth{}, sequenceHeader{}, sequenceGap{};
    bool sequenceActors{};
    double pieTotal{}, pieAngle{}, pieLegendY{}, pieWidth{}, pieDiameter{};
    double ganttY{}, ganttLabelWidth{}, ganttScale{};
    std::int64_t ganttMinimum{}, ganttMaximum{};
    double mindWidth{}, mindHeight{}, mindColumn{}, mindRow{}, mindCenterX{}, mindCenterY{};
    FlowchartPoint shift;
    Stage stage{};
    bool horizontal{}, bounded{}, done{}, hasCardinality{}, hasNotes{}, alignedPairs{}, alignedGroups{};

    static bool FlatAttachmentSide(FlowchartShape shape) noexcept
    {
        return shape == FlowchartShape::Rectangle || shape == FlowchartShape::Rounded || shape == FlowchartShape::Subroutine || shape == FlowchartShape::Bar;
    }
    static bool SupportsSeparatePorts(FlowchartShape shape) noexcept
    {
        return FlatAttachmentSide(shape) || shape == FlowchartShape::Diamond || shape == FlowchartShape::Stadium || shape == FlowchartShape::Circle ||
               shape == FlowchartShape::DoubleCircle || shape == FlowchartShape::Ellipse;
    }
    // Both graph orientations use the same local coordinates. Intersect an
    // off-center approach with the actual face instead of its bounding box.
    static double AttachmentInset(FlowchartShape shape, double halfCross, double halfDepth, double offset) noexcept
    {
        const auto distance = std::min(std::abs(offset), halfCross);
        if (shape == FlowchartShape::Diamond)
            return halfDepth * (distance / halfCross);
        if (shape == FlowchartShape::Circle || shape == FlowchartShape::DoubleCircle || shape == FlowchartShape::Ellipse)
        {
            const auto proportion = distance / halfCross;
            return halfDepth * (1.0 - std::sqrt(1.0 - proportion * proportion));
        }
        if (shape == FlowchartShape::Stadium || shape == FlowchartShape::Rounded)
        {
            const auto radius = std::min({halfDepth, halfCross, shape == FlowchartShape::Rounded ? 8.0 : halfCross});
            const auto curve  = std::max(0.0, distance - (halfCross - radius));
            return radius - std::sqrt(std::max(0.0, radius * radius - curve * curve));
        }
        return 0.0;
    }

    Preparation(std::shared_ptr<const FlowchartModel> value,
                std::span<const FlowchartSize> nodes,
                std::span<const FlowchartSize> edges,
                std::span<const FlowchartSize> from,
                std::span<const FlowchartSize> to,
                std::span<const FlowchartSize> groups,
                std::span<const FlowchartSize> ganttTicks)
        : graph(std::move(value)),
          plan(std::make_shared<FlowchartLayoutPlan>())
    {
        std::copy(nodes.begin(), nodes.end(), nodeLabels.begin());
        std::copy(edges.begin(), edges.end(), edgeLabels.begin());
        std::copy(from.begin(), from.end(), fromCardinalities.begin());
        std::copy(to.begin(), to.end(), toCardinalities.begin());
        std::copy(groups.begin(), groups.end(), groupLabels.begin());
        std::copy(ganttTicks.begin(), ganttTicks.end(), ganttTickSizes.begin());
        head.fill(NoIndex);
        tail.fill(NoIndex);
        next.fill(NoIndex);
        plan->nodes.reserve(nodes.size());
        plan->edges.reserve(edges.size());
        plan->groups.resize(graph->groups.size());
        for (const auto& edge : graph->edges)
            hasCardinality = hasCardinality || ! edge.fromCardinality.empty() || ! edge.toCardinality.empty();
        for (const auto& node : graph->nodes)
            hasNotes = hasNotes || node.shape == FlowchartShape::Note;
        if (hasCardinality || (graph->family == NativeDiagramFamily::Flowchart && graph->groups.empty() && ! hasNotes && edges.size() > 1u))
            relationshipAttachments.emplace(graph->nodes.size(), graph->edges.size());
        horizontal = graph->direction == FlowchartDirection::LeftRight || graph->direction == FlowchartDirection::RightLeft;
    }
    void Fail(FlowchartLayoutIssue issue) noexcept
    {
        plan->issue  = issue;
        plan->extent = {};
        plan->nodes.clear();
        plan->edges.clear();
        plan->groups.clear();
        done = true;
    }
    void Then(Stage value) noexcept
    {
        stage  = value;
        cursor = 0u;
    }
    double Cross(FlowchartSize size) const noexcept
    {
        return horizontal ? size.height : size.width;
    }
    double Major(FlowchartSize size) const noexcept
    {
        return horizontal ? size.width : size.height;
    }
    FlowchartPoint Transform(FlowchartPoint p) const noexcept
    {
        switch (graph->direction)
        {
            case FlowchartDirection::BottomTop: return {p.x, -p.y};
            case FlowchartDirection::LeftRight: return {p.y, p.x};
            case FlowchartDirection::RightLeft: return {-p.y, p.x};
            case ::DxUi::RichText::Detail::FlowchartDirection::TopBottom:
            default: return p;
        }
    }
    FlowchartRect Transform(FlowchartRect rect) const noexcept
    {
        const auto first = Transform(FlowchartPoint{rect.x, rect.y});
        const auto last  = Transform(FlowchartPoint{rect.x + rect.width, rect.y + rect.height});
        return {std::min(first.x, last.x), std::min(first.y, last.y), std::abs(last.x - first.x), std::abs(last.y - first.y)};
    }
    void Include(FlowchartPoint p) noexcept
    {
        if (! bounded)
        {
            minX = maxX = p.x;
            minY = maxY = p.y;
            bounded     = true;
        }
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
        maxX = std::max(maxX, p.x);
        maxY = std::max(maxY, p.y);
    }
    void Include(FlowchartRect r) noexcept
    {
        Include(FlowchartPoint{r.x, r.y});
        Include(FlowchartPoint{r.x + r.width, r.y + r.height});
    }
    void Measure()
    {
        if (cursor == graph->nodes.size())
        {
            if (graph->family == NativeDiagramFamily::Mindmap)
            {
                double maximumWidth{}, maximumHeight{};
                for (const auto& node : plan->nodes)
                {
                    maximumWidth  = std::max(maximumWidth, node.bounds.width);
                    maximumHeight = std::max(maximumHeight, node.bounds.height);
                }
                unsigned leftDepth{}, rightDepth{}, branches{};
                for (std::size_t index = 1u; index < graph->nodes.size(); ++index)
                {
                    const auto& node = graph->nodes[index];
                    mindSide[index]  = node.mindDepth == 1u ? (++branches % 2u ? 1 : -1) : mindSide[node.mindParent];
                    if (mindSide[index] < 0)
                        leftDepth = std::max(leftDepth, node.mindDepth);
                    else
                        rightDepth = std::max(rightDepth, node.mindDepth);
                }
                mindColumn  = maximumWidth + 32.0;
                mindRow     = maximumHeight + 16.0;
                mindCenterX = Margin + static_cast<double>(leftDepth) * mindColumn + maximumWidth / 2.0;
                mindCenterY = Margin + maximumHeight / 2.0 + (graph->nodes.size() > 2u ? static_cast<double>(graph->nodes.size() - 2u) * mindRow / 2.0 : 0.0);
                mindWidth   = 2.0 * Margin + static_cast<double>(leftDepth + rightDepth) * mindColumn + maximumWidth;
                mindHeight  = 2.0 * Margin + maximumHeight + (graph->nodes.size() > 1u ? static_cast<double>(graph->nodes.size() - 2u) * mindRow : 0.0);
                if (mindWidth > MaximumExtent || mindHeight > MaximumExtent)
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
                Then(Stage::MindNodes);
            }
            else if (graph->family == NativeDiagramFamily::Gantt)
            {
                const auto days = GetGanttDays(*graph);
                ganttMinimum    = days.values.front();
                ganttMaximum    = days.values[days.count - 1u];
                for (std::size_t index = 0u; index < graph->nodes.size(); ++index)
                    ganttLabelWidth = std::max(ganttLabelWidth, nodeLabels[index].width);
                const auto title = groupLabels.front();
                plan->ganttTitle = {Margin, Margin, title.width, title.height};
                const auto span  = static_cast<double>(ganttMaximum - ganttMinimum);
                ganttScale       = 320.0 / span;
                double tickHeight{};
                for (std::size_t index = 0u; index < days.count; ++index)
                {
                    tickHeight = std::max(tickHeight, ganttTickSizes[index].height);
                    if (index)
                    {
                        const auto gap = static_cast<double>(days.values[index] - days.values[index - 1u]);
                        ganttScale     = std::max(ganttScale, ((ganttTickSizes[index].width + ganttTickSizes[index - 1u].width) / 2.0 + 10.0) / gap);
                    }
                }
                const auto axisX   = Margin + std::max(ganttLabelWidth + 16.0, ganttTickSizes.front().width / 2.0);
                const auto tickTop = Margin + title.height + (title.height ? 12.0 : 0.0);
                const auto axisY   = tickTop + tickHeight + 8.0;
                plan->ganttAxis    = {axisX, axisY, ganttScale * span, 0.0};
                for (std::size_t index = 0u; index < days.count; ++index)
                {
                    const auto size              = ganttTickSizes[index];
                    const auto x                 = axisX + static_cast<double>(days.values[index] - ganttMinimum) * ganttScale;
                    plan->ganttTickLabels[index] = {x - size.width / 2.0, tickTop, size.width, size.height};
                }
                ganttY = axisY + 8.0;
                Then(Stage::GanttNodes);
            }
            else if (graph->family == NativeDiagramFamily::Pie)
            {
                for (std::size_t index = 0u; index < graph->nodes.size(); ++index)
                    pieTotal += graph->nodes[index].pieValue;
                if (pieTotal <= 0.0 || ! std::isfinite(pieTotal))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
                pieDiameter = 144.0;
                for (std::size_t index = 0u; index < graph->nodes.size(); ++index)
                    pieDiameter = std::max(pieDiameter, nodeLabels[index].height * 8.0);
                const auto title = groupLabels[0u];
                plan->pieTitle   = {Margin, Margin, title.width, title.height};
                plan->pieCircle  = {Margin, Margin + title.height + (title.height ? 12.0 : 0.0), pieDiameter, pieDiameter};
                pieLegendY       = plan->pieCircle.y;
                pieWidth         = std::max(Margin + title.width, Margin + pieDiameter);
                Then(Stage::PieNodes);
            }
            else if (graph->family == NativeDiagramFamily::Sequence)
            {
                sequenceGap = 48.0;
                for (std::size_t edge = 0u; edge < graph->edges.size(); ++edge)
                {
                    const auto placement = graph->edges[edge].sequenceNote;
                    sequenceGap          = std::max(sequenceGap, edgeLabels[edge].width + (placement == SequenceNotePlacement::None ? 24.0 : 48.0));
                    if (placement == SequenceNotePlacement::Left || placement == SequenceNotePlacement::Over)
                        sequenceX = std::max(sequenceX, Margin + edgeLabels[edge].width + 32.0);
                }
                sequenceActors = std::ranges::any_of(graph->nodes, [](const auto& node) { return node.sequenceActor; });
                for (const auto& node : plan->nodes)
                    sequenceHeader = std::max(sequenceHeader, node.bounds.height);
                Then(Stage::SequenceNodes);
            }
            else
                Then(Stage::Adjacency);
            return;
        }
        const auto index = cursor++;
        auto width       = std::max(40.0, nodeLabels[index].width + 24.0);
        auto height      = std::max(32.0, nodeLabels[index].height + 16.0);
        const auto shape = graph->nodes[index].shape;
        if (shape == FlowchartShape::StateInitial || shape == FlowchartShape::StateFinal)
        {
            const double size = shape == FlowchartShape::StateInitial ? 12.0 : 18.0;
            plan->nodes.push_back({shape, 0u, {0.0, 0.0, size, size}, {}});
            return;
        }
        if (shape == FlowchartShape::Bar)
        {
            // Canonical top-to-bottom coordinates rotate with the graph, so the bar remains perpendicular to the flow.
            plan->nodes.push_back({shape, 0u, {0.0, 0.0, 64.0, 8.0}, {}});
            return;
        }
        if (shape == FlowchartShape::Circle || shape == FlowchartShape::DoubleCircle)
            width = height = std::hypot(width, height) + (shape == FlowchartShape::DoubleCircle ? 8.0 : 0.0);
        else if (shape == FlowchartShape::Diamond)
        {
            width *= 2.0;
            height *= 2.0;
        }
        else if (shape == FlowchartShape::Hexagon)
            width *= 2.0; // The centered label fits inside the straight middle half.
        else if (shape == FlowchartShape::Asymmetric || shape == FlowchartShape::Parallelogram || shape == FlowchartShape::ReverseParallelogram ||
                 shape == FlowchartShape::Trapezoid || shape == FlowchartShape::ReverseTrapezoid)
            width *= 2.0; // The label stays within every slanted edge's central band.
        else if (shape == FlowchartShape::Ellipse)
        {
            width *= 1.5;
            height *= 1.5;
        }
        else if (shape == FlowchartShape::Subroutine)
            width = std::max(width, nodeLabels[index].width + 40.0);
        else if (shape == FlowchartShape::Cylinder)
            height += 16.0;
        else if (shape == FlowchartShape::Stadium)
            // Keep the entire centered label rectangle inside the capsule's
            // straight middle band, independent of its measured text height.
            width = std::max(width, nodeLabels[index].width + height + 8.0);
        if (graph->nodes[index].sequenceActor)
            height += SequenceActorHeight;
        if (width > MaximumExtent || height > MaximumExtent)
        {
            Fail(FlowchartLayoutIssue::NodeExtent);
            return;
        }
        plan->nodes.push_back({shape, 0u, {0.0, 0.0, horizontal ? height : width, horizontal ? width : height}, {}});
    }
    void PieNodes()
    {
        if (cursor == plan->nodes.size())
        {
            plan->extent = {pieWidth + Margin, std::max(plan->pieCircle.y + pieDiameter, pieLegendY) + Margin};
            if (! Valid(plan->extent))
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            Then(Stage::Finish);
            return;
        }
        const auto index        = cursor++;
        auto& slice             = plan->nodes[index];
        const auto label        = nodeLabels[index];
        const auto x            = plan->pieCircle.x + pieDiameter + 24.0;
        const auto legendHeight = std::max(12.0, label.height);
        slice.bounds            = {x, pieLegendY + (legendHeight - 12.0) / 2.0, 12.0, 12.0};
        slice.label             = {x + 20.0, pieLegendY + (legendHeight - label.height) / 2.0, label.width, label.height};
        slice.pieStart          = pieAngle;
        pieAngle += graph->nodes[index].pieValue / pieTotal * 6.28318530717958647692;
        if (graph->nodes[index].pieValue > 0.0 && std::none_of(graph->nodes.begin() + static_cast<std::ptrdiff_t>(index + 1u),
                                                               graph->nodes.end(),
                                                               [](const auto& next) { return next.pieValue > 0.0; }))
            pieAngle = 6.28318530717958647692;
        slice.pieEnd = std::min(pieAngle, 6.28318530717958647692);
        pieLegendY += legendHeight + 8.0;
        pieWidth = std::max(pieWidth, slice.label.x + slice.label.width);
        if (pieWidth + Margin > MaximumExtent || pieLegendY + Margin > MaximumExtent || pieDiameter > MaximumExtent)
            Fail(FlowchartLayoutIssue::DiagramExtent);
    }
    void GanttNodes()
    {
        if (cursor == plan->nodes.size())
        {
            plan->ganttAxis.height = ganttY - plan->ganttAxis.y;
            double right           = std::max(plan->ganttAxis.x + plan->ganttAxis.width, plan->ganttTitle.x + plan->ganttTitle.width);
            for (const auto& tick : plan->ganttTickLabels)
                right = std::max(right, tick.x + tick.width);
            plan->extent = {right + Margin, ganttY + Margin};
            if (! Valid(plan->extent))
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            Then(Stage::Finish);
            return;
        }
        const auto index    = cursor++;
        auto& task          = plan->nodes[index];
        const auto label    = nodeLabels[index];
        const double height = std::max(20.0, label.height + 8.0);
        task.label          = {Margin, ganttY + (height - label.height) / 2.0, label.width, label.height};
        task.bounds         = {plan->ganttAxis.x + static_cast<double>(graph->nodes[index].ganttStart - ganttMinimum) * ganttScale,
                               ganttY + (height - 12.0) / 2.0,
                               static_cast<double>(graph->nodes[index].ganttEnd - graph->nodes[index].ganttStart) * ganttScale,
                               12.0};
        ganttY += height + 8.0;
        if (ganttY + Margin > MaximumExtent)
            Fail(FlowchartLayoutIssue::DiagramExtent);
    }
    void MindNodes()
    {
        if (cursor == plan->nodes.size())
        {
            Then(Stage::MindEdges);
            return;
        }
        const auto index   = cursor++;
        auto& node         = plan->nodes[index];
        const auto& model  = graph->nodes[index];
        const auto centerX = mindCenterX + static_cast<double>(mindSide[index]) * static_cast<double>(model.mindDepth) * mindColumn;
        const auto centerY = index == 0u ? mindCenterY : Margin + mindRow * static_cast<double>(index - 1u) + (mindRow - 16.0) / 2.0;
        node.bounds.x      = centerX - node.bounds.width / 2.0;
        node.bounds.y      = centerY - node.bounds.height / 2.0;
        node.label         = {node.bounds.x + (node.bounds.width - nodeLabels[index].width) / 2.0,
                              node.bounds.y + (node.bounds.height - nodeLabels[index].height) / 2.0,
                              nodeLabels[index].width,
                              nodeLabels[index].height};
    }
    void MindEdges()
    {
        if (cursor == graph->edges.size())
        {
            plan->extent = {mindWidth, mindHeight};
            Then(Stage::Finish);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        const auto& from = plan->nodes[edge.from].bounds;
        const auto& to   = plan->nodes[edge.to].bounds;
        const bool right = mindSide[edge.to] > 0;
        const FlowchartPoint first{right ? from.x + from.width : from.x, from.y + from.height / 2.0};
        const FlowchartPoint last{right ? to.x : to.x + to.width, to.y + to.height / 2.0};
        const auto middle = (first.x + last.x) / 2.0;
        FlowchartPlacedEdge placed;
        placed.relation = FlowchartRelation::Line;
        placed.path     = {{first, first, {middle, first.y}, {middle, last.y}, last, last}};
        plan->edges.push_back(placed);
    }
    void SequenceNodes()
    {
        if (cursor == plan->nodes.size())
        {
            sequenceWidth = sequenceX - (plan->nodes.empty() ? 0.0 : sequenceGap);
            sequenceY     = Margin + sequenceHeader + 24.0;
            Then(Stage::SequenceEdges);
            return;
        }
        const auto index    = cursor++;
        auto& node          = plan->nodes[index];
        node.bounds.x       = sequenceX;
        node.bounds.y       = Margin + (sequenceHeader - node.bounds.height) / (sequenceActors ? 1.0 : 2.0);
        const double symbol = graph->nodes[index].sequenceActor ? SequenceActorHeight : 0.0;
        node.label          = {node.bounds.x + (node.bounds.width - nodeLabels[index].width) / 2.0,
                               node.bounds.y + symbol + (node.bounds.height - symbol - nodeLabels[index].height) / 2.0,
                               nodeLabels[index].width,
                               nodeLabels[index].height};
        sequenceX += node.bounds.width + sequenceGap;
        if (sequenceX > MaximumExtent)
            Fail(FlowchartLayoutIssue::DiagramExtent);
    }
    void SequenceEdges()
    {
        if (cursor == graph->edges.size())
        {
            plan->extent = {sequenceWidth + Margin, sequenceY + Margin};
            if (! Valid(plan->extent))
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            Then(Stage::Finish);
            return;
        }
        const auto index   = cursor++;
        const auto& edge   = graph->edges[index];
        const auto& from   = plan->nodes[edge.from].bounds;
        const auto& to     = plan->nodes[edge.to].bounds;
        const double fromX = from.x + from.width / 2.0, toX = to.x + to.width / 2.0;
        const auto label = edgeLabels[index];
        if (edge.sequenceNote != SequenceNotePlacement::None)
        {
            const double width  = std::max(label.width + 16.0, edge.sequenceNote == SequenceNotePlacement::Over ? std::abs(toX - fromX) + 24.0 : 0.0);
            const double x      = edge.sequenceNote == SequenceNotePlacement::Left    ? fromX - 16.0 - width
                                  : edge.sequenceNote == SequenceNotePlacement::Right ? fromX + 16.0
                                                                                      : (fromX + toX - width) / 2.0;
            const double bottom = sequenceY + label.height + 16.0;
            if (x < Margin || x + width + Margin > MaximumExtent || bottom + Margin > MaximumExtent)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            FlowchartPlacedEdge placed;
            placed.sequenceNote = true;
            placed.hasLabel     = true;
            placed.path         = {{{x, sequenceY}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}}};
            placed.label        = {x + (width - label.width) / 2.0, sequenceY + 8.0, label.width, label.height};
            sequenceWidth       = std::max(sequenceWidth, x + width);
            sequenceY           = bottom + 24.0;
            plan->edges.push_back(placed);
            return;
        }
        const double lineY = sequenceY + label.height + 6.0;
        const bool self    = edge.from == edge.to;
        FlowchartPlacedEdge placed;
        placed.route      = self ? FlowchartRoute::Self : FlowchartRoute::Forward;
        placed.relation   = edge.relation;
        placed.style      = edge.style;
        placed.hasArrow   = edge.arrow;
        placed.hasLabel   = true;
        placed.openArrow  = edge.openArrow;
        const double endY = self ? lineY + 20.0 : lineY;
        if (self)
            placed.path = {{{fromX, lineY}, {fromX + 24.0, lineY}, {fromX + 24.0, endY}, {toX, endY}, {toX, endY}, {toX, endY}}};
        else
            placed.path = {{{fromX, lineY}, {fromX, lineY}, {fromX, lineY}, {toX, lineY}, {toX, lineY}, {toX, lineY}}};
        const double arrowBase = toX + (self || toX < fromX ? 8.0 : -8.0);
        placed.arrow           = {{{toX, endY}, {arrowBase, endY - 4.0}, {arrowBase, endY + 4.0}}};
        const double labelX    = self ? fromX + 8.0 : (fromX + toX - label.width) / 2.0;
        placed.label           = {labelX, sequenceY, label.width, label.height};
        sequenceWidth          = std::max(sequenceWidth, std::max(labelX + label.width, self ? fromX + 24.0 : toX));
        sequenceY              = endY + 24.0;
        if (sequenceWidth + Margin > MaximumExtent || sequenceY + Margin > MaximumExtent)
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        plan->edges.push_back(placed);
    }
    void Adjacency()
    {
        if (cursor == graph->edges.size())
        {
            Then(Stage::Dfs);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        if (tail[edge.from] != NoIndex)
            next[tail[edge.from]] = index;
        else
            head[edge.from] = index;
        tail[edge.from] = index;
        ++outgoing[edge.from];
        ++incoming[edge.to];
        plan->edges.emplace_back();
    }
    void Dfs()
    {
        if (! depth)
        {
            if (roots == graph->nodes.size())
            {
                Then(Stage::Indegree);
                return;
            }
            const auto node = roots++;
            if (! color[node])
            {
                color[node]    = 1u;
                stack[depth++] = {node, head[node]};
            }
            return;
        }
        auto& frame = stack[depth - 1u];
        if (frame.edge == NoIndex)
        {
            color[frame.node] = 2u;
            --depth;
            return;
        }
        const auto edge = frame.edge;
        frame.edge      = next[edge];
        const auto to   = graph->edges[edge].to;
        if (to == frame.node)
            plan->edges[edge].route = FlowchartRoute::Self;
        else if (color[to] == 1u)
            plan->edges[edge].route = FlowchartRoute::Back;
        else if (! color[to])
        {
            color[to]      = 1u;
            stack[depth++] = {to, head[to]};
        }
    }
    void Rank()
    {
        if (stage == Stage::BalanceChoose)
        {
            if (! balanceRemaining)
            {
                ranksBalanced = true;
                Then(Stage::ChooseRank);
                return;
            }
            active     = rankOrder[--balanceRemaining];
            activeEdge = head[active];
            latestRank = NoIndex;
            stage      = Stage::BalanceEdges;
            return;
        }
        if (stage == Stage::BalanceEdges)
        {
            if (activeEdge == NoIndex)
            {
                if (latestRank != NoIndex)
                    rank[active] = std::max(rank[active], latestRank);
                stage = Stage::BalanceChoose;
                return;
            }
            const auto index = activeEdge;
            activeEdge       = next[index];
            const auto& edge = graph->edges[index];
            latestRank       = std::min(latestRank, rank[edge.to] - edge.minimumRanks);
            return;
        }
        if (stage == Stage::Indegree)
        {
            if (cursor == graph->edges.size())
            {
                Then(Stage::ChooseRank);
                return;
            }
            const auto index = cursor++;
            if (plan->edges[index].route == FlowchartRoute::Forward)
                ++indegree[graph->edges[index].to];
            return;
        }
        if (stage == Stage::ChooseRank)
        {
            if (rankedCount == graph->nodes.size())
            {
                if (! ranksBalanced && graph->family == NativeDiagramFamily::Flowchart && graph->groups.empty() && ! hasNotes &&
                    std::ranges::all_of(plan->edges, [](const auto& edge) { return edge.route == FlowchartRoute::Forward; }))
                {
                    balanceRemaining = rankedCount;
                    Then(Stage::BalanceChoose);
                    return;
                }
                compactRouting = ranksBalanced && std::ranges::all_of(graph->edges, [](const auto& edge) { return edge.label.empty(); }) &&
                                 std::ranges::any_of(std::span(rankOrder).first(graph->nodes.size()),
                                                     [&](const auto node) { return incoming[node] > 1u || outgoing[node] > 1u; });
                for (std::size_t node = 0u; compactRouting && node < graph->nodes.size(); ++node)
                    if ((incoming[node] > 1u || outgoing[node] > 1u) && ! FlatAttachmentSide(graph->nodes[node].shape))
                        compactRouting = false;
                routeCycles = graph->family == NativeDiagramFamily::Flowchart && graph->groups.empty() && ! hasNotes &&
                              std::ranges::any_of(plan->edges, [](const auto& edge) { return edge.route != FlowchartRoute::Forward; });
                for (std::size_t node = 0u; node < graph->nodes.size(); ++node)
                    ++rowCount[rank[node]];
                // A matching of two equal-width ranks can use parallel direct
                // routes after ordering targets by their source. Restrict this
                // to complete, isolated pairs so no unrelated route or group
                // can be crossed by the reordered nodes.
                const auto count = graph->edges.size();
                alignedPairs     = count > 1u && graph->nodes.size() == 2u * count && graph->groups.empty() && ! hasNotes && ! hasCardinality;
                for (std::size_t node = 0u; alignedPairs && node < graph->nodes.size(); ++node)
                    alignedPairs = rank[node] == (node < count ? 0u : 1u) && plan->nodes[node].bounds.width == plan->nodes[0].bounds.width &&
                                   (node < count ? outgoing[node] == 1u && incoming[node] == 0u : incoming[node] == 1u && outgoing[node] == 0u);
                for (std::size_t source = 0u; alignedPairs && source < count; ++source)
                {
                    const auto edge = head[source];
                    alignedPairs    = edge != NoIndex && graph->edges[edge].to >= count && graph->edges[edge].label.empty() &&
                                      plan->edges[edge].route == FlowchartRoute::Forward;
                    if (alignedPairs)
                        pairTargets[source] = graph->edges[edge].to;
                }
                // A complete two-rank grid with one member per
                // independent group can align its columns without merging
                // unrelated group bounds. Model indices remain unchanged.
                const auto groupCount = graph->groups.size();
                alignedGroups =
                    groupCount > 1u && graph->nodes.size() == 2u * groupCount && ! hasNotes && rowCount[0u] == groupCount && rowCount[1u] == groupCount;
                groupColumns.fill(NoIndex);
                for (std::size_t group = 0u; alignedGroups && group < groupCount; ++group)
                {
                    alignedGroups           = graph->groups[group].parentMask == 0u;
                    groupColumnWidth[group] = Cross(groupLabels[group]);
                }
                for (std::size_t node = 0u; alignedGroups && node < graph->nodes.size(); ++node)
                {
                    const auto mask = graph->nodes[node].groupMask;
                    std::size_t group{};
                    while (group < groupCount && mask != static_cast<std::uint16_t>(1u << group))
                        ++group;
                    alignedGroups = group < groupCount && rank[node] < 2u;
                    if (alignedGroups)
                    {
                        const auto slot         = rank[node] * groupCount + group;
                        alignedGroups           = groupColumns[slot] == NoIndex;
                        groupColumns[slot]      = node;
                        groupColumnWidth[group] = std::max(groupColumnWidth[group], plan->nodes[node].bounds.width);
                    }
                }
                if (graph->family == NativeDiagramFamily::Flowchart && graph->groups.empty() && ! hasNotes && ! alignedPairs && graph->edges.size() > 1u)
                    Then(Stage::OrderInitialize);
                else
                    Then(Stage::Corridors);
                return;
            }
            for (std::size_t index = 0u; index < graph->nodes.size(); ++index)
                if (! ranked[index] && ! indegree[index])
                {
                    active                   = index;
                    ranked[index]            = true;
                    rankOrder[rankedCount++] = index;
                    activeEdge               = head[index];
                    stage                    = Stage::RankEdges;
                    return;
                }
            // DFS removes every gray back edge, so this is an internal invariant.
            Failure::FailContract(E_UNEXPECTED);
        }
        if (activeEdge == NoIndex)
        {
            stage = Stage::ChooseRank;
            return;
        }
        const auto edge = activeEdge;
        activeEdge      = next[edge];
        if (plan->edges[edge].route != FlowchartRoute::Forward)
            return;
        const auto to     = graph->edges[edge].to;
        const auto length = graph->edges[edge].minimumRanks;
        if (length >= Nodes || rank[active] >= Nodes - length)
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        rank[to] = std::max(rank[to], rank[active] + length);
        --indegree[to];
    }
    // Two stable adjacent-rank barycenter sweeps are evaluated against the
    // original rank order. Each event handles one node or edge; bounded inner
    // comparisons never exceed the parser's node/edge ceilings. A candidate is
    // retained only when its independently counted inversions strictly decrease.
    void Order()
    {
        if (stage == Stage::OrderInitialize)
        {
            if (cursor == graph->nodes.size())
            {
                neighborSum.fill(0.0);
                neighborCount.fill(0u);
                Then(Stage::OrderAccumulate);
                return;
            }
            const auto node    = cursor++;
            orderedNodes[node] = node;
            std::size_t position{};
            for (std::size_t prior = 0u; prior < node; ++prior)
                position += rank[prior] == rank[node];
            originalPosition[node] = orderPosition[node] = position;
            return;
        }
        if (stage == Stage::OrderAccumulate)
        {
            if (cursor == graph->edges.size())
            {
                Then(Stage::OrderSort);
                return;
            }
            const auto edgeIndex = cursor++;
            const auto& edge     = graph->edges[edgeIndex];
            if (plan->edges[edgeIndex].route != FlowchartRoute::Forward || rank[edge.to] != rank[edge.from] + 1u)
                return;
            const auto node     = orderSweep == 0u ? edge.to : edge.from;
            const auto neighbor = orderSweep == 0u ? edge.from : edge.to;
            neighborSum[node] += static_cast<double>(orderPosition[neighbor]);
            ++neighborCount[node];
            return;
        }
        if (stage == Stage::OrderSort)
        {
            if (cursor == graph->nodes.size())
            {
                rowCount.fill(0u);
                Then(Stage::OrderPosition);
                return;
            }
            const auto current = cursor++;
            const auto node    = orderedNodes[current];
            const auto score   = [&](std::size_t index)
            { return neighborCount[index] ? neighborSum[index] / static_cast<double>(neighborCount[index]) : static_cast<double>(orderPosition[index]); };
            auto insertion = current;
            while (insertion)
            {
                const auto prior = orderedNodes[insertion - 1u];
                if (rank[prior] < rank[node] || (rank[prior] == rank[node] && score(prior) <= score(node)))
                    break;
                orderedNodes[insertion] = prior;
                --insertion;
            }
            orderedNodes[insertion] = node;
            return;
        }
        if (stage == Stage::OrderPosition)
        {
            if (cursor == graph->nodes.size())
            {
                if (++orderSweep < 2u)
                {
                    neighborSum.fill(0.0);
                    neighborCount.fill(0u);
                    Then(Stage::OrderAccumulate);
                }
                else
                    Then(Stage::OrderCompare);
                return;
            }
            const auto node     = orderedNodes[cursor++];
            orderPosition[node] = rowCount[rank[node]]++;
            return;
        }
        if (cursor == graph->edges.size())
        {
            useOrdering = candidateCrossings < originalCrossings;
            Then(Stage::Corridors);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        if (plan->edges[index].route != FlowchartRoute::Forward || rank[edge.to] != rank[edge.from] + 1u)
            return;
        for (std::size_t prior = 0u; prior < index; ++prior)
        {
            const auto& other = graph->edges[prior];
            if (plan->edges[prior].route != FlowchartRoute::Forward || rank[other.from] != rank[edge.from] || rank[other.to] != rank[edge.to] ||
                edge.from == other.from || edge.to == other.to)
                continue;
            const auto crossed = [&](const auto& positions)
            { return (positions[edge.from] < positions[other.from]) != (positions[edge.to] < positions[other.to]); };
            originalCrossings += crossed(originalPosition);
            candidateCrossings += crossed(orderPosition);
        }
    }
    void Corridors()
    {
        if (cursor == graph->edges.size())
        {
            if (graph->family == NativeDiagramFamily::Flowchart && graph->groups.empty() && ! hasNotes && ! hasCardinality)
                for (std::size_t row = 0u; ! hasDenseRoutes && row < graph->nodes.size(); ++row)
                    hasDenseRoutes = denseRanks[row] && labeledRanks[row];
            Then(Stage::Ports);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        if (edge.relation == FlowchartRelation::Note || plan->edges[index].route != FlowchartRoute::Forward || rank[edge.to] != rank[edge.from] + 1u)
            return;
        const auto row    = rank[edge.from];
        labeledRanks[row] = labeledRanks[row] || ! edge.label.empty();
        if (outgoing[edge.from] > 1u && incoming[edge.to] > 1u)
        {
            denseRanks[row] = true;
            compactRouting  = false;
        }
    }
    void Ports()
    {
        if (cursor == graph->edges.size())
        {
            Then(Stage::Rows);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        if (edge.relation == FlowchartRelation::Note)
            return;
        auto& placed = plan->edges[index];
        if (routeCycles && placed.route == FlowchartRoute::Self && SupportsSeparatePorts(graph->nodes[edge.from].shape))
        {
            startPort[index]     = ++loopCount[edge.from];
            laneOffset[index]    = loopWidth[edge.from] + 20.0;
            loopWidth[edge.from] = laneOffset[index] + (edge.label.empty() ? Margin : Cross(edgeLabels[index]) + 2.0 * Margin);
            return;
        }
        const auto back     = placed.route == FlowchartRoute::Back;
        const auto parallel = std::ranges::count_if(graph->edges, [&](const auto& other) { return other.from == edge.from && other.to == edge.to; }) > 1;
        const auto row      = rank[edge.from];
        const bool adjacent = ! parallel && graph->groups.empty() && ! hasNotes && placed.route == FlowchartRoute::Forward && rank[edge.to] == row + 1u;
        // Use the separate approach lanes where a dense rank needs room for labels.
        // Unlabeled joins keep the existing direct corridors and rank ordering.
        placed.separateCrossings = adjacent && hasDenseRoutes && denseRanks[row] && labeledRanks[row] && FlatAttachmentSide(graph->nodes[edge.from].shape) &&
                                   FlatAttachmentSide(graph->nodes[edge.to].shape);
        if (relationshipAttachments && (compactRouting || routeCycles || hasCardinality || placed.separateCrossings))
        {
            const auto reserve = [&](std::size_t node, std::size_t side, FlowchartSize label)
            {
                auto& slots       = relationshipAttachments->sides[node][side];
                const auto width  = std::max(routeCycles ? 10.0 : PortGap, Cross(label) + Margin);
                const auto offset = slots.width + width / 2.0;
                slots.width += width;
                slots.labelWidth = std::max(slots.labelWidth, Cross(label));
                ++slots.count;
                return offset;
            };
            if (hasCardinality || (routeCycles ? SupportsSeparatePorts(graph->nodes[edge.from].shape) : FlatAttachmentSide(graph->nodes[edge.from].shape)))
                relationshipAttachments->ports[index].from = reserve(edge.from, back ? 0u : 1u, fromCardinalities[index]);
            if (hasCardinality || (routeCycles ? SupportsSeparatePorts(graph->nodes[edge.to].shape) : FlatAttachmentSide(graph->nodes[edge.to].shape)))
                relationshipAttachments->ports[index].to = reserve(edge.to, back ? 1u : 0u, toCardinalities[index]);
        }
        direct[index]        = alignedPairs || (adjacent && (routeCycles || placed.separateCrossings || edge.label.empty() || ! denseRanks[row]));
        const auto groupMask = graph->nodes[edge.from].groupMask;
        // Keep authored bundles in their reserved lanes. In horizontal cyclic
        // graphs a measured label can follow a clear long-axis corridor.
        const bool nearbyReturn = back && row > rank[edge.to] && row - rank[edge.to] <= 2u;
        const bool localReturn  = routeCycles && back && (nearbyReturn || horizontal) && edge.style != FlowchartLineStyle::Invisible &&
                                  SupportsSeparatePorts(graph->nodes[edge.from].shape) && SupportsSeparatePorts(graph->nodes[edge.to].shape);
        const bool forwardSkip  = graph->family == NativeDiagramFamily::Flowchart && ! hasNotes && ! direct[index] && placed.route == FlowchartRoute::Forward &&
                                  (edge.label.empty() || (routeCycles && horizontal)) && groupMask == graph->nodes[edge.to].groupMask &&
                                  (groupMask != 0u || rank[edge.to] > row + 1u);
        canShorten[index]       = ! parallel && (localReturn || forwardSkip);
        if (placed.separateCrossings)
        {
            startPort[index]       = ++after[row];
            endPort[index]         = ++denseArrivals[row];
            denseArrivalDepth[row] = Margin + static_cast<double>(endPort[index]) * PortGap;
        }
        else if (compactRouting && direct[index])
        {
            startPort[index] = endPort[index] = 1u;
            after[rank[edge.from]]            = std::max(after[rank[edge.from]], std::size_t{1u});
            before[rank[edge.to]]             = std::max(before[rank[edge.to]], std::size_t{1u});
        }
        else if (compactRouting)
        {
            // Long routes still need unique horizontal levels at each end;
            // sharing those would merge unrelated paths in an outer lane.
            startPort[index] = after[rank[edge.from]] = std::max(after[rank[edge.from]], std::size_t{1u}) + 1u;
            endPort[index] = before[rank[edge.to]] = std::max(before[rank[edge.to]], std::size_t{1u}) + 1u;
        }
        else
        {
            startPort[index] = back ? ++before[rank[edge.from]] : ++after[rank[edge.from]];
            endPort[index]   = back ? ++after[rank[edge.to]] : ++before[rank[edge.to]];
        }
        if (direct[index] && ! edge.label.empty())
        {
            // Work in the major axis: LR/RL labels need their measured width,
            // TB/BT labels need their height. Endpoint cardinalities keep their
            // own space beside the boxes instead of competing with the label.
            rowLabelGap[rank[edge.from]] = std::max(rowLabelGap[rank[edge.from]],
                                                    Major(edgeLabels[index]) + Major(fromCardinalities[index]) + Major(toCardinalities[index]) + 2.0 * Margin);
            // Adjacent fan labels lie halfway between their attachments. Their
            // centers therefore need twice the measured cross-axis space at
            // the sibling boxes. Keep box sizes independent of label lengths.
            nodeGap = std::max(nodeGap, 2.0 * Cross(edgeLabels[index]) + 2.0 * Margin);
            if (placed.separateCrossings)
            {
                const auto height     = Major(edgeLabels[index]) + Margin;
                denseLabelHeight[row] = std::max(denseLabelHeight[row], height);
                if (incoming[edge.to] > 2u)
                {
                    denseLabelOffset[index] = denseLabelFallback[row];
                    denseLabelFallback[row] += height;
                }
            }
        }
        if (direct[index])
            return;
        const auto position = [&](std::size_t node)
        {
            return (static_cast<double>(useOrdering ? orderPosition[node] : originalPosition[node]) + .5) /
                   static_cast<double>(std::max(std::size_t{1u}, rowCount[rank[node]]));
        };
        const bool left  = back || ((ranksBalanced || (routeCycles && horizontal)) && position(edge.from) + position(edge.to) < 1.0);
        leftRoute[index] = left;
        laneWidth[index] = edge.label.empty() ? PortGap : std::max(PortGap, Cross(edgeLabels[index]) + Margin);
        std::array<std::uint64_t, RankWords> occupied{};
        if (edge.label.empty())
        {
            const auto first = std::min(rank[edge.from], rank[edge.to]);
            const auto last  = std::max(rank[edge.from], rank[edge.to]);
            for (auto coveredRank = first; coveredRank <= last; ++coveredRank)
                occupied[coveredRank / 64u] |= std::uint64_t{1u} << (coveredRank % 64u);
            for (std::size_t slot = 0u; slot < laneCount; ++slot)
            {
                if (! laneSlotReusable[slot] || laneSlotLeft[slot] != left)
                    continue;
                bool overlap{};
                for (std::size_t word = 0u; word < RankWords; ++word)
                    overlap = overlap || (laneRanks[slot][word] & occupied[word]) != 0u;
                if (overlap)
                    continue;
                for (std::size_t word = 0u; word < RankWords; ++word)
                    laneRanks[slot][word] |= occupied[word];
                laneOffset[index] = laneSlotOffset[slot];
                return;
            }
        }
        auto& sideWidth             = left ? leftWidth : rightWidth;
        laneOffset[index]           = sideWidth;
        laneSlotOffset[laneCount]   = sideWidth;
        laneSlotLeft[laneCount]     = left;
        laneSlotReusable[laneCount] = edge.label.empty();
        laneRanks[laneCount++]      = occupied;
        sideWidth += laneWidth[index];
    }
    void Rows()
    {
        if (cursor == graph->nodes.size())
        {
            if (alignedGroups)
            {
                double width{};
                for (std::size_t group = 0u; group < graph->groups.size(); ++group)
                    width += groupColumnWidth[group] + (group ? nodeGap : 0.0);
                rowWidth[0u] = rowWidth[1u] = bandWidth = width;
            }
            bandLeft = Margin + leftWidth;
            if (bandLeft + bandWidth + rightWidth + 2.0 * Margin > MaximumExtent)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            Then(Stage::RowPositions);
            return;
        }
        const auto index = cursor++;
        const auto row   = rank[index];
        auto& bounds     = plan->nodes[index].bounds;
        if (relationshipAttachments)
            for (const auto& side : relationshipAttachments->sides[index])
                if (side.count > 1u)
                    bounds.width = std::max(bounds.width, side.width + side.labelWidth + 2.0 * Margin);
        if (loopCount[index])
            bounds.height = std::max(bounds.height, 2.0 * (static_cast<double>(loopCount[index]) * 9.0 + Margin));
        const auto shape = plan->nodes[index].shape;
        if (routeCycles && (shape == FlowchartShape::Circle || shape == FlowchartShape::DoubleCircle))
            bounds.width = bounds.height = std::max(bounds.width, bounds.height);
        rowWidth[row] += (rowWidth[row] ? nodeGap : 0.0) + bounds.width + loopWidth[index];
        rowHeight[row] = std::max(rowHeight[row], bounds.height);
        bandWidth      = std::max(bandWidth, rowWidth[row]);
        maximumRank    = std::max(maximumRank, row);
    }
    void RowPositions()
    {
        if (cursor > maximumRank)
        {
            Then(Stage::NodesPosition);
            return;
        }
        const auto row = cursor++;
        rowTop[row]    = rowY + static_cast<double>(before[row]) * PortGap;
        const auto gap = std::max({RankGap, rowLabelGap[row], denseArrivalDepth[row] + denseLabelHeight[row] + denseLabelFallback[row] + Margin});
        rowY           = rowTop[row] + rowHeight[row] + static_cast<double>(after[row]) * PortGap + gap;
        if (rowTop[row] + rowHeight[row] + Margin > MaximumExtent)
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        rowCursor[row] = bandLeft + (bandWidth - rowWidth[row]) / 2.0;
    }
    void NodesPosition()
    {
        if (cursor == plan->nodes.size())
        {
            // A single two-rank group with one external sibling cannot use
            // independently centered rows: the group envelope then covers the
            // sibling. Align the two members in a column beside that sibling.
            // Keep model order/indices intact and leave all other topologies
            // to the general collision-checked router.
            if (graph->groups.size() == 1u && graph->groups[0u].parentMask == 0u && graph->nodes.size() == 3u && maximumRank == 1u && ! hasNotes)
            {
                std::size_t outsider = NoIndex, upper = NoIndex, lower = NoIndex;
                for (std::size_t i = 0u; i < graph->nodes.size(); ++i)
                {
                    if (graph->nodes[i].groupMask == 0u && rank[i] == 0u && outsider == NoIndex)
                        outsider = i;
                    else if (graph->nodes[i].groupMask == 1u && rank[i] == 0u && upper == NoIndex)
                        upper = i;
                    else if (graph->nodes[i].groupMask == 1u && rank[i] == 1u && lower == NoIndex)
                        lower = i;
                }
                if (outsider != NoIndex && upper != NoIndex && lower != NoIndex)
                {
                    const auto column     = bandLeft + plan->nodes[outsider].bounds.width + nodeGap + 16.0;
                    const auto groupWidth = std::max({plan->nodes[upper].bounds.width, plan->nodes[lower].bounds.width, Cross(groupLabels[0u])});
                    if (column + groupWidth + rightWidth + Margin + 8.0 > MaximumExtent)
                    {
                        Fail(FlowchartLayoutIssue::DiagramExtent);
                        return;
                    }
                    for (const auto index : {outsider, upper, lower})
                    {
                        auto& node   = plan->nodes[index];
                        const auto x = index == outsider ? bandLeft : column;
                        node.label.x += x - node.bounds.x;
                        node.bounds.x = x;
                    }
                    bandWidth = column - bandLeft + groupWidth + 8.0;
                }
            }
            Then(hasNotes ? Stage::NotePositions : Stage::GroupPositions);
            return;
        }
        const auto position = cursor++;
        const auto index    = alignedGroups                                     ? groupColumns[position]
                              : alignedPairs && position >= graph->edges.size() ? pairTargets[position - graph->edges.size()]
                              : useOrdering                                     ? orderedNodes[position]
                                                                                : position;
        auto& node          = plan->nodes[index];
        if (useOrdering)
        {
            originalX[index] = bandLeft + (bandWidth - rowWidth[rank[index]]) / 2.0;
            for (std::size_t prior = 0u; prior < index; ++prior)
                if (rank[prior] == rank[index])
                    originalX[index] += plan->nodes[prior].bounds.width + loopWidth[prior] + nodeGap;
        }
        node.rank     = rank[index];
        node.bounds.x = rowCursor[node.rank];
        node.bounds.y = rowTop[node.rank] + (rowHeight[node.rank] - node.bounds.height) / 2.0;
        rowCursor[node.rank] += (alignedGroups ? groupColumnWidth[position % graph->groups.size()] : node.bounds.width + loopWidth[index]) + nodeGap;
        node.label = {node.bounds.x + (node.bounds.width - Cross(nodeLabels[index])) / 2.0,
                      node.bounds.y + (node.bounds.height - Major(nodeLabels[index])) / 2.0,
                      Cross(nodeLabels[index]),
                      Major(nodeLabels[index])};
    }
    void NotePositions()
    {
        if (cursor == graph->nodes.size())
        {
            Then(Stage::NoteCollision);
            return;
        }
        const auto index   = cursor++;
        const auto& source = graph->nodes[index];
        if (source.shape != FlowchartShape::Note || source.noteTarget == MarkdownNoNode)
            return;
        auto& note         = plan->nodes[index];
        const auto& target = plan->nodes[source.noteTarget];
        if (! horizontal)
        {
            note.bounds.x = source.noteLeft ? target.bounds.x - note.bounds.width - 12.0 : target.bounds.x + target.bounds.width + 12.0;
            note.bounds.y = target.bounds.y + (target.bounds.height - note.bounds.height) / 2.0;
        }
        else
        {
            const bool forward = (graph->direction == FlowchartDirection::LeftRight) != source.noteLeft;
            note.bounds.y      = forward ? target.bounds.y + target.bounds.height + 12.0 : target.bounds.y - note.bounds.height - 12.0;
            note.bounds.x      = target.bounds.x + (target.bounds.width - note.bounds.width) / 2.0;
        }
        note.label = {note.bounds.x + (note.bounds.width - Cross(nodeLabels[index])) / 2.0,
                      note.bounds.y + (note.bounds.height - Major(nodeLabels[index])) / 2.0,
                      Cross(nodeLabels[index]),
                      Major(nodeLabels[index])};
    }
    void NoteCollision()
    {
        if (cursor == graph->nodes.size())
        {
            Then(Stage::GroupPositions);
            return;
        }
        const auto index = cursor++;
        if (graph->nodes[index].shape != FlowchartShape::Note)
            return;
        const auto& note = plan->nodes[index].bounds;
        for (std::size_t other = 0u; other < plan->nodes.size(); ++other)
        {
            if (other == index)
                continue;
            const auto& bounds = plan->nodes[other].bounds;
            if (note.x < bounds.x + bounds.width && bounds.x < note.x + note.width && note.y < bounds.y + bounds.height && bounds.y < note.y + note.height)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
        }
    }
    void GroupPositions()
    {
        if (cursor == graph->groups.size())
        {
            Then(Stage::Routes);
            return;
        }
        const auto index = graph->groups.size() - ++cursor;
        const auto bit   = static_cast<std::uint16_t>(1u << index);
        double left{}, top{}, right{}, bottom{};
        bool any{};
        const auto include = [&](const FlowchartRect& rect)
        {
            if (! any)
            {
                left   = rect.x;
                top    = rect.y;
                right  = rect.x + rect.width;
                bottom = rect.y + rect.height;
                any    = true;
                return;
            }
            left   = std::min(left, rect.x);
            top    = std::min(top, rect.y);
            right  = std::max(right, rect.x + rect.width);
            bottom = std::max(bottom, rect.y + rect.height);
        };
        for (std::size_t node = 0u; node < graph->nodes.size(); ++node)
            if (graph->nodes[node].groupMask & bit)
                include(plan->nodes[node].bounds);
        for (std::size_t child = index + 1u; child < graph->groups.size(); ++child)
            if (graph->groups[child].parentMask & bit)
                include(plan->groups[child].bounds);
        if (! any)
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        const auto title = groupLabels[index];
        const auto width = std::max(right - left + 16.0, Cross(title) + 16.0);
        auto& result     = plan->groups[index];
        result.bounds    = {left - 8.0, top - Major(title) - 16.0, width, bottom - top + Major(title) + 24.0};
        result.label     = {result.bounds.x + 8.0, result.bounds.y + 4.0, Cross(title), Major(title)};
        for (std::size_t node = 0u; node < graph->nodes.size(); ++node)
        {
            const auto& other = plan->nodes[node].bounds;
            if (! (graph->nodes[node].groupMask & bit) && result.bounds.x < other.x + other.width && other.x < result.bounds.x + result.bounds.width &&
                result.bounds.y < other.y + other.height && other.y < result.bounds.y + result.bounds.height)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
        }
        for (std::size_t other = index + 1u; other < graph->groups.size(); ++other)
        {
            const auto& bounds = plan->groups[other].bounds;
            if (! (graph->groups[other].parentMask & bit) && result.bounds.x < bounds.x + bounds.width && bounds.x < result.bounds.x + result.bounds.width &&
                result.bounds.y < bounds.y + bounds.height && bounds.y < result.bounds.y + result.bounds.height)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
        }
    }
    void PlaceLoop(std::size_t index, const FlowchartPlacedNode& node)
    {
        const auto& edge = graph->edges[index];
        auto& placed     = plan->edges[index];
        const auto mid   = node.bounds.y + node.bounds.height / 2.0;
        const auto gap   = 9.0 * static_cast<double>(startPort[index]);
        const auto right = node.bounds.x + node.bounds.width;
        const auto port  = right - AttachmentInset(node.shape, node.bounds.height / 2.0, node.bounds.width / 2.0, gap);
        const auto outer = right + laneOffset[index];
        const FlowchartPoint first{port, mid - gap}, last{port, mid + gap};
        placed.path = {{first, first, {outer, first.y}, {outer, last.y}, last, last}};
        if (useOrdering && ! restoringRoutes)
        {
            originalPaths[index] = placed.path;
            for (auto& point : originalPaths[index])
                point.x += originalX[edge.from] - node.bounds.x;
        }
        placed.relation = edge.relation;
        placed.style    = edge.style;
        placed.hasArrow = edge.arrow;
        const auto tip  = edge.markerAtStart ? first : last;
        placed.arrow    = {{tip, {tip.x + Margin, tip.y - 4.0}, {tip.x + Margin, tip.y + 4.0}}};
        placed.hasLabel = ! edge.label.empty();
        placed.label    = {outer + 4.0, mid - Major(edgeLabels[index]) / 2.0, Cross(edgeLabels[index]), Major(edgeLabels[index])};
    }
    void Routes()
    {
        if (cursor == plan->edges.size())
        {
            Then(useOrdering && ! restoringRoutes ? Stage::RouteCompare : AfterRouting());
            return;
        }
        const auto index       = cursor++;
        auto& placed           = plan->edges[index];
        const auto& edge       = graph->edges[index];
        const auto& from       = plan->nodes[edge.from];
        const auto& to         = plan->nodes[edge.to];
        placed.bridgeCrossings = routeCycles;
        if (routeCycles && placed.route == FlowchartRoute::Self && SupportsSeparatePorts(from.shape))
        {
            PlaceLoop(index, from);
            return;
        }
        if (edge.relation == FlowchartRelation::Note)
        {
            const auto left = graph->nodes[edge.to].noteLeft;
            FlowchartPoint first{}, last{};
            if (! horizontal)
            {
                first = {left ? from.bounds.x : from.bounds.x + from.bounds.width, from.bounds.y + from.bounds.height / 2.0};
                last  = {left ? to.bounds.x + to.bounds.width : to.bounds.x, to.bounds.y + to.bounds.height / 2.0};
            }
            else
            {
                const bool forward = (graph->direction == FlowchartDirection::LeftRight) != left;
                first              = {from.bounds.x + from.bounds.width / 2.0, forward ? from.bounds.y + from.bounds.height : from.bounds.y};
                last               = {to.bounds.x + to.bounds.width / 2.0, forward ? to.bounds.y : to.bounds.y + to.bounds.height};
            }
            placed.path     = {first, first, first, last, last, last};
            placed.relation = edge.relation;
            placed.style    = edge.style;
            return;
        }
        const auto back       = placed.route == FlowchartRoute::Back;
        const auto first      = back ? rowTop[from.rank] - static_cast<double>(startPort[index]) * PortGap
                                     : rowTop[from.rank] + rowHeight[from.rank] + static_cast<double>(startPort[index]) * PortGap;
        const auto last       = back ? rowTop[to.rank] + rowHeight[to.rank] + static_cast<double>(endPort[index]) * PortGap
                                     : rowTop[to.rank] - static_cast<double>(endPort[index]) * PortGap;
        const auto attachment = [&](const auto& node, std::size_t nodeIndex, std::size_t sideIndex, bool source)
        {
            if (! relationshipAttachments)
                return node.bounds.x + node.bounds.width / 2.0;
            const auto& side  = relationshipAttachments->sides[nodeIndex][sideIndex];
            const auto& ports = relationshipAttachments->ports[index];
            auto offset       = source ? ports.from : ports.to;
            if (offset == 0.0)
                return node.bounds.x + node.bounds.width / 2.0;
            if (side.count > 1u && (compactRouting || routeCycles || placed.separateCrossings))
            {
                const auto opposite = source ? edge.to : edge.from;
                const auto center   = [&](std::size_t nodeId)
                {
                    const auto& bounds = plan->nodes[nodeId].bounds;
                    return bounds.x + bounds.width / 2.0;
                };
                std::size_t preceding{};
                for (std::size_t other = 0u; other < graph->edges.size(); ++other)
                {
                    const auto& candidate = graph->edges[other];
                    const bool otherBack  = plan->edges[other].route == FlowchartRoute::Back;
                    const bool departs    = (source || routeCycles) && candidate.from == nodeIndex && (otherBack ? 0u : 1u) == sideIndex &&
                                            relationshipAttachments->ports[other].from != 0.0;
                    const bool arrives    = (! source || routeCycles) && candidate.to == nodeIndex && (otherBack ? 1u : 0u) == sideIndex &&
                                            relationshipAttachments->ports[other].to != 0.0;
                    if (! departs && ! arrives)
                        continue;
                    const auto target = departs ? candidate.to : candidate.from;
                    // A return lane on the left gets the first port; the
                    // remaining slots follow the order of the opposite nodes.
                    const auto order = routeCycles && otherBack ? -1.0 : center(target);
                    const auto own   = routeCycles && back ? -1.0 : center(opposite);
                    if (std::pair{order, other} < std::pair{own, index})
                        ++preceding;
                }
                offset = (static_cast<double>(preceding) + .5) * (routeCycles ? 10.0 : PortGap);
            }
            return node.bounds.x + (side.count > 1u ? (node.bounds.width - side.width) / 2.0 + offset : node.bounds.width / 2.0);
        };
        auto fromX               = attachment(from, edge.from, back ? 0u : 1u, true);
        auto toX                 = attachment(to, edge.to, back ? 1u : 0u, false);
        const bool mayStraighten = ! placed.separateCrossings || (routeCycles && edge.label.empty());
        if ((compactRouting || routeCycles) && direct[index] && relationshipAttachments && mayStraighten)
        {
            // Keep the shared ports fixed and move an unshared attachment onto
            // the opposite port when both faces admit a straight route.
            const auto admits = [](const FlowchartPlacedNode& node, double x) noexcept
            { return FlatAttachmentSide(node.shape) && x >= node.bounds.x + Margin && x <= node.bounds.x + node.bounds.width - Margin; };
            const auto soleSource = relationshipAttachments->sides[edge.from][1u].count == 1u;
            const auto soleTarget = relationshipAttachments->sides[edge.to][0u].count == 1u;
            if (soleSource && admits(from, toX))
                fromX = toX;
            else if (soleTarget && admits(to, fromX))
                toX = fromX;
        }
        // Adjacent ranks have a measured, empty label corridor. Long/back and
        // parallel routes retain their separate exterior lanes.
        const auto fromInset =
            routeCycles ? AttachmentInset(from.shape, from.bounds.width / 2.0, from.bounds.height / 2.0, fromX - (from.bounds.x + from.bounds.width / 2.0))
                        : 0.0;
        const auto toInset =
            routeCycles ? AttachmentInset(to.shape, to.bounds.width / 2.0, to.bounds.height / 2.0, toX - (to.bounds.x + to.bounds.width / 2.0)) : 0.0;
        const auto start       = back ? from.bounds.y + fromInset : from.bounds.y + from.bounds.height - fromInset;
        const auto end         = back ? to.bounds.y + to.bounds.height - toInset : to.bounds.y + toInset;
        const auto cross       = direct[index]      ? toX
                                 : leftRoute[index] ? Margin + leftWidth - laneOffset[index] - laneWidth[index]
                                                    : bandLeft + bandWidth + Margin + laneOffset[index];
        placed.path            = {{{fromX, start}, {fromX, first}, {cross, first}, {cross, last}, {toX, last}, {toX, end}}};
        const auto labelMiddle = routeCycles && direct[index] && from.shape == FlowchartShape::Diamond
                                     ? (rowTop[from.rank] + rowHeight[from.rank] + static_cast<double>(after[from.rank]) * PortGap + rowTop[to.rank] -
                                        static_cast<double>(before[to.rank]) * PortGap) /
                                           2.0
                                     : (first + last) / 2.0;
        // A straight unlabeled route needs no intermediate lane, even in a
        // dense rank. Keep the separately reserved lane for crossing routes.
        const bool splitLanes = placed.separateCrossings && (! routeCycles || ! edge.label.empty() || fromX != toX);
        if (splitLanes)
        {
            // Departing and arriving segments occupy separate bands. Cross
            // the rank between their port columns, with reverse approaches
            // biased toward opposite sides of the corridor.
            const auto row          = from.rank;
            const auto departureEnd = rowTop[row] + rowHeight[row] + static_cast<double>(after[row]) * PortGap;
            const auto arrival      = departureEnd + Margin + static_cast<double>(endPort[index]) * PortGap;
            const auto offset       = std::copysign(std::min(std::abs(fromX - toX) / 4.0, 12.0), toX - fromX);
            const auto column       = (fromX + toX) / 2.0 + offset;
            placed.path             = {{{fromX, start}, {fromX, first}, {column, first}, {column, arrival}, {toX, arrival}, {toX, end}}};
        }
        else if (direct[index] && (compactRouting || routeCycles || ! edge.label.empty()))
            placed.path = {{{fromX, start}, {fromX, labelMiddle}, {fromX, labelMiddle}, {toX, labelMiddle}, {toX, labelMiddle}, {toX, end}}};
        if (useOrdering && ! restoringRoutes)
        {
            auto& original     = originalPaths[index];
            original           = placed.path;
            const auto oldFrom = originalX[edge.from] + fromX - from.bounds.x;
            const auto oldTo   = originalX[edge.to] + toX - to.bounds.x;
            original[0u].x = original[1u].x = oldFrom;
            original[4u].x = original[5u].x = oldTo;
            if (splitLanes)
            {
                const auto offset = std::copysign(std::min(std::abs(oldFrom - oldTo) / 4.0, 12.0), oldTo - oldFrom);
                original[2u].x = original[3u].x = (oldFrom + oldTo) / 2.0 + offset;
            }
            else if (direct[index])
            {
                original[2u].x = compactRouting || routeCycles || ! edge.label.empty() ? oldFrom : oldTo;
                original[3u].x = oldTo;
            }
        }
        placed.relation        = edge.relation;
        placed.style           = edge.style;
        placed.erFrom          = edge.erFrom;
        placed.erTo            = edge.erTo;
        placed.hasArrow        = edge.arrow;
        const auto markerX     = edge.markerAtStart ? fromX : toX;
        const auto markerY     = edge.markerAtStart ? start : end;
        const auto markerSign  = back != edge.markerAtStart ? 1.0 : -1.0;
        const auto base        = markerY + markerSign * Margin;
        placed.arrow           = {{{markerX, markerY}, {markerX - 4.0, base}, {markerX + 4.0, base}}};
        const auto middle      = markerY + markerSign * 6.0;
        const auto diamondTail = markerY + markerSign * 12.0;
        placed.diamond         = {{{markerX, markerY}, {markerX - 4.0, middle}, {markerX, diamondTail}, {markerX + 4.0, middle}}};
        placed.hasLabel        = ! edge.label.empty();
        placed.label           = {direct[index] ? (fromX + toX - Cross(edgeLabels[index])) / 2.0 : cross + 4.0,
                                  labelMiddle - Major(edgeLabels[index]) / 2.0,
                                  Cross(edgeLabels[index]),
                                  Major(edgeLabels[index])};
        const auto fromSize = fromCardinalities[index], toSize = toCardinalities[index];
        placed.fromCardinality = {fromX + 4.0, start + (back ? -Major(fromSize) - 2.0 : 2.0), Cross(fromSize), Major(fromSize)};
        placed.toCardinality   = {toX + 4.0, end + (back ? 2.0 : -Major(toSize) - 2.0), Cross(toSize), Major(toSize)};
    }
    static std::size_t ProperCrossings(const std::array<FlowchartPoint, 6u>& first, const std::array<FlowchartPoint, 6u>& second) noexcept
    {
        std::size_t result{};
        for (std::size_t a = 1u; a < first.size(); ++a)
            for (std::size_t b = 1u; b < second.size(); ++b)
            {
                const auto p = first[a - 1u], q = first[a], r = second[b - 1u], s = second[b];
                const bool verticalA = p.x == q.x, verticalB = r.x == s.x;
                if (verticalA == verticalB)
                    continue;
                const auto v = verticalA ? p : r, ve = verticalA ? q : s;
                const auto h = verticalA ? r : p, he = verticalA ? s : q;
                result += v.x > std::min(h.x, he.x) && v.x < std::max(h.x, he.x) && h.y > std::min(v.y, ve.y) && h.y < std::max(v.y, ve.y);
            }
        return result;
    }
    void CompareRoutes()
    {
        if (cursor == plan->edges.size())
        {
            if (candidateRouteCrossings < originalRouteCrossings)
                Then(AfterRouting());
            else
            {
                restoringRoutes = true;
                Then(Stage::RestoreNodes);
            }
            return;
        }
        const auto index = cursor++;
        for (std::size_t prior = 0u; prior < index; ++prior)
        {
            originalRouteCrossings += ProperCrossings(originalPaths[index], originalPaths[prior]);
            candidateRouteCrossings += ProperCrossings(plan->edges[index].path, plan->edges[prior].path);
        }
    }
    void RestoreNodes()
    {
        if (cursor == plan->nodes.size())
        {
            Then(Stage::Routes);
            return;
        }
        const auto index = cursor++;
        auto& node       = plan->nodes[index];
        node.label.x += originalX[index] - node.bounds.x;
        node.bounds.x = originalX[index];
    }
    Stage AfterRouting() const noexcept
    {
        if (hasDenseRoutes)
            return Stage::DenseLabels;
        return canShorten.any() || (horizontal && routeCycles) ? Stage::ShortenRoutes : Stage::TransformNodes;
    }
    bool FeedbackPathClear(std::size_t index, const Connector& path, bool denseJoin = false) const noexcept
    {
        const auto& edge = graph->edges[index];
        for (std::size_t leg = 1u; leg < path.size(); ++leg)
        {
            const auto segment = SegmentBounds(path[leg - 1u], path[leg]);
            if (segment.width == 0.0 && segment.height == 0.0)
                continue;
            for (std::size_t node = 0u; node < plan->nodes.size(); ++node)
            {
                // Only the perpendicular approach may be inside the bounding
                // rectangle of its own curved or sloped attachment face.
                if ((leg == 1u && node == edge.from) || (leg + 1u == path.size() && node == edge.to))
                    continue;
                if (Touches(segment, plan->nodes[node].bounds, FeedbackClearance))
                    return false;
            }
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            {
                const auto& route = plan->edges[other];
                if (other == index || route.style == FlowchartLineStyle::Invisible)
                    continue;
                const bool labelPlaced = route.hasLabel && (! denseJoin || ! route.separateCrossings || other < index);
                if ((labelPlaced && Touches(segment, route.label, FeedbackClearance)) || TouchesConnector(segment, route.path, FeedbackClearance))
                    return false;
            }
        }
        return true;
    }
    bool FeedbackLabelClear(std::size_t index, FlowchartRect label) const noexcept
    {
        if (label.x < Margin || label.x + label.width > bandLeft + bandWidth + rightWidth + Margin ||
            std::ranges::any_of(plan->nodes, [&](const auto& node) { return Touches(label, node.bounds, FeedbackClearance); }))
            return false;
        for (std::size_t other = 0u; other < plan->edges.size(); ++other)
        {
            const auto& route = plan->edges[other];
            if (other != index && route.style != FlowchartLineStyle::Invisible &&
                ((route.hasLabel && Touches(label, route.label, FeedbackClearance)) || TouchesConnector(label, route.path, FeedbackClearance)))
                return false;
        }
        return true;
    }
    void ShortenFeedback(std::size_t index)
    {
        const auto& model = graph->edges[index];
        auto& edge        = plan->edges[index];
        const auto& from  = plan->nodes[model.from];
        const auto& to    = plan->nodes[model.to];
        const auto first = edge.path[1u].y, last = edge.path[4u].y;
        if (first <= last || (edge.hasLabel && first - last < edge.label.height + 2.0 * Margin))
            return;

        const auto portRange = [&](std::size_t node, bool top, double side)
        {
            const auto& rect  = plan->nodes[node].bounds;
            const auto center = side * (rect.x + rect.width / 2.0);
            auto inner        = center;
            for (std::size_t peer = 0u; peer < plan->edges.size(); ++peer)
            {
                const auto& route = plan->edges[peer];
                if (peer == index || route.route == FlowchartRoute::Self || route.style == FlowchartLineStyle::Invisible)
                    continue;
                const auto& connection = graph->edges[peer];
                const bool back        = route.route == FlowchartRoute::Back;
                if (connection.from == node && back == top)
                    inner = std::max(inner, side * route.path.front().x + 10.0);
                if (connection.to == node && back != top)
                    inner = std::max(inner, side * route.path.back().x + 10.0);
            }
            return std::pair{inner, center + rect.width / 2.0 - Margin};
        };
        const auto attachment = [](const FlowchartPlacedNode& node, double x, bool top)
        {
            const auto& rect = node.bounds;
            const auto half  = rect.width / 2.0;
            const auto inset = AttachmentInset(node.shape, half, rect.height / 2.0, x - rect.x - half);
            return FlowchartPoint{x, top ? rect.y + inset : rect.y + rect.height - inset};
        };
        const auto original = ConnectorCost(edge.path);
        auto best           = original;
        for (const auto side : {-1.0, 1.0})
        {
            const auto source = portRange(model.from, true, side);
            const auto target = portRange(model.to, false, side);
            if (source.first > source.second || target.first > target.second)
                continue;

            auto flank = std::max(source.first, target.first);
            for (const auto& node : plan->nodes)
                if (node.bounds.y - FeedbackClearance < first && node.bounds.y + node.bounds.height + FeedbackClearance > last)
                    flank = std::max(flank, side * (node.bounds.x + (side > 0.0 ? node.bounds.width : 0.0)) + FeedbackClearance + 1.0);

            // A shared port column can be straight. The flank clears the
            // boxes in the rank span when neither port column is available.
            for (const auto lane : {source.first, target.first, flank})
            {
                const auto cross = side * lane;
                if (cross < Margin || cross > bandLeft + bandWidth + rightWidth + Margin)
                    continue;
                const auto fromX = side * std::clamp(lane, source.first, source.second);
                const auto toX   = side * std::clamp(lane, target.first, target.second);
                const Connector candidate{
                    {attachment(from, fromX, true), {fromX, first}, {cross, first}, {cross, last}, {toX, last}, attachment(to, toX, false)}};
                const auto cost = ConnectorCost(candidate);
                if (cost >= best || cost.second >= original.second || ! FeedbackPathClear(index, candidate))
                    continue;

                auto label = edge.label;
                if (edge.hasLabel)
                {
                    bool found{};
                    const auto travel = first - last - label.height - 2.0 * Margin;
                    for (const auto position : {.5, .25, .75})
                    {
                        label.y = last + Margin + position * travel;
                        for (const auto labelSide : {side, -side})
                        {
                            label.x = cross + (labelSide > 0.0 ? FeedbackClearance : -FeedbackClearance - label.width);
                            if ((found = FeedbackLabelClear(index, label)))
                                break;
                        }
                        if (found)
                            break;
                    }
                    if (! found)
                        continue;
                }
                const auto oldTip = model.markerAtStart ? edge.path.front() : edge.path.back();
                const auto newTip = model.markerAtStart ? candidate.front() : candidate.back();
                for (auto& point : edge.arrow)
                    Shift(point, {newTip.x - oldTip.x, newTip.y - oldTip.y});
                edge.path  = candidate;
                edge.label = label;
                best       = cost;
            }
        }
    }
    void RefineHorizontalCorridor(std::size_t index)
    {
        auto& edge        = plan->edges[index];
        const auto first  = edge.path[1u];
        const auto last   = edge.path[4u];
        const auto low    = std::min(first.y, last.y);
        const auto high   = std::max(first.y, last.y);
        const auto left   = Margin;
        const auto right  = bandLeft + bandWidth + rightWidth + Margin;
        const auto center = (first.x + last.x) / 2.0;
        if (high <= low || (edge.hasLabel && high - low < edge.label.height + 2.0 * Margin))
            return;

        // Work in rank coordinates. Only boxes in this rank span remove
        // tracks; turns are checked separately against the same obstacles.
        std::array<std::pair<double, double>, Nodes + Edges> blocked;
        std::size_t blockedCount{};
        const auto block = [&](FlowchartRect box)
        {
            if (box.y - FeedbackClearance < high && box.y + box.height + FeedbackClearance > low)
                blocked[blockedCount++] = {box.x - FeedbackClearance - 1.0, box.x + box.width + FeedbackClearance + 1.0};
        };
        for (const auto& node : plan->nodes)
            block(node.bounds);
        for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            if (other != index && plan->edges[other].hasLabel && plan->edges[other].style != FlowchartLineStyle::Invisible)
                block(plan->edges[other].label);
        const auto intervals = std::span(blocked).first(blockedCount);
        std::ranges::sort(intervals);

        // Reserve a fixed number of candidates. Keep the two outside tracks
        // and the gap tracks closest to the endpoints' shared corridor.
        std::array<double, 8u> nearby{};
        std::size_t candidateCount{};
        const auto distance = [&](double column) { return std::abs(column - center); };
        const auto offer    = [&](double column)
        {
            const auto used = std::span(nearby).first(candidateCount);
            if (column < left || column > right || std::ranges::find(used, column) != used.end())
                return;
            if (candidateCount < nearby.size())
                nearby[candidateCount++] = column;
            else if (const auto farthest = std::ranges::max_element(used, {}, distance); distance(column) < distance(*farthest))
                *farthest = column;
        };
        auto gapStart = left;
        for (const auto& [start, end] : intervals)
        {
            if (gapStart < start && gapStart <= right)
                offer(std::clamp(center, gapStart, std::min(start, right)));
            gapStart = std::max(gapStart, end);
        }
        if (gapStart <= right)
            offer(std::clamp(center, gapStart, right));
        offer(first.x);
        offer(last.x);

        const auto originalCost = ConnectorCost(edge.path).first;
        std::size_t oldConnectorCrossings{};
        for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            if (other != index && plan->edges[other].style != FlowchartLineStyle::Invisible)
                oldConnectorCrossings += ProperCrossings(edge.path, plan->edges[other].path);
        auto best = std::pair{oldConnectorCrossings, originalCost};

        const auto tryColumn = [&](double column)
        {
            auto candidate  = edge.path;
            candidate[2u].x = candidate[3u].x = column;
            const auto cost                   = ConnectorCost(candidate).first;
            // Trading a little travel for a clear approach is useful. A
            // large new detour is not a local route improvement.
            if (cost > originalCost + 4.0 * PortGap || column == edge.path[2u].x)
                return;
            std::size_t crossings{};
            for (std::size_t leg = 2u; leg <= 4u; ++leg)
            {
                const auto bounds = SegmentBounds(candidate[leg - 1u], candidate[leg]);
                if (bounds.width == 0.0 && bounds.height == 0.0)
                    continue;
                if (std::ranges::any_of(plan->nodes, [&](const auto& node) { return Touches(bounds, node.bounds, FeedbackClearance); }))
                    return;
                for (std::size_t other = 0u; other < plan->edges.size(); ++other)
                {
                    const auto& peer = plan->edges[other];
                    if (other == index || peer.style == FlowchartLineStyle::Invisible)
                        continue;
                    if (peer.hasLabel && Touches(bounds, peer.label, FeedbackClearance))
                        return;
                    const bool vertical = bounds.width == 0.0;
                    for (std::size_t segment = 1u; segment < peer.path.size(); ++segment)
                    {
                        const auto peerBounds = SegmentBounds(peer.path[segment - 1u], peer.path[segment]);
                        if (peerBounds.width == 0.0 && peerBounds.height == 0.0)
                            continue;
                        const bool peerVertical = peerBounds.width == 0.0;
                        if (vertical == peerVertical)
                        {
                            const bool sharesTrack = vertical ? std::abs(bounds.x - peerBounds.x) < 4.0 && bounds.y < peerBounds.y + peerBounds.height &&
                                                                    peerBounds.y < bounds.y + bounds.height
                                                              : std::abs(bounds.y - peerBounds.y) < 4.0 && bounds.x < peerBounds.x + peerBounds.width &&
                                                                    peerBounds.x < bounds.x + bounds.width;
                            if (sharesTrack)
                                return;
                        }
                        else if (Touches(bounds, peerBounds, 0.0))
                        {
                            const auto& upright = vertical ? bounds : peerBounds;
                            const auto& across  = vertical ? peerBounds : bounds;
                            if (upright.x <= across.x || upright.x >= across.x + across.width || across.y <= upright.y ||
                                across.y >= upright.y + upright.height)
                                return;
                        }
                    }
                }
            }
            // Include the unchanged attachment stubs in the comparison.
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
                if (other != index && plan->edges[other].style != FlowchartLineStyle::Invisible)
                    crossings += ProperCrossings(candidate, plan->edges[other].path);
            const auto score = std::pair{crossings, cost};
            if (score >= best)
                return;
            auto label = edge.label;
            if (edge.hasLabel)
            {
                const auto travel = high - low - label.height - 2.0 * Margin;
                bool found{};
                for (const auto position : {.5, .25, .75})
                {
                    label.y = low + Margin + position * travel;
                    for (const auto x : {column + FeedbackClearance, column - FeedbackClearance - label.width})
                    {
                        label.x = x;
                        if ((found = FeedbackLabelClear(index, label)))
                            break;
                    }
                    if (found)
                        break;
                }
                if (! found)
                    return;
            }
            edge.path  = candidate;
            edge.label = label;
            best       = score;
        };
        for (const auto column : std::span(nearby).first(candidateCount))
            tryColumn(column);
        tryColumn(left);
        tryColumn(right);
    }
    void ShortenRoutes()
    {
        const bool horizontalCycle = horizontal && routeCycles;
        const auto count           = plan->edges.size();
        if (cursor == count * (horizontalCycle ? 2u : 1u))
        {
            Then(horizontalCycle ? Stage::ClearStraightLabels : Stage::TransformNodes);
            return;
        }
        // Move returns first so a forward skip can reuse their vacated lane.
        const bool returnPass = cursor < count;
        const auto index      = cursor++ % count;
        auto& edge            = plan->edges[index];
        const bool back       = edge.route == FlowchartRoute::Back;
        if (! canShorten[index] || (horizontalCycle && back != returnPass))
            return;
        const auto& model = graph->edges[index];
        if (back && rank[model.from] - rank[model.to] <= 2u)
        {
            ShortenFeedback(index);
            return;
        }
        if (horizontalCycle)
        {
            RefineHorizontalCorridor(index);
            return;
        }

        constexpr double clearance = 6.0;
        const auto first = edge.path[1u], last = edge.path[4u];
        const auto low = std::min(first.y, last.y), high = std::max(first.y, last.y);
        const auto groupMask = graph->nodes[graph->edges[index].from].groupMask;
        const auto score     = [&](double cross)
        {
            const auto travel = std::abs(cross - first.x) + std::abs(cross - last.x);
            const auto bends  = (cross == first.x ? 0u : 2u) + (cross == last.x ? 0u : 2u);
            return std::pair{bends, travel};
        };
        const auto overlaps = [](double a, double b, double c, double d)
        { return std::max(std::min(a, b), std::min(c, d)) < std::min(std::max(a, b), std::max(c, d)); };
        const auto boxesOverlap = [&](FlowchartRect a, FlowchartRect b)
        { return overlaps(a.x - 2.0, a.x + a.width + 2.0, b.x, b.x + b.width) && overlaps(a.y - 2.0, a.y + a.height + 2.0, b.y, b.y + b.height); };
        const auto coversPath = [&](FlowchartRect label, const auto& path)
        {
            const auto left = label.x - 2.0, right = label.x + label.width + 2.0;
            const auto top = label.y - 2.0, bottom = label.y + label.height + 2.0;
            for (std::size_t leg = 1u; leg < path.size(); ++leg)
            {
                const auto a = path[leg - 1u], b = path[leg];
                if ((a.x == b.x && left < a.x && a.x < right && overlaps(a.y, b.y, top, bottom)) ||
                    (a.y == b.y && top < a.y && a.y < bottom && overlaps(a.x, b.x, left, right)))
                    return true;
            }
            return false;
        };
        const auto obstructs = [&](FlowchartRect rect, double cross)
        {
            const auto left = rect.x - clearance, right = rect.x + rect.width + clearance;
            const auto top = rect.y - clearance, bottom = rect.y + rect.height + clearance;
            return (left < cross && cross < right && overlaps(low, high, top, bottom)) ||
                   (top < first.y && first.y < bottom && overlaps(first.x, cross, left, right)) ||
                   (top < last.y && last.y < bottom && overlaps(last.x, cross, left, right));
        };
        const auto sharesSegment = [&](const auto& candidate, const auto& other)
        {
            for (std::size_t changed = 2u; changed <= 4u; ++changed)
                for (std::size_t segment = 1u; segment < other.size(); ++segment)
                {
                    const auto a = candidate[changed - 1u], b = candidate[changed];
                    const auto c = other[segment - 1u], d = other[segment];
                    if ((a.x == b.x && b.x == c.x && c.x == d.x && overlaps(a.y, b.y, c.y, d.y)) ||
                        (a.y == b.y && b.y == c.y && c.y == d.y && overlaps(a.x, b.x, c.x, d.x)))
                        return true;
                }
            return false;
        };
        // Test a small fixed set of port and nearby corridors. Keep the
        // original exterior route when they cannot hold both path and label.
        if (edge.hasLabel && high - low < edge.label.height + 2.0 * Margin)
            return;
        auto best              = score(edge.path[2u].x);
        const double choices[] = {
            first.x, last.x, (first.x + last.x) / 2.0, std::min(first.x, last.x) - 2.0 * clearance, std::max(first.x, last.x) + 2.0 * clearance};
        for (const auto cross : std::span(choices).first(routeCycles ? 5u : 3u))
        {
            const auto candidateScore = score(cross);
            auto label                = edge.label;
            label.x                   = cross - label.width / 2.0;
            if (candidateScore >= best || std::ranges::any_of(plan->nodes, [&](const auto& node) {
                return obstructs(node.bounds, cross) || (edge.hasLabel && boxesOverlap(label, node.bounds));
            }))
                continue;
            bool groupBlocked{};
            for (std::size_t group = 0u; group < plan->groups.size(); ++group)
            {
                const auto& placed  = plan->groups[group];
                const bool enclosed = (groupMask & (1u << group)) != 0u;
                if (obstructs(enclosed ? placed.label : placed.bounds, cross))
                {
                    groupBlocked = true;
                    break;
                }
            }
            if (groupBlocked)
                continue;
            auto candidate  = edge.path;
            candidate[2u].x = candidate[3u].x = cross;
            bool conflict{};
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            {
                if (other == index)
                    continue;
                const auto& route = plan->edges[other];
                if ((route.hasLabel && (obstructs(route.label, cross) || (edge.hasLabel && boxesOverlap(label, route.label)))) ||
                    (edge.hasLabel && coversPath(label, route.path)) || sharesSegment(candidate, route.path) ||
                    ProperCrossings(candidate, route.path) > ProperCrossings(edge.path, route.path))
                {
                    conflict = true;
                    break;
                }
            }
            if (! conflict)
            {
                edge.path  = candidate;
                edge.label = label;
                best       = candidateScore;
            }
        }
    }
    void AlignDenseJoin(std::size_t index)
    {
        const auto& model = graph->edges[index];
        auto& edge        = plan->edges[index];
        const auto from   = edge.path.front().x;
        const auto to     = edge.path.back().x;
        if (from == to || std::abs(from - to) > 2.0 * PortGap)
            return;

        const auto range = [&](std::size_t node, double port, bool onTop)
        {
            const auto& box    = plan->nodes[node].bounds;
            auto limits        = std::pair{box.x + Margin, box.x + box.width - Margin};
            const auto reserve = [&](double peer)
            {
                if (peer < port)
                    limits.first = std::max(limits.first, peer + Margin);
                else
                    limits.second = std::min(limits.second, peer - Margin);
            };
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            {
                const auto& peer = plan->edges[other];
                if (other == index || peer.route == FlowchartRoute::Self || peer.style == FlowchartLineStyle::Invisible)
                    continue;
                const auto& connection = graph->edges[other];
                const bool back        = peer.route == FlowchartRoute::Back;
                if (connection.from == node && back == onTop)
                    reserve(peer.path.front().x);
                if (connection.to == node && back != onTop)
                    reserve(peer.path.back().x);
            }
            return limits;
        };
        const auto source = range(model.from, from, false);
        const auto target = range(model.to, to, true);
        const auto left = std::max(source.first, target.first), right = std::min(source.second, target.second);
        if (left > right)
            return;

        const auto column = std::clamp((from + to) / 2.0, left, right);
        auto candidate    = edge.path;
        for (auto& point : candidate)
            point.x = column;
        if (! FeedbackPathClear(index, candidate, true))
            return;

        const auto markerOffset = column - (model.markerAtStart ? from : to);
        for (auto& point : edge.arrow)
            point.x += markerOffset;
        for (auto& point : edge.diamond)
            point.x += markerOffset;
        edge.path = candidate;
    }
    void DenseLabels()
    {
        if (cursor == plan->edges.size())
        {
            Then(canShorten.any() || (horizontal && routeCycles) ? Stage::ShortenRoutes : Stage::TransformNodes);
            return;
        }
        const auto index = cursor++;
        auto& placed     = plan->edges[index];
        if (! placed.separateCrossings || ! placed.hasLabel)
            return;
        const auto& edge   = graph->edges[index];
        const auto row     = rank[edge.from];
        const auto& target = plan->nodes[edge.to].bounds;
        const bool putLeft = placed.path.back().x <= target.x + target.width / 2.0;
        AlignDenseJoin(index);
        const auto x        = placed.path.back().x;
        const auto width    = Cross(edgeLabels[index]);
        const auto height   = Major(edgeLabels[index]);
        const auto labelTop = rowTop[row] + rowHeight[row] + static_cast<double>(after[row]) * PortGap + denseArrivalDepth[row] + Margin / 2.0;
        placed.label        = {x + (putLeft ? -width - 4.0 : 4.0), labelTop, width, height};

        // An adjacent label goes beside its own last leg. If it would touch
        // another label or line, reserve a separate row next to that same leg.
        const auto overlaps  = [](double a, double b, double c, double d) noexcept { return std::max(std::min(a, b), c) < std::min(std::max(a, b), d); };
        const auto conflicts = [&](const FlowchartRect& label)
        {
            const auto left = label.x - 2.0, right = label.x + label.width + 2.0;
            const auto top = label.y - 2.0, bottom = label.y + label.height + 2.0;
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            {
                if (other == index || plan->edges[other].style == FlowchartLineStyle::Invisible)
                    continue;
                const auto& route = plan->edges[other];
                const auto& box   = route.label;
                if (route.hasLabel && (other < index || ! route.separateCrossings) && overlaps(box.x - 2.0, box.x + box.width + 2.0, left, right) &&
                    overlaps(box.y - 2.0, box.y + box.height + 2.0, top, bottom))
                    return true;
                for (std::size_t leg = 1u; leg < route.path.size(); ++leg)
                {
                    const auto a = route.path[leg - 1u], b = route.path[leg];
                    if ((a.x == b.x && left < a.x && a.x < right && overlaps(a.y, b.y, top, bottom)) ||
                        (a.y == b.y && top < a.y && a.y < bottom && overlaps(a.x, b.x, left, right)))
                        return true;
                }
            }
            return false;
        };
        if (incoming[edge.to] > 2u && conflicts(placed.label))
        {
            placed.label.x = x - width / 2.0;
            placed.label.y += denseLabelHeight[row] + denseLabelOffset[index];
        }
    }
    void ClearStraightLabels()
    {
        if (cursor == plan->edges.size())
        {
            Then(Stage::TransformNodes);
            return;
        }
        const auto index = cursor++;
        auto& edge       = plan->edges[index];
        const auto first = edge.path.front();
        const auto last  = edge.path.back();
        if (! direct[index] || ! edge.hasLabel || first.x != last.x || ! std::ranges::all_of(edge.path, [&](const auto point) { return point.x == first.x; }) ||
            FeedbackLabelClear(index, edge.label))
            return;

        const auto low  = std::min(first.y, last.y) + Margin;
        const auto high = std::max(first.y, last.y) - Margin - edge.label.height;
        if (high < low)
            return;
        // A straight labeled branch can share a knee with its sibling.
        // Slide its label along the owned stroke while keeping the route fixed.
        const auto origin = edge.label;
        auto distance     = high - low + edge.label.height + 2.0 * Margin;
        for (const auto value : {low, high, low + (high - low) * .25, low + (high - low) * .75})
        {
            auto label              = origin;
            label.y                 = value;
            const auto displacement = std::abs(value - origin.y);
            if (displacement < distance && FeedbackLabelClear(index, label))
            {
                edge.label = label;
                distance   = displacement;
            }
        }
    }
    void TransformNodes()
    {
        if (cursor == plan->nodes.size())
        {
            Then(Stage::TransformGroups);
            return;
        }
        auto& node  = plan->nodes[cursor++];
        node.bounds = Transform(node.bounds);
        node.label  = Transform(node.label);
        Include(node.bounds);
        Include(node.label);
    }
    void TransformGroups()
    {
        if (cursor == plan->groups.size())
        {
            Then(Stage::TransformEdges);
            return;
        }
        auto& group  = plan->groups[cursor++];
        group.bounds = Transform(group.bounds);
        group.label  = Transform(group.label);
        Include(group.bounds);
        Include(group.label);
    }
    void TransformEdges()
    {
        if (cursor == plan->edges.size())
        {
            Then(Stage::CardinalityCheck);
            if (! hasCardinality && graph->groups.empty() && ! hasNotes)
                cursor = plan->edges.size();
            return;
        }
        auto& edge = plan->edges[cursor++];
        for (auto& point : edge.path)
        {
            point = Transform(point);
            Include(point);
        }
        for (auto& point : edge.arrow)
        {
            point = Transform(point);
            if (edge.hasArrow)
                Include(point);
        }
        for (auto& point : edge.diamond)
        {
            point = Transform(point);
            if (edge.relation == FlowchartRelation::Aggregation || edge.relation == FlowchartRelation::Composition)
                Include(point);
        }
        if (horizontal)
        {
            const auto& sourceEdge = graph->edges[cursor - 1u];
            const auto inset       = [&](std::size_t nodeIndex, FlowchartPoint point)
            {
                const auto& node = plan->nodes[nodeIndex];
                if (node.shape < FlowchartShape::Parallelogram || node.shape > FlowchartShape::ReverseTrapezoid)
                    return 0.0;
                const auto amount = node.bounds.width * .125;
                return point.x <= node.bounds.x + node.bounds.width / 2.0 ? amount : -amount;
            };
            const auto sourceInset = inset(sourceEdge.from, edge.path.front());
            edge.path.front().x += sourceInset;
            const auto targetInset = inset(sourceEdge.to, edge.path.back());
            edge.path.back().x += targetInset;
            if (edge.hasArrow)
                for (auto& point : edge.arrow)
                    point.x += sourceEdge.markerAtStart ? sourceInset : targetInset;
            if (edge.relation == FlowchartRelation::Aggregation || edge.relation == FlowchartRelation::Composition)
                for (auto& point : edge.diamond)
                    point.x += sourceEdge.markerAtStart ? sourceInset : targetInset;
        }
        edge.label = Transform(edge.label);
        if (edge.hasLabel)
            Include(edge.label);
        edge.fromCardinality = Transform(edge.fromCardinality);
        edge.toCardinality   = Transform(edge.toCardinality);
        if (! graph->edges[cursor - 1u].fromCardinality.empty())
            Include(edge.fromCardinality);
        if (! graph->edges[cursor - 1u].toCardinality.empty())
            Include(edge.toCardinality);
    }
    void CardinalityCheck()
    {
        if (cursor == plan->edges.size())
        {
            plan->extent = {bounded ? maxX - minX + 2.0 * Margin : 2.0 * Margin, bounded ? maxY - minY + 2.0 * Margin : 2.0 * Margin};
            if (! Valid(plan->extent))
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            shift = {Margin - minX, Margin - minY};
            Then(Stage::NormalizeNodes);
            return;
        }
        const auto current  = cursor++;
        const auto overlaps = [](const FlowchartRect& a, const FlowchartRect& b) noexcept
        { return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height; };
        if (hasNotes)
        {
            // Notes can occupy exterior routing lanes after attachment placement.
            // Check final transformed geometry before any plan can be published.
            const auto interior = [](FlowchartPoint a, FlowchartPoint b, const FlowchartRect& note) noexcept
            {
                if (a.x == b.x)
                    return note.x < a.x && a.x < note.x + note.width && std::min(a.y, b.y) < note.y + note.height && std::max(a.y, b.y) > note.y;
                if (a.y == b.y)
                    return note.y < a.y && a.y < note.y + note.height && std::min(a.x, b.x) < note.x + note.width && std::max(a.x, b.x) > note.x;
                return false;
            };
            const auto& edge = plan->edges[current];
            for (const auto& node : plan->nodes)
            {
                if (node.shape != FlowchartShape::Note)
                    continue;
                if (edge.hasLabel && overlaps(edge.label, node.bounds))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
                for (std::size_t point = 1u; point < edge.path.size(); ++point)
                    if (interior(edge.path[point - 1u], edge.path[point], node.bounds))
                    {
                        Fail(FlowchartLayoutIssue::DiagramExtent);
                        return;
                    }
            }
        }
        if (plan->edges[current].hasLabel)
            for (const auto& group : plan->groups)
                if (overlaps(plan->edges[current].label, group.label))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
        for (const bool from : {true, false})
        {
            const auto& cardinality = from ? graph->edges[current].fromCardinality : graph->edges[current].toCardinality;
            if (cardinality.empty())
                continue;
            const auto& bounds = from ? plan->edges[current].fromCardinality : plan->edges[current].toCardinality;
            for (const auto& group : plan->groups)
                if (overlaps(bounds, group.label))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
            for (const auto& node : plan->nodes)
                if (overlaps(bounds, node.bounds))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
            for (std::size_t other = 0u; other < plan->edges.size(); ++other)
            {
                const auto& candidate = plan->edges[other];
                const auto& source    = graph->edges[other];
                if ((candidate.hasLabel && overlaps(bounds, candidate.label)) ||
                    (! (other == current && from) && ! source.fromCardinality.empty() && overlaps(bounds, candidate.fromCardinality)) ||
                    (! (other == current && ! from) && ! source.toCardinality.empty() && overlaps(bounds, candidate.toCardinality)))
                {
                    Fail(FlowchartLayoutIssue::DiagramExtent);
                    return;
                }
            }
        }
    }
    void Step()
    {
        switch (stage)
        {
            case Stage::Measure: Measure(); break;
            case Stage::SequenceNodes: SequenceNodes(); break;
            case Stage::SequenceEdges: SequenceEdges(); break;
            case Stage::PieNodes: PieNodes(); break;
            case Stage::GanttNodes: GanttNodes(); break;
            case Stage::MindNodes: MindNodes(); break;
            case Stage::MindEdges: MindEdges(); break;
            case Stage::Adjacency: Adjacency(); break;
            case Stage::Dfs: Dfs(); break;
            case Stage::Indegree:
            case Stage::ChooseRank:
            case Stage::RankEdges:
            case Stage::BalanceChoose:
            case Stage::BalanceEdges: Rank(); break;
            case Stage::OrderInitialize:
            case Stage::OrderAccumulate:
            case Stage::OrderSort:
            case Stage::OrderPosition:
            case Stage::OrderCompare: Order(); break;
            case Stage::Corridors: Corridors(); break;
            case Stage::Ports: Ports(); break;
            case Stage::Rows: Rows(); break;
            case Stage::RowPositions: RowPositions(); break;
            case Stage::NodesPosition: NodesPosition(); break;
            case Stage::NotePositions: NotePositions(); break;
            case Stage::NoteCollision: NoteCollision(); break;
            case Stage::GroupPositions: GroupPositions(); break;
            case Stage::Routes: Routes(); break;
            case Stage::RouteCompare: CompareRoutes(); break;
            case Stage::RestoreNodes: RestoreNodes(); break;
            case Stage::ShortenRoutes: ShortenRoutes(); break;
            case Stage::ClearStraightLabels: ClearStraightLabels(); break;
            case Stage::DenseLabels: DenseLabels(); break;
            case Stage::TransformNodes: TransformNodes(); break;
            case Stage::TransformGroups: TransformGroups(); break;
            case Stage::TransformEdges: TransformEdges(); break;
            case Stage::CardinalityCheck: CardinalityCheck(); break;
            case Stage::NormalizeNodes:
                if (cursor == plan->nodes.size())
                {
                    Then(Stage::NormalizeGroups);
                    break;
                }
                Shift(plan->nodes[cursor].bounds, shift);
                Shift(plan->nodes[cursor].label, shift);
                ++cursor;
                break;
            case Stage::NormalizeGroups:
                if (cursor == plan->groups.size())
                {
                    Then(Stage::NormalizeEdges);
                    break;
                }
                Shift(plan->groups[cursor].bounds, shift);
                Shift(plan->groups[cursor].label, shift);
                ++cursor;
                break;
            case Stage::NormalizeEdges:
                if (cursor == plan->edges.size())
                {
                    Then(Stage::Finish);
                    break;
                }
                for (auto& point : plan->edges[cursor].path)
                    Shift(point, shift);
                for (auto& point : plan->edges[cursor].arrow)
                    Shift(point, shift);
                for (auto& point : plan->edges[cursor].diamond)
                    Shift(point, shift);
                Shift(plan->edges[cursor].label, shift);
                Shift(plan->edges[cursor].fromCardinality, shift);
                Shift(plan->edges[cursor].toCardinality, shift);
                ++cursor;
                break;
            case Stage::Finish: done = true; break;
        }
    }
};
NativeFlowchartLayout::NativeFlowchartLayout() noexcept  = default;
NativeFlowchartLayout::~NativeFlowchartLayout() noexcept = default;
SourceResult NativeFlowchartLayout::Begin(std::shared_ptr<const FlowchartModel> graph,
                                          std::span<const FlowchartSize> nodeLabels,
                                          std::span<const FlowchartSize> edgeLabels,
                                          std::span<const FlowchartSize> fromCardinalities,
                                          std::span<const FlowchartSize> toCardinalities,
                                          std::span<const FlowchartSize> groupLabels,
                                          std::span<const FlowchartSize> ganttTickLabels)
{
    const Failure::Scope failureScope;
    if (! graph || graph->outcome != FlowchartOutcome::Prepared || graph->nodes.size() > NativeFlowchartParser::MaximumNodes ||
        graph->edges.size() > NativeFlowchartParser::MaximumEdges || nodeLabels.size() != graph->nodes.size() || edgeLabels.size() != graph->edges.size())
        return SourceResult::InvalidArgument;
    if (! ValidFlowchartModel(*graph))
        return SourceResult::InvalidArgument;
    for (const auto value : nodeLabels)
        if (! Valid(value))
            return SourceResult::InvalidArgument;
    for (const auto value : edgeLabels)
        if (! Valid(value))
            return SourceResult::InvalidArgument;
    if ((! fromCardinalities.empty() && fromCardinalities.size() != graph->edges.size()) ||
        (! toCardinalities.empty() && toCardinalities.size() != graph->edges.size()))
        return SourceResult::InvalidArgument;
    for (const auto& edge : graph->edges)
        if ((! edge.fromCardinality.empty() && fromCardinalities.empty()) || (! edge.toCardinality.empty() && toCardinalities.empty()))
            return SourceResult::InvalidArgument;
    for (const auto& value : fromCardinalities)
        if (! Valid(value))
            return SourceResult::InvalidArgument;
    for (const auto& value : toCardinalities)
        if (! Valid(value))
            return SourceResult::InvalidArgument;
    if (graph->groups.size() > 16u ||
        groupLabels.size() != ((graph->family == NativeDiagramFamily::Pie || graph->family == NativeDiagramFamily::Gantt) ? 1u : graph->groups.size()))
        return SourceResult::InvalidArgument;
    for (const auto& value : groupLabels)
        if (! Valid(value))
            return SourceResult::InvalidArgument;
    if (! ganttTickLabels.empty() && (ganttTickLabels.size() != GetGanttDays(*graph).count || ! std::ranges::all_of(ganttTickLabels, Valid)))
        return SourceResult::InvalidArgument;
    auto next    = std::make_unique<Preparation>(std::move(graph), nodeLabels, edgeLabels, fromCardinalities, toCardinalities, groupLabels, ganttTickLabels);
    _preparation = std::move(next);
    return SourceResult::Success;
}
MarkdownAdvance NativeFlowchartLayout::Advance(std::size_t maximumWorkUnits)
{
    const Failure::Scope failureScope;
    if (! _preparation)
        return {MarkdownPreparationStatus::Idle, 0u};
    std::size_t work{};
    while (work < maximumWorkUnits)
    {
        _preparation->Step();
        ++work;
        if (_preparation->done)
        {
            _published = _preparation->plan;
            _preparation.reset();
            return {MarkdownPreparationStatus::Complete, work};
        }
    }
    return {MarkdownPreparationStatus::Pending, work};
}
bool NativeFlowchartLayout::HasPendingPreparation() const noexcept
{
    return ! ! _preparation;
}
std::shared_ptr<const FlowchartLayoutPlan> NativeFlowchartLayout::Published() const noexcept
{
    return _published;
}
void NativeFlowchartLayout::Cancel() noexcept
{
    _preparation.reset();
}
void NativeFlowchartLayout::Clear() noexcept
{
    Cancel();
    _published.reset();
}
} // namespace DxUi::RichText::Detail
