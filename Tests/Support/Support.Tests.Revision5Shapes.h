#pragma once
// Revision-5 shapes of a Markdown parse and of a semantic publication (plan item W7.1, part 2): every value the public
// accessors return, copied into plain vectors and owned strings with the layout API revision 5 published. The equality
// oracles (the W7.2 AST-equality oracle, the W7.1 projection oracle and their seeded fuzz) compare these flattened shapes, so
// the code that judges equality with a fresh build does not change when the public types or the storage behind them do:
// only Flatten reads the accessors. Hash gives a digest of a flattened shape for the immutability check (a held publication
// must read the same before and after the next parse and build).
#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichSemanticDocument.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Revision5Shapes
{
using namespace DxUi::RichText;

struct Node
{
    MarkdownBlock block;
    std::uint64_t identity{};
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::vector<MarkdownContentLine> lines;
    MarkdownRange label, destination, title;
    unsigned listStart{}, contentIndent{}, htmlType{};
    wchar_t listMarker{};
    bool tight              = true;
    std::size_t firstInline = MarkdownNoNode;
    MarkdownAlignment alignment{};
    MarkdownTask task{};
    bool tableHeader{};
    MarkdownFrontMatterKind frontMatterKind{};
};
struct Inline
{
    MarkdownInlineKind kind{};
    MarkdownRange source;
    std::size_t firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::wstring value, destination, title;
    std::vector<std::size_t> filteredHtmlOpeners;
    bool wiki = false;
};
struct Footnote
{
    std::wstring label;
    std::size_t definition = MarkdownNoNode, ordinal{};
    std::vector<std::size_t> references;
};
struct Syntax
{
    std::wstring source;
    MarkdownProfile profile{};
    MarkdownExtensions extensions{};
    std::uint64_t revision{}, documentIdentity{};
    std::vector<MarkdownBlock> blocks;
    std::vector<Node> nodes;
    std::vector<MarkdownEmptyLine> emptyLines;
    std::vector<MarkdownLexeme> lexemes;
    std::vector<std::wstring> lexemeValues;
    std::vector<Inline> inlines;
    std::vector<MarkdownDiagnostic> diagnostics;
    std::vector<Footnote> footnotes;
    std::vector<MarkdownFootnoteReference> footnoteReferences;
    std::size_t sourceRegionNode = MarkdownNoNode;
};

struct Element
{
    SemanticRole role{};
    MarkdownRange source, display, taskMarker;
    std::size_t parent = MarkdownNoNode, firstChild = MarkdownNoNode, nextSibling = MarkdownNoNode;
    std::uint64_t blockIdentity{};
    std::size_t syntaxNode = MarkdownNoNode;
    unsigned heading{};
    MarkdownTask task{};
    MarkdownAlignment alignment{};
    bool tableHeader{}, nativeHtml{}, wiki{}, disclosureExpanded{};
    CalloutTone calloutTone{};
    std::size_t rows{}, columns{};
    unsigned imageWidth{}, imageHeight{};
    std::wstring name, destination, title;
};
struct Heading
{
    std::size_t element{};
    unsigned level{};
    MarkdownRange source, target;
    std::wstring name, slug;
};
struct Semantic
{
    std::uint64_t identity{};
    std::wstring source, display;
    std::vector<DisplaySpan> spans;
    std::vector<StyleRun> runs, sourceRuns;
    std::vector<Element> elements;
    std::vector<SemanticParagraph> paragraphs;
    std::vector<Heading> headings;
    std::vector<SemanticNavigation> navigation;
    std::vector<SemanticDiagnostic> diagnostics;
    bool hasCallouts{}, hasPropertiesBody{};
    std::size_t sourceBlock = MarkdownNoNode;
};

// Reads only through the public accessors.
inline Syntax Flatten(const MarkdownSyntax& syntax)
{
    Syntax out;
    syntax.Source().CopyTo(out.source);
    out.profile          = syntax.Profile();
    out.extensions       = syntax.Extensions();
    out.revision         = syntax.Revision();
    out.documentIdentity = syntax.DocumentIdentity();
    for (const auto& block : syntax.Blocks())
        out.blocks.push_back(block);
    for (const auto& node : syntax.Nodes())
    {
        Node copy;
        copy.block       = node.block;
        copy.identity    = node.identity;
        copy.parent      = node.parent;
        copy.firstChild  = node.firstChild;
        copy.nextSibling = node.nextSibling;
        for (const auto& line : node.lines)
            copy.lines.push_back(line);
        copy.label           = node.label;
        copy.destination     = node.destination;
        copy.title           = node.title;
        copy.listStart       = node.listStart;
        copy.contentIndent   = node.contentIndent;
        copy.htmlType        = node.htmlType;
        copy.listMarker      = node.listMarker;
        copy.tight           = node.tight;
        copy.firstInline     = node.firstInline;
        copy.alignment       = node.alignment;
        copy.task            = node.task;
        copy.tableHeader     = node.tableHeader;
        copy.frontMatterKind = node.frontMatterKind;
        out.nodes.push_back(std::move(copy));
    }
    for (const auto& line : syntax.EmptyLines())
        out.emptyLines.push_back(line);
    for (std::size_t index = 0u; index < syntax.Lexemes().size(); ++index)
    {
        out.lexemes.push_back(syntax.Lexemes()[index]);
        out.lexemeValues.emplace_back(syntax.LexemeValue(index));
    }
    for (const auto& item : syntax.Inlines())
    {
        Inline copy;
        copy.kind        = item.kind;
        copy.source      = item.source;
        copy.firstChild  = item.firstChild;
        copy.nextSibling = item.nextSibling;
        copy.value       = std::wstring(item.value);
        copy.destination = std::wstring(item.destination);
        copy.title       = std::wstring(item.title);
        for (const auto opener : item.filteredHtmlOpeners)
            copy.filteredHtmlOpeners.push_back(opener);
        copy.wiki = item.wiki;
        out.inlines.push_back(std::move(copy));
    }
    for (const auto& diagnostic : syntax.Diagnostics())
        out.diagnostics.push_back(diagnostic);
    for (const auto& footnote : syntax.Footnotes())
    {
        Footnote copy;
        copy.label      = std::wstring(footnote.label);
        copy.definition = footnote.definition;
        copy.ordinal    = footnote.ordinal;
        for (const auto reference : footnote.references)
            copy.references.push_back(reference);
        out.footnotes.push_back(std::move(copy));
    }
    for (const auto& reference : syntax.FootnoteReferences())
        out.footnoteReferences.push_back(reference);
    out.sourceRegionNode = syntax.SourceRegionNode();
    return out;
}

inline Semantic Flatten(const SemanticDocument& document)
{
    Semantic out;
    out.identity    = document.Identity();
    const auto& map = document.Map();
    document.Syntax()->Source().CopyTo(out.source);
    map.Display().CopyTo(out.display);
    for (const auto& span : map.Spans())
        out.spans.push_back(span);
    for (const auto& run : document.Runs())
        out.runs.push_back(run);
    for (const auto& run : document.SourceRuns())
        out.sourceRuns.push_back(run);
    for (const auto& element : document.Elements())
    {
        Element copy;
        copy.role               = element.role;
        copy.source             = element.source;
        copy.display            = element.display;
        copy.taskMarker         = element.taskMarker;
        copy.parent             = element.parent;
        copy.firstChild         = element.firstChild;
        copy.nextSibling        = element.nextSibling;
        copy.blockIdentity      = element.blockIdentity;
        copy.syntaxNode         = element.syntaxNode;
        copy.heading            = element.heading;
        copy.task               = element.task;
        copy.alignment          = element.alignment;
        copy.tableHeader        = element.tableHeader;
        copy.nativeHtml         = element.nativeHtml;
        copy.wiki               = element.wiki;
        copy.disclosureExpanded = element.disclosureExpanded;
        copy.calloutTone        = element.calloutTone;
        copy.rows               = element.rows;
        copy.columns            = element.columns;
        copy.imageWidth         = element.imageWidth;
        copy.imageHeight        = element.imageHeight;
        copy.name               = std::wstring(element.name);
        copy.destination        = std::wstring(element.destination);
        copy.title              = std::wstring(element.title);
        out.elements.push_back(std::move(copy));
    }
    for (const auto& paragraph : document.Paragraphs())
        out.paragraphs.push_back(paragraph);
    for (const auto& heading : document.Headings())
        out.headings.push_back({heading.element, heading.level, heading.source, heading.target, std::wstring(heading.name), std::wstring(heading.slug)});
    for (const auto& navigation : document.Navigation())
        out.navigation.push_back(navigation);
    for (const auto& diagnostic : document.Diagnostics())
        out.diagnostics.push_back(diagnostic);
    out.hasCallouts       = document.HasCallouts();
    out.hasPropertiesBody = document.HasPropertiesBody();
    out.sourceBlock       = document.SourceBlock();
    return out;
}

// FNV-1a over every field of a flattened shape (padding excluded: fields are hashed one by one).
struct Digest
{
    std::uint64_t value = 14695981039346656037ull;
    void Bytes(const void* data, std::size_t size) noexcept
    {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t index = 0u; index < size; ++index)
            value = (value ^ bytes[index]) * 1099511628211ull;
    }
    template <typename T> void Value(const T& item) noexcept
    {
        static_assert(std::is_trivially_copyable_v<T> && ! std::is_class_v<T>);
        Bytes(&item, sizeof(item));
    }
    void Value(const MarkdownRange& range) noexcept
    {
        Value(range.first);
        Value(range.last);
    }
    void Value(std::wstring_view text) noexcept
    {
        Value(text.size());
        Bytes(text.data(), text.size() * sizeof(wchar_t));
    }
};
inline void HashBlock(Digest& digest, const MarkdownBlock& block) noexcept
{
    digest.Value(block.kind);
    digest.Value(block.source);
    digest.Value(block.content);
    digest.Value(block.info);
    digest.Value(block.heading);
    digest.Value(block.fenceIndent);
    digest.Value(block.fenceMarker);
    digest.Value(block.fenceLength);
    digest.Value(block.closed);
}
inline std::uint64_t Hash(const Syntax& syntax) noexcept
{
    Digest digest;
    digest.Value(std::wstring_view(syntax.source));
    digest.Value(syntax.profile);
    digest.Value(syntax.extensions);
    digest.Value(syntax.revision);
    digest.Value(syntax.documentIdentity);
    for (const auto& block : syntax.blocks)
        HashBlock(digest, block);
    for (const auto& node : syntax.nodes)
    {
        HashBlock(digest, node.block);
        digest.Value(node.identity);
        digest.Value(node.parent);
        digest.Value(node.firstChild);
        digest.Value(node.nextSibling);
        for (const auto& line : node.lines)
        {
            digest.Value(line.source);
            digest.Value(line.leadingSpaces);
        }
        digest.Value(node.label);
        digest.Value(node.destination);
        digest.Value(node.title);
        digest.Value(node.listStart);
        digest.Value(node.contentIndent);
        digest.Value(node.htmlType);
        digest.Value(node.listMarker);
        digest.Value(node.tight);
        digest.Value(node.firstInline);
        digest.Value(node.alignment);
        digest.Value(node.task);
        digest.Value(node.tableHeader);
        digest.Value(node.frontMatterKind);
    }
    for (const auto& line : syntax.emptyLines)
    {
        digest.Value(line.source);
        digest.Value(line.insertion);
        digest.Value(line.owner);
        digest.Value(line.indent);
    }
    for (std::size_t index = 0u; index < syntax.lexemes.size(); ++index)
    {
        digest.Value(syntax.lexemes[index].kind);
        digest.Value(syntax.lexemes[index].source);
        digest.Value(std::wstring_view(syntax.lexemeValues[index]));
    }
    for (const auto& item : syntax.inlines)
    {
        digest.Value(item.kind);
        digest.Value(item.source);
        digest.Value(item.firstChild);
        digest.Value(item.nextSibling);
        digest.Value(std::wstring_view(item.value));
        digest.Value(std::wstring_view(item.destination));
        digest.Value(std::wstring_view(item.title));
        for (const auto opener : item.filteredHtmlOpeners)
            digest.Value(opener);
        digest.Value(item.wiki);
    }
    for (const auto& diagnostic : syntax.diagnostics)
    {
        digest.Value(diagnostic.code);
        digest.Value(diagnostic.source);
        digest.Value(diagnostic.node);
    }
    for (const auto& footnote : syntax.footnotes)
    {
        digest.Value(std::wstring_view(footnote.label));
        digest.Value(footnote.definition);
        digest.Value(footnote.ordinal);
        for (const auto reference : footnote.references)
            digest.Value(reference);
    }
    for (const auto& reference : syntax.footnoteReferences)
    {
        digest.Value(reference.inlineNode);
        digest.Value(reference.footnote);
        digest.Value(reference.occurrence);
    }
    digest.Value(syntax.sourceRegionNode);
    return digest.value;
}
inline std::uint64_t Hash(const Semantic& document) noexcept
{
    Digest digest;
    digest.Value(document.identity);
    digest.Value(std::wstring_view(document.source));
    digest.Value(std::wstring_view(document.display));
    for (const auto& span : document.spans)
    {
        digest.Value(span.source);
        digest.Value(span.display);
        digest.Value(span.kind);
        digest.Value(span.primary);
    }
    for (const auto* runs : {&document.runs, &document.sourceRuns})
        for (const auto& run : *runs)
        {
            digest.Value(run.start);
            digest.Value(run.length);
            digest.Value(run.flags);
            digest.Value(run.heading);
        }
    for (const auto& element : document.elements)
    {
        digest.Value(element.role);
        digest.Value(element.source);
        digest.Value(element.display);
        digest.Value(element.taskMarker);
        digest.Value(element.parent);
        digest.Value(element.firstChild);
        digest.Value(element.nextSibling);
        digest.Value(element.blockIdentity);
        digest.Value(element.syntaxNode);
        digest.Value(element.heading);
        digest.Value(element.task);
        digest.Value(element.alignment);
        digest.Value(element.tableHeader);
        digest.Value(element.nativeHtml);
        digest.Value(element.wiki);
        digest.Value(element.disclosureExpanded);
        digest.Value(element.calloutTone);
        digest.Value(element.rows);
        digest.Value(element.columns);
        digest.Value(element.imageWidth);
        digest.Value(element.imageHeight);
        digest.Value(std::wstring_view(element.name));
        digest.Value(std::wstring_view(element.destination));
        digest.Value(std::wstring_view(element.title));
    }
    for (const auto& paragraph : document.paragraphs)
    {
        digest.Value(paragraph.display);
        digest.Value(paragraph.element);
        digest.Value(paragraph.syntaxNode);
        digest.Value(paragraph.table);
        digest.Value(paragraph.row);
        digest.Value(paragraph.column);
        digest.Value(paragraph.columns);
        digest.Value(paragraph.indent);
        digest.Value(paragraph.flags);
        digest.Value(paragraph.heading);
        digest.Value(paragraph.alignment);
        digest.Value(paragraph.markerEnd);
        digest.Value(paragraph.markerOwner);
        digest.Value(paragraph.emptyInsertion);
    }
    for (const auto& heading : document.headings)
    {
        digest.Value(heading.element);
        digest.Value(heading.level);
        digest.Value(heading.source);
        digest.Value(heading.target);
        digest.Value(std::wstring_view(heading.name));
        digest.Value(std::wstring_view(heading.slug));
    }
    for (const auto& navigation : document.navigation)
    {
        digest.Value(navigation.element);
        digest.Value(navigation.target);
    }
    for (const auto& diagnostic : document.diagnostics)
    {
        digest.Value(diagnostic.kind);
        digest.Value(diagnostic.source);
        digest.Value(diagnostic.element);
    }
    digest.Value(document.hasCallouts);
    digest.Value(document.hasPropertiesBody);
    digest.Value(document.sourceBlock);
    return digest.value;
}
inline std::uint64_t Hash(const MarkdownSyntax& syntax)
{
    return Hash(Flatten(syntax));
}
inline std::uint64_t Hash(const SemanticDocument& document)
{
    return Hash(Flatten(document));
}
} // namespace Revision5Shapes
