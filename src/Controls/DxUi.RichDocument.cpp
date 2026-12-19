#include "DxUi.TextElements.h"
#include "Support/WorkCounters.h"
#include <DxUi/Failure.h>
#include <DxUi/RichDocument.h>
#include <DxUi/RichRecords.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <variant>
#include <windows.h>

namespace DxUi::RichText
{
namespace
{
bool IsEditJoinAllowed(wchar_t before, wchar_t after) noexcept
{
    return ! (IsUtf16LeadSurrogate(before) && IsUtf16TrailSurrogate(after)) && ! (before == L'\r' && after == L'\n');
}
SourceResult Validate(std::wstring_view text) noexcept
{
    if (text.size() > Document::MaximumUnits)
        return SourceResult::CapacityExceeded;
    return IsValidSourceUtf16(text) ? SourceResult::Success : SourceResult::InvalidSource;
}
void RequireSuccess(SourceResult result)
{
    if (result != SourceResult::Success)
        Failure::FailContract(E_INVALIDARG);
}
} // namespace
bool IsValidSourceUtf16(std::wstring_view text) noexcept
{
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (IsUtf16LeadSurrogate(text[i]))
        {
            if (++i == text.size() || ! IsUtf16TrailSurrogate(text[i]))
                return false;
        }
        else if (IsUtf16TrailSurrogate(text[i]))
            return false;
    }
    return true;
}
bool IsValidUtf16(std::wstring_view text) noexcept
{
    return text.find(L'\0') == text.npos && IsValidSourceUtf16(text);
}
bool IsEditBoundary(std::wstring_view text, std::size_t offset) noexcept
{
    if (offset > text.size())
        return false;
    if (offset == 0 || offset == text.size())
        return true;
    return IsEditJoinAllowed(text[offset - 1], text[offset]);
}
// Text sequences over one contiguous buffer (plan item W7.1): owner is its first unit.
wchar_t Detail::ReadContiguousUnit(const void* owner, std::size_t index, std::size_t&) noexcept
{
    return static_cast<const wchar_t*>(owner)[index];
}
std::wstring_view Detail::SliceContiguous(const void* owner, std::size_t first, std::size_t last, std::wstring&, std::size_t&)
{
    return std::wstring_view(static_cast<const wchar_t*>(owner) + first, last - first);
}
bool Detail::PieceContiguous(const void* owner, std::size_t first, std::size_t last, std::wstring_view& view, std::size_t&) noexcept
{
    view = std::wstring_view(static_cast<const wchar_t*>(owner) + first, last - first);
    return true;
}
bool TextSequence::Equals(std::wstring_view text) const noexcept
{
    if (text.size() != _size)
        return false;
    for (std::size_t index = 0u; index < _size; ++index)
        if (_reader->unit(_owner, index, _hint) != text[index])
            return false;
    return true;
}
void TextSequence::CopyTo(std::wstring& output) const
{
    if (_size == 0u)
    {
        output.clear();
        return;
    }
    if (std::wstring_view view; _reader->piece(_owner, 0u, _size, view, _hint))
    {
        output.assign(view);
        return;
    }
    std::wstring buffer(0u, L' ');
    output.assign(Slice(0u, _size, buffer));
}
bool IsEditBoundary(const TextSequence& text, std::size_t offset) noexcept
{
    if (offset > text.size())
        return false;
    if (offset == 0u || offset == text.size())
        return true;
    return IsEditJoinAllowed(text[offset - 1u], text[offset]);
}
SourceResult TryDecodeUtf8(std::string_view bytes, std::wstring& output)
{
    Failure::Scope failureScope;
    if (bytes.empty())
    {
        output.clear();
        return SourceResult::Success;
    }
    if (bytes.size() > Document::MaximumUnits * 3u || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return SourceResult::CapacityExceeded;
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
    if (! length)
        return SourceResult::InvalidSource;
    // A UTF-16 unit needs at most three UTF-8 bytes; paired supplementary
    // scalars need four bytes for two units. Reject both bounds before allocation.
    if (static_cast<std::size_t>(length) > Document::MaximumUnits)
        return SourceResult::CapacityExceeded;
    std::wstring text(static_cast<std::size_t>(length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), static_cast<int>(bytes.size()), text.data(), length) != length)
        Failure::FailUnexpected();
    output.swap(text);
    return SourceResult::Success;
}
SourceResult TryEncodeUtf8(std::wstring_view text, std::string& output)
{
    Failure::Scope failureScope;
    const auto result = Validate(text);
    if (result != SourceResult::Success)
        return result;
    if (text.empty())
    {
        output.clear();
        return SourceResult::Success;
    }
    const auto length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (! length)
        Failure::FailUnexpected();
    std::string bytes(static_cast<std::size_t>(length), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), bytes.data(), length, nullptr, nullptr) != length)
        Failure::FailUnexpected();
    output.swap(bytes);
    return SourceResult::Success;
}
std::wstring DecodeUtf8(std::string_view bytes)
{
    Failure::Scope failureScope;
    std::wstring output(0u, L'\0');
    RequireSuccess(TryDecodeUtf8(bytes, output));
    return std::wstring(output);
}
std::string EncodeUtf8(std::wstring_view text)
{
    Failure::Scope failureScope;
    std::string output(0u, '\0');
    RequireSuccess(TryEncodeUtf8(text, output));
    return std::string(output);
}
struct SourceSnapshot::PieceTreeNode
{
    // Immutable B+ tree. Every non-root node has 16..32 entries; only the root
    // may be smaller. Exclusive cumulative ends index either pieces or children.
    // A splice copies the two boundary paths and reuses unaffected subtrees.
    using Pointer                          = std::shared_ptr<const PieceTreeNode>;
    static constexpr size_t MaximumEntries = 32u, MinimumEntries = MaximumEntries / 2u;
    static constexpr size_t BufferUnits = static_cast<size_t>(std::numeric_limits<std::uint16_t>::max()) + 1u;
    // At most one unit is left for the next buffer to preserve a scalar or CRLF.
    static constexpr size_t MaximumBuffers = 1u + (Document::MaximumUnits - 1u) / (BufferUnits - 1u);
    static_assert(MaximumEntries + MaximumBuffers + 1u <= MaximumEntries * 2u + 2u);
    struct LineSummary
    {
        size_t length{}, breaks{}, tail{};
        bool startsLf{}, endsCr{};
        void Append(const LineSummary& next) noexcept
        {
            if (! next.length)
                return;
            if (! length)
            {
                *this = next;
                return;
            }
            breaks += next.breaks - (endsCr && next.startsLf ? 1u : 0u);
            tail = next.breaks ? next.tail : tail + next.length;
            length += next.length;
            endsCr = next.endsCr;
        }
    };
    struct Buffer
    {
        explicit Buffer(std::wstring_view value) : text(value)
        {
            assert(text.size() <= BufferUnits);
            // Ordinary typed fragments need no extra allocation. Index each
            // immutable multiline buffer once; slices and history share it.
            for (size_t at = 0u; at < text.size(); ++at)
                if (text[at] == L'\r' || (text[at] == L'\n' && (! at || text[at - 1u] != L'\r')))
                {
                    if (! lineStarts)
                        lineStarts = std::make_unique<std::vector<std::uint16_t>>(0u);
                    lineStarts->push_back(static_cast<std::uint16_t>(at));
                }
        }
        Buffer(const Buffer&)            = delete;
        Buffer& operator=(const Buffer&) = delete;
        LineSummary Describe(size_t first, size_t length) const noexcept
        {
            if (! length)
                return {};
            LineSummary result{length, 0u, length, text[first] == L'\n', text[first + length - 1u] == L'\r'};
            if (! lineStarts)
                return result;
            const auto last      = first + length;
            const auto begin     = std::lower_bound(lineStarts->begin(), lineStarts->end(), first);
            const auto end       = std::lower_bound(begin, lineStarts->end(), last);
            const bool leadingLf = first && text[first] == L'\n' && text[first - 1u] == L'\r';
            result.breaks        = static_cast<size_t>(end - begin) + (leadingLf ? 1u : 0u);
            if (begin != end)
            {
                const auto position = static_cast<size_t>(*(end - 1));
                const auto after    = position + 1u + (text[position] == L'\r' && position + 1u < last && text[position + 1u] == L'\n' ? 1u : 0u);
                result.tail         = last - after;
            }
            else if (leadingLf)
                result.tail = length - 1u;
            return result;
        }
        std::wstring text;
        std::unique_ptr<std::vector<std::uint16_t>> lineStarts;
    };
    struct Fragment
    {
        std::shared_ptr<const Buffer> buffer;
        size_t bufferStart{}, length{};
    };
    struct Piece
    {
        std::shared_ptr<const Buffer> buffer;
        size_t bufferStart{}, sourceEnd{};
    };
    struct Child
    {
        Pointer node;
        size_t sourceEnd{};
    };
    using Leaves   = std::array<Piece, MaximumEntries>;
    using Branches = std::array<Child, MaximumEntries>;
    struct SpliceResult
    {
        Pointer first, second;
    };
    std::variant<Leaves, Branches> entries;
    size_t length{}, count{}, height{};
    LineSummary lines;

