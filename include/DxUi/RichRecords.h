#pragma once
// Read-only record sequences of a Markdown parse and of a semantic publication (API revision 6, plan item W7.1). A
// publication shares the storage of every unchanged top-level block with the revision before it, so its records are not
// one contiguous array: a sequence computes each record when it is read, with absolute positions and indices exactly as
// revision 5 stored them, and returns it by value. A returned record allocates nothing; its string members are views and
// its nested arrays are sequences borrowed from the publication, valid while the publication is alive.
//
// Reading in order is amortised O(1) per record: an iterator, and a sequence object reading nearby indices one after the
// other (a tree walk through parent, firstChild and nextSibling), keep the block they last read. A read far from the last
// one costs a lookup logarithmic in the number of top-level blocks. A sequence object is a small value made by its
// accessor: make one per thread (the publication itself may be read from any thread). An index at or past size() is a
// contract failure in every configuration (Specs/Core/Core_FailureHandling.md): the host's fatal diagnostic path with
// E_BOUNDS.
#include <DxUi/Failure.h>
#include <compare>
#include <cstddef>
#include <iterator>
#include <memory>
#include <ranges>
#include <string>
#include <string_view>

#define DXUI_HAS_BLOCK_SHARED_SEMANTICS 1

namespace DxUi::RichText
{
namespace Detail
{
// How a sequence reads its records: owner is the publication's storage; hint is the reader's state, which starts at zero or
// at the value the sequence was made with. A reader may use it as a cache of the block it last read (and update it), or as
// immutable context it never rewrites (the absolute base of the block a nested sequence belongs to).
template <class T> struct RecordReader
{
    T (*read)(const void* owner, std::size_t index, std::size_t& hint) noexcept = nullptr;
};
// A record stored as itself in one contiguous array: owner is the array's first element.
template <class T> T ReadContiguous(const void* owner, std::size_t index, std::size_t&) noexcept
{
    return static_cast<const T*>(owner)[index];
}
template <class T> inline constexpr RecordReader<T> ContiguousReader{&ReadContiguous<T>};
// How a text sequence reads its units and slices.
struct TextReader
{
    wchar_t (*unit)(const void* owner, std::size_t index, std::size_t& hint) noexcept = nullptr;
    // [first, last) as a view of stored text when it lies in one stored piece, otherwise assembled in buffer.
    std::wstring_view (*slice)(const void* owner, std::size_t first, std::size_t last, std::wstring& buffer, std::size_t& hint) = nullptr;
    // [first, last) as a view of stored text when it lies in one stored piece (true); false, and view unchanged, otherwise.
    // It never assembles and never allocates.
    bool (*piece)(const void* owner, std::size_t first, std::size_t last, std::wstring_view& view, std::size_t& hint) noexcept = nullptr;
};
wchar_t ReadContiguousUnit(const void* owner, std::size_t index, std::size_t& hint) noexcept;
std::wstring_view SliceContiguous(const void* owner, std::size_t first, std::size_t last, std::wstring& buffer, std::size_t& hint);
bool PieceContiguous(const void* owner, std::size_t first, std::size_t last, std::wstring_view& view, std::size_t& hint) noexcept;
inline constexpr TextReader ContiguousTextReader{&ReadContiguousUnit, &SliceContiguous, &PieceContiguous};
class TextWindow;
} // namespace Detail

// Text of a publication (a parse's source, a semantic publication's display text) read by unit or by range. It is not one
// contiguous string, so it converts to no std::wstring_view: Slice gives a range, CopyTo the whole text (a copy the size of
// the document, which the library itself never makes per edit). Units are read like a std::wstring_view's, in amortised
// O(1) when read in order; an offset at or past size() is a contract failure in every configuration (E_BOUNDS).
class TextSequence
{
public:
    TextSequence() noexcept = default;
    TextSequence(const void* owner, std::size_t size, const Detail::TextReader* reader) noexcept : _owner(owner), _size(size), _reader(reader)
    {
    }
    std::size_t size() const noexcept
    {
        return _size;
    }
    bool empty() const noexcept
    {
        return _size == 0u;
    }
    wchar_t operator[](std::size_t index) const noexcept
    {
        if (index >= _size)
            Failure::FailContract(E_BOUNDS);
        return _reader->unit(_owner, index, _hint);
    }
    wchar_t front() const noexcept
    {
        return (*this)[0u];
    }
    wchar_t back() const noexcept
    {
        return (*this)[_size - 1u];
    }
    // [first, last): a view of the publication when it lies in one stored piece, otherwise assembled in buffer; valid
    // while the publication and buffer are. A range outside [0, size()] or reversed is a contract failure (E_BOUNDS).
    std::wstring_view Slice(std::size_t first, std::size_t last, std::wstring& buffer) const
    {
        if (first > last || last > _size)
            Failure::FailContract(E_BOUNDS);
        if (first == last)
            return {};
        return _reader->slice(_owner, first, last, buffer, _hint);
    }
    // Searches with std::wstring_view's meaning (npos when nothing is found), reading units in place.
    static constexpr std::size_t npos = std::wstring_view::npos;
    std::size_t find(wchar_t unit, std::size_t from = 0u) const noexcept
    {
        for (auto at = from; at < _size; ++at)
            if (_reader->unit(_owner, at, _hint) == unit)
                return at;
        return npos;
    }
    std::size_t find(std::wstring_view text, std::size_t from = 0u) const noexcept
    {
        if (text.size() > _size)
            return npos;
        for (auto at = from; at <= _size - text.size(); ++at)
        {
            std::size_t matched{};
            while (matched < text.size() && _reader->unit(_owner, at + matched, _hint) == text[matched])
                ++matched;
            if (matched == text.size())
                return at;
        }
        return npos;
    }
    std::size_t find_first_of(std::wstring_view units, std::size_t from = 0u) const noexcept
    {
        for (auto at = from; at < _size; ++at)
            if (units.find(_reader->unit(_owner, at, _hint)) != std::wstring_view::npos)
                return at;
        return npos;
    }
    std::size_t find_last_of(std::wstring_view units, std::size_t from = npos) const noexcept
    {
        if (_size == 0u)
            return npos;
        for (auto at = from < _size ? from + 1u : _size; at > 0u; --at)
            if (units.find(_reader->unit(_owner, at - 1u, _hint)) != std::wstring_view::npos)
                return at - 1u;
        return npos;
    }
    // Whether the text equals text, unit for unit, without copying it.
    bool Equals(std::wstring_view text) const noexcept;
    // The same comparison as an operator (either operand order, with any string a std::wstring_view accepts).
    friend bool operator==(const TextSequence& left, std::wstring_view right) noexcept
    {
        return left.Equals(right);
    }
    friend bool operator==(const TextSequence& left, const TextSequence& right) noexcept
    {
        if (left._size != right._size)
            return false;
        for (std::size_t index = 0u; index < left._size; ++index)
            if (left._reader->unit(left._owner, index, left._hint) != right._reader->unit(right._owner, index, right._hint))
                return false;
        return true;
    }
    // The whole text (O(size) copy).
    void CopyTo(std::wstring& output) const;

private:
    // The library's own reader (src/Controls/DxUi.TextWindow.h) asks for one stored piece without a buffer.
    friend class Detail::TextWindow;
    const void* _owner{};
    std::size_t _size{};
    const Detail::TextReader* _reader{};
    mutable std::size_t _hint{};
};
// IsEditBoundary over a text sequence: the same answer as over the same units in one string.
bool IsEditBoundary(const TextSequence& text, std::size_t offset) noexcept;

// A record read from a sequence is a value: a temporary that lives until the end of the full expression (or, bound to a
// `const auto&`, as long as that reference). In revision 5 the accessors returned arrays, and `&syntax.Nodes()[i]` or
// `for (const auto& node : syntax.Nodes()) keep.push_back(&node);` kept a pointer into the parse; now such a pointer
// dangles at the end of the statement or of the loop iteration, and the compiler does not catch it (nor the address of a
// member of an element, nor a lambda capturing a loop element by reference that outlives the iteration). To keep a record,
// copy it (`MarkdownNode copy = element;`) or keep its index. `&sequence[i]` does not compile (a prvalue).
//
// The element type is exactly T, never a class derived from it: this compiler (MSVC 14.52) does not extend the lifetime
// of a temporary when a reference binds to a member that lives in a base class subobject, so a derived element type would
// make `const auto& block = nodes[i].block;` dangle; with T it is extended as the language says.

template <class T> class RecordSequence
{
public:
    using value_type      = T;
    using size_type       = std::size_t;
    using difference_type = std::ptrdiff_t;
    using reference       = T;

    class iterator
    {
    public:
        using iterator_category = std::random_access_iterator_tag;
        using value_type        = T;
        using difference_type   = std::ptrdiff_t;
        using reference         = T;
        // it->member reads a member of the record the iterator designates (the record lives in the returned proxy).
        struct pointer
        {
            reference record;
            const T* operator->() const noexcept
            {
                return std::addressof(record);
            }
        };
        iterator() noexcept = default;
        pointer operator->() const noexcept
        {
            return {**this};
        }
        reference operator*() const noexcept
        {
            return Read(_owner, _size, _reader, _index, _hint);
        }
        reference operator[](difference_type offset) const noexcept
        {
            return Read(_owner, _size, _reader, static_cast<std::size_t>(static_cast<difference_type>(_index) + offset), _hint);
        }
        iterator& operator++() noexcept
        {
            ++_index;
            return *this;
        }
        iterator operator++(int) noexcept
        {
            auto copy = *this;
            ++_index;
            return copy;
        }
        iterator& operator--() noexcept
        {
            --_index;
            return *this;
        }
        iterator operator--(int) noexcept
        {
            auto copy = *this;
            --_index;
            return copy;
        }
        iterator& operator+=(difference_type offset) noexcept
        {
            _index = static_cast<std::size_t>(static_cast<difference_type>(_index) + offset);
            return *this;
        }
        iterator& operator-=(difference_type offset) noexcept
        {
            return *this += -offset;
        }
        friend iterator operator+(iterator at, difference_type offset) noexcept
        {
            return at += offset;
        }
        friend iterator operator+(difference_type offset, iterator at) noexcept
        {
            return at += offset;
        }
        friend iterator operator-(iterator at, difference_type offset) noexcept
        {
            return at -= offset;
        }
        friend difference_type operator-(const iterator& a, const iterator& b) noexcept
        {
            return static_cast<difference_type>(a._index) - static_cast<difference_type>(b._index);
        }
        friend bool operator==(const iterator& a, const iterator& b) noexcept
        {
            return a._index == b._index;
        }
        friend auto operator<=>(const iterator& a, const iterator& b) noexcept
        {
            return a._index <=> b._index;
        }
        std::size_t Index() const noexcept
        {
            return _index;
        }

    private:
        friend class RecordSequence;
        iterator(const RecordSequence& sequence, std::size_t index) noexcept
            : _owner(sequence._owner),
              _size(sequence._size),
              _reader(sequence._reader),
              _index(index),
              _hint(sequence._hint)
        {
        }
        // A copy of the sequence: an iterator stays valid after the sequence object it came from is gone.
        const void* _owner{};
        std::size_t _size{};
        const Detail::RecordReader<T>* _reader{};
        std::size_t _index{};
        mutable std::size_t _hint{};
    };
    using const_iterator = iterator;

    RecordSequence() noexcept = default;
    RecordSequence(const void* owner, std::size_t size, const Detail::RecordReader<T>* reader) noexcept : _owner(owner), _size(size), _reader(reader)
    {
    }
    // The same, with the reader's initial state: a sequence nested in a record of shared storage starts with the context
    // its reader needs (for a parse's content lines, the absolute start of their block in the publication that read them).
    RecordSequence(const void* owner, std::size_t size, const Detail::RecordReader<T>* reader, std::size_t hint) noexcept
        : _owner(owner),
          _size(size),
          _reader(reader),
          _hint(hint)
    {
    }
    std::size_t size() const noexcept
    {
        return _size;
    }
    bool empty() const noexcept
    {
        return _size == 0u;
    }
    reference operator[](std::size_t index) const noexcept
    {
        return Read(_owner, _size, _reader, index, _hint);
    }
    reference front() const noexcept
    {
        return Read(_owner, _size, _reader, 0u, _hint);
    }
    reference back() const noexcept
    {
        return Read(_owner, _size, _reader, _size - 1u, _hint);
    }
    iterator begin() const noexcept
    {
        return iterator(*this, 0u);
    }
    iterator end() const noexcept
    {
        return iterator(*this, _size);
    }

private:
    static reference Read(const void* owner, std::size_t size, const Detail::RecordReader<T>* reader, std::size_t index, std::size_t& hint) noexcept
    {
        if (index >= size)
            Failure::FailContract(E_BOUNDS);
        return reader->read(owner, index, hint);
    }
    const void* _owner{};
    std::size_t _size{};
    const Detail::RecordReader<T>* _reader{};
    mutable std::size_t _hint{};
};
} // namespace DxUi::RichText
// A sequence's iterators hold no pointer to the sequence object, only to the publication: std::ranges algorithms may
// return them from a temporary sequence.
template <class T> inline constexpr bool std::ranges::enable_borrowed_range<DxUi::RichText::RecordSequence<T>> = true;
