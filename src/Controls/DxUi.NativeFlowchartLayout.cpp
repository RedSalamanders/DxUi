#include "DxUi.NativeFlowchartLayout.h"
#include "DxUi.NativeFlowchartLayers.h"
#include <DxUi/Failure.h>
#include <algorithm>
#include <bitset>
#include <cmath>
#include <limits>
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
constexpr double ArrowLength = 10.0, ArrowHalfWidth = 5.0;
constexpr double FeedbackClearance = 6.0;
constexpr double ConnectorBendCost = 12.0;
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
            bendCost += ConnectorBendCost;
        length += bounds.width + bounds.height;
        hadLeg   = true;
        vertical = bounds.width == 0.0;
    }
    return {length + bendCost, length};
}

// Find a shortest path in the selected orthogonal tracks, keeping progress
// monotone along the ranks. The two scans of each row retain the incoming
// axis and direction, so a turn costs more than continuing a straight line.
struct OrthogonalSearch
{
    static constexpr std::size_t Tracks                 = 32u;
    static constexpr std::size_t MaximumRoutes          = 16u;
    static constexpr std::size_t MaximumCollisionChecks = 120000u;
    static constexpr auto NoStep                        = std::numeric_limits<std::uint16_t>::max();
    enum Direction : std::size_t
    {
        Vertical,
        Left,
        Right,
        DirectionCount
    };
    using Score = std::pair<std::size_t, double>;
    static constexpr Score Unreachable{std::numeric_limits<std::size_t>::max(), 0.0};
    static_assert(Tracks * Tracks * DirectionCount < NoStep);

    struct TrackSet
    {
        std::array<double, Tracks> values{};
        std::size_t count{};

        void Add(double value, double minimum, double maximum) noexcept
        {
            const auto used = std::span(values).first(count);
            if (count < Tracks && value >= minimum && value <= maximum && std::ranges::find(used, value) == used.end())
                values[count++] = value;
        }
    };
    struct Obstacle
    {
        FlowchartRect bounds;
        std::size_t node{NoIndex};
    };
    // Future rows need only two rows of scores. Keep the compact backtrace
    // for the active grid so reaching the target can publish one polyline.
    std::array<Score, 2u * Tracks * DirectionCount> scores;
    std::array<std::uint16_t, Tracks * Tracks * DirectionCount> predecessors;
    std::array<Obstacle, 64u> obstacles{};
    std::array<FlowchartRect, 192u> peers{};
    TrackSet columns, rows;
    std::size_t obstacleCount{}, peerCount{}, row{}, startColumn{}, finishColumn{};
    FlowchartPoint first, last;
    FlowchartRect allowed;
    double costLimit{};