    explicit PieceTreeNode(std::span<const Fragment> fragments) : entries(Leaves{}), count(fragments.size())
    {
        auto& pieces = std::get<Leaves>(entries);
        for (size_t index = 0u; index < count; ++index)
        {
            length += fragments[index].length;
            pieces[index] = {fragments[index].buffer, fragments[index].bufferStart, length};
            lines.Append(fragments[index].buffer->Describe(fragments[index].bufferStart, fragments[index].length));
        }
    }
    explicit PieceTreeNode(std::span<const Pointer> children) : entries(Branches{}), count(children.size()), height(children.front()->height + 1u)
    {
        auto& branches = std::get<Branches>(entries);
        for (size_t index = 0u; index < count; ++index)
        {
            length += children[index]->length;
            branches[index] = {children[index], length};
            lines.Append(children[index]->lines);
        }
    }
    size_t EntryEnd(size_t index) const noexcept
    {
        return height ? std::get<Branches>(entries)[index].sourceEnd : std::get<Leaves>(entries)[index].sourceEnd;
    }
    size_t EntryStart(size_t index) const noexcept
    {
        return index ? EntryEnd(index - 1u) : 0u;
    }
    size_t FindEntry(size_t offset) const noexcept
    {
        size_t first = 0u, last = count;
        while (first < last)
        {
            const auto middle = first + (last - first) / 2u;
            if (EntryEnd(middle) <= offset)
                first = middle + 1u;
            else
                last = middle;
        }
        return first;
    }
    static LineSummary PrefixLines(const PieceTreeNode* node, size_t offset) noexcept
    {
        if (! node || ! offset)
            return {};
        if (offset >= node->length)
            return node->lines;
        LineSummary result;
        for (size_t index = 0u; index < node->count; ++index)
        {
            const auto first = node->EntryStart(index), last = node->EntryEnd(index);
            if (offset <= first)
                break;
            const auto prefixLength = (std::min)(offset, last) - first;
            if (node->height)
                result.Append(PrefixLines(std::get<Branches>(node->entries)[index].node.get(), prefixLength));
            else
            {
                const auto& piece = std::get<Leaves>(node->entries)[index];
                result.Append(piece.buffer->Describe(piece.bufferStart, prefixLength));
            }
            if (offset < last)
                break;
        }
        return result;
    }
    Fragment GetFragment(size_t index) const noexcept
    {
        const auto& piece = std::get<Leaves>(entries)[index];
        return {piece.buffer, piece.bufferStart, piece.sourceEnd - EntryStart(index)};
    }
    static void AppendCoalesced(std::array<Fragment, MaximumEntries * 2u + 2u>& fragments, size_t& used, Fragment fragment)
    {
        if (! fragment.length)
            return;
        if (used && fragments[used - 1u].buffer == fragment.buffer && fragments[used - 1u].bufferStart + fragments[used - 1u].length == fragment.bufferStart)
            fragments[used - 1u].length += fragment.length;
        else
            fragments[used++] = std::move(fragment);
    }
    static SpliceResult BuildLeaves(std::span<const Fragment> fragments)
    {
        if (fragments.empty())
            return {};
        if (fragments.size() <= MaximumEntries)
            return {std::make_shared<const PieceTreeNode>(fragments), {}};
        const auto split = fragments.size() / 2u;
        return {std::make_shared<const PieceTreeNode>(fragments.first(split)), std::make_shared<const PieceTreeNode>(fragments.subspan(split))};
    }
    static SpliceResult RebalanceSiblings(const Pointer& left, const Pointer& right)
    {
        if (! left->height)
        {
            std::array<Fragment, MaximumEntries * 2u + 2u> fragments;
            size_t used = 0u;
            for (const auto* node : {left.get(), right.get()})
                for (size_t index = 0u; index < node->count; ++index)
                    AppendCoalesced(fragments, used, node->GetFragment(index));
            return BuildLeaves({fragments.data(), used});
        }
        std::array<Pointer, MaximumEntries * 2u + 2u> children;
        size_t used = 0u;
        for (const auto* node : {left.get(), right.get()})
            for (size_t index = 0u; index < node->count; ++index)
                children[used++] = std::get<Branches>(node->entries)[index].node;
        // A boundary split can leave a one-child chain. Normalize the lower
        // level while merging its parents, rather than retaining an underfull
        // descendant inside an otherwise full new branch.
        return BuildBranches(children, used);
    }
    static SpliceResult BuildBranches(std::array<Pointer, MaximumEntries * 2u + 2u>& children, size_t used)
    {
        // Deletion may thin either boundary path. Merge/redistribute adjacent
        // siblings before publishing their parent, including lower-level chains.
        for (size_t index = 0u; used > 1u && index < used;)
        {
            if (children[index]->count >= MinimumEntries)
            {
                ++index;
                continue;
            }
            const auto left   = index ? index - 1u : 0u;
            const auto merged = RebalanceSiblings(children[left], children[left + 1u]);
            children[left]    = merged.first;
            if (merged.second)
                children[left + 1u] = merged.second;
            else
            {
                for (size_t move = left + 1u; move + 1u < used; ++move)
                    children[move] = std::move(children[move + 1u]);
                children[--used].reset();
            }
            index = left;
        }
        if (! used)
            return {};
        if (used <= MaximumEntries)
            return {std::make_shared<const PieceTreeNode>(std::span<const Pointer>(children.data(), used)), {}};
        const auto split = used / 2u;
        return {std::make_shared<const PieceTreeNode>(std::span<const Pointer>(children.data(), split)),
                std::make_shared<const PieceTreeNode>(std::span<const Pointer>(children.data() + split, used - split))};
    }
    static SpliceResult Splice(const Pointer& node, size_t first, size_t last, std::span<const Fragment> insertion)
    {
        if (! node)
            return BuildLeaves(insertion);
        if (! node->height)
        {
            // Both a split with a multi-buffer insertion and a sibling join fit.
            std::array<Fragment, MaximumEntries * 2u + 2u> fragments;
            size_t used = 0u;
            for (size_t index = 0u; index < node->count; ++index)
            {
                const auto begin = node->EntryStart(index), end = node->EntryEnd(index);
                if (begin >= first)
                    break;
                auto piece   = node->GetFragment(index);
                piece.length = std::min(first, end) - begin;
                AppendCoalesced(fragments, used, std::move(piece));
            }
            for (const auto& fragment : insertion)
                AppendCoalesced(fragments, used, fragment);
            for (auto index = node->FindEntry(last); index < node->count; ++index)
            {
                const auto begin = node->EntryStart(index), end = node->EntryEnd(index);
                const auto offset = std::max(last, begin) - begin;
                auto piece        = node->GetFragment(index);
                piece.bufferStart += offset;
                piece.length = end - begin - offset;
                AppendCoalesced(fragments, used, std::move(piece));
            }
            return BuildLeaves({fragments.data(), used});
        }
        std::array<Pointer, MaximumEntries * 2u + 2u> children;
        size_t used          = 0u;
        const auto anchor    = first == node->length ? node->count - 1u : node->FindEntry(first);
        const auto& branches = std::get<Branches>(node->entries);
        for (size_t index = 0u; index < node->count; ++index)
        {
            const auto begin = node->EntryStart(index), end = node->EntryEnd(index);
            if (index != anchor && (end <= first || begin >= last))
                children[used++] = branches[index].node;
            else if (index == anchor || first > begin || last < end)
            {
                const auto relativeFirst = first > begin ? std::min(first - begin, end - begin) : 0u;
                const auto relativeLast  = last > begin ? std::min(last - begin, end - begin) : 0u;
                const auto replacement   = Splice(branches[index].node, relativeFirst, relativeLast, index == anchor ? insertion : std::span<const Fragment>{});
                if (replacement.first)
                    children[used++] = replacement.first;
                if (replacement.second)
                    children[used++] = replacement.second;
            }
            // Fully removed middle subtrees need no traversal or new nodes.
        }
        return BuildBranches(children, used);
    }
    static Pointer ReplaceRange(const Pointer& root, size_t first, size_t last, std::span<const Fragment> insertion)
    {
        // Replacing the entire revision needs no surviving boundary paths.
        // Avoid creating a temporary chain that would immediately collapse.
        if (! root || (first == 0u && last == root->length))
            return BuildLeaves(insertion).first;
        auto result  = Splice(root, first, last, insertion);
        Pointer next = result.first;
        if (result.second)
        {
            const std::array<Pointer, 2u> children{result.first, result.second};
            next = std::make_shared<const PieceTreeNode>(std::span<const Pointer>(children));
        }
        // Preserve equal heights during recursion; collapse root-only chains
        // after the complete splice so repeated cuts cannot grow tree height.
        while (next && next->height && next->count == 1u)
            next = std::get<Branches>(next->entries)[0].node;
        return next;
    }
    static Pointer ReplaceText(const Pointer& root, size_t first, size_t last, std::wstring_view text)
    {
        if (text.empty())
            return ReplaceRange(root, first, last, {});
        if (text.size() <= BufferUnits)
        {
            const Fragment fragment{std::make_shared<const Buffer>(text), 0u, text.size()};
            return ReplaceRange(root, first, last, std::span<const Fragment>(&fragment, 1u));
        }
        std::array<Fragment, MaximumBuffers> fragments;
        size_t used{};
        while (! text.empty())
        {
            auto units = (std::min)(BufferUnits, text.size());
            if (! IsEditBoundary(text, units))
                --units;
            fragments[used++] = {std::make_shared<const Buffer>(text.substr(0u, units)), 0u, units};
            text.remove_prefix(units);
        }
        return ReplaceRange(root, first, last, {fragments.data(), used});
    }
    template <typename Visitor> static bool VisitRange(const PieceTreeNode* node, size_t first, size_t last, Visitor&& visitor)
    {
        if (first == last)
            return true;
        for (auto index = node->FindEntry(first); index < node->count; ++index)
        {
            const auto begin = node->EntryStart(index), end = node->EntryEnd(index);
            const auto left = std::max(first, begin), right = std::min(last, end);
            if (node->height)
            {
                if (! VisitRange(std::get<Branches>(node->entries)[index].node.get(), left - begin, right - begin, visitor))
                    return false;
            }
            else
            {
                const auto& piece = std::get<Leaves>(node->entries)[index];
                if (! visitor(std::wstring_view(piece.buffer->text).substr(piece.bufferStart + left - begin, right - left)))
                    return false;
            }
            if (end >= last)
                break;
        }
        return true;
    }
    template <typename Visitor> static bool VisitRangeReverse(const PieceTreeNode* node, size_t first, size_t last, Visitor&& visitor)
    {
        if (first == last)
            return true;
        for (auto next = node->FindEntry(last - 1u) + 1u; next > 0u;)
        {
            const auto index = --next;
            const auto begin = node->EntryStart(index), end = node->EntryEnd(index);
            const auto left = std::max(first, begin), right = std::min(last, end);
            if (node->height)
            {
                if (! VisitRangeReverse(std::get<Branches>(node->entries)[index].node.get(), left - begin, right - begin, visitor))
                    return false;
            }
            else
            {
                const auto& piece = std::get<Leaves>(node->entries)[index];
                if (! visitor(std::wstring_view(piece.buffer->text).substr(piece.bufferStart + left - begin, right - left)))
                    return false;
            }
            if (begin <= first)
                break;
        }
        return true;
    }
};

