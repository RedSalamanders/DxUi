#include "Controls.Tests.RichSemantic.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.RichSemantic.h"
#include "Support.Tests.RichSemanticEditor.h"
namespace
{
void TestRichSemanticCoordinateOracles()
{
    RichSemanticTests::Run(RichSemanticTests::CoordinateOracles);
}
void TestRichSemanticUnicodeAndAdmission()
{
    RichSemanticTests::Run(RichSemanticTests::UnicodeAndAdmission);
}
void TestRichSemanticTransactionOracles()
{
    RichSemanticTests::Run(RichSemanticTests::TransactionOracles);
}
void TestRichSemanticTransactionRejections()
{
    RichSemanticTests::Run(RichSemanticTests::TransactionRejections);
}
void TestRichSemanticNativeRetainedTransactions()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::SemanticGeometryReuse(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare semantic reuse"); });
        RichSemanticEditorTests::SourceWindowUnicodeParity();
        RichSemanticEditorTests::RichSourceWindowParity();
        RichSemanticEditorTests::PendingSourceWindowTransport(window.Host());
        RichSemanticEditorTests::PendingRichSourceWindowTransport(window.Host());
        RichSemanticEditorTests::UrlOnSelectionPaste(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare URL paste"); });
        RichSemanticEditorTests::SemanticWords(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare semantic word viewport"); });
        RichSemanticEditorTests::SemanticDirection(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare paragraph direction"); });
        RichSemanticEditorTests::InlineExtensions(window.Host(),
                                                  [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare inline extension styles"); });
        RichSemanticEditorTests::WikiTargets(window.Host(), [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare wiki targets"); });
        RichSemanticEditorTests::InlineScriptFallback(window.Host(),
                                                      [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare inline script fallback"); });
        RichSemanticEditorTests::SourceHorizontalAndGuides(window.Host(),
                                                           [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare source guides"); });
        RichSemanticEditorTests::RichTableHorizontalOverflow(window.Host(),
                                                             [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare table overflow"); });
        RichSemanticEditorTests::Transactions(window.Host(),
                                              [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native source transaction"); });
    });
}
void TestRichMarkdownStructuralListsAndHeadings()
{
    RichSemanticTests::Run(RichCommandTests::ListsAndHeadings);
}
void TestRichMarkdownStructuralInlineTasksLinks()
{
    RichSemanticTests::Run(RichCommandTests::InlineTasksLinks);
}
void TestRichMarkdownStructuralTables()
{
    RichSemanticTests::Run(RichCommandTests::Tables);
    RichSemanticTests::Run(RichCommandTests::MoveLinesAndItems);
}
void TestRichMarkdownStructuralGuardsAndDeletion()
{
    RichSemanticTests::Run(RichCommandTests::GuardsAndDeletion);
}
void TestRichMarkdownNativeStructuralCommands()
{
    AttachedHostWindow window;
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::StructuralCommands(window.Host(),
                                                    [&] { Require(PrepareNativeContentForTests(window.Host()), "prepare native structural command"); });
    });
}
void TestRichMarkdownNativeHostStructuralRouting()
{
    AttachedHostWindow window;
    auto& host         = window.Host();
    const auto message = [&](UINT msg, WPARAM value)
    {
        bool handled = false;
        host.HandleMessage(window.Hwnd(), msg, value, 0, handled);
        return handled;
    };
    RichSemanticTests::Run([&]
    {
        RichSemanticEditorTests::StructuralHostRouting(host,
                                                       [&] { Require(PrepareNativeContentForTests(host), "prepare structural host routing"); },
                                                       [&](UINT key, UINT modifiers)
        {
            if (modifiers & MK_SHIFT)
                message(WM_KEYDOWN, VK_SHIFT);
            if (modifiers & MK_CONTROL)
                message(WM_KEYDOWN, VK_CONTROL);
            const bool handled = message(WM_KEYDOWN, key);
            message(WM_KEYUP, key);
            if (modifiers & MK_CONTROL)
                message(WM_KEYUP, VK_CONTROL);
            if (modifiers & MK_SHIFT)
                message(WM_KEYUP, VK_SHIFT);
            return handled;
        },
                                                       [&](wchar_t value, UINT) { return message(WM_CHAR, value); });
    });
}
void TestRichMarkdownHeadingBackspaceBeforePreparation()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host         = window.Host();
    auto root          = std::make_unique<DxUi::RichTextEditor>();
    auto* const editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetBounds(D2D1::RectF(0.f, 0.f, 440.f, 220.f));
    host.SetRoot(std::move(root));
    host.SetFocusControl(editor, false);
    const auto check = [&](ViewMode mode,
                           std::wstring_view source,
                           std::wstring_view afterGraphemes,
                           std::wstring_view afterBoundary,
                           size_t title,
                           size_t boundary,
                           size_t graphemes = 1u)
    {
        editor->SetViewMode(mode);
        editor->SetText(std::wstring(source));
        Require(PrepareNativeContentForTests(host), "prepare the native title before editing");
        editor->SetSelection({title + graphemes, title + graphemes});
        for (size_t erased = 0u; erased < graphemes; ++erased)
            Require(editor->OnKeyDown(host, VK_BACK, 0u), "Backspace erases a heading grapheme");
        Require(editor->GetText() == afterGraphemes && editor->GetSelection() == Selection{title, title},
                "ordinary Backspace removes visible graphemes and reaches the title start");
        Require(! editor->GetAcknowledgedSemanticDocument(host), "the boundary Backspace arrives before the replacement frame");
        const bool handled = editor->OnKeyDown(host, VK_BACK, 0u);
        const bool correct = handled && editor->GetText() == afterBoundary && editor->GetSelection() == Selection{boundary, boundary};
        if (! correct)
            std::cerr << "Backspace handled " << handled << ", source '" << EncodeUtf8(editor->GetText()) << "', caret " << editor->GetSelection().caret
                      << '\n';
        Require(correct, "the boundary Backspace follows the visible heading or explicit source ownership");
        Require(editor->Undo() && editor->GetText() == afterGraphemes && editor->GetSelection() == Selection{title, title},
                "undo restores the exact title source and caret in one transaction");
        Require(editor->Redo() && editor->GetText() == afterBoundary && editor->GetSelection() == Selection{boundary, boundary},
                "redo restores the structural edit and rendered caret anchor");
    };

    check(
        ViewMode::Rich, L"Before\r\n\r\n# Title\r\n\r\nAfter\r\n", L"Before\r\n\r\n# itle\r\n\r\nAfter\r\n", L"Before\r\n\r\nitle\r\n\r\nAfter\r\n", 12u, 10u);
    check(ViewMode::Rich, L"> ### XXTitle ###\r\n", L"> ### Title ###\r\n", L"> Title \r\n", 6u, 2u, 2u);
    check(ViewMode::Rich, L"Title\r\n=====\r\n\r\nAfter\r\n", L"itle\r\n=====\r\n\r\nAfter\r\n", L"itle\r\n\r\nAfter\r\n", 0u, 0u);
    check(ViewMode::Rich, L"\\# Title\n", L"\\# itle\n", L"\\#itle\n", 3u, 2u);
    check(ViewMode::Source, L"# Title\n", L"# itle\n", L"#itle\n", 2u, 1u);
}
void TestRichMarkdownHeadingEraseUsesVisibleContent()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host         = window.Host();
    auto root          = std::make_unique<DxUi::RichTextEditor>();
    auto* const editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetBounds(D2D1::RectF(0.f, 0.f, 440.f, 220.f));
    host.SetRoot(std::move(root));
    host.SetFocusControl(editor, false);

    constexpr std::wstring_view source = L"## **Abstract** ##\r\n\r\nBody\r\n";
    constexpr std::array<UINT, 2u> eraseKeys{VK_BACK, VK_DELETE};
    for (const bool backwardsSelection : {false, true})
        for (const auto erase : eraseKeys)
        {
            editor->SetText(std::wstring(source));
            Require(PrepareNativeContentForTests(host), "prepare the visual heading selection");
            editor->SetSelection({5u, 5u});
            const UINT start = backwardsSelection ? VK_END : VK_HOME;
            const UINT end   = backwardsSelection ? VK_HOME : VK_END;
            Require(editor->OnKeyDown(host, start, 0u) && editor->OnKeyDown(host, end, MK_SHIFT), "extend the selection by visible heading edges");
            const auto selection = editor->GetSelection();
            Require(selection.Start() <= 5u && selection.End() >= 13u && (selection.anchor > selection.caret) == backwardsSelection,
                    "the keyboard selects the visible title in the requested direction");
            Require(editor->OnKeyDown(host, erase, 0u) && editor->GetText() == L"\r\n\r\nBody\r\n" && editor->GetSelection() == Selection{0u, 0u},
                    "erasing the complete visual title also removes its heading and inline markers");
            Require(editor->Undo() && editor->GetText() == source && editor->GetSelection() == selection,
                    "undo restores markup, CRLF and the directed selection");
        }

    for (const auto erase : eraseKeys)
    {
        editor->SetText(L"> ## X ##\n");
        Require(PrepareNativeContentForTests(host), "prepare a single-character quoted heading");
        const auto caret = erase == VK_BACK ? 6u : 5u;
        editor->SetSelection({caret, caret});
        Require(editor->OnKeyDown(host, erase, 0u) && editor->GetText() == L"> \n" && editor->GetSelection() == Selection{2u, 2u},
                "the final heading character and its markers are one deletion inside the quote");
        Require(editor->Undo() && editor->GetText() == L"> ## X ##\n" && editor->GetSelection() == Selection{caret, caret},
                "one undo recovers the heading and quote boundary");
    }

    for (const bool settle : {false, true})
    {
        editor->SetText(L"NoteX\r\n\r\n## Abstract ##\r\n");
        Require(PrepareNativeContentForTests(host), "prepare the paragraph followed by a heading");
        editor->SetSelection({4u, 4u});
        Require(editor->OnKeyDown(host, VK_DELETE, 0u) && editor->GetText() == L"Note\r\n\r\n## Abstract ##\r\n",
                "the first Delete only erases the visible character");
        if (settle)
            Require(PrepareNativeContentForTests(host), "settle heading join comparison");
        Require(editor->OnKeyDown(host, VK_DELETE, 0u) && editor->GetText() == L"Note Abstract\r\n" && editor->GetSelection() == Selection{4u, 4u},
                "Delete joins the heading's text without exposing its opening or closing markers");
        Require(editor->Undo() && editor->GetText() == L"Note\r\n\r\n## Abstract ##\r\n" && editor->GetSelection() == Selection{4u, 4u},
                "the join is one reversible structural edit");
    }
}
void TestRichMarkdownTaskBackspaceBeforePreparation()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host         = window.Host();
    auto root          = std::make_unique<DxUi::RichTextEditor>();
    auto* const editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetBounds(D2D1::RectF(0.f, 0.f, 440.f, 220.f));
    host.SetRoot(std::move(root));
    host.SetFocusControl(editor, false);

    const auto check = [&](std::wstring_view source, std::wstring_view erased, std::wstring_view joined, size_t start, size_t edge, size_t end, UINT key)
    {
        const Selection entry{start, start}, boundary{edge, edge}, result{end, end};
        for (const bool settle : {true, false})
        {
            editor->SetText(std::wstring(source));
            Require(PrepareNativeContentForTests(host), "prepare list items before editing");
            editor->SetSelection(entry);
            Require(editor->OnKeyDown(host, key, 0u) && editor->GetText() == erased && editor->GetSelection() == boundary,
                    "the first erasure removes one grapheme and keeps all list prefixes");
            Require(! editor->GetAcknowledgedSemanticDocument(host), "the first erasure retires prepared list geometry");
            if (settle)
                Require(PrepareNativeContentForTests(host), "settle the comparison before joining list items");
            const auto handled = editor->OnKeyDown(host, key, 0u);
            if (! handled || editor->GetText() != joined || editor->GetSelection() != result)
                std::cerr << "list edit settled=" << settle << " actual '" << EncodeUtf8(editor->GetText()) << "' caret=" << editor->GetSelection().caret
                          << '\n';
            Require(handled && editor->GetText() == joined && editor->GetSelection() == result,
                    "the structural edit preserves the preceding item and places the caret at the join or outdent");
            Require(editor->Undo() && editor->GetText() == erased && editor->GetSelection() == boundary && editor->Redo() && editor->GetText() == joined &&
                        editor->GetSelection() == result,
                    "the boundary edit is a separate reversible transaction");
            Require(editor->Undo() && editor->Undo() && editor->GetText() == source && editor->GetSelection() == entry && ! editor->CanUndo(),
                    "two undos recover exact indentation, line endings and the original caret");
        }
    };
    check(L"- [x] first\r\n- [ ] Xa\r\n\r\nAfter\n", L"- [x] first\r\n- [ ] a\r\n\r\nAfter\n", L"- [x] first a\r\n\r\nAfter\n", 20u, 19u, 11u, VK_BACK);
    check(L"- parent\n  - one\r\n  - e\u0301two\n", L"- parent\n  - one\r\n  - two\n", L"- parent\n  - one two\n", 24u, 22u, 16u, VK_BACK);
    check(L"10. Parent\n    - first\r\n\t- Xtwo\n", L"10. Parent\n    - first\r\n\t- two\n", L"10. Parent\n    - first two\n", 28u, 27u, 22u, VK_BACK);
    check(L"1. Parent\r\n   1. firstX\r\n   2.\tsecond\n",
          L"1. Parent\r\n   1. first\r\n   2.\tsecond\n",
          L"1. Parent\r\n   1. first second\n",
          22u,
          22u,
          22u,
          VK_DELETE);
    check(L"- parent\n  - Xchild\r\n", L"- parent\n  - child\r\n", L"- parent\n- child\r\n", 14u, 13u, 11u, VK_BACK);
}
void TestRichMarkdownEnterAfterHeading()
{
    using namespace DxUi::RichText;
    AttachedHostWindow window;
    auto& host         = window.Host();
    auto root          = std::make_unique<DxUi::RichTextEditor>();
    auto* const editor = root.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(root));
    host.SetFocusControl(editor, false);
    const auto check =
        [&](ViewMode mode, std::wstring_view before, size_t entry, std::wstring_view after, size_t result, std::ptrdiff_t headings, UINT key = VK_RETURN)
    {
        editor->SetViewMode(mode);
        editor->SetText(std::wstring(before));
        Require(PrepareNativeContentForTests(host), "prepare the title before Enter");
        editor->SetSelection({entry, entry});
        Require(editor->OnKeyDown(host, key, 0u) && (key != VK_RETURN || editor->OnChar(host, L'\r', 0u)), "the edit takes the ordinary native input route");
        if (editor->GetText() != after)
            std::cerr << "Enter source '" << EncodeUtf8(editor->GetText()) << "', caret " << editor->GetSelection().caret << '\n';
        Require(editor->GetText() == after && editor->GetSelection() == Selection{result, result}, "Enter preserves the expected heading source and caret");
        Require(PrepareNativeContentForTests(host), "publish the graphical result");
        if (mode == ViewMode::Rich)
        {
            const auto semantic = editor->GetAcknowledgedSemanticDocument(host);
            Require(semantic && std::ranges::count(semantic->Elements(), SemanticRole::Heading, &SemanticElement::role) == headings &&
                        semantic->Map().Display().find(L'#') == std::wstring_view::npos,
                    "the title keeps its intended graphical role without displaying delimiters");
        }
        Require(editor->Undo() && editor->GetText() == before && editor->GetSelection() == Selection{entry, entry} && ! editor->CanUndo(),
                "one undo restores the entire heading source and original caret");
        Require(editor->Redo() && editor->GetText() == after && editor->GetSelection() == Selection{result, result}, "redo replays the paragraph boundary");
    };
    check(ViewMode::Rich, L"# Title ###\r\nNext\r\n", 7u, L"# Title ###\r\n\r\nNext\r\n", 13u, 1u);
    check(ViewMode::Rich, L"> Title\r\n> ----\r\n>\r\n", 7u, L"> Title\r\n> ----\r\n> \r\n>\r\n", 19u, 1u);
    check(ViewMode::Rich, L"# \nProse\n", 2u, L"\nProse\n", 0u, 0u);
    check(ViewMode::Rich, L"# \r\n\r\nBody\r\n", 2u, L"\r\n\r\nBody\r\n", 0u, 0u, VK_BACK);
    check(ViewMode::Source, L"# Title ###\r\nNext\r\n", 7u, L"# Title\r\n ###\r\nNext\r\n", 9u, 0u);
}
} // namespace
void RunRichSemanticTests()
{
    DXUI_RUN_TEST(TestRichSemanticCoordinateOracles);
    DXUI_RUN_TEST(TestRichSemanticUnicodeAndAdmission);
    DXUI_RUN_TEST(TestRichSemanticTransactionOracles);
    DXUI_RUN_TEST(TestRichSemanticTransactionRejections);
    DXUI_RUN_TEST(TestRichSemanticNativeRetainedTransactions);
    DXUI_RUN_TEST(TestRichMarkdownStructuralListsAndHeadings);
    DXUI_RUN_TEST(TestRichMarkdownStructuralInlineTasksLinks);
    DXUI_RUN_TEST(TestRichMarkdownStructuralTables);
    DXUI_RUN_TEST(TestRichMarkdownStructuralGuardsAndDeletion);
    DXUI_RUN_TEST(TestRichMarkdownNativeStructuralCommands);
    DXUI_RUN_TEST(TestRichMarkdownNativeHostStructuralRouting);
    DXUI_RUN_TEST(TestRichMarkdownHeadingBackspaceBeforePreparation);
    DXUI_RUN_TEST(TestRichMarkdownHeadingEraseUsesVisibleContent);
    DXUI_RUN_TEST(TestRichMarkdownTaskBackspaceBeforePreparation);
    DXUI_RUN_TEST(TestRichMarkdownEnterAfterHeading);
}
