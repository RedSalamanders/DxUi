#pragma once
#include "DxUi.MarkdownStorage.h"
#include <DxUi/MarkdownSyntax.h>
#include <algorithm>
#include <vector>

namespace DxUi::RichText::Detail
{
// Library and test access to a parse's private identity and storage (plan item W7.1). Not part of the consumer surface.
struct MarkdownSyntaxAccess
{
    // The parse whose storage a publication reads: itself, or the original parse an adopted wrapper shares. Two publications
    // share their parsed storage exactly when these are equal, whatever the storage behind the records is.
    static const void* ParsedStorage(const MarkdownSyntax& syntax) noexcept
    {
        return &syntax.ParsedData();
    }
    // The block-shared storage behind the records.
    static const MarkdownStorage& Storage(const MarkdownSyntax& syntax) noexcept
    {
        return syntax.Storage();
    }
    // The stored blocks in document order (one per root partition entry, merged where node indices interleave): two
    // publications share a block exactly when the pointers are equal.
    static std::vector<const StoredBlock*> Blocks(const MarkdownSyntax& syntax)
    {
        std::vector<const StoredBlock*> blocks(0u);
        for (const auto& entry : syntax.Storage().root)
            for (std::size_t slot = 0u; slot < entry.leaf->size; ++slot)
                blocks.push_back(entry.leaf->slots[slot].block);
        return blocks;
    }
    // Index shape: leaves and the root's bytes.
    static std::size_t Leaves(const MarkdownSyntax& syntax) noexcept
    {
        return syntax.Storage().root.size();
    }
    static std::size_t RootBytes(const MarkdownSyntax& syntax) noexcept
    {
        return syntax.Storage().root.size() * sizeof(IndexEntry);
    }
    // Text the publication keeps alive: the text of every store any of its blocks belongs to, each counted once.
    static std::size_t RetainedTextUnits(const MarkdownSyntax& syntax)
    {
        std::vector<const MarkdownBlockStore*> seen(0u);
        std::size_t units = 0u;
        for (const auto& entry : syntax.Storage().root)
            for (const auto& owner : entry.leaf->owners)
                if (std::find(seen.begin(), seen.end(), owner.get()) == seen.end())
                {
                    seen.push_back(owner.get());
                    units += owner->text.size();
                }
        return units;
    }
};
} // namespace DxUi::RichText::Detail
