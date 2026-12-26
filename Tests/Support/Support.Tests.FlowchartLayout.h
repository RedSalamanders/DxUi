#pragma once
#include "Controls/DxUi.NativeFlowchartLayout.h"
#include "Support.Tests.DiagramFitSamples.h"
#include "Support.Tests.NativeFlowchartCorpus.h"
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <tuple>

namespace FlowchartLayoutTests
{
using namespace DxUi::RichText;
using namespace DxUi::RichText::Detail;
inline std::shared_ptr<const FlowchartModel> Graph(std::wstring_view source)
{
    NativeFlowchartParser parser;
    parser.Begin(source, 7u);
    while (parser.HasPendingPreparation())
        parser.Advance(13u);
    return parser.Published();
}
template <typename Check> inline std::shared_ptr<const FlowchartLayoutPlan> Complete(NativeFlowchartLayout& layout, Check&& check, std::size_t budget = 1u)
{
    std::size_t total{};
    while (layout.HasPendingPreparation())
    {
        const auto result = layout.Advance(budget);
        check(result.workUnits > 0u && result.workUnits <= budget, "graph preparation respects each positive event allowance");
        total += result.workUnits;
        check(total < 20000u, "bounded graph preparation makes finite progress including cycles");
    }
    return layout.Published();
}
template <typename Check>
inline std::shared_ptr<const FlowchartLayoutPlan> Place(std::shared_ptr<const FlowchartModel> graph,
                                                        Check&& check,
                                                        std::size_t budget         = 1u,
                                                        FlowchartStrategy strategy = FlowchartStrategy::Best)
{
    const std::vector<FlowchartSize> nodes(graph->nodes.size(), {16.0, 12.0});
    std::vector<FlowchartSize> edges(graph->edges.size(), FlowchartSize{});
    const bool cardinality = std::ranges::any_of(graph->edges, [](const auto& edge) { return ! edge.fromCardinality.empty() || ! edge.toCardinality.empty(); });
    const std::vector<FlowchartSize> endpointLabels(cardinality ? graph->edges.size() : 0u, {16.0, 12.0});
    const std::vector<FlowchartSize> groups(
        graph->family == NativeDiagramFamily::Pie || graph->family == NativeDiagramFamily::Gantt ? 1u : graph->groups.size(), {16.0, 12.0});
    for (std::size_t index = 0u; index < edges.size(); ++index)
        if (! graph->edges[index].label.empty())
            edges[index] = {20.0, 12.0};
    NativeFlowchartLayout layout;
    layout.Begin(std::move(graph), nodes, edges, endpointLabels, endpointLabels, groups, {}, strategy);
    return Complete(layout, check, budget);
}
inline bool Near(double a, double b) noexcept
{
    return std::abs(a - b) < 0.000001;
}
template <typename Check> inline void Invariants(const FlowchartLayoutPlan& plan, Check&& check);
inline std::size_t ProperRouteCrossings(std::span<const FlowchartPlacedEdge> edges) noexcept;

template <typename Check> inline void ReadableFeedbackRoutes(Check&& check)
{
    const auto nodeIndex = [](const FlowchartModel& model, std::wstring_view key)
    { return static_cast<std::size_t>(std::ranges::find(model.nodes, key, &FlowchartNode::key) - model.nodes.begin()); };
    const auto edgeIndex = [&](const FlowchartModel& model, std::wstring_view from, std::wstring_view to)
    {
        const auto source = nodeIndex(model, from), target = nodeIndex(model, to);
        const auto edge = std::ranges::find_if(model.edges, [&](const auto& item) { return item.from == source && item.to == target; });
        check(edge != model.edges.end(), "the authored connection is present in the parsed sample");
        return static_cast<std::size_t>(edge - model.edges.begin());
    };
    const auto f01 = Graph(SemanticDiagramTests::DiagramFitBody(0u));
    const auto td  = Place(f01, check);
    check(td->issue == FlowchartLayoutIssue::None, "the preparation and recovery diagram keeps native geometry");
    Invariants(*td, check);
    const auto route = [&](std::wstring_view from, std::wstring_view to) -> const FlowchartPlacedEdge& { return td->edges[edgeIndex(*f01, from, to)]; };
    const auto& yes  = route(L"Validate", L"Decode");
    const auto& no   = route(L"Validate", L"Reject");
    check(Near(yes.path[2u].y, no.path[2u].y), "opposite outcomes of the same decision leave at the same level");
    check(! Near(route(L"Start", L"Read").path.front().x, route(L"Reject", L"Start").path.back().x),
          "the return arrow and forward departure use separate ports on Open document");
    const auto returning = route(L"Snapshot", L"Parse").path.back().x;
    const auto mathPort  = route(L"Parse", L"Math").path.front().x;
    const auto graphPort = route(L"Parse", L"Graph").path.front().x;
    const auto textPort  = route(L"Parse", L"Text").path.front().x;
    check(returning < std::min({mathPort, graphPort, textPort}) && ! Near(mathPort, graphPort) && ! Near(graphPort, textPort) && ! Near(mathPort, textPort),
          "the analysis return and three forward branches remain individually traceable");
    const auto readyIndex = nodeIndex(*f01, L"Ready");
    const auto& ready     = td->nodes[readyIndex].bounds;
    const auto& loop      = route(L"Ready", L"Ready");
    const auto& complete  = route(L"Ready", L"Frame");
    check(loop.route == FlowchartRoute::Self && loop.path[2u].x > ready.x + ready.width && loop.path[2u].x < ready.x + ready.width + 32.0 &&
              loop.path.front().y < loop.path.back().y && loop.label.x > loop.path[2u].x && loop.arrow[1u].x > loop.arrow[0u].x,
          "pending uses a compact side loop with its own label and arrow");
    check(std::ranges::all_of(complete.path,
                              [&](const auto& point)
    { return point.x >= std::min(complete.path.front().x, complete.path.back().x) && point.x <= std::max(complete.path.front().x, complete.path.back().x); }),
          "complete takes the direct corridor to the next rank");
    const auto& recovery  = route(L"Dirty", L"Snapshot");
    const auto dirtyIndex = nodeIndex(*f01, L"Dirty");
    const auto& dirty     = td->nodes[dirtyIndex].bounds;
    const auto arrival    = recovery.path.back().x;
    if (arrival >= dirty.x + 8.0 && arrival <= dirty.x + dirty.width - 8.0)
        check(std::ranges::all_of(recovery.path, [&](const auto& point) { return Near(point.x, arrival); }),
              "the recovery path remains straight when the source face admits the target port");

    const auto f02 = Graph(SemanticDiagramTests::DiagramFitBody(1u));
    const auto lr  = Place(f02, check);
    check(lr->issue == FlowchartLayoutIssue::None, "the request and retry diagram keeps native geometry");
    Invariants(*lr, check);
    const auto done = nodeIndex(*f02, L"Done");
    std::vector<double> arrivals;
    for (std::size_t i = 0u; i < f02->edges.size(); ++i)
        if (f02->edges[i].to == done)
            arrivals.push_back(lr->edges[i].path.back().y);
    std::ranges::sort(arrivals);
    check(arrivals.size() == 5u && std::ranges::adjacent_find(arrivals, Near) == arrivals.end(),
          "the five completion paths meet the circular node through separate ports");
    const auto retryIndex = edgeIndex(*f02, L"Backoff", L"Queue");
    const auto& retry     = lr->edges[retryIndex];
    check(retry.route == FlowchartRoute::Back && retry.arrow[1u].x > retry.arrow[0u].x && retry.bridgeCrossings,
          "the exterior retry keeps a leftward arrow and supports visible crossings");
}

// An independent geometry oracle uses signed triangle areas for arbitrary
// segments. The router instead compares horizontal/vertical coordinate ranges.
// Strict opposite sides exclude shared endpoints, overlap and zero-length legs.
inline bool ProperIntersection(FlowchartPoint a, FlowchartPoint b, FlowchartPoint c, FlowchartPoint d) noexcept
{
    const auto area = [](FlowchartPoint p, FlowchartPoint q, FlowchartPoint r) { return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x); };
    return area(a, b, c) * area(a, b, d) < 0.0 && area(c, d, a) * area(c, d, b) < 0.0;
}
inline std::size_t ProperRouteCrossings(std::span<const FlowchartPlacedEdge> edges) noexcept
{
    std::size_t count{};
    for (std::size_t edge = 0u; edge < edges.size(); ++edge)
        for (std::size_t prior = 0u; prior < edge; ++prior)
            for (std::size_t a = 1u; a < edges[edge].path.size(); ++a)
                for (std::size_t b = 1u; b < edges[prior].path.size(); ++b)
                    count += ProperIntersection(edges[edge].path[a - 1u], edges[edge].path[a], edges[prior].path[b - 1u], edges[prior].path[b]);
    return count;
}
template <typename Check> inline void Geometry(Check&& check)
{
    // Hand-calculated two-rank oracle: 40x32 boxes, 16-DIP endpoint
    // corridors, 24-DIP rank separation, 8-DIP margins and one direct route.
    const auto graph = Graph(L"graph TD;A-->B");
    const auto plan  = Place(graph, check);
    check(plan->issue == FlowchartLayoutIssue::None && plan->nodes.size() == 2u && plan->edges.size() == 1u && Near(plan->extent.width, 56.0) &&
              Near(plan->extent.height, 136.0),
          "two-node graph has independently calculated total extents");
    check(Near(plan->nodes[0u].bounds.x, 8.0) && Near(plan->nodes[0u].bounds.y, 8.0) && Near(plan->nodes[0u].bounds.width, 40.0) &&
              Near(plan->nodes[0u].bounds.height, 32.0) && Near(plan->nodes[1u].bounds.y, 96.0) && plan->nodes[1u].rank == 1u,
          "two-node graph has exact independent shape placement and longest-path ranks");
    constexpr FlowchartPoint expected[] = {{28.0, 40.0}, {28.0, 56.0}, {28.0, 56.0}, {28.0, 80.0}, {28.0, 80.0}, {28.0, 96.0}};
    for (std::size_t index = 0u; index < std::size(expected); ++index)
        check(Near(plan->edges[0u].path[index].x, expected[index].x) && Near(plan->edges[0u].path[index].y, expected[index].y),
              "unambiguous adjacent ranks use the independent direct centerline oracle");
    check(plan->edges[0u].hasArrow && Near(plan->edges[0u].arrow[1u].x, 23.0) && Near(plan->edges[0u].arrow[1u].y, 86.0),
          "arrow head ends on the target shape boundary");
    for (const auto direction : {L"TB", L"BT", L"LR", L"RL"})
    {
        const auto grouped = Graph(std::wstring(L"flowchart ") + direction + L"\nsubgraph Review[Review]\nDraft --> Saved\nend\n");
        const auto layout  = Place(grouped, check);
        check(layout->issue == FlowchartLayoutIssue::None && layout->groups.size() == 1u && layout->edges.size() == 1u,
              "the two-step group preserves its members and the authored connection");
        const auto& edge      = layout->edges.front();
        const bool horizontal = direction[0] == L'L' || direction[0] == L'R';
        const auto major      = [horizontal](FlowchartPoint point) { return horizontal ? point.x : point.y; };
        const auto minor      = [horizontal](FlowchartPoint point) { return horizontal ? point.y : point.x; };
        const bool forward    = direction[0] == L'T' || direction[0] == L'L';
        check(std::ranges::all_of(edge.path, [&](auto point) { return Near(minor(point), minor(edge.path.front())); }) &&
                  ((major(edge.path.front()) < major(edge.path.back())) == forward),
              "an unobstructed aligned connection stays straight within its group in all four directions");
        check(edge.hasArrow && Near(edge.arrow.front().x, edge.path.back().x) && Near(edge.arrow.front().y, edge.path.back().y),
              "the straight group connection preserves the authored arrow attachment");
        const auto boundary =
            Place(Graph(std::wstring(L"flowchart ") + direction +
                        L"\nP ---->|start| A\nsubgraph T[Team]\nsubgraph S[Stages]\nA --> B\nend\nB --> C\nend\nC ---->|review| D\nD -->|send| E\n"),
                  check);
        check(boundary->issue == FlowchartLayoutIssue::None && boundary->groups.size() == 2u && boundary->edges.size() == 5u,
              "mixed membership keeps both nested titles, the entry and both exits");
        for (const auto& route : boundary->edges)
        {
            check(std::ranges::all_of(route.path, [&](auto point) { return Near(minor(point), minor(route.path.front())); }),
                  "a clear path through nested boundaries stays straight");
            for (const auto& frame : boundary->groups)
            {
                const auto& title = frame.label;
                check(minor(route.path.front()) > minor({title.x + title.width, title.y + title.height}), "the entry line clears the measured group title");
                if (route.hasLabel)
                {
                    const auto& text = route.label;
                    const auto& box  = frame.bounds;
                    const auto low = major({text.x, text.y}), high = major({text.x + text.width, text.y + text.height});
                    check(high < major({box.x, box.y}) || low > major({box.x + box.width, box.y + box.height}), "outside edge captions never straddle a frame");
                }
            }
        }
    }
    const auto blocked = Place(Graph(L"flowchart TB\nsubgraph Review[Review]\nDraft --> Check --> Saved\nDraft --> Saved\nend\n"), check);
    check(blocked->issue == FlowchartLayoutIssue::None && blocked->edges.size() == 3u && blocked->nodes.size() == 3u,
          "the group retains the skip link around an intervening node");
    const auto& obstacle = blocked->nodes[1u].bounds;
    const auto& detour   = blocked->edges[2u].path;
    check(std::ranges::any_of(detour, [&](auto point) { return point.x < obstacle.x || point.x > obstacle.x + obstacle.width; }),
          "shortening keeps an exterior corner when a straight path would cross Check");

    const auto feedback = Graph(L"flowchart TD\nA --> B --> C\nC -->|retry| A\n");
    const std::array<FlowchartSize, 3u> feedbackNodes{{{16.0, 12.0}, {256.0, 20.0}, {16.0, 12.0}}};
    const std::array<FlowchartSize, 3u> feedbackLabels{{{}, {}, {32.0, 12.0}}};
    NativeFlowchartLayout feedbackLayout;
    feedbackLayout.Begin(feedback, feedbackNodes, feedbackLabels);
    const auto feedbackPlan = Complete(feedbackLayout, check);
    check(feedbackPlan->issue == FlowchartLayoutIssue::None && feedbackPlan->edges.size() == 3u, "the blocked feedback fixture retains the authored topology");
    Invariants(*feedbackPlan, check);
    const auto& middle    = feedbackPlan->nodes[1u].bounds;
    const auto& returning = feedbackPlan->edges[2u];
    check(returning.route == FlowchartRoute::Back && returning.hasArrow && returning.hasLabel &&
              (returning.path[2u].x < middle.x || returning.path[2u].x > middle.x + middle.width),
          "a wide intervening node leaves a legal outside return and its caption");

    const auto sequence = Graph(L"sequenceDiagram\nparticipant Alice as Client\nparticipant Bob\nBob->>Alice: request\nAlice-->>Bob: reply\nBob-)Bob: self\n");
    const auto timeline = Place(sequence, check);
    check(sequence->outcome == FlowchartOutcome::Prepared && sequence->family == NativeDiagramFamily::Sequence && sequence->nodes.size() == 2u &&
              sequence->nodes[0u].label == L"Client" && sequence->edges.size() == 3u && sequence->edges[0u].from == 1u && sequence->edges[0u].to == 0u &&
              sequence->edges[1u].style == FlowchartLineStyle::Dotted && sequence->edges[2u].openArrow,
          "sequence model retains participant and message order, aliases and message kinds");
    check(timeline->issue == FlowchartLayoutIssue::None && timeline->nodes.size() == 2u && timeline->edges.size() == 3u &&
              timeline->nodes[0u].bounds.x < timeline->nodes[1u].bounds.x && timeline->edges[0u].path[0u].y < timeline->edges[1u].path[0u].y &&
              timeline->edges[1u].path[0u].y < timeline->edges[2u].path[0u].y && timeline->edges[2u].route == FlowchartRoute::Self &&
              timeline->edges[2u].openArrow && timeline->edges[0u].arrow[1u].x > timeline->edges[0u].arrow[0u].x &&
              timeline->edges[1u].arrow[1u].x < timeline->edges[1u].arrow[0u].x,
          "sequence layout uses ordered lifelines, correctly directed messages and a self-message loop");
    for (const auto invalid : {L"sequenceDiagram\nAlice->>Bob: x\nloop later\n", L"sequenceDiagram\nAlice->>Bob\n", L"sequenceDiagram\ncreate actor Alice\n"})
    {
        const auto rejected = Graph(invalid);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty() && rejected->edges.empty(),
              "unsupported sequence constructs retain exact source without partial events");
    }
    const auto pie     = Graph(L"pie showData title Inventory\n\"One\": 25\n\"Three\": 75\n\"Zero\": 0\n");
    const auto piePlan = Place(pie, check);
    check(pie->outcome == FlowchartOutcome::Prepared && pie->family == NativeDiagramFamily::Pie && pie->pieShowData && pie->pieTitle == L"Inventory" &&
              pie->nodes.size() == 3u && pie->nodes[0u].pieValue == 25.0 && pie->nodes[1u].pieValue == 75.0,
          "pie model retains title, numeric values, showData and source order");
    check(piePlan->issue == FlowchartLayoutIssue::None && piePlan->nodes.size() == 3u && Near(piePlan->nodes[0u].pieStart, 0.0) &&
              Near(piePlan->nodes[0u].pieEnd, 1.5707963267948966) && Near(piePlan->nodes[1u].pieEnd, 6.283185307179586) &&
              Near(piePlan->nodes[2u].pieStart, piePlan->nodes[2u].pieEnd) && piePlan->pieCircle.width == piePlan->pieCircle.height,
          "pie sectors have independently calculated quarter, three-quarter and zero angles");
    for (const auto invalid : {L"pie\n\"x\": -1\n", L"pie\n\"x\": 1.234\n", L"pie\n\"x\": 0\n", L"pie\n\"x\": 1\n\"x\": 2\n"})
    {
        const auto rejected = Graph(invalid);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty(),
              "invalid pie values retain exact source without partial slices");
    }
    const auto er         = Graph(L"erDiagram\nCUSTOMER ||--o{ ORDER : places\nCUSTOMER {\nstring name\nint id PK\n}\n");
    const auto loneEntity = Graph(L"erDiagram\nCUSTOMER\n");
    check(loneEntity->outcome == FlowchartOutcome::Prepared && loneEntity->nodes.size() == 1u && loneEntity->edges.empty(),
          "standalone ER entities retain their source-owned identifier");
    const auto erPlan = Place(er, check);
    check(er->outcome == FlowchartOutcome::Prepared && er->family == NativeDiagramFamily::EntityRelationship && er->nodes.size() == 2u &&
              er->nodes[0u].label == L"CUSTOMER\nstring name\nint id PK" && er->nodes[0u].compartmentCount == 1u && er->edges.size() == 1u &&
              er->edges[0u].erFrom == ErMultiplicity::One && er->edges[0u].erTo == ErMultiplicity::ZeroOrMany && er->edges[0u].fromCardinality == L"1" &&
              er->edges[0u].toCardinality == L"0..*",
          "ER model retains typed entities, attributes and both endpoint multiplicities");
    check(erPlan->issue == FlowchartLayoutIssue::None && erPlan->edges.size() == 1u && erPlan->edges[0u].erFrom == ErMultiplicity::One &&
              erPlan->edges[0u].erTo == ErMultiplicity::ZeroOrMany,
          "ER endpoint multiplicities reach native geometry");

    // Declare the nodes in reading order but connect them in reverse. Slot order
    // must follow the opposite entity without losing the marker payload.
    const auto fan     = Graph(L"erDiagram\nA\nB\nC\nD\nE\nB ||--o{ C : visits\nA ||--|{ C : owns\nC }o--|| E : uses\nC ||--o{ D : adds\n");
    const auto fanPlan = Place(fan, check);
    check(fanPlan->issue == FlowchartLayoutIssue::None && fanPlan->edges.size() == 4u, "two ER joins have native geometry");
    if (fanPlan->edges.size() == 4u)
    {
        const auto& edges = fanPlan->edges;
        check(edges[1u].path.back().x < edges[0u].path.back().x && edges[3u].path.front().x < edges[2u].path.front().x &&
                  edges[1u].erTo == ErMultiplicity::OneOrMany && edges[2u].erFrom == ErMultiplicity::ZeroOrMany,
              "entity faces preserve opposite spatial order, direction and marker ownership");
        check(ProperRouteCrossings(edges) == 0u, "out-of-order declarations do not add crossings at a shared entity");
    }
    {
        const auto unequal = Graph(L"erDiagram\nA\nB\nC\nB ||--|| C : b\nA ||--o{ C : a\n");
        const std::array<FlowchartSize, 3u> boxes{{{24, 12}, {24, 12}, {24, 12}}};
        const std::array<FlowchartSize, 2u> labels{{{8, 12}, {8, 12}}}, ends{{{8, 12}, {32, 12}}};
        NativeFlowchartLayout layout;
        layout.Begin(unequal, boxes, labels, labels, ends, {});
        const auto result = Complete(layout, check);
        check(result->issue == FlowchartLayoutIssue::None && result->edges.size() == 2u &&
                  result->edges[1].toCardinality.x + 32.0 < result->edges[0].toCardinality.x,
              "an ordered wide multiplicity clears the next narrow caption on the same entity");
    }
    for (const auto& [source, left, right] : {std::tuple{L"erDiagram\nA o|..|{ B : owns\n", ErMultiplicity::ZeroOrOne, ErMultiplicity::OneOrMany},
                                              std::tuple{L"erDiagram\nA }o..|o B : owns\n", ErMultiplicity::ZeroOrMany, ErMultiplicity::ZeroOrOne},
                                              std::tuple{L"erDiagram\nA }|..o{ B : owns\n", ErMultiplicity::OneOrMany, ErMultiplicity::ZeroOrMany}})
    {
        const auto relationship = Graph(source);
        check(relationship->outcome == FlowchartOutcome::Prepared && relationship->edges.size() == 1u && relationship->edges[0u].erFrom == left &&
                  relationship->edges[0u].erTo == right && relationship->edges[0u].style == FlowchartLineStyle::Dotted,
              "ER alternate multiplicity spellings and non-identifying relationships retain typed meanings");
    }
    for (const auto invalid : {L"erDiagram\nA -- B : x\n", L"erDiagram\nA ||--o{ B\n", L"erDiagram\nA {\nstring id\n"})
    {
        const auto rejected = Graph(invalid);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty(),
              "unsupported ER syntax retains exact source without partial entities");
    }
    const auto gantt     = Graph(L"gantt\ndateFormat YYYY-MM-DD\ntitle Release\nsection Build\nCompile : 2024-02-27, 3d\nShip : 2024-03-01, 2024-03-03\n");
    const auto ganttPlan = Place(gantt, check);
    check(gantt->outcome == FlowchartOutcome::Prepared && gantt->family == NativeDiagramFamily::Gantt && gantt->ganttTitle == L"Release" &&
              gantt->nodes.size() == 2u && gantt->nodes[0u].ganttSection == L"Build" && gantt->nodes[0u].ganttEnd - gantt->nodes[0u].ganttStart == 3 &&
              gantt->nodes[1u].ganttStart == gantt->nodes[0u].ganttEnd && gantt->nodes[1u].ganttEnd - gantt->nodes[1u].ganttStart == 2,
          "Gantt model preserves sections, leap-day dates and half-open task durations");
    check(ganttPlan->issue == FlowchartLayoutIssue::None && ganttPlan->nodes.size() == 2u && Near(ganttPlan->nodes[0u].bounds.width, 192.0) &&
              Near(ganttPlan->nodes[1u].bounds.width, 128.0) &&
              Near(ganttPlan->nodes[0u].bounds.x + ganttPlan->nodes[0u].bounds.width, ganttPlan->nodes[1u].bounds.x) &&
              ganttPlan->nodes[0u].bounds.y < ganttPlan->nodes[1u].bounds.y,
          "Gantt task bars follow independently calculated dates, durations and source order");
    const auto days = GetGanttDays(*gantt);
    constexpr std::array<std::int64_t, 5u> leapWeek{19780, 19781, 19783, 19784, 19785}; // Feb 27, Feb 28, Mar 1, Mar 2, Mar 3 of 2024.
    check(days.count == leapWeek.size() && days.values == leapWeek, "the time axis samples real elapsed days through leap day");
    for (std::size_t tick = 0u; tick < days.count; ++tick)
        check(Near(ganttPlan->ganttTickLabels[tick].x, ganttPlan->ganttAxis.x + 64.0 * static_cast<double>(leapWeek[tick] - leapWeek.front())),
              "date tick and task bar positions share the same day scale");
    for (const auto invalid :
         {L"gantt\nBad : 2023-02-29, 1d\n", L"gantt\nBad : 2024-01-01, 0d\n", L"gantt\nBad : after task, 3d\n", L"gantt\nBad : 2024-01-01, 367d\n"})
    {
        const auto rejected = Graph(invalid);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty(),
              "invalid or unsupported Gantt task retains exact source without partial schedule");
    }
    const auto mind     = Graph(L"mindmap\n  root((Central))\n    First\n      Leaf\n    Second\n");
    const auto mindPlan = Place(mind, check);
    check(mind->outcome == FlowchartOutcome::Prepared && mind->family == NativeDiagramFamily::Mindmap && mind->nodes.size() == 4u &&
              mind->nodes[0u].shape == FlowchartShape::Circle && mind->nodes[0u].label == L"Central" && mind->nodes[1u].mindParent == 0u &&
              mind->nodes[2u].mindParent == 1u && mind->nodes[2u].mindDepth == 2u && mind->nodes[3u].mindParent == 0u,
          "mindmap model preserves root, branch hierarchy, shape and source order");
    check(mindPlan->issue == FlowchartLayoutIssue::None && mindPlan->nodes.size() == 4u && mindPlan->edges.size() == 3u &&
              mindPlan->nodes[1u].bounds.x > mindPlan->nodes[0u].bounds.x + mindPlan->nodes[0u].bounds.width &&
              mindPlan->nodes[2u].bounds.x > mindPlan->nodes[1u].bounds.x + mindPlan->nodes[1u].bounds.width &&
              mindPlan->nodes[3u].bounds.x + mindPlan->nodes[3u].bounds.width < mindPlan->nodes[0u].bounds.x,
          "mindmap lays out alternating branches on both sides of the central root");
    const auto middleY = [](const FlowchartRect& r) { return r.y + r.height / 2.0; };
    const auto& center = mindPlan->nodes.front().bounds;
    check(Near(mindPlan->extent.height, center.height + 16.0) && std::ranges::all_of(mindPlan->edges,
                                                                                     [&](const auto& edge)
    { return std::ranges::all_of(edge.path, [&](const auto& point) { return Near(point.y, middleY(center)); }); }),
          "the two-sided Notebook example fits in one row with three straight connectors");
    const auto tree   = Graph(L"mindmap\n  R\n    A\n      A1\n      A2\n      A3\n    B\n    C\n      C1\n    D\n");
    const auto packed = Place(tree, check);
    check(packed->issue == FlowchartLayoutIssue::None && packed->nodes.size() == 9u && packed->edges.size() == 8u,
          "asymmetric mindmap retains every branch and leaf");
    const auto box = [&](std::size_t i) { return packed->nodes[i].bounds; };
    check(Near(middleY(box(1)), middleY(box(3))) && Near(middleY(box(6)), middleY(box(7))) && box(6).x < box(0).x && box(7).x < box(6).x &&
              box(5).y < box(6).y && box(6).y < box(8).y,
          "subtrees inherit their side, smaller branches balance the deep branch and parents center on their children");
    for (std::size_t i = 0u; i < packed->nodes.size(); ++i)
    {
        const auto a = box(i);
        check(a.x >= 0.0 && a.y >= 0.0 && a.x + a.width <= packed->extent.width && a.y + a.height <= packed->extent.height,
              "each mindmap node stays within the measured diagram");
        for (std::size_t j = 0u; j < i; ++j)
        {
            const auto b = box(j);
            check(a.x + a.width < b.x || b.x + b.width < a.x || a.y + a.height < b.y || b.y + b.height < a.y, "independent mindmap branches never overlap");
        }
    }
    for (const auto invalid :
         {L"mindmap\n  Root\n  Other root\n", L"mindmap\n  Root\n    Child\n   Bad indent\n", L"mindmap\n  Root\n    ::icon(fa fa-book)\n"})
    {
        const auto rejected = Graph(invalid);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == invalid && rejected->nodes.empty(),
              "unsupported or inconsistent mindmap indentation retains exact source without partial hierarchy");
    }
    for (const auto direction : {L"TD", L"BT", L"LR", L"RL"})
    {
        const auto pairs = Place(Graph(std::wstring(L"graph ") + direction + L";A;B;C;Z;Y;X;A-->X;B-->Y;C-->Z"), check);
        check(pairs->issue == FlowchartLayoutIssue::None && pairs->edges.size() == 3u, "three disconnected pairs are placed");
        const bool vertical = direction[0] == L'T' || direction[0] == L'B';
        for (std::size_t index = 0u; index < pairs->edges.size(); ++index)
        {
            const auto& edge = pairs->edges[index];
            for (const auto& point : edge.path)
                check(vertical ? Near(point.x, edge.path[0].x) : Near(point.y, edge.path[0].y),
                      "independent pair routes have straight, noncrossing centerlines");
            const auto& target = pairs->nodes[5u - index].bounds;
            check(vertical ? Near(edge.path.back().x, target.x + target.width / 2.0) : Near(edge.path.back().y, target.y + target.height / 2.0),
                  "reordered route still terminates at its original target");
        }
        for (std::size_t first = 0u; first < pairs->edges.size(); ++first)
            for (std::size_t second = first + 1u; second < pairs->edges.size(); ++second)
                check(vertical ? ! Near(pairs->edges[first].path[0].x, pairs->edges[second].path[0].x)
                               : ! Near(pairs->edges[first].path[0].y, pairs->edges[second].path[0].y),
                      "independent routes occupy distinct columns while preserving edge identity");
    }
    const auto labeledPairs = Place(Graph(L"graph TD;A;B;D;C;A-->|label|C;B-->D"), check);
    const auto& labeled     = labeledPairs->edges[0];
    const auto& from        = labeledPairs->nodes[0].bounds;
    const auto& to          = labeledPairs->nodes[3].bounds;
    check(labeled.hasLabel && Near(labeled.path[1].x, labeled.path[2].x) && Near(labeled.path[3].x, labeled.path[4].x) &&
              labeled.label.y >= from.y + from.height + 8.0 && labeled.label.y + labeled.label.height <= to.y - 8.0 &&
              Near(labeled.label.x + labeled.label.width / 2.0, (labeled.path.front().x + labeled.path.back().x) / 2.0),
          "labeled independent pairs use the inter-rank corridor with measured clearance and centered text");
    for (const auto& [direction, horizontal] : {std::pair{L"TB", false}, std::pair{L"BT", false}, std::pair{L"LR", true}, std::pair{L"RL", true}})
    {
        const auto forkGraph = Graph(L"stateDiagram-v2\ndirection " + std::wstring(direction) + L"\nstate F <<fork>>\nA --> F\nF --> B\n");
        const auto bars      = Place(forkGraph, check);
        const auto& bar      = bars->nodes[0u];
        check(bar.shape == FlowchartShape::Bar && (horizontal ? bar.bounds.height > bar.bounds.width : bar.bounds.width > bar.bounds.height),
              "fork bars stay perpendicular to the selected graph direction");
    }
    const auto terminals = Place(Graph(L"stateDiagram-v2\ndirection LR\n[*] --> Draft\nDraft --> [*]\n"), check);
    check(terminals->nodes.size() == 3u && terminals->nodes[0u].shape == FlowchartShape::StateInitial &&
              terminals->nodes[2u].shape == FlowchartShape::StateFinal && Near(terminals->nodes[0u].bounds.width, 12.0) &&
              Near(terminals->nodes[2u].bounds.width, 18.0) && terminals->nodes[1u].bounds.width > terminals->nodes[2u].bounds.width,
          "state entry and exit use distinct compact markers with independent sizes");
    check(Near(terminals->edges[0u].path.front().x, terminals->nodes[0u].bounds.x + terminals->nodes[0u].bounds.width) &&
              Near(terminals->edges[1u].path.back().x, terminals->nodes[2u].bounds.x),
          "both state symbols retain boundary attachments");
    const auto choice = Place(Graph(L"stateDiagram-v2\nstate C <<choice>>\nA --> C\nC --> B : yes\n"), check);
    check(choice->nodes.size() == 3u && choice->nodes[0u].shape == FlowchartShape::Diamond && choice->edges.size() == 2u,
          "state choice pseudostates retain diamond geometry and both transitions");
    const auto styled = Place(Graph(L"flowchart LR\nA -.-> B\nB -.- C\nC ==> D\nD === E\nE ~~~ F\n"), check);
    check(styled->edges.size() == 5u && styled->edges[0u].style == FlowchartLineStyle::Dotted && styled->edges[1u].style == FlowchartLineStyle::Dotted &&
              styled->edges[2u].style == FlowchartLineStyle::Thick && styled->edges[3u].style == FlowchartLineStyle::Thick &&
              styled->edges[4u].style == FlowchartLineStyle::Invisible,
          "layout preserves all five edge styles, including the invisible ranking constraint");
    const auto spaced = Place(Graph(L"flowchart TD;A---->B;B-->C;A-->C"), check);
    check(spaced->issue == FlowchartLayoutIssue::None && spaced->nodes[0u].rank == 0u && spaced->nodes[1u].rank == 3u && spaced->nodes[2u].rank == 4u,
          "minimum link length participates in longest-path ranks");
    std::wstring excessive = L"flowchart TD;";
    for (unsigned i = 0u; i < 17u; ++i)
        excessive += L"N" + std::to_wstring(i) + L"----------------->N" + std::to_wstring(i + 1u) + L";";
    const auto beyondRanks = Place(Graph(excessive), check);
    check(beyondRanks->issue == FlowchartLayoutIssue::DiagramExtent && beyondRanks->nodes.empty() && beyondRanks->edges.empty(),
          "accumulated rank constraints beyond bounded geometry fail without partial placement");
    const auto relations = Place(Graph(L"classDiagram\nBase <|-- Derived\nDerived --> Client\nClient -- Contract\n"), check);
    check(relations->edges.size() == 3u && relations->edges[0u].relation == FlowchartRelation::Inheritance && relations->edges[0u].hasArrow &&
              relations->edges[1u].relation == FlowchartRelation::Arrow && relations->edges[1u].hasArrow &&
              relations->edges[2u].relation == FlowchartRelation::Line && ! relations->edges[2u].hasArrow,
          "class inheritance, directed association and plain association retain distinct edge kinds through layout");
    for (const auto direction : {L"LR", L"RL", L"TB", L"BT"})
    {
        const auto source     = std::wstring(L"classDiagram\ndirection ") + direction + L"\nDocument <|-- Markdown\nMarkdown : +save()\n";
        const auto model      = Graph(source);
        const auto layout     = Place(model, check);
        const bool horizontal = std::wstring_view(direction) == L"LR" || std::wstring_view(direction) == L"RL";
        const bool forward    = std::wstring_view(direction) == L"LR" || std::wstring_view(direction) == L"TB";
        check(model->source == source && model->edges.size() == 1u && model->edges[0u].from == 0u && model->edges[0u].to == 1u &&
                  model->edges[0u].markerAtStart && model->nodes[0u].label == L"Document" && model->nodes[1u].label == L"Markdown\n+save()",
              "class inheritance retains declaration order separately from its marker endpoint");
        check(layout->issue == FlowchartLayoutIssue::None && layout->nodes[0u].rank == 0u && layout->nodes[1u].rank == 1u &&
                  ((horizontal ? layout->nodes[0u].bounds.x < layout->nodes[1u].bounds.x : layout->nodes[0u].bounds.y < layout->nodes[1u].bounds.y) == forward),
              "class direction applies to authored relationship order in all four orientations");
        const auto& edge = layout->edges[0u];
        check(Near(edge.arrow[0u].x, edge.path.front().x) && Near(edge.arrow[0u].y, edge.path.front().y) &&
                  ((horizontal ? edge.arrow[1u].x > edge.arrow[0u].x : edge.arrow[1u].y > edge.arrow[0u].y) == forward),
              "inheritance triangle points back at Document without reversing the layout");
    }
    const auto rightInheritance = Graph(L"classDiagram\ndirection LR\nMarkdown --|> Document\n");
    const auto rightPlan        = Place(rightInheritance, check);
    check(! rightInheritance->edges[0u].markerAtStart && rightPlan->nodes[0u].bounds.x < rightPlan->nodes[1u].bounds.x &&
              Near(rightPlan->edges[0u].arrow[0u].x, rightPlan->edges[0u].path.back().x) && rightPlan->edges[0u].arrow[1u].x < rightPlan->edges[0u].arrow[0u].x,
          "a trailing inheritance marker remains on Document at the right of an LR declaration");
    constexpr auto pipeline  = SemanticDiagramTests::dependencyOrderingBody;
    const auto pipelineModel = Graph(pipeline);
    const auto pipelinePlan  = Place(pipelineModel, check, 1u);
    const auto pipelineBatch = Place(pipelineModel, check, 113u);
    constexpr std::array<std::size_t, 9u> expectedRanks{0u, 2u, 0u, 1u, 1u, 2u, 2u, 3u, 4u};
    check(pipelineModel->source == pipeline && pipelinePlan->issue == FlowchartLayoutIssue::None && pipelinePlan->nodes.size() == 9u &&
              pipelinePlan->edges.size() == 10u && pipelineBatch->nodes.size() == 9u,
          "the reported BT pipeline retains all authored identities with bounded cooperative preparation");
    for (std::size_t node = 0u; node < expectedRanks.size(); ++node)
        check(pipelinePlan->nodes[node].rank == expectedRanks[node] && pipelineBatch->nodes[node].rank == expectedRanks[node],
              "slack Selection and Resources ranks align beside Geometry before Paint");
    check(Near(pipelinePlan->nodes[1u].bounds.y, pipelinePlan->nodes[5u].bounds.y) &&
              Near(pipelinePlan->nodes[6u].bounds.y, pipelinePlan->nodes[5u].bounds.y) && pipelinePlan->extent.height < 500.0,
          "the pipeline uses compact independent rank corridors rather than global per-edge vertical gaps");
    check(pipelinePlan->edges[7u].path.back().x < pipelinePlan->edges[5u].path.back().x &&
              pipelinePlan->edges[5u].path.back().x < pipelinePlan->edges[6u].path.back().x,
          "the three inputs have distinct correctly ordered Paint attachment points");
    for (const auto edge : {0u, 2u, 5u})
    {
        const auto& path = pipelinePlan->edges[edge].path;
        check(std::ranges::all_of(path, [&](auto point) { return Near(point.x, path.front().x); }) && path.front().y > path.back().y,
              "F04's available attachment faces give a straight bottom-to-top arrow");
    }
    const auto dense =
        Place(Graph(L"flowchart TD\nDraft -->|review| Summary\nNotes -->|check| Preview\nDraft -->|preview| Preview\nNotes -->|summarize| Summary"), check);
    check(dense->issue == FlowchartLayoutIssue::None && dense->edges.size() == 4u, "the reported dense join retains all four relationships");
    const auto leftSide  = [](const auto& node) { return node.bounds.x; };
    const auto rightSide = [](const auto& node) { return node.bounds.x + node.bounds.width; };
    const auto left      = leftSide(std::ranges::min(dense->nodes, {}, leftSide));
    const auto right     = rightSide(std::ranges::max(dense->nodes, {}, rightSide));
    for (std::size_t index = 0u; index < dense->edges.size(); ++index)
    {
        const auto& edge = dense->edges[index];
        check((edge.separateCrossings || edge.bridgeCrossings) &&
                  std::ranges::all_of(edge.path, [left, right](auto point) { return point.x >= left && point.x <= right; }),
              "every dense join stays in the rank's interior channels");
        for (std::size_t prior = 0u; prior < index; ++prior)
        {
            const auto& a = dense->edges[prior].label;
            const auto& b = edge.label;
            check(a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y || b.y + b.height <= a.y,
                  "dense relationship labels each have exclusive space");
        }
    }
    check(ProperRouteCrossings(dense->edges) == 1u, "the two-by-two join has one proper crossing rather than a shared line");
    for (const auto edge : {4u, 9u})
    {
        const auto& path    = pipelinePlan->edges[edge].path;
        const auto& batched = pipelineBatch->edges[edge].path;
        const auto minimum = std::min(path.front().x, path.back().x), maximum = std::max(path.front().x, path.back().x);
        check(path[2u].x >= minimum && path[2u].x <= maximum && Near(path[2u].x, path[3u].x) && Near(path[2u].x, batched[2u].x),
              "both long pipeline dependencies use a repeatable port corridor with no cross-axis detour");
    }
    const auto genericClass = Graph(L"classDiagram\nclass A {\n+List~int~ values\n+find(Key~T~ key) Result~T~\n}\n");
    check(genericClass->outcome == FlowchartOutcome::Prepared && genericClass->nodes.size() == 1u &&
              genericClass->nodes[0u].label == L"A\n+List<int> values\n+find(Key<T> key) Result<T>" && genericClass->nodes[0u].compartmentCount == 2u,
          "bounded class generic notation becomes readable angle brackets in its original member compartments");
    for (const auto source : {L"classDiagram\nA : List~int\n", L"classDiagram\nA : List~~\n"})
    {
        const auto rejected = Graph(source);
        check(rejected->outcome == FlowchartOutcome::Unsupported && rejected->source == source && rejected->nodes.empty(),
              "unclosed or empty class generic notation retains exact source without partial models");
    }
    const auto standaloneNote = Graph(L"classDiagram\nnote \"A standalone note\"\n");
    const auto standalonePlan = Place(standaloneNote, check);
    check(standaloneNote->nodes.size() == 1u && standaloneNote->nodes[0].shape == FlowchartShape::Note &&
              standaloneNote->nodes[0].noteTarget == MarkdownNoNode && standaloneNote->nodes[0].label == L"A standalone note" &&
              standalonePlan->issue == FlowchartLayoutIssue::None && standalonePlan->nodes.size() == 1u,
          "standalone class notes retain their label and native note geometry");
    const auto attachedNote = Graph(L"classDiagram\nclass A\nnote for A \"Attached note\"\n");
    const auto attachedPlan = Place(attachedNote, check);
    check(attachedNote->nodes.size() == 2u && attachedNote->nodes[1].shape == FlowchartShape::Note && attachedNote->nodes[1].noteTarget == 0u &&
              attachedNote->edges.size() == 1u && attachedNote->edges[0].relation == FlowchartRelation::Note &&
              attachedPlan->issue == FlowchartLayoutIssue::None && attachedPlan->edges.size() == 1u,
          "attached class notes retain their target, dotted relation and native geometry");
    for (const auto source : {L"classDiagram\nnote \"unclosed\n", L"classDiagram\nnote for A \"\"\n", L"classDiagram\nnote \"x\" trailing\n"})
    {
        const auto rejected = Graph(source);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == source && rejected->nodes.empty() && rejected->edges.empty(),
              "malformed class notes retain exact source without partial graph publication");
    }
    const auto namespaced = Graph(L"classDiagram\nnamespace Domain {\nclass A\nclass B\nA --> B\n}\n");
    const std::vector<FlowchartSize> namespaceNodes(namespaced->nodes.size(), {16.0, 12.0}), namespaceEdges(namespaced->edges.size()),
        namespaceLabels(namespaced->groups.size(), {16.0, 12.0});
    NativeFlowchartLayout namespaceLayout;
    namespaceLayout.Begin(namespaced, namespaceNodes, namespaceEdges, {}, {}, namespaceLabels);
    const auto namespacedPlan = Complete(namespaceLayout, check);
    check(namespaced->groups.size() == 1u && namespaced->groups[0].title == L"Domain" && namespaced->nodes.size() == 2u &&
              namespaced->nodes[0].groupMask == 1u && namespaced->nodes[1].groupMask == 1u && namespacedPlan->issue == FlowchartLayoutIssue::None &&
              namespacedPlan->groups.size() == 1u,
          "class namespace owns its members and has bounded native group geometry");
    const auto grid = Graph(L"graph TD\nC1-->A2\nsubgraph One\nA1-->A2\nend\nsubgraph Two\nB1-->B2\nend\nsubgraph Three\nC1-->C2\nend\n");
    const std::vector<FlowchartSize> gridNodes(grid->nodes.size(), {16.0, 12.0}), gridEdges(grid->edges.size()), gridLabels(grid->groups.size(), {16.0, 12.0});
    NativeFlowchartLayout gridLayout;
    gridLayout.Begin(grid, gridNodes, gridEdges, {}, {}, gridLabels);
    const auto gridPlan = Complete(gridLayout, check);
    check(gridPlan->issue == FlowchartLayoutIssue::None && gridPlan->groups.size() == 3u && gridPlan->nodes.size() == 6u,
          "interleaved two-rank group grid is placed without group collisions");
    if (gridPlan->groups.size() == 3u)
        for (std::size_t group = 0u; group < gridPlan->groups.size(); ++group)
            for (std::size_t other = group + 1u; other < gridPlan->groups.size(); ++other)
                check(gridPlan->groups[group].bounds.x + gridPlan->groups[group].bounds.width <= gridPlan->groups[other].bounds.x ||
                          gridPlan->groups[other].bounds.x + gridPlan->groups[other].bounds.width <= gridPlan->groups[group].bounds.x,
                      "group columns have disjoint independently checked bounds");
    for (const auto source :
         {L"classDiagram\nnamespace Empty {\n}\n", L"classDiagram\nnamespace A {\nclass B\n", L"classDiagram\nnamespace 2Bad {\nclass A\n}\n"})
    {
        const auto rejected = Graph(source);
        check(rejected->outcome != FlowchartOutcome::Prepared && rejected->source == source && rejected->groups.empty(),
              "invalid class namespace retains exact source without a partial model");
    }
    const auto shapes = Place(Graph(L"graph TD;A[box];B(round);C((circle));D{diamond}"), check);
    check(Near(shapes->nodes[0u].bounds.width, 40.0) && Near(shapes->nodes[1u].bounds.width, 40.0) && Near(shapes->nodes[2u].bounds.width, std::sqrt(2624.0)) &&
              Near(shapes->nodes[2u].bounds.height, std::sqrt(2624.0)) && Near(shapes->nodes[3u].bounds.width, 80.0) &&
              Near(shapes->nodes[3u].bounds.height, 64.0),
          "each supported shape contains the padded measured label");
    const auto hexagon = Place(Graph(L"flowchart TD;A{{decision}}-->B"), check);
    check(hexagon->issue == FlowchartLayoutIssue::None && hexagon->nodes[0u].shape == FlowchartShape::Hexagon &&
              hexagon->nodes[0u].bounds.width >= 2.0 * hexagon->nodes[0u].label.width &&
              Near(hexagon->edges[0u].path[0u].x, hexagon->nodes[0u].bounds.x + hexagon->nodes[0u].bounds.width / 2.0) &&
              Near(hexagon->edges[0u].path[0u].y, hexagon->nodes[0u].bounds.y + hexagon->nodes[0u].bounds.height),
          "hexagon encloses its label in its straight middle band and attaches at the bottom edge");
    const auto subroutine = Place(Graph(L"flowchart TD;A[[operation]]-->B"), check);
    check(subroutine->issue == FlowchartLayoutIssue::None && subroutine->nodes[0u].shape == FlowchartShape::Subroutine &&
              subroutine->nodes[0u].bounds.width >= subroutine->nodes[0u].label.width + 40.0,
          "subroutine label remains inside the inset vertical rules");
    const auto stadium           = Place(Graph(L"flowchart LR;A([capsule label])-->B([target])"), check);
    const auto& capsule          = stadium->nodes[0u];
    const auto& port             = stadium->edges[0u].path[0u];
    const auto& target           = stadium->nodes[1u].bounds;
    const auto& targetPort       = stadium->edges[0u].path[5u];
    const auto radius            = capsule.bounds.height / 2.0;
    const auto textHalfHeight    = capsule.label.height / 2.0;
    const auto straightHalfWidth = (capsule.bounds.width - capsule.bounds.height) / 2.0;
    check(capsule.shape == FlowchartShape::Stadium && capsule.bounds.width >= capsule.label.width + capsule.bounds.height &&
              straightHalfWidth >= capsule.label.width / 2.0 && textHalfHeight < radius,
          "stadium label rectangle stays inside its capsule straight band with shape-aware clearance");
    check(Near(port.x, capsule.bounds.x + capsule.bounds.width) && Near(port.y, capsule.bounds.y + capsule.bounds.height / 2.0) &&
              Near(targetPort.x, target.x) && Near(targetPort.y, target.y + target.height / 2.0) && radius > 0.0,
          "left-to-right edge ports land on the true capsule end boundaries");
    const auto cycles = Place(Graph(L"graph TD;A-->B;B-->A;A-->A;A-->B"), check);
    check(cycles->edges[0u].route == FlowchartRoute::Forward && cycles->edges[1u].route == FlowchartRoute::Back &&
              cycles->edges[2u].route == FlowchartRoute::Self && cycles->edges[3u].route == FlowchartRoute::Forward &&
              cycles->edges[0u].path[2u].x != cycles->edges[3u].path[2u].x,
          "stable DFS distinguishes cycles and self loops while parallel edges own separate lanes");
    // Skipping the intermediate rank keeps the forward labels on exterior
    // lanes. Adjacent labeled links now have their own corridor regressions.
    constexpr std::wstring_view laneRelations = L";A-->|wide|B;A-->|n|C;A-->|m|D;B-->|back|A;C-->A;A-->M;M-->B;M-->C;M-->D";
    const auto lanesGraph                     = Graph(std::wstring(L"graph TD") + std::wstring(laneRelations));
    const std::vector<FlowchartSize> laneNodes(lanesGraph->nodes.size(), {16.0, 12.0});
    std::vector<FlowchartSize> laneLabels(lanesGraph->edges.size(), FlowchartSize{});
    laneLabels[0u] = {100.0, 12.0};
    laneLabels[1u] = laneLabels[2u] = {8.0, 12.0};
    laneLabels[3u]                  = {80.0, 12.0};
    NativeFlowchartLayout laneLayout;
    laneLayout.Begin(lanesGraph, laneNodes, laneLabels, {}, {}, {}, {}, FlowchartStrategy::Corridors);
    const auto variableLanes = Complete(laneLayout, check);
    check(variableLanes->issue == FlowchartLayoutIssue::None && variableLanes->edges.size() == 9u &&
              Near(variableLanes->edges[1u].path[2u].x - variableLanes->edges[0u].path[2u].x, 108.0) &&
              Near(variableLanes->edges[2u].path[2u].x - variableLanes->edges[1u].path[2u].x, 16.0) &&
              variableLanes->edges[0u].label.x + variableLanes->edges[0u].label.width < variableLanes->edges[1u].path[2u].x &&
              variableLanes->edges[3u].label.x + variableLanes->edges[3u].label.width < variableLanes->nodes[0u].bounds.x,
          "wide labels reserve only their own lane, on both sides of the graph");
    // A tall caption can be packed above an interior horizontal track.
    // Test visual order and clearance there, and exact exterior pitch on reversal.
    for (const std::wstring_view dir : {std::wstring_view(L"BT"), std::wstring_view(L"LR"), std::wstring_view(L"RL")})
    {
        const auto varied     = Graph(std::wstring(L"graph ") + std::wstring(dir) + std::wstring(laneRelations));
        const bool horizontal = dir != L"BT";
        auto labels           = laneLabels;
        if (horizontal)
            for (auto& dimension : labels)
                std::swap(dimension.width, dimension.height);
        NativeFlowchartLayout variedLayout;
        variedLayout.Begin(varied, laneNodes, labels, {}, {}, {}, {}, FlowchartStrategy::Corridors);
        const auto bands = Complete(variedLayout, check);
        check(bands->issue == FlowchartLayoutIssue::None && bands->edges.size() == 9u, "the labeled fan survives a change of direction");
        Invariants(*bands, check);
        const auto cross = [&](std::size_t edge)
        {
            const auto& port = bands->edges[edge].path[2u];
            return horizontal ? port.y : port.x;
        };
        check(horizontal ? cross(1u) >= cross(0u) + 8.0 && cross(2u) >= cross(1u) + 8.0
                         : Near(cross(1u) - cross(0u), 108.0) && Near(cross(2u) - cross(1u), 16.0),
              "sibling tracks maintain their order and sufficient separation under reflection");
    }
    constexpr std::wstring_view skippingLinks = L"flowchart TD;A-->B;B-->C;C-->D;D-->E;E-->F;A-->C;D-->F;B-->D";
    check(ProperRouteCrossings(Place(Graph(skippingLinks), check)->edges) == 0u, "links over intermediate ranks take sides without crossing");
    const auto sharedLanes = Place(Graph(skippingLinks), check, 1u, FlowchartStrategy::Corridors);
    check(sharedLanes->issue == FlowchartLayoutIssue::None && sharedLanes->edges.size() == 8u &&
              Near(sharedLanes->edges[5u].path[2u].x, sharedLanes->edges[6u].path[2u].x) &&
              ! Near(sharedLanes->edges[5u].path[2u].x, sharedLanes->edges[7u].path[2u].x),
          "disjoint exterior rank intervals share a lane while intersecting intervals remain separate");
    const auto sharedBack = Place(Graph(L"flowchart TD;A-->B;B-->C;C-->D;B-->A;D-->C"), check);
    check(sharedBack->issue == FlowchartLayoutIssue::None && sharedBack->edges[3u].route == FlowchartRoute::Back &&
              sharedBack->edges[4u].route == FlowchartRoute::Back && Near(sharedBack->edges[3u].path[2u].x, sharedBack->edges[4u].path[2u].x),
          "disjoint back-edge intervals share a left-side lane");
    for (const auto direction : {std::wstring_view(L"BT"), std::wstring_view(L"LR"), std::wstring_view(L"RL")})
    {
        const auto oriented = Place(Graph(std::wstring(L"graph ") + std::wstring(direction) + L";A-->B"), check);
        const auto& first   = oriented->nodes[0u].bounds;
        const auto& last    = oriented->nodes[1u].bounds;
        check(Near(first.width, 40.0) && Near(first.height, 32.0) && Near(oriented->nodes[0u].label.width, 16.0) &&
                  Near(oriented->nodes[0u].label.height, 12.0),
              "orientation preserves horizontal label and shape dimensions");
        check(direction == L"BT" ? first.y > last.y : direction == L"LR" ? first.x < last.x : first.x > last.x, "each direction changes actual flow ordering");
        for (const auto point : oriented->edges[0u].path)
            check(direction == L"BT" ? Near(point.x, oriented->edges[0u].path[0u].x) : Near(point.y, oriented->edges[0u].path[0u].y),
                  "direct routes remain collinear in every reversed or horizontal orientation");
    }
}
inline bool InteriorSegment(FlowchartPoint first, FlowchartPoint last, FlowchartRect rect) noexcept
{
    if (Near(first.x, last.x))
        return first.x > rect.x && first.x < rect.x + rect.width && std::max(first.y, last.y) > rect.y && std::min(first.y, last.y) < rect.y + rect.height;
    return first.y > rect.y && first.y < rect.y + rect.height && std::max(first.x, last.x) > rect.x && std::min(first.x, last.x) < rect.x + rect.width;
}
inline bool ShapeOutlineApproach(const FlowchartPlacedNode& node, FlowchartPoint port, FlowchartPoint outside) noexcept
{
    const auto& rect     = node.bounds;
    const auto halfWidth = rect.width / 2.0, halfHeight = rect.height / 2.0;
    const auto x = port.x - (rect.x + halfWidth), y = port.y - (rect.y + halfHeight);
    const bool leaving = (Near(port.y, outside.y) && ((x < 0.0 && outside.x <= rect.x) || (x > 0.0 && outside.x >= rect.x + rect.width))) ||
                         (Near(port.x, outside.x) && ((y < 0.0 && outside.y <= rect.y) || (y > 0.0 && outside.y >= rect.y + rect.height)));
    if (! leaving)
        return false;
    const auto u = x / halfWidth, v = y / halfHeight;
    if (node.shape == FlowchartShape::Diamond)
        return Near(std::abs(u) + std::abs(v), 1.0);
    if (node.shape == FlowchartShape::Ellipse || node.shape == FlowchartShape::Circle || node.shape == FlowchartShape::DoubleCircle ||
        node.shape == FlowchartShape::StateInitial || node.shape == FlowchartShape::StateFinal)
        return Near(u * u + v * v, 1.0);
    if (node.shape != FlowchartShape::Stadium && node.shape != FlowchartShape::Rounded)
        return false;
    const auto radius = std::min({halfWidth, halfHeight, node.shape == FlowchartShape::Rounded ? 8.0 : halfWidth});
    const auto dx     = x - std::clamp(x, radius - halfWidth, halfWidth - radius);
    const auto dy     = y - std::clamp(y, radius - halfHeight, halfHeight - radius);
    return Near(dx * dx + dy * dy, radius * radius);
}
template <typename Check> inline void Invariants(const FlowchartLayoutPlan& plan, Check&& check)
{
    check(plan.issue == FlowchartLayoutIssue::None && plan.extent.width > 0.0 && plan.extent.height > 0.0 &&
              plan.extent.width <= NativeFlowchartLayout::MaximumExtent && plan.extent.height <= NativeFlowchartLayout::MaximumExtent,
          "admitted graph has bounded positive geometry");
    const auto inside = [&](FlowchartRect rect)
    {
        check(rect.x >= 0.0 && rect.y >= 0.0 && rect.x + rect.width <= plan.extent.width && rect.y + rect.height <= plan.extent.height,
              "shape/label is inside complete retained bounds");
    };
    for (std::size_t index = 0u; index < plan.nodes.size(); ++index)
    {
        const auto& bounds = plan.nodes[index].bounds;
        inside(bounds);
        inside(plan.nodes[index].label);
        const auto& label = plan.nodes[index].label;
        check(label.x >= bounds.x && label.y >= bounds.y && label.x + label.width <= bounds.x + bounds.width &&
                  label.y + label.height <= bounds.y + bounds.height,
              "horizontal measured label is contained by its own shape bounds");
        const auto relativeX = label.width / bounds.width, relativeY = label.height / bounds.height;
        if (plan.nodes[index].shape == FlowchartShape::Circle)
            check(relativeX * relativeX + relativeY * relativeY <= 1.0, "all label corners lie inside the circle");
        if (plan.nodes[index].shape == FlowchartShape::Ellipse)
            check(relativeX * relativeX + relativeY * relativeY <= 1.0, "all label corners lie inside the ellipse");
        if (plan.nodes[index].shape >= FlowchartShape::Asymmetric && plan.nodes[index].shape <= FlowchartShape::ReverseTrapezoid)
            check(label.x >= bounds.x + bounds.width * .25 && label.x + label.width <= bounds.x + bounds.width * .75,
                  "legacy polygon label remains within the independently safe central band");
        if (plan.nodes[index].shape == FlowchartShape::DoubleCircle)
        {
            const auto innerX = label.width / (bounds.width - 8.0), innerY = label.height / (bounds.height - 8.0);
            check(innerX * innerX + innerY * innerY <= 1.0, "all label corners lie inside the double circle's inner outline");
        }
        if (plan.nodes[index].shape == FlowchartShape::Diamond)
            check(relativeX + relativeY <= 1.0, "all label corners lie inside the diamond");
        for (std::size_t other = 0u; other < index; ++other)
        {
            const auto& previous = plan.nodes[other].bounds;
            check(bounds.x >= previous.x + previous.width || bounds.x + bounds.width <= previous.x || bounds.y >= previous.y + previous.height ||
                      bounds.y + bounds.height <= previous.y,
                  "ranked graph shape rectangles never overlap");
        }
    }
    for (std::size_t edgeIndex = 0u; edgeIndex < plan.edges.size(); ++edgeIndex)
    {
        const auto& edge = plan.edges[edgeIndex];
        if (edge.hasLabel)
        {
            inside(edge.label);
            for (const auto& node : plan.nodes)
                check(edge.label.x >= node.bounds.x + node.bounds.width || edge.label.x + edge.label.width <= node.bounds.x ||
                          edge.label.y >= node.bounds.y + node.bounds.height || edge.label.y + edge.label.height <= node.bounds.y,
                      "exterior edge labels cannot overlap a node");
            for (std::size_t previous = 0u; previous < edgeIndex; ++previous)
                if (plan.edges[previous].hasLabel)
                {
                    const auto& other = plan.edges[previous].label;
                    check(edge.label.x >= other.x + other.width || edge.label.x + edge.label.width <= other.x || edge.label.y >= other.y + other.height ||
                              edge.label.y + edge.label.height <= other.y,
                          "distinct exterior lanes prevent edge-label overlap");
                }
        }
        for (std::size_t index = 1u; index < edge.path.size(); ++index)
        {
            const auto first = edge.path[index - 1u], last = edge.path[index];
            check(Near(first.x, last.x) || Near(first.y, last.y), "every retained route segment is orthogonal");
            check(first.x >= 0.0 && first.y >= 0.0 && first.x <= plan.extent.width && first.y <= plan.extent.height, "routes remain inside retained bounds");
            const auto samePoint = [](FlowchartPoint a, FlowchartPoint b) { return Near(a.x, b.x) && Near(a.y, b.y); };
            if (samePoint(first, last))
                continue;
            for (std::size_t nodeIndex = 0u; nodeIndex < plan.nodes.size(); ++nodeIndex)
            {
                const auto& node   = plan.nodes[nodeIndex];
                const auto& rect   = node.bounds;
                const auto slanted = node.shape >= FlowchartShape::Parallelogram && node.shape <= FlowchartShape::ReverseTrapezoid;
                const auto sideGap = [&](FlowchartPoint endpoint, FlowchartPoint outer)
                {
                    return slanted && Near(endpoint.y, rect.y + rect.height / 2.0) && Near(endpoint.y, outer.y) &&
                           ((Near(endpoint.x, rect.x + rect.width * .125) && outer.x <= rect.x) ||
                            (Near(endpoint.x, rect.x + rect.width * .875) && outer.x >= rect.x + rect.width));
                };
                const bool allowed = (samePoint(first, edge.path.front()) && (sideGap(first, last) || ShapeOutlineApproach(node, first, last))) ||
                                     (samePoint(last, edge.path.back()) && (sideGap(last, first) || ShapeOutlineApproach(node, last, first)));
                if (! allowed && InteriorSegment(first, last, rect))
                    check(false,
                          std::format("edge {} leg {} intersects node {} ({}); route [({:.2f},{:.2f}),({:.2f},{:.2f})] node [{:.2f},{:.2f},{:.2f},{:.2f}]",
                                      edgeIndex,
                                      index,
                                      nodeIndex,
                                      static_cast<unsigned>(node.shape),
                                      first.x,
                                      first.y,
                                      last.x,
                                      last.y,
                                      rect.x,
                                      rect.y,
                                      rect.width,
                                      rect.height)
                              .c_str());
            }
        }
    }
}
template <typename Check> inline void CrossingReduction(Check&& check)
{
    check(ProperIntersection({0.0, 2.0}, {4.0, 2.0}, {2.0, 0.0}, {2.0, 4.0}) && ProperIntersection({0.0, 0.0}, {4.0, 4.0}, {0.0, 4.0}, {4.0, 0.0}),
          "signed-area oracle recognizes hand-placed orthogonal and oblique interior crossings");
    check(! ProperIntersection({0.0, 0.0}, {2.0, 2.0}, {2.0, 2.0}, {4.0, 0.0}) && ! ProperIntersection({0.0, 0.0}, {4.0, 0.0}, {1.0, 0.0}, {3.0, 0.0}) &&
              ! ProperIntersection({0.0, 0.0}, {0.0, 0.0}, {-1.0, 0.0}, {1.0, 0.0}) && ! ProperIntersection({0.0, 0.0}, {1.0, 1.0}, {2.0, 0.0}, {2.0, 4.0}),
          "signed-area oracle rejects endpoint contact, overlapping or empty legs and disjoint segments");
    // This is not a matching: two edges leave A and two enter Y. Source order
    // has one adjacent-rank inversion and two proper routed crossings.
    for (const auto direction : {L"TD", L"BT", L"LR", L"RL"})
    {
        const auto relations = std::wstring(L"graph ") + direction + L";A;B;C;X;Y;Z;A-->X;A-->Y;B-->X";
        const auto solved    = Place(Graph(relations), check);
        Invariants(*solved, check);
        check(ProperRouteCrossings(solved->edges) == 0u, "reordering and separate ports remove every crossing of a planar graph");
        const auto graph   = Graph(relations);
        const auto single  = Place(graph, check, 1u, FlowchartStrategy::Corridors);
        const auto batched = Place(graph, check, 113u, FlowchartStrategy::Corridors);
        Invariants(*single, check);
        const bool vertical = direction[0] == L'T' || direction[0] == L'B';
        const auto center   = [](const FlowchartLayoutPlan& plan, std::size_t node)
        {
            const auto& box = plan.nodes[node].bounds;
            return FlowchartPoint{box.x + box.width / 2.0, box.y + box.height / 2.0};
        };
        std::size_t actualCrossings{};
        for (std::size_t edge = 0u; edge < graph->edges.size(); ++edge)
            for (std::size_t prior = 0u; prior < edge; ++prior)
            {
                const auto& a = graph->edges[edge];
                const auto& b = graph->edges[prior];
                if (a.from == b.from || a.to == b.to)
                    continue;
                actualCrossings += ProperIntersection(center(*single, a.from), center(*single, a.to), center(*single, b.from), center(*single, b.to));
            }
        check(actualCrossings == 0u, "general stable rank ordering eliminates the hand-counted single source-order inversion");
        check(ProperRouteCrossings(single->edges) == 1u, "the signed-area oracle counts one proper routed crossing instead of the source order's two");
        check(single->nodes.size() == 6u && single->edges.size() == 3u && batched->nodes.size() == 6u && batched->edges.size() == 3u,
              "crossing reduction preserves authored node and edge identities");
        for (std::size_t edge = 0u; edge < graph->edges.size(); ++edge)
        {
            const auto& source = single->nodes[graph->edges[edge].from].bounds;
            const auto& target = single->nodes[graph->edges[edge].to].bounds;
            const auto& path   = single->edges[edge].path;
            check(vertical ? Near(path.front().x, source.x + source.width / 2.0) && Near(path.back().x, target.x + target.width / 2.0)
                           : Near(path.front().y, source.y + source.height / 2.0) && Near(path.back().y, target.y + target.height / 2.0),
                  "reordered routes remain attached to their original endpoints");
            check(vertical ? Near(path[2u].x, target.x + target.width / 2.0) : Near(path[2u].y, target.y + target.height / 2.0),
                  "unlabeled adjacent-rank route takes the direct corridor elbow rather than an exterior lane");
        }
        for (std::size_t node = 0u; node < single->nodes.size(); ++node)
            check(Near(single->nodes[node].bounds.x, batched->nodes[node].bounds.x) && Near(single->nodes[node].bounds.y, batched->nodes[node].bounds.y),
                  "single-event and batched sweeps publish identical node placement");
    }
    // The first rank contains a tall circle beside a short rectangle. Each
    // elbow must leave the complete rank band, not merely its own source box.
    for (const auto direction : {L"TD", L"BT", L"LR", L"RL"})
    {
        const auto graph = Graph(std::wstring(L"graph ") + direction + L";A((Tall));B[short];C[one];D[two];A-->C;B-->D");
        const std::array<FlowchartSize, 4u> nodes{{{16.0, 80.0}, {10.0, 10.0}, {30.0, 18.0}, {50.0, 12.0}}};
        const std::array<FlowchartSize, 2u> edges{};
        NativeFlowchartLayout layout;
        layout.Begin(graph, nodes, edges);
        const auto plan = Complete(layout, check, 1u);
        Invariants(*plan, check);
        for (const auto& edge : plan->edges)
        {
            const auto point      = edge.path[1u];
            const auto& circle    = plan->nodes[0u].bounds;
            const auto& rectangle = plan->nodes[1u].bounds;
            const bool outside    = direction[0] == L'T'   ? point.y >= std::max(circle.y + circle.height, rectangle.y + rectangle.height)
                                    : direction[0] == L'B' ? point.y <= std::min(circle.y, rectangle.y)
                                    : direction[0] == L'L' ? point.x >= std::max(circle.x + circle.width, rectangle.x + rectangle.width)
                                                           : point.x <= std::min(circle.x, rectangle.x);
            check(outside, "direct elbow begins beyond the complete unequal-height rank band");
        }
    }
    // In this graph the candidate has three proper crossings versus two in
    // source order. Retain the latter even though its endpoint score is worse.
    constexpr std::wstring_view guardedLinks = L"graph TD;A;B;C;X;Y;Z;A-->X;A-->Y;B-->Y;C-->X;C-->Y";
    check(ProperRouteCrossings(Place(Graph(guardedLinks), check, 7u)->edges) <= 1u, "the layered solver improves on both adjacent-rank orders");
    const auto guarded = Place(Graph(guardedLinks), check, 7u, FlowchartStrategy::Corridors);
    Invariants(*guarded, check);
    check(guarded->nodes[0u].bounds.x < guarded->nodes[1u].bounds.x && guarded->nodes[1u].bounds.x < guarded->nodes[2u].bounds.x &&
              guarded->nodes[3u].bounds.x < guarded->nodes[4u].bounds.x,
          "a candidate with worse routed crossings restores both source-order ranks");
    check(ProperRouteCrossings(guarded->edges) == 2u, "route guard retains the two hand-counted crossings under the independent signed-area oracle");
    std::wstring maximum = L"graph TD;";
    for (std::size_t node = 0u; node < 64u; ++node)
        maximum += L"A" + std::to_wstring(node) + L";";
    for (std::size_t node = 0u; node < 64u; ++node)
        maximum += L"B" + std::to_wstring(node) + L";";
    for (std::size_t edge = 0u; edge < 512u; ++edge)
        maximum += L"A" + std::to_wstring(edge % 64u) + L"-->B" + std::to_wstring((edge * 7u + edge / 64u) % 64u) + L";";
    const auto largeGraph = Graph(maximum);
    check(largeGraph->outcome == FlowchartOutcome::Prepared && largeGraph->nodes.size() == 128u && largeGraph->edges.size() == 512u,
          "maximum-edge crossing fixture is admitted without duplicate endpoint pairs");
    const auto largePlan = Place(largeGraph, check, 1u);
    check(largePlan->issue == FlowchartLayoutIssue::None && largePlan->nodes.size() == 128u && largePlan->edges.size() == 512u,
          "maximum-edge routing completes within the finite event budget");
    const auto graph = Graph(L"graph TD;A;B;C;X;Y;Z;A-->X;A-->Y;B-->Y;C-->X");
    const std::vector<FlowchartSize> nodes(graph->nodes.size(), {16.0, 12.0}), edges(graph->edges.size(), {0.0, 0.0});
    NativeFlowchartLayout layout;
    layout.Begin(graph, nodes, edges);
    const auto prior = Complete(layout, check, 7u);
    for (const auto steps : {20u, 40u, 60u, 80u})
    {
        layout.Begin(graph, nodes, edges);
        for (std::size_t step = 0u; step < steps && layout.HasPendingPreparation(); ++step)
            check(layout.Advance(1u).workUnits == 1u, "crossing staging consumes one bounded event");
        layout.Cancel();
        check(! layout.HasPendingPreparation() && layout.Published() == prior, "cancelling ordering or route evaluation preserves the previous publication");
    }
}
// Captions, frames and strokes stay apart whichever strategy placed them.
template <typename Check> inline void SeparateContent(const FlowchartModel& graph, const FlowchartLayoutPlan& plan, Check&& check)
{
    const auto covers = [](FlowchartRect a, FlowchartRect b)
    { return a.x + a.width > b.x + .5 && b.x + b.width > a.x + .5 && a.y + a.height > b.y + .5 && b.y + b.height > a.y + .5; };
    for (std::size_t edge = 0u; edge < plan.edges.size(); ++edge)
    {
        const auto& path = plan.edges[edge].path;
        const auto mask  = graph.nodes[graph.edges[edge].from].groupMask | graph.nodes[graph.edges[edge].to].groupMask;
        for (std::size_t leg = 1u; leg < path.size(); ++leg)
        {
            const FlowchartRect line{std::min(path[leg - 1u].x, path[leg].x),
                                     std::min(path[leg - 1u].y, path[leg].y),
                                     std::abs(path[leg - 1u].x - path[leg].x),
                                     std::abs(path[leg - 1u].y - path[leg].y)};
            for (std::size_t other = 0u; other < plan.edges.size(); ++other)
                check(other == edge || ! plan.edges[other].hasLabel || ! covers(line, plan.edges[other].label), "no connector runs through another caption");
            for (std::size_t group = 0u; group < plan.groups.size(); ++group)
            {
                check(! covers(line, plan.groups[group].label), "no connector runs through a frame title");
                // Ranks on both sides of a frame can only meet across it.
                const FlowchartRect turn{path[leg].x - 1.0, path[leg].y - 1.0, 2.0, 2.0};
                check((mask & (1u << group)) || ! covers(turn, plan.groups[group].bounds), "an unrelated connector never turns inside a frame");
            }
        }
        for (std::size_t group = 0u; plan.edges[edge].hasLabel && group < plan.groups.size(); ++group)
            check((mask & (1u << group)) || ! covers(plan.edges[edge].label, plan.groups[group].bounds), "unrelated captions stay outside a frame");
    }
    for (std::size_t group = 0u; group < plan.groups.size(); ++group)
        for (std::size_t node = 0u; node < plan.nodes.size(); ++node)
        {
            const auto& frame = plan.groups[group].bounds;
            const auto& shape = plan.nodes[node].bounds;
            const bool inside =
                frame.x <= shape.x && frame.y <= shape.y && frame.x + frame.width >= shape.x + shape.width && frame.y + frame.height >= shape.y + shape.height;
            check((graph.nodes[node].groupMask & (1u << group)) ? inside : ! covers(frame, shape), "a frame holds its members and nothing else");
        }
}
// Subgraphs, repeated self-loops and graphs over 64 items reach the layered
// solver in every direction. The budgets come from hand-drawn arrangements.
template <typename Check> inline void LayeredFlowcharts(Check&& check)
{
    constexpr std::wstring_view services = L"\nClient --> Gateway\nsubgraph Edge[Edge]\nGateway --> Auth\nAuth -->|no| Login\nend\n"
                                           L"subgraph Core[Core]\nOrders -->|reserve| Stock\nOrders -->|charge| Pay\nStock -->|short| Orders\nend\n"
                                           L"Auth -->|yes| Orders\nPay -->|receipt| Mail\nPay -->|declined| Login\nStock -->|pick| Ware\n"
                                           L"Login -->|retry| Client\nClient -->|status| Mail\n";
    constexpr std::wstring_view nested   = L"\nA --> B\nsubgraph Outer[Outer]\nB --> C\nsubgraph Inner[Inner]\nC --> D\nC --> E\nend\nD --> F\nE --> F\nend\n"
                                           L"F --> G\nA --> G\nE -->|warn| H\nF -->|fail| A\n";
    constexpr std::wstring_view loops    = L"\nA --> B\nB -->|again| B\nB -->|once more| B\nA --> C\nC --> D\nB --> D\nA --> D\nD --> A\n";
    std::wstring wide                    = L"\n";
    for (std::size_t index = 0u; index < 36u; ++index)
        wide += L"N" + std::to_wstring(index) + L" -->|to| N" + std::to_wstring(index + 1u) + L"\n";
    for (std::size_t index = 0u; index < 9u; ++index)
        wide += L"N" + std::to_wstring(index * 4u) + L" --> N" + std::to_wstring(index * 4u + 3u) + L"\n";
    for (const auto direction : {L"TD", L"BT", L"LR", L"RL"})
        for (const auto& [body, limit] : {std::pair{services, std::size_t{2u}},
                                          std::pair{nested, std::size_t{1u}},
                                          std::pair{loops, std::size_t{0u}},
                                          std::pair{std::wstring_view(wide), std::size_t{0u}}})
        {
            const auto graph = Graph(std::wstring(L"flowchart ") + direction + std::wstring(body));
            const auto plan  = Place(graph, check);
            check(plan->issue == FlowchartLayoutIssue::None && plan->edges.size() == graph->edges.size() && plan->groups.size() == graph->groups.size(),
                  "frames, loops and longer flows keep their complete native geometry");
            if (plan->issue != FlowchartLayoutIssue::None)
                continue;
            Invariants(*plan, check);
            SeparateContent(*graph, *plan, check);
            check(ProperRouteCrossings(plan->edges) <= limit, "frames, loops and longer flows stay within their crossing budget");
        }
}
// Draft has three connectors on the face where Review has two. Their ports are
// spaced separately, and the direct link must still run straight.
template <typename Check> inline void StraightSharedPorts(Check&& check)
{
    for (const auto direction : {L"TD", L"BT", L"LR", L"RL"})
    {
        const auto graph = Graph(std::wstring(L"flowchart ") + direction + L"\nA[Draft]-->B[Review]\nB-->C[Ready]\nB-->A\nA-->C\nC-->D[Published]\n");
        const auto plan  = Place(graph, check);
        check(plan->issue == FlowchartLayoutIssue::None && plan->edges.size() == 5u, "the shared-port flow is laid out");
        if (plan->issue != FlowchartLayoutIssue::None)
            continue;
        Invariants(*plan, check);
        SeparateContent(*graph, *plan, check);
        const bool vertical = std::wstring_view(direction) == L"TD" || std::wstring_view(direction) == L"BT";
        for (const auto index : {0u, 1u, 2u, 4u})
        {
            const auto& edge = plan->edges[index];
            const auto cross = [&](const FlowchartPoint& point) { return vertical ? point.x : point.y; };
            check(std::ranges::all_of(edge.path, [&](const auto& point) { return std::abs(cross(point) - cross(edge.path.front())) < .001; }),
                  "a link between adjacent aligned boxes runs straight when both faces are shared");
            check(std::abs(cross(edge.arrow.front()) - cross(edge.path.back())) < .001, "the arrowhead follows its straightened connector");
        }
        check(std::abs((vertical ? plan->edges[0u].path.front().x - plan->edges[2u].path.front().x
                                 : plan->edges[0u].path.front().y - plan->edges[2u].path.front().y)) >= 10.0,
              "the straightened link keeps its distance from the return");
    }
}
template <typename Check> inline void NotesAvoidRoutes(Check&& check)
{
    for (const auto source : {L"stateDiagram-v2\nA --> B\nB --> C\nC --> A\nnote left of B : side\n",
                              L"stateDiagram-v2\ndirection LR\nA --> B\nB --> C\nC --> A\nnote left of B : side\n",
                              L"stateDiagram-v2\nA --> B\nB --> C\nA --> C : jump\nnote right of B : side\n",
                              L"stateDiagram-v2\ndirection LR\nA --> B\nB --> C\nA --> C : jump\nnote right of B : side\n"})
    {
        const auto graph = Graph(source);
        check(graph && std::ranges::any_of(graph->nodes, [](const auto& node) { return node.shape == FlowchartShape::Note; }),
              "note-route fixture parses an actual attached note");
        const auto plan = Place(graph, check);
        check(plan && (plan->issue == FlowchartLayoutIssue::None || plan->issue == FlowchartLayoutIssue::DiagramExtent),
              "an unsafe note either has safe geometry or fails closed with its bounded-layout issue");
        if (plan->issue == FlowchartLayoutIssue::None)
            Invariants(*plan, check);
        else
            check(plan->nodes.empty() && plan->edges.empty(), "a refused note route never publishes partial geometry");
    }
    for (const auto source : {L"stateDiagram-v2\nA --> B\nnote left of A : side\n", L"stateDiagram-v2\nA --> B\nnote right of A : side\n"})
    {
        const auto graph = Graph(source);
        check(graph != nullptr, "the independent adjacent-note fixture parses");
        const auto plan = Place(graph, check);
        check(plan && plan->issue == FlowchartLayoutIssue::None, "ordinary noncolliding notes remain supported");
        Invariants(*plan, check);
    }
}
template <typename Check> inline void Corpus(Check&& check)
{
    std::size_t admitted{};
    for (const auto& example : NativeFlowchartCorpus::flowcharts)
    {
        if (example.outcome != FlowchartOutcome::Prepared)
            continue;
        const auto graph = Graph(example.source);
        const auto first = Place(graph, check, 1u), batched = Place(graph, check, 113u);
        Invariants(*first, check);
        Invariants(*batched, check);
        check(first->groups.size() == graph->groups.size(), "all admitted source groups retain geometry");
        for (std::size_t group = 0u; group < first->groups.size(); ++group)
        {
            const auto& bounds = first->groups[group].bounds;
            const auto bit     = static_cast<std::uint16_t>(1u << group);
            for (std::size_t node = 0u; node < first->nodes.size(); ++node)
            {
                const auto& shape = first->nodes[node].bounds;
                if (graph->nodes[node].groupMask & bit)
                    check(bounds.x <= shape.x && bounds.y <= shape.y && bounds.x + bounds.width >= shape.x + shape.width &&
                              bounds.y + bounds.height >= shape.y + shape.height,
                          "group bounds contain each authored member");
                else
                    check(bounds.x >= shape.x + shape.width || bounds.x + bounds.width <= shape.x || bounds.y >= shape.y + shape.height ||
                              bounds.y + bounds.height <= shape.y,
                          "group bounds do not cover an unrelated node");
            }
        }
        check(first->nodes.size() == batched->nodes.size() && first->edges.size() == batched->edges.size() &&
                  Near(first->extent.width, batched->extent.width) && Near(first->extent.height, batched->extent.height),
              "one-event and batched graph requests have deterministic extents and topology");
        check(first->groups.size() == batched->groups.size(), "budget choice preserves group topology");
        for (std::size_t index = 0u; index < first->nodes.size(); ++index)
        {
            const auto& a = first->nodes[index].bounds;
            const auto& b = batched->nodes[index].bounds;
            check(Near(a.x, b.x) && Near(a.y, b.y) && Near(a.width, b.width) && Near(a.height, b.height),
                  "budget choice preserves every authored node's complete geometry");
        }
        for (std::size_t index = 0u; index < first->groups.size(); ++index)
        {
            const auto& a = first->groups[index].bounds;
            const auto& b = batched->groups[index].bounds;
            check(Near(a.x, b.x) && Near(a.y, b.y) && Near(a.width, b.width) && Near(a.height, b.height),
                  "budget choice preserves every authored group envelope");
        }
        for (std::size_t index = 0u; index < first->edges.size(); ++index)
        {
            check(first->edges[index].path.size() == batched->edges[index].path.size(), "budget choice preserves route vertex counts");
            for (std::size_t point = 0u; point < first->edges[index].path.size(); ++point)
                check(Near(first->edges[index].path[point].x, batched->edges[index].path[point].x) &&
                          Near(first->edges[index].path[point].y, batched->edges[index].path[point].y),
                      "budget choice cannot change edge routing");
        }
        ++admitted;
    }
    check(admitted == 41u, "geometry covers every admitted original reference graph");
    for (const auto direction : {L"TB", L"BT", L"LR", L"RL"})
    {
        const auto source =
            std::wstring(L"flowchart ") + direction + L"\nA>flag] --> B[/forward/] --> C[\\reverse\\] --> D[/up\\] --> E[\\down/] --> F(-oval-)\n";
        const auto graph = Graph(source);
        const auto plan  = Place(graph, check, 7u);
        check(graph->outcome == FlowchartOutcome::Prepared && graph->nodes.size() == 6u && graph->edges.size() == 5u,
              "all slanted legacy shapes and ellipse form one source-ordered chain");
        Invariants(*plan, check);
        if (plan->nodes.size() == 6u && plan->edges.size() == 5u &&
            (graph->direction == FlowchartDirection::LeftRight || graph->direction == FlowchartDirection::RightLeft))
            for (std::size_t edge = 0u; edge < 5u; ++edge)
            {
                const auto& target = plan->nodes[edge + 1u];
                const auto& tip    = plan->edges[edge].path.back();
                const double inset =
                    target.shape >= FlowchartShape::Parallelogram && target.shape <= FlowchartShape::ReverseTrapezoid ? target.bounds.width * .125 : 0.0;
                const auto expectedX =
                    graph->direction == FlowchartDirection::LeftRight ? target.bounds.x + inset : target.bounds.x + target.bounds.width - inset;
                check(Near(tip.x, expectedX) && Near(tip.y, target.bounds.y + target.bounds.height / 2.0),
                      "horizontal arrows meet the actual slanted shape boundary");
            }
    }
    for (const auto direction : {L"TB", L"BT", L"LR", L"RL"})
    {
        const auto source = std::wstring(L"flowchart ") + direction + L"\nc1-->a2\nsubgraph ide1 [one]\na1-->a2\nend\n";
        const auto graph  = Graph(source);
        const auto plan   = Place(graph, check, 7u);
        Invariants(*plan, check);
        check(plan->groups.size() == 1u && plan->nodes.size() == 3u && plan->edges.size() == 2u && graph->nodes[0u].key == L"c1" &&
                  graph->nodes[1u].key == L"a2" && graph->nodes[2u].key == L"a1",
              "mixed group and external node retain source identities and complete geometry in each direction");
        if (plan->groups.size() == 1u && plan->nodes.size() == 3u)
        {
            const auto& group    = plan->groups[0u].bounds;
            const auto& outsider = plan->nodes[0u].bounds;
            check(group.x >= outsider.x + outsider.width || group.x + group.width <= outsider.x || group.y >= outsider.y + outsider.height ||
                      group.y + group.height <= outsider.y,
                  "mixed group envelope remains disjoint from the external node");
        }
    }
    const auto fanoutGraph = Graph(L"flowchart LR;A & B --> C & D --> E");
    const auto fanoutPlan  = Place(fanoutGraph, check, 7u);
    check(fanoutGraph->outcome == FlowchartOutcome::Prepared && fanoutPlan->nodes.size() == 5u && fanoutPlan->edges.size() == 6u,
          "grouped endpoint cross-products reach the existing bounded router with deterministic topology");
    Invariants(*fanoutPlan, check);
    for (const auto& edge : fanoutPlan->edges)
    {
        check(std::isfinite(edge.path.front().x) && std::isfinite(edge.path.front().y) && std::isfinite(edge.path.back().x) &&
                  std::isfinite(edge.path.back().y),
              "fan-out routing emits finite ports for every expanded edge");
        check(edge.path.front().x <= fanoutPlan->extent.width && edge.path.front().y <= fanoutPlan->extent.height &&
                  edge.path.back().x <= fanoutPlan->extent.width && edge.path.back().y <= fanoutPlan->extent.height,
              "fan-out ports remain within the finite diagram resource envelope");
    }
    for (const auto source : {L"graph TD;A-->B;B-->C;A-->C;C-->A;B-->B;D", L"graph RL;A-->|yes|B;B-->C;C-->|again|A;A-->A"})
        Invariants(*Place(Graph(source), check), check);
    std::wstring chain = L"graph TD;";
    for (std::size_t index = 1u; index < NativeFlowchartParser::MaximumNodes; ++index)
        chain += L"N" + std::to_wstring(index - 1u) + L"-->N" + std::to_wstring(index) + L";";
    const auto maximum = Place(Graph(chain), check, 113u);
    check(maximum->nodes.size() == 256u && maximum->nodes.back().rank == 255u, "maximum-depth admitted graph uses bounded iterative traversal");
    Invariants(*maximum, check);
}
template <typename Check> inline void Admission(Check&& check)
{
    auto graph = Graph(L"graph TD;A-->B");
    std::vector<FlowchartSize> nodes(2u, {16.0, 12.0}), edges(1u, FlowchartSize{});
    NativeFlowchartLayout layout;
    layout.Begin(graph, nodes, edges);
    const auto previous = Complete(layout, check);
    layout.Begin(graph, nodes, edges);
    check(layout.Advance(0u).workUnits == 0u && layout.HasPendingPreparation() && layout.Published() == previous,
          "zero budget preserves pending geometry and previous publication");
    nodes[0u].width = std::numeric_limits<double>::quiet_NaN();
    bool invalid{};
    invalid = layout.Begin(graph, nodes, edges) == SourceResult::InvalidArgument;
    check(invalid && layout.HasPendingPreparation() && layout.Published() == previous, "invalid measurements cannot replace admitted pending geometry");
    for (const auto bad : {-1.0, std::numeric_limits<double>::infinity(), NativeFlowchartLayout::MaximumExtent + 1.0})
    {
        nodes[0u].width = bad;
        invalid         = false;
        invalid         = layout.Begin(graph, nodes, edges) == SourceResult::InvalidArgument;
        check(invalid && layout.HasPendingPreparation() && layout.Published() == previous,
              "negative, infinite and over-admission metrics preserve the previous request");
    }
    nodes[0u].width = 16.0;
    invalid         = false;
    invalid         = layout.Begin(graph, std::span<const FlowchartSize>(nodes).first(1u), edges) == SourceResult::InvalidArgument;
    check(invalid && layout.HasPendingPreparation(), "measurement cardinality must match the complete graph");
    auto broken = std::make_shared<FlowchartModel>(L"invalid caller", 0u);
    broken->nodes.emplace_back();
    broken->edges.emplace_back();
    broken->edges[0u].to                           = 1u;
    const std::array<FlowchartSize, 1u> oneInvalid = {{{16.0, 12.0}}};
    invalid                                        = false;
    invalid                                        = layout.Begin(broken, oneInvalid, oneInvalid) == SourceResult::InvalidArgument;
    check(invalid && layout.HasPendingPreparation(), "invalid edge endpoints are rejected before indexing fixed staging arrays");
    layout.Advance(3u);
    layout.Cancel();
    check(! layout.HasPendingPreparation() && layout.Published() == previous, "cancellation retires partial graph geometry only");
    layout.Begin(graph, nodes, edges);
    auto replacement                        = Graph(L"graph LR;New");
    const std::array<FlowchartSize, 1u> one = {{{20.0, 12.0}}};
    layout.Begin(replacement, one, {});
    check(Complete(layout, check)->nodes.size() == 1u && previous->nodes.size() == 2u,
          "replacement request cannot publish stale two-node staging or mutate held plans");
    nodes[0u].width = NativeFlowchartLayout::MaximumExtent;
    layout.Begin(graph, nodes, edges);
    const auto capacity = Complete(layout, check);
    check(capacity->issue == FlowchartLayoutIssue::NodeExtent && capacity->nodes.empty() && capacity->edges.empty() && capacity->extent.width == 0.0,
          "node extent failure exposes no partial renderable graph");
    nodes[0u].width                          = 16.0;
    auto loop                                = Graph(L"graph TD;A-->|large|A");
    const std::array<FlowchartSize, 1u> huge = {{{65500.0, 65500.0}}};
    layout.Begin(loop, one, huge);
    const auto envelope = Complete(layout, check);
    check(envelope->issue == FlowchartLayoutIssue::DiagramExtent && envelope->nodes.empty() && envelope->edges.empty(),
          "aggregate edge labels and lanes obey the independent diagram extent limit");
    std::weak_ptr<const FlowchartModel> released = replacement;
    layout.Begin(replacement, one, {});
    const auto detached = Complete(layout, check);
    replacement.reset();
    check(released.expired() && detached->nodes.size() == 1u, "published geometry owns no source or graph and survives input retirement");
    layout.Clear();
    check(! layout.Published() && ! layout.HasPendingPreparation() && detached->nodes.size() == 1u &&
              layout.Advance().status == MarkdownPreparationStatus::Idle,
          "clear and idle preserve independently retained plans");
    const auto empty = Place(Graph(L"graph TD"), check);
    check(empty->issue == FlowchartLayoutIssue::None && empty->nodes.empty() && empty->edges.empty() && Near(empty->extent.width, 16.0) &&
              Near(empty->extent.height, 16.0),
          "an admitted empty graph has finite explicit empty bounds");
}
} // namespace FlowchartLayoutTests