    std::size_t At(std::size_t y, std::size_t x, Direction direction) const noexcept
    {
        return (y * Tracks + x) * DirectionCount + direction;
    }
    FlowchartPoint Point(std::size_t step) const noexcept
    {
        const auto vertex = step / DirectionCount;
        return {columns.values[vertex % Tracks], rows.values[vertex / Tracks]};
    }
    Score& Cost(std::size_t step) noexcept
    {
        return scores[step % scores.size()];
    }
    const Score& Cost(std::size_t step) const noexcept
    {
        return scores[step % scores.size()];
    }
    bool Inside(FlowchartRect box) const noexcept
    {
        return box.x >= allowed.x && box.y >= allowed.y && box.x + box.width <= allowed.x + allowed.width && box.y + box.height <= allowed.y + allowed.height;
    }
    bool AddObstacle(FlowchartRect box, std::size_t node = NoIndex) noexcept
    {
        if (! Touches(allowed, box, FeedbackClearance))
            return true;
        if (obstacleCount == obstacles.size())
            return false;
        obstacles[obstacleCount++] = {box, node};
        constexpr auto offset      = FeedbackClearance + 1.0;
        columns.Add(box.x - offset, allowed.x, allowed.x + allowed.width);
        columns.Add(box.x + box.width + offset, allowed.x, allowed.x + allowed.width);
        const auto [low, high] = std::minmax(first.y, last.y);
        rows.Add(box.y - offset, low, high);
        rows.Add(box.y + box.height + offset, low, high);
        return true;
    }
    bool AddPeer(FlowchartRect leg) noexcept
    {
        if ((leg.width == 0.0 && leg.height == 0.0) || ! Touches(allowed, leg, FeedbackClearance))
            return true;
        if (peerCount == peers.size())
            return false;
        peers[peerCount++] = leg;
        return true;
    }
    bool Clear(FlowchartRect box, std::size_t firstPort = NoIndex, std::size_t lastPort = NoIndex) const noexcept
    {
        return Inside(box) && std::ranges::none_of(std::span(obstacles).first(obstacleCount), [&](const auto& obstacle) {
            return (obstacle.node == NoIndex || (obstacle.node != firstPort && obstacle.node != lastPort)) && Touches(box, obstacle.bounds, FeedbackClearance);
        });
    }
    std::optional<std::size_t> Crossings(FlowchartPoint firstPoint, FlowchartPoint lastPoint, bool complete) const noexcept
    {
        const auto segment  = SegmentBounds(firstPoint, lastPoint);
        const bool vertical = segment.width == 0.0;
        std::size_t crossings{};
        for (const auto& peer : std::span(peers).first(peerCount))
        {
            if (! Touches(segment, peer, 0.0))
                continue;
            if (vertical == (peer.width == 0.0))
                return {};
            const auto v = vertical ? segment : peer;
            const auto h = vertical ? peer : segment;
            // A bridge needs space on both sides. During search use a half-open
            // step so a crossing on a track intersection is charged once.
            if (vertical ? v.x - h.x <= FeedbackClearance || h.x + h.width - v.x <= FeedbackClearance
                         : h.y - v.y <= FeedbackClearance || v.y + v.height - h.y <= FeedbackClearance)
                return {};
            if (complete && (vertical ? h.y - v.y <= FeedbackClearance || v.y + v.height - h.y <= FeedbackClearance
                                      : v.x - h.x <= FeedbackClearance || h.x + h.width - v.x <= FeedbackClearance))
                return {};
            crossings += complete || (vertical ? h.y != firstPoint.y : v.x != firstPoint.x);
        }
        return crossings;
    }
    void Initialize() noexcept
    {
        auto xs = std::span(columns.values).first(columns.count);
        auto ys = std::span(rows.values).first(rows.count);
        std::ranges::sort(xs);
        std::ranges::sort(ys);
        if (first.y > last.y)
            std::ranges::reverse(ys);
        startColumn  = static_cast<std::size_t>(std::ranges::find(xs, first.x) - xs.begin());
        finishColumn = static_cast<std::size_t>(std::ranges::find(xs, last.x) - xs.begin());
    }
    void Relax(std::size_t target, std::size_t straight, std::size_t turn) noexcept
    {
        const auto& along  = Cost(straight);
        const auto& across = Cost(turn);
        if (along == Unreachable && across == Unreachable)
            return;
        const auto bent     = Score{across.first, across.second + ConnectorBendCost};
        const bool turnWins = across != Unreachable && bent < along;
        const auto prior    = turnWins ? turn : straight;
        const auto from = Point(prior), to = Point(target);
        const auto travel = std::abs(from.x - to.x) + std::abs(from.y - to.y);
        auto cost         = turnWins ? bent : along;
        cost.second += travel;
        const auto remaining = std::abs(to.x - last.x) + std::abs(to.y - last.y);
        if (cost.second + remaining > costLimit || ! Clear(SegmentBounds(from, to)))
            return;
        if (const auto crossings = Crossings(from, to, false))
        {
            cost.first += *crossings;
            Cost(target)         = cost;
            predecessors[target] = static_cast<std::uint16_t>(prior);
        }
    }
    void AdvanceRow() noexcept
    {
        const auto offset = At(row, 0u, Vertical);
        std::fill_n(&Cost(offset), columns.count * DirectionCount, Unreachable);
        std::fill_n(predecessors.data() + offset, columns.count * DirectionCount, NoStep);
        if (row == 0u)
            Cost(At(0u, startColumn, Vertical)) = {0u, 0.0};
        else
            for (std::size_t x = 0u; x < columns.count; ++x)
            {
                const auto left = At(row - 1u, x, Left), right = At(row - 1u, x, Right);
                Relax(At(row, x, Vertical), At(row - 1u, x, Vertical), Cost(left) < Cost(right) ? left : right);
            }
        for (std::size_t x = 1u; x < columns.count; ++x)
            Relax(At(row, x, Right), At(row, x - 1u, Right), At(row, x - 1u, Vertical));
        for (std::size_t x = columns.count - 1u; x > 0u; --x)
            Relax(At(row, x - 1u, Left), At(row, x, Left), At(row, x, Vertical));
        ++row;
    }
    std::optional<Connector> Path(FlowchartPoint start, FlowchartPoint finish) const noexcept
    {
        auto best  = At(row - 1u, finishColumn, Vertical);
        auto score = Cost(best);
        for (const auto direction : {Left, Right})
        {
            const auto step = At(row - 1u, finishColumn, direction);
            const auto cost = Cost(step);
            if (cost != Unreachable && Score{cost.first, cost.second + ConnectorBendCost} < score)
            {
                best  = step;
                score = {cost.first, cost.second + ConnectorBendCost};
            }
        }
        if (score == Unreachable)
            return {};
        Connector path{};
        path.count        = 1u;
        path.front()      = finish;
        const auto append = [&](FlowchartPoint point)
        {
            if (point.x == path.back().x && point.y == path.back().y)
                return true;
            if (path.count >= 2u)
            {
                const auto before = path[path.count - 2u];
                const auto end    = path.back();
                if ((before.x == end.x && end.x == point.x) || (before.y == end.y && end.y == point.y))
                {
                    path.back() = point;
                    return true;
                }
            }
            if (path.count == path.points.size())
                return false;
            path[path.count++] = point;
            return true;
        };
        for (auto step = best; step != NoStep; step = predecessors[step])
            if (! append(Point(step)))
                return {};
        if (! append(start))
            return {};
        std::ranges::reverse(path);
        return path;
    }
};
// Judge a finished plan by its published geometry alone, so the two routing
// strategies are compared on what a reader sees. Defects come first: strokes
// through nodes, captions, titles or foreign frames, and crowded tracks. Then
// proper crossings, then connector length and bends at the fitted scale.
struct RouteQuality
{
    std::size_t defects{}, crossings{};
    double cost{}, width{};
    static bool Inside(FlowchartRect a, FlowchartRect b, double inset = .5) noexcept
    {
        return a.x + a.width > b.x + inset && b.x + b.width > a.x + inset && a.y + a.height > b.y + inset && b.y + b.height > a.y + inset;
    }
    void Add(const FlowchartModel& graph, const FlowchartLayoutPlan& plan, std::size_t index) noexcept
    {
        const auto& edge  = plan.edges[index];
        const auto& model = graph.edges[index];
        if (edge.style == FlowchartLineStyle::Invisible)
            return;
        const auto foreign = [&](std::size_t group) { return ! ((graph.nodes[model.from].groupMask | graph.nodes[model.to].groupMask) & (1u << group)); };
        cost += ConnectorCost(edge.path).first;
        if (edge.hasLabel)
            for (std::size_t g = 0u; g < plan.groups.size(); ++g)
                defects += Inside(edge.label, plan.groups[g].label) || (foreign(g) && Inside(edge.label, plan.groups[g].bounds));
        for (std::size_t prior = 0u; edge.hasLabel && prior < index; ++prior)
            defects += plan.edges[prior].hasLabel && Inside(edge.label, plan.edges[prior].label);
        for (std::size_t leg = 1u; leg < edge.path.size(); ++leg)
        {
            const auto line = SegmentBounds(edge.path[leg - 1u], edge.path[leg]);
            if (line.width + line.height == 0.0)
                continue;
            for (std::size_t n = 0u; n < plan.nodes.size(); ++n)
                defects += n != model.from && n != model.to && Inside(line, plan.nodes[n].bounds);
            for (std::size_t g = 0u; g < plan.groups.size(); ++g)
                defects += Inside(line, plan.groups[g].label) || (foreign(g) && Inside(line, plan.groups[g].bounds));
            for (std::size_t other = 0u; other < plan.edges.size(); ++other)
            {
                const auto& peer = plan.edges[other];
                if (other == index || peer.style == FlowchartLineStyle::Invisible)
                    continue;
                defects += peer.hasLabel && Inside(line, peer.label);
                if (other > index)
                    continue;
                for (std::size_t step = 1u; step < peer.path.size(); ++step)
                {
                    const auto track = SegmentBounds(peer.path[step - 1u], peer.path[step]);
                    if (track.width + track.height == 0.0)
                        continue;
                    const bool across = line.width > 0.0, beside = track.width > 0.0;
                    if (across != beside)
                    {
                        const auto& h = across ? line : track;
                        const auto& v = across ? track : line;
                        crossings += v.x > h.x && v.x < h.x + h.width && h.y > v.y && h.y < v.y + v.height;
                    }
                    else if (across ? std::abs(line.y - track.y) < Margin - .01 : std::abs(line.x - track.x) < Margin - .01)
                        defects += (across ? std::min(line.x + line.width, track.x + track.width) - std::max(line.x, track.x)
                                           : std::min(line.y + line.height, track.y + track.height) - std::max(line.y, track.y)) > PortGap;
                }
            }
        }
    }
    void Finish(FlowchartSize extent) noexcept
    {
        width = extent.width;
        cost *= std::max(1.0, width / FlowchartLayers::PageWidth);
    }
    // Nothing a second strategy could visibly improve: an uncrossed diagram that
    // already fits is not rearranged for shorter connectors alone.
    bool Clean() const noexcept
    {
        return ! defects && ! crossings && width <= FlowchartLayers::PageWidth;
    }
    // At equal counts, only a diagram too wide for the page is rearranged, and
    // only for a clear saving. The established layout keeps every near tie.
    bool Beats(const RouteQuality& other) const noexcept
    {
        if (defects != other.defects)
            return defects < other.defects;
        return crossings != other.crossings ? crossings < other.crossings : other.width > FlowchartLayers::PageWidth && cost < other.cost * .9;
    }
};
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
    static constexpr auto RankWords                   = (Nodes + 63u) / 64u;
    static constexpr std::size_t MaximumParallelEdges = 64u;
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
        LayerOrder,
        LayerPorts,
        LayerNarrow,
        LayerAlign,
        LayerBends,
        LayerJoins,
        ParallelLanes,
        OrderArrivals,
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
        SearchRoutes,
        StraightenSteps,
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
    std::unique_ptr<OrthogonalSearch> routeSearch;
    std::unique_ptr<FlowchartLayers> layers;
    std::size_t searchedRoutes{};
    std::array<double, Nodes> frameBefore{}, frameAfter{};
    OrthogonalSearch::Score incumbentRoute{};
    bool searchingRoute{};
    std::array<FlowchartSize, Nodes> nodeLabels{};
    std::array<FlowchartSize, Edges> edgeLabels{};
    std::array<FlowchartSize, Edges> fromCardinalities{}, toCardinalities{};
    std::array<FlowchartSize, 16u> groupLabels{};
    std::array<FlowchartSize, 5u> ganttTickSizes{};
    std::array<std::size_t, Nodes> head{}, tail{}, rank{}, indegree{}, before{}, after{}, color{}, incoming{}, outgoing{}, rowCount{};
    std::array<std::size_t, Nodes> pairTargets{};
    std::array<std::size_t, Nodes> rankOrder{};
    std::size_t balanceRemaining{}, latestRank{};
    bool ranksBalanced{}, compactRouting{}, routeCycles{}, sharedEnclosure{}, groupedChain{};
    bool SingleRegion() const noexcept
    {
        return graph->groups.empty() || sharedEnclosure;
    }
    Stage AfterSearch() const noexcept
    {
        if (routeCycles && plan->edges.size() <= MaximumParallelEdges)
            return Stage::ParallelLanes;
        return sharedEnclosure ? Stage::GroupPositions : Stage::StraightenSteps;
    }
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
    double mindOffset{};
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
        if (shape == FlowchartShape::Circle || shape == FlowchartShape::DoubleCircle || shape == FlowchartShape::Ellipse ||
            shape == FlowchartShape::StateInitial || shape == FlowchartShape::StateFinal)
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

    // The layered solver spreads ports on every outline. A hexagon points
    // along a sideways flow and is flat in the middle half of a downward one.
    // A cylinder has curved caps above and below, and straight sides.
    double LayerInset(const FlowchartPlacedNode& node, double offset) const noexcept
    {
        const auto cross = node.bounds.width / 2.0, reach = node.bounds.height / 2.0;
        const auto place = std::min(std::abs(offset), cross) / cross;
        if (node.shape == FlowchartShape::Hexagon)
            return horizontal ? reach * place * .5 : reach * std::max(0.0, place * 2.0 - 1.0);
        if (node.shape == FlowchartShape::Cylinder && ! horizontal)
            return 8.0 * (1.0 - std::sqrt(1.0 - place * place));
        return AttachmentInset(node.shape, cross, reach, offset);
    }

    Preparation(std::shared_ptr<const FlowchartModel> value,
                std::span<const FlowchartSize> nodes,
                std::span<const FlowchartSize> edges,
                std::span<const FlowchartSize> from,
                std::span<const FlowchartSize> to,
                std::span<const FlowchartSize> groups,
                std::span<const FlowchartSize> ganttTicks,
                bool alternative = false)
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
        horizontal = graph->direction == FlowchartDirection::LeftRight || graph->direction == FlowchartDirection::RightLeft;
        if (alternative || PrefersLayers(*graph))
            layers = std::make_unique<FlowchartLayers>();
        // Wrapping a graph in one or more titles does not change any peer's
        // routing region. Measure those frames after the routes, from the ink.
        sharedEnclosure = graph->family == NativeDiagramFamily::Flowchart && ! hasNotes && ! graph->groups.empty() &&
                          std::ranges::all_of(graph->nodes, [&](const auto& node) { return node.groupMask == (1u << graph->groups.size()) - 1u; });
        if (hasCardinality || (! layers && graph->family == NativeDiagramFamily::Flowchart && SingleRegion() && ! hasNotes && edges.size() > 1u))
            relationshipAttachments.emplace(graph->nodes.size(), graph->edges.size());
    }
    // Flat state and class diagrams always take the layered solver. Every
    // other rank graph tries it after the corridor router left something to
    // improve, and publishes whichever plan reads better.
    static bool PrefersLayers(const FlowchartModel& graph) noexcept
    {
        return graph.family != NativeDiagramFamily::Flowchart && graph.groups.empty() && CanUseLayers(graph);
    }
    static bool CanUseLayers(const FlowchartModel& graph) noexcept
    {
        const bool flowchart = graph.family == NativeDiagramFamily::Flowchart;
        if ((! flowchart && graph.family != NativeDiagramFamily::State && graph.family != NativeDiagramFamily::Class) || graph.edges.size() < 2u ||
            graph.edges.size() + graph.nodes.size() > FlowchartLayers::Limit)
            return false;
        std::array<bool, FlowchartLayers::Limit> loops{};
        for (const auto& node : graph.nodes)
            if (node.shape == FlowchartShape::Note)
                return false;
        for (const auto& edge : graph.edges)
        {
            if (! edge.fromCardinality.empty() || ! edge.toCardinality.empty())
                return false;
            // The side pocket holds one state transition, and several nested
            // flowchart loops. Class markers keep the relationship layout.
            if (edge.from == edge.to && (graph.family == NativeDiagramFamily::Class || ! SupportsSeparatePorts(graph.nodes[edge.from].shape) ||
                                         (std::exchange(loops[edge.from], true) && ! flowchart)))
                return false;
        }
        return true;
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
            if (graph->family == NativeDiagramFamily::Timeline)
            {
                ArrangeTimeline();
            }
            else if (graph->family == NativeDiagramFamily::Mindmap)
            {
                ArrangeMindmap();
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
    // Two linear passes over at most 177 measured labels. Only the columns
    // inside a section share a deficit when its caption needs more room.
    void ArrangeTimeline() noexcept
    {
        constexpr double gap = 16.0;
        struct Column
        {
            double x{}, width{80.0};
        };
        std::array<Column, MaximumTimelinePeriods> columns{};
        std::size_t count{}, sectionStart{};
        double titleWidth{}, titleHeight{}, sectionWidth{}, sectionHeight{}, periodHeight{};
        const auto fitSection = [&]() noexcept
        {
            if (sectionStart == count)
                return;
            double available{};
            for (auto index = sectionStart; index < count; ++index)
                available += columns[index].width + gap;
            const auto extra = std::max(0.0, sectionWidth + gap - available) / static_cast<double>(count - sectionStart);
            for (auto index = sectionStart; index < count; ++index)
                columns[index].width += extra;
            sectionStart = count;
        };
        for (std::size_t i = 0u; i < graph->nodes.size(); ++i)
        {
            const auto item = graph->nodes[i].timelineItem;
            const auto size = nodeLabels[i];
            if (item == TimelineItem::Title)
            {
                titleWidth  = size.width + 24.0;
                titleHeight = size.height + 16.0;
            }
            else if (item == TimelineItem::Section)
            {
                fitSection();
                sectionWidth  = size.width + 24.0;
                sectionHeight = std::max(sectionHeight, size.height + 16.0);
            }
            else
            {
                if (item == TimelineItem::Period)
                {
                    ++count;
                    periodHeight = std::max(periodHeight, size.height + 16.0);
                }
                columns[count - 1u].width = std::max(columns[count - 1u].width, size.width + 24.0);
            }
        }
        fitSection();
        double width = -gap;
        for (std::size_t i = 0u; i < count; ++i)
            width += columns[i].width + gap;
        const auto contentWidth = std::max(width, titleWidth);
        const auto left         = Margin + (contentWidth - width) / 2.0;
        const auto sectionY     = Margin + titleHeight;
        const auto periodY      = sectionY + sectionHeight;
        const auto axisY        = periodY + periodHeight + gap;
        double x = left, bottom = axisY;
        for (std::size_t i = 0u; i < count; ++i)
        {
            columns[i].x = x;
            x += columns[i].width + gap;
        }
        std::size_t column{};
        double eventY{};
        for (std::size_t i = 0u; i < graph->nodes.size(); ++i)
        {
            const auto item = graph->nodes[i].timelineItem;
            const auto size = nodeLabels[i];
            auto& box       = plan->nodes[i];
            if (item == TimelineItem::Title)
                box.bounds = {Margin, Margin, contentWidth, titleHeight};
            else if (item == TimelineItem::Section)
            {
                auto last = column;
                for (auto j = i + 1u; j < graph->nodes.size() && graph->nodes[j].timelineItem != TimelineItem::Section; ++j)
                    if (graph->nodes[j].timelineItem == TimelineItem::Period)
                        ++last;
                const auto right = columns[last - 1u].x + columns[last - 1u].width;
                box.bounds       = {columns[column].x, sectionY, right - columns[column].x, sectionHeight};
            }
            else if (item == TimelineItem::Period)
            {
                const auto& slot = columns[column++];
                box.bounds       = {slot.x, periodY, slot.width, periodHeight};
                eventY           = axisY + gap;
            }
            else
            {
                const auto& slot = columns[column - 1u];
                box.bounds       = {slot.x, eventY, slot.width, size.height + 16.0};
                eventY += box.bounds.height;
                bottom = std::max(bottom, eventY);
                eventY += 10.0;
            }
            box.label = {box.bounds.x + (box.bounds.width - size.width) / 2.0, box.bounds.y + (box.bounds.height - size.height) / 2.0, size.width, size.height};
        }
        plan->extent = {contentWidth + Margin * 2.0, bottom + Margin};
        if (! Valid(plan->extent))
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        plan->timelineAxis = {left, axisY, width, 0.0};
        Then(Stage::Finish);
    }
    // Parent indices always precede their children. Reserve each subtree once,
    // then pack the two root stacks independently. A large circle only affects
    // its own branch. A node with one child shares that child's centerline.
    void ArrangeMindmap() noexcept
    {
        constexpr double rowGap = 16.0, columnGap = 36.0;
        struct Branch
        {
            double height{}, children{}, next{};
        };
        std::array<Branch, Nodes> branches{};
        const auto append = [=](double& stack, double height) noexcept
        {
            if (stack > 0.0)
                stack += rowGap;
            stack += height;
        };
        for (auto index = plan->nodes.size(); index-- > 1u;)
        {
            auto& branch      = branches[index];
            branch.height     = std::max(plan->nodes[index].bounds.height, branch.children);
            const auto parent = graph->nodes[index].mindParent;
            if (parent)
                append(branches[parent].children, branch.height);
        }
        double left{}, right{};
        for (std::size_t index = 1u; index < plan->nodes.size(); ++index)
        {
            const auto parent = graph->nodes[index].mindParent;
            if (parent)
                mindSide[index] = mindSide[parent];
            else
            {
                mindSide[index] = right <= left ? 1 : -1;
                append(mindSide[index] > 0 ? right : left, branches[index].height);
            }
        }
        auto& root          = plan->nodes.front().bounds;
        const double height = std::max({left, right, root.height});
        root.y              = Margin + (height - root.height) / 2.0;
        double nextLeft = Margin + (height - left) / 2.0, nextRight = Margin + (height - right) / 2.0;
        double minimum = 0.0, maximum = root.width;
        for (std::size_t index = 1u; index < plan->nodes.size(); ++index)
        {
            const auto parent  = graph->nodes[index].mindParent;
            const auto& from   = plan->nodes[parent].bounds;
            auto& to           = plan->nodes[index].bounds;
            auto& branch       = branches[index];
            const bool onRight = mindSide[index] > 0;
            auto& nextTop      = parent ? branches[parent].next : (onRight ? nextRight : nextLeft);
            to.x               = onRight ? from.x + from.width + columnGap : from.x - columnGap - to.width;
            to.y               = nextTop + (branch.height - to.height) / 2.0;
            branch.next        = nextTop + (branch.height - branch.children) / 2.0;
            nextTop += branch.height + rowGap;
            minimum = std::min(minimum, to.x);
            maximum = std::max(maximum, to.x + to.width);
        }
        mindOffset   = Margin - minimum;
        plan->extent = {maximum - minimum + 2.0 * Margin, height + 2.0 * Margin};
        if (! Valid(plan->extent))
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        Then(Stage::MindNodes);
    }
    void MindNodes()
    {
        if (cursor == plan->nodes.size())
        {
            Then(Stage::MindEdges);
            return;
        }
        const auto index = cursor++;
        auto& node       = plan->nodes[index];
        node.bounds.x += mindOffset;
        node.label = {node.bounds.x + (node.bounds.width - nodeLabels[index].width) / 2.0,
                      node.bounds.y + (node.bounds.height - nodeLabels[index].height) / 2.0,
                      nodeLabels[index].width,
                      nodeLabels[index].height};
    }
    void MindEdges()
    {
        if (cursor == graph->edges.size())
        {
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
        placed.path     = {{{first, first, {middle, first.y}, {middle, last.y}, last, last}}};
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
            placed.path         = {{{{x, sequenceY}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}, {x + width, bottom}}}};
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
            placed.path = {{{{fromX, lineY}, {fromX + 24.0, lineY}, {fromX + 24.0, endY}, {toX, endY}, {toX, endY}, {toX, endY}}}};
        else
            placed.path = {{{{fromX, lineY}, {fromX, lineY}, {fromX, lineY}, {toX, lineY}, {toX, lineY}, {toX, lineY}}}};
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
                if (! ranksBalanced && (graph->family == NativeDiagramFamily::Flowchart || layers) && SingleRegion() && ! hasNotes &&
                    std::ranges::all_of(plan->edges, [](const auto& edge) { return edge.route == FlowchartRoute::Forward; }))
                {
                    balanceRemaining = rankedCount;
                    Then(Stage::BalanceChoose);
                    return;
                }
                if (layers)
                {
                    BeginLayers();
                    return;
                }
                compactRouting = ranksBalanced && std::ranges::all_of(graph->edges, [](const auto& edge) { return edge.label.empty(); }) &&
                                 std::ranges::any_of(std::span(rankOrder).first(graph->nodes.size()),
                                                     [&](const auto node) { return incoming[node] > 1u || outgoing[node] > 1u; });
                for (std::size_t node = 0u; compactRouting && node < graph->nodes.size(); ++node)
                    if ((incoming[node] > 1u || outgoing[node] > 1u) && ! FlatAttachmentSide(graph->nodes[node].shape))
                        compactRouting = false;
                routeCycles = graph->family == NativeDiagramFamily::Flowchart && SingleRegion() && ! hasNotes &&
                              std::ranges::any_of(plan->edges, [](const auto& edge) { return edge.route != FlowchartRoute::Forward; });
                if (routeCycles && graph->edges.size() >= 3u && graph->nodes.size() >= 3u)
                    routeSearch = std::make_unique_for_overwrite<OrthogonalSearch>();
                for (std::size_t node = 0u; node < graph->nodes.size(); ++node)
                    ++rowCount[rank[node]];
                // A single path through nested frames has one unobstructed
                // centerline. Reserve space for its boundary ports and titles.
                groupedChain =
                    graph->family == NativeDiagramFamily::Flowchart && ! SingleRegion() && ! hasNotes && graph->edges.size() + 1u == graph->nodes.size();
                for (std::size_t node = 0u; groupedChain && node < graph->nodes.size(); ++node)
                    groupedChain = incoming[node] <= 1u && outgoing[node] <= 1u && rowCount[rank[node]] == 1u;
                // A matching of two equal-width ranks can use parallel direct
                // routes after ordering targets by their source. Restrict this
                // to complete, isolated pairs so no unrelated route or group
                // can be crossed by the reordered nodes.
                const auto count = graph->edges.size();
                alignedPairs     = count > 1u && graph->nodes.size() == 2u * count && SingleRegion() && ! hasNotes && ! hasCardinality;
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
                if (graph->family == NativeDiagramFamily::Flowchart && SingleRegion() && ! hasNotes && ! alignedPairs && graph->edges.size() > 1u)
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
    void BeginLayers() noexcept
    {
        auto& work = *layers;
        work.nodes = work.count = graph->nodes.size();
        work.edgeCount          = graph->edges.size();
        routeCycles             = true;
        for (std::size_t n = 0u; n < work.nodes; ++n)
        {
            work.items[n].first = work.items[n].last = work.items[n].caption = rank[n] * 2u;
            work.items[n].mask                                               = graph->nodes[n].groupMask;
            maximumRank                                                      = std::max(maximumRank, rank[n]);
            rowLabelGap[rank[n]]                                             = RankGap;
        }
        for (std::size_t i = 0u; i < work.edgeCount; ++i)
        {
            const auto& edge = graph->edges[i];
            if (edge.from == edge.to)
            {
                startPort[i]         = ++loopCount[edge.from];
                laneOffset[i]        = loopWidth[edge.from] + 20.0;
                loopWidth[edge.from] = laneOffset[i] + Cross(edgeLabels[i]) + Margin;
                continue;
            }
            auto& link  = work.links[i];
            link.top    = rank[edge.from] < rank[edge.to] ? edge.from : edge.to;
            link.bottom = link.top == edge.from ? edge.to : edge.from;
            link.track  = work.count++;
            auto& track = work.items[link.track];
            track.first = rank[link.top] * 2u + 1u;
            track.last  = rank[link.bottom] * 2u - 1u;
            track.left = track.right = Cross(edgeLabels[i]) / 2.0;
            const auto gap           = (rank[link.top] + rank[link.bottom] - 1u) / 2u;
            track.caption            = gap * 2u + 1u;
            track.mask               = static_cast<std::uint16_t>(work.items[edge.from].mask & work.items[edge.to].mask);
            // A bridge can occupy the last elbow before the label band.
            // Preserve a visible stretch of stroke past the caption backing.
            if (! edge.label.empty())
                rowLabelGap[gap] = std::max(rowLabelGap[gap], Major(edgeLabels[i]) + 2.0 * PortGap);
        }
        work.frameCount = graph->groups.size();
        for (std::size_t g = 0u; g < work.frameCount; ++g)
        {
            auto& frame = work.frames[g];
            for (std::size_t i = 0u; i < work.count; ++i)
                if (work.items[i].mask & (1u << g))
                {
                    ++frame.members;
                    frame.first = std::min(frame.first, work.items[i].first);
                    frame.last  = std::max(frame.last, work.items[i].last);
                }
        }
        // Reserve every border and title that opens or closes at a rank.
        // Turns stay outside, so each entry crosses its frame at right angles.
        for (std::size_t n = 0u; n < work.nodes; ++n)
        {
            double above{}, below{};
            for (std::size_t g = 0u; g < work.frameCount; ++g)
                if (work.items[n].mask & (1u << g))
                {
                    if (work.frames[g].first == rank[n] * 2u)
                        above += Major(groupLabels[g]) + 2.0 * Margin;
                    if (work.frames[g].last == rank[n] * 2u)
                        below += Margin;
                }
            frameBefore[rank[n]] = std::max(frameBefore[rank[n]], above);
            frameAfter[rank[n]]  = std::max(frameAfter[rank[n]], below);
        }
        Then(Stage::LayerOrder);
    }
    void LayerPorts(std::size_t node) noexcept
    {
        auto& work          = *layers;
        auto& bounds        = plan->nodes[node].bounds;
        const auto shape    = plan->nodes[node].shape;
        const bool terminal = shape == FlowchartShape::StateInitial || shape == FlowchartShape::StateFinal;
        for (bool top : {true, false})
        {
            std::size_t count{};
            for (const auto& link : std::span(work.links).first(work.edgeCount))
                count += link.track && (top ? link.top : link.bottom) == node;
            if (! count)
                continue;
            // Two attachments at different depths of one slanted side have
            // no common approach line. Leave those to the shared center port.
            if (horizontal && count > 1u && shape >= FlowchartShape::Asymmetric && shape <= FlowchartShape::ReverseTrapezoid)
            {
                Fail(FlowchartLayoutIssue::DiagramExtent);
                return;
            }
            const auto pitch = terminal ? std::min(10.0, bounds.width / static_cast<double>(count)) : 14.0;
            const auto half  = static_cast<double>(count - 1u) / 2.0;
            if (! terminal)
            {
                bounds.width = std::max(bounds.width, 2.0 * (half * pitch + 10.0));
                // Only the middle half of these faces is straight.
                if (shape >= FlowchartShape::Asymmetric && shape <= FlowchartShape::ReverseTrapezoid)
                    bounds.width = std::max(bounds.width, 4.0 * half * pitch + Margin);
            }
            for (auto& link : std::span(work.links).first(work.edgeCount))
            {
                if (! link.track || (top ? link.top : link.bottom) != node)
                    continue;
                std::size_t preceding{};
                for (const auto& peer : std::span(work.links).first(work.edgeCount))
                    preceding += peer.track && (top ? peer.top : peer.bottom) == node && work.position[peer.track] < work.position[link.track];
                (top ? link.topPort : link.bottomPort) = (static_cast<double>(preceding) - half) * pitch;
            }
        }
        if (loopCount[node])
            bounds.height = std::max(bounds.height, 2.0 * (static_cast<double>(loopCount[node]) * 9.0 + Margin));
        work.items[node].left  = bounds.width / 2.0;
        work.items[node].right = bounds.width / 2.0 + loopWidth[node];
        rowHeight[rank[node]]  = std::max(rowHeight[rank[node]], bounds.height);
        for (std::size_t i = 0u; i < work.edgeCount; ++i)
            if (! work.links[i].track && graph->edges[i].from == node)
                rowHeight[rank[node]] = std::max(rowHeight[rank[node]], Major(edgeLabels[i]));
    }

    // Project the ordered tracks onto a flat face. Reserve room for all
    // neighbors before snapping, so one alignment cannot mask another port.
    void AlignLayerPorts(std::size_t node, bool top) noexcept
    {
        const auto shape = plan->nodes[node].shape;
        if (! FlatAttachmentSide(shape))
            return;
        auto& work        = *layers;
        const auto half   = plan->nodes[node].bounds.width / 2.0 - 9.0;
        const auto offset = [&](std::size_t i) -> double& { return top ? work.links[i].topPort : work.links[i].bottomPort; };
        const auto ideal  = [&](std::size_t i) { return work.items[work.links[i].track].x - work.items[node].x; };
        FlowchartLayers::Order face{};
        std::size_t count{};
        for (std::size_t i = 0u; i < work.edgeCount; ++i)
            if (work.links[i].track && (top ? work.links[i].top : work.links[i].bottom) == node)
                face[count++] = i;
        const auto ports = std::span(face).first(count);
        std::ranges::sort(ports, {}, [&](std::size_t i) { return work.position[work.links[i].track]; });
        // A track that meets the face runs straight into it. The others turn
        // near the middle, in the room left between their straight neighbors.
        constexpr double pitch = 14.0;
        const auto following   = [&](std::size_t i) { return pitch * static_cast<double>(count - 1u - i); };
        const auto straight    = [&](std::size_t i)
        { return ideal(ports[i]) >= -half + pitch * static_cast<double>(i) && ideal(ports[i]) <= half - following(i); };
        const auto reach = std::min(half, 32.0 * static_cast<double>(count - 1u));
        double low       = -half;
        for (std::size_t i = 0u; i < count; ++i)
        {
            double high = half - following(i);
            for (std::size_t later = i + 1u; later < count; ++later)
                if (straight(later))
                {
                    high = std::min(high, ideal(ports[later]) - pitch * static_cast<double>(later - i));
                    break;
                }
            auto place = ideal(ports[i]);
            if (count == 1u && ! straight(i))
                return;
            if (! straight(i))
                place = std::clamp(place, -reach + pitch * static_cast<double>(i), reach - following(i));
            offset(ports[i]) = std::max(low, std::min(place, high));
            low              = offset(ports[i]) + pitch;
        }
    }

    // A link alone on one face can follow the port at its other end. Slide the
    // whole line there when its neighbors keep their distance.
    void StraightenLayerLink(std::size_t index) noexcept
    {
        auto& work = *layers;
        auto& link = work.links[index];
        if (! link.track)
            return;
        for (const bool top : {true, false})
        {
            const auto node  = top ? link.top : link.bottom;
            const auto other = top ? link.bottom : link.top;
            const auto x     = work.items[other].x + (top ? link.bottomPort : link.topPort);
            const auto alone = std::ranges::count_if(std::span(work.links).first(work.edgeCount),
                                                     [&](const auto& peer) { return peer.track && (top ? peer.top : peer.bottom) == node; }) == 1;
            if (! alone || ! FlatAttachmentSide(plan->nodes[node].shape) || std::abs(x - work.items[node].x) > plan->nodes[node].bounds.width / 2.0 - 9.0)
                continue;
            bool clear = true;
            for (std::size_t i = 0u; clear && i < work.count; ++i)
                if (i != link.track && work.Meets(link.track, i))
                    clear = work.position[i] < work.position[link.track] ? x - work.items[i].x >= work.Separation(i, link.track)
                                                                         : work.items[i].x - x >= work.Separation(link.track, i);
            if (! clear)
                continue;
            work.items[link.track].x               = x;
            (top ? link.topPort : link.bottomPort) = x - work.items[node].x;
            return;
        }
    }

    // Peel outer turns first at either face of a rank. Overlapping spans
    // use different bend levels. Disjoint spans share the same clear band.
    void LayerBends(std::size_t row, bool top) noexcept
    {
        auto& work       = *layers;
        const auto node  = [&](std::size_t i) { return top ? work.links[i].top : work.links[i].bottom; };
        const auto port  = [&](std::size_t i) { return work.items[node(i)].x + (top ? work.links[i].topPort : work.links[i].bottomPort); };
        const auto track = [&](std::size_t i) { return work.items[work.links[i].track].x; };
        FlowchartLayers::Order turns{};
        std::size_t count{};
        for (std::size_t i = 0u; i < work.edgeCount; ++i)
            if (work.links[i].track && rank[node(i)] == row)
                turns[count++] = i;
        auto ordered        = std::span(turns).first(count);
        const auto priority = [&](std::size_t i)
        {
            const bool left = track(i) < port(i);
            return std::pair{! left, left ? port(i) : -port(i)};
        };
        std::ranges::sort(ordered, [&](auto a, auto b) { return priority(a) < priority(b); });
        constexpr double elbowGap = 12.0, bridgeGap = 20.0;
        const auto gap = [&](std::size_t a, std::size_t b)
        {
            if (port(a) == track(a) || port(b) == track(b) ||
                std::max(std::min(port(a), track(a)), std::min(port(b), track(b))) >
                    std::min(std::max(port(a), track(a)), std::max(port(b), track(b))) + Margin)
                return 0.0;
            return (port(a) < port(b)) != (track(a) < track(b)) ? bridgeGap : elbowGap;
        };
        const auto bend = [&](std::size_t i) -> double& { return top ? work.links[i].topBend : work.links[i].bottomBend; };
        auto& faceDepth = top ? after[row] : before[row];
        FlowchartLayers::Order levels{};
        bool crossing{};
        for (std::size_t i = 0u; i < count; ++i)
        {
            const auto current = turns[i];
            levels[current]    = 1u;
            for (std::size_t j = 0u; j < i; ++j)
            {
                const auto prior    = turns[j];
                const auto distance = gap(prior, current);
                if (distance > 0.0)
                    levels[current] = std::max(levels[current], 1u + levels[prior]);
                crossing = crossing || distance > PortGap;
            }
            faceDepth     = std::max(faceDepth, levels[current]);
            bend(current) = static_cast<double>(levels[current]) * PortGap;
        }
        // The crossing order is fixed by the two faces. Re-route the
        // overlapping turns together inside this band. An earlier elbow
        // must clear each later one, with extra room for a bridge where
        // their endpoint order inverts. Keep the ports, tracks, labels,
        // total length, number of turns and rank spacing fixed.
        if (! crossing)
            return;
        // Propagate latest feasible bend positions from the caption band,
        // then choose the closest feasible position to each original lane.
        std::array<double, FlowchartLayers::Limit> limit{}, chosen{};
        const auto maximumBend = static_cast<double>(faceDepth) * PortGap;
        limit.fill(maximumBend);
        for (std::size_t i = count; i > 0u; --i)
        {
            const auto later = turns[i - 1u];
            for (std::size_t j = 0u; j + 1u < i; ++j)
            {
                const auto earlier  = turns[j];
                const auto distance = gap(earlier, later);
                if (distance == 0.0)
                    continue;
                if (distance > PortGap)
                {
                    limit[later] = std::min(limit[later], maximumBend + PortGap - distance);
                }
                limit[earlier] = std::min(limit[earlier], limit[later] - distance);
            }
        }
        for (std::size_t i = 0u; i < count; ++i)
        {
            const auto current = turns[i];
            double earliest    = elbowGap;
            for (std::size_t j = 0u; j < i; ++j)
                if (const auto distance = gap(turns[j], current); distance > 0.0)
                    earliest = std::max(earliest, chosen[turns[j]] + distance);
            if (earliest > limit[current])
                return;
            chosen[current] = std::clamp(bend(current), earliest, limit[current]);
        }
        for (auto current : ordered)
            bend(current) = chosen[current];
    }
    void AdvanceLayers() noexcept
    {
        auto& work = *layers;
        if (stage == Stage::LayerOrder)
        {
            if (work.AdvanceOrder(cursor))
                Then(Stage::LayerPorts);
            else
                cursor = (cursor + 1u) % work.count;
        }
        else if (stage == Stage::LayerPorts)
        {
            LayerPorts(cursor++);
            if (! done && cursor == work.nodes)
            {
                // Height is cheap in a column of text, width shrinks every
                // glyph. Stagger captions once a downward layout is too wide.
                if (! horizontal && ! work.staggered && work.BeginNarrow())
                {
                    Then(Stage::LayerNarrow);
                    return;
                }
                work.Compact();
                Then(Stage::LayerAlign);
            }
        }
        else if (stage == Stage::LayerNarrow)
        {
            work.Narrow(cursor % work.count);
            if (++cursor == work.count * 2u)
            {
                for (std::size_t i = 0u; i < work.edgeCount; ++i)
                    if (work.links[i].track && edgeLabels[i].width > 0.0)
                    {
                        auto& gap = rowLabelGap[work.items[work.links[i].track].caption / 2u];
                        gap       = std::max(gap, Major(edgeLabels[i]) + 2.0 * PortGap);
                    }
                Then(Stage::LayerPorts);
            }
        }
        else if (stage == Stage::LayerAlign)
        {
            const auto pass = cursor / work.count;
            const auto slot = cursor % work.count;
            work.Align(slot, pass);
            if (++cursor == work.count * 10u)
                Then(Stage::LayerBends);
        }
        else
        {
            // Both ends of every line settle before any turn is assigned.
            const auto rows = maximumRank + 1u;
            if (cursor < rows)
            {
                for (std::size_t n = 0u; n < work.nodes; ++n)
                    if (rank[n] == cursor)
                    {
                        AlignLayerPorts(n, true);
                        AlignLayerPorts(n, false);
                    }
            }
            else if (cursor < rows + work.edgeCount)
                StraightenLayerLink(cursor - rows);
            else
            {
                const auto row = cursor - rows - work.edgeCount;
                LayerBends(row, true);
                LayerBends(row, false);
            }
            if (++cursor == rows * 2u + work.edgeCount)
                Then(Stage::RowPositions);
        }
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
            if (graph->family == NativeDiagramFamily::Flowchart && SingleRegion() && ! hasNotes && ! hasCardinality)
                for (std::size_t row = 0u; ! hasDenseRoutes && row < graph->nodes.size(); ++row)
                    hasDenseRoutes = denseRanks[row] && labeledRanks[row];
            Then(Stage::Ports);
            return;
        }
        const auto index = cursor++;
        const auto& edge = graph->edges[index];
        if (edge.relation == FlowchartRelation::Note || plan->edges[index].route != FlowchartRoute::Forward || rank[edge.to] != rank[edge.from] + 1u)
            return;
        const auto row = rank[edge.from];
        if (routeCycles && ! horizontal && outgoing[edge.from] >= 3u)
            rowLabelGap[row] = std::max(rowLabelGap[row], RankGap + 2.0 * PortGap);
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
        const bool adjacent = ! parallel && SingleRegion() && ! hasNotes && placed.route == FlowchartRoute::Forward && rank[edge.to] == row + 1u;
        // Use the separate approach lanes where a dense rank needs room for labels.
        // Unlabeled joins keep the existing direct corridors and rank ordering.
        placed.separateCrossings = adjacent && hasDenseRoutes && denseRanks[row] && labeledRanks[row] && FlatAttachmentSide(graph->nodes[edge.from].shape) &&
                                   FlatAttachmentSide(graph->nodes[edge.to].shape);
        if (relationshipAttachments && (compactRouting || routeCycles || hasCardinality || placed.separateCrossings))
        {
            const auto reserve = [&](std::size_t node, std::size_t side, FlowchartSize label)
            {
                auto& slots       = relationshipAttachments->sides[node][side];
                const auto width  = std::max(routeCycles && horizontal ? 10.0 : PortGap, Cross(label) + Margin);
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
        direct[index] = groupedChain || alignedPairs || (adjacent && (routeCycles || placed.separateCrossings || edge.label.empty() || ! denseRanks[row]));
        const auto groupMask = graph->nodes[edge.from].groupMask;
        // Keep authored bundles in their reserved lanes. In horizontal cyclic
        // graphs a measured label can follow a clear long-axis corridor.
        const bool nearbyReturn = back && row > rank[edge.to] && row - rank[edge.to] <= 2u;
        const bool localReturn  = routeCycles && back && (nearbyReturn || horizontal || graph->edges.size() <= 64u) &&
                                  edge.style != FlowchartLineStyle::Invisible && SupportsSeparatePorts(graph->nodes[edge.from].shape) &&
                                  SupportsSeparatePorts(graph->nodes[edge.to].shape);
        const bool forwardSkip  = graph->family == NativeDiagramFamily::Flowchart && ! hasNotes && ! direct[index] && placed.route == FlowchartRoute::Forward &&
                                  (edge.label.empty() || (routeCycles && horizontal)) && groupMask == graph->nodes[edge.to].groupMask &&
                                  ((! sharedEnclosure && groupMask != 0u) || rank[edge.to] > row + 1u);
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
        if (groupedChain)
        {
            // Center the caption between the exit and entry frames. Each
            // nested title consumes its measured width in LR/RL diagrams.
            double enter{}, leave{};
            for (std::size_t g = 0u; g < graph->groups.size(); ++g)
            {
                const auto bit = 1u << g;
                if ((graph->nodes[edge.from].groupMask ^ graph->nodes[edge.to].groupMask) & bit)
                {
                    if (graph->nodes[edge.from].groupMask & bit)
                        leave += Margin;
                    else
                        enter += Major(groupLabels[g]) + 2.0 * Margin;
                }
            }
            rowLabelGap[row]  = Major(edgeLabels[index]) + enter + leave + 2.0 * Margin;
            laneOffset[index] = (leave - enter) / 2.0;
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
        // Keep labeled, rank-skipping siblings in a single ordered band.
        // Splitting the fan across opposite faces breaks label pitch and
        // places some of its lanes among the returns. Choose the flank
        // from the midpoint of the two outer targets, with stable ties.
        auto firstTarget = position(edge.to);
        auto lastTarget  = firstTarget;
        if (routeCycles && ! back && ! edge.label.empty() && outgoing[edge.from] > 1u && rank[edge.to] > rank[edge.from] + 1u)
            for (const auto& sibling : graph->edges)
                if (sibling.from == edge.from && rank[sibling.to] == rank[edge.to] && ! sibling.label.empty())
                {
                    const auto target = position(sibling.to);
                    firstTarget       = std::min(firstTarget, target);
                    lastTarget        = std::max(lastTarget, target);
                }
        const bool left  = back || ((ranksBalanced || routeCycles) && position(edge.from) + .5 * (firstTarget + lastTarget) < 1.0);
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
        rowTop[row]    = rowY + static_cast<double>(before[row]) * PortGap + frameBefore[row];
        const auto gap = std::max({RankGap, rowLabelGap[row], denseArrivalDepth[row] + denseLabelHeight[row] + denseLabelFallback[row] + Margin});
        rowY           = rowTop[row] + rowHeight[row] + frameAfter[row] + static_cast<double>(after[row]) * PortGap + gap;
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
            if (! layers && graph->groups.size() == 1u && graph->groups[0u].parentMask == 0u && graph->nodes.size() == 3u && maximumRank == 1u && ! hasNotes)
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
            Then(hasNotes ? Stage::NotePositions : sharedEnclosure || layers ? Stage::Routes : Stage::GroupPositions);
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
        node.bounds.x = layers ? layers->items[index].x - node.bounds.width / 2.0 : rowCursor[node.rank];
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
            Then(layers ? Stage::TransformNodes : sharedEnclosure ? Stage::StraightenSteps : Stage::Routes);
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
        if (layers || (sharedEnclosure && index + 1u == graph->groups.size()))
            for (std::size_t e = 0u; e < plan->edges.size(); ++e)
            {
                const auto& edge = plan->edges[e];
                if (layers && ! (graph->nodes[graph->edges[e].from].groupMask & graph->nodes[graph->edges[e].to].groupMask & bit))
                    continue;
                for (auto point : edge.path)
                    include({point.x, point.y, 0.0, 0.0});
                if (edge.hasLabel)
                    include(edge.label);
            }
        for (std::size_t child = index + 1u; child < graph->groups.size(); ++child)
            if (graph->groups[child].parentMask & bit)
                include(plan->groups[child].bounds);
        if (! any)
        {
            Fail(FlowchartLayoutIssue::DiagramExtent);
            return;
        }
        const auto title = groupLabels[index];
        if (groupedChain && (graph->nodes[rankOrder.front()].groupMask & bit) == 0u)
        {
            // Keep the entry perpendicular to the frame. The title ends
            // before the port instead of interrupting the line into the node.
            const auto port = bandLeft + bandWidth / 2.0;
            left            = std::min(left, port - Margin - Cross(title));
        }
        const auto width = std::max(right - left + 16.0, Cross(title) + 16.0);
        auto& result     = plan->groups[index];
        result.bounds    = {left - 8.0, top - Major(title) - 16.0, width, bottom - top + Major(title) + 24.0};
        result.label     = {result.bounds.x + 8.0, result.bounds.y + 4.0, Cross(title), Major(title)};
        if (layers)
            PlaceTitle(result);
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
    // Entries cross the title band on their way to the first rank. Take the
    // leftmost clear stretch, widening the frame only when none is left.
    void PlaceTitle(FlowchartPlacedGroup& group) const noexcept
    {
        auto x             = group.label.x;
        const auto covered = [&]() -> const Connector*
        {
            for (const auto& edge : plan->edges)
                if (edge.style != FlowchartLineStyle::Invisible && TouchesConnector({x, group.label.y, group.label.width, group.label.height}, edge.path, 4.0))
                    return &edge.path;
            return nullptr;
        };
        for (std::size_t tries = 0u; tries <= plan->edges.size(); ++tries)
        {
            const auto* path = covered();
            if (! path)
                break;
            for (std::size_t leg = 1u; leg < path->size(); ++leg)
            {
                const auto line = SegmentBounds((*path)[leg - 1u], (*path)[leg]);
                if (Touches({x, group.label.y, group.label.width, group.label.height}, line, 4.0))
                    x = std::max(x, line.x + line.width + Margin);
            }
        }
        group.label.x      = x;
        group.bounds.width = std::max(group.bounds.width, x + group.label.width + Margin - group.bounds.x);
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
        placed.path = {{{first, first, {outer, first.y}, {outer, last.y}, last, last}}};
        if (useOrdering && ! restoringRoutes)
        {
            std::ranges::copy(placed.path, originalPaths[index].begin());
            for (auto& point : originalPaths[index])
                point.x += originalX[edge.from] - node.bounds.x;
        }
        placed.relation = edge.relation;
        placed.style    = edge.style;
        placed.hasArrow = edge.arrow;
        const auto tip  = edge.markerAtStart ? first : last;
        // Nested loops end nine units apart, so their heads stay a little slimmer.
        placed.arrow    = {{tip, {tip.x + ArrowLength, tip.y - 4.0}, {tip.x + ArrowLength, tip.y + 4.0}}};
        placed.hasLabel = ! edge.label.empty();
        placed.label    = {outer + 4.0, mid - Major(edgeLabels[index]) / 2.0, Cross(edgeLabels[index]), Major(edgeLabels[index])};
    }
    // A lone entry can follow the decision tip without squeezing a second
    // branch into its port. Move the entire first node by half a pitch.
    void AlignEntry() noexcept
    {
        if (! routeCycles || ! relationshipAttachments || rowCount[0] != 1u || rowCount[1] != 1u || useOrdering)
            return;
        for (const auto& model : graph->edges)
        {
            auto& entry          = plan->nodes[model.from];
            const auto& decision = plan->nodes[model.to];
            if (entry.rank != 0u || decision.rank != 1u || decision.shape != FlowchartShape::Diamond || ! model.label.empty() || incoming[model.from] != 0u ||
                outgoing[model.from] != 2u || incoming[model.to] != 1u || relationshipAttachments->sides[model.from][1u].count != 2u)
                continue;
            const auto axis = decision.bounds.x + decision.bounds.width / 2.0;
            for (const auto& peer : graph->edges)
                if (peer.from == model.from && peer.to != model.to)
                {
                    const auto& bounds = plan->nodes[peer.to].bounds;
                    const auto pitch   = horizontal ? 10.0 : PortGap;
                    const auto center  = bounds.x + bounds.width / 2.0;
                    const auto delta   = axis + std::copysign(pitch / 2.0, center - axis) - (entry.bounds.x + entry.bounds.width / 2.0);
                    if (center != axis && std::abs(delta) <= pitch && entry.bounds.x + delta >= bandLeft &&
                        entry.bounds.x + entry.bounds.width + delta <= bandLeft + bandWidth)
                    {
                        entry.bounds.x += delta;
                        entry.label.x += delta;
                    }
                    return;
                }
        }
    }
    void Routes()
    {
        if (! cursor && ! layers)
            AlignEntry();
        if (cursor == plan->edges.size())
        {
            Then(layers ? Stage::LayerJoins : useOrdering && ! restoringRoutes ? Stage::RouteCompare : AfterRouting());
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
            placed.path     = {{{first, first, first, last, last, last}}};
            placed.relation = edge.relation;
            placed.style    = edge.style;
            return;
        }
        const auto back = placed.route == FlowchartRoute::Back;
        const auto departure =
            layers ? (back ? layers->links[index].bottomBend : layers->links[index].topBend) : static_cast<double>(startPort[index]) * PortGap;
        const auto arrivalOffset =
            layers ? (back ? layers->links[index].topBend : layers->links[index].bottomBend) : static_cast<double>(endPort[index]) * PortGap;
        const auto upperFace  = [&](std::size_t row) { return rowTop[row] - frameBefore[row]; };
        const auto lowerFace  = [&](std::size_t row) { return rowTop[row] + rowHeight[row] + frameAfter[row]; };
        const auto first      = back ? upperFace(from.rank) - departure : lowerFace(from.rank) + departure;
        const auto last       = back ? lowerFace(to.rank) + arrivalOffset : upperFace(to.rank) - arrivalOffset;
        const auto attachment = [&](const auto& node, std::size_t nodeIndex, std::size_t sideIndex, bool source)
        {
            if (! relationshipAttachments)
                return node.bounds.x + node.bounds.width / 2.0;
            const auto& side  = relationshipAttachments->sides[nodeIndex][sideIndex];
            const auto& ports = relationshipAttachments->ports[index];
            auto offset       = source ? ports.from : ports.to;
            if (offset == 0.0)
                return node.bounds.x + node.bounds.width / 2.0;
            const bool entity = graph->family == NativeDiagramFamily::EntityRelationship;
            if (side.count > 1u && (entity || compactRouting || routeCycles || placed.separateCrossings))
            {
                const auto opposite = source ? edge.to : edge.from;
                const auto center   = [&](std::size_t nodeId)
                {
                    const auto& bounds = plan->nodes[nodeId].bounds;
                    return bounds.x + bounds.width / 2.0;
                };
                // Each ER caption starts four DIPs after the port. Use the same
                // inset in every measured slot. Centering ports independently
                // would overlap a wide caption followed by a narrow one.
                const auto pitch = [&](std::size_t i, bool start)
                {
                    if (entity)
                        return std::max(PortGap, Cross(start ? fromCardinalities[i] : toCardinalities[i]) + Margin);
                    return routeCycles && horizontal ? 10.0 : PortGap;
                };
                offset = (entity ? PortGap : pitch(index, source)) / 2.0;
                for (std::size_t other = 0u; other < graph->edges.size(); ++other)
                {
                    const auto& candidate = graph->edges[other];
                    const bool otherBack  = plan->edges[other].route == FlowchartRoute::Back;
                    const bool departs    = (source || routeCycles || entity) && candidate.from == nodeIndex && (otherBack ? 0u : 1u) == sideIndex &&
                                            relationshipAttachments->ports[other].from != 0.0;
                    const bool arrives    = (! source || routeCycles || entity) && candidate.to == nodeIndex && (otherBack ? 1u : 0u) == sideIndex &&
                                            relationshipAttachments->ports[other].to != 0.0;
                    if (! departs && ! arrives)
                        continue;
                    const auto target = departs ? candidate.to : candidate.from;
                    // Keep the outside slot available on the short return's
                    // near flank. A narrow face cannot cross two port pitches
                    // after the forward branch has taken its place.
                    const auto flank = [&](const auto& link)
                    {
                        const auto axis = bandLeft + bandWidth * .5;
                        const bool outside =
                            horizontal && rank[link.from] <= rank[link.to] + 2u && center(link.from) > axis && center(link.to) >= axis - Margin;
                        return outside ? std::numeric_limits<double>::max() : -1.0;
                    };
                    const auto order = routeCycles && otherBack ? flank(candidate) : center(target);
                    const auto own   = routeCycles && back ? flank(edge) : center(opposite);
                    if (std::pair{order, other} < std::pair{own, index})
                        offset += pitch(other, departs);
                }
            }
            return node.bounds.x + (side.count > 1u ? (node.bounds.width - side.width) / 2.0 + offset : node.bounds.width / 2.0);
        };
        auto fromX = attachment(from, edge.from, back ? 0u : 1u, true);
        auto toX   = attachment(to, edge.to, back ? 1u : 0u, false);
        if (layers)
        {
            const auto& link = layers->links[index];
            fromX += back ? link.bottomPort : link.topPort;
            toX += back ? link.topPort : link.bottomPort;
        }
        const bool mayStraighten = ! placed.separateCrossings || (routeCycles && edge.label.empty());
        if ((compactRouting || routeCycles) && direct[index] && relationshipAttachments && mayStraighten)
        {
            // Keep the shared ports fixed and move an unshared attachment onto
            // the opposite port when both faces admit a straight route.
            const auto admits = [](const FlowchartPlacedNode& node, double x) noexcept
            { return FlatAttachmentSide(node.shape) && x >= node.bounds.x + Margin && x <= node.bounds.x + node.bounds.width - Margin; };
            const auto soleSource = relationshipAttachments->sides[edge.from][1u].count == 1u;
            const auto soleTarget = relationshipAttachments->sides[edge.to][0u].count == 1u;
            // Reserve the tip of an aligned decision for its only input. A
            // two-slot flat face can spare half a pitch and still leave a
            // full margin for the other connector, even before returns move.
            const bool centeredDecision = routeCycles && ! horizontal && soleTarget && to.shape == FlowchartShape::Diamond &&
                                          relationshipAttachments->sides[edge.from][1u].count == 2u && std::abs(fromX - toX) <= PortGap / 2.0;
            if ((soleSource || centeredDecision) && admits(from, toX))
                fromX = toX;
            else if (soleTarget && admits(to, fromX))
                toX = fromX;
        }
        // Adjacent ranks have a measured, empty label corridor. Long/back and
        // parallel routes retain their separate exterior lanes.
        const auto fromInset =
            layers        ? LayerInset(from, fromX - (from.bounds.x + from.bounds.width / 2.0))
            : routeCycles ? AttachmentInset(from.shape, from.bounds.width / 2.0, from.bounds.height / 2.0, fromX - (from.bounds.x + from.bounds.width / 2.0))
                          : 0.0;
        const auto toInset     = layers ? LayerInset(to, toX - (to.bounds.x + to.bounds.width / 2.0))
                                 : routeCycles
                                     ? AttachmentInset(to.shape, to.bounds.width / 2.0, to.bounds.height / 2.0, toX - (to.bounds.x + to.bounds.width / 2.0))
                                     : 0.0;
        const auto start       = back ? from.bounds.y + fromInset : from.bounds.y + from.bounds.height - fromInset;
        const auto end         = back ? to.bounds.y + to.bounds.height - toInset : to.bounds.y + toInset;
        const auto cross       = layers             ? layers->items[layers->links[index].track].x
                                 : direct[index]    ? toX
                                 : leftRoute[index] ? Margin + leftWidth - laneOffset[index] - laneWidth[index]
                                                    : bandLeft + bandWidth + Margin + laneOffset[index];
        placed.path            = {{{{fromX, start}, {fromX, first}, {cross, first}, {cross, last}, {toX, last}, {toX, end}}}};
        const auto labelMiddle = routeCycles && direct[index] && from.shape == FlowchartShape::Diamond
                                     ? (rowTop[from.rank] + rowHeight[from.rank] + static_cast<double>(after[from.rank]) * PortGap + rowTop[to.rank] -
                                        static_cast<double>(before[to.rank]) * PortGap) /
                                           2.0
                                     : (first + last) / 2.0 + (groupedChain ? laneOffset[index] : 0.0);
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
            placed.path             = {{{{fromX, start}, {fromX, first}, {column, first}, {column, arrival}, {toX, arrival}, {toX, end}}}};
        }
        else if (direct[index] && (compactRouting || routeCycles || ! edge.label.empty()))
            placed.path = {{{{fromX, start}, {fromX, labelMiddle}, {fromX, labelMiddle}, {toX, labelMiddle}, {toX, labelMiddle}, {toX, end}}}};
        if (useOrdering && ! restoringRoutes)
        {
            auto& original = originalPaths[index];
            std::ranges::copy(placed.path, original.begin());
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
        placed.relation       = edge.relation;
        placed.style          = edge.style;
        placed.erFrom         = edge.erFrom;
        placed.erTo           = edge.erTo;
        placed.hasArrow       = edge.arrow;
        const auto markerX    = edge.markerAtStart ? fromX : toX;
        const auto markerY    = edge.markerAtStart ? start : end;
        const auto markerSign = back != edge.markerAtStart ? 1.0 : -1.0;
        // A head never reaches past the last bend of its own connector.
        const auto markerLeg   = edge.markerAtStart ? std::abs(placed.path[1u].y - start) : std::abs(end - placed.path[4u].y);
        const auto base        = markerY + markerSign * (markerLeg > 0.0 ? std::min(ArrowLength, std::max(Margin, markerLeg)) : ArrowLength);
        placed.arrow           = {{{markerX, markerY}, {markerX - ArrowHalfWidth, base}, {markerX + ArrowHalfWidth, base}}};
        const auto middle      = markerY + markerSign * 6.0;
        const auto diamondTail = markerY + markerSign * 12.0;
        placed.diamond         = {{{markerX, markerY}, {markerX - 4.0, middle}, {markerX, diamondTail}, {markerX + 4.0, middle}}};
        placed.hasLabel        = ! edge.label.empty();
        placed.label           = {direct[index] ? (fromX + toX - Cross(edgeLabels[index])) / 2.0 : cross + 4.0,
                                  labelMiddle - Major(edgeLabels[index]) / 2.0,
                                  Cross(edgeLabels[index]),
                                  Major(edgeLabels[index])};
        if (layers)
        {
            const auto& link = layers->links[index];
            const auto row   = layers->items[link.track].caption / 2u;
            placed.label.x   = cross - placed.label.width / 2.0;
            placed.label.y   = lowerFace(row) + static_cast<double>(after[row]) * PortGap + (rowLabelGap[row] - placed.label.height) / 2.0;
        }
        const auto fromSize = fromCardinalities[index], toSize = toCardinalities[index];
        placed.fromCardinality = {fromX + 4.0, start + (back ? -Major(fromSize) - 2.0 : 2.0), Cross(fromSize), Major(fromSize)};
        placed.toCardinality   = {toX + 4.0, end + (back ? 2.0 : -Major(toSize) - 2.0), Cross(toSize), Major(toSize)};
    }
    static std::size_t ProperCrossings(std::span<const FlowchartPoint> first, std::span<const FlowchartPoint> second) noexcept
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
    // A linked chain of virtual vertices cannot change sides within a rank.
    // At a join this can send a branch through every exit of its neighbor.
    // Try the near face instead, exchanging the two arrival ports and moving
    // a return elbow out of the way. Evaluate all changes as one transaction.
    void LayerJoins() noexcept
    {
        if (cursor == plan->edges.size())
        {
            Then(graph->groups.empty() ? Stage::TransformNodes : Stage::GroupPositions);
            return;
        }
        const auto i       = cursor++;
        const auto& a      = graph->edges[i];
        const auto& branch = plan->edges[i];
        if (graph->family != NativeDiagramFamily::State || rank[a.from] + 1u != rank[a.to] || ! FlatAttachmentSide(plan->nodes[a.from].shape) ||
            branch.style != FlowchartLineStyle::Solid || branch.path.size() != 6u)
            return;
        std::size_t crossings{};
        for (const auto& peer : plan->edges)
            if (&peer != &branch)
                crossings += ProperCrossings(branch.path, peer.path);
        if (crossings < 2u)
            return;
        for (std::size_t j = 0u; j < plan->edges.size(); ++j)
        {
            const auto& b       = graph->edges[j];
            const auto& sibling = plan->edges[j];
            if (a.to != b.to || a.from == b.from || rank[a.from] != rank[b.from] || sibling.style != FlowchartLineStyle::Solid || sibling.path.size() != 6u ||
                sibling.label.width != branch.label.width || sibling.label.height != branch.label.height)
                continue;
            if (TryLayerJoin(i, j))
                return;
        }
    }
    bool TryLayerJoin(std::size_t i, std::size_t j) noexcept
    {
        auto& branches       = plan->edges;
        const auto& a        = graph->edges[i];
        const auto& b        = graph->edges[j];
        const auto& first    = plan->nodes[a.from].bounds;
        const auto& nextNode = plan->nodes[b.from].bounds;
        const auto sign      = first.x < nextNode.x ? 1.0 : -1.0;
        const auto exit      = sign > 0.0 ? first.x + first.width : first.x;
        const auto nearFace  = sign > 0.0 ? nextNode.x : nextNode.x + nextNode.width;
        const auto farFace   = sign > 0.0 ? nextNode.x + nextNode.width : nextNode.x;
        const auto track     = branches[j].path.back().x;
        const auto turn      = nextNode.y - NodeGap;
        const auto side      = first.y + PortGap;
        if ((nearFace - exit) * sign < 2.0 * PortGap || (track - farFace) * sign < Margin || first.height < 2.0 * PortGap || side < turn + PortGap ||
            branches[j].path[2u].x != track)
            return false;
        auto around = branches[j], through = branches[i];
        const auto lane    = (exit + nearFace) / 2.0;
        around.path        = {{{{exit, side}, {lane, side}, {lane, turn}, {track, turn}, {track, around.path.back().y}}}, 5u};
        through.path[0u]   = branches[j].path.front();
        through.path[1u].x = through.path.front().x;
        if (through.path[1u].y < through.path.front().y + Margin)
            return false;
        // A flat exit can usually take the inside track directly. Keep
        // sufficient pitch for both captions and the last rounded elbow.
        const auto inside = through.path.back().x - sign * 12.0;
        if (FlatAttachmentSide(plan->nodes[b.from].shape) && inside >= nextNode.x + Margin && inside <= nextNode.x + nextNode.width - Margin &&
            (track - inside) * sign >= through.label.width + 2.0)
        {
            through.label.x    = inside - through.label.width / 2.0;
            through.path[0u].x = through.path[1u].x = through.path[2u].x = through.path[3u].x = inside;
            if (through.hasLabel)
            {
                for (std::size_t p = 0u; p < branches.size(); ++p)
                    if (p != i && p != j &&
                        (TouchesConnector(through.label, branches[p].path, FeedbackClearance) ||
                         (branches[p].hasLabel && Touches(through.label, branches[p].label, FeedbackClearance))))
                        return false;
                for (const auto& node : plan->nodes)
                    if (Touches(through.label, node.bounds, FeedbackClearance))
                        return false;
            }
        }

        auto adjust = NoIndex;
        Connector shifted{};
        for (std::size_t k = 0u; k < branches.size(); ++k)
        {
            const auto& path = branches[k].path;
            if (graph->edges[k].from != a.from || branches[k].route != FlowchartRoute::Back || path.size() != 6u || path[1u].y < turn - PortGap ||
                (path[2u].x - lane) * sign <= 0.0)
                continue;
            if (adjust != NoIndex || path[3u].y > turn - 2.0 * PortGap)
                return false;
            adjust        = k;
            shifted       = path;
            shifted[1u].y = shifted[2u].y = turn - 12.0;
            const auto& label             = branches[k].label;
            if (branches[k].hasLabel && (label.y < shifted[3u].y + Margin || label.y + label.height > shifted[2u].y - Margin))
                return false;
        }
        // The only permitted new intersection is on a clear straight feeder.
        // Check the whole displaced set against nodes, labels and each other.
        auto feeder          = NoIndex;
        const auto candidate = [&](std::size_t k) -> const Connector&
        {
            return k == i ? around.path : k == j ? through.path : k == adjust ? shifted : branches[k].path;
        };
        for (const auto k : {i, j, adjust})
        {
            if (k == NoIndex)
                continue;
            const auto& path = candidate(k);
            for (std::size_t step = 1u; step < path.size(); ++step)
            {
                const auto bounds = SegmentBounds(path[step - 1u], path[step]);
                if (! bounds.width && ! bounds.height)
                    continue;
                if (bounds.width + bounds.height < 10.0)
                    return false;
                for (std::size_t n = 0u; n < plan->nodes.size(); ++n)
                    if (! (step == 1u && graph->edges[k].from == n) && ! (step + 1u == path.size() && graph->edges[k].to == n) &&
                        Touches(bounds, plan->nodes[n].bounds, FeedbackClearance))
                        return false;
                for (std::size_t p = 0u; p < branches.size(); ++p)
                {
                    const auto& peer  = candidate(p);
                    const auto& label = p == i ? around : p == j ? through : branches[p];
                    if (p == k)
                        continue;
                    if (label.hasLabel && Touches(bounds, label.label, FeedbackClearance))
                        return false;
                    if (! TouchesConnector(bounds, peer, FeedbackClearance))
                        continue;
                    if (k != i || step != 3u || feeder != NoIndex || graph->edges[p].to != b.from || branches[p].style != FlowchartLineStyle::Solid ||
                        ! std::ranges::all_of(peer, [&](auto point) { return point.x == peer.front().x; }) || peer.front().x < bounds.x + 20.0 ||
                        peer.front().x > bounds.x + bounds.width - 20.0 || peer.front().y > turn - 20.0 || peer.back().y < turn + 20.0 ||
                        (label.hasLabel && label.label.y + label.label.height > turn - 20.0))
                        return false;
                    feeder = p;
                }
            }
        }
        if (feeder != NoIndex)
        {
            // Remove collinear waypoints that would truncate the bridge.
            auto& line = branches[feeder].path;
            line[1u]   = line.back();
            line.count = 2u;
        }
        if (adjust != NoIndex)
            branches[adjust].path = shifted;
        // A state transition can be unmarked. Keep marker ownership, style
        // and authored relation with the original edge, even for equal labels.
        branches[i].path  = around.path;
        branches[i].arrow = around.arrow;
        branches[i].label = around.label;
        branches[j].path  = through.path;
        branches[j].arrow = through.arrow;
        branches[j].label = through.label;
        return true;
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
        return canShorten.any() || (horizontal && routeCycles) ? Stage::ShortenRoutes : AfterLocalRouting();
    }
    Stage AfterLocalRouting() const noexcept
    {
        return routeSearch && routeCycles && maximumRank >= 2u ? Stage::SearchRoutes : AfterSearch();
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
                    inner = std::max(inner, side * route.path.front().x + (horizontal ? 10.0 : PortGap));
                if (connection.to == node && back != top)
                    inner = std::max(inner, side * route.path.back().x + (horizontal ? 10.0 : PortGap));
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
            constexpr std::size_t MaximumFeedbackLanes = 24u;
            std::array<double, MaximumFeedbackLanes> lanes{};
            std::size_t feedbackLaneCount{};
            const auto addLane = [&](double lane)
            {
                const auto occupied = std::span(lanes).first(feedbackLaneCount);
                if (feedbackLaneCount < lanes.size() && ! std::ranges::contains(occupied, lane))
                    lanes[feedbackLaneCount++] = lane;
            };
            addLane(source.first);
            addLane(target.first);
            addLane(flank);
            const bool searchLocalCorridors = ! horizontal && rank[model.from] > rank[model.to] + 2u;
            for (const auto& node : plan->nodes)
            {
                if (! searchLocalCorridors || feedbackLaneCount == lanes.size())
                    break;
                if (node.bounds.y - FeedbackClearance >= first || node.bounds.y + node.bounds.height + FeedbackClearance <= last)
                    continue;
                addLane(side * (node.bounds.x - FeedbackClearance - 1.0));
                addLane(side * (node.bounds.x + node.bounds.width + FeedbackClearance + 1.0));
            }
            for (const auto lane : std::span(lanes).first(feedbackLaneCount))
            {
                const auto cross = side * lane;
                if (cross < Margin || cross > bandLeft + bandWidth + rightWidth + Margin)
                    continue;
                const auto fromX = side * std::clamp(lane, source.first, source.second);
                const auto toX   = side * std::clamp(lane, target.first, target.second);
                const Connector candidate{
                    {{attachment(from, fromX, true), {fromX, first}, {cross, first}, {cross, last}, {toX, last}, attachment(to, toX, false)}}};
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
            Then(horizontalCycle ? Stage::ClearStraightLabels : AfterLocalRouting());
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
        if (back && (! horizontalCycle || rank[model.from] - rank[model.to] <= 2u))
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
            for (std::size_t group = 0u; ! sharedEnclosure && group < plan->groups.size(); ++group)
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
            Then(canShorten.any() || (horizontal && routeCycles) ? Stage::ShortenRoutes : AfterLocalRouting());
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
            Then(AfterLocalRouting());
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
    bool BeginRouteSearch(std::size_t index) noexcept
    {
        const auto& model    = graph->edges[index];
        const auto& edge     = plan->edges[index];
        const auto groupMask = graph->nodes[model.from].groupMask;
        const auto fromRank = rank[model.from], toRank = rank[model.to];
        const auto span = std::max(fromRank, toRank) - std::min(fromRank, toRank);
        const bool back = edge.route == FlowchartRoute::Back;
        if (! canShorten[index] || span < (back ? 3u : 2u) || edge.style == FlowchartLineStyle::Invisible || edge.separateCrossings ||
            groupMask != graph->nodes[model.to].groupMask)
            return false;

        const auto start = edge.path.front(), finish = edge.path.back();
        const auto& from          = plan->nodes[model.from].bounds;
        const auto& to            = plan->nodes[model.to].bounds;
        const auto [cost, length] = ConnectorCost(edge.path);
        const auto directLength   = std::abs(start.x - finish.x) + std::abs(start.y - finish.y);
        if (cost == directLength)
            return false;
        const auto direction = back ? -1.0 : 1.0;
        const FlowchartPoint first{start.x, (back ? from.y : from.y + from.height) + direction * Margin};
        const FlowchartPoint last{finish.x, (back ? to.y + to.height : to.y) - direction * Margin};
        if (direction * (last.y - first.y) <= 0.0)
            return false;

        ++searchedRoutes;
        std::size_t crossings{};
        for (std::size_t peer = 0u; peer < plan->edges.size(); ++peer)
            if (peer != index && plan->edges[peer].style != FlowchartLineStyle::Invisible)
                crossings += ProperCrossings(edge.path, plan->edges[peer].path);
        if (crossings == 0u && length <= directLength + PortGap)
            return false;

        auto& search         = *routeSearch;
        search.columns.count = search.rows.count = search.obstacleCount = search.peerCount = search.row = 0u;
        search.first                                                                                    = first;
        search.last                                                                                     = last;
        search.costLimit = cost + 4.0 * PortGap - std::abs(first.y - start.y) - std::abs(last.y - finish.y);
        // Include the incumbent's exterior lane and its two neighboring
        // tracks, so enclosure geometry can cap excursions on either side.
        auto left  = std::min(first.x, last.x);
        auto right = std::max(first.x, last.x);
        for (const auto point : edge.path)
        {
            left  = std::min(left, point.x);
            right = std::max(right, point.x);
        }
        left        = std::max(Margin, left - 2.0 * PortGap);
        right       = std::min(bandLeft + bandWidth + rightWidth + Margin, right + 2.0 * PortGap);
        auto top    = std::min(start.y, finish.y) - Margin;
        auto bottom = std::max(start.y, finish.y) + Margin;
        for (std::size_t group = 0u; ! sharedEnclosure && group < plan->groups.size(); ++group)
            if ((groupMask & (1u << group)) != 0u)
            {
                const auto bounds = plan->groups[group].bounds;
                left              = std::max(left, bounds.x + FeedbackClearance);
                right             = std::min(right, bounds.x + bounds.width - FeedbackClearance);
                top               = std::max(top, bounds.y + FeedbackClearance);
                bottom            = std::min(bottom, bounds.y + bounds.height - FeedbackClearance);
            }
        search.allowed = {left, top, right - left, bottom - top};
        if (! search.Inside(SegmentBounds(first, last)))
            return false;
        const auto [low, high] = std::minmax(first.y, last.y);
        search.columns.Add(first.x, left, right);
        search.columns.Add(last.x, left, right);
        search.columns.Add(left, left, right);
        search.columns.Add(right, left, right);
        search.rows.Add(first.y, low, high);
        search.rows.Add(last.y, low, high);
        for (const auto point : edge.path)
        {
            search.columns.Add(point.x, left, right);
            search.rows.Add(point.y, low, high);
        }
        for (std::size_t node = 0u; node < plan->nodes.size(); ++node)
            if (! search.AddObstacle(plan->nodes[node].bounds, node))
                return false;
        for (std::size_t group = 0u; ! sharedEnclosure && group < plan->groups.size(); ++group)
        {
            const auto& placed = plan->groups[group];
            const auto bounds  = (groupMask & (1u << group)) != 0u ? placed.label : placed.bounds;
            if (! search.AddObstacle(bounds))
                return false;
        }
        for (std::size_t peer = 0u; peer < plan->edges.size(); ++peer)
        {
            const auto& other = plan->edges[peer];
            if (peer == index || other.style == FlowchartLineStyle::Invisible)
                continue;
            if (other.hasLabel && ! search.AddObstacle(other.label))
                return false;
            auto leg = other.path.front(), end = leg;
            for (const auto point : other.path)
            {
                if ((leg.x == end.x && end.x == point.x) || (leg.y == end.y && end.y == point.y))
                {
                    end = point;
                    continue;
                }
                if (! search.AddPeer(SegmentBounds(leg, end)))
                    return false;
                leg = end;
                end = point;
            }
            if (! search.AddPeer(SegmentBounds(leg, end)))
                return false;
        }
        // A cell has at most three incoming steps. Screen crowded corridors
        // before spending the cooperative row events on a bounded fallback.
        const auto collisionChecks = 3u * search.columns.count * search.rows.count * (search.obstacleCount + search.peerCount);
        if (collisionChecks > OrthogonalSearch::MaximumCollisionChecks)
            return false;
        incumbentRoute = {crossings, cost};
        search.Initialize();
        return true;
    }
    std::optional<FlowchartRect> SearchLabel(std::size_t index, const Connector& path) const noexcept
    {
        const auto& edge = plan->edges[index];
        if (! edge.hasLabel)
            return edge.label;
        std::optional<FlowchartRect> best;
        auto distance = std::numeric_limits<double>::infinity();
        for (std::size_t step = 1u; step < path.size(); ++step)
        {
            const auto bounds      = SegmentBounds(path[step - 1u], path[step]);
            const bool vertical    = bounds.width == 0.0;
            const auto legLength   = bounds.width + bounds.height;
            const auto labelLength = vertical ? edge.label.height : edge.label.width;
            if (legLength < labelLength + 2.0 * FeedbackClearance)
                continue;
            for (const auto position : {.5, .25, .75})
                for (const auto side : {-1.0, 1.0})
                {
                    auto label       = edge.label;
                    label.x          = bounds.x + (vertical ? (side > 0.0 ? Margin : -Margin - label.width)
                                                            : FeedbackClearance + position * (legLength - labelLength - 2.0 * FeedbackClearance));
                    label.y          = bounds.y + (vertical ? FeedbackClearance + position * (legLength - labelLength - 2.0 * FeedbackClearance)
                                                            : (side > 0.0 ? Margin : -Margin - label.height));
                    const auto delta = std::abs(label.x - edge.label.x) + std::abs(label.y - edge.label.y);
                    if (delta < distance && routeSearch->Clear(label) && ! TouchesConnector(label, path, FeedbackClearance) && FeedbackLabelClear(index, label))
                    {
                        best     = label;
                        distance = delta;
                    }
                }
        }
        return best;
    }
    void FinishRouteSearch(std::size_t index) noexcept
    {
        const auto& model    = graph->edges[index];
        auto& edge           = plan->edges[index];
        const auto candidate = routeSearch->Path(edge.path.front(), edge.path.back());
        if (! candidate)
            return;
        std::size_t crossings{};
        for (std::size_t step = 1u; step < candidate->size(); ++step)
        {
            const auto start = (*candidate)[step - 1u], end = (*candidate)[step];
            const auto bounds           = SegmentBounds(start, end);
            const auto sourceNodeAtPort = step == 1u ? model.from : NoIndex;
            const auto targetNodeAtPort = step + 1u == candidate->size() ? model.to : NoIndex;
            if (! routeSearch->Clear(bounds, sourceNodeAtPort, targetNodeAtPort))
                return;
            const auto hits = routeSearch->Crossings(start, end, true);
            if (! hits)
                return;
            crossings += *hits;
        }
        const auto cost = ConnectorCost(*candidate).first;
        if (OrthogonalSearch::Score{crossings, cost} >= incumbentRoute || cost > incumbentRoute.second + 4.0 * PortGap)
            return;
        if (const auto label = SearchLabel(index, *candidate))
        {
            edge.path            = *candidate;
            edge.label           = *label;
            edge.bridgeCrossings = edge.bridgeCrossings || crossings != 0u;
        }
    }
    void SearchRoutes() noexcept
    {
        if (cursor == plan->edges.size() || (! searchingRoute && searchedRoutes == OrthogonalSearch::MaximumRoutes))
        {
            Then(AfterSearch());
            return;
        }
        if (! searchingRoute)
        {
            searchingRoute = BeginRouteSearch(cursor);
            if (! searchingRoute)
                ++cursor;
            return;
        }
        if (routeSearch->row < routeSearch->rows.count)
        {
            routeSearch->AdvanceRow();
            return;
        }
        FinishRouteSearch(cursor++);
        searchingRoute = false;
    }
    // Keep an incoming return clear of a parallel outgoing branch. Slide
    // the final elbow into free space nearer the target, preserving both ports.
    void SpaceReturn(std::size_t edge) noexcept
    {
        auto& route = plan->edges[edge];
        auto& path  = route.path;
        if (path.size() < 4u || route.style == FlowchartLineStyle::Invisible)
            return;
        const auto turn = path.size() - 3u;
        const auto lane = SegmentBounds(path[turn], path[turn + 1u]);
        if (lane.width < PortGap || lane.height != 0.0 || lane.y - path.back().y < 2.0 * PortGap || path[turn - 1u].y <= lane.y)
            return;
        const auto runsAlongside = [&](const auto& peer)
        {
            if (&peer == &route || peer.style == FlowchartLineStyle::Invisible)
                return false;
            for (std::size_t j = 1u; j < peer.path.size(); ++j)
            {
                const auto other = SegmentBounds(peer.path[j - 1u], peer.path[j]);
                if (other.height == 0.0 && std::abs(lane.y - other.y) < Margin &&
                    std::min(lane.x + lane.width, other.x + other.width) > std::max(lane.x, other.x) + PortGap)
                    return true;
            }
            return false;
        };
        if (! std::ranges::any_of(plan->edges, runsAlongside))
            return;
        const FlowchartRect swept{lane.x, lane.y - PortGap, lane.width, PortGap};
        const FlowchartRect moved{lane.x, swept.y, lane.width, 0.0};
        for (const auto& node : plan->nodes)
            if (Touches(swept, node.bounds, FeedbackClearance))
                return;
        for (const auto& peer : plan->edges)
            if ((peer.hasLabel && Touches(swept, peer.label, FeedbackClearance)) ||
                (&peer != &route && peer.style != FlowchartLineStyle::Invisible &&
                 (TouchesConnector(swept, peer.path, 0.0) || TouchesConnector(moved, peer.path, FeedbackClearance))))
                return;
        path[turn].y = path[turn + 1u].y = moved.y;
    }
    // Two labeled relationships can leave adjacent ports in the same order
    // they enter the destination, yet cross twice on the way to exterior
    // tracks. Pack their captions between the faces before assigning ports.
    void ParallelLanes() noexcept
    {
        if (cursor == plan->edges.size())
        {
            Then(Stage::OrderArrivals);
            return;
        }
        const auto i        = cursor++;
        const auto& model   = graph->edges[i];
        const auto eligible = [](const auto& edge)
        {
            return edge.route == FlowchartRoute::Forward && edge.hasLabel && edge.path.size() == 6u && ! edge.separateCrossings &&
                   edge.style == FlowchartLineStyle::Solid;
        };
        if (plan->edges[i].route == FlowchartRoute::Back)
        {
            SpaceReturn(i);
            return;
        }
        if (! eligible(plan->edges[i]) || rank[model.from] + 1u != rank[model.to])
            return;
        for (auto j = i + 1u; j < plan->edges.size(); ++j)
        {
            if (graph->edges[j].from != model.from || graph->edges[j].to != model.to || ! eligible(plan->edges[j]))
                continue;
            auto a = plan->edges[i], b = plan->edges[j];
            if (ProperCrossings(a.path, b.path) < 2u)
                continue;
            const auto sign = a.path.front().x < b.path.front().x ? 1.0 : -1.0;
            if ((b.path.back().x - a.path.back().x) * sign < Margin)
                continue;
            const auto pack = [&](auto& edge, double x)
            {
                auto& path = edge.path;
                if (path[3u].y - path[2u].y < edge.label.height + Margin)
                    return false;
                edge.label.x = x - edge.label.width / 2.0;
                edge.label.y = (path[2u].y + path[3u].y - edge.label.height) / 2.0;
                path[2u].x = path[3u].x = x;
                return true;
            };
            if (! pack(a, a.path.front().x) || ! pack(b, b.path.back().x - sign * std::max(PortGap, b.label.width * .65)) ||
                ConnectorCost(a.path).first + ConnectorCost(b.path).first >=
                    ConnectorCost(plan->edges[i].path).first + ConnectorCost(plan->edges[j].path).first)
                return;
            const auto clear = [&](std::size_t edge, const auto& route, const auto& other)
            {
                for (std::size_t n = 0u; n < plan->nodes.size(); ++n)
                {
                    const auto bounds = plan->nodes[n].bounds;
                    if (Touches(bounds, route.label, FeedbackClearance) ||
                        (n != model.from && n != model.to && TouchesConnector(bounds, route.path, FeedbackClearance)))
                        return false;
                }
                for (std::size_t p = 0u; p < plan->edges.size(); ++p)
                {
                    if (p == edge)
                        continue;
                    const auto& peer = p == i || p == j ? other : plan->edges[p];
                    if (TouchesConnector(route.label, peer.path, FeedbackClearance) ||
                        (peer.hasLabel && (Touches(peer.label, route.label, FeedbackClearance) || TouchesConnector(peer.label, route.path, FeedbackClearance))))
                        return false;
                    for (std::size_t leg = 1u; leg < route.path.size(); ++leg)
                        if (TouchesConnector(SegmentBounds(route.path[leg - 1u], route.path[leg]), peer.path, FeedbackClearance))
                            return false;
                }
                return true;
            };
            if (clear(i, a, b) && clear(j, b, a))
            {
                plan->edges[i] = a;
                plan->edges[j] = b;
            }
            return;
        }
    }
    // A reduced crossing count is meaningless if a turn lands on another
    // stroke or two tracks merge. Require every contact to be a proper crossing.
    static bool AmbiguousContact(const Connector& a, const Connector& b) noexcept
    {
        for (std::size_t i = 1u; i < a.size(); ++i)
        {
            const auto first = SegmentBounds(a[i - 1u], a[i]);
            if (first.width + first.height == 0.0)
                continue;
            for (std::size_t j = 1u; j < b.size(); ++j)
            {
                const auto second = SegmentBounds(b[j - 1u], b[j]);
                if (second.width + second.height == 0.0 || ! Touches(first, second, 0.0))
                    continue;
                if (! ProperCrossings(std::span(a.begin() + i - 1u, 2u), std::span(b.begin() + j - 1u, 2u)))
                    return true;
            }
        }
        return false;
    }
    // Long routes can approach a join from the opposite side to their
    // source. Sort the *actual* incoming lanes after the grid search. Treat
    // the port and its arrow as one slot, including any curved-face inset.
    // Each face spaces its ports on its own, so two shared faces can miss each
    // other by part of a pitch. Slide one end across that step when the line
    // keeps a full pitch from every neighbor.
    void StraightenSteps() noexcept
    {
        if (cursor == plan->edges.size())
        {
            Then(Stage::TransformNodes);
            return;
        }
        const auto index = cursor++;
        const auto& link = graph->edges[index];
        auto& edge       = plan->edges[index];
        if (graph->family == NativeDiagramFamily::EntityRelationship || link.from == link.to || edge.path.size() < 2u)
            return;
        const auto first = edge.path.front(), last = edge.path.back();
        const auto step = std::abs(first.x - last.x);
        const auto top = std::min(first.y, last.y), bottom = std::max(first.y, last.y);
        if (step == 0.0 || step > PortGap || std::ranges::any_of(edge.path, [&](const auto& point) {
            return point.x < std::min(first.x, last.x) || point.x > std::max(first.x, last.x) || point.y < top || point.y > bottom;
        }))
            return;
        const auto admits = [&](std::size_t node, double x)
        {
            const auto& bounds = plan->nodes[node].bounds;
            return FlatAttachmentSide(plan->nodes[node].shape) && x >= bounds.x + Margin && x <= bounds.x + bounds.width - Margin;
        };
        const auto clear = [&](double x)
        {
            const FlowchartRect line{x, top, 0.0, bottom - top};
            auto label = edge.label;
            label.x    = x - label.width / 2.0;
            for (std::size_t i = 0u; i < plan->nodes.size(); ++i)
                if (i != link.from && i != link.to &&
                    (Touches(line, plan->nodes[i].bounds, FeedbackClearance) || (edge.hasLabel && Touches(label, plan->nodes[i].bounds, FeedbackClearance))))
                    return false;
            const auto pitch = horizontal ? 10.0 : PortGap;
            for (std::size_t i = 0u; i < plan->edges.size(); ++i)
            {
                const auto& peer = plan->edges[i];
                if (i == index)
                    continue;
                if ((peer.hasLabel && (Touches(line, peer.label, FeedbackClearance) || (edge.hasLabel && Touches(label, peer.label, FeedbackClearance)))) ||
                    (edge.hasLabel && TouchesConnector(label, peer.path, FeedbackClearance)))
                    return false;
                for (std::size_t leg = 1u; leg < peer.path.size(); ++leg)
                {
                    const auto part = SegmentBounds(peer.path[leg - 1u], peer.path[leg]);
                    if (part.x < x + pitch && part.x + part.width > x - pitch && part.y < bottom && part.y + part.height > top)
                        return false;
                }
            }
            return true;
        };
        const bool moveEnd = admits(link.to, first.x) && clear(first.x);
        if (! moveEnd && ! (admits(link.from, last.x) && clear(last.x)))
            return;
        const auto x      = moveEnd ? first.x : last.x;
        const auto marker = x - (link.markerAtStart ? first.x : last.x);
        for (auto& point : edge.path)
            point.x = x;
        for (auto& point : edge.arrow)
            point.x += marker;
        for (auto& point : edge.diamond)
            point.x += marker;
        edge.label.x = x - edge.label.width / 2.0;
    }
    void OrderArrivals() noexcept
    {
        if (cursor == plan->nodes.size())
        {
            Then(sharedEnclosure ? Stage::GroupPositions : Stage::StraightenSteps);
            return;
        }
        const auto node = cursor++;
        if (incoming[node] < 2u || ! SupportsSeparatePorts(plan->nodes[node].shape))
            return;
        struct Arrival
        {
            std::size_t edge{}, elbow{};
            double approach{};
            Connector path;
            FlowchartRect label;
        };
        std::array<Arrival, 12u> arrivals{};
        std::array<std::size_t, 12u> slots{};
        std::size_t count{};
        for (std::size_t i = 0u; i < plan->edges.size(); ++i)
        {
            const auto& edge = plan->edges[i];
            if (graph->edges[i].to != node || edge.route != FlowchartRoute::Forward)
                continue;
            const auto& path = edge.path;
            if (count == slots.size() || graph->edges[i].markerAtStart || edge.style != FlowchartLineStyle::Solid || edge.separateCrossings ||
                ! edge.hasArrow || path.size() < 4u)
                return;
            auto elbow = path.size() - 1u;
            while (elbow && path[elbow - 1u].x == path.back().x)
                --elbow;
            if (elbow < 2u || path[elbow].y >= path.back().y)
                return;
            slots[count]      = i;
            const auto spine  = elbow == 2u && path.back().y - path[elbow].y > (path.back().y - path.front().y) * .5;
            arrivals[count++] = {i, elbow, spine ? path.back().x : path[elbow - 1u].x, path, edge.label};
        }
        if (count < 2u)
            return;
        const auto order = std::span(arrivals).first(count);
        std::ranges::sort(order, [](const auto& a, const auto& b) { return a.approach != b.approach ? a.approach < b.approach : a.edge < b.edge; });
        std::ranges::sort(std::span(slots).first(count), [&](auto a, auto b) { return plan->edges[a].path.back().x < plan->edges[b].path.back().x; });
        for (std::size_t k = 0u; k < count; ++k)
        {
            auto& current   = order[k];
            auto& path      = current.path;
            const auto port = plan->edges[slots[k]].path.back();
            if (current.label.y >= path[current.elbow].y)
                current.label.x += port.x - path.back().x;
            for (std::size_t p = current.elbow; p < path.size(); ++p)
                path[p].x = port.x;
            path.back() = port;
            // Stagger elbows that previously overlapped on their way to the
            // same face. The outer track must turn closest to the target.
            if (k == 0u)
                continue;
            auto& prior = order[k - 1u];
            if (prior.path[prior.elbow].y != path[current.elbow].y || prior.approach == current.approach)
                continue;
            const bool above = current.approach < prior.path.back().x;
            const bool below = prior.approach > port.x;
            if (! above && ! below)
                continue;
            auto& outer     = above ? prior : current;
            const auto turn = outer.path[outer.elbow].y;
            if (turn + PortGap + Margin > outer.path.back().y || plan->edges[outer.edge].hasLabel)
                return;
            for (auto& point : outer.path)
                if (point.y == turn)
                    point.y += PortGap;
        }
        std::size_t beforeHits{}, afterHits{};
        bool sharedTrack{};
        const auto original = [&](const Arrival& item) -> const Connector& { return plan->edges[item.edge].path; };
        for (const auto& item : order)
        {
            for (const auto& other : order)
                if (other.edge < item.edge)
                {
                    sharedTrack = sharedTrack || AmbiguousContact(original(item), original(other));
                    beforeHits += ProperCrossings(original(item), original(other));
                    afterHits += ProperCrossings(item.path, other.path);
                }
        }
        if (afterHits > beforeHits || (afterHits == beforeHits && ! sharedTrack))
            return;
        for (const auto& item : order)
        {
            const auto movedLabel = plan->edges[item.edge].hasLabel && plan->edges[item.edge].label.x != item.label.x;
            if (movedLabel && ! FeedbackLabelClear(item.edge, item.label))
                return;
            for (std::size_t n = 0u; n < plan->nodes.size(); ++n)
                if (n != node && n != graph->edges[item.edge].from && TouchesConnector(plan->nodes[n].bounds, item.path, 0.0))
                    return;
            for (const auto& other : order)
                if (other.edge != item.edge &&
                    (AmbiguousContact(item.path, other.path) ||
                     (plan->edges[other.edge].hasLabel &&
                      (TouchesConnector(other.label, item.path, 0.0) || (plan->edges[item.edge].hasLabel && Touches(item.label, other.label, 0.0))))))
                    return;
            for (std::size_t e = 0u; e < plan->edges.size(); ++e)
            {
                const auto& peer = plan->edges[e];
                if (e == item.edge || peer.style == FlowchartLineStyle::Invisible)
                    continue;
                if (peer.hasLabel && TouchesConnector(peer.label, item.path, 0.0))
                    return;
                if ((graph->edges[e].to != node || peer.route != FlowchartRoute::Forward) &&
                    (AmbiguousContact(item.path, peer.path) || ProperCrossings(item.path, peer.path) > ProperCrossings(original(item), peer.path)))
                    return;
            }
        }
        for (std::size_t k = 0u; k < count; ++k)
        {
            auto& edge       = plan->edges[order[k].edge];
            const auto start = edge.path.back(), end = order[k].path.back();
            for (auto& point : edge.arrow)
            {
                point.x += end.x - start.x;
                point.y += end.y - start.y;
            }
            edge.path  = order[k].path;
            edge.label = order[k].label;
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
            case Stage::LayerOrder:
            case Stage::LayerPorts:
            case Stage::LayerNarrow:
            case Stage::LayerAlign:
            case Stage::LayerBends: AdvanceLayers(); break;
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
            case Stage::LayerJoins: LayerJoins(); break;
            case Stage::ParallelLanes: ParallelLanes(); break;
            case Stage::OrderArrivals: OrderArrivals(); break;
            case Stage::RouteCompare: CompareRoutes(); break;
            case Stage::RestoreNodes: RestoreNodes(); break;
            case Stage::ShortenRoutes: ShortenRoutes(); break;
            case Stage::ClearStraightLabels: ClearStraightLabels(); break;
            case Stage::DenseLabels: DenseLabels(); break;
            case Stage::SearchRoutes: SearchRoutes(); break;
            case Stage::StraightenSteps: StraightenSteps(); break;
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
// The corridor router first, then the layered solver when it left room to
// improve. Both hold their storage from admission. Each event is one step of
// the running attempt or the quality of one connector.
struct NativeFlowchartLayout::Attempts
{
    explicit Attempts(std::unique_ptr<Preparation> second) noexcept : alternative(std::move(second))
    {
    }
    Attempts(const Attempts&)            = delete;
    Attempts& operator=(const Attempts&) = delete;
    std::unique_ptr<Preparation> current, alternative;
    std::shared_ptr<FlowchartLayoutPlan> first;
    RouteQuality quality, firstQuality;
    std::size_t cursor{};

    // Returns the plan to publish once the attempts are settled.
    std::shared_ptr<FlowchartLayoutPlan> Step()
    {
        if (! current->done)
        {
            current->Step();
            if (! current->done || (! alternative && ! first))
                return current->done ? current->plan : nullptr;
            // A refused attempt has no geometry to judge.
            if (current->plan->issue != FlowchartLayoutIssue::None)
            {
                if (first)
                    return first;
                current = std::move(alternative);
            }
            return nullptr;
        }
        const auto& plan = current->plan;
        if (cursor < plan->edges.size())
        {
            quality.Add(*current->graph, *plan, cursor++);
            return nullptr;
        }
        quality.Finish(plan->extent);
        if (first)
            return quality.Beats(firstQuality) ? plan : first;
        if (quality.Clean())
            return plan;
        first        = plan;
        firstQuality = std::exchange(quality, {});
        cursor       = 0u;
        current      = std::move(alternative);
        return nullptr;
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
                                          std::span<const FlowchartSize> ganttTickLabels,
                                          FlowchartStrategy strategy)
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
    std::unique_ptr<Attempts> next;
    if (strategy == FlowchartStrategy::Best && Preparation::CanUseLayers(*graph) && ! Preparation::PrefersLayers(*graph))
        next = std::make_unique<Attempts>(
            std::make_unique<Preparation>(graph, nodeLabels, edgeLabels, fromCardinalities, toCardinalities, groupLabels, ganttTickLabels, true));
    else
        next = std::make_unique<Attempts>(nullptr);
    next->current = std::make_unique<Preparation>(std::move(graph), nodeLabels, edgeLabels, fromCardinalities, toCardinalities, groupLabels, ganttTickLabels);
    _preparation  = std::move(next);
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
        auto plan = _preparation->Step();
        ++work;
        if (plan)
        {
            _published = std::move(plan);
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
