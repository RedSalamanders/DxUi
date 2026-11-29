#pragma once
#include <DxUi/RichRecords.h>
#include <string>

// Test-only: the whole of a publication's text (a parse's source, a semantic publication's display text) as an owned
// string, for assertions written with std::wstring's members. API revision 6 reads that text through a TextSequence, which
// is not one contiguous string; the library itself never makes this copy per edit.
inline std::wstring TextCopy(const DxUi::RichText::TextSequence& text)
{
    std::wstring copy(0u, L' ');
    text.CopyTo(copy);
    return copy;
}
