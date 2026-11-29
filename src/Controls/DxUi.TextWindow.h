#pragma once
#include <DxUi/RichDocument.h>
#include <DxUi/RichRecords.h>
#include <deque>
#include <memory>
#include <string>
#include <string_view>

namespace DxUi::RichText::Detail
{
// A std::wstring_view-like reader over a publication's text sequence (a parse's source, a semantic publication's display
// text) for library code written against one contiguous string (plan item W7.1). Units and searches read the sequence in
// place; substr returns a view of the publication when the range lies in one stored piece, and otherwise assembles the
// range into storage this window owns, so every view it returns stays valid while the window and the publication do.
// One window belongs to one thread, like the sequence it reads.
class TextWindow
{
public:
    static constexpr std::size_t npos = std::wstring_view::npos;
    explicit TextWindow(TextSequence text) noexcept : text_(text)
    {
    }
    TextWindow(const TextWindow&)            = delete;
    TextWindow& operator=(const TextWindow&) = delete;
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
    // std::wstring_view::substr's meaning, except that a first past the end is a contract failure (E_BOUNDS).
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
    const TextSequence& Sequence() const noexcept
    {
        return text_;
    }

private:
    TextSequence text_;
    // Created on the first range that is not one stored piece, so a window that never assembles allocates nothing (not
    // even a debug-checked container's proxy).
    mutable std::unique_ptr<std::deque<std::wstring>> pieces_;
};
// The whole text as one view, for the library code that still needs one contiguous string (plan item W7.1: the semantic
// map's borrowed source and two whole-source checks). It copies nothing; a text not stored in one piece is a contract
// failure, so block-shared storage cannot land while a caller remains.
inline std::wstring_view ContiguousText(const TextSequence& text)
{
    std::wstring_view view;
    if (! TextWindow::Piece(text, 0u, text.size(), view))
        Failure::FailContract(E_UNEXPECTED);
    return view;
}
// The string and sequence overloads stay visible beside this one inside namespace Detail.
using ::DxUi::RichText::IsEditBoundary;
inline bool IsEditBoundary(const TextWindow& text, std::size_t offset) noexcept
{
    return ::DxUi::RichText::IsEditBoundary(text.Sequence(), offset);
}
} // namespace DxUi::RichText::Detail
