#pragma once
#include "DxUi.MarkdownLabels.h"
#include "DxUi.MarkdownTableCells.h"
#include "DxUi.MarkdownWork.h"
#include "Support/WorkCounters.h"
#include <DxUi/Failure.h>
#include <DxUi/MarkdownSyntax.h>
#include <cwctype>
#include <optional>

namespace DxUi::RichText::Detail
{
// Private block recognizer. It owns no source or host. The public parser owns
// staging and calls one physical-line or generated-table-cell event at a time.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4626 5027)
class MarkdownBlocks
{
    using Kind = MarkdownBlockKind;
    std::wstring_view source_;
    std::vector<Detail::MarkdownNodeData>& nodes_;
    std::vector<MarkdownEmptyLine>& emptyLines_;
    unsigned containerIndent_{};
    unsigned activeFootnotes_{};
    std::vector<std::size_t> open_, tails_, previousSibling_;
    std::vector<bool> blank_;
    std::size_t leaf_ = MarkdownNoNode;
    std::size_t lineFirst_{}, lineEnd_{};
    std::size_t acceptedEnd_{};
    std::array<std::size_t, 3> lastOtherMarker_{};
    MarkdownBlockStatistics statistics_;
    struct TableRowPreparation
    {
        TableRowPreparation() : alignment(0u), cells(0u)
        {
        }
        std::size_t row{}, column{};
        std::vector<MarkdownAlignment> alignment;
        std::vector<MarkdownRange> cells;
    };
    std::optional<TableRowPreparation> tableRow_;
    std::optional<MarkdownSourceRegion> sourceRegion_;
    bool sourceRegionStarted_{};
    bool emptyInlineRegion_{};
    bool capacityExceeded_{};

    void StartSourceRegion(std::size_t bodyEnd)
    {
        CloseLeaf();
        leaf_ = Add(Kind::SourceEditor, open_.back());
        if (leaf_ == MarkdownNoNode)
            return;
        sourceRegionStarted_ = true;
        Content(leaf_, Cursor{source_, lineFirst_, bodyEnd}, bodyEnd);
        Extend();
    }

