#pragma once
#include "DxUi.TextElements.h"
#include <DxUi/RichDocument.h>
#include <DxUi/RichRecords.h>
#include <deque>
#include <memory>
#include <string>
#include <string_view>

namespace DxUi::RichText::Detail
{
// Library readers of a publication's text sequence (a parse's source, a semantic publication's display text) for code
// written against one contiguous string (plan item W7.1). The text is stored in pieces (one per top-level block), so a
// range that crosses pieces exists only as a copy. Two types keep that copy out of the code that must not allocate:
//
// - TextUnits reads units and searches in place and answers "is [first, last) one stored piece, and which view is it"
//   (Piece). It has no substr and owns no buffer; every member is noexcept. Every noexcept reader uses it (or the
//   TextSequence itself), so a reader that would assemble a range does not compile.
// - TextWindow adds substr, which returns a view of the publication when the range lies in one piece and otherwise
//   assembles the range into storage the window owns, so every view it returns stays valid while the window and the
//   publication do. Only code that may allocate uses it.
//
// One reader belongs to one thread, like the sequence it reads.
class TextUnits
{
public:
    static constexpr std::size_t npos = std::wstring_view::npos;
    explicit TextUnits(TextSequence text) noexcept : text_(text)
    {
    }
    TextUnits(const TextUnits&)            = delete;
    TextUnits& operator=(const TextUnits&) = delete;
    std::size_t size() const noexcept
    {
        return text_.size();
    }
    bool empty() const noexcept
    {
        return text_.empty();
    }
    wchar_t operator[](std::size_t index) const noexcept
    {
        return text_[index];
    }
    wchar_t front() const noexcept
    {
        return text_.front();
    }
    wchar_t back() const noexcept
    {
        return text_.back();
    }
    std::size_t find(wchar_t unit, std::size_t from = 0u) const noexcept
    {
        return text_.find(unit, from);
    }
    std::size_t find_first_of(std::wstring_view units, std::size_t from = 0u) const noexcept
    {
        return text_.find_first_of(units, from);
    }
    std::size_t find_last_of(std::wstring_view units, std::size_t from = npos) const noexcept
    {
        return text_.find_last_of(units, from);
    }
    std::size_t rfind(wchar_t unit, std::size_t from = npos) const noexcept
    {
        return text_.find_last_of(std::wstring_view(&unit, 1u), from);
    }
    // Whether the units [first, first + text.size()) equal text (false when they run past the end).
    bool Matches(std::size_t first, std::wstring_view text) const noexcept
    {
        if (first > text_.size() || text.size() > text_.size() - first)
            return false;
        for (std::size_t at = 0u; at < text.size(); ++at)
            if (text_[first + at] != text[at])
                return false;
        return true;
    }
    // The first offset in [first, last) where text starts and ends inside the range, or npos.
    std::size_t Find(std::wstring_view text, std::size_t first, std::size_t last) const noexcept
    {
        if (last > text_.size() || first > last || text.size() > last - first)
            return npos;
        for (auto at = first; at + text.size() <= last; ++at)
            if (Matches(at, text))
                return at;
        return npos;
    }
    // IsValidUtf16 over the units [first, last): no NUL, every surrogate paired inside the range.
    bool IsValidUtf16(std::size_t first, std::size_t last) const noexcept
    {
        if (first > last || last > text_.size())
            return false;
        for (auto at = first; at < last; ++at)
        {
            const auto unit = text_[at];
            if (unit == L'\0')
                return false;
            if (IsUtf16LeadSurrogate(unit))
            {
                if (++at == last || ! IsUtf16TrailSurrogate(text_[at]))
                    return false;
            }
            else if (IsUtf16TrailSurrogate(unit))
                return false;
        }
        return true;
    }
    // [first, last) as a view of the publication when it lies in one stored piece (true), without a buffer; false, and view
    // unchanged, otherwise. It never assembles and never allocates.
    bool Piece(std::size_t first, std::size_t last, std::wstring_view& view) const noexcept;
    const TextSequence& Sequence() const noexcept
    {
        return text_;
    }

protected:
    TextSequence text_;
};

class TextWindow : public TextUnits
{
public:
    explicit TextWindow(TextSequence text) noexcept : TextUnits(text)
    {
    }
    TextWindow(const TextWindow&)            = delete;
    TextWindow& operator=(const TextWindow&) = delete;
    // std::wstring_view::substr's meaning, except that a first past the end is a contract failure (E_BOUNDS). A range that
    // is not one stored piece is assembled into storage this window owns (it allocates).
    std::wstring_view substr(std::size_t first, std::size_t count = npos) const
    {
        if (first > text_.size())
            Failure::FailContract(E_BOUNDS);
        const auto last = count >= text_.size() - first ? text_.size() : first + count;
        std::wstring_view view;
        if (Piece(text_, first, last, view))
            return view; // One stored piece: nothing is constructed or allocated.
        if (! pieces_)
            pieces_ = std::make_unique<std::deque<std::wstring>>();
        auto& assembled = pieces_->emplace_back(0u, L' ');
        view            = text_.Slice(first, last, assembled);
        return assembled.empty() ? view : std::wstring_view(assembled);
    }
    // [first, last) of text as a view when it lies in one stored piece (true), without a buffer; false otherwise.
    static bool Piece(const TextSequence& text, std::size_t first, std::size_t last, std::wstring_view& view) noexcept
    {
        return text.reader_->piece(text.owner_, first, last, view, text.hint_);
    }
    using TextUnits::Piece;

private:
    // Created on the first range that is not one stored piece, so a window that never assembles allocates nothing (not
    // even a debug-checked container's proxy).
    mutable std::unique_ptr<std::deque<std::wstring>> pieces_;
};
inline bool TextUnits::Piece(std::size_t first, std::size_t last, std::wstring_view& view) const noexcept
{
    if (first > last || last > text_.size())
        return false;
    return TextWindow::Piece(text_, first, last, view);
}
// The rule "noexcept readers never assemble" is a property of the type: the non-assembling reader has no substr.
template <class Text>
concept AssemblingText = requires(const Text& text) { text.substr(0u, 0u); };
static_assert(! AssemblingText<TextUnits>, "TextUnits must never assemble: it has no substr");
static_assert(! AssemblingText<TextSequence>, "a TextSequence converts to no contiguous view");
static_assert(AssemblingText<TextWindow>);

// The string and sequence overloads stay visible beside this one inside namespace Detail.
using ::DxUi::RichText::IsEditBoundary;
inline bool IsEditBoundary(const TextUnits& text, std::size_t offset) noexcept
{
    return ::DxUi::RichText::IsEditBoundary(text.Sequence(), offset);
}
} // namespace DxUi::RichText::Detail