namespace
{
struct SnapshotEdit
{
    std::uint64_t previousIdentity{}, currentIdentity{};
    size_t begin{}, previousEnd{}, currentEnd{};
};
struct SnapshotEditPage
{
    static constexpr size_t Capacity = 32u;
    std::array<SnapshotEdit, Capacity> entries{};
};
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
struct SnapshotLineage
{
    std::atomic<std::uint64_t> nextIdentity{1u};
    // Counting only (Support/WorkCounters.h): whether this lineage is a RichTextEditor's own source document, so a copy of
    // it counts as rich.documentFlattens and any other Document's (a code-fence line number, a label) as
    // rich.otherDocumentFlattens. Set on the owner thread, read by any thread that slices a snapshot.
    std::atomic<bool> editorSource{false};
    std::uint64_t AllocateIdentity()
    {
        auto value = nextIdentity.load(std::memory_order_relaxed);
        do
        {
            if (value == std::numeric_limits<std::uint64_t>::max())
                Failure::FailContract(HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW));
        } while (! nextIdentity.compare_exchange_weak(value, value + 1u, std::memory_order_relaxed));
        return value;
    }
};
#pragma warning(pop)
} // namespace
struct SourceSnapshot::Revision
{
    using Pointer = std::shared_ptr<const Revision>;
    std::shared_ptr<const PieceTreeNode> root;
    std::shared_ptr<SnapshotLineage> lineage;
    std::uint64_t identity{};
    // Sealed pages contain numeric edits only: no source root or page chain.
    // Three pages plus the active 1..32 edits retain a bounded 97..128 window.
    std::array<std::shared_ptr<const SnapshotEditPage>, 3u> sealed;
    SnapshotEditPage active;
    size_t activeCount{};
    Revision(std::shared_ptr<const PieceTreeNode> tree, const Revision* previous, size_t begin, size_t previousEnd, size_t currentEnd)
        : root(std::move(tree)),
          lineage(previous ? previous->lineage : std::make_shared<SnapshotLineage>()),
          identity(lineage->AllocateIdentity())
    {
        if (! previous)
            return; // Reset starts an unrelated lineage, including empty source.
        sealed = previous->sealed;
        if (previous->activeCount == SnapshotEditPage::Capacity)
        {
            auto completed = std::make_shared<const SnapshotEditPage>(previous->active);
            sealed[0]      = std::move(sealed[1]);
            sealed[1]      = std::move(sealed[2]);
            sealed[2]      = std::move(completed);
        }
        else
        {
            active      = previous->active;
            activeCount = previous->activeCount;
        }
        active.entries[activeCount++] = {previous->identity, identity, begin, previousEnd, currentEnd};
    }
    size_t CopyNewestEdits(std::span<SnapshotEdit> output) const noexcept
    {
        size_t used = 0u;
        for (size_t index = activeCount; index > 0u && used < output.size(); --index)
            output[used++] = active.entries[index - 1u];
        for (size_t page = sealed.size(); page > 0u; --page)
            if (sealed[page - 1u])
                for (size_t index = SnapshotEditPage::Capacity; index > 0u && used < output.size(); --index)
                    output[used++] = sealed[page - 1u]->entries[index - 1u];
        return used;
    }
};