    static bool Space(wchar_t c) noexcept
    {
        return c == L' ' || c == L'\t';
    }
    static bool Letter(wchar_t c) noexcept
    {
        return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z');
    }
    static bool Digit(wchar_t c) noexcept
    {
        return c >= L'0' && c <= L'9';
    }
    static wchar_t Lower(wchar_t c) noexcept
    {
        return c >= L'A' && c <= L'Z' ? static_cast<wchar_t>(c + 32) : c;
    }
    static bool EqualAscii(std::wstring_view a, std::wstring_view b) noexcept
    {
        if (a.size() != b.size())
            return false;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (Lower(a[i]) != b[i])
                return false;
        return true;
    }
    static bool Starts(std::wstring_view a, std::wstring_view b) noexcept
    {
        return a.starts_with(b);
    }
    // Columns, not UTF-16 offsets, govern prefix consumption. A tab may be
    // partly consumed by >, a list prefix or code indentation. Its remaining
    // virtual spaces are carried with the exact raw content span.
    struct Cursor
    {
        std::wstring_view text;
        std::size_t offset{}, end{};
        unsigned column{}, remaining{};
        std::size_t* inspections{};
        const std::array<std::size_t, 3>* lastOtherMarker{};
        bool Empty() const noexcept
        {
            return offset == end && ! remaining;
        }
        wchar_t Peek() const noexcept
        {
            return remaining ? L' ' : offset < end ? text[offset] : L'\0';
        }
        void Take() noexcept
        {
            if (inspections)
                ++*inspections;
            if (remaining)
            {
                --remaining;
                ++column;
            }
            else if (offset < end)
            {
                if (text[offset++] == L'\t')
                    remaining = 3u - column % 4u;
                ++column;
            }
        }
        unsigned Indent(unsigned maximum = 4u) const noexcept
        {
            auto copy        = *this;
            const auto first = column;
            while (copy.column - first < maximum && ! copy.Empty() && Space(copy.Peek()))
                copy.Take();
            return copy.column - first;
        }
        void Spaces(unsigned count) noexcept
        {
            while (count-- && ! Empty() && Space(Peek()))
                Take();
        }
        void Trim() noexcept
        {
            while (! Empty() && Space(Peek()))
                Take();
        }
        std::wstring_view Rest() const noexcept
        {
            return text.substr(offset, end - offset);
        }
    };
    struct FootnotePrefix
    {
        bool valid{};
        MarkdownRange label, marker;
        Cursor content;
    };
    FootnotePrefix FootnoteAt(Cursor cursor, bool interruptProbe = false) const
    {
        if (sourceProfile_ != MarkdownProfile::RichMarkdown || (! interruptProbe && activeFootnotes_) || cursor.Indent() > 3u)
            return {};
        cursor.Trim();
        const auto first = cursor.offset;
        if (cursor.Peek() != L'[')
            return {};
        cursor.Take();
        if (cursor.Peek() != L'^')
            return {};
        cursor.Take();
        const auto label = cursor.offset;
        while (! cursor.Empty() && cursor.Peek() != L']')
        {
            if (cursor.Peek() == L'[')
                return {};
            const auto unit = cursor.Peek();
            cursor.Take();
            if (unit == L'\\' && (cursor.Peek() == L']' || cursor.Peek() == L'[' || cursor.Peek() == L'\\'))
            {
                cursor.Take();
            }
            else if (unit >= 0xd800 && unit <= 0xdbff && ! cursor.Empty())
                cursor.Take();
            // No valid 999-scalar UTF-16 label can exceed 1,998 units.
            if (cursor.offset - label > 1998u)
                return {};
        }
        const auto last = cursor.offset;
        if (cursor.Empty() || ! ValidFootnoteLabel(source_.substr(label, last - label)))
            return {};
        cursor.Take();
        if (cursor.Empty() || cursor.Peek() != L':')
            return {};
        cursor.Take();
        const auto markerEnd = cursor.offset;
        // Consume one optional column, preserving additional code indentation
        // and any virtual remainder of a tab for the ordinary block recognizer.
        if (! cursor.Empty() && Space(cursor.Peek()))
            cursor.Take();
        return {true, {label, last}, {first, markerEnd}, cursor};
    }
    struct Marker
    {
        bool valid{}, ordered{}, empty{};
        unsigned start{}, indent{};
        wchar_t symbol{};
        MarkdownRange source;
        Cursor content;
    };
    static Marker ListMarker(Cursor cursor)
    {
        Marker result;
        const auto first  = cursor.column;
        const auto indent = cursor.Indent();
        if (indent > 3u)
            return result;
        cursor.Spaces(indent);
        const auto marker      = cursor.Peek();
        const auto markerFirst = cursor.offset;
        if (marker == L'-' || marker == L'+' || marker == L'*')
        {
            result.symbol = marker;
            cursor.Take();
        }
        else if (Digit(marker))
        {
            result.ordered  = true;
            unsigned digits = 0;
            while (! cursor.Empty() && Digit(cursor.Peek()) && digits < 9u)
            {
                result.start = result.start * 10u + static_cast<unsigned>(cursor.Peek() - L'0');
                cursor.Take();
                ++digits;
            }
            if (cursor.Peek() != L'.' && cursor.Peek() != L')')
                return {};
            result.symbol = cursor.Peek();
            cursor.Take();
        }
        else
            return result;
        const auto markerLast = cursor.offset;
        if (! cursor.Empty() && ! Space(cursor.Peek()))
            return {};
        const auto afterMarker = cursor;
        const auto padding     = cursor.Indent(5u);
        cursor.Spaces(padding);
        auto remainder = cursor;
        if (padding > 4u)
            remainder.Trim();
        result.empty = remainder.Empty();
        if (result.empty || padding > 4u)
        {
            cursor = afterMarker;
            if (! cursor.Empty())
                cursor.Take();
        }
        result.indent  = cursor.column - first + (result.empty && padding == 0u ? 1u : 0u);
        result.source  = {markerFirst, markerLast};
        result.content = cursor;
        result.valid   = true;
        return result;
    }
    static bool Thematic(Cursor cursor)
    {
        if (cursor.Indent() > 3u)
            return false;
        cursor.Trim();
        const auto marker = cursor.Peek();
        unsigned count    = 0;
        if (marker != L'-' && marker != L'_' && marker != L'*')
            return false;
        const auto markerIndex = marker == L'-' ? 0u : marker == L'*' ? 1u : 2u;
        // A single line prepass makes suffix rejection constant-time. Repeated
        // '- ' container prefixes followed by text must not rescan that text at
        // every nesting level while testing thematic-break precedence.
        const auto other = (*cursor.lastOtherMarker)[markerIndex];
        if (other != MarkdownNoNode && other >= cursor.offset)
            return false;
        while (! cursor.Empty())
        {
            if (cursor.Peek() == marker)
                ++count;
            else if (! Space(cursor.Peek()))
                return false;
            cursor.Take();
        }
        return count >= 3u;
    }
    static bool Atx(Cursor cursor)
    {
        if (cursor.Indent() > 3u)
            return false;
        cursor.Trim();
        std::size_t count = 0u;
        while (! cursor.Empty() && cursor.Peek() == L'#')
        {
            cursor.Take();
            ++count;
        }
        return count >= 1u && count <= 6u && (cursor.Empty() || Space(cursor.Peek()));
    }
    static bool Fence(Cursor cursor)
    {
        if (cursor.Indent() > 3u)
            return false;
        cursor.Trim();
        const auto marker = cursor.Peek();
        if (marker != L'`' && marker != L'~')
            return false;
        std::size_t count = 0u;
        while (! cursor.Empty() && cursor.Peek() == marker)
        {
            cursor.Take();
            ++count;
        }
        return count >= 3u && (marker == L'~' || cursor.Rest().find(L'`') == std::wstring_view::npos);
    }
    bool DisplayMathFence(Cursor cursor) const
    {
        if (sourceProfile_ != MarkdownProfile::RichMarkdown || cursor.Indent() > 3u)
            return false;
        cursor.Trim();
        const auto rest = cursor.Rest();
        return (rest.starts_with(L"$$") || rest.starts_with(L"\\[")) && std::ranges::all_of(rest.substr(2u), [](wchar_t c) { return c == L' ' || c == L'\t'; });
    }
    static unsigned Setext(Cursor cursor)
    {
        if (cursor.Indent() > 3u)
            return 0;
        cursor.Trim();
        const auto marker = cursor.Peek();
        if (marker != L'=' && marker != L'-')
            return 0;
        do
        {
            cursor.Take();
        } while (! cursor.Empty() && cursor.Peek() == marker);
        cursor.Trim();
        return cursor.Empty() ? marker == L'=' ? 1u : 2u : 0u;
    }
    static bool Tag(std::wstring_view text)
    {
        std::size_t i      = 1u;
        const bool closing = i < text.size() && text[i] == L'/';
        if (closing)
            ++i;
        if (i == text.size() || ! Letter(text[i]))
            return false;
        while (i < text.size() && (Letter(text[i]) || Digit(text[i]) || text[i] == L'-'))
            ++i;
        while (i < text.size())
        {
            const auto first = i;
            while (i < text.size() && Space(text[i]))
                ++i;
            if (i == text.size())
                return false;
            if (text[i] == L'>' || (! closing && text[i] == L'/' && i + 1u < text.size() && text[i + 1u] == L'>'))
            {
                i += text[i] == L'/' ? 2u : 1u;
                while (i < text.size() && Space(text[i]))
                    ++i;
                return i == text.size();
            }
            if (closing || first == i || ! (Letter(text[i]) || text[i] == L'_' || text[i] == L':'))
                return false;
            ++i;
            while (i < text.size() && (Letter(text[i]) || Digit(text[i]) || text[i] == L'_' || text[i] == L'.' || text[i] == L':' || text[i] == L'-'))
                ++i;
            const auto afterName = i;
            while (i < text.size() && Space(text[i]))
                ++i;
            if (i == text.size() || text[i] != L'=')
            {
                i = afterName;
                continue;
            }
            ++i;
            while (i < text.size() && Space(text[i]))
                ++i;
            if (i == text.size())
                return false;
            if (text[i] == L'\'' || text[i] == L'"')
            {
                const auto quote = text[i++];
                while (i < text.size() && text[i] != quote)
                    ++i;
                if (i == text.size())
                    return false;
                ++i;
            }
            else
            {
                const auto start = i;
                while (i < text.size() && ! Space(text[i]) && text[i] != L'>')
                {
                    if (text[i] == L'"' || text[i] == L'\'' || text[i] == L'=' || text[i] == L'<' || text[i] == L'`')
                        return false;
                    ++i;
                }
                if (start == i)
                    return false;
            }
        }
        return false;
    }
    unsigned HtmlStart(Cursor cursor, bool paragraph) const
    {
        if (cursor.Indent() > 3u)
            return 0;
        cursor.Trim();
        const auto text = cursor.Rest();
        if (Starts(text, L"<!--"))
            return 2u;
        if (Starts(text, L"<?"))
            return 3u;
        if (Starts(text, L"<![CDATA["))
            return 5u;
        if (text.size() > 2u && Starts(text, L"<!") && (sourceProfile_ == MarkdownProfile::Gfm029 ? (text[2] >= L'A' && text[2] <= L'Z') : Letter(text[2])))
            return 4u;
        if (text.size() < 2u || text[0] != L'<')
            return 0;
        std::size_t first = text[1] == L'/' ? 2u : 1u, end = first;
        while (end < text.size() && (Letter(text[end]) || Digit(text[end]) || text[end] == L'-'))
            ++end;
        const auto name     = text.substr(first, end - first);
        const bool boundary = end == text.size() || Space(text[end]) || text[end] == L'>';
        const bool rawName  = EqualAscii(name, L"pre") || EqualAscii(name, L"script") || EqualAscii(name, L"style") ||
                              (sourceProfile_ != MarkdownProfile::Gfm029 && EqualAscii(name, L"textarea"));
        if (first == 1u && rawName)
        {
            // Type 7 excludes these opening tag names, even when a complete
            // self-closing spelling failed type 1's boundary. Thus <pre/> is
            // paragraph source, whereas <pre /> starts a literal type-1 block.
            // Their complete closing tags may still start type 7.
            return boundary ? 1u : 0u;
        }
        constexpr std::wstring_view names[] = {
            L"address", L"article",  L"aside",    L"base",   L"basefont", L"blockquote", L"body",    L"caption",  L"center",     L"col",    L"colgroup",
            L"dd",      L"details",  L"dialog",   L"dir",    L"div",      L"dl",         L"dt",      L"fieldset", L"figcaption", L"figure", L"footer",
            L"form",    L"frame",    L"frameset", L"h1",     L"h2",       L"h3",         L"h4",      L"h5",       L"h6",         L"head",   L"header",
            L"hr",      L"html",     L"iframe",   L"legend", L"li",       L"link",       L"main",    L"menu",     L"menuitem",   L"nav",    L"noframes",
            L"ol",      L"optgroup", L"option",   L"p",      L"param",    L"search",     L"section", L"summary",  L"table",      L"tbody",  L"td",
            L"tfoot",   L"th",       L"thead",    L"title",  L"tr",       L"track",      L"ul"};
        if (boundary || (end + 1u < text.size() && text[end] == L'/' && text[end + 1u] == L'>'))
            for (const auto known : names)
                if (EqualAscii(name, known) && (known != L"search" || sourceProfile_ != MarkdownProfile::Gfm029))
                    return 6u;
        return ! paragraph && Tag(text) ? 7u : 0u;
    }
    bool HtmlEnd(unsigned type, std::wstring_view text) const
    {
        if (type == 1u)
        {
            for (std::size_t i = 0; i < text.size(); ++i)
                for (const auto tag : {L"</pre>", L"</script>", L"</style>", L"</textarea>"})
                    if ((sourceProfile_ != MarkdownProfile::Gfm029 || std::wstring_view(tag) != L"</textarea>") &&
                        i + std::wstring_view(tag).size() <= text.size() && EqualAscii(text.substr(i, std::wstring_view(tag).size()), tag))
                        return true;
            return false;
        }
        const std::wstring_view end = type == 2u ? L"-->" : type == 3u ? L"?>" : type == 4u ? L">" : L"]]>";
        return type <= 5u && text.find(end) != std::wstring_view::npos;
    }
    MarkdownProfile sourceProfile_;
    MarkdownExtensions extensions_;
    std::vector<MarkdownRange> Cells(MarkdownRange line) const
    {
        return MarkdownTableCells(source_, line);
    }
    void TableRow(std::size_t table, MarkdownContentLine line, const std::vector<MarkdownAlignment>& alignment, bool header)
    {
        // Padded cells amplify short sparse rows. Admit the complete row and
        // all its columns against the remaining document budget before any row
        // or cell allocation; subtraction avoids overflow in large products.
        if (alignment.size() >= MarkdownSyntax::MaximumNodeRecords - nodes_.size())
        {
            capacityExceeded_ = true;
            return;
        }
        const auto row = Add(Kind::TableRow, table);
        if (row == MarkdownNoNode)
            return;
        nodes_[row].tableHeader   = header;
        nodes_[row].block.source  = {header ? nodes_[table].block.source.first : lineFirst_, line.source.last};
        nodes_[row].block.content = line.source;
        const auto cells          = Cells(line.source);
        tableRow_.emplace();
        tableRow_->row = row;
        tableRow_->alignment.assign(alignment.begin(), alignment.end());
        tableRow_->cells.assign(cells.begin(), cells.end());
    }
    bool StartTable(Cursor cursor, std::size_t bodyEnd)
    {
        if (! HasMarkdownExtension(extensions_, MarkdownExtensions::Tables) || leaf_ == MarkdownNoNode || nodes_[leaf_].block.kind != Kind::Paragraph ||
            cursor.Indent() > 3u)
            return false;
        const auto rest = cursor.Rest();
        if (rest.find_first_not_of(L" |:-\t") != std::wstring_view::npos || rest.find(L'-') == std::wstring_view::npos)
            return false;
        if (nodes_[leaf_].lines.empty())
            return false;
        const auto candidateHeader = nodes_[leaf_].lines.back();
        if (rest.find(L'|') == std::wstring_view::npos &&
            source_.substr(candidateHeader.source.first, candidateHeader.source.last - candidateHeader.source.first).find(L'|') == std::wstring_view::npos)
            return false;
        const auto delimiter = Cells({cursor.offset, bodyEnd});
        if (Cells(candidateHeader.source).size() != delimiter.size())
            return false;
        std::vector<MarkdownAlignment> alignment(0u);
        for (const auto range : delimiter)
        {
            auto text       = source_.substr(range.first, range.last - range.first);
            const bool left = text.starts_with(L':'), right = text.ends_with(L':');
            if (left)
                text.remove_prefix(1u);
            if (right && ! text.empty())
                text.remove_suffix(1u);
            if (text.empty() || text.find_first_not_of(L'-') != std::wstring_view::npos)
                return false;
            alignment.push_back(left    ? right ? MarkdownAlignment::Center : MarkdownAlignment::Left
                                : right ? MarkdownAlignment::Right
                                        : MarkdownAlignment::None);
        }
        // A rejected delimiter must not re-flatten the growing paragraph.
        // Only a viable header can need reference extraction.
        References(leaf_);
        if (capacityExceeded_)
            return true;
        if (nodes_[leaf_].parent == MarkdownNoNode)
        {
            leaf_ = MarkdownNoNode;
            return false;
        }
        if (nodes_[leaf_].lines.empty())
            return false;
        const auto header = nodes_[leaf_].lines.back();
        auto table        = leaf_;
        if (nodes_[leaf_].lines.size() > 1u)
        {
            const auto preceding = nodes_[leaf_].lines[nodes_[leaf_].lines.size() - 2u].source.last;
            auto contentEnd      = preceding;
            if (contentEnd > nodes_[leaf_].block.source.first && source_[contentEnd - 1u] == L'\n')
                --contentEnd;
            if (contentEnd > nodes_[leaf_].block.source.first && source_[contentEnd - 1u] == L'\r')
                --contentEnd;
            const auto parent = nodes_[leaf_].parent;
            nodes_[leaf_].lines.pop_back();
            nodes_[leaf_].block.source.last  = preceding;
            nodes_[leaf_].block.content.last = contentEnd;
            table                            = Add(Kind::Table, parent);
            if (table == MarkdownNoNode)
                return true;
            nodes_[table].block.source.first  = preceding;
            nodes_[table].block.content.first = header.source.first;
            nodes_[table].lines.push_back(header);
            leaf_ = table;
        }
        nodes_[table].block.kind         = Kind::Table;
        nodes_[table].block.source.last  = lineEnd_;
        nodes_[table].block.content.last = bodyEnd;
        TableRow(table, header, alignment, true);
        return true;
    }
    void ContinueTable(Cursor cursor)
    {
        std::vector<MarkdownAlignment> alignment(0u);
        const auto header = nodes_[leaf_].firstChild;
        for (auto cell = nodes_[header].firstChild; cell != MarkdownNoNode; cell = nodes_[cell].nextSibling)
            alignment.push_back(nodes_[cell].alignment);
        TableRow(leaf_, {{cursor.offset, lineEnd_}, cursor.remaining}, alignment, false);
        if (capacityExceeded_)
            return;
        nodes_[leaf_].block.source.last  = lineEnd_;
        nodes_[leaf_].block.content.last = lineEnd_;
    }
    std::size_t Add(Kind kind, std::size_t parent)
    {
        if (capacityExceeded_ || nodes_.size() >= MarkdownSyntax::MaximumNodeRecords)
        {
            capacityExceeded_ = true;
            return MarkdownNoNode;
        }
        const auto index = nodes_.size();
        nodes_.emplace_back();
        tails_.push_back(MarkdownNoNode);
        previousSibling_.push_back(parent == MarkdownNoNode ? MarkdownNoNode : tails_[parent]);
        blank_.push_back(false);
        auto& node         = nodes_.back();
        node.block.kind    = kind;
        node.block.source  = {lineFirst_, lineEnd_};
        node.block.content = {lineFirst_, lineEnd_};
        node.parent        = parent;
        if (parent != MarkdownNoNode)
        {
            if (tails_[parent] != MarkdownNoNode)
                nodes_[tails_[parent]].nextSibling = index;
            else
                nodes_[parent].firstChild = index;
            tails_[parent] = index;
            if (kind != Kind::ListItem && blank_[parent] && nodes_[parent].block.kind == Kind::ListItem && previousSibling_[index] != MarkdownNoNode)
                nodes_[nodes_[parent].parent].tight = false;
            blank_[parent] = false;
        }
        return index;
    }
    void Content(std::size_t node, Cursor cursor, std::size_t bodyEnd, bool newline = true)
    {
        nodes_[node].lines.push_back({{cursor.offset, newline ? lineEnd_ : bodyEnd}, cursor.remaining});
        auto& block = nodes_[node].block;
        if (nodes_[node].lines.size() == 1u)
            block.content.first = cursor.offset;
        block.content.last = bodyEnd;
        if (block.kind == Kind::FencedCode || block.kind == Kind::IndentedCode || block.kind == Kind::HtmlBlock || block.kind == Kind::FrontMatter ||
            block.kind == Kind::SourceEditor)
            block.content.last = lineEnd_;
        block.source.last = lineEnd_;
    }
    void Extend()
    {
        // Open containers share this accepted boundary. Updating every ancestor
        // on each lazy paragraph line would multiply depth by line count.
        acceptedEnd_ = lineEnd_;
    }
    void PopContainer()
    {
        const auto closing = open_.back();
        if (nodes_[closing].block.kind == Kind::BlockQuote || nodes_[closing].block.kind == Kind::ListItem)
            --containerIndent_;
        if (nodes_[closing].block.kind == Kind::FootnoteDefinition)
        {
            --activeFootnotes_;
            --containerIndent_;
            nodes_[closing].block.content.last = acceptedEnd_;
        }
        open_.pop_back();
        nodes_[closing].block.source.last = acceptedEnd_;
        ++statistics_.containerFinalizations;
        if (blank_[closing] && nodes_[closing].block.kind != Kind::BlockQuote)
            blank_[open_.back()] = true;
    }
    void CloseLeaf()
    {
        if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::Paragraph)
            References(leaf_);
        if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::IndentedCode)
        {
            auto& node    = nodes_[leaf_];
            auto retained = node.lines.size();
            while (retained)
            {
                const auto& line = node.lines[retained - 1u];
                auto text        = source_.substr(line.source.first, line.source.last - line.source.first);
                if (text.find_first_not_of(L" \t\r\n") != std::wstring_view::npos)
                    break;
                --retained;
            }
            // CommonMark removes trailing code-body blank lines from rendered
            // code, but their raw insertion sites still belong to the editor.
            // Record them in source order before retiring the content records.
            for (auto index = retained; index < node.lines.size(); ++index)
            {
                const auto range = node.lines[index].source;
                auto first = range.first, bodyEnd = range.last;
                while (first && source_[first - 1u] != L'\r' && source_[first - 1u] != L'\n')
                    --first;
                while (bodyEnd > first && (source_[bodyEnd - 1u] == L'\r' || source_[bodyEnd - 1u] == L'\n'))
                    --bodyEnd;
                emptyLines_.push_back({{first, range.last}, bodyEnd, node.parent, containerIndent_});
            }
            node.lines.resize(retained);
        }
        leaf_ = MarkdownNoNode;
    }
    bool FrontMatterLine(std::size_t first, std::size_t bodyEnd, std::size_t end)
    {
        if (sourceProfile_ != MarkdownProfile::RichMarkdown)
            return false;
        const auto body = source_.substr(first, bodyEnd - first);
        if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::FrontMatter)
        {
            auto& node        = nodes_[leaf_];
            const bool closes = node.frontMatterKind == MarkdownFrontMatterKind::Yaml ? body == L"---" || body == L"..." : body == L"+++";
            if (closes)
            {
                node.block.source.last  = end;
                node.block.content.last = first;
                node.block.closed       = true;
                leaf_                   = MarkdownNoNode;
            }
            else
                Content(leaf_, Cursor{source_, first, bodyEnd}, bodyEnd);
            Extend();
            return true;
        }
        // No indentation, leading blank line, container or later thematic break
        // can open metadata. An optional initial Unicode BOM remains in Source.
        if (first != 0u)
            return false;
        const auto bom    = body.starts_with(L'\ufeff') ? 1u : 0u;
        const auto marker = body.substr(bom);
        if (marker != L"---" && marker != L"+++")
            return false;
        leaf_ = Add(Kind::FrontMatter, 0u);
        if (leaf_ == MarkdownNoNode)
            return true;
        auto& node           = nodes_[leaf_];
        node.frontMatterKind = marker == L"---" ? MarkdownFrontMatterKind::Yaml : MarkdownFrontMatterKind::Toml;
        node.block.content   = {end, end};
        node.block.info      = {bom, bodyEnd};
        node.block.closed    = false;
        Extend();
        return true;
    }
    bool ReferenceSpace(wchar_t c) const noexcept
    {
        return Space(c) || c == L'\r' || c == L'\n' || (sourceProfile_ == MarkdownProfile::Gfm029 && (c == L'\v' || c == L'\f'));
    }
    // Reference syntax is resolved only at the beginning of a paragraph. Keep
    // exact source spans; global Unicode folding/link resolution follows blocks.
    struct Reference
    {
        std::size_t end{}, labelFirst{}, labelEnd{}, destinationFirst{}, destinationEnd{}, titleFirst{}, titleEnd{};
    };
    Reference ReferenceAt(std::wstring_view text, std::size_t first) const
    {
        Reference result;
        auto i = first;
        while (i < text.size() && Space(text[i]))
            ++i;
        if (i == text.size() || text[i++] != L'[')
            return {};
        // RichMarkdown reserves this namespace even inside a definition, where
        // another note opener is literal rather than a nested/global link.
        if (sourceProfile_ == MarkdownProfile::RichMarkdown && i < text.size() && text[i] == L'^')
            return {};
        result.labelFirst = i;
        unsigned count    = 0;
        bool nonblank     = false;
        while (i < text.size() && text[i] != L']')
        {
            if (text[i] == L'[' || (text[i] == L'\n' && i + 1u < text.size() && text[i + 1u] == L'\n'))
                return {};
            nonblank = nonblank || ! ReferenceSpace(text[i]);
            if (text[i] == L'\\' && i + 1u < text.size() && (text[i + 1u] == L'[' || text[i + 1u] == L']' || text[i + 1u] == L'\\'))
            {
                ++i;
                ++count;
            }
            if (text[i] >= 0xd800 && text[i] <= 0xdbff && i + 1u < text.size())
                ++i;
            ++i;
            if (++count > 999u)
                return {};
        }
        result.labelEnd = i;
        if (! nonblank || i + 1u >= text.size() || text[i++] != L']' || text[i++] != L':')
            return {};
        auto skip = [&](bool newline)
        {
            while (i < text.size() && ReferenceSpace(text[i]) && text[i] != L'\n')
                ++i;
            if (newline && i < text.size() && text[i] == L'\n')
            {
                ++i;
                while (i < text.size() && ReferenceSpace(text[i]) && text[i] != L'\n')
                    ++i;
            }
        };
        skip(true);
        if (i == text.size())
            return {};
        if (text[i] == L'<')
        {
            result.destinationFirst = ++i;
            while (i < text.size() && text[i] != L'>')
            {
                if (text[i] == L'\n' || text[i] == L'<')
                    return {};
                if (text[i] == L'\\' && i + 1u < text.size())
                    ++i;
                ++i;
            }
            if (i == text.size())
                return {};
            result.destinationEnd = i++;
        }
        else
        {
            result.destinationFirst = i;
            unsigned depth          = 0;
            while (i < text.size() && ! ReferenceSpace(text[i]))
            {
                if (text[i] < 0x20 || text[i] == 0x7f)
                    return {};
                if (text[i] == L'\\' && i + 1u < text.size() && ! ReferenceSpace(text[i + 1u]))
                {
                    i += 2u;
                    continue;
                }
                if (text[i] == L'(')
                    ++depth;
                else if (text[i] == L')')
                {
                    if (! depth)
                        return {};
                    --depth;
                }
                ++i;
            }
            if (depth || i == result.destinationFirst)
                return {};
            result.destinationEnd = i;
        }
        const auto afterDestination = i;
        while (i < text.size() && ReferenceSpace(text[i]) && text[i] != L'\n')
            ++i;
        const bool nextLine     = i < text.size() && text[i] == L'\n';
        const auto withoutTitle = i == text.size() ? i : nextLine ? i + 1u : 0u;
        if (nextLine)
        {
            ++i;
            while (i < text.size() && ReferenceSpace(text[i]) && text[i] != L'\n')
                ++i;
        }
        if (i > afterDestination && i < text.size() && (text[i] == L'\'' || text[i] == L'"' || text[i] == L'('))
        {
            const auto closing = text[i] == L'(' ? L')' : text[i];
            result.titleFirst  = ++i;
            bool valid         = true;
            while (i < text.size() && text[i] != closing)
            {
                if ((closing == L')' && text[i] == L'(') || (text[i] == L'\n' && i + 1u < text.size() && text[i + 1u] == L'\n'))
                {
                    valid = false;
                    break;
                }
                if (text[i] == L'\\' && i + 1u < text.size())
                    ++i;
                ++i;
            }
            result.titleEnd = i;
            if (i == text.size())
                valid = false;
            if (valid)
            {
                ++i;
                while (i < text.size() && ReferenceSpace(text[i]) && text[i] != L'\n')
                    ++i;
                valid = i == text.size() || text[i] == L'\n';
            }
            if (valid)
            {
                result.end = i < text.size() ? i + 1u : i;
                return result;
            }
            if (! nextLine)
                return {};
        }
        result.titleFirst = result.titleEnd = 0u;
        result.end                          = withoutTitle;
        return result;
    }
    void References(std::size_t paragraph)
    {
        // Flatten only this bounded paragraph's prefix-stripped spelling, never
        // the document. The offset oracle keeps CRLF and container prefixes exact.
        const auto& original = nodes_[paragraph];
        if (original.lines.empty() || original.lines.front().source.first >= original.lines.front().source.last ||
            original.lines.front().source.first >= source_.size() || source_[original.lines.front().source.first] != L'[')
            return;
        std::wstring text(0u, L' ');
        std::vector<std::size_t> offsets(0u);
        for (const auto& line : original.lines)
        {
            AccountMarkdownWork(&MarkdownWorkCounts::referenceFlattenUnits, line.source.last - line.source.first);
            ::DxUi::Detail::Work().rich.markdownReferenceUnitsRead += line.source.last - line.source.first;
            for (auto i = line.source.first; i < line.source.last; ++i)
            {
                offsets.push_back(i);
                if (source_[i] == L'\r')
                {
                    text.push_back(L'\n');
                    if (i + 1u < line.source.last && source_[i + 1u] == L'\n')
                        ++i;
                }
                else
                    text.push_back(source_[i]);
            }
        }
        offsets.push_back(original.block.source.last);
        const auto parent  = original.parent;
        std::size_t cursor = 0, previous = MarkdownNoNode, lineCursor = 0u;
        const auto before           = previousSibling_[paragraph];
        const auto physicalBoundary = [&](std::size_t offset)
        {
            const auto& lines = nodes_[paragraph].lines;
            const auto line   = std::lower_bound(lines.begin(), lines.end(), offset, [](const auto& entry, auto value) { return entry.source.first < value; });
            return line != lines.begin() && line != lines.end() && line->source.first == offset ? std::prev(line)->source.last : offset;
        };
        while (cursor < text.size())
        {
            const auto reference = ReferenceAt(text, cursor);
            if (! reference.end)
                break;
            // Reference extraction splices before the paragraph rather than using Add's tail linkage.
            // It must still share the complete block/inline graph admission ceiling.
            if (nodes_.size() >= MarkdownSyntax::MaximumNodeRecords)
            {
                capacityExceeded_ = true;
                return;
            }
            const auto index = nodes_.size();
            nodes_.emplace_back();
            tails_.push_back(MarkdownNoNode);
            previousSibling_.push_back(previous == MarkdownNoNode ? before : previous);
            blank_.push_back(false);
            auto& node         = nodes_.back();
            node.parent        = parent;
            node.block.kind    = Kind::ReferenceDefinition;
            node.block.source  = {cursor ? physicalBoundary(offsets[cursor]) : nodes_[paragraph].block.source.first, physicalBoundary(offsets[reference.end])};
            node.block.content = node.block.source;
            node.label         = {offsets[reference.labelFirst], offsets[reference.labelEnd]};
            node.destination   = {offsets[reference.destinationFirst], offsets[reference.destinationEnd]};
            node.title         = {offsets[reference.titleFirst], offsets[reference.titleEnd]};
            while (lineCursor < nodes_[paragraph].lines.size() && nodes_[paragraph].lines[lineCursor].source.last <= node.block.source.first)
                ++lineCursor;
            while (lineCursor < nodes_[paragraph].lines.size() && nodes_[paragraph].lines[lineCursor].source.first < node.block.source.last)
            {
                auto line         = nodes_[paragraph].lines[lineCursor++];
                line.source.first = std::max(line.source.first, node.block.source.first);
                line.source.last  = std::min(line.source.last, node.block.source.last);
                node.lines.push_back(line);
            }
            if (previous != MarkdownNoNode)
                nodes_[previous].nextSibling = index;
            else if (before != MarkdownNoNode)
                nodes_[before].nextSibling = index;
            else
                nodes_[parent].firstChild = index;
            previous = index;
            cursor   = reference.end;
        }
        if (previous == MarkdownNoNode)
            return;
        if (cursor == text.size())
        {
            nodes_[previous].nextSibling = nodes_[paragraph].nextSibling;
            if (nodes_[paragraph].nextSibling != MarkdownNoNode)
                previousSibling_[nodes_[paragraph].nextSibling] = previous;
            if (tails_[parent] == paragraph)
                tails_[parent] = previous;
            // Retired staging slots are not exposed; compaction follows at EOF.
            nodes_[paragraph].parent = MarkdownNoNode;
        }
        else
        {
            nodes_[previous].nextSibling = paragraph;
            previousSibling_[paragraph]  = previous;
            auto& node                   = nodes_[paragraph];
            node.block.source.first      = physicalBoundary(offsets[cursor]);
            node.block.content.first     = offsets[cursor];
            const auto firstLine = std::find_if(node.lines.begin(), node.lines.end(), [&](const auto& line) { return line.source.last > offsets[cursor]; });
            node.lines.erase(node.lines.begin(), firstLine);
        }
    }

