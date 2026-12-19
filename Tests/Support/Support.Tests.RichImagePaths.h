#pragma once
#include "Controls/DxUi.RichFileReferenceContext.h"
#include "Controls/DxUi.RichImagePaths.h"
#include "Controls/TextClipboard.h"
#include <DxUi/DxUi.h>
#include <cstring>
#include <shlobj.h>
namespace RichImagePathTests
{
// Each U+6771 adds one label unit and three percent-encoded UTF-8 bytes of three units each.
inline constexpr std::size_t kOversizedEncodedNameUnits = DxUi::RichText::Document::MaximumUnits / 10u + 1u;

template <typename Check> inline void Paths(Check&& check)
{
    using namespace DxUi::RichText::Detail;
    const auto data = ResolveDataImageSource(L"DATA:image/png;base64,AA%2fA");
    check(data && *data == L"DATA:image/png;base64,AA%2fA", "data admission retains the exact opaque URI");
    for (const auto* invalid : {L"data:image/png", L"data:,bad%2", L"data:,bad%xx", L"data:,a b", L"data:,a\\b"})
        check(! ResolveDataImageSource(invalid), "malformed data destinations are refused before requesting consumer work");
    check(! ResolveDataImageSource(std::wstring(DxUi::RichText::Document::MaximumUnits + 1u, L'x')), "oversized data destinations are refused");
    struct Case
    {
        const wchar_t* document;
        const wchar_t* clipboard;
        const wchar_t* expected;
    };
    const Case cases[] = {
        {L"C:\\docs\\note.md", L"C:\\docs\\photo.png", L"![photo](photo.png)"},
        {L"C:\\docs\\note.md", L"\"C:\\docs\\media\\a [b]#%.PNG\"\r\n", L"![a \\[b\\]\\#\\%](media/a%20%5Bb%5D%23%25.PNG)"},
        {L"C:\\docs\\chapters\\note.md", L"C:\\docs\\a.png", L"![a](../a.png)"},
        {L"C:\\docs\\note.md", L"C:\\images\\a.png", L"![a](../images/a.png)"},
        {L"C:\\DOCS\\note.md", L"c:\\docs\\a.png", L"![a](../docs/a.png)"},
        {L"C:\\docs\\note.md", L"D:\\images\\a.png", L"![a](file:///D:/images/a.png)"},
        {L"", L"C:\\images\\a.png", L"![a](file:///C:/images/a.png)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\\u6771\U0001f600.png", L"![\u6771\U0001f600](%E6%9D%B1%F0%9F%98%80.png)"},
        {L"\\\\server\\share\\docs\\note.md", L"\\\\SERVER\\share\\a.png", L"![a](../a.png)"},
        {L"\\\\server\\share\\note.md", L"\\\\server\\other\\a.png", L"![a](file://server/other/a.png)"},
        {L"C:\\docs\\note.md", L"\\\\?\\C:\\docs\\a.png", L"![a](a.png)"},
        {L"C:\\docs\\note.md", L"C:/docs/other/../a.png", L"![a](a.png)"},
    };
    for (const auto& item : cases)
    {
        const auto result = BuildMarkdownFileReference(item.document, item.clipboard);
        check(result && *result == item.expected, "image paths use escaped source and document-relative URI destinations");
    }
    for (const auto* invalid : {L"a.png", L"C:a.png", L"\\a.png", L"C:\\a.png\nC:\\b.png", L"\\\\.\\C:\\a.png", L"C:\\..\\a.png", L"C:\\a.png:stream"})
        check(! BuildMarkdownFileReference(L"C:\\note.md", invalid), "ambiguous/device paths remain ordinary Unicode text");
    check(! BuildMarkdownFileReference(L"", std::wstring(1u, wchar_t(0xd800))), "malformed UTF-16 is never interpreted as an image path");
    for (const auto* invalid :
         {L"C:\\NUL.png", L"C:\\com1.jpg", L"C:\\COM\u00b9.png", L"C:\\folder.\\a.png", L"C:\\folder \\a.png", L"\\\\?\\C:\\folder\\..\\a.png"})
        check(! BuildMarkdownFileReference(L"C:\\note.md", invalid), "DOS devices and ambiguous extended/trailing component spellings remain literal");
    struct ResolveCase
    {
        const wchar_t* document;
        const wchar_t* destination;
        const wchar_t* path;
    };
    const ResolveCase destinations[] = {
        {L"C:\\docs\\note.md", L"media/a%20%23.png", L"C:\\docs\\media\\a #.png"},
        {L"C:\\docs\\note.md", L"../\u6771%F0%9F%98%80.png", L"C:\\\u6771\U0001f600.png"},
        {L"", L"file:///D:/images/a.png", L"D:\\images\\a.png"},
        {L"", L"file://localhost/C:/a.png", L"C:\\a.png"},
        {L"", L"file://server/share/a.png", L"\\\\server\\share\\a.png"},
        {L"C:\\note.md", L"a%2520.png", L"C:\\a%20.png"},
    };
    for (const auto& item : destinations)
    {
        const auto result = ResolveLocalImagePath(item.document, item.destination);
        check(result && *result == item.path, "local image URI resolution preserves exact decoded Unicode and explicit base/root");
    }
    for (const auto* invalid : {L"https://example.invalid/a.png",
                                L"data:image/png;base64,x",
                                L"file:relative.png",
                                L"file://localhost/images/a.png",
                                L"a.png?x",
                                L"a.png#x",
                                L"%2f%2fserver/share/a.png",
                                L"a%5cb.png",
                                L"a%00.png",
                                L"a%FF.png",
                                L"a%2.png",
                                L"/a.png"})
        check(! ResolveLocalImagePath(L"C:\\docs\\note.md", invalid),
              "remote/query/fragment/encoded separators/malformed URI paths never become local requests");
    check(! ResolveLocalImagePath(L"", L"a.png") && ! ResolveLocalImagePath(L"C:\\note.md", L"../a.png"),
          "unsaved relative and above-root image destinations remain unresolved");
    check(SameLocalImagePath(L"C:\\docs\\a.png", L"c:\\docs\\a.png") && SameLocalImagePath(L"\\\\SERVER\\share\\a.png", L"\\\\server\\share\\a.png") &&
              ! SameLocalImagePath(L"C:\\Docs\\a.png", L"C:\\docs\\a.png"),
          "resource keys coalesce Windows roots while preserving case-sensitive file/directory spelling");
    check(NormalizeDocumentFilePath(L"C:/docs/../note.md") == L"C:\\note.md", "document metadata uses a lexical canonical absolute spelling");
    std::wstring nativePath;
    check(TryNormalizeDocumentFilePath(L"C:/docs/../note.md", nativePath, true) == DxUi::RichText::SourceResult::Success && nativePath == L"\\\\?\\C:\\note.md",
          "native file opens use the same normalized drive path with its extended prefix");
    check(TryNormalizeDocumentFilePath(L"\\\\?\\UNC\\Server\\Share\\a.png", nativePath, true) == DxUi::RichText::SourceResult::Success &&
              nativePath == L"\\\\?\\UNC\\Server\\Share\\a.png",
          "native file opens preserve the extended UNC server, share and component spellings");
    check(TryNormalizeDocumentFilePath(L"\\\\?\\C:\\docs\\..\\a.png", nativePath, true) == DxUi::RichText::SourceResult::InvalidSource &&
              nativePath == L"\\\\?\\UNC\\Server\\Share\\a.png",
          "ambiguous extended paths preserve the previous native path");
    std::wstring retainedPath = L"retained";
    check(TryNormalizeDocumentFilePath(L"relative/file.md", retainedPath) == DxUi::RichText::SourceResult::InvalidSource && retainedPath == L"retained",
          "invalid document location preserves the previous canonical path");
    std::wstring deepPath = L"C:\\";
    for (std::size_t index = 0u; index < 513u; ++index)
        deepPath.append(L"a\\");
    deepPath.append(L"file.md");
    check(TryNormalizeDocumentFilePath(deepPath, retainedPath) == DxUi::RichText::SourceResult::CapacityExceeded && retainedPath == L"retained",
          "deep document paths report bounded capacity without changing output");
    const auto contextAt = [](std::wstring text, std::wstring_view needle)
    {
        DxUi::RichText::Document document(text);
        DxUi::RichText::MarkdownParser parser;
        parser.Begin(document.Snapshot(), document.Revision(), DxUi::RichText::MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(256u);
        const auto at = text.rfind(needle) + needle.size();
        return FileReferenceInsertionContext(document.Snapshot(), document.Revision(), parser.Published(), {at, at});
    };
    const auto cellEnd = contextAt(L"| a | b |\n| - | - |\n| c | d |\n", L"d");
    check(cellEnd && cellEnd->table, "unique nonempty cell endpoint retains table context");
    const auto lastColumn = contextAt(L"a | b\n- | -\nx | y\n", L"y");
    check(lastColumn && lastColumn->table, "complete table row admits its final cell endpoint");
    const auto uniqueBeforePadding = contextAt(L"a | b | c\n- | - | -\n| x\n", L"x");
    check(uniqueBeforePadding && uniqueBeforePadding->table, "nonempty cell end before padded row boundary is unique");
    const auto paddedEnd = contextAt(L"a | b | c\n- | - | -\n| x\n", L"\n");
    check(! paddedEnd, "shared row-end ACP refuses table insertion without a geometry site");
    const auto longImage = BuildMarkdownFileReference(L"", L"C:\\" + std::wstring(22000u, L'\u6771') + L".png");
    check(longImage && longImage->size() > 65536u && longImage->size() <= DxUi::RichText::Document::MaximumUnits,
          "encoded image source past the previous document limit fits within manuscript capacity");
    check(! BuildMarkdownFileReference(L"", L"C:\\" + std::wstring(kOversizedEncodedNameUnits, L'\u6771') + L".png"),
          "encoded image source beyond manuscript capacity is refused");
}
template <typename Check> inline void FileReferences(Check&& check)
{
    using namespace DxUi::RichText::Detail;
    struct Case
    {
        const wchar_t* document;
        const wchar_t* clipboard;
        const wchar_t* expected;
    };
    const Case cases[] = {
        {L"C:\\docs\\note.md", L"C:\\docs\\report.pdf", L"[report\\.pdf](report.pdf)"},
        {L"C:\\docs\\chapters\\note.md", L"\"C:\\docs\\report.pdf\"\r\n", L"[report\\.pdf](../report.pdf)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\files\\a [b]#%.TXT", L"[a \\[b\\]\\#\\%\\.TXT](files/a%20%5Bb%5D%23%25.TXT)"},
        {L"C:\\docs\\note.md", L"D:\\files\\report.pdf", L"[report\\.pdf](file:///D:/files/report.pdf)"},
        {L"", L"C:\\files\\report.pdf", L"[report\\.pdf](file:///C:/files/report.pdf)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\\u6771\U0001f600.pdf", L"[\u6771\U0001f600\\.pdf](%E6%9D%B1%F0%9F%98%80.pdf)"},
        {L"\\\\server\\share\\docs\\note.md", L"\\\\SERVER\\share\\report.pdf", L"[report\\.pdf](../report.pdf)"},
        {L"\\\\server\\share\\note.md", L"\\\\server\\other\\report.pdf", L"[report\\.pdf](file://server/other/report.pdf)"},
        {L"C:\\DOCS\\note.md", L"c:\\docs\\report.pdf", L"[report\\.pdf](../docs/report.pdf)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\README", L"[README](README)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\.gitignore", L"[\\.gitignore](.gitignore)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\photo.png.txt", L"[photo\\.png\\.txt](photo.png.txt)"},
        {L"C:\\docs\\note.md", L"C:\\docs\\picture.SVG", L"![picture](picture.SVG)"},
    };
    for (const auto& item : cases)
    {
        const auto result = BuildMarkdownFileReference(item.document, item.clipboard);
        check(result && *result == item.expected, "file references retain complete link labels and share image relative/URI escaping rules");
    }
    for (const auto* invalid : {L"report.pdf", L"C:report.pdf", L"https://example.invalid/report.pdf", L"C:\\NUL.pdf", L"C:\\report.pdf:stream"})
        check(! BuildMarkdownFileReference(L"C:\\docs\\note.md", invalid), "non-absolute, remote and ambiguous file references remain literal");
    const auto longLink = BuildMarkdownFileReference(L"", L"C:\\" + std::wstring(22000u, L'\u6771') + L".pdf");
    check(longLink && longLink->size() > 65536u && longLink->size() <= DxUi::RichText::Document::MaximumUnits,
          "encoded file link past the previous document limit fits within manuscript capacity");
    check(! BuildMarkdownFileReference(L"", L"C:\\" + std::wstring(kOversizedEncodedNameUnits, L'\u6771') + L".pdf"),
          "encoded file link beyond manuscript capacity is refused");
}

template <typename Prepare, typename Check> inline void RetainedFileReferences(DxUi::RichTextEditor& editor, Prepare&& prepare, Check&& check)
{
    using namespace DxUi;
    using namespace DxUi::RichText;
    editor.SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor.SetMarkdownRenderingEnabled(true);
    editor.SetDocumentFilePath(L"C:\\docs\\note.md");
    editor.SetText(L"replace\r\n");
    const Selection selection{7u, 0u};
    editor.SetSelection(selection);
    prepare();
    TextClipboardContent content;
    content.filePaths        = {L"C:\\docs\\media\\a.png", L"C:\\docs\\files\\report.pdf", L"D:\\other.txt"};
    std::wstring replacement = L"sentinel";
    const auto revision      = editor.Revision();
    check(editor.TryPrepareClipboardPaste(content, replacement) &&
              replacement == L"![a](media/a.png)\r\n\r\n[report\\.pdf](files/report.pdf)\r\n\r\n[other\\.txt](file:///D:/other.txt)" &&
              editor.Revision() == revision && editor.GetSelection() == selection && ! editor.CanUndo(),
          "mixed references stage once without changing source, selection or history");
    check(editor.ReplaceSelection(replacement), "mixed references replace the backward source selection");
    prepare();
    const auto semantic = editor.GetSemanticDocument();
    check(static_cast<bool>(semantic), "mixed reference source prepares semantic roles");
    const auto& elements = semantic->Elements();
    check(std::ranges::count(elements, SemanticRole::Image, &SemanticElement::role) == 1 &&
              std::ranges::count(elements, SemanticRole::Link, &SemanticElement::role) == 2,
          "independent semantic parsing distinguishes one displayed image and two text links");
    const auto link = std::ranges::find(elements, SemanticRole::Link, &SemanticElement::role);
    check(link != elements.end() && link->name == L"report.pdf" && link->destination == L"files/report.pdf",
          "link label displays the full filename while the destination resolves relative to the document");
    std::vector<RichImageRequest> requests(0u);
    editor.TakePendingImageRequests(requests);
    check(requests.size() == 1u && requests[0].FilePath() == L"C:\\docs\\media\\a.png", "ordinary file links never request image decoding");
    check(editor.Undo() && editor.GetText() == L"replace\r\n" && editor.GetSelection() == selection && ! editor.CanUndo(),
          "one undo restores the entire mixed paste and backward selection");
    check(editor.Redo() && editor.GetText() == replacement + L"\r\n", "one redo restores the complete mixed paste");
    editor.SetText(L"ok");
    editor.SetSelection({2u, 2u});
    prepare();
    content.filePaths.push_back(L"relative.txt");
    check(editor.TryPrepareClipboardPaste(content, replacement) &&
              replacement ==
                  L"\"C\\:\\\\docs\\\\media\\\\a\\.png\"\r\n\"C\\:\\\\docs\\\\files\\\\report\\.pdf\"\r\n\"D\\:\\\\other\\.txt\"\r\n\"relative\\.txt\"",
          "an unrepresentable structured path preserves the entire displayed list as escaped literal text");
    std::wstring deepPath    = L"C:";
    std::wstring deepLiteral = L"\"C\\:";
    for (std::size_t i = 0u; i < 512u; ++i)
    {
        deepPath.append(L"\\a");
        deepLiteral.append(L"\\\\a");
    }
    check(DxUi::RichText::Detail::BuildMarkdownFileReference(L"C:\\docs\\note.md", deepPath).has_value(), "512-component file reference remains representable");
    deepPath.append(L"\\file.png");
    deepLiteral.append(L"\\\\file\\.png\"");
    check(! DxUi::RichText::Detail::BuildMarkdownFileReference(L"C:\\docs\\note.md", deepPath), "over-deep file reference is unrepresentable");
    content.filePaths        = {L"C:\\docs\\a.png", deepPath};
    replacement              = L"sentinel";
    const auto deepRevision  = editor.Revision();
    const auto deepSelection = editor.GetSelection();
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"\"C\\:\\\\docs\\\\a\\.png\"\r\n" + deepLiteral &&
              editor.GetText() == L"ok" && editor.Revision() == deepRevision && editor.GetSelection() == deepSelection && ! editor.CanUndo(),
          "an over-deep structured path preserves every path literally without changing source or history");
    check(editor.ReplaceSelection(replacement) && editor.CanUndo() && editor.Undo() && editor.GetText() == L"ok",
          "the literal deep-path list commits as one undoable edit");
    editor.SetText(L"ok");
    editor.SetSelection({2u, 2u});
    prepare();
    content.filePaths = {deepPath + L"\"bad"};
    replacement       = L"sentinel";
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" && ! editor.CanUndo(),
          "invalid over-deep paths still decline atomically");
    content.filePaths = {L"\\\\?\\C:\\docs\\a.png"};
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"![a](a.png)",
          "structured paste preserves supported extended-length Windows paths");
    content.filePaths = {L"C:\\docs\\a.png", L"relative.txt"};
    replacement       = L"sentinel";
    content.filePaths.back().assign(1u, wchar_t(0xd800));
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" && ! editor.CanUndo(),
          "malformed list declines before partial output or history");
    content.filePaths = {L"relative*[x].txt"};
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"\"relative\\*\\[x\\]\\.txt\"",
          "unrepresentable rich-mode paths remain inert literal source");
    content.filePaths = {L"\\\\?\\C:\\docs\\a.png"};
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"![a](a.png)",
          "valid extended-length paths remain admissible file references");
    for (const auto* invalid : {L"C:\\docs\\a\"b.png", L"C:\\docs\\a\nb.png", L"C:\\docs\\a\rb.png"})
    {
        content.filePaths = {invalid};
        replacement       = L"sentinel";
        check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel", "quote and line-break paths decline atomically");
    }
    content.filePaths = {L"C:\\docs\\report.pdf"};
    for (const auto invalid : {L"C:\\docs\\bad\"![image](x).png", L"C:\\docs\\line\n![image](x).png", L"C:\\docs\\line\rbreak.pdf"})
    {
        content.filePaths          = {L"C:\\docs\\a.png", invalid};
        replacement                = L"sentinel";
        const auto beforeRevision  = editor.Revision();
        const auto beforeSelection = editor.GetSelection();
        check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" &&
                  editor.Revision() == beforeRevision && editor.GetSelection() == beforeSelection && ! editor.CanUndo(),
              "invalid file paths decline without publishing a prefix, selection or history");
    }
    content.filePaths = {L"C:\\docs\\report.pdf"};
    content.filePaths.assign(TextClipboardContent::MaximumFiles + 1u, L"C:\\docs\\a.png");
    replacement = L"sentinel";
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" && ! editor.CanUndo(),
          "over-count file paste declines atomically without throwing");
    content.filePaths = {std::wstring(TextClipboardContent::MaximumFileUnits + 1u, L'x')};
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" && ! editor.CanUndo(),
          "overlong file paste declines atomically without throwing");
    auto countedPath = std::wstring(L"C:\\docs\\a");
    countedPath.push_back(L'\0');
    countedPath += L".png";
    content.filePaths = {countedPath};
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel" && editor.GetText() == L"ok" && ! editor.CanUndo(),
          "counted NUL in a file path is refused without truncation or source mutation");
    content.filePaths = {L"C:\\docs\\report.pdf"};
    editor.SetViewMode(ViewMode::Source);
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"\"C:\\docs\\report.pdf\"", "source mode keeps structured paths literal");
    editor.SetViewMode(ViewMode::Rich);
    content.filePaths.clear();
    content.text = L"\"C:\\docs\\report.pdf\"";
    for (const auto* source :
         {L"```\nraw\n```\n", L"    code\n", L"<script>raw</script>\n", L"---\nname: value\n---\n", L"`inline code`", L"[link](url)", L"![image](url)"})
    {
        editor.SetText(source);
        editor.SetSelection({5u, 5u});
        prepare();
        replacement = L"sentinel";
        check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel", "file links preserve literal source in opaque contexts");
        content.filePaths = {L"C:\\docs\\report.pdf"};
        check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"\"C:\\docs\\report.pdf\"",
              "opaque contexts retain structured file paths as quoted literal source");
        content.filePaths.clear();
    }
    editor.SetText(L"ok");
    editor.SetSelection({2u, 2u});
    prepare();
    content.filePaths = {L"C:\\docs\\a.png", L"C:\\docs\\b.pdf"};
    struct ContainerCase
    {
        std::wstring_view source, needle, separator;
        MarkdownBlockKind kind;
    };
    for (const auto& item : {ContainerCase{L"- item\n- next\n", L"item", L"\n  \n  ", MarkdownBlockKind::ListItem},
                             ContainerCase{L"> item\n> next\n", L"item", L"\n> \n> ", MarkdownBlockKind::BlockQuote},
                             ContainerCase{L"> - item\n> - next\n", L"item", L"\n>   \n>   ", MarkdownBlockKind::ListItem},
                             ContainerCase{L"- - item\n", L"item", L"\n    \n    ", MarkdownBlockKind::ListItem},
                             ContainerCase{L"> \n", L"> ", L"\n> \n> ", MarkdownBlockKind::BlockQuote},
                             ContainerCase{L"- \n", L"- ", L"\n  \n  ", MarkdownBlockKind::ListItem},
                             ContainerCase{L"ref[^n]\n\n[^n]: item\n", L"item", L"\n    \n    ", MarkdownBlockKind::FootnoteDefinition},
                             ContainerCase{L"ref[^n]\n\n[^n]: - item\n", L"item", L"\n      \n      ", MarkdownBlockKind::ListItem},
                             ContainerCase{L"ref[^n]\n\n[^n]: > item\n", L"item", L"\n    > \n    > ", MarkdownBlockKind::BlockQuote},
                             ContainerCase{L"| a | b |\n| - | - |\n| c | d |\n", L"d", L" ", MarkdownBlockKind::Table}})
    {
        editor.SetText(std::wstring(item.source));
        const auto at = item.source.find(item.needle) + item.needle.size();
        editor.SetSelection({at, at});
        prepare();
        std::wstring staged(0u, L' ');
        check(editor.TryPrepareClipboardPaste(content, staged) && staged == std::wstring(L"![a](a.png)") + std::wstring(item.separator) + L"[b\\.pdf](b.pdf)",
              "multi-file staging preserves its enclosing Markdown container");
        check(editor.ReplaceSelection(staged), "container references commit as one source transaction");
        prepare();
        const auto syntax = editor.GetMarkdownSyntax();
        check(syntax && std::ranges::any_of(syntax->Nodes(), [&](const auto& node) { return node.block.kind == item.kind; }),
              "multi-file insertion retains the enclosing list, quote or table");
        check(editor.Undo() && editor.GetText() == item.source, "container reference undo restores exact source");
    }
    for (const auto& item : {ContainerCase{L"> ```\n> code\n> ```\n", L"code", L"\n> ", MarkdownBlockKind::FencedCode},
                             ContainerCase{L"- ```\n  code\n  ```\n", L"code", L"\n  ", MarkdownBlockKind::FencedCode},
                             ContainerCase{L"`inline code`", L"code", L" ", MarkdownBlockKind::Paragraph}})
    {
        editor.SetText(std::wstring(item.source));
        const auto at = item.source.find(item.needle) + item.needle.size();
        editor.SetSelection({at, at});
        prepare();
        std::wstring staged(0u, L' ');
        check(editor.TryPrepareClipboardPaste(content, staged) &&
                  staged == std::wstring(L"\"C:\\docs\\a.png\"") + std::wstring(item.separator) + L"\"C:\\docs\\b.pdf\"",
              "multiple literal paths retain opaque container context and original spelling");
    }
    editor.SetText(L"ok");
    editor.SetSelection({2u, 2u});
    content.filePaths.clear();
    prepare();
    editor.SetReadOnly(true);
    check(! editor.TryPrepareClipboardPaste(content, replacement), "read-only rejects file-link paste");
    editor.SetReadOnly(false);
    editor.SetEnabled(false);
    check(! editor.TryPrepareClipboardPaste(content, replacement), "disabled rejects file-link paste");
    editor.SetEnabled(true);
}