SourceSnapshot::SourceSnapshot() noexcept = default;
const SourceSnapshot::PieceTreeNode* SourceSnapshot::RootNode() const noexcept
{
    return _state ? _state->root.get() : nullptr;
}
std::size_t SourceSnapshot::Length() const noexcept
{
    const auto* root = RootNode();
    return root ? root->length : 0u;
}
bool SourceSnapshot::MatchesText(std::wstring_view text) const noexcept
{
    if (! _state || text.size() != Length())
        return false;
    std::size_t offset{};
    return PieceTreeNode::VisitRange(RootNode(),
                                     0u,
                                     text.size(),
                                     [&](std::wstring_view fragment) noexcept
    {
        if (text.substr(offset, fragment.size()) != fragment)
            return false;
        offset += fragment.size();
        return true;
    });
}
bool SourceSnapshot::MatchesText(const TextSequence& text) const noexcept
{
    if (! _state || text.size() != Length())
        return false;
    std::size_t offset{};
    return PieceTreeNode::VisitRange(RootNode(),
                                     0u,
                                     text.size(),
                                     [&](std::wstring_view fragment) noexcept
    {
        for (const auto unit : fragment)
            if (text[offset++] != unit)
                return false;
        return true;
    });
}
std::wstring SourceSnapshot::Text() const
{
    Failure::Scope failureScope;
    return Slice(0u, Length());
}
wchar_t SourceSnapshot::CharacterAt(std::size_t offset) const noexcept
{
    auto* node = RootNode();
    if (! node || offset >= node->length)
        return L'\0';
    while (node->height)
    {
        const auto index = node->FindEntry(offset);
        offset -= node->EntryStart(index);
        node = std::get<PieceTreeNode::Branches>(node->entries)[index].node.get();
    }
    const auto index  = node->FindEntry(offset);
    const auto& piece = std::get<PieceTreeNode::Leaves>(node->entries)[index];
    return piece.buffer->text[piece.bufferStart + offset - node->EntryStart(index)];
}
bool SourceSnapshot::IsBoundary(std::size_t offset) const noexcept
{
    if (offset > Length())
        return false;
    if (! offset || offset == Length())
        return true;
    return IsEditJoinAllowed(CharacterAt(offset - 1u), CharacterAt(offset));
}
std::optional<SourceLocation> SourceSnapshot::LocationAt(std::size_t offset) const noexcept
{
    if (! _state || ! IsBoundary(offset))
        return std::nullopt;
    const auto summary = PieceTreeNode::PrefixLines(RootNode(), offset);
    return SourceLocation{summary.breaks, summary.tail};
}
void SourceSnapshot::NoteSliceCopy(std::size_t units, bool whole) const noexcept
{
    auto& work = ::DxUi::Detail::Work().rich;
    if (_state && _state->lineage->editorSource.load(std::memory_order_relaxed))
    {
        work.documentBytesCopied += units * sizeof(wchar_t);
        work.documentFlattens += whole ? 1u : 0u;
    }
    else
    {
        work.otherDocumentBytesCopied += units * sizeof(wchar_t);
        work.otherDocumentFlattens += whole ? 1u : 0u;
    }
}
SourceResult SourceSnapshot::TrySlice(std::size_t first, std::size_t last, std::wstring& output) const
{
    Failure::Scope failureScope;
    if (first > last || ! IsBoundary(first) || ! IsBoundary(last))
        return SourceResult::InvalidRange;
    // The size constructor can propagate Debug STL proxy allocation failure;
    // the default constructor allocates that proxy inside a noexcept path.
    std::wstring result(0u, L'\0');
    result.reserve(last - first);
    NoteSliceCopy(last - first, first == 0u && last == Length() && last != 0u);
    PieceTreeNode::VisitRange(RootNode(),
                              first,
                              last,
                              [&](std::wstring_view fragment)
    {
        result.append(fragment);
        return true;
    });
    output.swap(result);
    return SourceResult::Success;
}
std::wstring SourceSnapshot::Slice(std::size_t first, std::size_t last) const
{
    Failure::Scope failureScope;
    std::wstring output(0u, L'\0');
    RequireSuccess(TrySlice(first, last, output));
    NoteSliceCopy(output.size(), false);
    return std::wstring(output);
}
wchar_t SourceSnapshot::UnitAt(std::size_t offset) const noexcept
{
    return CharacterAt(offset);
}
std::optional<std::size_t> SourceSnapshot::LineStart(std::size_t line) const noexcept
{
    const auto* root = RootNode();
    if (! _state)
        return std::nullopt;
    if (! line)
        return 0u;
    if (! root || root->lines.breaks < line)
        return std::nullopt;
    // Prefix break counts only grow with the offset. The smallest offset whose prefix holds `line` breaks ends with the
    // line's break unit, or with the CR of a CRLF pair, whose LF then also belongs to the break.
    std::size_t low = 1u, high = root->length;
    while (low < high)
    {
        const auto middle = low + (high - low) / 2u;
        if (PieceTreeNode::PrefixLines(root, middle).breaks >= line)
            high = middle;
        else
            low = middle + 1u;
    }
    if (low < root->length && CharacterAt(low - 1u) == L'\r' && CharacterAt(low) == L'\n')
        ++low;
    return low;
}
SourceChangeRange SourceSnapshot::ChangedRangeFrom(const SourceSnapshot& previous) const noexcept
{
    const auto previousLength = previous.Length(), currentLength = Length();
    if (_state == previous._state || (! previousLength && ! currentLength))
        return {SourceChangeKind::Unchanged, 0u, 0u, 0u};
    const SourceChangeRange fallback{SourceChangeKind::FullReplacement, 0u, previousLength, currentLength};
    if (! _state || ! previous._state || _state->lineage != previous._state->lineage)
        return fallback;
    constexpr size_t maximumEdits = SnapshotEditPage::Capacity * 4u;
    std::array<SnapshotEdit, maximumEdits> currentEdits{}, previousEdits{};
    const auto currentCount  = _state->CopyNewestEdits(currentEdits);
    const auto previousCount = previous._state->CopyNewestEdits(previousEdits);
    size_t currentSteps = 0u, previousSteps = 0u;
    bool found = false;
    // Numeric ancestry survives expired transient preview objects without
    // retaining their source buffers. Search is bounded to two small windows.
    for (size_t oldStep = 0u; oldStep <= previousCount && ! found; ++oldStep)
    {
        const auto oldIdentity = oldStep ? previousEdits[oldStep - 1u].previousIdentity : previous._state->identity;
        for (size_t newStep = 0u; newStep <= currentCount; ++newStep)
        {
            const auto newIdentity = newStep ? currentEdits[newStep - 1u].previousIdentity : _state->identity;
            if (oldIdentity == newIdentity)
            {
                previousSteps = oldStep;
                currentSteps  = newStep;
                found         = true;
                break;
            }
        }
    }
    if (! found)
        return fallback;
    size_t begin = 0u, previousEnd = 0u;
    bool hasEdit       = false;
    const auto mapBack = [](size_t position, const SnapshotEdit& edit, bool trailing) noexcept
    {
        if (position < edit.begin)
            return position;
        if (position > edit.currentEnd)
            return position - edit.currentEnd + edit.previousEnd;
        return trailing ? edit.previousEnd : edit.begin;
    };
    const auto accumulate = [&](const SnapshotEdit& edit) noexcept
    {
        if (! hasEdit)
        {
            begin       = edit.begin;
            previousEnd = edit.previousEnd;
            hasEdit     = true;
        }
        else
        {
            begin       = std::min(mapBack(begin, edit, false), edit.begin);
            previousEnd = std::max(mapBack(previousEnd, edit, true), edit.previousEnd);
        }
    };
    // Walk the combined previous -> ancestor -> current script backwards.
    for (size_t index = 0u; index < currentSteps; ++index)
        accumulate(currentEdits[index]);
    for (size_t index = previousSteps; index > 0u; --index)
    {
        auto inverse = previousEdits[index - 1u];
        std::swap(inverse.previousEnd, inverse.currentEnd);
        accumulate(inverse);
    }
    if (! hasEdit || previousEnd > previousLength)
        return fallback;
    const auto suffixLength = previousLength - previousEnd;
    if (suffixLength > currentLength)
        return fallback;
    auto currentEnd = currentLength - suffixLength;
    if (begin > previousEnd || begin > currentEnd)
        return fallback;
    // Raw deltas can meet inside a newly joined CRLF. Expand matching unchanged
    // context in both coordinate spaces so callers can safely use Slice.
    while (begin && (! previous.IsBoundary(begin) || ! IsBoundary(begin)))
        --begin;
    while (previousEnd < previousLength && currentEnd < currentLength && (! previous.IsBoundary(previousEnd) || ! IsBoundary(currentEnd)))
    {
        ++previousEnd;
        ++currentEnd;
    }
    if (! previous.IsBoundary(previousEnd) || ! IsBoundary(currentEnd))
        return fallback;
    return {SourceChangeKind::TrackedEdits, begin, previousEnd, currentEnd};
}

