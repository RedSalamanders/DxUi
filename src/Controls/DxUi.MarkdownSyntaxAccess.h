#pragma once
#include <DxUi/MarkdownSyntax.h>

namespace DxUi::RichText::Detail
{
// Library and test access to a parse's private identity (plan item W7.1). Not part of the consumer surface.
struct MarkdownSyntaxAccess
{
    // The parse whose storage a publication reads: itself, or the original parse an adopted wrapper shares. Two publications
    // share their parsed storage exactly when these are equal, whatever the storage behind the records is.
    static const void* ParsedStorage(const MarkdownSyntax& syntax) noexcept
    {
        return &syntax.ParsedData();
    }
};
} // namespace DxUi::RichText::Detail
