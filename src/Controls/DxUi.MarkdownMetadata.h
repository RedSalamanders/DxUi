#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace DxUi::RichText::Detail
{
enum class MetadataIssue
{
    None,
    Invalid,
    Capacity,
    DuplicateKey,
    UnresolvedAlias
};

// What the YAML backend may allocate for one front matter, whether it validates the text or reads it.
inline constexpr std::size_t YamlBackendBudget = 4u * 1024u * 1024u;

// Source has already passed Markdown's UTF-16 validation. Parse only private
// UTF-8 staging; the published source and ACPs are never rewritten.
bool MetadataUtf8(std::wstring_view source, std::string& utf8);
MetadataIssue ValidateTomlMetadata(std::wstring_view source);
MetadataIssue ValidateYamlMetadata(std::wstring_view source, std::size_t backendBudget = YamlBackendBudget);
} // namespace DxUi::RichText::Detail