Document::Document(std::wstring_view text)
{
    Reset(text);
}
void Document::CountAsEditorSource() noexcept
{
    _editorSource = true;
    if (_source._state)
        _source._state->lineage->editorSource.store(true, std::memory_order_relaxed);
}
bool Document::AdoptReadOnlySourceSnapshot(const SourceSnapshot& source, Selection selection) noexcept
{
    if (! source._state || ! source.IsBoundary(selection.anchor) || ! source.IsBoundary(selection.caret))
        return false;
    if (_source.IsSameRevision(source))
    {
        if (_selection != selection)
            ++_selectionEpoch;
        _selection = selection; // Same-text selection updates match SetSelection and preserve local revision/history.
        return true;
    }
    if (_revision == std::numeric_limits<std::uint64_t>::max())
        return false;
    _source = source;
    if (_editorSource)
        _source._state->lineage->editorSource.store(true, std::memory_order_relaxed);
    _selection = selection;
    _transientEntry.reset();
    _undo.Clear();
    _redo.Clear();
    ++_revision; // Local Document revisions remain independent of the source Document.
    return true;
}
SourceResult Document::TryReset(std::wstring_view text)
{
    Failure::Scope failureScope;
    const auto result = Validate(text);
    if (result != SourceResult::Success)
        return result;
    auto root = SourceSnapshot::PieceTreeNode::ReplaceText({}, 0u, 0u, text);
    SourceSnapshot next(std::make_shared<const SourceSnapshot::Revision>(std::move(root), nullptr, 0u, 0u, 0u));
    _source = std::move(next);
    if (_editorSource)
        _source._state->lineage->editorSource.store(true, std::memory_order_relaxed);
    _selection = {};
    _transientEntry.reset();
    _undo.Clear();
    _redo.Clear();
    ++_revision;
    return SourceResult::Success;
}
SourceResult Document::TrySetSelection(Selection selection) noexcept
{
    if (! _source.IsBoundary(selection.anchor) || ! _source.IsBoundary(selection.caret))
        return SourceResult::InvalidRange;
    _selection = selection;
    ++_selectionEpoch;
    return SourceResult::Success;
}
void Document::Reset(std::wstring_view text)
{
    Failure::Scope failureScope;
    RequireSuccess(TryReset(text));
}
void Document::SetSelection(Selection selection)
{
    RequireSuccess(TrySetSelection(selection));
}
Document::HistoryRing::HistoryRing(HistoryRing&& other) : entries(0u)
{
    entries.swap(other.entries);
    first = std::exchange(other.first, size_t{});
    count = std::exchange(other.count, size_t{});
}
Document::HistoryRing& Document::HistoryRing::operator=(HistoryRing&& other) noexcept
{
    if (this != &other)
    {
        Clear();
        entries.swap(other.entries);
        first = std::exchange(other.first, size_t{});
        count = std::exchange(other.count, size_t{});
    }
    return *this;
}
void Document::HistoryRing::PreparePush()
{
    if (entries.empty())
        entries.resize(MaximumHistory);
}
void Document::HistoryRing::Push(History entry) noexcept
{
    static_assert(std::is_nothrow_move_assignable_v<History>);
    static_assert(std::is_nothrow_move_constructible_v<History>);
    static_assert(std::is_nothrow_copy_constructible_v<History>);
    const auto index = (first + count) % MaximumHistory;
    entries[index]   = std::move(entry);
    if (count == MaximumHistory)
        first = (first + 1u) % MaximumHistory;
    else
        ++count;
}
Document::History Document::HistoryRing::TakeBack() noexcept
{
    const auto index = (first + count - 1u) % MaximumHistory;
    auto result      = std::move(entries[index]);
    entries[index]   = History{};
    if (! --count)
        first = 0u;
    return result;
}
void Document::HistoryRing::Clear() noexcept
{
    while (count)
        static_cast<void>(TakeBack());
}
bool Document::Replace(std::size_t begin, std::size_t end, std::wstring_view text, Selection after)
{
    Failure::Scope failureScope;
    return ReplaceImpl(begin, end, text, after, true);
}
SourceResult Document::TryReplace(std::size_t begin, std::size_t end, std::wstring_view text, Selection after, bool& changed)
{
    Failure::Scope failureScope;
    return TryReplaceImpl(begin, end, text, after, true, false, changed);
}
SourceResult Document::TryReplaceTransient(std::wstring_view text, Selection selection, bool& changed)
{
    Failure::Scope failureScope;
    const auto entry         = _transientEntry ? *_transientEntry : History{_source, _selection};
    const bool restoresEntry = entry.source.MatchesText(text);
    const auto result        = TryReplaceWholeTextImpl(text, selection, false, changed);
    if (result != SourceResult::Success)
        return result;
    if (restoresEntry)
        _transientEntry.reset();
    else if (changed && ! _transientEntry)
        _transientEntry.emplace(entry);
    return SourceResult::Success;
}
bool Document::ReplaceTransient(std::wstring_view text, Selection selection)
{
    Failure::Scope failureScope;
    bool changed = false;
    RequireSuccess(TryReplaceTransient(text, selection, changed));
    return changed;
}
SourceResult Document::TryReplaceWholeText(std::wstring_view text, Selection selection, bool& changed)
{
    Failure::Scope failureScope;
    return TryReplaceWholeTextImpl(text, selection, true, changed);
}
bool Document::ReplaceWholeText(std::wstring_view text, Selection selection)
{
    Failure::Scope failureScope;
    return ReplaceWholeTextImpl(text, selection, true);
}
bool Document::ReplaceWholeTextImpl(std::wstring_view text, Selection selection, bool recordHistory)
{
    bool changed = false;
    RequireSuccess(TryReplaceWholeTextImpl(text, selection, recordHistory, changed));
    return changed;
}
SourceResult Document::TryReplaceWholeTextImpl(std::wstring_view text, Selection selection, bool recordHistory, bool& changed)
{
    changed           = false;
    const auto result = Validate(text);
    if (result != SourceResult::Success)
        return result;
    const auto length      = Length();
    const auto commonLimit = std::min(length, text.size());
    size_t prefix          = 0u;
    SourceSnapshot::PieceTreeNode::VisitRange(_source.RootNode(),
                                              0u,
                                              commonLimit,
                                              [&](std::wstring_view fragment)
    {
        if (fragment == text.substr(prefix, fragment.size()))
        {
            prefix += fragment.size();
            return true;
        }
        const auto mismatch = std::mismatch(fragment.begin(), fragment.end(), text.begin() + static_cast<std::ptrdiff_t>(prefix));
        const auto matched  = static_cast<size_t>(mismatch.first - fragment.begin());
        prefix += matched;
        return matched == fragment.size();
    });
    while (prefix && (! _source.IsBoundary(prefix) || ! IsEditBoundary(text, prefix)))
        --prefix;
    size_t suffix          = 0u;
    const auto suffixLimit = commonLimit - prefix;
    SourceSnapshot::PieceTreeNode::VisitRangeReverse(_source.RootNode(),
                                                     length - suffixLimit,
                                                     length,
                                                     [&](std::wstring_view fragment)
    {
        if (fragment == text.substr(text.size() - suffix - fragment.size(), fragment.size()))
        {
            suffix += fragment.size();
            return true;
        }
        const auto targetEnd = text.begin() + static_cast<std::ptrdiff_t>(text.size() - suffix);
        const auto mismatch  = std::mismatch(fragment.rbegin(), fragment.rend(), std::make_reverse_iterator(targetEnd));
        const auto matched   = static_cast<size_t>(mismatch.first - fragment.rbegin());
        suffix += matched;
        return matched == fragment.size();
    });
    while (suffix && (! _source.IsBoundary(length - suffix) || ! IsEditBoundary(text, text.size() - suffix)))
        --suffix;
    // The OS supplies complete text for previews and notifying commits. Retain
    // only the changed interval; untouched buffers/paths and useful incremental
    // metadata stay shared. The caller chooses ordinary or transient history.
    return TryReplaceImpl(prefix, length - suffix, text.substr(prefix, text.size() - prefix - suffix), selection, recordHistory, false, changed);
}

