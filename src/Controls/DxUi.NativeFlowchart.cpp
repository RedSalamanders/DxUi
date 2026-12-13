#include <DxUi/Failure.h>

#include "DxUi.MarkdownCharacterReference.h"
#include "DxUi.NativeFlowchart.h"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>

namespace DxUi::RichText::Detail
{
namespace
{
bool Space(wchar_t c) noexcept
{
    return c == L' ' || c == L'\t';
}
void TrimLabel(std::wstring& value, FlowchartLabelStyles* styles) noexcept
{
    while (! value.empty() && Space(value.back()))
        value.pop_back();
    if (! styles)
        return;
    std::size_t kept{};
    for (std::size_t index = 0u; index < styles->count; ++index)
    {
        auto span = styles->spans[index];
        span.last = std::min(span.last, value.size());
        if (span.first < span.last)
            styles->spans[kept++] = span;
    }
    styles->count = kept;
}
bool Letter(wchar_t c) noexcept
{
    return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z') || c == L'_';
}
bool IdUnit(wchar_t c) noexcept
{
    return Letter(c) || (c >= L'0' && c <= L'9');
}
bool Lead(wchar_t c) noexcept
{
    return c >= 0xd800 && c <= 0xdbff;
}
bool Trail(wchar_t c) noexcept
{
    return c >= 0xdc00 && c <= 0xdfff;
}
} // namespace
struct NativeFlowchartParser::Preparation
{
    std::shared_ptr<FlowchartModel> model;
    std::wstring noteBlockText, ganttSection;
    std::size_t scan{}, first{}, depth{}, statements{}, classBlockNode{}, classBlockStart{}, descriptionBlockStart{};
    std::size_t noteBlockStart{}, noteBlockTarget{}, erBlockNode{}, erBlockStart{};
    std::array<bool, MaximumNodes> stateDescriptions{};
    std::array<bool, MaximumNodes> classAnnotations{};
    std::array<std::uint8_t, MaximumNodes> pseudoKinds{};
    std::array<std::size_t, 4u> groupStack{};
    std::array<std::size_t, 9u> mindIndent{}, mindStack{};
    struct NodeStyle
    {
        unsigned width{1u};
        unsigned fontFlags{}, mask{};
        bool dashed{};
        std::uint32_t fill{NoDiagramColor}, stroke{NoDiagramColor}, text{NoDiagramColor};
    };
    struct WidthClass
    {
        std::wstring_view name;
        NodeStyle style;
    };
    struct WidthAssignment
    {
        std::size_t node{};
        std::wstring_view name;
        MarkdownRange source;
    };
    std::array<WidthClass, 64u> widthClasses{};
    std::array<WidthAssignment, MaximumEdges> widthAssignments{};
    std::array<bool, MaximumNodes> directWidth{};
    std::array<unsigned, MaximumEdges> directEdgeStyle{};
    std::array<NodeStyle, MaximumNodes> directStyles{};
    NodeStyle defaultStyle;
    NodeStyle defaultEdgeStyle;
    bool hasDefaultStyle{};
    bool hasDefaultEdgeStyle{};
    std::size_t widthClassCount{}, widthAssignmentCount{};
    std::size_t groupDepth{};
    bool quote{}, escaped{}, pipe{}, comment{}, header{}, done{}, classBlock{}, titleSeen{}, descriptionSeen{}, descriptionBlock{}, descriptionHasLine{};
    bool noteBlock{}, noteBlockLeft{}, noteBlockHasLine{}, erBlock{};
    bool pieTitleSeen{}, ganttTitleSeen{}, ganttDateFormatSeen{}, ganttHasTask{}, mindHaveRoot{};
    std::size_t mindLevel{};
    std::size_t timelineSections{}, timelinePeriods{}, timelineEvents{};
    double pieTotal{};
    std::int64_t ganttMinimum{}, ganttMaximum{};
    explicit Preparation(std::wstring_view source, std::uint64_t revision)
        : model(std::make_shared<FlowchartModel>(source, revision)),
          noteBlockText(0u, L' '),
          ganttSection(0u, L' ')
    {
        if (source.size() > MaximumSourceUnits)
            Fail(FlowchartOutcome::Capacity, FlowchartIssue::SourceCapacity, {0u, source.size()});
    }
    std::wstring_view Text() const noexcept
    {
        return model->source;
    }
    bool Fail(FlowchartOutcome outcome, FlowchartIssue issue, MarkdownRange source) noexcept
    {
        model->outcome    = outcome;
        model->diagnostic = {issue, source};
        model->nodes.clear();
        model->edges.clear();
        model->groups.clear();
        model->accessibleTitle.clear();
        model->accessibleDescription.clear();
        done = true;
        return false;
    }
    bool Error(FlowchartIssue issue, std::size_t at, std::size_t end, FlowchartOutcome outcome = FlowchartOutcome::Malformed) noexcept
    {
        // Diagnostics are selectable source ranges. ASCII-only identifiers may
        // reject the first UTF-16 unit of a valid supplementary scalar; include
        // that whole scalar (and original CRLF pairs), never a split ACP.
        while (at && ! IsEditBoundary(Text(), at))
            --at;
        while (end < Text().size() && ! IsEditBoundary(Text(), end))
            ++end;
        return Fail(outcome, issue, {at, end});
    }
    void Skip(std::size_t& at, std::size_t end) const noexcept
    {
        while (at < end && Space(Text()[at]))
            ++at;
    }
    static bool ParseStyle(std::wstring_view properties, NodeStyle& style) noexcept
    {
        unsigned seen{};
        while (! properties.empty())
        {
            const auto comma = properties.find(L',');
            auto property    = properties.substr(0u, comma);
            while (! property.empty() && Space(property.front()))
                property.remove_prefix(1u);
            while (! property.empty() && Space(property.back()))
                property.remove_suffix(1u);
            unsigned bit{};
            if (property == L"stroke-width:1px" || property == L"stroke-width:2px" || property == L"stroke-width:3px")
            {
                bit         = 1u;
                style.width = static_cast<unsigned>(property[property.size() - 3u] - L'0');
            }
            else if (property == L"stroke-dasharray:5 5")
            {
                bit          = 2u;
                style.dashed = true;
            }
            else if (property == L"stroke-dasharray:0")
            {
                bit          = 2u;
                style.dashed = false;
            }
            else if (property == L"font-weight:bold")
            {
                bit = 4u;
                style.fontFlags |= LabelBold;
            }
            else if (property == L"font-weight:normal")
            {
                bit = 4u;
                style.fontFlags &= ~LabelBold;
            }
            else if (property == L"font-style:italic")
            {
                bit = 8u;
                style.fontFlags |= LabelItalic;
            }
            else if (property == L"font-style:normal")
            {
                bit = 8u;
                style.fontFlags &= ~LabelItalic;
            }
            else if (property.starts_with(L"fill:") || property.starts_with(L"stroke:") || property.starts_with(L"color:"))
            {
                const auto colon = property.find(L':');
                const auto value = property.substr(colon + 1u);
                const auto hex   = [](wchar_t c) noexcept -> int
                {
                    return c >= L'0' && c <= L'9' ? c - L'0' : c >= L'a' && c <= L'f' ? c - L'a' + 10 : c >= L'A' && c <= L'F' ? c - L'A' + 10 : -1;
                };
                if (value.empty() || value.front() != L'#' || (value.size() != 4u && value.size() != 7u))
                    return false;
                std::uint32_t color{};
                for (std::size_t i = 1u; i < value.size(); ++i)
                {
                    const auto digit = hex(value[i]);
                    if (digit < 0)
                        return false;
                    color = color * 16u + static_cast<std::uint32_t>(digit);
                }
                if (value.size() == 4u)
                    color = ((color >> 8u) & 15u) * 0x110000u + ((color >> 4u) & 15u) * 0x001100u + (color & 15u) * 0x000011u;
                if (property.starts_with(L"fill:"))
                {
                    bit        = 16u;
                    style.fill = color;
                }
                else if (property.starts_with(L"stroke:"))
                {
                    bit          = 32u;
                    style.stroke = color;
                }
                else
                {
                    bit        = 64u;
                    style.text = color;
                }
            }
            else
                return false;
            if (seen & bit)
                return false;
            seen |= bit;
            if (comma == std::wstring_view::npos)
                break;
            properties.remove_prefix(comma + 1u);
            if (properties.empty())
                return false;
        }
        style.mask = seen;
        return seen != 0u;
    }
    static void MergeStyle(NodeStyle& destination, const NodeStyle& source) noexcept
    {
        if (source.mask & 1u)
            destination.width = source.width;
        if (source.mask & 2u)
            destination.dashed = source.dashed;
        if (source.mask & 4u)
            destination.fontFlags = (destination.fontFlags & ~LabelBold) | (source.fontFlags & LabelBold);
        if (source.mask & 8u)
            destination.fontFlags = (destination.fontFlags & ~LabelItalic) | (source.fontFlags & LabelItalic);
        if (source.mask & 16u)
            destination.fill = source.fill;
        if (source.mask & 32u)
            destination.stroke = source.stroke;
        if (source.mask & 64u)
            destination.text = source.text;
        destination.mask |= source.mask;
    }
    bool AssignWidthClass(std::size_t node, std::wstring_view name, std::size_t firstUnit, std::size_t lastUnit)
    {
        if (name.empty() || ! Letter(name.front()) || ! std::ranges::all_of(name, IdUnit) || name.size() > MaximumIdentifierUnits ||
            node >= model->nodes.size())
            return Error(FlowchartIssue::UnsupportedStatement, firstUnit, lastUnit, FlowchartOutcome::Unsupported);
        if (widthAssignmentCount == widthAssignments.size())
            return Error(FlowchartIssue::StatementCapacity, firstUnit, lastUnit, FlowchartOutcome::Capacity);
        widthAssignments[widthAssignmentCount++] = {node, name, {firstUnit, lastUnit}};
        return true;
    }
    bool PlainTextUnit(std::size_t& at, std::size_t end, std::wstring& value, bool classMember = false, bool quoted = false)
    {
        const auto start         = at;
        auto c                   = Text()[at];
        const auto remaining     = Text().substr(at, end - at);
        const auto entityEnd     = c == L'&' ? remaining.find(L';') : std::wstring_view::npos;
        const bool encodedEntity = c == L'&' && entityEnd != std::wstring_view::npos &&
                                   remaining.substr(1u, entityEnd - 1u).find_first_of(L" \t\r\n|[]{}()") == std::wstring_view::npos;
        const bool html =
            c == L'<' && (model->family != NativeDiagramFamily::Flowchart ||
                          (remaining.size() > 1u && (Letter(remaining[1u]) || remaining[1u] == L'/' || remaining[1u] == L'!' || remaining[1u] == L'?') &&
                           remaining.find(L'>') != std::wstring_view::npos));
        const bool icon = remaining.starts_with(L"fa:fa-") || remaining.starts_with(L"fab:fa-") || remaining.starts_with(L"fas:fa-") ||
                          remaining.starts_with(L"far:fa-") || remaining.starts_with(L"fal:fa-") || remaining.starts_with(L"fad:fa-") ||
                          remaining.starts_with(L"fat:fa-") || remaining.starts_with(L"fass:fa-");
        if (html || (c == L'>' && model->family != NativeDiagramFamily::Flowchart) || (c == L'&' && model->family != NativeDiagramFamily::Flowchart) ||
            c == L'`' || (c == L'#' && model->family != NativeDiagramFamily::Flowchart) || (classMember && c == L'~') || remaining.starts_with(L"$$") || icon ||
            encodedEntity)
            return Error(FlowchartIssue::UnsupportedLabelMarkup, at, at + 1u, FlowchartOutcome::Unsupported);
        if (quoted && c == L'\\')
        {
            const auto escape = at++;
            if (at == end)
                return Error(FlowchartIssue::InvalidEscape, escape, at);
            c = Text()[at];
            if (c == L'n')
                c = L'\n';
            else if (c != L'"' && c != L'\\')
                return Error(FlowchartIssue::InvalidEscape, escape, at + 1u);
        }
        if (c < L' ' && c != L'\n' && c != L'\t')
            return Error(FlowchartIssue::UnexpectedToken, at, at + 1u);
        if (value.size() == MaximumLabelUnits)
            return Error(FlowchartIssue::LabelCapacity, start, at + 1u, FlowchartOutcome::Capacity);
        value.push_back(c);
        ++at;
        return true;
    }
    bool PlainText(std::size_t& at, std::size_t end, std::wstring& value, bool classMember = false, bool quoted = false)
    {
        while (at < end)
            if (! PlainTextUnit(at, end, value, classMember, quoted))
                return false;
        return true;
    }
    bool StateDescription(std::size_t node, std::wstring_view description, std::size_t firstUnit, std::size_t end)
    {
        if (description.empty())
            return true;
        if (model->nodes[node].shape == FlowchartShape::Diamond || model->nodes[node].shape == FlowchartShape::Bar)
            return Error(FlowchartIssue::UnsupportedStatement, firstUnit, end, FlowchartOutcome::Unsupported);
        auto& label = model->nodes[node].label;
        if (stateDescriptions[node])
        {
            if (label.size() == MaximumLabelUnits || description.size() > MaximumLabelUnits - label.size() - 1u)
                return Error(FlowchartIssue::LabelCapacity, firstUnit, end, FlowchartOutcome::Capacity);
            label.push_back(L'\n');
            label.append(description);
        }
        else
        {
            // The first state description replaces the implicit ID label;
            // later descriptions append even when the first equals that ID.
            label.assign(description);
            stateDescriptions[node] = true;
        }
        return true;
    }
    bool ClassAnnotation(std::size_t node, std::size_t start, std::size_t finish)
    {
        const auto marker = Text().substr(start, finish - start);
        if (marker.size() < 5u || marker.size() > 36u || ! marker.starts_with(L"<<") || ! marker.ends_with(L">>") || classAnnotations[node])
            return Error(FlowchartIssue::UnsupportedStatement, start, finish, FlowchartOutcome::Unsupported);
        for (const auto c : marker.substr(2u, marker.size() - 4u))
            if (! Letter(c))
                return Error(FlowchartIssue::UnsupportedStatement, start, finish, FlowchartOutcome::Unsupported);
        auto& label             = model->nodes[node].label;
        const auto renderedSize = marker.size() - 2u;
        if (renderedSize + 1u > MaximumLabelUnits - label.size())
            return Error(FlowchartIssue::LabelCapacity, start, finish, FlowchartOutcome::Capacity);
        std::wstring annotated(0u, L' ');
        annotated.reserve(renderedSize + 1u + label.size());
        annotated.push_back(L'«');
        annotated.append(marker.substr(2u, marker.size() - 4u));
        annotated.push_back(L'»');
        annotated.push_back(L'\n');
        annotated.append(label);
        label.swap(annotated);
        for (std::size_t index = 0u; index < model->nodes[node].compartmentCount; ++index)
            model->nodes[node].compartmentStarts[index] += renderedSize + 1u;
        classAnnotations[node] = true;
        return true;
    }
    bool ClassMember(std::size_t nodeIndex, std::size_t at, std::size_t end)
    {
        if (at == end)
            return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
        auto& node          = model->nodes[nodeIndex];
        const bool method   = Text().substr(at, end - at).find(L'(') != std::wstring_view::npos;
        const bool boundary = ! node.compartmentCount || method != node.lastCompartmentMethod;
        if (boundary && node.compartmentCount == node.compartmentStarts.size())
            return Error(FlowchartIssue::LabelCapacity, at, end, FlowchartOutcome::Capacity);
        if (node.label.size() == MaximumLabelUnits)
            return Error(FlowchartIssue::LabelCapacity, at, end, FlowchartOutcome::Capacity);
        node.label.push_back(L'\n');
        if (boundary)
            node.compartmentStarts[node.compartmentCount++] = node.label.size();
        node.lastCompartmentMethod = method;
        bool generic{};
        std::size_t genericStart{};
        while (at < end)
        {
            if (Text()[at] == L'~')
            {
                if (generic && at == genericStart)
                    return Error(FlowchartIssue::UnsupportedLabelMarkup, at, at + 1u, FlowchartOutcome::Unsupported);
                if (node.label.size() == MaximumLabelUnits)
                    return Error(FlowchartIssue::LabelCapacity, at, at + 1u, FlowchartOutcome::Capacity);
                node.label.push_back(generic ? L'>' : L'<');
                generic      = ! generic;
                genericStart = ++at;
            }
            else if (! PlainTextUnit(at, end, node.label, true))
                return false;
        }
        if (generic)
            return Error(FlowchartIssue::UnsupportedLabelMarkup, genericStart - 1u, end, FlowchartOutcome::Unsupported);
        return true;
    }
    bool Cardinality(std::size_t& at, std::size_t end, std::wstring& value)
    {
        if (at == end || Text()[at] != L'"')
            return true;
        const auto start = at++;
        while (at < end && Text()[at] != L'"')
        {
            const auto c = Text()[at];
            if (! (c >= L'0' && c <= L'9') && c != L'*' && c != L'.' && c != L'+' && c != L'-' && c != L'?' && c != L' ')
                return Error(FlowchartIssue::UnsupportedLabelMarkup, at, at + 1u, FlowchartOutcome::Unsupported);
            if (value.size() == 32u)
                return Error(FlowchartIssue::LabelCapacity, start, at + 1u, FlowchartOutcome::Capacity);
            value.push_back(c);
            ++at;
        }
        if (at == end || value.empty())
            return Error(FlowchartIssue::MissingLabelClose, start, at);
        ++at;
        Skip(at, end);
        return true;
    }
    bool CloseGroup(std::size_t at, std::size_t end)
    {
        if (! groupDepth)
            return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
        const auto groupIndex = groupStack[groupDepth - 1u];
        bool hasNode{};
        for (const auto& node : model->nodes)
            hasNode = hasNode || (node.groupMask & static_cast<std::uint16_t>(1u << groupIndex));
        if (! hasNode)
            return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
        model->groups[groupIndex].source.last = end;
        --groupDepth;
        return true;
    }
    bool AddStateNote(std::size_t target, bool left, std::size_t start, std::size_t end, std::wstring_view text)
    {
        if (text.empty())
            return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
        if (model->nodes.size() == MaximumNodes)
            return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
        if (model->edges.size() == MaximumEdges)
            return Error(FlowchartIssue::EdgeCapacity, start, end, FlowchartOutcome::Capacity);
        FlowchartNode note;
        note.key.assign(L"@note");
        note.key.append(std::to_wstring(model->nodes.size()));
        note.identifier  = {start, start + 4u};
        note.declaration = {start, end};
        note.shape       = FlowchartShape::Note;
        note.noteTarget  = target;
        note.noteLeft    = left;
        note.groupMask   = model->nodes[target].groupMask;
        note.label.assign(text);
        const auto noteIndex = model->nodes.size();
        model->nodes.push_back(note);
        FlowchartEdge edge;
        edge.from     = target;
        edge.to       = noteIndex;
        edge.source   = {start, end};
        edge.relation = FlowchartRelation::Note;
        edge.style    = FlowchartLineStyle::Dotted;
        model->edges.push_back(edge);
        return true;
    }
    bool NoteLine(std::size_t at, std::size_t end)
    {
        if (noteBlockHasLine)
        {
            if (noteBlockText.size() == MaximumLabelUnits)
                return Error(FlowchartIssue::LabelCapacity, at, end, FlowchartOutcome::Capacity);
            noteBlockText.push_back(L'\n');
        }
        noteBlockHasLine = true;
        return PlainText(at, end, noteBlockText);
    }
    bool OpenGroup(std::wstring_view key, std::wstring_view title, std::size_t keyStart, std::size_t start, std::size_t end)
    {
        if (groupDepth == groupStack.size() || model->groups.size() == 16u)
            return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
        for (const auto& group : model->groups)
            if (group.key == key)
                return Error(FlowchartIssue::UnsupportedStatement, keyStart, keyStart + key.size(), FlowchartOutcome::Unsupported);
        for (const auto& node : model->nodes)
            if (node.key == key)
                return Error(FlowchartIssue::UnsupportedStatement, keyStart, keyStart + key.size(), FlowchartOutcome::Unsupported);
        FlowchartGroup group;
        group.key.assign(key);
        group.title.assign(title);
        group.source.first = start;
        for (std::size_t depthIndex = 0u; depthIndex < groupDepth; ++depthIndex)
            group.parentMask |= static_cast<std::uint16_t>(1u << groupStack[depthIndex]);
        groupStack[groupDepth++] = model->groups.size();
        model->groups.push_back(group);
        return true;
    }
    bool DescriptionLine(std::size_t start, std::size_t end)
    {
        auto& value       = model->accessibleDescription;
        const auto length = end - start;
        if (length + (descriptionHasLine ? 1u : 0u) > MaximumLabelUnits - value.size())
            return Error(FlowchartIssue::LabelCapacity, start, end, FlowchartOutcome::Capacity);
        for (std::size_t position = start; position < end; ++position)
            if (Text()[position] < L' ' && Text()[position] != L'\t')
                return Error(FlowchartIssue::UnsupportedStatement, position, position + 1u, FlowchartOutcome::Unsupported);
        if (descriptionHasLine)
            value.push_back(L'\n');
        value.append(Text().substr(start, length));
        descriptionHasLine = true;
        return true;
    }
    bool Label(std::size_t& at, std::size_t end, wchar_t close, std::wstring& value, FlowchartLabelStyles* styles = nullptr, bool implicitClose = false)
    {
        struct OpenStyle
        {
            std::wstring_view name;
            std::size_t first{};
            unsigned flags{};
        };
        std::array<OpenStyle, 8u> open{};
        std::size_t openCount{};
        Skip(at, end);
        const auto start  = at;
        const bool quoted = at < end && Text()[at] == L'"';
        if (quoted)
            ++at;
        while (at < end)
        {
            auto c = Text()[at];
            if ((quoted && c == L'"') || (! quoted && c == close))
            {
                if (openCount)
                    return Error(FlowchartIssue::UnsupportedLabelMarkup, start, at, FlowchartOutcome::Unsupported);
                if (quoted)
                {
                    ++at;
                    Skip(at, end);
                }
                else
                    TrimLabel(value, styles);
                if (at == end || Text()[at] != close)
                    return Error(FlowchartIssue::MissingLabelClose, start, at);
                ++at;
                return true;
            }
            if (model->family == NativeDiagramFamily::Flowchart && c == L'<')
            {
                const auto rest   = Text().substr(at, end - at);
                const auto length = rest.starts_with(L"<br>") ? 4u : rest.starts_with(L"<br/>") ? 5u : rest.starts_with(L"<br />") ? 6u : 0u;
                if (length)
                {
                    if (value.size() == MaximumLabelUnits)
                        return Error(FlowchartIssue::LabelCapacity, at, at + length, FlowchartOutcome::Capacity);
                    value.push_back(L'\n');
                    at += length;
                    continue;
                }
                if (styles)
                {
                    const auto finish = rest.find(L'>');
                    if (finish != std::wstring_view::npos)
                    {
                        auto tag           = rest.substr(1u, finish - 1u);
                        const bool closing = ! tag.empty() && tag.front() == L'/';
                        if (closing)
                            tag.remove_prefix(1u);
                        const unsigned flags = tag == L"b" || tag == L"strong" ? LabelBold
                                               : tag == L"i" || tag == L"em"   ? LabelItalic
                                               : tag == L"u"                   ? LabelUnderline
                                               : tag == L"s"                   ? LabelStrike
                                                                               : 0u;
                        if (flags || tag == L"span")
                        {
                            if (closing)
                            {
                                if (! openCount || open[openCount - 1u].name != tag)
                                    return Error(FlowchartIssue::UnsupportedLabelMarkup, at, at + finish + 1u, FlowchartOutcome::Unsupported);
                                const auto style = open[--openCount];
                                if (style.flags && style.first < value.size())
                                {
                                    if (styles->count == styles->spans.size())
                                        return Error(FlowchartIssue::LabelCapacity, at, at + finish + 1u, FlowchartOutcome::Capacity);
                                    styles->spans[styles->count++] = {style.first, value.size(), style.flags};
                                }
                            }
                            else
                            {
                                if (openCount == open.size())
                                    return Error(FlowchartIssue::LabelCapacity, at, at + finish + 1u, FlowchartOutcome::Capacity);
                                open[openCount++] = {tag, value.size(), flags};
                            }
                            at += finish + 1u;
                            continue;
                        }
                    }
                }
            }
            if (model->family == NativeDiagramFamily::Flowchart && c == L'#')
            {
                const auto startReference = at;
                auto finish               = at + 1u;
                while (finish < end && finish - at < 33u && (Letter(Text()[finish]) || (Text()[finish] >= L'0' && Text()[finish] <= L'9')))
                    ++finish;
                if (finish == at + 1u || finish == end || Text()[finish] != L';')
                {
                    if (value.size() == MaximumLabelUnits)
                        return Error(FlowchartIssue::LabelCapacity, at, at + 1u, FlowchartOutcome::Capacity);
                    value.push_back(L'#');
                    ++at;
                    continue;
                }
                std::array<wchar_t, 35u> spelling{};
                spelling[0u]        = L'&';
                const bool numeric  = at + 1u < finish && Text()[at + 1u] >= L'0' && Text()[at + 1u] <= L'9';
                const auto copyFrom = at + (numeric ? 0u : 1u);
                const auto length   = finish + 1u - copyFrom;
                std::copy_n(Text().data() + copyFrom, length, spelling.data() + 1u);
                MarkdownLexeme decoded;
                if (! DecodeMarkdownCharacterReference(std::wstring_view(spelling.data(), length + 1u), 0u, decoded) || decoded.source.last != length + 1u)
                    return Error(FlowchartIssue::UnsupportedLabelMarkup, startReference, finish + 1u, FlowchartOutcome::Unsupported);
                for (std::size_t i = 0u; i < decoded.valueLength; ++i)
                    if ((decoded.value[i] < L' ' && decoded.value[i] != L'\n' && decoded.value[i] != L'\t') ||
                        (decoded.value[i] >= 0x7f && decoded.value[i] <= 0x9f))
                        return Error(FlowchartIssue::UnsupportedLabelMarkup, startReference, finish + 1u, FlowchartOutcome::Unsupported);
                if (decoded.valueLength > MaximumLabelUnits - value.size())
                    return Error(FlowchartIssue::LabelCapacity, startReference, finish + 1u, FlowchartOutcome::Capacity);
                value.append(decoded.value.data(), decoded.valueLength);
                at = finish + 1u;
                continue;
            }
            if (! quoted && (c == L'[' || c == L']' || c == L'(' || c == L')' || c == L'{' || c == L'}' || c == L';' || c == L'"'))
                return Error(FlowchartIssue::UnsupportedLabelMarkup, at, at + 1u, FlowchartOutcome::Unsupported);
            if (! PlainTextUnit(at, end, value, false, quoted))
                return false;
        }
        if (implicitClose && ! quoted && ! openCount)
        {
            TrimLabel(value, styles);
            return true;
        }
        return Error(openCount ? FlowchartIssue::UnsupportedLabelMarkup : FlowchartIssue::MissingLabelClose,
                     start,
                     end,
                     openCount ? FlowchartOutcome::Unsupported : FlowchartOutcome::Malformed);
    }
    bool Node(std::size_t& at, std::size_t end, std::size_t& index, bool target = false)
    {
        Skip(at, end);
        const auto start    = at;
        const bool terminal = model->family == NativeDiagramFamily::State && Text().substr(at, 3u) == L"[*]";
        if (! terminal && (at == end || ! Letter(Text()[at])))
            return Error(FlowchartIssue::InvalidIdentifier, at, std::min(at + 1u, end));
        at += terminal ? 3u : 1u;
        while (! terminal && at < end && IdUnit(Text()[at]))
            ++at;
        const auto idEnd = at;
        const auto id    = Text().substr(start, idEnd - start);
        for (const auto& group : model->groups)
            if (group.key == id)
                return Error(FlowchartIssue::UnsupportedStatement, start, idEnd, FlowchartOutcome::Unsupported);
        if (id.size() > MaximumIdentifierUnits)
            return Error(FlowchartIssue::IdentifierCapacity, start, idEnd, FlowchartOutcome::Capacity);
        for (const auto reserved : {L"end",
                                    L"subgraph",
                                    L"direction",
                                    L"style",
                                    L"class",
                                    L"classDef",
                                    L"click",
                                    L"linkStyle",
                                    L"note",
                                    L"accTitle",
                                    L"accDescr",
                                    L"title",
                                    L"cssClass"})
            if (id == reserved)
                return Error(FlowchartIssue::UnsupportedStatement, start, idEnd, FlowchartOutcome::Unsupported);
        FlowchartNode candidate;
        candidate.identifier = {start, idEnd};
        candidate.key        = terminal ? (target ? L"@end" : L"@start") : std::wstring(id);
        if (terminal && groupDepth)
        {
            candidate.key.push_back(L'#');
            for (std::size_t depthIndex = 0u; depthIndex < groupDepth; ++depthIndex)
                candidate.key.push_back(static_cast<wchar_t>(L'A' + groupStack[depthIndex]));
        }
        if (model->family == NativeDiagramFamily::State)
            candidate.shape = ! terminal ? FlowchartShape::Rounded : target ? FlowchartShape::StateFinal : FlowchartShape::StateInitial;
        if (terminal)
            candidate.label = target ? L"◉" : L"●";
        Skip(at, end);
        bool explicitLabel = false;
        if (model->family != NativeDiagramFamily::Flowchart && ! terminal && at < end && (Text()[at] == L'[' || Text()[at] == L'(' || Text()[at] == L'{'))
            return Error(FlowchartIssue::UnsupportedShape, at, at + 1u, FlowchartOutcome::Unsupported);
        if (model->family == NativeDiagramFamily::Flowchart && at < end && Text()[at] == L'>')
        {
            ++at;
            candidate.shape = FlowchartShape::Asymmetric;
            if (! Label(at, end, L']', candidate.label, &candidate.styles))
                return false;
            explicitLabel = true;
        }
        else if (at < end && (Text()[at] == L'[' || Text()[at] == L'(' || Text()[at] == L'{'))
        {
            const auto open     = Text()[at++];
            const bool stadium  = model->family == NativeDiagramFamily::Flowchart && open == L'(' && at < end && Text()[at] == L'[';
            const bool cylinder = model->family == NativeDiagramFamily::Flowchart && open == L'[' && at < end && Text()[at] == L'(';
            const bool ellipse  = model->family == NativeDiagramFamily::Flowchart && open == L'(' && at < end && Text()[at] == L'-';
            const bool polygon  = model->family == NativeDiagramFamily::Flowchart && open == L'[' && at < end && (Text()[at] == L'/' || Text()[at] == L'\\');
            auto close          = stadium ? L']' : cylinder ? L')' : ellipse ? L'-' : (open == L'[' ? L']' : (open == L'(' ? L')' : L'}'));
            candidate.shape     = stadium ? FlowchartShape::Stadium
                                          : (open == L'[' ? FlowchartShape::Rectangle : (open == L'(' ? FlowchartShape::Rounded : FlowchartShape::Diamond));
            if (stadium || cylinder || ellipse)
                ++at;
            if (ellipse)
                candidate.shape = FlowchartShape::Ellipse;
            if (polygon)
            {
                const auto left    = Text()[at++];
                const auto bracket = Text().find(L']', at);
                if (bracket == std::wstring_view::npos || bracket >= end || bracket == at || (Text()[bracket - 1u] != L'/' && Text()[bracket - 1u] != L'\\'))
                    return Error(FlowchartIssue::UnsupportedShape, start, end, FlowchartOutcome::Unsupported);
                close           = Text()[bracket - 1u];
                candidate.shape = left == L'/' ? (close == L'/' ? FlowchartShape::Parallelogram : FlowchartShape::Trapezoid)
                                               : (close == L'\\' ? FlowchartShape::ReverseParallelogram : FlowchartShape::ReverseTrapezoid);
            }
            const bool circle     = ! stadium && open == L'(' && at < end && Text()[at] == L'(';
            const bool hexagon    = open == L'{' && at < end && Text()[at] == L'{';
            const bool subroutine = open == L'[' && at < end && Text()[at] == L'[';
            if (circle)
            {
                ++at;
                candidate.shape = FlowchartShape::Circle;
                if (at < end && Text()[at] == L'(')
                {
                    ++at;
                    candidate.shape = FlowchartShape::DoubleCircle;
                }
            }
            if (cylinder)
                candidate.shape = FlowchartShape::Cylinder;
            if (hexagon)
            {
                ++at;
                candidate.shape = FlowchartShape::Hexagon;
            }
            if (subroutine)
            {
                ++at;
                candidate.shape = FlowchartShape::Subroutine;
            }
            // Other Mermaid shape openers must not turn into ordinary text.
            if (at < end && (Text()[at] == L'[' || Text()[at] == L'(' || Text()[at] == L'{' || Text()[at] == L'/' || Text()[at] == L'\\'))
                return Error(FlowchartIssue::UnsupportedShape, at - 1u, at + 1u, FlowchartOutcome::Unsupported);
            if (! circle && ! stadium && at < end && ((open == L'(' && Text()[at] == L'-') || (open == L'[' && Text()[at] == L'|')))
                return Error(FlowchartIssue::UnsupportedShape, at - 1u, at + 1u, FlowchartOutcome::Unsupported);
            if (! Label(at, end, close, candidate.label, &candidate.styles))
                return false;
            if (circle && (at == end || Text()[at++] != L')'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (candidate.shape == FlowchartShape::DoubleCircle && (at == end || Text()[at++] != L')'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (cylinder && (at == end || Text()[at++] != L']'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (polygon && (at == end || Text()[at++] != L']'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (ellipse && (at == end || Text()[at++] != L')'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (stadium && (at == end || Text()[at++] != L')'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (hexagon && (at == end || Text()[at++] != L'}'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            if (subroutine && (at == end || Text()[at++] != L']'))
                return Error(FlowchartIssue::MissingLabelClose, start, at);
            explicitLabel = true;
        }
        else if (at < end && Text()[at] == L'@')
            return Error(FlowchartIssue::UnsupportedShape, at, at + 1u, FlowchartOutcome::Unsupported);
        candidate.declaration = {start, at};
        index                 = 0u;
        while (index < model->nodes.size())
        {
            if (model->nodes[index].key == candidate.key)
                break;
            ++index;
        }
        if (index == model->nodes.size())
        {
            if (index == MaximumNodes)
                return Error(FlowchartIssue::NodeCapacity, start, at, FlowchartOutcome::Capacity);
            if (! explicitLabel && ! terminal)
                candidate.label.assign(id);
            model->nodes.push_back(candidate);
        }
        else if (explicitLabel)
        {
            // A bare edge endpoint never resets a prior declaration's label.
            auto& node       = model->nodes[index];
            node.label       = candidate.label;
            node.styles      = candidate.styles;
            node.shape       = candidate.shape;
            node.declaration = candidate.declaration;
        }
        std::uint16_t activeGroups{};
        for (std::size_t depthIndex = 0u; depthIndex < groupDepth; ++depthIndex)
            activeGroups |= static_cast<std::uint16_t>(1u << groupStack[depthIndex]);
        auto& membership = model->nodes[index].groupMask;
        if (activeGroups && membership && (activeGroups & membership) != activeGroups && (activeGroups & membership) != membership)
            return Error(FlowchartIssue::UnsupportedStatement, start, idEnd, FlowchartOutcome::Unsupported);
        membership |= activeGroups;
        if (Text().substr(at, 3u) == L":::")
        {
            const auto declarationStart = at;
            if (model->family != NativeDiagramFamily::Flowchart)
                return Error(FlowchartIssue::UnsupportedStatement, declarationStart, end, FlowchartOutcome::Unsupported);
            at += 3u;
            while (true)
            {
                const auto nameStart = at;
                while (at < end && IdUnit(Text()[at]))
                    ++at;
                if (! AssignWidthClass(index, Text().substr(nameStart, at - nameStart), declarationStart, at))
                    return false;
                if (at == end || Text()[at] != L',')
                    break;
                ++at;
            }
        }
        return true;
    }
    bool NodeGroup(std::size_t& at, std::size_t end, std::vector<std::size_t>& group, bool target = false)
    {
        while (true)
        {
            Skip(at, end);
            if (at < end && Text()[at] == L'&')
                return Error(FlowchartIssue::UnexpectedToken, at, at + 1u);
            std::size_t node{};
            if (! Node(at, end, node, target))
                return false;
            group.push_back(node);
            Skip(at, end);
            if (at == end || Text()[at] != L'&')
                return true;
            const auto separator = at++;
            Skip(at, end);
            if (at == end || ! Letter(Text()[at]))
                return Error(FlowchartIssue::UnexpectedToken, separator, at);
        }
    }
    bool ErEntity(std::size_t& at, std::size_t end, std::size_t& entity)
    {
        Skip(at, end);
        const auto start = at;
        if (at == end || ! Letter(Text()[at]))
            return Error(FlowchartIssue::InvalidIdentifier, at, end);
        while (at < end && (IdUnit(Text()[at]) || Text()[at] == L'-'))
            ++at;
        const auto id = Text().substr(start, at - start);
        if (id.size() > MaximumIdentifierUnits)
            return Error(FlowchartIssue::IdentifierCapacity, start, at, FlowchartOutcome::Capacity);
        for (entity = 0u; entity < model->nodes.size(); ++entity)
            if (model->nodes[entity].key == id)
                return true;
        if (model->nodes.size() == MaximumNodes)
            return Error(FlowchartIssue::NodeCapacity, start, at, FlowchartOutcome::Capacity);
        FlowchartNode node;
        node.identifier = node.declaration = {start, at};
        node.key.assign(id);
        node.label.assign(id);
        model->nodes.push_back(node);
        return true;
    }
    bool ErEnd(std::size_t& at, std::size_t end, ErMultiplicity& result, std::wstring& label)
    {
        if (end - at < 2u)
            return Error(FlowchartIssue::UnsupportedEdge, at, end, FlowchartOutcome::Unsupported);
        const auto token = Text().substr(at, 2u);
        if (token == L"||")
        {
            result = ErMultiplicity::One;
            label.assign(L"1");
        }
        else if (token == L"o|" || token == L"|o")
        {
            result = ErMultiplicity::ZeroOrOne;
            label.assign(L"0..1");
        }
        else if (token == L"}|" || token == L"|{")
        {
            result = ErMultiplicity::OneOrMany;
            label.assign(L"1..*");
        }
        else if (token == L"}o" || token == L"o{")
        {
            result = ErMultiplicity::ZeroOrMany;
            label.assign(L"0..*");
        }
        else
            return Error(FlowchartIssue::UnsupportedEdge, at, at + 2u, FlowchartOutcome::Unsupported);
        at += 2u;
        return true;
    }
    bool AddTimelineLabel(TimelineItem item, std::size_t at, std::size_t end)
    {
        const auto firstUnit = at;
        Skip(at, end);
        while (end > at && Space(Text()[end - 1u]))
            --end;
        if (at == end)
            return Error(FlowchartIssue::UnexpectedToken, firstUnit - 1u, end);
        if ((item == TimelineItem::Section && ++timelineSections > MaximumTimelineSections) ||
            (item == TimelineItem::Period && ++timelinePeriods > MaximumTimelinePeriods) ||
            (item == TimelineItem::Event && ++timelineEvents > MaximumTimelineEvents))
            return Error(FlowchartIssue::NodeCapacity, at, end, FlowchartOutcome::Capacity);

        auto& node        = model->nodes.emplace_back();
        node.timelineItem = item;
        node.identifier = node.declaration = {at, end};
        while (at < end)
        {
            if (Text().substr(at, end - at).starts_with(L"<br>"))
            {
                if (node.label.size() == MaximumLabelUnits)
                    return Error(FlowchartIssue::LabelCapacity, at, at + 4u, FlowchartOutcome::Capacity);
                node.label.push_back(L'\n');
                at += 4u;
            }
            else if (! PlainTextUnit(at, end, node.label))
                return false;
        }
        if (node.label.find_first_not_of(L" \t\n") == std::wstring::npos)
            return Error(FlowchartIssue::UnexpectedToken, firstUnit, end);
        return true;
    }
    bool TimelineStatement(std::size_t at, std::size_t end)
    {
        const auto line     = Text().substr(at, end - at);
        const auto previous = model->nodes.empty() ? TimelineItem::None : model->nodes.back().timelineItem;
        if (line.starts_with(L"title ") || line.starts_with(L"section "))
        {
            const bool title = line.starts_with(L"title ");
            if ((title && previous != TimelineItem::None) || previous == TimelineItem::Section)
                return Error(FlowchartIssue::UnexpectedToken, at, end);
            return AddTimelineLabel(title ? TimelineItem::Title : TimelineItem::Section, at + (title ? 6u : 8u), end);
        }
        const auto colon = line.find(L':');
        if (colon == std::wstring_view::npos)
            return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
        if (! colon && previous != TimelineItem::Event)
            return Error(FlowchartIssue::UnexpectedToken, at, end);
        if (colon && ! AddTimelineLabel(TimelineItem::Period, at, at + colon))
            return false;
        at += colon;
        while (at < end)
        {
            const auto start = ++at;
            while (at < end && Text()[at] != L':')
                ++at;
            if (! AddTimelineLabel(TimelineItem::Event, start, at))
                return false;
        }
        return true;
    }
    bool Statement(std::size_t end)
    {
        auto at = first;
        Skip(at, end);
        while (end > at && Space(Text()[end - 1u]))
            --end;
        if (at == end && noteBlock)
            return NoteLine(at, end);
        if (at == end && descriptionBlock)
            return DescriptionLine(at, end);
        if (at == end)
            return true;
        if (++statements > MaximumStatements)
            return Error(FlowchartIssue::StatementCapacity, at, end, FlowchartOutcome::Capacity);
        if (! header)
        {
            const auto line = Text().substr(at, end - at);
            if (line == L"timeline")
            {
                model->family    = NativeDiagramFamily::Timeline;
                model->direction = FlowchartDirection::LeftRight;
                header           = true;
                return true;
            }
            if (line == L"pie" || line.starts_with(L"pie "))
            {
                model->family    = NativeDiagramFamily::Pie;
                model->direction = FlowchartDirection::TopBottom;
                at += 3u;
                Skip(at, end);
                if (Text().substr(at, 8u) == L"showData" && (at + 8u == end || Space(Text()[at + 8u])))
                {
                    model->pieShowData = true;
                    at += 8u;
                    Skip(at, end);
                }
                if (at < end)
                {
                    if (Text().substr(at, 6u) != L"title ")
                        return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                    at += 6u;
                    Skip(at, end);
                    if (at == end)
                        return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                    if (! PlainText(at, end, model->pieTitle))
                        return false;
                    pieTitleSeen = true;
                }
                header = true;
                return true;
            }
            if (line == L"stateDiagram-v2" || line == L"stateDiagram" || line == L"classDiagram" || line == L"sequenceDiagram" || line == L"erDiagram" ||
                line == L"gantt" || line == L"mindmap")
            {
                model->family    = line == L"classDiagram"      ? NativeDiagramFamily::Class
                                   : line == L"sequenceDiagram" ? NativeDiagramFamily::Sequence
                                   : line == L"erDiagram"       ? NativeDiagramFamily::EntityRelationship
                                   : line == L"gantt"           ? NativeDiagramFamily::Gantt
                                   : line == L"mindmap"         ? NativeDiagramFamily::Mindmap
                                                                : NativeDiagramFamily::State;
                model->direction = FlowchartDirection::TopBottom;
                header           = true;
                return true;
            }
            const auto start = at;
            while (at < end && Letter(Text()[at]))
                ++at;
            const auto word = Text().substr(start, at - start);
            if (word != L"flowchart" && word != L"graph")
                return Error(FlowchartIssue::UnsupportedFamily, start, at, FlowchartOutcome::Unsupported);
            if (at < end && ! Space(Text()[at]))
                return Error(FlowchartIssue::InvalidDirection, at, end);
            Skip(at, end);
            const auto direction = Text().substr(at, end - at);
            if (direction.empty() || direction == L"TB" || direction == L"TD")
                model->direction = FlowchartDirection::TopBottom;
            else if (direction == L"BT")
                model->direction = FlowchartDirection::BottomTop;
            else if (direction == L"LR")
                model->direction = FlowchartDirection::LeftRight;
            else if (direction == L"RL")
                model->direction = FlowchartDirection::RightLeft;
            else
                return Error(FlowchartIssue::InvalidDirection, at, end);
            header = true;
            return true;
        }
        if (descriptionBlock)
        {
            if (Text().substr(at, end - at) == L"}")
            {
                descriptionBlock = false;
                return true;
            }
            return DescriptionLine(at, end);
        }
        const auto statement = Text().substr(at, end - at);
        if (noteBlock)
        {
            if (statement != L"end note")
                return NoteLine(at, end);
            noteBlock = false;
            return AddStateNote(noteBlockTarget, noteBlockLeft, noteBlockStart, end, noteBlockText);
        }
        if (model->family == NativeDiagramFamily::Flowchart && statement == L"end")
            return CloseGroup(at, end);
        if (model->family == NativeDiagramFamily::State && statement == L"}")
            return CloseGroup(at, end);
        if (model->family == NativeDiagramFamily::Class && ! classBlock && statement == L"}")
            return CloseGroup(at, end);
        if (model->family == NativeDiagramFamily::Flowchart && statement.starts_with(L"subgraph") && statement.size() > 8u && Space(statement[8u]))
        {
            if (groupDepth == groupStack.size() || model->groups.size() == 16u)
                return Error(FlowchartIssue::NodeCapacity, at, end, FlowchartOutcome::Capacity);
            const auto groupStart = at;
            at += 8u;
            Skip(at, end);
            const auto keyStart = at;
            if (at == end || ! Letter(Text()[at]))
                return Error(FlowchartIssue::InvalidIdentifier, at, end);
            while (at < end && (Letter(Text()[at]) || (Text()[at] >= L'0' && Text()[at] <= L'9') || Text()[at] == L'_'))
                ++at;
            if (at - keyStart > MaximumIdentifierUnits)
                return Error(FlowchartIssue::IdentifierCapacity, keyStart, at, FlowchartOutcome::Capacity);
            const auto key = Text().substr(keyStart, at - keyStart);
            std::wstring title(0u, L' ');
            Skip(at, end);
            if (at < end && Text()[at] == L'[')
            {
                ++at;
                if (! Label(at, end, L']', title))
                    return false;
                Skip(at, end);
            }
            else
                title.assign(key);
            if (at != end || title.empty())
                return Error(FlowchartIssue::UnsupportedStatement, groupStart, end, FlowchartOutcome::Unsupported);
            return OpenGroup(key, title, keyStart, groupStart, end);
        }
        if (! classBlock && ! erBlock && (statement == L"accDescr {" || statement == L"accDescr{"))
        {
            if (descriptionSeen)
                return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
            descriptionSeen       = true;
            descriptionBlock      = true;
            descriptionBlockStart = at;
            return true;
        }
        for (const auto& [prefix, title] : {std::pair{std::wstring_view(L"accTitle:"), true}, std::pair{std::wstring_view(L"accDescr:"), false}})
            if (! classBlock && ! erBlock && statement.starts_with(prefix))
            {
                auto& seen = title ? titleSeen : descriptionSeen;
                if (seen)
                    return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                auto valueStart = at + prefix.size();
                Skip(valueStart, end);
                if (valueStart == end)
                    return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                if (end - valueStart > MaximumLabelUnits)
                    return Error(FlowchartIssue::LabelCapacity, valueStart, end, FlowchartOutcome::Capacity);
                auto& value = title ? model->accessibleTitle : model->accessibleDescription;
                for (auto position = valueStart; position < end; ++position)
                    if (Text()[position] < L' ' && Text()[position] != L'\t')
                        return Error(FlowchartIssue::UnsupportedStatement, position, position + 1u, FlowchartOutcome::Unsupported);
                value.assign(Text().substr(valueStart, end - valueStart));
                seen = true;
                return true;
            }
        if (model->family == NativeDiagramFamily::Timeline)
            return TimelineStatement(at, end);
        if (model->family == NativeDiagramFamily::Mindmap)
        {
            const auto start = at;
            for (auto pos = first; pos < at; ++pos)
                if (Text()[pos] != L' ')
                    return Error(FlowchartIssue::UnsupportedStatement, first, at, FlowchartOutcome::Unsupported);
            const auto indent = at - first;
            if (! mindHaveRoot)
            {
                mindIndent[0u] = indent;
                mindLevel      = 0u;
                mindHaveRoot   = true;
            }
            else if (indent > mindIndent[mindLevel])
            {
                if (mindLevel == 8u)
                    return Error(FlowchartIssue::NodeCapacity, first, end, FlowchartOutcome::Capacity);
                mindIndent[++mindLevel] = indent;
            }
            else
            {
                while (mindLevel && indent < mindIndent[mindLevel])
                    --mindLevel;
                if (! mindLevel || indent != mindIndent[mindLevel])
                    return Error(FlowchartIssue::UnsupportedStatement, first, end, FlowchartOutcome::Unsupported);
            }
            if (Text().substr(at, 2u) == L"::")
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            FlowchartNode node;
            node.declaration = {start, end};
            node.mindDepth   = static_cast<unsigned>(mindLevel);
            node.mindParent  = mindLevel ? mindStack[mindLevel - 1u] : MarkdownNoNode;
            auto labelFirst = at, labelLast = end;
            auto marker = at;
            while (marker < end && IdUnit(Text()[marker]))
                ++marker;
            if (marker > at && marker < end && (Text()[marker] == L'(' || Text()[marker] == L'['))
            {
                const bool circle = Text().substr(marker, 2u) == L"((";
                const auto close  = circle ? std::wstring_view(L"))") : Text()[marker] == L'(' ? std::wstring_view(L")") : std::wstring_view(L"]");
                if (! Text().substr(at, end - at).ends_with(close))
                    return Error(FlowchartIssue::UnsupportedShape, marker, end, FlowchartOutcome::Unsupported);
                node.shape = circle ? FlowchartShape::Circle : Text()[marker] == L'(' ? FlowchartShape::Rounded : FlowchartShape::Rectangle;
                labelFirst = marker + (circle ? 2u : 1u);
                labelLast  = end - close.size();
            }
            node.identifier = {labelFirst, labelLast};
            auto labelAt    = labelFirst;
            if (labelAt == labelLast)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (! PlainText(labelAt, labelLast, node.label))
                return false;
            if (model->nodes.size() == 128u)
                return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
            const auto nodeIndex = model->nodes.size();
            model->nodes.push_back(node);
            if (mindLevel)
            {
                FlowchartEdge edge;
                edge.from   = node.mindParent;
                edge.to     = nodeIndex;
                edge.source = {start, end};
                model->edges.push_back(edge);
            }
            mindStack[mindLevel] = nodeIndex;
            return true;
        }
        if (model->family == NativeDiagramFamily::Gantt)
        {
            const auto start = at;
            if (statement.starts_with(L"dateFormat "))
            {
                if (ganttDateFormatSeen || statement != L"dateFormat YYYY-MM-DD")
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                ganttDateFormatSeen = true;
                return true;
            }
            if (statement.starts_with(L"title ") || statement.starts_with(L"section "))
            {
                const bool title = statement.starts_with(L"title ");
                if (title && ganttTitleSeen)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                at += title ? 6u : 8u;
                Skip(at, end);
                if (at == end)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                std::wstring value(0u, L' ');
                if (! PlainText(at, end, value))
                    return false;
                if (title)
                {
                    model->ganttTitle.swap(value);
                    ganttTitleSeen = true;
                }
                else
                    ganttSection.swap(value);
                return true;
            }
            const auto colon = Text().find(L':', at);
            if (colon == std::wstring_view::npos || colon >= end)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            auto labelEnd = colon;
            while (labelEnd > at && Space(Text()[labelEnd - 1u]))
                --labelEnd;
            if (labelEnd == at)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            FlowchartNode task;
            task.identifier   = {at, labelEnd};
            task.declaration  = {start, end};
            task.ganttSection = ganttSection;
            if (! PlainText(at, labelEnd, task.label))
                return false;
            at = colon + 1u;
            Skip(at, end);
            const auto startDate = at;
            while (at < end && Text()[at] != L',' && ! Space(Text()[at]))
                ++at;
            task.ganttStartSource = {startDate, at};
            Skip(at, end);
            if (at == end || Text()[at++] != L',')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            const auto endDate = at;
            while (at < end && ! Space(Text()[at]) && Text()[at] != L',')
                ++at;
            task.ganttEndSource = {endDate, at};
            Skip(at, end);
            if (at != end || ! ParseGanttSpan(Text().substr(task.ganttStartSource.first, task.ganttStartSource.last - task.ganttStartSource.first),
                                              Text().substr(task.ganttEndSource.first, task.ganttEndSource.last - task.ganttEndSource.first),
                                              task.ganttStart,
                                              task.ganttEnd))
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (model->nodes.size() == 32u)
                return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
            const auto minimum = ganttHasTask ? std::min(ganttMinimum, task.ganttStart) : task.ganttStart;
            const auto maximum = ganttHasTask ? std::max(ganttMaximum, task.ganttEnd) : task.ganttEnd;
            if (maximum - minimum > 366)
                return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
            ganttMinimum = minimum;
            ganttMaximum = maximum;
            ganttHasTask = true;
            model->nodes.push_back(task);
            return true;
        }
        if (model->family == NativeDiagramFamily::EntityRelationship)
        {
            const auto start = at;
            if (erBlock)
            {
                if (statement == L"}")
                {
                    erBlock = false;
                    return true;
                }
                if (statement.find_first_of(L"{}\";") != std::wstring_view::npos)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                return ClassMember(erBlockNode, at, end);
            }
            std::size_t from{}, to{};
            if (! ErEntity(at, end, from))
                return false;
            Skip(at, end);
            if (at == end)
                return true;
            if (at + 1u == end && Text()[at] == L'{')
            {
                erBlock      = true;
                erBlockNode  = from;
                erBlockStart = start;
                return true;
            }
            FlowchartEdge edge;
            edge.from   = from;
            edge.source = {start, end};
            if (! ErEnd(at, end, edge.erFrom, edge.fromCardinality))
                return false;
            if (Text().substr(at, 2u) == L"--")
                edge.style = FlowchartLineStyle::Solid;
            else if (Text().substr(at, 2u) == L"..")
                edge.style = FlowchartLineStyle::Dotted;
            else
                return Error(FlowchartIssue::UnsupportedEdge, at, end, FlowchartOutcome::Unsupported);
            at += 2u;
            if (! ErEnd(at, end, edge.erTo, edge.toCardinality))
                return false;
            if (! ErEntity(at, end, to))
                return false;
            edge.to = to;
            Skip(at, end);
            if (at == end || Text()[at++] != L':')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            if (at == end)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (! PlainText(at, end, edge.label))
                return false;
            if (model->edges.size() == MaximumEdges)
                return Error(FlowchartIssue::EdgeCapacity, start, end, FlowchartOutcome::Capacity);
            model->edges.push_back(edge);
            return true;
        }
        if (model->family == NativeDiagramFamily::Pie)
        {
            const auto start = at;
            if (statement.starts_with(L"title "))
            {
                if (pieTitleSeen)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                at += 6u;
                Skip(at, end);
                if (at == end)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                if (! PlainText(at, end, model->pieTitle))
                    return false;
                pieTitleSeen = true;
                return true;
            }
            if (Text()[at++] != L'"')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            const auto labelStart = at;
            while (at < end && Text()[at] != L'"')
            {
                if (Text()[at] == L'\\' && at + 1u < end)
                    ++at;
                ++at;
            }
            if (at == end)
                return Error(FlowchartIssue::MissingLabelClose, labelStart, end);
            FlowchartNode slice;
            slice.identifier  = {labelStart, at};
            slice.declaration = {start, end};
            auto labelAt      = labelStart;
            if (! PlainText(labelAt, at, slice.label, false, true))
                return false;
            if (slice.label.empty())
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            for (const auto& existing : model->nodes)
                if (existing.label == slice.label)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            ++at;
            Skip(at, end);
            if (at == end || Text()[at++] != L':')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            const auto valueStart = at;
            double value{};
            unsigned integerDigits{}, fractionalDigits{};
            while (at < end && Text()[at] >= L'0' && Text()[at] <= L'9')
            {
                if (++integerDigits > 15u)
                    return Error(FlowchartIssue::LabelCapacity, valueStart, at + 1u, FlowchartOutcome::Capacity);
                value = value * 10.0 + static_cast<double>(Text()[at++] - L'0');
            }
            if (at < end && Text()[at] == L'.')
            {
                ++at;
                double place = .1;
                while (at < end && Text()[at] >= L'0' && Text()[at] <= L'9')
                {
                    if (++fractionalDigits > 2u)
                        return Error(FlowchartIssue::UnsupportedStatement, valueStart, at + 1u, FlowchartOutcome::Unsupported);
                    value += static_cast<double>(Text()[at++] - L'0') * place;
                    place *= .1;
                }
            }
            if (! integerDigits || (at > valueStart && Text()[at - 1u] == L'.'))
                return Error(FlowchartIssue::UnsupportedStatement, valueStart, end, FlowchartOutcome::Unsupported);
            slice.valueSource = {valueStart, at};
            Skip(at, end);
            if (at != end)
                return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
            if (model->nodes.size() == 16u)
                return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
            slice.pieValue = value;
            pieTotal += value;
            model->nodes.push_back(slice);
            return true;
        }
        if (model->family == NativeDiagramFamily::Sequence)
        {
            const auto start = at;
            if (statement == L"autonumber")
            {
                model->sequenceAutonumber = true;
                return true;
            }
            const bool actor = statement.starts_with(L"actor") && statement.size() > 5u && Space(statement[5u]);
            if (actor || (statement.starts_with(L"participant") && statement.size() > 11u && Space(statement[11u])))
            {
                at += actor ? 6u : 12u;
                std::size_t participant{};
                if (! Node(at, end, participant))
                    return false;
                model->nodes[participant].sequenceActor = actor;
                Skip(at, end);
                if (at == end)
                    return true;
                if (Text().substr(at, 2u) != L"as" || at + 2u == end || ! Space(Text()[at + 2u]))
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                at += 2u;
                Skip(at, end);
                std::wstring label(0u, L' ');
                if (at == end)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                if (! PlainText(at, end, label))
                    return false;
                model->nodes[participant].label.swap(label);
                return true;
            }
            if ((statement.starts_with(L"Note") || statement.starts_with(L"note")) && statement.size() > 4u && Space(statement[4u]))
            {
                at += 4u;
                Skip(at, end);
                SequenceNotePlacement placement{};
                const auto sideStart = at;
                while (at < end && Letter(Text()[at]))
                    ++at;
                const auto side = Text().substr(sideStart, at - sideStart);
                if (at == end || ! Space(Text()[at]))
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                Skip(at, end);
                if (side == L"left" || side == L"right")
                {
                    placement = side == L"left" ? SequenceNotePlacement::Left : SequenceNotePlacement::Right;
                    if (Text().substr(at, 2u) != L"of" || at + 2u == end || ! Space(Text()[at + 2u]))
                        return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                    at += 2u;
                    Skip(at, end);
                }
                else if (side == L"over")
                    placement = SequenceNotePlacement::Over;
                else
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                FlowchartEdge note;
                note.sequenceNote = placement;
                note.source       = {start, end};
                if (! Node(at, end, note.from, true))
                    return false;
                note.to = note.from;
                Skip(at, end);
                if (placement == SequenceNotePlacement::Over && at < end && Text()[at] == L',')
                {
                    ++at;
                    if (! Node(at, end, note.to, true))
                        return false;
                    Skip(at, end);
                }
                if (at == end || Text()[at++] != L':')
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                Skip(at, end);
                if (at == end)
                    return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
                if (model->edges.size() == MaximumEdges)
                    return Error(FlowchartIssue::EdgeCapacity, start, end, FlowchartOutcome::Capacity);
                if (! PlainText(at, end, note.label))
                    return false;
                model->edges.push_back(note);
                return true;
            }
            std::size_t from{}, to{};
            if (! Node(at, end, from))
                return false;
            Skip(at, end);
            const bool dotted    = Text().substr(at, 3u) == L"-->" || Text().substr(at, 3u) == L"--)";
            const bool openArrow = Text().substr(at, 3u) == L"--)" || Text().substr(at, 2u) == L"-)";
            bool arrow           = true;
            if (Text().substr(at, 4u) == L"-->>")
                at += 4u;
            else if (Text().substr(at, 3u) == L"--)")
                at += 3u;
            else if (Text().substr(at, 2u) == L"-)")
                at += 2u;
            else if (Text().substr(at, 3u) == L"->>")
                at += 3u;
            else if (Text().substr(at, 3u) == L"-->")
            {
                at += 3u;
                arrow = false;
            }
            else if (Text().substr(at, 2u) == L"->")
            {
                at += 2u;
                arrow = false;
            }
            else
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (! Node(at, end, to, true))
                return false;
            Skip(at, end);
            if (at == end || Text()[at++] != L':')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            if (at == end)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (model->edges.size() == MaximumEdges)
                return Error(FlowchartIssue::EdgeCapacity, start, end, FlowchartOutcome::Capacity);
            FlowchartEdge message;
            message.from      = from;
            message.to        = to;
            message.source    = {start, end};
            message.arrow     = arrow;
            message.openArrow = openArrow;
            message.relation  = arrow ? FlowchartRelation::Arrow : FlowchartRelation::Line;
            message.style     = dotted ? FlowchartLineStyle::Dotted : FlowchartLineStyle::Solid;
            if (! PlainText(at, end, message.label))
                return false;
            model->edges.push_back(message);
            return true;
        }
        if (classBlock)
        {
            if (Text().substr(at, end - at) == L"}")
            {
                classBlock = false;
                return true;
            }
            if (Text().substr(at, 2u) == L"<<")
                return ClassAnnotation(classBlockNode, at, end);
            const auto memberStart = at;
            if (! Letter(Text()[at]) && Text()[at] != L'+' && Text()[at] != L'-')
                return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
            const auto member = Text().substr(at, end - at);
            if (member.find_first_of(L"{}\";") != std::wstring_view::npos || member.starts_with(L"class ") || member.starts_with(L"direction ") ||
                member.starts_with(L"click ") || member.starts_with(L"style "))
                return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
            return ClassMember(classBlockNode, memberStart, end);
        }
        if (model->family == NativeDiagramFamily::Class && Text().substr(at, 2u) == L"<<")
        {
            const auto start = at;
            const auto close = Text().find(L">>", at + 2u);
            if (close == std::wstring_view::npos || close + 2u >= end || ! Space(Text()[close + 2u]))
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            at = close + 2u;
            Skip(at, end);
            const auto before = model->nodes.size();
            std::size_t node{};
            if (! Node(at, end, node))
                return false;
            Skip(at, end);
            if (at != end || node == before)
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            return ClassAnnotation(node, start, close + 2u);
        }
        if (model->family == NativeDiagramFamily::Class && statement.starts_with(L"namespace "))
        {
            const auto start = at;
            at += 10u;
            Skip(at, end);
            const auto keyStart = at;
            if (at == end || ! Letter(Text()[at]))
                return Error(FlowchartIssue::InvalidIdentifier, at, end);
            while (at < end && IdUnit(Text()[at]))
                ++at;
            if (at - keyStart > MaximumIdentifierUnits)
                return Error(FlowchartIssue::IdentifierCapacity, keyStart, at, FlowchartOutcome::Capacity);
            const auto key = Text().substr(keyStart, at - keyStart);
            Skip(at, end);
            if (at + 1u != end || Text()[at] != L'{')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            return OpenGroup(key, key, keyStart, start, end);
        }
        if (model->family == NativeDiagramFamily::Class && statement.starts_with(L"note "))
        {
            const auto start = at;
            at += 5u;
            std::size_t target = MarkdownNoNode;
            if (Text().substr(at, 4u) == L"for ")
            {
                at += 4u;
                if (! Node(at, end, target))
                    return false;
                Skip(at, end);
            }
            if (at == end || Text()[at++] != L'"')
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            const auto labelStart = at;
            while (at < end && Text()[at] != L'"')
            {
                if (Text()[at] == L'\\' && at + 1u < end)
                    ++at;
                ++at;
            }
            if (at == end)
                return Error(FlowchartIssue::MissingLabelClose, labelStart, at);
            std::wstring text(0u, L' ');
            auto textAt = labelStart;
            if (! PlainText(textAt, at, text, false, true))
                return false;
            ++at;
            Skip(at, end);
            if (at != end || text.empty())
                return Error(FlowchartIssue::UnsupportedStatement, start, end, FlowchartOutcome::Unsupported);
            if (target != MarkdownNoNode)
                return AddStateNote(target, true, start, end, text);
            if (model->nodes.size() == MaximumNodes)
                return Error(FlowchartIssue::NodeCapacity, start, end, FlowchartOutcome::Capacity);
            FlowchartNode note;
            note.key.assign(L"@note");
            note.key.append(std::to_wstring(model->nodes.size()));
            note.identifier  = {start, start + 4u};
            note.declaration = {start, end};
            note.shape       = FlowchartShape::Note;
            note.noteTarget  = MarkdownNoNode;
            for (std::size_t depthIndex = 0u; depthIndex < groupDepth; ++depthIndex)
                note.groupMask |= static_cast<std::uint16_t>(1u << groupStack[depthIndex]);
            note.label.swap(text);
            model->nodes.push_back(std::move(note));
            return true;
        }
        if (model->family == NativeDiagramFamily::State && statement.starts_with(L"state") && statement.size() > 5u && Space(statement[5u]) &&
            statement.ends_with(L"{"))
        {
            const auto groupStart = at;
            at += 5u;
            Skip(at, end);
            std::wstring title(0u, L' ');
            if (at < end && Text()[at] == L'"')
            {
                const auto firstTitle = ++at;
                while (at < end && Text()[at] != L'"')
                {
                    if (Text()[at] == L'\\' && at + 1u < end)
                        ++at;
                    ++at;
                }
                if (at == end)
                    return Error(FlowchartIssue::MissingLabelClose, firstTitle, at);
                auto titleCursor = firstTitle;
                if (! PlainText(titleCursor, at, title, false, true))
                    return false;
                ++at;
                Skip(at, end);
                if (Text().substr(at, 2u) != L"as" || at + 2u >= end || ! Space(Text()[at + 2u]))
                    return Error(FlowchartIssue::UnexpectedToken, at, end);
                at += 2u;
                Skip(at, end);
            }
            const auto keyStart = at;
            if (at == end || ! Letter(Text()[at]))
                return Error(FlowchartIssue::InvalidIdentifier, at, end);
            while (at < end && IdUnit(Text()[at]))
                ++at;
            if (at - keyStart > MaximumIdentifierUnits)
                return Error(FlowchartIssue::IdentifierCapacity, keyStart, at, FlowchartOutcome::Capacity);
            const auto key = Text().substr(keyStart, at - keyStart);
            if (title.empty())
                title.assign(key);
            Skip(at, end);
            if (at + 1u != end || Text()[at] != L'{')
                return Error(FlowchartIssue::UnsupportedStatement, groupStart, end, FlowchartOutcome::Unsupported);
            return OpenGroup(key, title, keyStart, groupStart, end);
        }
        if (model->family == NativeDiagramFamily::State && (statement.starts_with(L"note right of ") || statement.starts_with(L"note left of ")))
        {
            const auto noteStart = at;
            const bool left      = statement.starts_with(L"note left of ");
            at += left ? 13u : 14u;
            std::size_t target{};
            if (! Node(at, end, target))
                return false;
            Skip(at, end);
            if (at == end)
            {
                noteBlock        = true;
                noteBlockLeft    = left;
                noteBlockStart   = noteStart;
                noteBlockTarget  = target;
                noteBlockHasLine = false;
                noteBlockText.clear();
                return true;
            }
            if (Text()[at++] != L':')
                return Error(FlowchartIssue::UnsupportedStatement, noteStart, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            if (at == end)
                return Error(FlowchartIssue::UnsupportedStatement, noteStart, end, FlowchartOutcome::Unsupported);
            std::wstring text(0u, L' ');
            if (! PlainText(at, end, text))
                return false;
            return AddStateNote(target, left, noteStart, end, text);
        }
        if (model->family != NativeDiagramFamily::Flowchart && Text().substr(at, 9u) == L"direction" && (at + 9u == end || Space(Text()[at + 9u])))
        {
            auto token = at + 9u;
            Skip(token, end);
            const auto directionStart = token;
            while (token < end && ! Space(Text()[token]))
                ++token;
            const auto direction = Text().substr(directionStart, token - directionStart);
            Skip(token, end);
            if (direction.empty() || token != end)
                return Error(FlowchartIssue::InvalidDirection, at, end);
            if (direction == L"TB" || direction == L"TD")
                model->direction = FlowchartDirection::TopBottom;
            else if (direction == L"BT")
                model->direction = FlowchartDirection::BottomTop;
            else if (direction == L"LR")
                model->direction = FlowchartDirection::LeftRight;
            else if (direction == L"RL")
                model->direction = FlowchartDirection::RightLeft;
            else
                return Error(FlowchartIssue::InvalidDirection, at, end);
            return true;
        }
        if (model->family == NativeDiagramFamily::Flowchart && Text().substr(at, 9u) == L"linkStyle" && at + 9u < end && Space(Text()[at + 9u]))
        {
            const auto statementStart = at;
            at += 9u;
            Skip(at, end);
            if (Text().substr(at, 7u) == L"default" && at + 7u < end && Space(Text()[at + 7u]))
            {
                at += 7u;
                Skip(at, end);
                NodeStyle style;
                if (! ParseStyle(Text().substr(at, end - at), style) || (style.mask & ~(1u | 2u | 32u)))
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                MergeStyle(defaultEdgeStyle, style);
                hasDefaultEdgeStyle = true;
                return true;
            }
            const auto digits = at;
            std::size_t index{};
            while (at < end && Text()[at] >= L'0' && Text()[at] <= L'9')
            {
                if (index > MaximumEdges)
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                index = index * 10u + static_cast<std::size_t>(Text()[at++] - L'0');
            }
            if (at == digits || at == end || ! Space(Text()[at]) || index >= model->edges.size())
                return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
            Skip(at, end);
            NodeStyle style;
            if (! ParseStyle(Text().substr(at, end - at), style) || (style.mask & ~(1u | 2u | 32u)))
                return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
            directEdgeStyle[index] |= style.mask;
            if (style.mask & 1u)
                model->edges[index].strokeWidth = style.width;
            if (style.mask & 2u)
            {
                model->edges[index].dashed        = style.dashed;
                model->edges[index].dashSpecified = true;
            }
            if (style.mask & 32u)
                model->edges[index].strokeColor = style.stroke;
            return true;
        }
        if (model->family == NativeDiagramFamily::Flowchart && Text().substr(at, 8u) == L"classDef" && at + 8u < end && Space(Text()[at + 8u]))
        {
            const auto statementStart = at;
            at += 8u;
            Skip(at, end);
            std::array<std::wstring_view, 64u> names{};
            std::size_t count{};
            while (true)
            {
                const auto nameStart = at;
                while (at < end && IdUnit(Text()[at]))
                    ++at;
                const auto name = Text().substr(nameStart, at - nameStart);
                if (name.empty() || ! Letter(name.front()) || name.size() > MaximumIdentifierUnits || count == names.size())
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                names[count++] = name;
                if (at == end || Text()[at] != L',')
                    break;
                ++at;
            }
            Skip(at, end);
            NodeStyle style;
            if (! ParseStyle(Text().substr(at, end - at), style))
                return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
            if (count == 1u && names[0u] == L"default")
            {
                if (hasDefaultStyle)
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                hasDefaultStyle = true;
                defaultStyle    = style;
                return true;
            }
            for (std::size_t index = 0u; index < count; ++index)
            {
                const auto name = names[index];
                if (name == L"default")
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                for (std::size_t i = 0u; i < widthClassCount; ++i)
                    if (widthClasses[i].name == name)
                        return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                if (widthClassCount == widthClasses.size())
                    return Error(FlowchartIssue::StatementCapacity, statementStart, end, FlowchartOutcome::Capacity);
                widthClasses[widthClassCount++] = {name, style};
            }
            return true;
        }
        if (model->family == NativeDiagramFamily::Flowchart && Text().substr(at, 5u) == L"class" && at + 5u < end && Space(Text()[at + 5u]))
        {
            const auto statementStart = at;
            at += 5u;
            Skip(at, end);
            std::array<std::size_t, MaximumNodes> targets{};
            std::size_t count{};
            while (true)
            {
                const auto keyStart = at;
                while (at < end && IdUnit(Text()[at]))
                    ++at;
                const auto key   = Text().substr(keyStart, at - keyStart);
                const auto found = std::ranges::find(model->nodes, key, &FlowchartNode::key);
                if (key.empty() || found == model->nodes.end() || count == targets.size())
                    return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
                targets[count++] = static_cast<std::size_t>(found - model->nodes.begin());
                if (at == end || Text()[at] != L',')
                    break;
                ++at;
            }
            Skip(at, end);
            for (std::size_t i = 0u; i < count; ++i)
                if (! AssignWidthClass(targets[i], Text().substr(at, end - at), statementStart, end))
                    return false;
            return true;
        }
        if (model->family == NativeDiagramFamily::Flowchart && Text().substr(at, 5u) == L"style" && at + 5u < end && Space(Text()[at + 5u]))
        {
            const auto statementStart = at;
            at += 5u;
            Skip(at, end);
            const auto keyStart = at;
            while (at < end && ! Space(Text()[at]))
                ++at;
            const auto key = Text().substr(keyStart, at - keyStart);
            Skip(at, end);
            const auto property = Text().substr(at, end - at);
            NodeStyle style;
            if (! ParseStyle(property, style))
                return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
            const auto found = std::ranges::find(model->nodes, key, &FlowchartNode::key);
            if (found == model->nodes.end())
                return Error(FlowchartIssue::UnsupportedStatement, statementStart, end, FlowchartOutcome::Unsupported);
            const auto index   = static_cast<std::size_t>(found - model->nodes.begin());
            directWidth[index] = true;
            MergeStyle(directStyles[index], style);
            return true;
        }
        bool stateDeclaration = false;
        if (model->family == NativeDiagramFamily::State && Text().substr(at, 5u) == L"state" && at + 5u < end && Space(Text()[at + 5u]))
        {
            stateDeclaration = true;
            at += 5u;
            Skip(at, end);
            if (at < end && Text()[at] == L'"')
            {
                const auto firstLabel = ++at;
                while (at < end)
                {
                    if (Text()[at] == L'\\' && at + 1u < end)
                    {
                        at += 2u;
                        continue;
                    }
                    if (Text()[at] == L'"')
                        break;
                    ++at;
                }
                if (at == end)
                    return Error(FlowchartIssue::MissingLabelClose, firstLabel, at);
                if (at - firstLabel > MaximumLabelUnits)
                    return Error(FlowchartIssue::LabelCapacity, firstLabel, at, FlowchartOutcome::Capacity);
                std::wstring label(0u, L' ');
                auto labelAt = firstLabel;
                if (! PlainText(labelAt, at, label, false, true))
                    return false;
                ++at;
                Skip(at, end);
                if (Text().substr(at, 2u) != L"as" || (at + 2u < end && ! Space(Text()[at + 2u])))
                    return Error(FlowchartIssue::UnexpectedToken, at, end);
                at += 2u;
                Skip(at, end);
                std::size_t node{};
                if (! Node(at, end, node))
                    return false;
                Skip(at, end);
                if (at != end)
                    return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                return StateDescription(node, label, firstLabel, end);
            }
        }
        if (stateDeclaration)
        {
            struct Pseudostate
            {
                std::wstring_view marker;
                FlowchartShape shape;
                std::uint8_t kind;
            };
            constexpr std::array pseudostates{Pseudostate{L"<<choice>>", FlowchartShape::Diamond, 1u},
                                              Pseudostate{L"<<fork>>", FlowchartShape::Bar, 2u},
                                              Pseudostate{L"<<join>>", FlowchartShape::Bar, 3u}};
            for (const auto& [marker, shape, kind] : pseudostates)
            {
                const auto markerAt = Text().find(marker, at);
                if (markerAt == std::wstring_view::npos || markerAt + marker.size() != end)
                    continue;
                std::size_t node{};
                if (! Node(at, markerAt, node))
                    return false;
                Skip(at, markerAt);
                if (at != markerAt || stateDescriptions[node] || (pseudoKinds[node] != 0u && pseudoKinds[node] != kind))
                    return Error(FlowchartIssue::UnsupportedStatement, at, end, FlowchartOutcome::Unsupported);
                pseudoKinds[node]        = kind;
                model->nodes[node].shape = shape;
                model->nodes[node].label.clear();
                return true;
            }
        }
        if (model->family == NativeDiagramFamily::Class && Text().substr(at, 5u) == L"class" && at + 5u < end && Space(Text()[at + 5u]))
        {
            at += 5u;
            Skip(at, end);
            if (end > at && Text()[end - 1u] == L'{')
            {
                const auto blockStart = end - 1u;
                std::size_t node{};
                if (! Node(at, blockStart, node))
                    return false;
                Skip(at, blockStart);
                if (at != blockStart)
                    return Error(FlowchartIssue::UnsupportedStatement, at, blockStart, FlowchartOutcome::Unsupported);
                classBlockNode  = node;
                classBlockStart = blockStart;
                classBlock      = true;
                return true;
            }
        }
        // Explicit size construction may propagate Debug iterator-proxy
        // allocation failure to Advance's failure-atomic boundary.
        std::vector<std::size_t> previousGroup(0u);
        if (model->family == NativeDiagramFamily::Flowchart)
        {
            if (! NodeGroup(at, end, previousGroup))
                return false;
        }
        else
        {
            std::size_t previous{};
            if (! Node(at, end, previous))
                return false;
            previousGroup.push_back(previous);
        }
        while (true)
        {
            Skip(at, end);
            if (at == end)
                return true;
            if (model->family != NativeDiagramFamily::Flowchart && Text()[at] == L':')
            {
                ++at;
                Skip(at, end);
                if (model->family == NativeDiagramFamily::State)
                {
                    const auto descriptionStart = at;
                    std::wstring description(0u, L' ');
                    if (! PlainText(at, end, description))
                        return false;
                    return StateDescription(previousGroup.front(), description, descriptionStart, end);
                }
                return ClassMember(previousGroup.front(), at, end);
            }
            FlowchartEdge edge;
            const auto edgeStart = at;
            if (model->family == NativeDiagramFamily::Class && ! Cardinality(at, end, edge.fromCardinality))
                return false;
            bool reverse{};
            const auto relationText = Text().substr(at, end - at);
            bool inlineLabel        = false;
            const auto readEnd      = [&](std::size_t start, FlowchartLineStyle style, std::size_t& finish, std::size_t& ranks, bool& arrow)
            {
                const wchar_t marker = style == FlowchartLineStyle::Dotted ? L'.' : style == FlowchartLineStyle::Thick ? L'=' : L'-';
                auto cursor          = start;
                while (cursor < end && Text()[cursor] == marker)
                    ++cursor;
                const auto count = cursor - start;
                if (style == FlowchartLineStyle::Dotted)
                {
                    if (! count || cursor == end || Text()[cursor] != L'-')
                        return false;
                    ++cursor;
                    ranks = count;
                }
                else
                {
                    if (count < 2u)
                        return false;
                    ranks = count - 1u;
                }
                arrow = cursor < end && Text()[cursor] == L'>';
                if (arrow)
                    ++cursor;
                else if (style != FlowchartLineStyle::Dotted)
                {
                    if (count < 3u)
                        return false;
                    --ranks;
                }
                finish = cursor;
                return true;
            };
            if (model->family == NativeDiagramFamily::Flowchart)
            {
                struct InlineOperator
                {
                    std::wstring_view prefix;
                    FlowchartLineStyle style;
                };
                constexpr std::array operators{InlineOperator{L"--", FlowchartLineStyle::Solid},
                                               InlineOperator{L"-.", FlowchartLineStyle::Dotted},
                                               InlineOperator{L"==", FlowchartLineStyle::Thick}};
                for (const auto& op : operators)
                {
                    const auto labelStart = at + op.prefix.size();
                    if (! relationText.starts_with(op.prefix) || labelStart >= end || ! Space(Text()[labelStart]))
                        continue;
                    auto begin = labelStart;
                    Skip(begin, end);
                    auto close = begin;
                    std::size_t finish{}, ranks{};
                    bool arrow{};
                    while (close < end && ! readEnd(close, op.style, finish, ranks, arrow))
                    {
                        if (close - begin > MaximumLabelUnits)
                            return Error(FlowchartIssue::LabelCapacity, begin, close, FlowchartOutcome::Capacity);
                        const wchar_t marker = op.style == FlowchartLineStyle::Dotted ? L'.' : op.style == FlowchartLineStyle::Thick ? L'=' : L'-';
                        if (Text()[close] == marker)
                            while (close < end && Text()[close] == marker)
                                ++close;
                        else
                            ++close;
                    }
                    auto labelEnd = close;
                    while (labelEnd > begin && Space(Text()[labelEnd - 1u]))
                        --labelEnd;
                    if (close == end || labelEnd == begin)
                        return Error(FlowchartIssue::UnsupportedEdge, edgeStart, end, FlowchartOutcome::Unsupported);
                    if (ranks > MaximumLinkRanks)
                        return Error(FlowchartIssue::LinkRankCapacity, close, finish, FlowchartOutcome::Capacity);
                    const auto markup = Text().substr(begin, labelEnd - begin).find_first_of(L"\"|");
                    if (markup != std::wstring_view::npos)
                        return Error(FlowchartIssue::UnsupportedLabelMarkup, begin + markup, begin + markup + 1u, FlowchartOutcome::Unsupported);
                    auto labelAt = begin;
                    if (! Label(labelAt, labelEnd, L'\0', edge.label, &edge.styles, true))
                        return false;
                    edge.arrow        = arrow;
                    edge.relation     = edge.arrow ? FlowchartRelation::Arrow : FlowchartRelation::Line;
                    edge.style        = op.style;
                    edge.minimumRanks = ranks;
                    at                = finish;
                    inlineLabel       = true;
                    break;
                }
            }
            if (inlineLabel)
            {
                // The operator and its bounded plain-text label are already consumed.
            }
            else if (model->family == NativeDiagramFamily::Class &&
                     (relationText.starts_with(L"*--") || relationText.starts_with(L"o--") || relationText.starts_with(L"--*") ||
                      relationText.starts_with(L"--o") || relationText.starts_with(L"*..") || relationText.starts_with(L"o..") ||
                      relationText.starts_with(L"..*") || relationText.starts_with(L"..o")))
            {
                reverse           = relationText[0] == L'*' || relationText[0] == L'o';
                const auto marker = relationText[reverse ? 0u : 2u];
                edge.arrow        = true;
                edge.relation     = marker == L'*' ? FlowchartRelation::Composition : FlowchartRelation::Aggregation;
                edge.style        = relationText[1u] == L'.' ? FlowchartLineStyle::Dotted : FlowchartLineStyle::Solid;
                at += 3u;
            }
            else if (model->family == NativeDiagramFamily::Class && (Text().substr(at, 4u) == L"<|--" || Text().substr(at, 4u) == L"--|>" ||
                                                                     Text().substr(at, 4u) == L"<|.." || Text().substr(at, 4u) == L"..|>"))
            {
                reverse       = Text()[at] == L'<';
                edge.arrow    = true;
                edge.style    = Text()[at + (reverse ? 2u : 0u)] == L'.' ? FlowchartLineStyle::Dotted : FlowchartLineStyle::Solid;
                edge.relation = edge.style == FlowchartLineStyle::Dotted ? FlowchartRelation::Realization : FlowchartRelation::Inheritance;
                at += 4u;
            }
            else
            {
                std::size_t operatorLength{};
                std::size_t finish{}, ranks{};
                bool arrow{};
                const auto style        = Text().substr(at, 2u) == L"-."   ? FlowchartLineStyle::Dotted
                                          : at < end && Text()[at] == L'=' ? FlowchartLineStyle::Thick
                                                                           : FlowchartLineStyle::Solid;
                const auto closingStart = at + (style == FlowchartLineStyle::Dotted ? 1u : 0u);
                if (model->family == NativeDiagramFamily::Flowchart && readEnd(closingStart, style, finish, ranks, arrow))
                {
                    if (ranks > MaximumLinkRanks)
                        return Error(FlowchartIssue::LinkRankCapacity, at, finish, FlowchartOutcome::Capacity);
                    edge.arrow        = arrow;
                    edge.relation     = arrow ? FlowchartRelation::Arrow : FlowchartRelation::Line;
                    edge.style        = style;
                    edge.minimumRanks = ranks;
                    operatorLength    = finish - at;
                }
                else if (model->family == NativeDiagramFamily::Flowchart && Text().substr(at, 3u) == L"~~~")
                {
                    edge.style     = FlowchartLineStyle::Invisible;
                    operatorLength = 3u;
                }
                else if (Text().substr(at, 3u) == L"-->")
                {
                    edge.arrow     = true;
                    edge.relation  = FlowchartRelation::Arrow;
                    operatorLength = 3u;
                }
                else if (model->family == NativeDiagramFamily::Class && Text().substr(at, 2u) == L"--")
                {
                    edge.relation  = FlowchartRelation::Line;
                    operatorLength = 2u;
                }
                else if (model->family == NativeDiagramFamily::Class && Text().substr(at, 2u) == L"..")
                {
                    edge.relation  = FlowchartRelation::Line;
                    edge.style     = FlowchartLineStyle::Dotted;
                    operatorLength = 2u;
                }
                else if (Text().substr(at, 3u) == L"---")
                    operatorLength = 3u;
                else
                    return Error(FlowchartIssue::UnsupportedEdge, at, end, FlowchartOutcome::Unsupported);
                at += operatorLength;
            }
            // In Mermaid, ---oB/---xB are circle/cross edges, not IDs oB/xB.
            if (at < end && ((! edge.arrow && (Text()[at] == L'o' || Text()[at] == L'x')) || Text()[at] == L'>' || Text()[at] == L'-'))
            {
                return Error(FlowchartIssue::UnsupportedEdge, edgeStart, at + 1u, FlowchartOutcome::Unsupported);
            }
            Skip(at, end);
            if (model->family == NativeDiagramFamily::Class && ! Cardinality(at, end, edge.toCardinality))
                return false;
            if (at < end && Text()[at] == L'|')
            {
                if (model->family != NativeDiagramFamily::Flowchart)
                    return Error(FlowchartIssue::UnsupportedEdge, edgeStart, at + 1u, FlowchartOutcome::Unsupported);
                if (inlineLabel || edge.style == FlowchartLineStyle::Invisible)
                    return Error(FlowchartIssue::UnsupportedEdge, edgeStart, at + 1u, FlowchartOutcome::Unsupported);
                ++at;
                if (! Label(at, end, L'|', edge.label, &edge.styles))
                    return false;
                Skip(at, end);
            }
            if (at == end)
                return Error(FlowchartIssue::MissingTarget, edgeStart, end);
            std::vector<std::size_t> nextGroup(0u);
            if (model->family == NativeDiagramFamily::Flowchart)
            {
                if (! NodeGroup(at, end, nextGroup, true))
                    return false;
            }
            else
            {
                std::size_t next{};
                if (! Node(at, end, next, true))
                    return false;
                nextGroup.push_back(next);
            }
            Skip(at, end);
            if (model->family != NativeDiagramFamily::Flowchart && at < end && Text()[at] == L':')
            {
                ++at;
                Skip(at, end);
                if (! PlainText(at, end, edge.label))
                    return false;
                at = end;
            }
            edge.source = {edgeStart, at};
            if (previousGroup.size() > MaximumEdges / nextGroup.size() || previousGroup.size() * nextGroup.size() > MaximumEdges - model->edges.size())
                return Error(FlowchartIssue::EdgeCapacity, edgeStart, at, FlowchartOutcome::Capacity);
            for (const auto from : previousGroup)
                for (const auto to : nextGroup)
                {
                    auto expanded          = edge;
                    expanded.from          = from;
                    expanded.to            = to;
                    expanded.markerAtStart = reverse;
                    model->edges.push_back(std::move(expanded));
                }
            previousGroup = std::move(nextGroup);
        }
    }
    void Step()
    {
        if (done)
            return;
        const auto text = Text();
        if (scan == text.size())
        {
            if (! comment && ! Statement(scan))
                return;
            if (classBlock || erBlock || descriptionBlock || noteBlock || groupDepth)
            {
                const auto start = noteBlock          ? noteBlockStart
                                   : descriptionBlock ? descriptionBlockStart
                                   : classBlock       ? classBlockStart
                                   : erBlock          ? erBlockStart
                                                      : model->groups[groupStack[groupDepth - 1u]].source.first;
                Error(FlowchartIssue::UnexpectedToken, start, scan);
                return;
            }
            if (! header)
            {
                Error(FlowchartIssue::MissingHeader, 0u, scan);
                return;
            }
            if (model->family == NativeDiagramFamily::Pie && (! model->nodes.empty() && pieTotal == 0.0))
            {
                Error(FlowchartIssue::UnsupportedStatement, 0u, scan, FlowchartOutcome::Unsupported);
                return;
            }
            std::array<NodeStyle, MaximumNodes> resolved{};
            for (std::size_t i = 0u; i < model->nodes.size(); ++i)
            {
                if (hasDefaultStyle)
                    MergeStyle(resolved[i], defaultStyle);
            }
            for (std::size_t i = 0u; i < widthAssignmentCount; ++i)
            {
                const auto& assignment = widthAssignments[i];
                const auto classes     = std::span(widthClasses).first(widthClassCount);
                const auto found       = std::ranges::find(classes, assignment.name, &WidthClass::name);
                if (found == classes.end())
                {
                    Error(FlowchartIssue::UnsupportedStatement, assignment.source.first, assignment.source.last, FlowchartOutcome::Unsupported);
                    return;
                }
                MergeStyle(resolved[assignment.node], found->style);
            }
            for (std::size_t i = 0u; i < model->nodes.size(); ++i)
            {
                auto& node = model->nodes[i];
                if (directWidth[i])
                    MergeStyle(resolved[i], directStyles[i]);
                node.strokeWidth  = resolved[i].width;
                node.borderDashed = resolved[i].dashed;
                node.fillColor    = resolved[i].fill;
                node.strokeColor  = resolved[i].stroke;
                node.textColor    = resolved[i].text;
                if (resolved[i].fontFlags && ! node.label.empty())
                {
                    if (node.styles.count == node.styles.spans.size())
                    {
                        Error(FlowchartIssue::LabelCapacity, node.declaration.first, node.declaration.last, FlowchartOutcome::Capacity);
                        return;
                    }
                    node.styles.spans[node.styles.count++] = {0u, node.label.size(), resolved[i].fontFlags};
                }
            }
            if (hasDefaultEdgeStyle)
                for (std::size_t i = 0u; i < model->edges.size(); ++i)
                {
                    auto& edge = model->edges[i];
                    if ((defaultEdgeStyle.mask & 1u) && ! (directEdgeStyle[i] & 1u))
                        edge.strokeWidth = defaultEdgeStyle.width;
                    if ((defaultEdgeStyle.mask & 2u) && ! (directEdgeStyle[i] & 2u))
                    {
                        edge.dashed        = defaultEdgeStyle.dashed;
                        edge.dashSpecified = true;
                    }
                    if ((defaultEdgeStyle.mask & 32u) && ! (directEdgeStyle[i] & 32u))
                        edge.strokeColor = defaultEdgeStyle.stroke;
                }
            if (model->family == NativeDiagramFamily::Sequence && model->sequenceAutonumber)
            {
                std::uint16_t number{};
                for (auto& edge : model->edges)
                    if (edge.sequenceNote == SequenceNotePlacement::None)
                        edge.sequenceNumber = ++number;
            }
            if (! ValidFlowchartModel(*model))
            {
                Error(FlowchartIssue::UnsupportedStatement, 0u, text.size(), FlowchartOutcome::Unsupported);
                return;
            }
            done = true;
            return;
        }
        const auto c       = text[scan];
        const bool newline = c == L'\r' || c == L'\n';
        if (! descriptionBlock && ! noteBlock && ! comment && ! quote && ! depth && ! pipe && c == L'%' && scan + 1u < text.size() && text[scan + 1u] == L'%')
        {
            if (scan + 2u < text.size() && text[scan + 2u] == L'{')
            {
                Error(FlowchartIssue::UnsupportedConfiguration, scan, scan + 3u, FlowchartOutcome::Unsupported);
                return;
            }
            if (! Statement(scan))
                return;
            comment = true;
        }
        if (newline || (! descriptionBlock && ! noteBlock && ! comment && ! quote && ! depth && ! pipe && c == L';'))
        {
            if (! comment && ! Statement(scan))
                return;
            ++scan;
            if (c == L'\r' && scan < text.size() && text[scan] == L'\n')
                ++scan;
            first   = scan;
            comment = quote = escaped = pipe = false;
            depth                            = 0u;
            return;
        }
        if (! comment)
        {
            if (quote)
            {
                if (escaped)
                    escaped = false;
                else if (c == L'\\')
                    escaped = true;
                else if (c == L'"')
                    quote = false;
            }
            else if (c == L'|')
                pipe = ! pipe;
            else if (c == L'"')
                quote = true;
            else if (c == L'[' || c == L'(' || c == L'{')
                ++depth;
            else if ((c == L']' || c == L')' || c == L'}') && depth)
                --depth;
        }
        ++scan;
    }
};
NativeFlowchartParser::NativeFlowchartParser() noexcept  = default;
NativeFlowchartParser::~NativeFlowchartParser() noexcept = default;
FlowchartAdmission NativeFlowchartParser::Begin(std::wstring_view source, std::uint64_t revision)
{
    const Failure::Scope failureScope;
    if (source.size() > Document::MaximumUnits)
        return FlowchartAdmission::CapacityExceeded;
    for (std::size_t i = 0u; i < source.size(); ++i)
    {
        if (Lead(source[i]))
        {
            if (++i == source.size() || ! Trail(source[i]))
                return FlowchartAdmission::InvalidSource;
        }
        else if (Trail(source[i]) || ! source[i])
            return FlowchartAdmission::InvalidSource;
    }
    const auto same = [&](const auto& result) { return result && result->revision == revision && result->source == source; };
    if (_preparation && same(_preparation->model))
        return FlowchartAdmission::Accepted;
    if (! _preparation && same(_published))
        return FlowchartAdmission::Accepted;
    auto next    = std::make_unique<Preparation>(source, revision);
    _preparation = std::move(next);
    return FlowchartAdmission::Accepted;
}
MarkdownAdvance NativeFlowchartParser::Advance(std::size_t maximumWorkUnits)
{
    const Failure::Scope failureScope;
    if (! _preparation)
        return {MarkdownPreparationStatus::Idle, 0u};
    std::size_t work{};
    try
    {
        while (work < maximumWorkUnits)
        {
            _preparation->Step();
            ++work;
            if (_preparation->done)
            {
                _published = _preparation->model;
                _preparation.reset();
                return {MarkdownPreparationStatus::Complete, work};
            }
        }
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
    catch (const std::exception&)
    {
        Failure::FailUnexpected();
    }
    return {MarkdownPreparationStatus::Pending, work};
}
bool NativeFlowchartParser::HasPendingPreparation() const noexcept
{
    return ! ! _preparation;
}
std::shared_ptr<const FlowchartModel> NativeFlowchartParser::Published() const noexcept
{
    return _published;
}
void NativeFlowchartParser::Cancel() noexcept
{
    _preparation.reset();
}
void NativeFlowchartParser::Clear() noexcept
{
    Cancel();
    _published.reset();
}
} // namespace DxUi::RichText::Detail