public:
    bool CapacityExceeded() const noexcept
    {
        return capacityExceeded_;
    }
    bool AdvanceTableCell()
    {
        if (! tableRow_)
            return false;
        auto& pending = *tableRow_;
        if (pending.column == pending.alignment.size())
        {
            tableRow_.reset();
            return true;
        }
        const auto column = pending.column++;
        const auto row    = pending.row;
        const auto end    = nodes_[row].block.content.last;
        const auto range  = column < pending.cells.size() ? pending.cells[column] : MarkdownRange{end, end};
        const auto cell   = Add(Kind::TableCell, row);
        if (cell == MarkdownNoNode)
            return true;
        nodes_[cell].alignment    = pending.alignment[column];
        nodes_[cell].tableHeader  = nodes_[row].tableHeader;
        nodes_[cell].block.source = nodes_[cell].block.content = range;
        nodes_[cell].lines.push_back({range, 0u});
        if (pending.column == pending.alignment.size())
            tableRow_.reset();
        return true;
    }
    MarkdownBlocks(std::wstring_view source,
                   MarkdownProfile profile,
                   std::vector<Detail::MarkdownNodeData>& nodes,
                   std::vector<MarkdownEmptyLine>& emptyLines,
                   MarkdownExtensions extensions,
                   std::optional<MarkdownSourceRegion> sourceRegion = std::nullopt,
                   bool emptyInlineRegion                           = false,
                   bool reserveLines                                = true)
        : source_(source),
          nodes_(nodes),
          emptyLines_(emptyLines),
          open_(0u),
          tails_(0u),
          previousSibling_(0u),
          blank_(0u),
          sourceRegion_(sourceRegion),
          emptyInlineRegion_(emptyInlineRegion),
          sourceProfile_(profile),
          extensions_(extensions)
    {
        // Reserve a physical-line upper bound once so old/new publications cannot
        // incur geometric empty-line vector growth peaks during replacement. CRLF
        // counts once. An incremental parser supplies the count instead (W7.2).
        if (reserveLines)
        {
            std::size_t physicalLines = 1u;
            for (std::size_t i = 0u; i < source.size(); ++i)
                if (source[i] == L'\r' || source[i] == L'\n')
                {
                    ++physicalLines;
                    if (source[i] == L'\r' && i + 1u < source.size() && source[i + 1u] == L'\n')
                        ++i;
                }
            emptyLines_.reserve(physicalLines);
        }
        Add(Kind::Document, MarkdownNoNode);
        nodes_[0].block.source  = {0u, source.size()};
        nodes_[0].block.content = nodes_[0].block.source;
        open_.push_back(0u);
    }
    void ReserveEmptyLines(std::size_t physicalLines)
    {
        emptyLines_.reserve(physicalLines);
    }
    // W7.2: a line starting here starts a top-level block exactly as it would with nothing open. Open containers do not
    // matter: a line that starts a top-level block matched none of them and closed them first. A document-level leaf or
    // table row does: the line could continue it, underline it or become its table header.
    bool StartsFresh() const noexcept
    {
        return ! sourceRegion_ && (open_.size() > 1u || (leaf_ == MarkdownNoNode && ! tableRow_));
    }
    bool CanImportClosedRoot() const noexcept
    {
        return ! sourceRegion_ && open_.size() == 1u && leaf_ == MarkdownNoNode && ! tableRow_;
    }
    bool CanImportNodeCount(std::size_t count) const noexcept
    {
        return count <= MarkdownSyntax::MaximumNodeRecords - nodes_.size();
    }
    std::size_t ImportClosedNode(const Detail::MarkdownNodeData& old, std::size_t parent, std::size_t oldFirst, std::size_t currentFirst)
    {
        const auto shift = [&](std::size_t at) noexcept { return currentFirst + (at - oldFirst); };
        const auto range = [&](MarkdownRange value) noexcept
        { return value.first == 0u && value.last == 0u ? value : MarkdownRange{shift(value.first), shift(value.last)}; };
        lineFirst_       = currentFirst;
        lineEnd_         = currentFirst + (old.block.source.last - oldFirst);
        const auto index = Add(old.block.kind, parent);
        if (index == MarkdownNoNode)
            return MarkdownNoNode;
        auto& node           = nodes_[index];
        node.block           = old.block;
        node.block.source    = {shift(old.block.source.first), shift(old.block.source.last)};
        node.block.content   = {shift(old.block.content.first), shift(old.block.content.last)};
        node.block.info      = range(old.block.info);
        node.label           = range(old.label);
        node.destination     = range(old.destination);
        node.title           = range(old.title);
        node.listStart       = old.listStart;
        node.contentIndent   = old.contentIndent;
        node.htmlType        = old.htmlType;
        node.listMarker      = old.listMarker;
        node.tight           = old.tight;
        node.alignment       = old.alignment;
        node.task            = old.task;
        node.tableHeader     = old.tableHeader;
        node.frontMatterKind = old.frontMatterKind;
        // Add constructed new parent/sibling links and an empty line vector.
        // Identity and inlines are rebuilt by the ordinary later passes.
        return index;
    }
    void ImportClosedLine(std::size_t node, const MarkdownContentLine& old, std::size_t oldFirst, std::size_t currentFirst)
    {
        nodes_[node].lines.push_back({{currentFirst + (old.source.first - oldFirst), currentFirst + (old.source.last - oldFirst)}, old.leadingSpaces});
    }
    void ImportClosedEmptyLine(const MarkdownEmptyLine& old, std::size_t owner, std::size_t oldFirst, std::size_t currentFirst)
    {
        emptyLines_.push_back({{currentFirst + (old.source.first - oldFirst), currentFirst + (old.source.last - oldFirst)},
                               currentFirst + (old.insertion - oldFirst),
                               owner,
                               old.indent});
    }
    // W7.2: a document-level blank line copied from the previous parse while nothing is open, exactly as Line records
    // it (owner document, the whole physical line, insertion before its line ending) without scanning it.
    void ImportDocumentBlankLine(const MarkdownEmptyLine& old, std::size_t oldFirst, std::size_t currentFirst)
    {
        const auto shift = [&](std::size_t at) noexcept { return currentFirst + (at - oldFirst); };
        lineFirst_       = shift(old.source.first);
        lineEnd_         = shift(old.source.last);
        lastOtherMarker_.fill(MarkdownNoNode);
        emptyLines_.push_back({{lineFirst_, lineEnd_}, shift(old.insertion), 0u, containerIndent_});
        blank_[0] = true;
        Extend();
    }
    void FinishClosedRoot(std::size_t end) noexcept
    {
        acceptedEnd_ = end;
        ++statistics_.reusedClosedRoots;
    }
    void ImportClosedRootParagraph(const Detail::MarkdownNodeData& old, std::size_t currentFirst)
    {
        if (! CanImportClosedRoot() || old.parent != 0u || old.block.kind != Kind::Paragraph || old.firstChild != MarkdownNoNode ||
            old.block.source.first > old.block.source.last)
            DxUi::Failure::FailContract(E_INVALIDARG);
        const auto oldFirst   = old.block.source.first;
        const auto shift      = [&](std::size_t position) { return currentFirst + (position - oldFirst); };
        const auto shiftRange = [&](MarkdownRange range)
        { return range.first == 0u && range.last == 0u ? range : MarkdownRange{shift(range.first), shift(range.last)}; };
        lineFirst_       = currentFirst;
        lineEnd_         = shift(old.block.source.last);
        const auto index = Add(Kind::Paragraph, 0u);
        if (index == MarkdownNoNode)
            return;
        auto copy          = old;
        copy.block.source  = shiftRange(copy.block.source);
        copy.block.content = shiftRange(copy.block.content);
        copy.block.info    = shiftRange(copy.block.info);
        copy.label         = shiftRange(copy.label);
        copy.destination   = shiftRange(copy.destination);
        copy.title         = shiftRange(copy.title);
        for (auto& line : copy.lines)
            line.source = shiftRange(line.source);
        copy.parent     = 0u;
        copy.firstChild = copy.nextSibling = copy.firstInline = MarkdownNoNode;
        nodes_[index]                                         = copy;
        acceptedEnd_                                          = lineEnd_;
        ++statistics_.reusedClosedRoots;
    }
    void Line(std::size_t first, std::size_t bodyEnd, std::size_t end)
    {
        lineFirst_ = first;
        lineEnd_   = end;
        // The editing envelope takes precedence over every grammar rule,
        // including its first line. Preserve the already open surrounding
        // containers, but never interpret typed fences, prefixes, definitions
        // or metadata inside the raw scope. A broken fence must stay repairable.
        if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::SourceEditor)
        {
            if (first < sourceRegion_->source.last)
            {
                Content(leaf_, Cursor{source_, first, bodyEnd}, bodyEnd);
                Extend();
                return;
            }
            CloseLeaf();
        }
        const bool startsSourceRegion = sourceRegion_ && ! sourceRegionStarted_ && sourceRegion_->source.first >= first &&
                                        (sourceRegion_->source.first < end || (sourceRegion_->source.first == end && end == source_.size() && bodyEnd == end));
        if (! startsSourceRegion && FrontMatterLine(first, bodyEnd, end))
            return;
        lastOtherMarker_.fill(MarkdownNoNode);
        constexpr wchar_t markers[] = {L'-', L'*', L'_'};
        for (auto offset = first; offset < bodyEnd; ++offset)
        {
            ++statistics_.prefixInspectionUnits;
            if (! Space(source_[offset]))
                for (std::size_t marker = 0u; marker < 3u; ++marker)
                    if (source_[offset] != markers[marker])
                        lastOtherMarker_[marker] = offset;
        }
        Cursor cursor{source_, first, bodyEnd};
        cursor.inspections     = &statistics_.prefixInspectionUnits;
        cursor.lastOtherMarker = &lastOtherMarker_;
        std::size_t matched    = 1u;
        for (; matched < open_.size(); ++matched)
        {
            const auto& node = nodes_[open_[matched]];
            if (node.block.kind == Kind::List)
                continue;
            if (node.block.kind == Kind::BlockQuote)
            {
                if (cursor.Indent() > 3u)
                    break;
                auto candidate = cursor;
                candidate.Trim();
                if (candidate.Peek() != L'>')
                    break;
                candidate.Take();
                if (Space(candidate.Peek()) && ! candidate.Empty())
                    candidate.Take();
                cursor = candidate;
            }
            else
            {
                if (cursor.Indent(node.contentIndent) >= node.contentIndent)
                    cursor.Spaces(node.contentIndent);
                else
                {
                    auto candidate = cursor;
                    candidate.Trim();
                    if (! candidate.Empty() || (node.firstChild == MarkdownNoNode && node.block.kind != Kind::FootnoteDefinition))
                        break;
                    cursor = candidate;
                }
            }
        }
        auto trimmed = cursor;
        trimmed.Trim();
        const bool empty     = trimmed.Empty();
        const bool paragraph = leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::Paragraph;
        if (matched < open_.size())
        {
            const auto marker = ListMarker(cursor);
            // Missing prefixes continue only an existing paragraph, and only
            // when this line cannot start an interrupting block in its own right.
            // The pinned GFM reference closes the unmatched quote before a
            // type-seven HTML block; CommonMark 0.31.2 keeps it lazy.
            const bool listSibling = marker.valid && matched > 1u && nodes_[open_[matched - 1u]].block.kind == Kind::List;
            const bool interrupts  = listSibling || Thematic(cursor) || HtmlStart(cursor, sourceProfile_ != MarkdownProfile::Gfm029) ||
                                     (cursor.Indent() <= 3u && trimmed.Peek() == L'>') || Atx(cursor) || Fence(cursor) || DisplayMathFence(cursor) ||
                                     FootnoteAt(cursor, true).valid || marker.valid;
            if (paragraph && ! empty && ! interrupts && ! startsSourceRegion)
            {
                Content(leaf_, trimmed, bodyEnd);
                Extend();
                return;
            }
            CloseLeaf();
            while (open_.size() > matched)
                PopContainer();
        }
        if (startsSourceRegion)
        {
            CloseLeaf();
            // Only containers whose prefixes matched this physical line can
            // own an opaque editor. A leftover list shell has no current item.
            while (nodes_[open_.back()].block.kind == Kind::List)
                PopContainer();
            StartSourceRegion(bodyEnd);
            return;
        }
        if (leaf_ != MarkdownNoNode)
        {
            auto& node = nodes_[leaf_];
            if (node.block.kind == Kind::FencedCode)
            {
                auto candidate    = cursor;
                const auto indent = candidate.Indent();
                candidate.Spaces(indent);
                if (node.block.fenceMarker == L'$' || node.block.fenceMarker == L'[')
                {
                    const auto delimiter = node.block.fenceMarker == L'$' ? std::wstring_view(L"$$") : std::wstring_view(L"\\]");
                    const auto rest      = candidate.Rest();
                    const bool closing   = indent <= 3u && rest.starts_with(delimiter) &&
                                           std::ranges::all_of(rest.substr(delimiter.size()), [](wchar_t c) { return c == L' ' || c == L'\t'; });
                    if (closing)
                    {
                        node.block.source.last  = end;
                        node.block.content.last = first;
                        node.block.closed       = true;
                        leaf_                   = MarkdownNoNode;
                    }
                    else
                    {
                        cursor.Spaces(std::min(cursor.Indent(), node.block.fenceIndent));
                        Content(leaf_, cursor, bodyEnd);
                    }
                    Extend();
                    return;
                }
                std::size_t count = 0u;
                while (! candidate.Empty() && candidate.Peek() == node.block.fenceMarker)
                {
                    ++count;
                    candidate.Take();
                }
                candidate.Trim();
                if (indent <= 3u && count >= node.block.fenceLength && candidate.Empty())
                {
                    node.block.source.last  = end;
                    node.block.content.last = first;
                    node.block.closed       = true;
                    leaf_                   = MarkdownNoNode;
                }
                else
                {
                    cursor.Spaces(std::min(cursor.Indent(), node.block.fenceIndent));
                    Content(leaf_, cursor, bodyEnd);
                }
                Extend();
                return;
            }
            if (node.block.kind == Kind::HtmlBlock)
            {
                if (node.htmlType >= 6u && empty)
                    CloseLeaf();
                else
                {
                    Content(leaf_, cursor, bodyEnd);
                    if (HtmlEnd(node.htmlType, cursor.Rest()))
                        leaf_ = MarkdownNoNode;
                    Extend();
                    return;
                }
            }
            if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::IndentedCode)
            {
                if (empty || cursor.Indent() >= 4u)
                {
                    cursor.Spaces(4u);
                    Content(leaf_, cursor, bodyEnd);
                    Extend();
                    return;
                }
                CloseLeaf();
            }
        }
        if (empty)
        {
            CloseLeaf();
            emptyLines_.push_back({{first, end}, bodyEnd, open_.back(), containerIndent_});
            blank_[open_.back()] = true;
            Extend();
            return;
        }
        if (leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::Table)
        {
            const auto marker = ListMarker(cursor);
            if (Thematic(cursor) || Atx(cursor) || Fence(cursor) || DisplayMathFence(cursor) || HtmlStart(cursor, false) ||
                (cursor.Indent() <= 3u && trimmed.Peek() == L'>') || marker.valid || FootnoteAt(cursor).valid)
                CloseLeaf();
            else
            {
                ContinueTable(trimmed);
                Extend();
                return;
            }
        }
        if (StartTable(cursor, bodyEnd) || capacityExceeded_)
        {
            Extend();
            return;
        }
        while (true)
        {
            trimmed = cursor;
            trimmed.Trim();
            if (cursor.Indent() <= 3u && trimmed.Peek() == L'>')
            {
                CloseLeaf();
                const auto quote = Add(Kind::BlockQuote, open_.back());
                if (quote == MarkdownNoNode)
                    return;
                open_.push_back(quote);
                ++containerIndent_;
                cursor = trimmed;
                cursor.Take();
                if (! cursor.Empty() && Space(cursor.Peek()))
                    cursor.Take();
                continue;
            }
            const auto marker      = ListMarker(cursor);
            const bool inParagraph = leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::Paragraph;
            if (marker.valid && ! Thematic(cursor) && (! inParagraph || (! marker.empty && (! marker.ordered || marker.start == 1u))))
            {
                CloseLeaf();
                auto parent = open_.back();
                if (nodes_[parent].block.kind != Kind::List || nodes_[parent].listMarker != marker.symbol)
                {
                    if (nodes_[parent].block.kind == Kind::List)
                    {
                        PopContainer();
                        parent = open_.back();
                    }
                    const auto list = Add(Kind::List, parent);
                    if (list == MarkdownNoNode)
                        return;
                    nodes_[list].listMarker = marker.symbol;
                    nodes_[list].listStart  = marker.ordered ? marker.start : 0u;
                    open_.push_back(list);
                }
                const auto list = open_.back();
                if (blank_[list] && nodes_[list].firstChild != MarkdownNoNode)
                    nodes_[list].tight = false;
                const auto item = Add(Kind::ListItem, list);
                if (item == MarkdownNoNode)
                    return;
                nodes_[item].block.info    = marker.source;
                nodes_[item].contentIndent = marker.indent;
                open_.push_back(item);
                ++containerIndent_;
                cursor = marker.content;
                continue;
            }
            if (nodes_[open_.back()].block.kind == Kind::List)
            {
                PopContainer();
                continue;
            }
            if (const auto note = FootnoteAt(cursor); note.valid)
            {
                CloseLeaf();
                const auto index = Add(Kind::FootnoteDefinition, open_.back());
                if (index == MarkdownNoNode)
                    return;
                nodes_[index].label         = note.label;
                nodes_[index].block.info    = note.marker;
                nodes_[index].block.content = {note.content.offset, end};
                nodes_[index].contentIndent = 4u;
                open_.push_back(index);
                ++activeFootnotes_;
                ++containerIndent_;
                cursor = note.content;
                continue;
            }
            break;
        }
        trimmed = cursor;
        trimmed.Trim();
        if (trimmed.Empty())
        {
            emptyLines_.push_back({{first, end}, bodyEnd, open_.back(), containerIndent_});
            Extend();
            return;
        }
        const bool continuing = leaf_ != MarkdownNoNode && nodes_[leaf_].block.kind == Kind::Paragraph;
        if (continuing)
        {
            if (const auto heading = Setext(cursor))
            {
                // Definitions precede setext interpretation; an all-definition
                // paragraph cannot turn the underline into a heading.
                References(leaf_);
                if (capacityExceeded_)
                    return;
                if (nodes_[leaf_].parent != MarkdownNoNode)
                {
                    nodes_[leaf_].block.kind        = Kind::SetextHeading;
                    nodes_[leaf_].block.heading     = heading;
                    nodes_[leaf_].block.source.last = end;
                    leaf_                           = MarkdownNoNode;
                    Extend();
                    return;
                }
                leaf_ = MarkdownNoNode;
            }
        }
        const auto indent = cursor.Indent();
        if (indent <= 3u)
        {
            const auto rest = trimmed.Rest();
            if (DisplayMathFence(cursor))
            {
                CloseLeaf();
                leaf_ = Add(Kind::FencedCode, open_.back());
                if (leaf_ == MarkdownNoNode)
                    return;
                auto& block       = nodes_[leaf_].block;
                block.fenceMarker = rest[0u] == L'$' ? L'$' : L'[';
                block.fenceLength = 2u;
                block.fenceIndent = indent;
                block.closed      = false;
                block.content     = {end, end};
                Extend();
                return;
            }
            const auto symbol = trimmed.Peek();
            std::size_t run   = 0;
            while (run < rest.size() && rest[run] == symbol)
                ++run;
            if (symbol == L'#' && run <= 6u && (run == rest.size() || Space(rest[run])))
            {
                CloseLeaf();
                const auto node = Add(Kind::AtxHeading, open_.back());
                if (node == MarkdownNoNode)
                    return;
                nodes_[node].block.heading = static_cast<unsigned>(run);
                for (std::size_t i = 0; i < run; ++i)
                    trimmed.Take();
                trimmed.Trim();
                auto last = bodyEnd;
                while (last > trimmed.offset && Space(source_[last - 1u]))
                    --last;
                auto hashes = last;
                while (hashes > trimmed.offset && source_[hashes - 1u] == L'#')
                    --hashes;
                if (hashes < last && (hashes == trimmed.offset || Space(source_[hashes - 1u])))
                {
                    last = hashes;
                    while (last > trimmed.offset && Space(source_[last - 1u]))
                        --last;
                }
                nodes_[node].block.content = {trimmed.offset, last};
                nodes_[node].lines.push_back({{trimmed.offset, last}, 0u});
                Extend();
                return;
            }
            if (Thematic(cursor))
            {
                CloseLeaf();
                Add(Kind::ThematicBreak, open_.back());
                Extend();
                return;
            }
            if ((symbol == L'`' || symbol == L'~') && run >= 3u && (symbol == L'~' || rest.substr(run).find(L'`') == std::wstring_view::npos))
            {
                CloseLeaf();
                leaf_ = Add(Kind::FencedCode, open_.back());
                if (leaf_ == MarkdownNoNode)
                    return;
                auto& block       = nodes_[leaf_].block;
                block.fenceMarker = symbol;
                block.fenceLength = run;
                block.fenceIndent = indent;
                block.closed      = false;
                block.content     = {end, end};
                auto infoFirst = trimmed.offset + run, infoLast = bodyEnd;
                while (infoFirst < infoLast && Space(source_[infoFirst]))
                    ++infoFirst;
                while (infoLast > infoFirst && Space(source_[infoLast - 1u]))
                    --infoLast;
                block.info = {infoFirst, infoLast};
                Extend();
                return;
            }
            if (const auto html = HtmlStart(cursor, leaf_ != MarkdownNoNode))
            {
                CloseLeaf();
                leaf_ = Add(Kind::HtmlBlock, open_.back());
                if (leaf_ == MarkdownNoNode)
                    return;
                nodes_[leaf_].htmlType = html;
                Content(leaf_, cursor, bodyEnd);
                if (HtmlEnd(html, cursor.Rest()))
                    leaf_ = MarkdownNoNode;
                Extend();
                return;
            }
        }
        if (leaf_ != MarkdownNoNode)
        {
            Content(leaf_, trimmed, bodyEnd);
            Extend();
            return;
        }
        if (indent >= 4u)
        {
            leaf_ = Add(Kind::IndentedCode, open_.back());
            if (leaf_ == MarkdownNoNode)
                return;
            cursor.Spaces(4u);
            Content(leaf_, cursor, bodyEnd);
        }
        else
        {
            leaf_ = Add(Kind::Paragraph, open_.back());
            if (leaf_ == MarkdownNoNode)
                return;
            Content(leaf_, trimmed, bodyEnd);
        }
        Extend();
    }
    void Finish()
    {
        if (emptyInlineRegion_ && source_.empty())
        {
            lineFirst_ = lineEnd_ = 0u;
            leaf_                 = Add(Kind::Paragraph, open_.back());
            if (leaf_ == MarkdownNoNode)
                return;
            Content(leaf_, Cursor{source_, 0u, 0u}, 0u);
            Extend();
        }
        if (sourceRegion_ && ! sourceRegionStarted_)
        {
            // Empty documents and the insertion line after a final EOL have
            // no Line event. Retain a real zero-span editable leaf at EOF.
            lineFirst_ = lineEnd_ = source_.size();
            StartSourceRegion(source_.size());
        }
        bool trailingInLeaf =
            leaf_ != MarkdownNoNode && nodes_[leaf_].block.content.last == source_.size() &&
            (nodes_[leaf_].block.kind == Kind::FencedCode || nodes_[leaf_].block.kind == Kind::IndentedCode || nodes_[leaf_].block.kind == Kind::HtmlBlock ||
             nodes_[leaf_].block.kind == Kind::FrontMatter || nodes_[leaf_].block.kind == Kind::SourceEditor);
        CloseLeaf();
        if (! emptyLines_.empty() && emptyLines_.back().source.last == source_.size() && emptyLines_.back().source.first < source_.size())
            trailingInLeaf = false;
        for (const auto container : open_)
        {
            nodes_[container].block.source.last = acceptedEnd_;
            if (nodes_[container].block.kind == Kind::FootnoteDefinition)
                nodes_[container].block.content.last = acceptedEnd_;
            ++statistics_.containerFinalizations;
        }
        // Reference extraction retires a staging paragraph only after its
        // replacements exist. Compact once; published indices never change.
        std::vector<std::size_t> remap(nodes_.size(), MarkdownNoNode);
        std::size_t count = 0;
        for (std::size_t i = 0; i < nodes_.size(); ++i)
            if (! i || nodes_[i].parent != MarkdownNoNode)
                remap[i] = count++;
        for (std::size_t i = 0; i < nodes_.size(); ++i)
        {
            if (remap[i] == MarkdownNoNode)
                continue;
            auto& node = nodes_[i];
            if (node.parent != MarkdownNoNode)
                node.parent = remap[node.parent];
            if (node.firstChild != MarkdownNoNode)
                node.firstChild = remap[node.firstChild];
            if (node.nextSibling != MarkdownNoNode)
                node.nextSibling = remap[node.nextSibling];
            if (remap[i] != i)
                nodes_[remap[i]] = node;
        }
        nodes_.resize(count);
        for (auto& line : emptyLines_)
            line.owner = remap[line.owner];
        // The final source insertion line is real even when no block node owns
        // text there. Do not copy code-body blank lines: Content handled those.
        if (! trailingInLeaf && (source_.empty() || source_.back() == L'\r' || source_.back() == L'\n'))
            emptyLines_.push_back({{source_.size(), source_.size()}, source_.size(), 0u, 0u});
    }
    MarkdownBlockStatistics Statistics() const noexcept
    {
        return statistics_;
    }
};
#pragma warning(pop)
} // namespace DxUi::RichText::Detail