bool Document::ReplaceImpl(std::size_t begin, std::size_t end, std::wstring_view text, Selection after, bool recordHistory, bool coalesceHistory)
{
    bool changed = false;
    RequireSuccess(TryReplaceImpl(begin, end, text, after, recordHistory, coalesceHistory, changed));
    return changed;
}
SourceResult Document::TryReplaceImpl(
    std::size_t begin, std::size_t end, std::wstring_view text, Selection after, bool recordHistory, bool coalesceHistory, bool& changed)
{
    changed           = false;
    const auto result = Validate(text);
    if (result != SourceResult::Success)
        return result;
    const auto length = _source.Length();
    if (begin > end || ! _source.IsBoundary(begin) || ! _source.IsBoundary(end))
        return SourceResult::InvalidRange;
    if (text.size() > MaximumUnits - (length - (end - begin)))
        return SourceResult::CapacityExceeded;
    const auto resultingLength = length - (end - begin) + text.size();
    const auto insertedEnd     = begin + text.size();
    const auto futureCharacter = [&](size_t offset) noexcept
    {
        if (offset < begin)
            return _source.CharacterAt(offset);
        if (offset < insertedEnd)
            return text[offset - begin];
        return _source.CharacterAt(end + offset - insertedEnd);
    };
    const auto validFutureBoundary = [&](size_t offset) noexcept
    {
        if (offset > resultingLength)
            return false;
        return ! offset || offset == resultingLength || IsEditJoinAllowed(futureCharacter(offset - 1u), futureCharacter(offset));
    };
    // Inspect the virtual prefix/insertion/suffix join before any storage or
    // history allocation. These checks include newly formed cross-piece CRLF.
    if (! validFutureBoundary(after.anchor) || ! validFutureBoundary(after.caret))
        return SourceResult::InvalidRange;
    bool equal      = end - begin == text.size();
    size_t compared = 0u;
    if (equal)
        SourceSnapshot::PieceTreeNode::VisitRange(_source.RootNode(),
                                                  begin,
                                                  end,
                                                  [&](std::wstring_view fragment)
        {
            equal = fragment == std::wstring_view(text).substr(compared, fragment.size());
            compared += fragment.size();
            return equal;
        });
    if (equal)
    {
        if (_selection != after)
            ++_selectionEpoch;
        _selection = after;
        return SourceResult::Success;
    }
    const auto root = _source._state ? _source._state->root : nullptr;
    auto nextRoot   = SourceSnapshot::PieceTreeNode::ReplaceText(root, begin, end, text);
    SourceSnapshot candidate(std::make_shared<const SourceSnapshot::Revision>(std::move(nextRoot), _source._state.get(), begin, end, insertedEnd));
    if (recordHistory && (! coalesceHistory || _transientEntry))
        _undo.PreparePush(); // Fallible allocation precedes the source commit.
    if (recordHistory && (! coalesceHistory || _transientEntry))
        _undo.Push(_transientEntry ? *_transientEntry : History{_source, _selection});
    _source = std::move(candidate);
    if (recordHistory)
    {
        _redo.Clear();
        _transientEntry.reset();
    }
    _selection = after;
    ++_revision;
    changed = true;
    return SourceResult::Success;
}
SourceResult Document::TryReplaceSelection(std::wstring_view text, bool& changed)
{
    Failure::Scope failureScope;
    if (text.size() > MaximumUnits)
    {
        changed = false;
        return SourceResult::CapacityExceeded;
    }
    const auto end = _selection.Start() + text.size();
    return TryReplace(_selection.Start(), _selection.End(), text, {end, end}, changed);
}
bool Document::ReplaceSelection(std::wstring_view text)
{
    Failure::Scope failureScope;
    bool changed = false;
    RequireSuccess(TryReplaceSelection(text, changed));
    return changed;
}
bool Document::Undo()
{
    Failure::Scope failureScope;
    if (_transientEntry || _undo.Empty())
        return false;
    _redo.PreparePush();
    auto old = _undo.TakeBack();
    _redo.Push({_source, _selection});
    _source    = std::move(old.source);
    _selection = old.selection;
    ++_revision;
    return true;
}
bool Document::Redo()
{
    Failure::Scope failureScope;
    if (_transientEntry || _redo.Empty())
        return false;
    _undo.PreparePush();
    auto next = _redo.TakeBack();
    _undo.Push({_source, _selection});
    _source    = std::move(next.source);
    _selection = next.selection;
    ++_revision;
    return true;
}
} // namespace DxUi::RichText