inline std::vector<std::byte> DropBuffer(std::wstring_view list)
{
    std::vector<std::byte> bytes(sizeof(DROPFILES) + list.size() * sizeof(wchar_t));
    const DROPFILES header{.pFiles = sizeof(DROPFILES), .fWide = TRUE};
    std::memcpy(bytes.data(), &header, sizeof(header));
    std::memcpy(bytes.data() + sizeof(header), list.data(), list.size() * sizeof(wchar_t));
    return bytes;
}
template <typename Check> inline void Codec(Check&& check)
{
    using namespace DxUi;
    constexpr wchar_t list[] = L"C:\\a.png\0D:\\\u6771\U0001f600.jpg\0";
    const auto good          = DropBuffer(std::wstring_view(list, std::size(list)));
    TextClipboardContent output;
    output.text = L"sentinel";
    check(DecodeClipboardFilePaths(good, output) == S_OK && output.text.empty() && output.filePaths.size() == 2u &&
              output.filePaths[1] == L"D:\\\u6771\U0001f600.jpg",
          "wide CF_HDROP preserves ordered Unicode file names");
    for (unsigned variant = 0; variant < 6u; ++variant)
    {
        auto bad = good;
        DROPFILES header{};
        std::memcpy(&header, bad.data(), sizeof(header));
        if (variant == 0u)
            header.fWide = FALSE;
        if (variant == 1u)
            header.pFiles = 0u;
        if (variant == 2u)
            header.pFiles = static_cast<DWORD>(bad.size() + 2u);
        if (variant == 3u)
            header.pFiles = sizeof(header) + 1u;
        std::memcpy(bad.data(), &header, sizeof(header));
        if (variant == 4u)
            bad.resize(bad.size() - sizeof(wchar_t));
        if (variant == 5u)
        {
            const wchar_t invalid = 0xd800;
            std::memcpy(bad.data() + sizeof(header), &invalid, sizeof(invalid));
        }
        output.text = L"sentinel";
        output.filePaths.clear();
        check(FAILED(DecodeClipboardFilePaths(bad, output)) && output.text == L"sentinel" && output.filePaths.empty(),
              "malformed/ANSI/unterminated file lists preserve caller output");
    }
    constexpr wchar_t empty[] = {0, 0};
    check(DecodeClipboardFilePaths(DropBuffer(std::wstring_view(empty, 2u)), output) == S_FALSE && output.text == L"sentinel",
          "empty file lists request Unicode fallback without publication");
    std::wstring many(0u, L' ');
    for (unsigned i = 0; i < 17u; ++i)
        many.append(L"C:\\a.png").push_back(0);
    many.push_back(0);
    check(DecodeClipboardFilePaths(DropBuffer(many), output) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && output.text == L"sentinel",
          "file-count capacity fails before publication");
}
template <typename Prepare, typename Check> inline void Retained(DxUi::RichTextEditor& editor, Prepare&& prepare, Check&& check)
{
    using namespace DxUi;
    using namespace DxUi::RichText;
    editor.SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor.SetMarkdownRenderingEnabled(true);
    editor.SetText(L"begin\n");
    editor.SetSelection({6u, 6u});
    prepare();
    const auto revision  = editor.Revision();
    const auto selection = editor.GetSelection();
    editor.SetDocumentFilePath(L"C:/docs/note.md");
    check(editor.GetDocumentFilePath() == L"C:\\docs\\note.md" && editor.Revision() == revision && editor.GetSelection() == selection && ! editor.CanUndo(),
          "document location is metadata with no source or history transaction");
    check(editor.TrySetDocumentFilePath(L"relative/file.md") == SourceResult::InvalidSource && editor.GetDocumentFilePath() == L"C:\\docs\\note.md" &&
              editor.Revision() == revision && editor.GetSelection() == selection,
          "invalid document location leaves metadata, source and selection unchanged");
    prepare();
    TextClipboardContent content;
    content.text             = L"\"C:\\docs\\media\\a #.png\"";
    std::wstring replacement = L"sentinel";
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"![a \\#](media/a%20%23.png)" && editor.Revision() == revision,
          "image paste preparation is pure and emits Markdown");
    check(editor.ReplaceSelection(replacement) && editor.GetText() == L"begin\n![a \\#](media/a%20%23.png)", "prepared image commits once as source");
    prepare();
    const auto semantic = editor.GetSemanticDocument();
    check(static_cast<bool>(semantic), "image paste prepares current semantic source");
    const auto image = std::ranges::find(semantic->Elements(), SemanticRole::Image, &SemanticElement::role);
    check(image != semantic->Elements().end() && image->name == L"a #" && image->destination == L"media/a%20%23.png",
          "emitted source independently parses into the intended image alternative and URI");
    check(editor.Undo() && editor.GetText() == L"begin\n" && editor.GetSelection() == selection && ! editor.CanUndo(),
          "one undo restores complete image insertion and selection");
    check(editor.Redo() && editor.GetText().ends_with(replacement), "image insertion is redoable");
    editor.SetText(L"\n");
    editor.SetSelection({1u, 1u});
    prepare();
    content.filePaths = {L"C:\\docs\\a.png", L"C:\\docs\\b.jpg"};
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"![a](a.png)\n\n![b](b.jpg)",
          "multiple images remain distinct Markdown paragraphs in source EOL style");
    content.filePaths.push_back(L"C:\\docs\\notes.txt");
    check(editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"![a](a.png)\n\n![b](b.jpg)\n\n[notes\\.txt](notes.txt)",
          "mixed file lists preserve order with displayed images and full-filename links");
    content.filePaths.clear();
    content.text = L"C:\\docs\\a.png";
    for (const auto* text :
         {L"```\nraw\n```\n", L"    code\n", L"<script>raw</script>\n", L"---\nname: value\n---\n", L"`inline code`", L"[link](url)", L"![image](url)"})
    {
        editor.SetText(text);
        editor.SetSelection({5u, 5u});
        prepare();
        replacement = L"sentinel";
        check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel",
              "opaque code/HTML/metadata contexts preserve literal pasted text");
    }
    editor.SetText(L"ok");
    editor.SetSelection({2u, 2u});
    prepare();
    editor.SetViewMode(ViewMode::Source);
    replacement = L"sentinel";
    check(! editor.TryPrepareClipboardPaste(content, replacement) && replacement == L"sentinel", "source mode keeps literal clipboard source");
    editor.SetViewMode(ViewMode::Rich);
    prepare();
    editor.SetReadOnly(true);
    check(! editor.TryPrepareClipboardPaste(content, replacement), "read-only image paste is rejected");
    editor.SetReadOnly(false);
    editor.SetEnabled(false);
    check(! editor.TryPrepareClipboardPaste(content, replacement), "disabled image paste is rejected");
    editor.SetEnabled(true);
}
} // namespace RichImagePathTests
