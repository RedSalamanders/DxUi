#include "Controls.Tests.RichTextEditor.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.RichMarkdown.h"
#include "Controls/DxUi.RichEditorLayout.h"
#include "Controls/TextClipboard.h"
#include "Support.Tests.ClipboardFixture.h"
#include "Support.Tests.FatalChildren.h"
#include "Support.Tests.Footnotes.h"
#include "Support.Tests.MarkdownBlocks.h"
#include "Support.Tests.MarkdownCapacity.h"
#include "Support.Tests.MarkdownInlines.h"
#include "Support.Tests.RichImage.h"
#include "Support.Tests.RichImagePaths.h"
#include "Support.Tests.RichImageResources.h"
#include "Support.Tests.SemanticDiagrams.h"
#include "Support.Tests.SemanticSourceBlock.h"
#include "Support/WorkCounters.h"
#include <DxUi/ControlCatalog.h>
#include <DxUi/Failure.h>
#include <DxUi/RichSemanticDocument.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <wincodec.h>

namespace
{
using namespace DxUi;
using namespace DxUi::RichText;

class RichEditorClipboard final : public TextClipboard
{
public:
    RichEditorClipboard() : previous(testTextClipboard)
    {
        testTextClipboard = this;
    }
    ~RichEditorClipboard()
    {
        testTextClipboard = previous;
    }
    TextClipboard* previous;
    std::wstring text;
    bool busy = false;
    std::function<void()> afterRead;
    std::function<void()> afterWrite;
    HRESULT Read(HWND, std::wstring& out) noexcept override
    {
        if (busy)
            return E_ACCESSDENIED;
        try
        {
            out = text;
            if (auto callback = std::exchange(afterRead, {}))
                callback();
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
    HRESULT Write(HWND, std::wstring_view value) noexcept override
    {
        if (busy)
            return E_ACCESSDENIED;
        try
        {
            text = value;
            if (auto callback = std::exchange(afterWrite, {}))
                callback();
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    }
};

void RenderEditor(AttachedHostWindow& window)
{
    Require(PrepareNativeContentForTests(window.Host()), "native retained rich-text owner turns finish preparation");
}

void TestRichTextEditorTransactionsAndValidation()
{
    ControlHost host;
    RichTextEditor editor(L"abc");
    size_t changes = 0;
    editor.SetOnTextChanged([&] { ++changes; });
    editor.SetSelection({3, 1});
    Require(editor.ReplaceSelection(L"\U0001f600"), "replace backwards selection");
    Require(editor.GetText() == L"a\U0001f600" && editor.GetSelection() == Selection{3, 3}, "source transaction and caret");
    Require(editor.Undo() && editor.GetText() == L"abc" && editor.GetSelection() == Selection{3, 1}, "undo restores source and direction");
    Require(editor.Redo() && editor.GetText() == L"a\U0001f600" && changes == 3, "redo and one notification per change");
    const auto revision = editor.Revision();
    const auto snapshot = editor.Snapshot();
    Require(editor.TrySetSelection({2, 2}) == SourceResult::InvalidRange, "split scalar selection is refused");
    Require(editor.TrySetText(std::wstring(1, wchar_t(0xd800))) == SourceResult::InvalidSource, "invalid source is refused");
    Require(! editor.ReplaceSelection(std::wstring(Document::MaximumUnits + 1, L'x')), "over-capacity replacement is refused");
    Require(editor.TrySetViewMode(static_cast<ViewMode>(99)) == SourceResult::InvalidSource, "invalid view mode is refused");
    Require(editor.Revision() == revision && snapshot.Text() == editor.GetText() && changes == 3, "rejections preserve source history and callbacks");
    editor.SetReadOnly(true);
    Require(! editor.ReplaceSelection(L"x") && ! editor.Undo() && ! editor.Redo() && ! editor.ToggleFormatting(L"**"), "read-only blocks source commands");
    Require(! editor.OnChar(host, L'x', 0), "read-only rejects character input");
    Require(editor.OnSelectAll(host) && editor.GetSelection() == Selection{0, 3}, "read-only retains selection");
    editor.SetReadOnly(false);
    editor.SetEnabled(false);
    Require(! editor.ReplaceSelection(L"x") && ! editor.OnSelectAll(host) && ! editor.OnKeyDown(host, VK_DELETE, 0), "disabled blocks interaction");
    editor.SetEnabled(true);
    editor.SetText(L"new");
    Require(! editor.CanUndo() && ! editor.CanRedo() && changes == 3, "SetText resets history without application notification");
}

void TestRichTextEditorDocumentExchangeRetainsIndependentHistory()
{
    RichTextEditor editor(L"alpha\r\n");
    editor.SetSelection({5, 0});
    Require(editor.ReplaceSelection(L"first") && editor.ReplaceSelection(L"!") && editor.Undo(), "seed the first Undo and Redo histories");
    const auto first          = editor.Snapshot();
    const auto firstSelection = editor.GetSelection();
    Document other(L"beta\U0001f600\n");
    other.SetSelection({4, 0});
    Require(other.ReplaceSelection(L"second"), "seed the second independent history");
    const auto second          = other.Snapshot();
    const auto secondSelection = other.GetSelection();
    unsigned edits{}, selections{};
    editor.SetOnTextChanged([&] { ++edits; });
    editor.SetOnSelectionChanged([&] { ++selections; });
    for (unsigned turn = 0; turn < 3; ++turn)
    {
        Require(editor.ExchangeDocumentState(other) && editor.Snapshot().IsSameRevision(second) && editor.GetSelection() == secondSelection &&
                    other.Snapshot().IsSameRevision(first) && other.GetSelection() == firstSelection && edits == turn * 4u,
                "document exchange retains exact immutable source and oriented selection without a text-edit callback");
        Require(editor.Undo() && editor.GetText() == L"beta\U0001f600\n" && editor.Redo() && editor.GetText() == second.Text(),
                "second document Undo and Redo stay independent");
        Require(editor.ExchangeDocumentState(other) && editor.Snapshot().IsSameRevision(first) && editor.GetSelection() == firstSelection && editor.CanUndo() &&
                    editor.CanRedo(),
                "returning to the first document retains both history branches");
        Require(editor.Redo() && editor.GetText() == L"first!\r\n" && editor.Undo() && editor.GetText() == first.Text(),
                "the original Redo branch survives repeated document switches");
    }
    Require(selections >= 6u, "each accepted binding exchange publishes its source selection");
    editor.SetReadOnly(true);
    Require(! editor.ExchangeDocumentState(other) && editor.Snapshot().IsSameRevision(first) && other.Snapshot().IsSameRevision(second),
            "read-only refusal retains both complete documents");
    editor.SetReadOnly(false);
    editor.SetEnabled(false);
    Require(! editor.ExchangeDocumentState(other), "disabled document exchange is atomic");
    editor.SetEnabled(true);
    Require(other.ReplaceTransient(L"preview", {0, 0}) && ! editor.ExchangeDocumentState(other) && editor.Snapshot().IsSameRevision(first),
            "an incoming transient text-service preview cannot be detached from its owner");
    std::unique_ptr<RichTextEditor> retiring = std::make_unique<RichTextEditor>(L"owned");
    Document replacement(L"replacement");
    retiring->SetOnSelectionChanged([&] { retiring.reset(); });
    Require(retiring->ExchangeDocumentState(replacement) && ! retiring && replacement.Text() == L"owned",
            "a binding selection callback may retire its editor after the exchange commits");
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(L"# Alpha");
    auto* native = owned.get();
    native->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    native->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    RenderEditor(window);
    Require(static_cast<bool>(native->GetSemanticDocument()), "first binding publishes native Markdown");
    Document equalRevision(L"# Beta");
    Require(native->Revision() == equalRevision.Revision() && native->ExchangeDocumentState(equalRevision) && ! native->GetMarkdownSyntax() &&
                ! native->GetSemanticDocument(),
            "equal numeric revisions in another document cannot expose old syntax or semantic objects");
    RenderEditor(window);
    Require(native->GetSemanticDocument() && native->GetSemanticDocument()->Syntax()->Source() == L"# Beta" && equalRevision.Text() == L"# Alpha" &&
                ! native->CanUndo(),
            "replacement binding prepares its own source without adding an Undo entry");
}

void TestRichTextEditorBlockInsertWrapsExactSelection()
{
    struct Fixture
    {
        std::wstring_view source;
        Selection selection;
        std::wstring_view quote, code;
    };
    constexpr std::array fixtures{
        Fixture{L"before selected after", {7u, 15u}, L"before \r\n\r\n> selected\r\n\r\n after", L"before \r\n\r\n```text\r\nselected\r\n```\r\n\r\n after"},
        Fixture{L"one\n\nthree\n", {0u, 11u}, L"> one\n> \n> three\n", L"```text\none\n\nthree\n```\n"},
        Fixture{L"α 😀\r\nβ", {0u, 7u}, L"> α 😀\r\n> β", L"```text\r\nα 😀\r\nβ\r\n```"},
        Fixture{L"a\rb\r", {0u, 4u}, L"> a\r> b\r", L"```text\ra\rb\r```\r"},
        Fixture{L"head\n\none\r\ntwo\rtail\n\nend", {6u, 19u}, L"head\n\n> one\r\n> two\r> tail\n\nend", L"head\n\n```text\none\r\ntwo\rtail\n```\n\nend"},
        Fixture{L"```\ncode\n```", {0u, 12u}, L"> ```\n> code\n> ```", L"````text\n```\ncode\n```\n````"}};
    for (const auto mode : {ViewMode::Rich, ViewMode::Source})
        for (const auto& fixture : fixtures)
            for (const bool quote : {false, true})
                for (const bool backwards : {false, true})
                {
                    RichTextEditor editor{std::wstring(fixture.source)};
                    editor.SetViewMode(mode);
                    const Selection before = backwards ? Selection{fixture.selection.caret, fixture.selection.anchor} : fixture.selection;
                    editor.SetSelection(before);
                    const auto snapshot = editor.Snapshot();
                    size_t changes      = 0u;
                    editor.SetOnTextChanged([&] { ++changes; });
                    Require(editor.WrapSelectionInMarkdownBlock(quote ? MarkdownBlockKind::BlockQuote : MarkdownBlockKind::FencedCode,
                                                                quote ? std::wstring_view{} : std::wstring_view(L"text")),
                            "Insert transforms selected source in either presentation mode");
                    Require(editor.GetText() == (quote ? fixture.quote : fixture.code) && changes == 1u && editor.CanUndo(),
                            "block insertion preserves exact selected and outside spelling with one notification");
                    const auto after = editor.GetSelection();
                    Require((after.anchor > after.caret) == backwards, "block insertion retains selection direction");
                    if (! quote)
                        Require(editor.GetText().substr(after.Start(), after.End() - after.Start()) ==
                                    fixture.source.substr(before.Start(), before.End() - before.Start()),
                                "fenced code keeps the exact original payload selected");
                    const auto transformed = editor.Snapshot();
                    Require(editor.Undo() && editor.Snapshot().IsSameRevision(snapshot) && editor.GetSelection() == before && changes == 2u &&
                                ! editor.CanUndo(),
                            "one undo restores exact source, direction and prior history");
                    Require(editor.Redo() && editor.Snapshot().IsSameRevision(transformed) && editor.GetSelection() == after && changes == 3u &&
                                ! editor.CanRedo(),
                            "one redo restores the entire block transformation and selection");
                }
}

void TestRichTextEditorBlockInsertDeclinesAtomically()
{
    RichTextEditor editor(L"retain this source");
    editor.SetSelection({0u, 6u});
    const auto original = editor.Snapshot();
    const auto before   = editor.GetSelection();
    size_t changes      = 0u;
    editor.SetOnTextChanged([&] { ++changes; });
    const auto unchanged = [&]
    {
        Require(editor.Snapshot().IsSameRevision(original) && editor.GetSelection() == before && ! editor.CanUndo() && ! editor.CanRedo() && changes == 0u,
                "declined block insertion preserves exact source, selection, history and notifications");
    };
    editor.SetReadOnly(true);
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::BlockQuote), "read-only refuses block insertion");
    unchanged();
    editor.SetReadOnly(false);
    editor.SetEnabled(false);
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::FencedCode), "disabled refuses block insertion");
    unchanged();
    editor.SetEnabled(true);
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::Paragraph), "unsupported block kind is checked");
    unchanged();
    for (const auto language : {std::wstring_view(L"bad\ninfo"), std::wstring_view(L"bad`info"), std::wstring_view(L"a\0b", 3u)})
    {
        Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::FencedCode, language), "invalid code language is checked before editing");
        unchanged();
    }
    editor.SetSelection({3u, 3u});
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::BlockQuote) && editor.Snapshot().IsSameRevision(original) && ! editor.CanUndo(),
            "an empty selection is left to the application's insertion policy");
    editor.SetText(std::wstring(Document::MaximumUnits, L'x'));
    editor.SetSelection({4u, 8u});
    const auto full = editor.Snapshot();
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::BlockQuote) && editor.Snapshot().IsSameRevision(full) &&
                editor.GetSelection() == Selection{4u, 8u} && ! editor.CanUndo() && changes == 0u,
            "capacity refusal never partially replaces selected text");
    editor.SetText(std::wstring(Document::MaximumUnits / 2u, L'`'));
    editor.SetSelection({0u, editor.GetText().size()});
    const auto fenceSource    = editor.Snapshot();
    const auto fenceSelection = editor.GetSelection();
    Require(! editor.WrapSelectionInMarkdownBlock(MarkdownBlockKind::FencedCode) && editor.Snapshot().IsSameRevision(fenceSource) &&
                editor.GetSelection() == fenceSelection && ! editor.CanUndo() && changes == 0u,
            "expanded code fences refuse capacity without publishing edits or history");
    class PreviewEditor final : public RichTextEditor
    {
    public:
        using RichTextEditor::ExportTextInputState;
        using RichTextEditor::ImportTextInputState;
        using RichTextEditor::RichTextEditor;
        PreviewEditor(const PreviewEditor&)            = delete;
        PreviewEditor& operator=(const PreviewEditor&) = delete;
        PreviewEditor(PreviewEditor&&)                 = delete;
        PreviewEditor& operator=(PreviewEditor&&)      = delete;
    };
    ControlHost host;
    auto owned    = std::make_unique<PreviewEditor>(L"saved");
    auto* preview = owned.get();
    host.SetRoot(std::move(owned));
    TextInputState state;
    Require(preview->ExportTextInputState(state), "export text-service baseline");
    state.text                 = L"preview";
    state.selectionAnchorIndex = 0u;
    state.caretIndex           = state.text.size();
    Require(preview->ImportTextInputState(host, state, false), "admit an uncommitted text-service preview");
    const auto previewSource = preview->Snapshot();
    Require(! preview->WrapSelectionInMarkdownBlock(MarkdownBlockKind::FencedCode) && preview->Snapshot().IsSameRevision(previewSource) &&
                preview->GetSelection() == Selection{0u, 7u} && ! preview->CanUndo(),
            "an uncommitted text-service preview is never consumed by block insertion");
}

void TestRichTextEditorUnicodeCharacterTransactions()
{
    ControlHost host;
    RichTextEditor editor;
    size_t changes = 0;
    editor.SetOnTextChanged([&] { ++changes; });
    Require(editor.OnChar(host, wchar_t(0xd83d), 0) && editor.GetText().empty(), "pending lead surrogate stays outside document");
    Require(editor.OnChar(host, wchar_t(0xde00), 0) && editor.GetText() == L"\U0001f600" && changes == 1, "one scalar is one edit");
    Require(editor.Undo() && editor.GetText().empty(), "one undo removes complete scalar");
    Require(editor.OnChar(host, wchar_t(0xde00), 0) && editor.GetText().empty(), "orphan trail discarded");
    static_cast<void>(editor.OnChar(host, wchar_t(0xd83d), 0));
    editor.SetSelection({0, 0});
    static_cast<void>(editor.OnChar(host, wchar_t(0xde00), 0));
    Require(editor.GetText().empty(), "selection change retires pending scalar");
    static_cast<void>(editor.OnChar(host, wchar_t(0xd83d), 0));
    Require(editor.OnChar(host, L'\r', 0) && editor.GetText() == L"\r\n", "Enter commits one CRLF transaction");
    Require(! editor.OnChar(host, L'\t', 0) && ! editor.OnChar(host, L'\0', 0), "host traversal and NUL never enter source");
    Require(! editor.OnChar(host, L'b', MK_CONTROL) && ! editor.OnChar(host, L'i', kModifierAlt), "shortcuts do not insert characters");
    Require(editor.OnChar(host, L'\u20ac', MK_CONTROL | kModifierAlt) && editor.GetText() == L"\r\n\u20ac", "AltGr Unicode character is accepted");
    Require(editor.Undo() && editor.GetText() == L"\r\n", "AltGr insertion is an ordinary source transaction");
    static_cast<void>(editor.OnChar(host, wchar_t(0xd83d), 0));
    editor.SetReadOnly(true);
    editor.SetReadOnly(false);
    static_cast<void>(editor.OnChar(host, wchar_t(0xde00), 0));
    Require(editor.GetText() == L"\r\n" && IsValidUtf16(editor.GetText()), "mode transition retires pending scalar");
}

void TestRichTextEditorEnterPreservesDocumentLineEndings()
{
    ControlHost host;
    for (const auto ending : {std::wstring_view(L"\n"), std::wstring_view(L"\r"), std::wstring_view(L"\r\n")})
        for (const auto mode : {ViewMode::Source, ViewMode::Rich})
            for (const auto modifiers : {UINT{0u}, UINT{MK_SHIFT}})
            {
                const auto source = std::wstring(L"first") + std::wstring(ending) + L"last";
                RichTextEditor editor(source);
                editor.SetViewMode(mode);
                editor.SetSelection({source.size(), source.size()});
                Require(editor.OnChar(host, L'\r', modifiers) && editor.GetText() == source + std::wstring(ending),
                        "source, Shift+Enter and unavailable paragraph commands preserve the document EOL");
                Require(editor.Undo() && editor.GetText() == source && editor.GetSelection() == Selection{source.size(), source.size()},
                        "one undo restores source spelling and the original caret after Enter");
            }
}

void TestRichTextEditorFormattingAndModePreserveSource()
{
    ControlHost host;
    RichTextEditor editor(L"hello");
    editor.SetSelection({5, 0});
    Require(editor.OnKeyDown(host, 'B', MK_CONTROL), "bold command consumed");
    Require(editor.GetText() == L"**hello**" && editor.GetSelection() == Selection{7, 2}, "bold preserves backwards source selection");
    const auto revision = editor.Revision();
    editor.SetViewMode(ViewMode::Source);
    editor.SetViewMode(ViewMode::Rich);
    Require(editor.Revision() == revision && editor.GetText() == L"**hello**", "view mode never rewrites source or history");
    Require(editor.ToggleFormatting(L"**") && editor.GetText() == L"hello", "toggle unwraps exact delimiter");
    Require(editor.ToggleFormatting(L"*") && editor.ToggleFormatting(L"~~") && editor.ToggleFormatting(L"`"), "all four v0 formatting commands");
    Require(editor.Undo() && editor.Redo(), "formatting is undoable");
    const auto source = editor.GetText();
    Require(! editor.ToggleFormatting(L"unsupported"), "unsupported formatting is a checked refusal");
    Require(editor.GetText() == source, "unsupported formatting preserves source");
}

void TestRichTextEditorCallbackRetirementAndFailure()
{
    ControlHost host;
    auto editor = std::make_unique<RichTextEditor>(L"x");
    auto* raw   = editor.get();
    host.SetRoot(std::move(editor));
    size_t calls = 0;
    raw->SetOnTextChanged([&]
    {
        ++calls;
        host.SetRoot(std::make_unique<Label>(L"replacement"));
    });
    Require(raw->OnChar(host, L'y', 0) && calls == 1, "callback may retire editor during character command");
    auto replacement = std::make_unique<RichTextEditor>();
    raw              = replacement.get();
    host.SetRoot(std::move(replacement));
    Require(DxUiFailureTests::ExpectFatalChild(L"rich-text-notify"), "text callback exception terminates its isolated child");
    raw->SetOnTextChanged([&]
    {
        raw->SetOnTextChanged({});
        raw->SetText(L"application replacement");
    });
    Require(raw->ReplaceSelection(L"!") && raw->GetText() == L"application replacement" && ! raw->CanUndo(), "callback may replace source and delegate");
}

void TestRichTextEditorSelectionPublicationAndRetirement()
{
    ControlHost host;
    RichTextEditor editor(L"alpha");
    std::vector<Selection> selections;
    editor.SetOnSelectionChanged([&] { selections.push_back(editor.GetSelection()); });
    Require(selections.empty() && ! editor.IsSelectionGestureActive(), "selection registration is silent without a pointer gesture");
    editor.SetSelection({2u, 2u});
    editor.SetSelection({2u, 2u});
    Require(selections == std::vector<Selection>{{2u, 2u}}, "programmatic publication suppresses unchanged endpoints");
    Require(editor.OnKeyDown(host, VK_RIGHT, 0u) && selections.back() == Selection{3u, 3u} && selections.size() == 2u,
            "keyboard source selection notifies synchronously");
    editor.SetOnSelectionChanged([&]
    {
        selections.push_back(editor.GetSelection());
        if (editor.GetSelection().caret == 1u)
            editor.SetSelection({4u, 4u});
    });
    editor.SetSelection({1u, 1u});
    Require(selections.size() == 4u && selections[2] == Selection{1u, 1u} && selections[3] == Selection{4u, 4u},
            "reentrant publication observes each committed predecessor exactly once");
    editor.SetOnSelectionChanged([&] { editor.SetOnSelectionChanged({}); });
    editor.SetSelection({0u, 0u});
    editor.SetSelection({1u, 1u});
    Require(DxUiFailureTests::ExpectFatalChild(L"rich-selection-notify"), "selection callback exception terminates its isolated child");

    auto owned = std::make_unique<RichTextEditor>(L"owned");
    auto* raw  = owned.get();
    host.SetRoot(std::move(owned));
    size_t calls = 0u;
    raw->SetOnSelectionChanged([&]
    {
        ++calls;
        host.SetRoot(std::make_unique<Label>(L"replacement"));
    });
    raw->SetSelection({1u, 1u});
    Require(calls == 1u, "selection callback may retire its editor synchronously");
}

void TestRichTextEditorCommittedTextThenSelectionCallbacks()
{
    RichTextEditor editor(L"abc");
    std::vector<char> events;
    std::vector<Selection> selections;
    editor.SetOnTextChanged([&] { events.push_back('T'); });
    editor.SetOnSelectionChanged([&]
    {
        events.push_back('S');
        selections.push_back(editor.GetSelection());
    });
    editor.SetSelection({1u, 1u});
    events.clear();
    selections.clear();
    Require(editor.ReplaceSelection(L"x") && events == std::vector<char>{'T', 'S'} && selections == std::vector<Selection>{{2u, 2u}},
            "committed edit notifies text consumer before final selection consumer");
    events.clear();
    selections.clear();
    Require(editor.Undo() && events == std::vector<char>{'T', 'S'} && selections == std::vector<Selection>{{1u, 1u}},
            "undo publishes committed source before its restored selection");

    events.clear();
    selections.clear();
    editor.SetOnTextChanged([&]
    {
        events.push_back('T');
        editor.SetOnTextChanged({});
    });
    Require(editor.Redo() && events == std::vector<char>{'T', 'S'} && selections == std::vector<Selection>{{2u, 2u}},
            "self-clearing text callback does not suppress its surviving selection publication");

    Require(DxUiFailureTests::ExpectFatalChild(L"rich-text-notify"), "committed text callback exception cannot continue into selection publication");

    RichTextEditor replacedRegistration(L"abc");
    replacedRegistration.SetSelection({1u, 1u});
    unsigned oldSelectionCalls = 0u, newSelectionCalls = 0u;
    replacedRegistration.SetOnSelectionChanged([&] { ++oldSelectionCalls; });
    replacedRegistration.SetOnTextChanged([&] { replacedRegistration.SetOnSelectionChanged([&] { ++newSelectionCalls; }); });
    Require(replacedRegistration.ReplaceSelection(L"x") && oldSelectionCalls == 0u && newSelectionCalls == 0u,
            "selection callback replacement remains silent and does not receive an already-current registration event");
    replacedRegistration.SetSelection({0u, 0u});
    Require(newSelectionCalls == 1u, "replacement selection callback receives the next actual selection change");

    RichTextEditor nested(L"abcd");
    nested.SetSelection({1u, 1u});
    std::vector<char> nestedEvents;
    std::vector<Selection> nestedSelections;
    unsigned callbackDepth = 0u;
    nested.SetOnTextChanged([&]
    {
        nestedEvents.push_back('T');
        if (callbackDepth++ == 0u)
            Require(nested.ReplaceSelection(L"y"), "text callback can commit a nested edit");
        --callbackDepth;
    });
    nested.SetOnSelectionChanged([&]
    {
        nestedEvents.push_back('S');
        nestedSelections.push_back(nested.GetSelection());
    });
    Require(nested.ReplaceSelection(L"x") && nested.GetText() == L"axybcd" && nestedEvents == std::vector<char>{'T', 'T', 'S'} &&
                nestedSelections == std::vector<Selection>{{3u, 3u}},
            "nested source revision publishes only its final selection and suppresses stale outer publication");

    RichTextEditor movedSelection(L"abc");
    movedSelection.SetSelection({1u, 1u});
    std::vector<char> movedEvents;
    movedSelection.SetOnSelectionChanged([&] { movedEvents.push_back('S'); });
    movedSelection.SetOnTextChanged([&]
    {
        movedEvents.push_back('T');
        movedSelection.SetSelection({0u, 0u});
    });
    Require(movedSelection.ReplaceSelection(L"x") && movedEvents == std::vector<char>{'T', 'S'} && movedSelection.GetSelection() == Selection{0u, 0u},
            "selection mutation inside text callback publishes once and prevents stale duplicate selection");

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class TextServiceEditor final : public RichTextEditor
    {
    public:
        using RichTextEditor::ExportTextInputState;
        using RichTextEditor::ImportTextInputState;
        using RichTextEditor::RichTextEditor;
    };
#pragma warning(pop)
    ControlHost textHost;
    auto textOwner   = std::make_unique<TextServiceEditor>(L"abc");
    auto* textEditor = textOwner.get();
    textHost.SetRoot(std::move(textOwner));
    textEditor->SetSelection({1u, 1u});
    TextInputState committed;
    Require(textEditor->ExportTextInputState(committed), "text-service baseline exports");
    auto preview                 = committed;
    preview.text                 = L"aXbc";
    preview.caretIndex           = 2u;
    preview.selectionAnchorIndex = 2u;
    std::vector<char> serviceEvents;
    textEditor->SetOnTextChanged([&] { serviceEvents.push_back('T'); });
    textEditor->SetOnSelectionChanged([&] { serviceEvents.push_back('S'); });
    Require(textEditor->ImportTextInputState(textHost, preview, false) && textEditor->GetText() == L"aXbc" && serviceEvents == std::vector<char>{'S'} &&
                ! textEditor->CanUndo(),
            "TSF preview remains immediate and does not become a committed text/history event");
    serviceEvents.clear();
    Require(textEditor->ImportTextInputState(textHost, committed, false) && textEditor->GetText() == L"abc" && serviceEvents == std::vector<char>{'S'} &&
                ! textEditor->CanUndo(),
            "TSF cancellation immediately restores selection/source without history notification");
    serviceEvents.clear();
    Require(textEditor->ImportTextInputState(textHost, preview, true) && textEditor->GetText() == L"aXbc" && textEditor->CanUndo() &&
                serviceEvents == std::vector<char>{'T', 'S'},
            "TSF commit uses committed text-then-selection callback ordering exactly once");

    ControlHost repeatedPreviewHost;
    auto repeatedPreviewOwner = std::make_unique<TextServiceEditor>(L"abcX");
    auto* repeatedPreview     = repeatedPreviewOwner.get();
    repeatedPreviewHost.SetRoot(std::move(repeatedPreviewOwner));
    repeatedPreview->SetSelection({4u, 4u});
    TextInputState repeatedCommitted;
    Require(repeatedPreview->ExportTextInputState(repeatedCommitted), "same-anchor TSF baseline exports");
    std::vector<char> repeatedEvents;
    std::vector<Selection> repeatedSelections;
    repeatedPreview->SetOnTextChanged([&] { repeatedEvents.push_back('T'); });
    repeatedPreview->SetOnSelectionChanged([&]
    {
        repeatedEvents.push_back('S');
        repeatedSelections.push_back(repeatedPreview->GetSelection());
    });
    Require(repeatedEvents.empty(), "same-anchor callback registration remains silent");
    auto repeatedState                 = repeatedCommitted;
    repeatedState.text                 = L"abcY";
    repeatedState.caretIndex           = 4u;
    repeatedState.selectionAnchorIndex = 4u;
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedState, false) && repeatedPreview->GetText() == L"abcY" &&
                repeatedEvents == std::vector<char>{'S'} && repeatedSelections == std::vector<Selection>{{4u, 4u}} && ! repeatedPreview->CanUndo() &&
                ! repeatedPreview->CanRedo(),
            "first non-notifying source revision publishes selection at the unchanged ACP without committed history");
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedState, false) && repeatedEvents == std::vector<char>{'S'},
            "same source revision and ACP suppress a duplicate text-service notification");
    repeatedState.text = L"abcZ";
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedState, false) && repeatedPreview->GetText() == L"abcZ" &&
                repeatedEvents == std::vector<char>{'S', 'S'} && repeatedSelections == std::vector<Selection>{{4u, 4u}, {4u, 4u}} &&
                ! repeatedPreview->CanUndo() && ! repeatedPreview->CanRedo(),
            "second non-notifying source revision publishes even when ACP and gesture state are unchanged");
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedCommitted, false) && repeatedPreview->GetText() == L"abcX" &&
                repeatedEvents == std::vector<char>{'S', 'S', 'S'} && repeatedSelections.back() == Selection{4u, 4u} && ! repeatedPreview->CanUndo() &&
                ! repeatedPreview->CanRedo(),
            "cancellation publishes its restored source revision without creating history");
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedCommitted, false) && repeatedEvents.size() == 3u,
            "repeated unchanged cancellation remains silent");
    auto repeatedCommit = repeatedCommitted;
    repeatedCommit.text = L"abcW";
    Require(repeatedPreview->ImportTextInputState(repeatedPreviewHost, repeatedCommit, true) && repeatedPreview->GetText() == L"abcW" &&
                repeatedPreview->CanUndo() && repeatedEvents == std::vector<char>{'S', 'S', 'S', 'T', 'S'} && repeatedSelections.back() == Selection{4u, 4u},
            "notifying commit retains text-then-selection order after same-anchor transient revisions");

    serviceEvents.clear();
    textEditor->SetSelection({4u, 4u});
    serviceEvents.clear();
    textEditor->SetText(L"x");
    Require(serviceEvents == std::vector<char>{'S'}, "silent SetText keeps its selection-only notification and never reports committed text");

    ControlHost firstHost, secondHost;
    auto panelOwner = std::make_unique<Panel>();
    auto* panel     = panelOwner.get();
    auto* rebound   = panelOwner->AddChild<RichTextEditor>();
    rebound->SetText(L"kept");
    rebound->SetSelection({4u, 4u});
    firstHost.SetRoot(std::move(panelOwner));
    unsigned reboundSelectionCalls = 0u;
    rebound->SetOnTextChanged([&]
    {
        auto child = panel->TakeChild(0u);
        secondHost.SetRoot(std::move(child));
    });
    rebound->SetOnSelectionChanged([&] { ++reboundSelectionCalls; });
    Require(rebound->ReplaceSelection(L"!") && secondHost.GetRoot() == rebound && rebound->GetText() == L"kept!" && rebound->CanUndo() &&
                reboundSelectionCalls == 0u,
            "same editor rebind during text callback suppresses the stale outer selection while preserving source/history");
    rebound->SetOnTextChanged({});
    rebound->SetSelection({0u, 0u});
    Require(reboundSelectionCalls == 1u, "rebound editor publishes later selection changes through its current host");

    ControlHost retirementHost;
    auto retiring        = std::make_unique<RichTextEditor>(L"abc");
    auto* retiringEditor = retiring.get();
    retirementHost.SetRoot(std::move(retiring));
    unsigned staleSelections = 0u;
    retiringEditor->SetSelection({1u, 1u});
    retiringEditor->SetOnTextChanged([&] { retirementHost.SetRoot(std::make_unique<Label>(L"replacement")); });
    retiringEditor->SetOnSelectionChanged([&] { ++staleSelections; });
    Require(retiringEditor->ReplaceSelection(L"x") && dynamic_cast<Label*>(retirementHost.GetRoot()) && staleSelections == 0u,
            "text callback retirement prevents a deferred selection access to the former editor");
}

void TestRichTextEditorSelectionGestureAndTextServicePublication()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class SelectionAdapterEditor final : public RichTextEditor
    {
    public:
        using RichTextEditor::ExportTextInputState;
        using RichTextEditor::ImportTextInputState;
        using RichTextEditor::OnCaptureLost;
        using RichTextEditor::RichTextEditor;
    };
#pragma warning(pop)
    AttachedHostWindow window;
    auto owned   = std::make_unique<SelectionAdapterEditor>(L"alpha beta gamma");
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    RenderEditor(window);
    window.Host().SetFocusControl(editor, false);
    std::vector<std::pair<Selection, bool>> notifications;
    editor->SetOnSelectionChanged([&] { notifications.emplace_back(editor->GetSelection(), editor->IsSelectionGestureActive()); });
    const auto point = [&](size_t source)
    {
        const auto rectangle = editor->TryGetTextInputCaretRect(window.Host(), source);
        Require(rectangle.has_value(), "prepared selection gesture caret geometry");
        return D2D1::Point2F(rectangle->left + .1f, (rectangle->top + rectangle->bottom) * .5f);
    };
    const auto start = point(0u), end = point(8u);
    Require(editor->OnMouseDown(window.Host(), start, false, 0u) && notifications.size() == 1u && notifications.back().second,
            "pointer begin notifies active gesture even at unchanged insertion point");
    Require(editor->OnMouseMove(window.Host(), end, 0u) && notifications.size() == 2u && notifications.back().second,
            "pointer movement publishes source endpoints with active gesture state");
    const auto selected = editor->GetSelection();
    static_cast<void>(editor->OnMouseMove(window.Host(), end, 0u));
    Require(notifications.size() == 2u && selected.anchor != selected.caret, "steady pointer selection suppresses duplicate notification");
    Require(editor->OnMouseUp(window.Host(), end, false, 0u) && notifications.size() == 3u && ! notifications.back().second &&
                notifications.back().first == selected,
            "pointer release notifies inactive gesture without changing endpoints");
    static_cast<void>(editor->OnMouseUp(window.Host(), end, false, 0u));
    Require(notifications.size() == 3u, "repeated release cannot duplicate the completion callback");
    Require(editor->OnMouseDown(window.Host(), end, false, 0u), "begin capture cancellation fixture");
    editor->OnCaptureLost(window.Host());
    Require(notifications.size() == 5u && ! notifications.back().second, "capture cancellation publishes final inactive gesture");
    window.Host().ReleaseMouseCapture();
    Require(notifications.size() == 5u, "host capture cleanup suppresses duplicate cancellation");
    Require(editor->OnMouseDown(window.Host(), end, false, 0u) && editor->OnKeyDown(window.Host(), VK_ESCAPE, 0u) && notifications.size() == 7u &&
                ! notifications.back().second,
            "Escape completes pointer selection without an endpoint change");
    TextInputState state;
    Require(editor->ExportTextInputState(state), "export canonical text service state");
    state.caretIndex           = 2u;
    state.selectionAnchorIndex = 1u;
    Require(editor->ImportTextInputState(window.Host(), state, false) && notifications.size() == 8u &&
                notifications.back() == std::pair{Selection{1u, 2u}, false},
            "text service selection-only import publishes through the same callback");
    Require(editor->ImportTextInputState(window.Host(), state, false) && notifications.size() == 8u && ! editor->CanUndo(),
            "unchanged native import preserves duplicate suppression and source history");
    editor->SetOnSelectionChanged([&]
    {
        if (! editor->IsSelectionGestureActive())
            window.Host().SetRoot(std::make_unique<Label>(L"replacement"));
    });
    Require(editor->OnMouseDown(window.Host(), end, false, 0u), "begin pointer release retirement fixture");
    Require(editor->OnMouseUp(window.Host(), end, false, 0u), "final pointer callback may destroy its editor after publication");
}

void TestRichTextEditorNativeHostAndLayoutReuse()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(L"# Heading\r\n**bold** \u03b2 \U0001f600\nlast");
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    const auto prepared = raw->DebugGetState();
    Require(prepared.layoutReady && prepared.contentHeightDip > 0, "native host supplies DWrite and raster services");
    RenderEditor(window);
    Require(raw->DebugGetState().layoutGeneration == prepared.layoutGeneration, "unchanged painting reuses layout");
    raw->SetSelection({2, 9});
    RenderEditor(window);
    Require(raw->DebugGetState().layoutGeneration == prepared.layoutGeneration, "selection only rerasterizes pixels");
    auto palette   = window.Host().GetTheme();
    palette.accent = D2D1::ColorF(D2D1::ColorF::Orange);
    window.Host().SetTheme(palette);
    RenderEditor(window);
    Require(raw->DebugGetState().layoutGeneration == prepared.layoutGeneration, "palette update reuses shaping");
    raw->SetFlowDirection(FlowDirection::RightToLeft);
    RenderEditor(window);
    Require(raw->DebugGetState().layoutGeneration > prepared.layoutGeneration && raw->GetText().starts_with(L"# Heading"),
            "flow rebuilds layout without changing source");
    raw->SetVisible(false);
    RenderEditor(window);
    Require(! raw->DebugGetState().layoutReady, "hidden branch releases retained layout");
    raw->SetVisible(true);
    RenderEditor(window);
    Require(raw->DebugGetState().layoutReady, "show prepares layout again");
}

void TestRichTextEditorMarkdownPresentationAppearance()
{
    AttachedHostWindow window;
    const std::wstring source = L"> shaded quote\n\n$$\nx^2\n$$\n";
    auto owned                = std::make_unique<RichTextEditor>(source);
    auto* editor              = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetSelection({4u, 1u});
    window.Host().SetRoot(std::move(owned));
    const auto dpiScale = window.Host().GetDpi() / 96.0f;
    Require(SetWindowPos(window.Hwnd(),
                         nullptr,
                         0,
                         0,
                         static_cast<int>(640.0f * dpiScale),
                         static_cast<int>(320.0f * dpiScale),
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "presentation fixture has a stable native viewport");
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    RenderEditor(window);
    WindowHostBitmapCapture ordinary, subtle;
    Require(window.Host().DebugCaptureBitmap(ordinary), "capture default Markdown presentation");
    const auto priorRevision  = editor->Snapshot();
    const auto priorSelection = editor->GetSelection();
    Require(editor->Undo() == false, "presentation fixture starts with empty source history");
    auto appearance                 = editor->GetAppearance();
    appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
    editor->SetAppearance(appearance);
    Require(! editor->DebugGetState().layoutReady, "presentation style change retires geometry immediately");
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady && editor->DebugGetState().layoutGeneration > 0u && editor->Snapshot().IsSameRevision(priorRevision) &&
                editor->GetSelection() == priorSelection && ! editor->CanUndo(),
            "presentation style rebuilds geometry without changing source, selection or history");
    Require(window.Host().DebugCaptureBitmap(subtle) && subtle.bgraPixels != ordinary.bgraPixels,
            "subtle quote presentation changes actual retained raster pixels");
    const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
    Require(semantic != nullptr, "standalone math fixture has acknowledged semantic content");
    const auto quote = std::ranges::find(semantic->Elements(), RichText::SemanticRole::Quote, &RichText::SemanticElement::role);
    Require(quote != semantic->Elements().end(), "quote shading fixture has a semantic container");
    const auto quoteBounds = editor->GetSemanticElementBounds(window.Host(), static_cast<std::size_t>(quote - semantic->Elements().begin()));
    Require(quoteBounds.has_value(), "quote shading has acknowledged bounds");
    const auto sampleX = static_cast<UINT>((quoteBounds->right - 2.0f) * dpiScale);
    const auto sampleY = static_cast<UINT>((quoteBounds->top + 2.0f) * dpiScale);
    Require(sampleX < subtle.widthPx && sampleY < subtle.heightPx && subtle.widthPx == ordinary.widthPx, "quote sample is inside both retained captures");
    const auto pixel = (static_cast<std::size_t>(sampleY) * subtle.widthPx + sampleX) * 4u;
    bool shaded      = false;
    for (std::size_t channel = 0; channel < 3; ++channel)
        shaded |= std::abs(static_cast<int>(subtle.bgraPixels[pixel + channel]) - static_cast<int>(ordinary.bgraPixels[pixel + channel])) > 3;
    Require(shaded, "quote background changes an unselected empty pixel independently of text, strokes and math centering");
    const auto math = std::ranges::find(semantic->Elements(), RichText::SemanticRole::Math, &RichText::SemanticElement::role);
    Require(math != semantic->Elements().end(), "standalone native math object is present");
    const auto mathBounds         = editor->GetSemanticElementBounds(window.Host(), static_cast<std::size_t>(math - semantic->Elements().begin()));
    const auto editorBounds       = editor->GetBounds();
    const auto expectedMathCenter = (editorBounds.left + editorBounds.right) * 0.5f;
    Require(mathBounds && std::abs((mathBounds->left + mathBounds->right) * 0.5f - expectedMathCenter) < 3.0f,
            "standalone native math geometry is centered in the available content width");
    const auto settled = editor->DebugGetState();
    const auto brushes = window.Host().DebugGetBrushCacheSize();
    RenderEditor(window);
    Require(editor->DebugGetState().layoutGeneration == settled.layoutGeneration &&
                editor->DebugGetState().semanticPreparationAdvances == settled.semanticPreparationAdvances && window.Host().DebugGetBrushCacheSize() == brushes,
            "clean subtle rendering reuses geometry and brushes without another preparation pass");

    editor->SetViewMode(ViewMode::Source);
    RenderEditor(window);
    WindowHostBitmapCapture sourceView;
    Require(window.Host().DebugCaptureBitmap(sourceView), "capture Source view with subtle setting");
    appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Default;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    WindowHostBitmapCapture defaultSourceView;
    Require(window.Host().DebugCaptureBitmap(defaultSourceView) && defaultSourceView.bgraPixels == sourceView.bgraPixels &&
                editor->GetViewMode() == ViewMode::Source && editor->GetText() == source && editor->GetSelection() == priorSelection && ! editor->CanUndo(),
            "Markdown presentation settings do not restyle or rewrite the literal Source view");
    const auto beforeInvalid        = editor->GetAppearance();
    appearance.markdownPresentation = static_cast<RichText::MarkdownPresentationStyle>(99);
    Require(editor->TrySetAppearance(appearance) == SourceResult::InvalidSource, "invalid appearance is refused");
    Require(editor->GetAppearance() == beforeInvalid, "invalid presentation enum is rejected atomically");
}

void TestRichTextEditorDocumentFocusChromeDoesNotRetireTextGeometry()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(L"A quiet writing surface.");
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto appearance       = editor->GetAppearance();
    appearance.drawBorder = false;
    editor->SetAppearance(appearance);
    window.Host().SetFocusControl(editor, false);
    bool handled = false;
    // Logical input on the owned test host sets keyboard modality without OS input or native focus transfer.
    (void)window.Host().HandleMessage(window.Hwnd(), WM_KEYDOWN, VK_SHIFT, 0, handled);
    (void)window.Host().HandleMessage(window.Hwnd(), WM_KEYUP, VK_SHIFT, 0, handled);
    Require(editor->HasFocus() && window.Host().IsKeyboardFocusVisible(), "the focus-chrome fixture owns logical keyboard focus");
    RenderEditor(window);
    const auto source     = editor->Snapshot();
    const auto selection  = editor->GetSelection();
    const auto generation = editor->DebugGetState().layoutGeneration;
    WindowHostBitmapCapture framed, quiet;
    Require(window.Host().DebugCaptureBitmap(framed), "capture keyboard-focused borderless editor");
    appearance.drawFocusIndicator = false;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(quiet) && quiet.bgraPixels != framed.bgraPixels,
            "a document surface can omit the decorative perimeter while retaining its caret");
    Require(editor->Snapshot().IsSameRevision(source) && editor->GetSelection() == selection && ! editor->CanUndo() &&
                editor->DebugGetState().layoutGeneration == generation,
            "focus presentation changes no source, selection, history or prepared geometry");
    auto theme         = window.Host().GetTheme();
    theme.highContrast = true;
    window.Host().SetTheme(theme);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(quiet), "capture document surface in high contrast");
    appearance.drawFocusIndicator = true;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(framed) && framed.bgraPixels == quiet.bgraPixels,
            "high contrast always retains the same focus indicator regardless of the document opt-out");
}

void TestRichTextEditorPreparedSourceInkPreservesGeometryAndSelection()
{
    AttachedHostWindow window;
    const std::wstring source = L"# Heading\r\n\r\n- **strong** [label](https://example.invalid/path)\r\n";
    auto owned                = std::make_unique<RichTextEditor>(source);
    auto* editor              = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::CommonMark0312);
    editor->SetViewMode(ViewMode::Source);
    window.Host().SetRoot(std::move(owned));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    RenderEditor(window);
    WindowHostBitmapCapture plain, colored, selectedColored, selectedPlain;
    Require(window.Host().DebugCaptureBitmap(plain), "ordinary source fixture capture without activation");
    const auto geometry               = editor->DebugGetState().layoutGeneration;
    const auto before                 = editor->TryGetTextInputCaretRect(window.Host(), source.find(L"strong"));
    auto appearance                   = editor->GetAppearance();
    appearance.colorizeMarkdownSource = true;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    const auto after = editor->TryGetTextInputCaretRect(window.Host(), source.find(L"strong"));
    Require(editor->DebugGetState().sourceInkRangeCount > 0u && ! editor->DebugGetState().sourceInkPreparationPending &&
                editor->DebugGetState().layoutGeneration == geometry && before && after && before->left == after->left && before->top == after->top &&
                before->bottom == after->bottom && editor->GetText() == source && ! editor->CanUndo(),
            "source ink publication preserves exact source/SDK geometry and history");
    Require(window.Host().DebugCaptureBitmap(colored) && colored.bgraPixels != plain.bgraPixels, "prepared source roles change actual glyph ink");
    editor->SetFocusModeEnabled(true);
    RenderEditor(window);
    WindowHostBitmapCapture sourceFocused;
    Require(window.Host().DebugCaptureBitmap(sourceFocused) && sourceFocused.bgraPixels == colored.bgraPixels, "Source view never receives focus dimming");
    editor->SetSelection({0u, source.size()});
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(selectedColored), "selected colored source capture");
    appearance.colorizeMarkdownSource = false;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(selectedPlain) && selectedPlain.bgraPixels == selectedColored.bgraPixels,
            "true selection colors override all custom source roles");
    editor->SetSelection({0u, 0u});
    auto palette         = window.Host().GetTheme();
    palette.highContrast = true;
    window.Host().SetTheme(palette);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(plain), "high contrast source capture");
    appearance.colorizeMarkdownSource = true;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(colored) && colored.bgraPixels == plain.bgraPixels,
            "high contrast suppresses custom syntax ink using the shared ordinary text pair");
    editor->SetText(L"replacement");
    Require(editor->DebugGetState().sourceInkRangeCount == 0u, "source replacement immediately retires all old ink");
}

void TestRichTextEditorNativeUnicodeRoutingAndNavigation()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(L"a\u0301\U0001f600\r\nword");
    auto* raw   = editor.get();
    raw->SetViewMode(ViewMode::Source);
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.Host().SetFocusControl(raw, false); // Logical focus only: no desktop takeover.
    Require(window.Host().HasActiveNativeTextInputSession(), "D2d maintains a logical native text cache without taking desktop focus");
    raw->SetSelection({4, 4});
    Require(raw->OnKeyDown(window.Host(), VK_LEFT, 0) && raw->GetSelection().caret == 2, "left crosses complete supplementary scalar");
    Require(raw->OnKeyDown(window.Host(), VK_LEFT, 0) && raw->GetSelection().caret == 0, "left crosses combining cluster");
    Require(raw->OnKeyDown(window.Host(), VK_RIGHT, MK_SHIFT) && raw->GetSelection() == Selection{0, 2}, "shift navigation extends source selection");
    Require(raw->OnKeyDown(window.Host(), VK_BACK, 0) && raw->GetText() == L"\U0001f600\r\nword", "delete combining selection atomically");
    raw->SetSelection({2, 2});
    Require(raw->OnKeyDown(window.Host(), VK_DELETE, 0) && raw->GetText() == L"\U0001f600word", "display newline deletion preserves CRLF boundary");
    Require(raw->OnKeyDown(window.Host(), VK_END, MK_CONTROL), "document end command");
    SendMessageW(window.Hwnd(), WM_CHAR, L'\u03b2', 0);
    Require(raw->GetText() == L"\U0001f600word\u03b2", "native WM_CHAR routes through retained control");
    Require(raw->OnKeyDown(window.Host(), VK_HOME, MK_CONTROL) && raw->GetSelection().caret == 0, "document home");
    Require(! raw->OnKeyDown(window.Host(), VK_TAB, 0), "Tab remains host navigation");
    raw->SetText(L"one two\r\nthree\r\nfour");
    Require(raw->OnKeyDown(window.Host(), VK_RIGHT, MK_CONTROL) && raw->GetSelection().caret == 4, "word navigation uses existing host text helper");
    raw->SetSelection({0, 0});
    const auto pendingAdvances = raw->DebugGetState().preparationAdvances;
    Require(raw->OnKeyDown(window.Host(), VK_DOWN, 0) && raw->GetSelection().caret == 0 && raw->DebugGetState().preparationAdvances == pendingAdvances,
            "vertical movement waits for visual lines without draining preparation");
    RenderEditor(window);
    Require(raw->OnKeyDown(window.Host(), VK_DOWN, 0) && raw->GetSelection().caret > 0, "down enters next prepared line");
    Require(raw->OnKeyDown(window.Host(), VK_UP, 0) && raw->GetSelection().caret == 0, "up retains preferred horizontal position");
    Require(raw->OnKeyDown(window.Host(), VK_NEXT, 0) && raw->GetSelection().caret > 0, "page down advances through viewport");
    Require(raw->OnKeyDown(window.Host(), VK_PRIOR, 0) && raw->GetSelection().caret == 0, "page up returns toward document start");
}

void TestRichTextEditorClipboardAtomicityAndSourceContract()
{
    AttachedHostWindow window;
    RichEditorClipboard clipboard;
    auto editor = std::make_unique<RichTextEditor>(L"**\u03b2**\r\n");
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    raw->SetSelection({0, 7});
    clipboard.busy = true;
    Require(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL) && raw->GetText() == L"**\u03b2**\r\n" && ! raw->CanUndo(), "busy clipboard never cuts source");
    clipboard.busy = false;
    Require(raw->OnCopy(window.Host()), "copy through host Unicode clipboard");
    Require(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL) && raw->GetText().empty(), "successful copy precedes cut");
    Require(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL) && raw->GetText() == L"**\u03b2**\r\n", "paste retains exact markers Unicode and EOL");
    raw->SetReadOnly(true);
    raw->SetSelection({0, 7});
    Require(raw->OnCopy(window.Host()), "read-only copy allowed");
    static_cast<void>(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL));
    static_cast<void>(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL));
    Require(raw->GetText() == L"**\u03b2**\r\n", "read-only clipboard mutations blocked");
    raw->SetReadOnly(false);
    const auto revision = raw->Revision();
    Require(window.Host().CopyTextToClipboard(std::wstring(1, wchar_t(0xd800))), "transport fixture can supply malformed UTF-16");
    static_cast<void>(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL));
    Require(raw->Revision() == revision && IsValidUtf16(raw->GetText()), "malformed paste rejected without edit");
    raw->SetText(L"hello");
    raw->SetSelection({0u, 5u});
    Require(raw->OnKeyDown(window.Host(), VK_INSERT, MK_CONTROL) && clipboard.text == L"hello", "Ctrl+Insert copies the selected source");
    Require(raw->OnKeyDown(window.Host(), VK_DELETE, MK_SHIFT) && raw->GetText().empty(), "Shift+Delete cuts the selected source");
    Require(raw->OnKeyDown(window.Host(), VK_INSERT, MK_SHIFT) && raw->GetText() == L"hello", "Shift+Insert pastes the copied source");
    raw->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    raw->SetMarkdownRenderingEnabled(true);
    auto appearance                = raw->GetAppearance();
    appearance.pasteUrlOnSelection = true;
    raw->SetAppearance(appearance);
    raw->SetSelection({0u, 5u});
    clipboard.text = L"https://example.invalid";
    Require(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL | MK_SHIFT) && raw->GetText() == clipboard.text,
            "Ctrl+Shift+V pastes literal Unicode instead of transforming a URL selection");
    raw->SetText(L"x **bold** y");
    raw->SetSelection({4u, 8u});
    RenderEditor(window);
    Require(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL) && clipboard.text == L"bold" && raw->GetText() == L"x  y",
            "rich cut copies selected body and removes its empty source wrapper");
    Require(raw->Undo() && raw->GetText() == L"x **bold** y" && raw->GetSelection() == Selection{4u, 8u},
            "rich cut restores exact source and selection in one undo");
    RenderEditor(window);
    clipboard.afterWrite = [&] { raw->SetSelection({0u, 1u}); };
    Require(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL) && raw->GetText() == L"x **bold** y" && raw->GetSelection() == Selection{0u, 1u},
            "clipboard write changing selection cannot apply stale native cut");
    raw->SetSelection({4u, 8u});
    window.Host().SetFocusControl(raw, false);
    clipboard.afterWrite = [&] { window.Host().SetFocusControl(nullptr, false); };
    Require(raw->OnKeyDown(window.Host(), 'X', MK_CONTROL) && raw->GetText() == L"x **bold** y" && ! window.Host().GetFocusControl(),
            "clipboard write changing focus cannot apply stale native cut");
    clipboard.text      = L"replacement";
    const auto original = raw->GetText();
    clipboard.afterRead = [&] { raw->SetSelection({1, 1}); };
    static_cast<void>(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL));
    Require(raw->GetText() == original, "clipboard callback changing selection supersedes old paste");
    clipboard.afterRead = [&] { window.Host().SetRoot(std::make_unique<Label>(L"retired")); };
    Require(raw->OnKeyDown(window.Host(), 'V', MK_CONTROL) && dynamic_cast<Label*>(window.Host().GetRoot()),
            "clipboard callback may retire owner without resuming paste");
}

void TestRichTextEditorSelectionDrawWork()
{
#if DXUI_ENABLE_DIAGNOSTICS
    AttachedHostWindow window;
    std::wstring source(0u, L' ');
    for (unsigned line = 0u; line < 40u; ++line)
        source += L"A selected fixture line.\n";
    auto owned   = std::make_unique<RichTextEditor>(source);
    auto* editor = owned.get();
    editor->SetViewMode(ViewMode::Source);
    window.Host().SetRoot(std::move(owned));
    RenderEditor(window);
    editor->SetSelection({0u, source.size()});
    DxUi::RichText::Detail::testRichLayoutDrawCalls = 0u;
    RenderEditor(window);
    const auto draws = DxUi::RichText::Detail::testRichLayoutDrawCalls;
    Require(editor->DebugGetState().preparedSelectionRectangles >= 20u, "selection workload includes many independently prepared source lines");
    Require(draws >= 2u && draws <= 4u, "multiline selection paints one base and one masked selected-text pass per frame");
    Require(editor->GetSelection() == Selection{0u, source.size()} && editor->GetText() == source && ! editor->CanUndo(),
            "selection rendering preserves exact source and selection without history");
#endif
}
void TestRichTextEditorPointerGestureExclusion()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(std::wstring(500u, L'\n'));
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    const auto point = D2D1::Point2F(40.0f, 40.0f);
    Require(raw->GetScrollInfo() && raw->GetScrollInfo()->contentHeightDip > raw->GetScrollInfo()->viewportHeightDip,
            "overlap fixture is vertically scrollable");
    Require(raw->OnMouseDown(window.Host(), point, false, 0u), "primary press starts selection");
    Require(! raw->OnMouseMiddleDown(window.Host(), point, 0u), "middle press declines while primary capture is active");
    Require(raw->OnMouseUp(window.Host(), point, false, 0u) && ! window.Host().GetCapturedControl(), "primary release ends capture");
    const float released = raw->GetScrollInfo()->offsetDip;
    static_cast<void>(raw->OnMouseMove(window.Host(), D2D1::Point2F(40.0f, 100.0f), 0u));
    static_cast<void>(raw->Tick(window.Host(), 200u));
    static_cast<void>(raw->Tick(window.Host(), 250u));
    Require(raw->GetScrollInfo()->offsetDip == released, "rejected middle press cannot scroll after primary release");
    Require(raw->OnMouseMiddleDown(window.Host(), point, 0u), "middle starts after primary release");
    Require(raw->OnMouseDown(window.Host(), point, false, 0u), "primary press cancels middle before starting selection");
    bool handled = false;
    static_cast<void>(window.Host().HandleMessage(window.Hwnd(), WM_CAPTURECHANGED, 0u, 0, handled));
    Require(handled, "native capture cancellation is handled");
    const float cancelled = raw->GetScrollInfo()->offsetDip;
    static_cast<void>(raw->OnMouseMove(window.Host(), D2D1::Point2F(40.0f, 100.0f), 0u));
    static_cast<void>(raw->Tick(window.Host(), 300u));
    static_cast<void>(raw->Tick(window.Host(), 350u));
    Require(! window.Host().GetCapturedControl() && raw->GetScrollInfo()->offsetDip == cancelled,
            "capture cancellation after primary takeover leaves no auto-scroll");
}
void TestRichTextEditorFocusPreservesReadingPosition()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(std::wstring(500, L'\n'));
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    // Not a whole notch, so the editor scrolls at once (W5.7): the reading position below is at rest, no spring moving it.
    Require(raw->OnMouseWheel(window.Host(), {}, -WHEEL_DELTA + 1, 0), "wheel handled");
    RenderEditor(window);
    Require(raw->DebugGetState().scrollOffsetDip > 0, "wheel scrolls bounded viewport");
    const auto readingOffset = raw->DebugGetState().scrollOffsetDip;
    for (auto* control : std::array<Control*, 3u>{raw, nullptr, raw})
    {
        window.Host().SetFocusControl(control, false);
        RenderEditor(window);
        Require(raw->DebugGetState().scrollOffsetDip == readingOffset, "focus alone does not scroll back to the caret during a toolbar round trip");
    }
    for (bool readOnly : {true, false})
    {
        raw->SetReadOnly(readOnly);
        RenderEditor(window);
        Require(raw->DebugGetState().scrollOffsetDip == readingOffset, "a temporary read-only edit surface preserves the reading position");
    }
    raw->SetSelection({500, 500});
    raw->SetReadOnly(true);
    raw->SetReadOnly(false);
    window.Host().SetFocusControl(nullptr, false);
    window.Host().SetFocusControl(raw, false);
    RenderEditor(window);
    Require(raw->DebugGetState().scrollOffsetDip > readingOffset, "a pending explicit selection reveal survives the same focus trip");
}
void TestRichTextEditorScrollAndHostClock()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(std::wstring(500, L'\n'));
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    // Not a whole notch, so the editor scrolls at once (W5.7) and leaves no frames scheduled for the caret checks below.
    Require(raw->OnMouseWheel(window.Host(), {}, -WHEEL_DELTA + 1, 0), "wheel handled");
    RenderEditor(window);
    Require(raw->DebugGetState().scrollOffsetDip > 0, "wheel scrolls bounded viewport");
    Require(! raw->OnMouseWheel(window.Host(), {}, std::numeric_limits<float>::infinity(), 0), "nonfinite wheel rejected");
    raw->SetSelection({500, 500});
    RenderEditor(window);
    const auto bottom = raw->DebugGetState().scrollOffsetDip;
    Require(bottom > 48, "selection reveals end caret");
    raw->SetSelection({0, 0});
    RenderEditor(window);
    Require(raw->DebugGetState().scrollOffsetDip == 0, "selection reveals start caret");
    const auto readyAdvances = raw->DebugGetState().preparationAdvances;
    Require(raw->ScrollSourceRangeIntoView(window.Host(), 500u, 500u, true) && raw->DebugGetState().scrollOffsetDip > 0,
            "ready scroll accepts the exact end boundary and reveals its insertion point");
    Require(raw->ScrollSourceRangeIntoView(window.Host(), 0u, 0u, true) && raw->DebugGetState().scrollOffsetDip == 0 &&
                raw->DebugGetState().preparationAdvances == readyAdvances,
            "ready source-range scrolling retains prepared geometry and returns to the first boundary");
    Require(! raw->ScrollSourceRangeIntoView(window.Host(), 501u, 501u, true), "ready scroll rejects an out-of-range source boundary");
    raw->SetEnabled(false);
    Require(! raw->ScrollSourceRangeIntoView(window.Host(), 0u, 0u, true), "disabled editor rejects direct source-range scrolling");
    raw->SetEnabled(true);
    ControlHost detachedHost;
    auto detachedPanel = std::make_unique<Panel>();
    auto* detachedRoot = detachedPanel.get();
    auto* detachedText = detachedRoot->AddChild<RichTextEditor>(L"detached source");
    detachedHost.SetRoot(std::move(detachedPanel));
    auto detachedOwner = detachedRoot->TakeChild(0u);
    detachedText       = dynamic_cast<RichTextEditor*>(detachedOwner.get());
    Require(detachedText != nullptr && ControlModelQueryAccess::Host(*detachedText) == nullptr &&
                ! detachedText->ScrollSourceRangeIntoView(detachedHost, 0u, 4u, true),
            "detached editor rejects a stale host scroll request");
    auto theme          = window.Host().GetTheme();
    theme.reducedMotion = false;
    window.Host().SetTheme(theme);
    // W3.2: the host's caret clock owns the phase, at the system blink time (pinned here through the test seam) from the
    // focus on the host's clock, starting at zero; each Tick asks for a deadline at the next flip instead of every frame.
    window.Host().DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{500u, 0u});
    window.Host().DebugSetAnimationClockForTest(0u);
    window.Host().SetFocusControl(raw, false);
    const auto sleepsUntil = [&](uint64_t flipTickMs)
    {
        const auto wake = window.Host().DebugGetFrameScheduleWakeForTest();
        return wake.kind == 2u && wake.dueTickMs == flipTickMs;
    };
    Require(! raw->Tick(window.Host(), 0) && sleepsUntil(500u), "host epoch can begin at zero");
    const auto invalidations = window.Host().DebugGetInvalidateCount();
    Require(! raw->Tick(window.Host(), 100) && sleepsUntil(500u) && window.Host().DebugGetInvalidateCount() == invalidations,
            "same caret phase does not dirty pixels");
    Require(! raw->Tick(window.Host(), 500) && sleepsUntil(1000u) && window.Host().DebugGetInvalidateCount() > invalidations, "phase flip invalidates");
    Require(! raw->Tick(window.Host(), 10) && sleepsUntil(500u), "backwards host timestamp resets epoch safely");
    raw->SetReadOnly(true);
    Require(! raw->Tick(window.Host(), 1000) && window.Host().DebugGetFrameScheduleWakeForTest().kind == 0u, "read-only caret requests no periodic work");
    window.Host().DebugSetAnimationClockForTest(std::nullopt);
}

void TestRichTextEditorCatalogAndRebinding()
{
    std::unique_ptr<Control> control;
    RequireSucceeded(CreateControl(ControlKind::RichTextEditor, control), "catalog creates rich-text editor");
    Require(dynamic_cast<RichTextEditor*>(control.get()) != nullptr, "factory returns retained concrete type");
    bool found = false;
    for (const auto& descriptor : GetControlCatalog())
        found = found || (descriptor.kind == ControlKind::RichTextEditor && descriptor.name == L"RichTextEditor");
    Require(found, "catalog names new control");
    ControlHost first, second;
    auto root    = std::make_unique<Panel>();
    auto* panel  = root.get();
    auto* editor = root->AddChild<RichTextEditor>();
    editor->SetText(L"kept");
    editor->SetSelection({4, 4});
    first.SetRoot(std::move(root));
    Require(editor->ReplaceSelection(L"!"), "source edit in first host");
    // Supported extraction preserves the same identity and history.
    control = panel->TakeChild(0);
    second.SetRoot(std::move(control));
    Require(editor->GetText() == L"kept!" && editor->Undo() && editor->GetText() == L"kept", "host rebinding preserves logical state");
}

void TestRichTextEditorRetainedPreparationFixedTrials()
{
    // Kept byte-identical across the geometry baseline/candidate. This includes
    // the real native host's dirty preparation/raster path, without activation.
    // Five trials describe this process; they are not frame-gate acceptance.
    std::wstring seed;
    for (size_t line = 0u; line < 1024u; ++line)
        seed += L"line **bold** a\u0301 \U0001f600 text\r\n";
    for (size_t trial = 0u; trial < 5u; ++trial)
    {
        AttachedHostWindow window;
        auto editor              = std::make_unique<RichTextEditor>(seed);
        auto* raw                = editor.get();
        const auto firstRevision = raw->Revision();
        window.Host().SetRoot(std::move(editor));
        const auto start = std::chrono::steady_clock::now();
        RenderEditor(window);
        const auto initial     = std::chrono::steady_clock::now();
        constexpr size_t edits = 128u;
        for (size_t edit = 0u; edit < edits; ++edit)
        {
            raw->SetSelection({seed.size() / 2u, seed.size() / 2u + 1u});
            Require(raw->ReplaceSelection(edit % 2u ? L"x" : L"y"), "retained trial replaces one ASCII source unit");
            RenderEditor(window);
        }
        const auto finish = std::chrono::steady_clock::now();
        Require(raw->DebugGetState().layoutReady && raw->GetText().size() == seed.size() && raw->Revision() == firstRevision + edits,
                "retained trial publishes every edited revision with unchanged source length");
        std::cout << "rich retained preparation trial=" << trial << " sourceUnits=" << seed.size() << " edits=" << edits
                  << " initialMs=" << std::chrono::duration<double, std::milli>(initial - start).count()
                  << " editMs=" << std::chrono::duration<double, std::milli>(finish - initial).count() << '\n';
    }
}
void TestRichTextEditorNativeCompatibilityWorkIsReported()
{
    std::wstring seed;
    for (size_t line = 0u; line < 1024u; ++line)
        seed += L"line **bold** a\u0301 \U0001f600 text\r\n";
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(seed);
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    raw->SetSelection({seed.size() / 2u, seed.size() / 2u + 1u});
    Require(raw->ReplaceSelection(L"x"), "compatibility work fixture changes actual display text");
    RenderEditor(window);
    const auto state = raw->DebugGetState();
    auto* format     = window.Host().GetTextFormat(FontRole::Body);
    std::cout << "rich native compatibility sourceUnits=" << seed.size() << " dpi=" << window.Host().GetDpi()
              << " bodyFontSize=" << (format ? format->GetFontSize() : 0.0f) << " chunks=" << state.retainedGeometryChunks
              << " wholeGeometry=" << state.wholeGeometryFallback << " wholeRaster=" << state.wholeRasterFallback
              << " preparedChunkSourceUnits=" << state.preparedSourceUnits << " wholeLayoutsPrepared=" << state.wholeLayoutsPrepared
              << " wholeLayoutSourceUnits=" << state.wholeLayoutSourceUnits << '\n';
    Require(state.layoutReady && state.retainedGeometryChunks <= 128u, "native compatibility resource graph remains coherent and bounded");
    Require(! state.wholeGeometryFallback && ! state.wholeRasterFallback && state.reusedGeometryChunks > 0u && state.preparedSourceUnits <= 2048u,
            "the actual default 13-DIP native editor reuses positioned chunks without whole-layout preparation or raster fallback");
    auto appearance                 = raw->GetAppearance();
    appearance.lineHeightMultiplier = 1.5f;
    raw->SetAppearance(appearance);
    RenderEditor(window);
    const auto whole = raw->DebugGetState();
    // W7.3: a custom line height lays the same position-independent chunks instead of one whole layout.
    Require(whole.layoutReady && ! whole.wholeGeometryFallback && ! whole.wholeRasterFallback && whole.wholeLayoutsPrepared == 0u &&
                whole.retainedGeometryChunks > 1u,
            "native editor lays bounded chunks, not a whole layout, when a custom line height applies");
}
void TestRichTextEditorNativeChunkReuseAndRetirement()
{
    std::wstring seed;
    for (size_t line = 0u; line < 512u; ++line)
        seed += L"line **bold** a\u0301 \U0001f600\r\n";
    AttachedHostWindow window;
    auto editor = std::make_unique<RichTextEditor>(seed);
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    RenderEditor(window);
    const auto initial = raw->DebugGetState();
    Require(initial.retainedGeometryChunks > 1u && initial.retainedGeometryChunks <= 128u && initial.preparedSourceUnits == seed.size(),
            "native control prepares an actually bounded chunk graph");
    raw->SetSelection({seed.size() / 2u, seed.size() / 2u + 1u});
    Require(raw->ReplaceSelection(L"x") && ! raw->DebugGetState().layoutReady, "native source edit immediately invalidates old geometry");
    RenderEditor(window);
    const auto edited = raw->DebugGetState();
    Require(edited.layoutReady && edited.reusedGeometryChunks > 0u && edited.preparedSourceUnits <= 2048u,
            "native host preparation actually reuses unchanged DirectWrite chunks");
    Require(raw->Undo(), "native retained chunk undo");
    RenderEditor(window);
    Require(raw->GetText() == seed && raw->DebugGetState().reusedGeometryChunks > 0u, "undo reuses matching native geometry and restores exact source");
    raw->SetVisible(false);
    RenderEditor(window);
    Require(! raw->DebugGetState().layoutReady && raw->DebugGetState().retainedGeometryChunks == 0u, "hiding native control retires the chunk graph");
    raw->SetVisible(true);
    RenderEditor(window);
    Require(raw->DebugGetState().layoutReady && raw->DebugGetState().reusedGeometryChunks == 0u, "show rebuilds retired native resources");
    raw->SetViewMode(ViewMode::Source);
    RenderEditor(window);
    Require(raw->DebugGetState().reusedGeometryChunks == 0u && raw->GetText() == seed, "source mode retires rich geometry without rewriting source");
}
// Finding D3 (W7.3): while a viewport-first (partial) publication is shown, nothing positions or answers from its
// stale or estimated geometry. The layout is not current: caret, range and visible-line queries for text services and UI
// Automation answer pending, scroll-into-view (find, reveal) fabricates no geometry, keyboard navigation that needs
// geometry and pointer selection wait, and the preparation completes within bounded owner turns. A non-activated native
// window; no focus is taken.
void TestRichTextEditorNativeViewportFirstWindowRefusesStaleGeometry()
{
    std::wstring seed;
    for (size_t line = 0u; line < 640u; ++line) // below the 65,536-unit document cap
        seed += L"Line " + std::to_wstring(line) + L" carries enough ordinary words to wrap at narrow widths in source mode.\r\n";
    AttachedHostWindow window;
    auto root    = std::make_unique<Panel>();
    auto* editor = root->AddChild<RichTextEditor>(seed);
    auto bounds  = window.Host().GetClientBoundsDip();
    editor->SetBounds(bounds);
    window.Host().SetRoot(std::move(root));
    editor->SetViewMode(ViewMode::Source);
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady && editor->DebugGetState().retainedGeometryChunks > 20u, "the editor lays a many-chunk document");
    const auto middle = seed.find(L'\n', seed.size() / 2u) + 1u; // a line start, never inside a CRLF
    editor->SetSelection({middle, middle});
    Require(editor->SetScrollOffsetDip(editor->DebugGetState().contentHeightDip * 0.5f), "scroll to the middle");
    RenderEditor(window);
    const auto scrolled = editor->DebugGetState().scrollOffsetDip;
    // A typography change reflows every chunk; the viewport is published first and the rest stays pending.
    auto appearance            = editor->GetAppearance();
    appearance.bodyFontSizeDip = 17.25f;
    appearance.codeFontSizeDip = 16.75f;
    editor->SetAppearance(appearance);
    const DxUi::Detail::WorkCounterScope counters;
    for (size_t turn = 0u; turn < 64u && counters.Delta().rich.viewportPublications == 0u; ++turn)
        Require(window.Host().RenderInitialFrameForShow(), "one owner preparation turn");
    const auto partial = editor->DebugGetState();
    std::cout << "viewport-first editor: publications=" << counters.Delta().rich.viewportPublications
              << " offscreenFirst=" << counters.Delta().rich.offscreenChunksLaidFirst << " chunksLaid=" << counters.Delta().rich.chunksLaid
              << " pending=" << partial.preparationPending << " ready=" << partial.layoutReady << '\n';
    Require(counters.Delta().rich.viewportPublications == 1u && counters.Delta().rich.offscreenChunksLaidFirst == 0u && partial.preparationPending &&
                ! partial.layoutReady,
            "the editor shows a partial publication while the rest of the reflow is pending");
    const auto selection = editor->GetSelection();
    Require(! editor->TryGetTextInputCaretRect(window.Host(), selection.caret) && ! editor->TryGetTextInputRangeRects(window.Host(), 0u, 4u) &&
                ! editor->GetVisibleSourceRange(window.Host()) && ! editor->GetSourceVisualLineRanges(window.Host()),
            "text services and UI Automation get pending answers, not stale rectangles");
    Require(! editor->ScrollSourceRangeIntoView(window.Host(), seed.size() - 4u, seed.size(), true) &&
                editor->DebugGetState().scrollOffsetDip == partial.scrollOffsetDip,
            "scroll into view (find, reveal) fabricates no position from stale or estimated geometry");
    static_cast<void>(editor->OnKeyDown(window.Host(), VK_NEXT, 0u));
    Require(editor->GetSelection() == selection && editor->DebugGetState().scrollOffsetDip == partial.scrollOffsetDip,
            "Page Down does not move the caret or the view by stale geometry");
    static_cast<void>(editor->OnMouseDown(window.Host(), D2D1::Point2F(40.0f, 200.0f), false, 0u));
    static_cast<void>(editor->OnMouseUp(window.Host(), D2D1::Point2F(40.0f, 200.0f), false, 0u));
    Require(editor->GetSelection() == selection, "a pointer press selects nothing from stale geometry");
    // Ctrl+End needs no geometry to move the caret; revealing it waits for completion.
    static_cast<void>(editor->OnKeyDown(window.Host(), VK_END, MK_CONTROL));
    Require(editor->DebugGetState().scrollOffsetDip == partial.scrollOffsetDip, "the reveal waits for complete geometry");
    // The window cannot stay pending: bounded owner turns complete it.
    RenderEditor(window);
    const auto complete = editor->DebugGetState();
    Require(complete.layoutReady && ! complete.preparationPending && editor->TryGetTextInputCaretRect(window.Host(), editor->GetSelection().caret),
            "the reflow completes and geometry answers again");
    std::cout << "viewport-first native window: scrolled=" << scrolled << " partialScroll=" << partial.scrollOffsetDip
              << " completeScroll=" << complete.scrollOffsetDip << " caret=" << editor->GetSelection().caret << " of " << editor->GetText().size() << '\n';

    const auto viewport = editor->TryGetTextInputViewportRect();
    const auto caret    = editor->TryGetTextInputCaretRect(window.Host(), middle);
    Require(viewport && caret && editor->SetScrollOffsetDip(complete.scrollOffsetDip + caret->top - viewport->top + 2.0f),
            "scroll the middle source line just partly outside the viewport");
    const auto before      = editor->GetVisibleSourceRange(window.Host());
    const auto beforeCaret = editor->TryGetTextInputCaretRect(window.Host(), middle);
    Require(before && before->first == middle && beforeCaret, "the viewport is anchored to the middle source line before the width change");
    bounds.right = bounds.left + (bounds.right - bounds.left) * 0.45f;
    editor->SetBounds(bounds);
    RenderEditor(window);
    const auto after      = editor->GetVisibleSourceRange(window.Host());
    const auto afterCaret = editor->TryGetTextInputCaretRect(window.Host(), middle);
    Require(after && after->first == middle && afterCaret && std::abs(afterCaret->top - beforeCaret->top) <= 0.125f,
            "an anchored width reflow keeps the first visible source line in the same part of the viewport");
}
// W10.2 on a window host: the first slice runs in the frame, the rest waits in a borrowed scheduler's item while frames submit
// nothing more and invalidate nothing, each completion asks the window for a frame (a continuation: a whole repaint and an
// undeclared UI Automation invalidation, as on any window host continuation), the settled result and pixels equal cooperative
// preparation's (WARP), and removing the scheduler gives a waiting request back to the owner.
void TestRichTextEditorWindowHostBorrowedScheduler()
{
    class HeldScheduler final : public IWorkScheduler
    {
    public:
        HRESULT Submit(std::shared_ptr<WorkItem> item) noexcept override
        try
        {
            held.push_back(std::move(item));
            ++submitted;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
        // Executes the held items, then completes them; returns how many.
        size_t RunAll()
        {
            auto items = std::exchange(held, {});
            for (const auto& item : items)
                item->Execute();
            for (const auto& item : items)
                item->Complete();
            return items.size();
        }
        std::vector<std::shared_ptr<WorkItem>> held;
        size_t submitted = 0u;
    };
    std::wstring text;
    for (size_t repeat = 0u; repeat < 160u; ++repeat)
        text += L"# Heading\n\nA paragraph with **strong** text and a [link](https://example.com).\n\n- one\n- two\n\n";
    const auto attach = [](AttachedHostWindow& window, const std::wstring& source)
    {
        auto owned   = std::make_unique<RichTextEditor>(source);
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        window.Host().SetRoot(std::move(owned));
        return editor;
    };
    // WARP windows, so the settled pixels of both preparations can be compared (a full-frame back-buffer read, no activation).
    const auto capture = [](AttachedHostWindow& window)
    {
        WindowHostBitmapCapture pixels;
        Require(window.Host().DebugCaptureBitmap(pixels, true) && ! pixels.bgraPixels.empty(), "capture the settled window host frame");
        return pixels;
    };
    // The semantic elements cooperative preparation builds for `source`, and its settled frame.
    const auto cooperative = [&](const std::wstring& source)
    {
        AttachedHostWindow window{WindowHost::PresentationMode::HwndSwapChain, true};
        auto* const editor = attach(window, source);
        RenderEditor(window);
        Require(editor->GetSemanticDocument() != nullptr, "the cooperative reference builds its semantic document");
        return std::pair{editor->GetSemanticDocument()->Elements().size(), capture(window)};
    };
    const auto [reference, referencePixels] = cooperative(text);
    const size_t pasted                     = cooperative(text + text).first;
    AttachedHostWindow window{WindowHost::PresentationMode::HwndSwapChain, true};
    const auto scheduler = std::make_shared<HeldScheduler>();
    window.Host().SetWorkScheduler(scheduler);
    auto* const editor = attach(window, text);
    Require(window.Host().RenderInitialFrameForShow() && scheduler->held.size() == 1u && window.Host().HasPendingContentPreparation(),
            "the window host's first frame runs the first slice and hands the rest of the parse to an item");
    // While the item is away the window host asks for no frame of its own: its invalidation count stays where it was.
    const uint64_t waitingInvalidations = window.Host().DebugGetInvalidateCount();
    for (int frame = 0; frame < 4; ++frame)
        Require(window.Host().RenderInitialFrameForShow() && scheduler->submitted == 1u && window.Host().HasPendingContentPreparation() &&
                    window.Host().DebugGetInvalidateCount() == waitingInvalidations,
                "frames of a window host waiting for an item submit nothing more, keep the content pending and invalidate nothing");
    size_t rounds = 0u;
    for (size_t turn = 0u; scheduler->held.size() != 0u || window.Host().HasPendingContentPreparation(); ++turn)
    {
        Require(turn < 1024u, "the window host with a borrowed scheduler settles");
        if (! scheduler->held.empty())
        {
            const uint64_t invalidations = window.Host().DebugGetInvalidateCount();
            static_cast<void>(scheduler->RunAll());
            ++rounds;
            Require(window.Host().DebugGetInvalidateCount() > invalidations, "a completion asks the window host for a frame");
        }
        Require(window.Host().RenderInitialFrameForShow(), "a window host frame after a completion");
    }
    Require(rounds == 2u && editor->GetSemanticDocument() && editor->GetSemanticDocument()->Elements().size() == reference,
            "the window host's parse and build items, one round trip each, end as cooperative preparation");
    const auto settledPixels = capture(window);
    Require(settledPixels.widthPx == referencePixels.widthPx && settledPixels.heightPx == referencePixels.heightPx &&
                settledPixels.bgraPixels == referencePixels.bgraPixels,
            "the window host settled through a borrowed scheduler paints exactly what cooperative preparation paints");
    // A paste whose parse waits in an item, then the scheduler removed: the owner takes the request back.
    editor->SetSelection({0u, 0u});
    Require(editor->ReplaceSelection(text), "the window host paste");
    Require(window.Host().RenderInitialFrameForShow() && scheduler->held.size() == 1u, "the paste's parse waits in an item");
    window.Host().SetWorkScheduler(nullptr);
    RenderEditor(window);
    Require(editor->GetSemanticDocument() != nullptr && editor->GetSemanticDocument()->Elements().size() == pasted,
            "removing the scheduler gives the waiting request back to the window host's owner");
    static_cast<void>(scheduler->RunAll()); // the abandoned item, late: changes nothing
    Require(! window.Host().HasPendingContentPreparation(), "an abandoned item's late completion leaves the window host settled");
}
void TestRichTextEditorNativeCooperativePreparation()
{
    std::wstring seed;
    for (size_t line = 0u; line < 1024u; ++line)
        seed += L"line **bold** a\u0301 \U0001f600 text\r\n";
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(seed);
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    Require(window.Host().RenderInitialFrameForShow(), "one native owner preparation turn");
    const auto pending = editor->DebugGetState();
    Require(pending.preparationPending && ! pending.layoutReady && window.Host().HasPendingContentPreparation() && pending.lastAdvanceLayouts <= 4u &&
                pending.lastAdvanceBlockSteps <= 4096u && pending.activeStage == RichTextPreparationStage::Geometry && pending.lastAdvanceUploadBytes == 0u,
            "large native source yields after one bounded owner advance");
    Require(! editor->TryGetTextInputCaretRect(window.Host(), 0u) && ! editor->TryGetTextInputRangeRects(window.Host(), 0u, 4u) &&
                ! editor->GetVisibleSourceRange(window.Host()) && ! editor->GetSourceVisualLineRanges(window.Host()),
            "native text/UIA geometry is unavailable during pending preparation");
    const auto pendingSource    = editor->Snapshot();
    const auto pendingSelection = editor->GetSelection();
    const bool pendingUndo      = editor->CanUndo();
    const bool pendingRedo      = editor->CanRedo();
    size_t pendingTextNotifications{};
    editor->SetOnTextChanged([&] { ++pendingTextNotifications; });
    constexpr size_t pendingScrollQueries = 256u;
    for (size_t query = 0u; query < pendingScrollQueries; ++query)
        Require(! editor->ScrollSourceRangeIntoView(window.Host(), 0u, 4u, true), "pending source range never fabricates geometry");
    const auto afterPendingScroll = editor->DebugGetState();
    Require(editor->Snapshot().IsSameRevision(pendingSource) && editor->GetSelection() == pendingSelection && editor->CanUndo() == pendingUndo &&
                editor->CanRedo() == pendingRedo && afterPendingScroll.scrollOffsetDip == pending.scrollOffsetDip &&
                afterPendingScroll.preparationAdvances == pending.preparationAdvances && ! afterPendingScroll.layoutReady &&
                window.Host().HasPendingContentPreparation() && pendingTextNotifications == 0u,
            "repeated pending scroll queries preserve source, history, selection, viewport and owner work");
    editor->SetOnTextChanged({});
    for (size_t key = 0u; key < 48u; ++key)
        Require(editor->OnChar(window.Host(), L'x', 0u), "rapid typing stays accepted before native geometry catches up");
    const auto latest = editor->GetText();
    Require(editor->DebugGetState().preparationAdvances == pending.preparationAdvances && editor->DebugGetState().cancelledPreparations > 0u,
            "rapid source edits coalesce without advancing superseded glyph work");
    Require(editor->OnKeyDown(window.Host(), VK_BACK, 0u) && editor->Undo() && editor->GetText() == latest,
            "pending source deletion remains a complete Unicode undo transaction");
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady && editor->GetText() == latest && ! window.Host().HasPendingContentPreparation(),
            "native publication contains the latest source, never an obsolete staged revision");
    editor->SetText(seed);
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending, "enter pending native typography fixture");
    editor->SetDensity(Density::Compact);
    Require(! editor->DebugGetState().preparationPending && editor->DebugGetState().retainedGeometryChunks == 0u,
            "density cancels work using previous text viewport options");
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending, "begin pending native direction fixture");
    editor->SetFlowDirection(FlowDirection::RightToLeft);
    Require(! editor->DebugGetState().preparationPending, "direction cancels the previous shaping request");
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending, "begin pending native resource fixture");
    const auto resourceGeneration = window.Host().GetResourceGeneration();
    window.Host().DebugSimulateDeviceLoss();
    Require(window.Host().GetResourceGeneration() != resourceGeneration && ! editor->DebugGetState().preparationPending &&
                editor->DebugGetState().retainedGeometryChunks == 0u && editor->GetText() == seed,
            "native device loss rejects pending resource identities without losing source");
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending, "native cancellation fixture enters pending work");
    editor->SetViewMode(ViewMode::Source);
    Require(! editor->DebugGetState().preparationPending && editor->DebugGetState().retainedGeometryChunks == 0u,
            "mode replacement immediately retires staged and published layouts");
    Require(window.Host().RenderInitialFrameForShow(), "begin replacement native mode");
    editor->SetVisible(false);
    Require(! editor->DebugGetState().preparationPending && editor->GetText() == seed, "hiding cancels native staging and preserves source");
    RenderEditor(window);
    editor->SetVisible(true);
    RenderEditor(window);
    const auto complete = editor->DebugGetState();
    RenderEditor(window);
    Require(editor->DebugGetState().preparationAdvances == complete.preparationAdvances &&
                editor->DebugGetState().layoutGeneration == complete.layoutGeneration,
            "clean native repaint does not resume or rebuild completed work");
}
void TestRichTextEditorNativeMessageSchedulingAndFailure()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class FailingEditor final : public RichTextEditor
    {
    public:
        FailingEditor() : RichTextEditor(L"retained source")
        {
        }
        bool fail       = true;
        HRESULT refusal = E_FAIL;
        size_t calls{};
        HRESULT PrepareContent(ControlHost& host) noexcept override
        {
            ++calls;
            return fail ? refusal : RichTextEditor::PrepareContent(host);
        }
    };
    class CooperativePanel final : public Panel
    {
    public:
        CooperativePanel()
        {
            EnableIntrinsicLayout();
        }
        size_t advances{};
        HRESULT PrepareIntrinsicLayout(const MeasureContext&) noexcept override
        {
            if (++advances < 3u)
                RequestIntrinsicLayout(); // No child bounds or content changes.
            return S_OK;
        }
    };
#pragma warning(pop)
    DxUi::TestSupport::ScopedWindowActivationBlocker activationBlocker;
    Require(DxUi::TestSupport::ScopedWindowActivationBlocker::IsActiveForCurrentThread() || activationBlocker.Start(),
            "the native failure fixture blocks desktop activation and focus");
    AttachedHostWindow window;
    Require(window.Host().GetTextFormat(FontRole::Body) != nullptr, "admit the native font before the checked-failure scenario");
    auto root              = std::make_unique<CooperativePanel>();
    auto* layout           = root.get();
    auto* label            = root->AddChild<Label>(L"Healthy sibling");
    const auto labelBounds = D2D1::RectF(16.0f, 12.0f, 300.0f, 52.0f);
    label->SetBounds(labelBounds);
    size_t siblingClicks{};
    auto* sibling = root->AddChild<Button>(L"Update sibling");
    sibling->SetBounds(D2D1::RectF(320.0f, 12.0f, 480.0f, 52.0f));
    sibling->SetOnClick([&]
    {
        ++siblingClicks;
        label->SetText(L"Sibling command completed");
    });
    auto* editor = root->AddChild<FailingEditor>();
    editor->SetBounds(D2D1::RectF(16.0f, 68.0f, 300.0f, 180.0f));
    window.Host().SetRoot(std::move(root));
    Require((GetWindowLongPtrW(window.Hwnd(), GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0, "native scheduler fixture cannot activate the person's desktop window");
    const auto beforeFrame = window.Host().DebugGetRenderCount();
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    const auto waitFor = [&](auto predicate)
    {
        const auto deadline = GetTickCount64() + 12000u;
        while (! predicate() && GetTickCount64() < deadline)
        {
            window.PumpMessages(10u);
            Sleep(1u);
        }
        return predicate();
    };
    if (! CheckDxUiTestResult(waitFor([&] { return editor->calls > 0u && window.Host().DebugGetRenderCount() > beforeFrame; }),
                              "a checked preparation failure must not withhold the healthy sibling's native frame"))
        return;
    window.PumpMessages(20u); // Consume any initial-show messages before observing failed-work idleness.
    const auto failedCalls = editor->calls;
    if (! CheckDxUiTestResult(layout->advances >= 3u && failedCalls == 1u, "unrelated intrinsic continuations must not retry an unchanged failed control"))
        return;
    const auto idleUntil = GetTickCount64() + 40u;
    while (GetTickCount64() < idleUntil)
    {
        window.PumpMessages(10u);
        Sleep(1u);
    }
    Require(editor->calls == failedCalls && ! window.Host().HasPendingContentPreparation() && ! editor->DebugGetState().layoutReady &&
                editor->GetText() == L"retained source",
            "failed native content stays unavailable and source preserving without blocking siblings or polling");
    const auto unavailableSelection = editor->GetSelection();
    Require(! editor->OnMouseDown(window.Host(), D2D1::Point2F(40.0f, 90.0f), false, 0u) &&
                ! editor->OnMouseDoubleClick(window.Host(), D2D1::Point2F(40.0f, 90.0f), false, 0u) &&
                ! editor->OnMouseTripleClick(window.Host(), D2D1::Point2F(40.0f, 90.0f), false, 0u) && editor->GetSelection() == unavailableSelection &&
                editor->GetText() == L"retained source",
            "unavailable geometry declines pointer edits without reading stale hit maps or changing source/selection");
    WindowHostBitmapCapture labelled, empty;
    Require(window.Host().DebugCaptureBitmap(labelled), "capture the healthy sibling while another control's preparation failed");
    label->SetText(L"");
    Require(window.Host().DebugCaptureBitmap(empty), "a healthy sibling updates while failed content stays cached");
    Require(labelled.widthPx == empty.widthPx && labelled.heightPx == empty.heightPx && labelled.bgraPixels.size() == empty.bgraPixels.size(),
            "healthy sibling captures share native geometry");
    Require(labelled.bgraPixels.size() == size_t(labelled.widthPx) * labelled.heightPx * 4u, "native captures contain tightly packed BGRA pixels");
    const float scale = window.Host().GetDpi() / 96.0f;
    const auto x0     = static_cast<UINT>(std::clamp(labelBounds.left * scale, 0.0f, static_cast<float>(labelled.widthPx)));
    const auto x1     = static_cast<UINT>(std::clamp(labelBounds.right * scale, 0.0f, static_cast<float>(labelled.widthPx)));
    const auto y0     = static_cast<UINT>(std::clamp(labelBounds.top * scale, 0.0f, static_cast<float>(labelled.heightPx)));
    const auto y1     = static_cast<UINT>(std::clamp(labelBounds.bottom * scale, 0.0f, static_cast<float>(labelled.heightPx)));
    size_t changedPixels{};
    // The declared fixture rectangle excludes button/editor hover and chrome.
    // Compare actual RGB ink against the same label after removing its text.
    for (UINT y = y0; y < y1; ++y)
        for (UINT x = x0; x < x1; ++x)
        {
            const auto index = (size_t(y) * labelled.widthPx + x) * 4u;
            changedPixels += labelled.bgraPixels[index] != empty.bgraPixels[index] || labelled.bgraPixels[index + 1u] != empty.bgraPixels[index + 1u] ||
                             labelled.bgraPixels[index + 2u] != empty.bgraPixels[index + 2u];
        }
    Require(changedPixels > 20u && editor->calls == failedCalls, "actual sibling text ink changes without retrying the unchanged failed control");
    Require(sibling->Invoke(window.Host(), false) && siblingClicks == 1u && editor->calls == failedCalls,
            "a healthy sibling command stays available without native focus transfer or a failed-content retry");
    editor->refusal = E_OUTOFMEMORY; // Checked HRESULT, not a caught C++ allocation exception.
    editor->SetText(L"checked allocation refusal");
    Require(waitFor([&] { return editor->calls > failedCalls && ! window.Host().HasPendingContentPreparation(); }),
            "an explicit content change admits another checked preparation episode");
    const auto allocationRefusalCalls = editor->calls;
    const auto allocationIdleUntil    = GetTickCount64() + 40u;
    while (GetTickCount64() < allocationIdleUntil)
    {
        window.PumpMessages(10u);
        Sleep(1u);
    }
    Require(editor->calls == allocationRefusalCalls && editor->GetText() == L"checked allocation refusal" && ! editor->DebugGetState().layoutReady,
            "checked allocation refusal preserves source without polling or blocking healthy controls");
    std::wstring source;
    for (size_t line = 0u; line < 1024u; ++line)
        source += L"line **bold** a\u0301 \U0001f600 text\r\n";
    editor->fail = false;
    editor->SetText(source);
    Require(waitFor([&] { return ! window.Host().HasPendingContentPreparation(); }),
            "native invalidation schedules every cooperative continuation through WM_PAINT");
    const auto prepared = editor->DebugGetState();
    Require(prepared.layoutReady && prepared.preparationAdvances > 1u && editor->GetText() == source,
            "multiple message-loop turns publish only the latest complete native document");
    window.PumpMessages(20u);
    Require(editor->DebugGetState().preparationAdvances == prepared.preparationAdvances, "completed native content leaves no preparation polling loop");
    const auto beforeEditedFailure = editor->calls;
    editor->SetSelection({0u, 0u});
    editor->fail = true;
    Require(editor->ReplaceSelection(L"X"), "commit an ordinary edit before its preparation fails");
    const auto edited = std::wstring(L"X") + source;
    Require(waitFor([&] { return editor->calls > beforeEditedFailure && ! window.Host().HasPendingContentPreparation(); }) && editor->GetText() == edited &&
                editor->CanUndo(),
            "a checked preparation failure after ready content preserves the committed edit and Undo history");
    editor->fail = false;
    Require(editor->Undo() && editor->GetText() == source, "Undo remains source exact after preparation failure");
    Require(waitFor([&] { return ! window.Host().HasPendingContentPreparation(); }), "Undo admits recovery preparation");
    Require(editor->Redo() && editor->GetText() == edited, "Redo restores the exact committed edit after recovery");
    Require(waitFor([&] { return ! window.Host().HasPendingContentPreparation(); }), "Redo finishes normal native preparation");
}
void TestRichTextEditorNativeDenseSourceAndSplitScheduling()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ObservedEditor final : public RichTextEditor
    {
    public:
        using RichTextEditor::RichTextEditor;
        size_t calls{};
        std::chrono::microseconds maximumAdvance{};
        HRESULT PrepareContent(ControlHost& host) noexcept override
        {
            ++calls;
            const auto start = std::chrono::steady_clock::now();
            const HRESULT hr = RichTextEditor::PrepareContent(host);
            maximumAdvance   = std::max(maximumAdvance, std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start));
            return hr;
        }
    };
#pragma warning(pop)
    for (const size_t blockCount : {1500u, 6000u})
    {
        std::wstring source;
        for (size_t block = 0u; block < blockCount; ++block)
            source.append(L"```\nx\n```\n");
        AttachedHostWindow window;
        auto root        = std::make_unique<Panel>();
        auto* sourceView = root->AddChild<ObservedEditor>(source);
        auto* richView   = root->AddChild<ObservedEditor>(source);
        sourceView->SetBounds(D2D1::RectF(0.f, 0.f, 145.f, 145.f));
        richView->SetBounds(D2D1::RectF(150.f, 0.f, 295.f, 145.f));
        sourceView->SetMarkdownAnalysisProfile(MarkdownProfile::Gfm029);
        sourceView->SetViewMode(ViewMode::Source);
        auto appearance                   = sourceView->GetAppearance();
        appearance.colorizeMarkdownSource = true;
        sourceView->SetAppearance(appearance);
        richView->SetMarkdownAnalysisProfile(MarkdownProfile::Gfm029);
        richView->SetMarkdownRenderingEnabled(true);
        window.Host().SetRoot(std::move(root));
        Require((GetWindowLongPtrW(window.Hwnd(), GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0, "dense split fixture cannot activate the person's desktop window");
        const auto start    = std::chrono::steady_clock::now();
        const auto deadline = GetTickCount64() + 12000u;
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        const auto pendingInk = [&]
        {
            const auto state = sourceView->DebugGetState();
            return state.markdownPreparationPending || state.sourceInkPreparationPending || state.sourceInkRangeCount == 0u;
        };
        while ((window.Host().HasPendingContentPreparation() || pendingInk()) && GetTickCount64() < deadline)
        {
            window.PumpMessages(10u);
            Sleep(1u); // A failed/stalled request must not turn the test's independent deadline into a busy loop.
        }
        const auto elapsed        = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
        const auto preparedSource = sourceView->DebugGetState(), preparedRich = richView->DebugGetState();
        std::cout << "    [DENSE-SOURCE] blocks=" << blockCount << " elapsed_ms=" << elapsed.count() << " source_turns=" << sourceView->calls
                  << " rich_turns=" << richView->calls << " source_max_us=" << sourceView->maximumAdvance.count()
                  << " rich_max_us=" << richView->maximumAdvance.count() << " ink_ranges=" << preparedSource.sourceInkRangeCount << '\n';
        Require(! window.Host().HasPendingContentPreparation() && preparedSource.layoutReady && preparedRich.layoutReady &&
                    preparedSource.sourceInkRangeCount > 0u && preparedSource.sourceInkRangeCount < blockCount &&
                    ! preparedSource.sourceInkPreparationPending &&
                    richView->GetMarkdownRenderingStatus() ==
                        (blockCount < SemanticDocument::MaximumParagraphs ? MarkdownRenderingStatus::Semantic : MarkdownRenderingStatus::SourceFallback),
                "ordinary native messages finish dense Source ink and sibling Rich geometry within the independent deadline");
        Require(sourceView->GetText() == source && richView->GetText() == source && ! sourceView->CanUndo() && ! richView->CanUndo() &&
                    sourceView->GetSelection() == Selection{} && richView->GetSelection() == Selection{},
                "dense cooperative preparation preserves both exact source bindings, selection and histories");
        const auto sourceCalls = sourceView->calls, richCalls = richView->calls;
        window.PumpMessages(20u);
        Require(sourceView->calls == sourceCalls && richView->calls == richCalls, "completed dense split preparation leaves no polling work");
    }
}
void TestRichTextEditorNativeHostVisibilityAndZeroHeight()
{
    std::wstring source;
    for (size_t line = 0u; line < 1024u; ++line)
        source += L"line **bold** a\u0301 \U0001f600 text\r\n";
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(source);
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    Require((GetWindowLongPtrW(window.Hwnd(), GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0, "native suspension fixture cannot activate the person's desktop window");
    editor->SetSelection({3u, 3u});
    Require(editor->ReplaceSelection(L"x"), "native suspension fixture retains an undo transaction");
    source               = editor->GetText();
    const auto selection = editor->GetSelection();
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending,
            "native window hide fixture has staged work before suspension");
    ShowWindow(window.Hwnd(), SW_HIDE);
    const auto hidden = editor->DebugGetState();
    Require(! hidden.preparationPending && ! hidden.layoutReady && hidden.retainedGeometryChunks == 0u,
            "native window hide retires both staged and published content without requiring control visibility changes");
    window.PumpMessages(20u);
    Require(editor->DebugGetState().preparationAdvances == hidden.preparationAdvances && editor->GetText() == source && editor->GetSelection() == selection &&
                editor->CanUndo(),
            "hidden native window does not resume glyph work or lose source, selection or history");
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().preparationPending, "show starts a fresh bounded native request");
    RECT client{};
    Require(GetClientRect(window.Hwnd(), &client) != FALSE && client.right > 0 && client.bottom > 0,
            "native suspension fixture has a positive original client size");
    // Send the host's ordinary resize protocol with unchanged width and zero
    // height. This specifically catches relying only on shaping-width changes.
    SendMessageW(window.Hwnd(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(client.right, 0));
    Require(! editor->DebugGetState().preparationPending && ! editor->DebugGetState().layoutReady && editor->DebugGetState().retainedGeometryChunks == 0u &&
                ! window.Host().HasActiveNativeTextInputSession(),
            "native height-only zero extent explicitly cancels preparation and text-service geometry");
    SendMessageW(window.Hwnd(), WM_SIZE, SIZE_RESTORED, MAKELPARAM(client.right, client.bottom));
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady && editor->GetText() == source && editor->GetSelection() == selection && editor->CanUndo(),
            "native restore publishes current geometry and preserves the edit transaction");
}
void TestRichTextEditorNativePreparationCanReplaceRoot()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class ReplacingEditor final : public RichTextEditor
    {
    public:
        ReplacingEditor() : RichTextEditor(std::wstring(8192u, L'x')), replacement(std::make_unique<Label>(L"current root"))
        {
        }
        std::unique_ptr<Control> replacement;
        HRESULT PrepareContent(ControlHost& host) noexcept override
        {
            const auto result = RichTextEditor::PrepareContent(host);
            if (result == S_OK && replacement)
            {
                try
                {
                    host.SetRoot(std::move(replacement));
                }
                catch (const std::bad_alloc&)
                {
                    Failure::FailAllocation();
                }
                catch (const std::exception&)
                {
                    Failure::FailUnexpected();
                }
                return S_FALSE; // this has retired; do not read another member.
            }
            return result;
        }
    };
#pragma warning(pop)
    AttachedHostWindow window;
    auto editor         = std::make_unique<ReplacingEditor>();
    const auto lifetime = GetControlLifetimeToken(*editor);
    window.Host().SetRoot(std::move(editor));
    Require(window.Host().RenderInitialFrameForShow() && lifetime.expired(), "native shared traversal tolerates root retirement from preparation");
    Require(dynamic_cast<Label*>(window.Host().GetRoot()) != nullptr && window.Host().RenderInitialFrameForShow(),
            "replacement root prepares without publishing retired editor work");
}
} // namespace

namespace
{
void TestRichTextEditorNativeBlockGrammarAndIdentity()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::CommonMark0312);
    for (const auto& scenario : MarkdownBlockTests::scenarios)
    {
        editor->SetText(std::wstring(scenario.source));
        RenderEditor(window);
        const auto syntax = editor->GetMarkdownSyntax();
        Require(syntax && MarkdownBlockTests::BlockSignature(*syntax) == scenario.signature, "native block grammar scenario matches its independent structure");
        Require(editor->GetText() == scenario.source && ! editor->CanUndo(), "native block analysis preserves source and history");
    }
    editor->SetText(L"# heading\n\n> alpha\n\ntail\n");
    RenderEditor(window);
    const auto old  = editor->GetMarkdownSyntax();
    const auto text = editor->GetText();
    const auto at   = text.find(L"alpha");
    editor->SetSelection({at, at});
    Require(editor->ReplaceSelection(L"\U0001f600 "), "native structural source edit");
    Require(! editor->GetMarkdownSyntax(), "native edit retires current syntax immediately");
    RenderEditor(window);
    const auto current = editor->GetMarkdownSyntax();
    Require(current && current->DocumentIdentity() == old->DocumentIdentity() && current->Nodes().size() == old->Nodes().size(),
            "native identity scope survives owner scheduling");
    for (std::size_t i = 0; i < old->Nodes().size(); ++i)
        Require(current->Nodes()[i].identity == old->Nodes()[i].identity, "native mapped nodes retain identity");
    Require(editor->Undo(), "native block edit undo");
    RenderEditor(window);
    Require(editor->GetText() == text && old->Source() == text, "native undo and held syntax retain exact source");
    editor->SetText(L"same\n\nsame\n\nsame\n");
    RenderEditor(window);
    const auto duplicates = editor->GetMarkdownSyntax();
    const auto first      = duplicates->Nodes()[0u].firstChild;
    const auto second     = duplicates->Nodes()[first].nextSibling;
    editor->SetSelection({0u, 6u});
    Require(editor->ReplaceSelection(L""), "native delete first duplicate");
    RenderEditor(window);
    const auto remaining = editor->GetMarkdownSyntax();
    Require(remaining->Nodes()[remaining->Nodes()[0u].firstChild].identity == duplicates->Nodes()[second].identity,
            "native tracked source ancestry preserves the surviving duplicate rather than its equal predecessor");
    std::wstring nested;
    for (unsigned level = 0u; level < 256u; ++level)
        nested += L"- ";
    nested += L"alpha\n";
    nested.append(512u, L' ');
    nested += L"beta\n";
    editor->SetText(nested);
    RenderEditor(window);
    const auto bounded = editor->GetMarkdownSyntax();
    Require(bounded && bounded->Nodes().size() == 514u && bounded->BlockStatistics().prefixInspectionUnits <= nested.size() * 40u,
            "native owner preparation preserves deep list structure with bounded prefix inspection");
    for (const auto& edge : MarkdownBlockTests::identityEdges)
    {
        editor->SetText(std::wstring(edge.source));
        RenderEditor(window);
        const auto before = editor->GetMarkdownSyntax();
        editor->SetSelection(edge.selection);
        Require(editor->ReplaceSelection(L""), "native Unicode paragraph-edge deletion");
        RenderEditor(window);
        const auto after = editor->GetMarkdownSyntax();
        Require(after && after->Nodes()[after->Nodes()[0u].firstChild].identity == before->Nodes()[before->Nodes()[0u].firstChild].identity,
                "native first/last scalar deletion retains the compatible paragraph identity");
    }
}
void TestRichTextEditorNativeInlineGrammarAndReferenceEdits()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        editor->SetMarkdownAnalysisProfile(profile);
        for (const auto& scenario : MarkdownInlineTests::scenarios)
        {
            editor->SetText(std::wstring(scenario.source));
            RenderEditor(window);
            const auto syntax = editor->GetMarkdownSyntax();
            Require(syntax && MarkdownHtmlTests::Html(*syntax) == MarkdownInlineTests::Expected(scenario, profile),
                    "native inline/extension scenario matches independent expected semantics");
            Require(editor->GetText() == scenario.source && ! editor->CanUndo(), "native inline analysis preserves exact source and history");
        }
    }
    editor->SetText(std::wstring(MarkdownInlineTests::paddedTable));
    RenderEditor(window);
    const auto table = editor->GetMarkdownSyntax();
    const auto cells = MarkdownInlineTests::TableCellIdentities(*table);
    Require(cells.size() == 6u, "native three-column table contains both missing body cells");
    editor->SetSelection({editor->GetText().size(), editor->GetText().size()});
    Require(editor->ReplaceSelection(L"outside\n"), "native edit outside padded table");
    RenderEditor(window);
    Require(MarkdownInlineTests::UniqueNodeIdentities(*editor->GetMarkdownSyntax()) &&
                MarkdownInlineTests::TableCellIdentities(*editor->GetMarkdownSyntax()) == cells,
            "native unrelated edit preserves unique source-backed and padded cell identities");
    Require(editor->Undo(), "native padded table unrelated edit undo");
    RenderEditor(window);
    Require(MarkdownInlineTests::UniqueNodeIdentities(*editor->GetMarkdownSyntax()) &&
                MarkdownInlineTests::TableCellIdentities(*editor->GetMarkdownSyntax()) == cells,
            "native undo retains distinct padded cell identities");
    Require(editor->Redo(), "native padded table unrelated edit redo");
    RenderEditor(window);
    Require(MarkdownInlineTests::UniqueNodeIdentities(*editor->GetMarkdownSyntax()) &&
                MarkdownInlineTests::TableCellIdentities(*editor->GetMarkdownSyntax()) == cells && MarkdownInlineTests::UniqueNodeIdentities(*table),
            "native redo and held table snapshots retain distinct padded cell identities");
    editor->SetText(L"[reader]\n\n[reader]: /first\n");
    RenderEditor(window);
    const auto before            = editor->GetMarkdownSyntax();
    const auto paragraphIdentity = before->Nodes()[before->Nodes()[0u].firstChild].identity;
    const auto at                = editor->GetText().find(L"/first");
    editor->SetSelection({at, at + 6u});
    Require(editor->ReplaceSelection(L"/second"), "native reference destination edit");
    Require(! editor->GetMarkdownSyntax(), "reference edits immediately retire stale inline semantics");
    RenderEditor(window);
    const auto after = editor->GetMarkdownSyntax();
    Require(MarkdownHtmlTests::Html(*after) == L"<p><a href=\"/second\">reader</a></p>\n" &&
                after->Nodes()[after->Nodes()[0u].firstChild].identity == paragraphIdentity,
            "unchanged paragraph identity cannot validate stale reference semantics");
    Require(MarkdownHtmlTests::Html(*before) == L"<p><a href=\"/first\">reader</a></p>\n", "held native inline tree remains immutable");
    Require(editor->Undo(), "native reference undo");
    RenderEditor(window);
    Require(MarkdownHtmlTests::Html(*editor->GetMarkdownSyntax()) == MarkdownHtmlTests::Html(*before), "native undo re-resolves global references");
    Require(editor->Redo(), "native reference redo");
    RenderEditor(window);
    Require(MarkdownHtmlTests::Html(*editor->GetMarkdownSyntax()) == MarkdownHtmlTests::Html(*after), "native redo re-resolves global references");
}
void TestRichTextEditorNativeFrontMatterFencesAndSourceEdits()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    for (const auto& scenario : FrontMatterTests::scenarios)
    {
        editor->SetText(std::wstring(scenario.source));
        RenderEditor(window);
        const auto syntax = editor->GetMarkdownSyntax();
        Require(syntax != nullptr, "native metadata source preparation completes");
        FrontMatterTests::CheckSyntax(*syntax, scenario, Require);
        const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(semantic && semantic->Syntax() == syntax && editor->GetText() == scenario.source && ! editor->CanUndo(),
                "native metadata shares acknowledged syntax and preserves exact source/history");
    }
    const std::wstring source = L"+++\r\n# keep comment\r\ntitle = '\u03b2'\r\n+++\r\n# Body\r\n";
    editor->SetText(source);
    RenderEditor(window);
    const auto held = editor->GetAcknowledgedSemanticDocument(window.Host());
    const auto at   = source.find(L'\u03b2');
    editor->SetSelection({at, at + 1u});
    for (const auto command : {MarkdownCommand::ToggleStyle, MarkdownCommand::SetHeading, MarkdownCommand::InsertTable})
        Require(editor->ExecuteMarkdownCommand({command}) == MarkdownCommandStatus::Unavailable && editor->GetText() == source && ! editor->CanUndo(),
                "Markdown structure commands cannot rewrite an opaque metadata value");
    Require(editor->ReplaceSelection(L"\u03a9") && ! editor->GetAcknowledgedSemanticDocument(window.Host()),
            "native source edit invalidates old metadata acknowledgement synchronously");
    auto expected = source;
    expected.replace(at, 1u, L"\u03a9");
    RenderEditor(window);
    Require(editor->GetText() == expected && held->Syntax()->Source() == source, "native metadata edit preserves untouched spelling and held source");
    Require(editor->Undo() && editor->GetText() == source && ! editor->CanUndo() && editor->Redo() && editor->GetText() == expected,
            "native metadata replacement is one reversible source transaction");
    const auto selected = editor->GetSelection();
    editor->SetViewMode(ViewMode::Source);
    RenderEditor(window);
    Require(editor->GetText() == expected && editor->GetSelection() == selected, "native source view preserves metadata selection and exact document");
}
void TestRichTextEditorNativeFlowchartRenderingAndFallbacks()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 1024, 300, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "wide native diagram corpus host");
    window.PumpMessages();
    for (const auto& scenario : NativeFlowchartTests::scenarios)
    {
        const auto source = NativeFlowchartTests::FencedSource(scenario);
        editor->SetText(source);
        RenderEditor(window);
        const auto syntax = editor->GetMarkdownSyntax();
        Require(syntax != nullptr, "native Mermaid source preparation completes");
        NativeFlowchartTests::CheckFencedSource(*syntax, scenario, Require);
        const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(semantic && semantic->Syntax() == syntax && semantic->Syntax()->Source() == source && editor->GetText() == source && ! editor->CanUndo(),
                "native graph rendering/fallback retains exact definition and history");
        Require(scenario.outcome == RichText::Detail::FlowchartOutcome::Prepared ? ! RichText::Detail::SemanticExtensionAccess::Diagrams(*semantic).empty()
                                                                                 : semantic->Map().Display() == NativeFlowchartTests::LiteralDisplay(scenario),
                "admitted native graphs render atomically while rejected definitions retain code presentation");
        editor->SetSelection({13u, 13u});
        Require(editor->ReplaceSelection(L"\u03b2") && editor->Undo() && editor->GetText() == source,
                "every accepted/rejected native diagram definition remains a reversible Unicode source edit");
    }
}
void TestRichTextEditorNativeDiagramViewCapacityRecovery()
{
    AttachedHostWindow window;
    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 640, 300, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "native diagram fixture outer window");
    auto root    = std::make_unique<Panel>();
    auto* editor = root->AddChild<RichTextEditor>();
    window.Host().SetRoot(std::move(root));
    UINT lastWidth{};
    SemanticDiagramTests::Editor(*editor,
                                 window.Host(),
                                 [&](UINT width)
    {
        if (width != lastWidth)
        {
            // Size the hosted editor in DIP, independently of top-level window
            // tracking/nonclient/DPI constraints. Both hosts receive the same
            // actual text viewport widths, including a fitted narrow view.
            editor->SetBounds(D2D1::RectF(0.f, 0.f, static_cast<float>(width), 240.f));
            lastWidth = width;
            window.PumpMessages();
        }
        RenderEditor(window);
    },
                                 Require);
    RichEditorClipboard clipboard;
    const auto source = editor->GetText();
    editor->SetSelection({0u, source.size()});
    Require(editor->OnCopy(window.Host()) && clipboard.text == source,
            "native graphic selection copies the exact source fence rather than its generated caption");
    Require(editor->OnKeyDown(window.Host(), 'X', MK_CONTROL) && editor->GetText().empty() && clipboard.text == source && editor->Undo() &&
                editor->GetText() == source,
            "native graphic source cut is one reversible Unicode editing transaction");
    RenderEditor(window);
    Require(editor->GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic, "undo of source cut restores the native graphic");
}
void TestRichTextEditorDiagramStructureUsesContentInk()
{
    for (unsigned variant = 0u; variant < 3u; ++variant)
    {
        AttachedHostWindow window;
        auto theme          = MakeDefaultThemePalette(variant != 0u);
        theme.highContrast  = variant == 2u;
        theme.borderDefault = D2D1::ColorF(variant == 0u ? .85f : .25f, variant == 0u ? .85f : .25f, variant == 0u ? .85f : .25f);
        window.Host().SetTheme(theme);
        auto owned   = std::make_unique<RichTextEditor>(L"```mermaid\nflowchart LR\nA --> B\n```\n");
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        auto appearance                 = editor->GetAppearance();
        appearance.markdownPresentation = MarkdownPresentationStyle::Subtle;
        appearance.drawBorder           = false;
        appearance.drawFocusIndicator   = false;
        editor->SetAppearance(appearance);
        window.Host().SetRoot(std::move(owned));
        const auto scale = window.Host().GetDpi() / 96.f;
        Require(
            SetWindowPos(
                window.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(320.f * scale), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "diagram contrast has a stable owned viewport");
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        RenderEditor(window);
        const auto document = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(document != nullptr, "diagram contrast has acknowledged native content");
        const auto diagram = std::ranges::find(document->Elements(), SemanticRole::Diagram, &SemanticElement::role);
        Require(diagram != document->Elements().end(), "contrast fixture remains a diagram rather than source code");
        const auto bounds = editor->GetSemanticElementBounds(window.Host(), static_cast<std::size_t>(diagram - document->Elements().begin()));
        Require(bounds.has_value(), "native diagram exposes its actual source-backed bounds");
        if (variant == 0u)
        {
            const auto element = static_cast<std::size_t>(diagram - document->Elements().begin());
            const auto center  = D2D1::Point2F((bounds->left + bounds->right) * .5f, (bounds->top + bounds->bottom) * .5f);
            Require(editor->HitTestNativeDiagram(window.Host(), center) == element, "diagram hit testing uses the visible geometry");
            DiagramDrawing drawing;
            const DiagramColors colors{theme.text, theme.text, theme.windowBackground};
            RequireSucceeded(editor->RecordNativeDiagram(window.Host(), document, element, colors, drawing), "record the current prepared diagram");
            std::string svg, png;
            RequireSucceeded(EncodeDiagramSvg(drawing, svg), "serialize the recorded drawing as SVG");
            Require(svg.starts_with("<svg ") && svg.contains("<path ") && svg.ends_with("</svg>\n") && ! svg.contains("<image"),
                    "SVG contains vector outlines and inline drawing data");
            RequireSucceeded(EncodeDiagramPng(window.Host().GetDeviceContext(), drawing, png), "rasterize the same drawing to PNG");
            Require(png.size() > 33u && png.starts_with("\x89PNG\r\n\x1a\n") && png[25u] == 6, "PNG advertises 32-bit RGBA output");
            Require(! svg.contains("<rect "), "exports stay transparent by default");
            const auto page = D2D1::ColorF(0x203040u);
            std::string pageSvg, pagePng;
            RequireSucceeded(EncodeDiagramSvg(drawing, pageSvg, page), "serialize the drawing over a page color");
            const auto backing = pageSvg.find("<rect width=\"100%\" height=\"100%\" fill=\"#203040\" fill-opacity=\"1\"/>");
            Require(backing != std::string::npos && backing < pageSvg.find("<path "), "the SVG background is painted before every connector");
            RequireSucceeded(EncodeDiagramPng(window.Host().GetDeviceContext(), drawing, pagePng, page), "rasterize the drawing over a page color");
            const auto corner = [](const std::string& bytes)
            {
                const auto apartment = wil::CoInitializeEx(COINIT_MULTITHREADED);
                wil::com_ptr_nothrow<IWICImagingFactory> imaging;
                RequireSucceeded(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())),
                                 "create the PNG reader");
                wil::com_ptr_nothrow<IWICStream> stream;
                RequireSucceeded(imaging->CreateStream(stream.put()), "create the PNG stream");
                std::vector<BYTE> copy(bytes.begin(), bytes.end());
                RequireSucceeded(stream->InitializeFromMemory(copy.data(), static_cast<DWORD>(copy.size())), "open the PNG bytes");
                wil::com_ptr_nothrow<IWICBitmapDecoder> decoder;
                RequireSucceeded(imaging->CreateDecoderFromStream(stream.get(), nullptr, WICDecodeMetadataCacheOnLoad, decoder.put()), "decode the PNG");
                wil::com_ptr_nothrow<IWICBitmapFrameDecode> frame;
                RequireSucceeded(decoder->GetFrame(0u, frame.put()), "read the PNG frame");
                std::array<BYTE, 4u> pixel{};
                const WICRect area{0, 0, 1, 1};
                RequireSucceeded(frame->CopyPixels(&area, 4u, 4u, pixel.data()), "read the corner pixel");
                return pixel;
            };
            Require(corner(png)[3u] == 0u && corner(pagePng) == std::array<BYTE, 4u>{0x40, 0x30, 0x20, 0xff},
                    "only the requested background fills the space around the diagram");
            const auto kept = pageSvg;
            Require(EncodeDiagramSvg(drawing, pageSvg, {0.f, 0.f, 0.f, 2.f}) == E_INVALIDARG && pageSvg == kept,
                    "an invalid background is refused without replacing the output");
        }
        WindowHostBitmapCapture capture;
        Require(window.Host().DebugCaptureBitmap(capture), "capture diagram structure without desktop activation");
        const auto x     = static_cast<int>((bounds->left + bounds->right) * .5f * scale);
        const auto y     = static_cast<int>((bounds->top + bounds->bottom) * .5f * scale);
        const auto below = y + static_cast<int>(8.f * scale);
        Require(x > 12 && y > 6 && x + 12 < static_cast<int>(capture.widthPx) && below < static_cast<int>(capture.heightPx),
                "independent central-connection samples remain within the owned raster");
        const auto background = (static_cast<std::size_t>(below) * capture.widthPx + static_cast<std::size_t>(x)) * 4u;
        unsigned contrast{};
        // Equal minimum-size endpoints place the unlabelled horizontal connection
        // across the native object's center, away from text and node borders.
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
            {
                const auto pixel = (static_cast<std::size_t>(y + dy) * capture.widthPx + static_cast<std::size_t>(x + dx)) * 4u;
                for (std::size_t channel = 0u; channel < 3u; ++channel)
                    contrast = std::max(contrast,
                                        static_cast<unsigned>(std::abs(static_cast<int>(capture.bgraPixels[pixel + channel]) -
                                                                       static_cast<int>(capture.bgraPixels[background + channel]))));
            }
        std::cerr << "    [DIAGRAM_CONTRAST] variant=" << variant << " centralStrokeDistance=" << contrast << '\n';
        Require(contrast >= 80u, "meaningful diagram connections use readable content ink independently of faint decorative borders");
        const auto generation = editor->DebugGetState().layoutGeneration;
        const auto brushes    = window.Host().DebugGetBrushCacheSize();
        const auto source     = editor->Snapshot();
        RenderEditor(window);
        Require(editor->DebugGetState().layoutGeneration == generation && window.Host().DebugGetBrushCacheSize() == brushes &&
                    editor->Snapshot().IsSameRevision(source) && ! editor->CanUndo(),
                "content stroke selection changes no source or warm geometry/brush ownership");
    }
}
void TestRichTextEditorDiagramExportRespectsHighContrast()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(L"```mermaid\nflowchart LR\nA -->|verify| B\nstyle A fill:#123456,color:#fff,stroke:#fff\n```\n");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    for (const bool highContrast : {false, true, false})
    {
        auto theme         = MakeDefaultThemePalette(true);
        theme.highContrast = highContrast;
        window.Host().SetTheme(theme);
        RenderEditor(window);
        const auto document = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(document != nullptr, "styled native diagram is ready after each theme change");
        const auto diagram = std::ranges::find(document->Elements(), SemanticRole::Diagram, &SemanticElement::role);
        Require(diagram != document->Elements().end(), "styled native diagram remains visible");
        const auto element = static_cast<std::size_t>(diagram - document->Elements().begin());
        DiagramDrawing drawing;
        const DiagramColors colors{D2D1::ColorF(0xffffffu), D2D1::ColorF(0xffffffu), D2D1::ColorF(0x102030u)};
        RequireSucceeded(editor->RecordNativeDiagram(window.Host(), document, element, colors, drawing), "record the theme-resolved diagram");
        std::string svg;
        RequireSucceeded(EncodeDiagramSvg(drawing, svg), "serialize the recorded theme colors");
        Require(svg.contains("#102030") && svg.contains("#123456") == ! highContrast,
                "safe authored fills return after high contrast and never override its system surface");
    }
}
void TestRichTextEditorNativeDiagramSelectionRaster()
{
    AttachedHostWindow window;
    window.Host().SetTheme(SemanticDiagramTests::SelectionPalette());
    auto owned   = std::make_unique<RichTextEditor>(std::wstring(SemanticDiagramTests::SelectionSource));
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    RenderEditor(window);
    editor->SetSelection({0u, editor->GetText().size()});
    RenderEditor(window);
    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "native selected graphic capture without activating the desktop");
    SemanticDiagramTests::SelectionPixels(
        *editor, window.Host(), capture.bgraPixels, capture.widthPx, capture.heightPx, window.Host().GetDpi() / 96.f, Require);
    const auto diagramSource    = editor->GetText();
    const auto diagramSelection = editor->GetSelection();
    const auto diagramRevision  = editor->Revision();
    window.Host().DebugSimulateDeviceLoss();
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(capture), "capture native diagram after device replacement");
    SemanticDiagramTests::SelectionPixels(
        *editor, window.Host(), capture.bgraPixels, capture.widthPx, capture.heightPx, window.Host().GetDpi() / 96.f, Require);
    Require(editor->GetText() == diagramSource && editor->GetSelection() == diagramSelection && editor->Revision() == diagramRevision,
            "native diagram device recovery preserves source, selection and revision");
}
void TestRichTextEditorNativeFootnoteBlockSourceEdits()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    for (const auto& scenario : FootnoteBlockTests::scenarios)
    {
        editor->SetText(std::wstring(scenario.source));
        RenderEditor(window);
        const auto syntax = editor->GetMarkdownSyntax();
        Require(syntax != nullptr, "native note blocks prepare on the host owner turns");
        FootnoteBlockTests::CheckSyntax(*syntax, scenario, Require);
        const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(semantic && semantic->Syntax() == syntax && editor->GetText() == scenario.source && ! editor->CanUndo(),
                "native note source and history survive literal semantic preparation");
    }
    const std::wstring source = L"[^n]: first\r\n\r\n    second\r\n";
    editor->SetText(source);
    RenderEditor(window);
    const auto at = source.find(L"second");
    editor->SetSelection({at, at + 6u});
    for (const auto command : {MarkdownCommand::ToggleStyle, MarkdownCommand::SetHeading, MarkdownCommand::SetList, MarkdownCommand::InsertTable})
        Require(editor->ExecuteMarkdownCommand({command}) == MarkdownCommandStatus::Unavailable && editor->GetText() == source && ! editor->CanUndo(),
                "initial native literal note commands reject child prefix reinterpretation atomically");
    Require(editor->ReplaceSelection(L"\u03b2") && editor->Undo() && editor->GetText() == source && editor->Redo(),
            "raw native note replacement remains one reversible Unicode transaction");
}
void TestRichTextEditorNativeFootnoteResolutionAndSourceEdits()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    FootnoteResolutionTests::ExerciseSourceEdits(*editor,
                                                 [&] { RenderEditor(window); },
                                                 [&](const auto& syntax)
    {
        const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
        if (semantic)
            FootnoteResolutionTests::CheckSemantic(*semantic, Require);
        return semantic && semantic->Syntax() == syntax && semantic->Syntax()->Source() == syntax->Source();
    },
                                                 Require);
    FootnoteResolutionTests::ExerciseNavigation(*editor, window.Host(), [&] { RenderEditor(window); }, Require, MK_CONTROL, MK_SHIFT);
    RichEditorClipboard clipboard;
    const auto source = editor->GetText();
    const auto first = source.find(L"A body") + 1u, last = source.find(L"main") + 1u;
    editor->SetSelection({last, first});
    const auto redo = editor->CanRedo();
    Require(editor->OnCopy(window.Host()) && clipboard.text == source.substr(first, last - first) && editor->CanRedo() == redo && editor->GetText() == source,
            "copy across reordered footers uses the exact raw source interval without touching history or the system clipboard");
}
void TestRichTextEditorNativeParserCapacitySourceFallback()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::Gfm029);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    MarkdownCapacityTests::EditorFallback(*editor, window.Host(), [&] { RenderEditor(window); }, Require);
}
void TestRichTextEditorNativeRetainedObjectSourceEditing()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<SemanticSourceBlockTests::SourceEditingEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    SemanticSourceBlockTests::Retained(*editor, window.Host(), [&] { RenderEditor(window); }, Require);
}
void TestRichTextEditorNativeImagePathPaste()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    RichImagePathTests::Paths(Require);
    RichImagePathTests::Codec(Require);
    RichImagePathTests::Retained(*editor, [&] { RenderEditor(window); }, Require);
    RichEditorClipboard clipboard;
    editor->SetText(L"ok ");
    editor->SetSelection({3u, 3u});
    RenderEditor(window);
    clipboard.text = L"C:\\docs\\a.png";
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"ok ![a](a.png)",
            "native clipboard action commits generated source through ordinary history");
    Require(editor->Undo() && editor->GetText() == L"ok ", "native path paste has one undo transaction");
}
void TestRichTextNativeImageDecoder()
{
    RichImageTests::Core(Require);
    RichImageResourceTests::Admission(Require);
}
void TestRichTextEditorNativeRectangularTablePaste()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    window.Host().SetRoot(std::move(owned));
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    constexpr std::wstring_view original = L"| A | B | C |\r\n"
                                           L"| --- | --- | --- |\r\n"
                                           L"| keep | one | two |\r\n"
                                           L"| last |\r\n\r\nTail.\r\n";
    constexpr std::wstring_view updated  = L"| A | B | C |\r\n"
                                           L"| --- | --- | --- |\r\n"
                                           L"| keep | x\\|\u03b1 | use&#32;\\\"quotes\\\" |\r\n"
                                           L"| last |  | \u6f22\u5b57 |\r\n\r\nTail.\r\n";
    editor->SetText(std::wstring(original));
    const auto at = original.find(L"one") + 1u;
    editor->SetSelection({at, at});
    RenderEditor(window);
    std::size_t notices{};
    editor->SetOnTextChanged([&] { ++notices; });
    const auto paste = [&](std::wstring_view payload)
    {
        RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), payload), "seed private Unicode clipboard data");
        Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL), "native Ctrl+V consumes the edit");
    };
    paste(L"\"x|\u03b1\"\t\"use \"\"quotes\"\"\"\r\n\t\u6f22\u5b57\r\n");
    Require(editor->GetText() == updated && notices == 1u, "rectangle replaces literal cells and materializes padded cells in one edit");
    const auto caret = updated.find(L"x\\|\u03b1") + 4u;
    Require(editor->GetSelection() == Selection{caret, caret}, "the caret stays in the first pasted cell");
    Require(editor->Undo() && editor->GetText() == original && editor->GetSelection() == Selection{at, at} && ! editor->CanUndo(),
            "one undo restores the exact table and pre-paste caret");
    Require(editor->Redo() && editor->GetText() == updated && editor->GetSelection() == Selection{caret, caret}, "redo restores the whole rectangle");
    RenderEditor(window);
    const auto revision = editor->Revision();
    const auto before   = notices;
    for (const auto payload : {L"a\tb\tc", L"a\tb\r\nragged", L"a\tb\r\nc\td\r\ne\tf", L"\"malformed\tb"})
    {
        paste(payload);
        Require(editor->Revision() == revision && editor->GetText() == updated && editor->GetSelection() == Selection{caret, caret} && notices == before,
                "overflowing, ragged and malformed paste are atomic refusals");
    }
    const auto proseEnd = updated.find(L"Tail.") + 5u;
    editor->SetSelection({proseEnd, proseEnd});
    RenderEditor(window);
    paste(L"\tordinary");
    Require(editor->GetText().ends_with(L"Tail.\tordinary\r\n"), "ordinary tabbed paste outside a table retains its literal existing behavior");
    editor->SetOnTextChanged({});
}
void TestRichTextEditorGraphicalTableRange()
{
    AttachedHostWindow window;
    Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 320, 500, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
            "keep the wrapped row and padded row visible in the hidden test viewport");
    auto root    = std::make_unique<RichTextEditor>();
    auto* editor = root.get();
    auto& host   = window.Host();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    host.SetRoot(std::move(root));
    host.SetFocusControl(editor, false);
    RichEditorClipboard clipboard;
    const std::wstring original = L"| A | B | C |\r\n| --- | :---: | --- |\r\n"
                                  L"| keep | One long wrapped description with several words and another phrase | |\r\n"
                                  L"| last |\r\n\r\nTail.\r\n";
    const std::wstring updated  = L"| A | B | C |\r\n| --- | :---: | --- |\r\n"
                                  L"| keep | first | second|\r\n| last | third | fourth |\r\n\r\nTail.\r\n";
    editor->SetText(original);
    RenderEditor(window);
    const auto doc = editor->GetAcknowledgedSemanticDocument(host);
    Require(doc != nullptr, "prepare graphical table selection");
    const auto elements = doc->Elements();
    const auto table    = std::ranges::find(elements, SemanticRole::Table, &SemanticElement::role);
    Require(table != elements.end(), "find rendered table");
    const auto tableIndex = static_cast<std::size_t>(table - elements.begin());
    const auto row1       = elements[table->firstChild].nextSibling;
    const auto row2       = elements[row1].nextSibling;
    const auto b1         = elements[elements[row1].firstChild].nextSibling;
    const auto c2         = elements[elements[elements[row2].firstChild].nextSibling].nextSibling;
    const auto cellCenter = [&](std::size_t cell)
    {
        const auto bounds = editor->GetSemanticElementBounds(host, cell);
        Require(bounds.has_value(), "table cell has a full native frame");
        return D2D1::Point2F((bounds->left + bounds->right) * .5f, (bounds->top + bounds->bottom) * .5f);
    };
    const auto start = cellCenter(c2), end = cellCenter(b1);
    const RichTextTableCellRange rectangle{tableIndex, 1u, 2u, 1u, 2u};
    Require(editor->OnMouseDown(host, start, false, 0u) && editor->OnMouseMove(host, end, MK_LBUTTON) && editor->OnMouseUp(host, end, false, 0u) &&
                editor->GetTableCellRange() == rectangle,
            "reverse pointer drag spans real, empty and generated cells across wrapped rows");
    RenderEditor(window);
    Require(editor->DebugGetState().preparedSelectionRectangles == 1u && editor->GetSelection().anchor == editor->GetSelection().caret,
            "the cell rectangle prepares a visual selection independently of the text caret");
    const auto paste = [&](std::wstring_view tsv)
    {
        clipboard.text.assign(tsv);
        Require(editor->OnKeyDown(host, 'V', MK_CONTROL), "Ctrl+V routes through the graphical table range");
    };
    paste(L"one\ttwo");
    Require(editor->GetText() == original && ! editor->CanUndo() && editor->GetTableCellRange() == rectangle,
            "a size mismatch keeps the range, caret and source unchanged");
    const auto beforePaste = editor->GetSelection();
    for (const auto* invalid : {L"one\ttwo\r\nthree", L"one\ttwo\r\nthree\tfour\r\nfive\tsix", L"\"unterminated\ttwo\r\nthree\tfour"})
    {
        paste(invalid);
        Require(editor->GetText() == original && ! editor->CanUndo() && editor->GetTableCellRange() == rectangle && editor->GetSelection() == beforePaste,
                "ragged, oversized and malformed TSV leave the graphical range intact");
    }
    paste(L"first\tsecond\r\nthird\tfourth");
    Require(editor->GetText() == updated && ! editor->GetTableCellRange() && editor->CanUndo(), "TSV fills all four cells and dismisses the range");
    Require(editor->Undo() && editor->GetText() == original && ! editor->CanUndo() && editor->Redo() && editor->GetText() == updated,
            "one undo and redo restore both exact table revisions including the padded row");
    Require(editor->Undo(), "restore original table for keyboard selection");
    RenderEditor(window);
    const auto offset = original.find(L"One long");
    editor->SetSelection({offset, offset});
    Require(editor->OnKeyDown(host, VK_DOWN, MK_SHIFT) && editor->OnKeyDown(host, VK_RIGHT, MK_SHIFT) && editor->GetTableCellRange() == rectangle,
            "Shift+Down and Shift+Right select by cell identity through generated cells sharing an ACP");
    editor->SetZoom(1.25f);
    RenderEditor(window);
    Require(editor->GetTableCellRange() == rectangle && editor->DebugGetState().preparedSelectionRectangles == 1u,
            "reflow preserves the logical range and repaints its new bounds");
    Require(editor->OnKeyDown(host, VK_ESCAPE, 0u) && ! editor->GetTableCellRange() && editor->GetText() == original, "Escape clears the range with no edit");

    editor->SetSelection({offset, offset});
    Require(editor->TrySelectTableRange(host, RichTextTableSelection::Row) && editor->GetTableCellRange() == RichTextTableCellRange{tableIndex, 1u, 1u, 0u, 2u},
            "select row includes the empty last cell");
    Require(editor->TrySelectTableRange(host, RichTextTableSelection::Column) &&
                editor->GetTableCellRange() == RichTextTableCellRange{tableIndex, 0u, 2u, 2u, 2u},
            "select column starts from the active cell and includes the header and generated cell");
    Require(editor->TrySelectTableRange(host, RichTextTableSelection::Table) &&
                editor->GetTableCellRange() == RichTextTableCellRange{tableIndex, 0u, 2u, 0u, 2u} && editor->GetText() == original && ! editor->CanUndo(),
            "select table includes padded cells without modifying the source or history");
    editor->SetSelection({original.find(L"Tail"), original.find(L"Tail")});
    Require(! editor->TrySelectTableRange(host, RichTextTableSelection::Table) && ! editor->GetTableCellRange(), "outside prose is not a table");
    editor->SetText(L"| Only |\r\n| --- |\r\n| One |\r\n");
    editor->SetSelection({2u, 2u});
    Require(! editor->TrySelectTableRange(host, RichTextTableSelection::Row), "stale geometry cannot select a cell");
    RenderEditor(window);
    Require(editor->TrySelectTableRange(host, RichTextTableSelection::Row) && editor->GetTableCellRange() && editor->GetTableCellRange()->lastColumn == 0u &&
                editor->GetTableCellRange()->lastRow == 0u,
            "a one-cell row still selects a rectangle");
}
void TestRichTextEditorNativeFileReferencePaste()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    RichImagePathTests::FileReferences(Require);
    RichImagePathTests::RetainedFileReferences(*editor, [&] { RenderEditor(window); }, Require);
    editor->SetText(L"replace");
    editor->SetSelection({7u, 0u});
    RenderEditor(window);
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0C:\\docs\\report.pdf\0";
    const auto bytes         = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    clipboard.fileData.reset(GlobalAlloc(GMEM_MOVEABLE, bytes.size()));
    Require(clipboard.fileData != nullptr, "native file-reference fixture owns clipboard storage");
    auto* data = GlobalLock(clipboard.fileData.get());
    Require(data != nullptr, "native file-reference fixture locks clipboard storage");
    std::memcpy(data, bytes.data(), bytes.size());
    GlobalUnlock(clipboard.fileData.get());
    std::size_t notices{};
    editor->SetOnTextChanged([&] { ++notices; });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"![a](a.png)\r\n\r\n[report\\.pdf](report.pdf)" && notices == 1u,
            "native Ctrl+V reads real wide-file transport and commits mixed Markdown once");
    Require(clipboard.opens == 1u && clipboard.closes == 1u, "native mixed paste uses one nonblocking clipboard read");
    Require(editor->Undo() && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u} && ! editor->CanUndo(),
            "native mixed clipboard paste restores the backward selection in one undo");
    editor->SetOnTextChanged({});
    clipboard.fileData.reset();
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"\"C:\\docs\\files\\report.pdf\""), "native Unicode file-path clipboard data");
    RenderEditor(window);
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"[report\\.pdf](files/report.pdf)",
            "native quoted text file path becomes a full-filename relative link");
    Require(editor->Undo() && editor->GetText() == L"replace", "native text file-path link is one undo transaction");
    BITMAPINFOHEADER header{};
    header.biSize        = sizeof(header);
    header.biWidth       = 2;
    header.biHeight      = 2;
    header.biPlanes      = 1u;
    header.biBitCount    = 32u;
    header.biCompression = BI_RGB;
    header.biSizeImage   = 16u;
    std::vector<std::byte> dib(sizeof(header) + 16u);
    std::memcpy(dib.data(), &header, sizeof(header));
    clipboard.dibData.reset(GlobalAlloc(GMEM_MOVEABLE, dib.size()));
    Require(clipboard.dibData != nullptr, "bitmap fixture owns fake clipboard storage");
    auto* bitmap = GlobalLock(clipboard.dibData.get());
    Require(bitmap != nullptr, "bitmap fixture locks fake clipboard storage");
    std::memcpy(bitmap, dib.data(), dib.size());
    GlobalUnlock(clipboard.dibData.get());
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"plain text"), "mixed bitmap fixture supplies Unicode text");
    window.Host().SetClipboardPreference(TextClipboardPreference::ImageFirst);
    window.Host().SetFocusControl(editor, false);
    editor->SetText(L"replace");
    editor->SetSelection({7u, 0u});
    RenderEditor(window);
    unsigned bitmapCalls{};
    editor->SetBitmapPasteHandler([&](std::span<const std::byte> bytes, bool v5) -> std::optional<std::wstring>
    {
        ++bitmapCalls;
        Require(! v5 && std::ranges::equal(bytes, dib) && clipboard.opens == clipboard.closes,
                "asset callback receives owned exact DIB after clipboard release");
        return L"C:\\docs\\bitmap.png";
    });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"![bitmap](bitmap.png)" && bitmapCalls == 1u,
            "explicit image-first paste takes priority over Unicode and inserts an application-saved asset");
    Require(editor->Undo() && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u},
            "bitmap paste restores exact source and backward selection in one undo");
    clipboard.fileData.reset(GlobalAlloc(GMEM_MOVEABLE, bytes.size()));
    Require(clipboard.fileData != nullptr, "mixed clipboard offers an owned file list");
    auto* mixedFiles = GlobalLock(clipboard.fileData.get());
    Require(mixedFiles != nullptr, "mixed file-list fixture locks its storage");
    std::memcpy(mixedFiles, bytes.data(), bytes.size());
    GlobalUnlock(clipboard.fileData.get());
    RenderEditor(window);
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"![a](a.png)\r\n\r\n[report\\.pdf](report.pdf)" && bitmapCalls == 1u,
            "file list takes priority over a simultaneous bitmap");
    Require(editor->Undo() && editor->GetText() == L"replace", "mixed file-list paste remains one undo");
    RenderEditor(window);
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL | MK_SHIFT) && editor->GetText() == L"plain text" && bitmapCalls == 1u,
            "plain paste ignores a simultaneous bitmap offer");
    Require(editor->Undo() && editor->GetText() == L"replace", "plain paste remains one undo");
    clipboard.fileData.reset();
    RenderEditor(window);
    editor->SetBitmapPasteHandler([&](std::span<const std::byte>, bool) -> std::optional<std::wstring>
    {
        editor->SetSelection({0u, 0u});
        return L"C:\\docs\\bitmap.png";
    });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"replace" && editor->GetSelection() == Selection{0u, 0u},
            "asset callback selection changes supersede the pending paste");
    editor->SetSelection({7u, 0u});
    RenderEditor(window);
    editor->SetBitmapPasteHandler([&](std::span<const std::byte>, bool) -> std::optional<std::wstring>
    {
        editor->SetSelection({0u, 0u});
        editor->SetSelection({7u, 0u});
        return L"C:\\docs\\bitmap.png";
    });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u},
            "selection epoch rejects a callback that moves away and back to the same range");
    editor->SetBitmapPasteHandler({});
}
void TestRichTextEditorNativeImageResources()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    const auto scale = window.Host().GetDpi() / 96.f;
    Require(SetWindowPos(
                window.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(320.f * scale), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "native image fixture has a stable DIP viewport");
    RichImageResourceTests::Retained(*editor, window.Host(), [&] { RenderEditor(window); }, Require);
    editor->ReloadImages();
    RenderEditor(window);
    std::vector<RichImageRequest> requests(0u);
    editor->TakePendingImageRequests(requests);
    Require(requests.size() == 1u, "native retirement fixture has one pending image");
    const auto retired = requests[0];
    window.Host().SetRoot(nullptr);
    Require(retired.Cancelled(), "native control destruction cancels its externally held image job");
}
void TestRichTextEditorNativeImagePixels()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    const auto scale = window.Host().GetDpi() / 96.f;
    Require(SetWindowPos(
                window.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(320.f * scale), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "native raster fixture has a stable DIP viewport");
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    window.PumpMessages();
    RichImageResourceTests::ReadyPicture(*editor, [&] { RenderEditor(window); }, Require, true);
    WindowHostBitmapCapture capture;
    Require(window.Host().DebugCaptureBitmap(capture), "native image raster capture without desktop activation");
    RichImageResourceTests::PatternPixels(
        *editor, window.Host(), capture.bgraPixels, capture.widthPx, capture.heightPx, window.Host().GetDpi() / 96.f, Require);
    editor->SetSelection({0u, editor->GetText().size()});
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(capture), "native selected image raster capture");
    RichImageResourceTests::PatternPixels(
        *editor, window.Host(), capture.bgraPixels, capture.widthPx, capture.heightPx, window.Host().GetDpi() / 96.f, Require, true);
    const auto imageSource    = editor->GetText();
    const auto imageSelection = editor->GetSelection();
    const auto imageRevision  = editor->Revision();
    window.Host().DebugSimulateDeviceLoss();
    RenderEditor(window);
    Require(window.Host().DebugCaptureBitmap(capture), "capture native raster image after device replacement");
    RichImageResourceTests::PatternPixels(
        *editor, window.Host(), capture.bgraPixels, capture.widthPx, capture.heightPx, window.Host().GetDpi() / 96.f, Require, true);
    std::vector<RichImageRequest> recoveredRequests(0u);
    editor->TakePendingImageRequests(recoveredRequests);
    Require(recoveredRequests.empty() && editor->GetText() == imageSource && editor->GetSelection() == imageSelection && editor->Revision() == imageRevision,
            "native raster device recovery preserves source and selection without re-requesting image bytes");
    constexpr std::string_view svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 20 20'><rect width='20' height='20' fill='red'/></svg>";
    std::shared_ptr<const RichImage> vectorImage;
    Require(SUCCEEDED(RichImage::CreateSvg(20u, 20u, std::as_bytes(std::span(svg)), vectorImage)), "create native SVG image fixture");
    editor->SetSelection({0u, 0u});
    editor->SetSvgImagesEnabled(true);
    editor->SetText(L"![vector](shape.svg)\n");
    RenderEditor(window);
    std::vector<RichImageRequest> requests(0u);
    editor->TakePendingImageRequests(requests);
    Require(requests.size() == 1u && editor->CompleteImageRequest(requests.front(), vectorImage), "publish native SVG resource");
    RenderEditor(window);
    const auto verifySvg = [&]
    {
        Require(window.Host().DebugCaptureBitmap(capture), "capture prepared native SVG pixels without activation");
        const auto document = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(static_cast<bool>(document), "native SVG semantic publication is current");
        const auto image = std::ranges::find(document->Elements(), SemanticRole::Image, &SemanticElement::role);
        Require(image != document->Elements().end(), "native SVG image remains present");
        const auto bounds = editor->GetSemanticElementBounds(window.Host(), static_cast<std::size_t>(image - document->Elements().begin()));
        Require(bounds && std::abs(bounds->right - bounds->left - 20.f) < .02f, "native SVG uses its prepared nominal size");
        const auto dpiScale = window.Host().GetDpi() / 96.f;
        const auto x        = static_cast<unsigned>((bounds->left + bounds->right) * .5f * dpiScale);
        const auto y        = static_cast<unsigned>((bounds->top + bounds->bottom) * .5f * dpiScale);
        Require(x < capture.widthPx && y < capture.heightPx, "native SVG oracle samples within the captured target");
        const auto offset = (static_cast<std::size_t>(y) * capture.widthPx + x) * 4u;
        Require(capture.bgraPixels[offset] < 5u && capture.bgraPixels[offset + 1u] < 5u && capture.bgraPixels[offset + 2u] > 250u &&
                    capture.bgraPixels[offset + 3u] > 250u,
                "native SVG draws its prepared red pixels");
    };
    verifySvg();
    const auto svgRevision = editor->Revision();
    window.Host().DebugSimulateDeviceLoss();
    RenderEditor(window);
    verifySvg();
    editor->TakePendingImageRequests(requests);
    Require(requests.empty() && editor->Revision() == svgRevision && editor->GetText() == L"![vector](shape.svg)\n",
            "native device recovery recreates SVG resources without changing source or re-requesting bytes");
}
void TestRichTextEditorNativeLosslessMarkdownPreparation()
{
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
    class SourceAdapterEditor final : public RichTextEditor
    {
    public:
        using RichTextEditor::ExportTextInputState;
        using RichTextEditor::RichTextEditor;
    };
#pragma warning(pop)
    const std::wstring source = L"# Unicode \U0001f600\r\n\n~~~lang\r\n# kept &NotEqualTilde;\n~~~\n[^unknown]: $x$\n";
    AttachedHostWindow window;
    auto owned   = std::make_unique<SourceAdapterEditor>(source);
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    RenderEditor(window);
    Require(! editor->GetMarkdownAnalysisProfile() && ! editor->GetMarkdownSyntax(), "analysis is additive and opt-in");
    editor->SetSelection({source.size(), source.size()});
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029, MarkdownProfile::RichMarkdown})
    {
        const auto revision = editor->Revision();
        editor->SetMarkdownAnalysisProfile(profile);
        Require(! editor->GetMarkdownSyntax() && editor->GetText() == source && editor->Revision() == revision && ! editor->CanUndo(),
                "profile selection preserves exact source/selection/history without fabricating a current result");
        RenderEditor(window);
        const auto syntax = editor->GetMarkdownSyntax();
        Require(syntax && syntax->Source() == source && syntax->Profile() == profile && syntax->Blocks()[2].kind == MarkdownBlockKind::FencedCode,
                "native ControlHost publishes keyed root syntax on ordinary owner turns");
        const auto advances = editor->DebugGetState().markdownPreparationAdvances;
        editor->SetMarkdownAnalysisProfile(profile);
        RenderEditor(window);
        Require(editor->GetMarkdownSyntax() == syntax && editor->DebugGetState().markdownPreparationAdvances == advances,
                "unchanged source/profile and geometry-only work retain completed pure analysis");
    }
    const auto held = editor->GetMarkdownSyntax();
    editor->SetText(std::wstring(32000u, L'&'));
    Require(window.Host().RenderInitialFrameForShow(), "native parser owner turn starts");
    const auto pending = editor->DebugGetState();
    Require(pending.markdownPreparationPending && pending.lastAdvanceMarkdownWork <= 4096u && ! editor->GetMarkdownSyntax(),
            "native parser yields with no stale current-source result");
    TextInputState input;
    Require(editor->ExportTextInputState(input) && input.text == editor->GetText(), "pending analysis preserves exact source adapter state without OS focus");
    Require(editor->OnChar(window.Host(), L'\u03b2', 0u) && editor->Undo(), "pending analysis does not block Unicode source transactions");
    Require(editor->DebugGetState().markdownPreparationAdvances == pending.markdownPreparationAdvances && held->Source() == source,
            "source input and reads never drain or mutate retained syntax");
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().markdownPreparationPending, "resume only latest native parser request");
    editor->SetVisible(false);
    Require(! editor->DebugGetState().markdownPreparationPending, "hidden native control cancels staged parsing");
    editor->SetVisible(true);
    Require(window.Host().RenderInitialFrameForShow() && editor->DebugGetState().markdownPreparationPending, "shown native control resumes staged parsing");
    window.Host().DebugSimulateDeviceLoss();
    Require(! editor->DebugGetState().markdownPreparationPending, "native resource loss retires the pending owner job");
    editor->SetText(source);
    RenderEditor(window);
    const auto fresh = editor->GetMarkdownSyntax();
    Require(fresh && fresh->Revision() == editor->Revision() && fresh->Source() == source && fresh != held, "only final revision can become current");
    editor->SetSelection({2u, 2u});
    Require(editor->ReplaceSelection(L"x") && editor->Undo(), "analysis-enabled edit undo retains source");
    const auto selection = editor->GetSelection();
    const auto revision  = editor->Revision();
    Require(editor->TrySetMarkdownAnalysisProfile(static_cast<MarkdownProfile>(99)) == SourceResult::InvalidArgument,
            "invalid Markdown profile returns a checked refusal");
    Require(editor->GetSelection() == selection && editor->Revision() == revision && editor->CanRedo(), "invalid profile is atomic");
    editor->SetMarkdownAnalysisProfile(std::nullopt);
    RenderEditor(window);
    Require(! editor->GetMarkdownSyntax() && editor->CanRedo() && fresh->Source() == source, "opt-out releases owner analysis while held revisions survive");
}
} // namespace

namespace
{
void TestRichTextEditorNetworkFileImagePolicy()
{
    struct Scenario
    {
        std::wstring_view base, destination, resolved;
    };
    constexpr Scenario scenarios[] = {{L"D:\\Writing\\Notes.md", L"//files.example.test/share/cover.bmp", L"\\\\files.example.test\\share\\cover.bmp"},
                                      {L"D:\\Writing\\Notes.md", L"file://files.example.test/share/cover.bmp", L"\\\\files.example.test\\share\\cover.bmp"},
                                      {L"D:\\Writing\\Notes.md", L"FILE://localhost/D:/Writing/cover.bmp", L"D:\\Writing\\cover.bmp"},
                                      {L"\\\\files.example.test\\share\\Notes.md", L"cover.bmp", L"\\\\files.example.test\\share\\cover.bmp"}};
    constexpr std::array<std::byte, 4> pixel{std::byte{0}, std::byte{0}, std::byte{255}, std::byte{255}};
    std::shared_ptr<const RichImage> pixels;
    RequireSucceeded(RichImage::CreatePbgra(1, 1, pixel, pixels), "synthetic network image pixels require no network or filesystem I/O");
    for (const auto& scenario : scenarios)
    {
        AttachedHostWindow window;
        auto owned   = std::make_unique<RichTextEditor>();
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        window.Host().SetRoot(std::move(owned));
        editor->SetRemoteImagesEnabled(false);
        editor->SetDocumentFilePath(std::wstring(scenario.base));
        const auto source = std::wstring(L"![local](file:///D:/Writing/local.bmp)\n\n![network](") + std::wstring(scenario.destination) + L")\n";
        editor->SetText(source);
        RenderEditor(window);
        std::vector<RichImageRequest> requests(0u);
        editor->TakePendingImageRequests(requests);
        Require(requests.size() == 1u && requests[0u].SourceKind() == RichImageSourceKind::LocalFile && requests[0u].FilePath() == L"D:\\Writing\\local.bmp",
                "disabled remote permission admits only the absolute local drive image for every network spelling/base");
        const auto local = requests[0u];
        Require(editor->CompleteImageRequest(local, pixels), "publish the explicit local request through the synthetic provider");
        Require(local.Cancelled(), "completed transport tokens retire while their decoded pixels remain cached");
        const auto revision  = editor->Snapshot();
        const auto selection = editor->GetSelection();
        editor->SetRemoteImagesEnabled(true);
        RenderEditor(window);
        editor->TakePendingImageRequests(requests);
        Require(requests.size() == 1u && requests[0u].SourceKind() == RichImageSourceKind::NetworkFile && requests[0u].Source() == scenario.resolved &&
                    requests[0u].FilePath().empty() && editor->GetImageResourceStatistics().readySources == 1u,
                "explicit permission classifies authority/UNC/relative-UNC requests separately without exposing an ungated local path");
        const auto network = requests[0u];
        Require(editor->CompleteImageRequest(network, pixels), "an opted-in network request accepts its matching synthetic completion");
        RenderEditor(window);
        Require(editor->GetImageResourceStatistics().readySources == 2u, "local and network sources retain separate owned identities");
        editor->SetRemoteImagesEnabled(false);
        Require(network.Cancelled() && editor->GetImageResourceStatistics().readySources == 1u && ! editor->CompleteImageRequest(network, pixels) &&
                    local.Cancelled(),
                "revoking permission immediately evicts network pixels and refuses late completion while preserving local pixels");
        RenderEditor(window);
        editor->TakePendingImageRequests(requests);
        Require(requests.empty() && editor->GetText() == source && editor->Snapshot().IsSameRevision(revision) && editor->GetSelection() == selection &&
                    ! editor->CanUndo() && ! editor->CanRedo(),
                "blocked network paths cause no retries, source changes, selection moves or history entries");
    }
}
void TestRichTextEditorRemoteImagePolicy()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"D:\\Writing\\Ideas.md");
    window.Host().SetRoot(std::move(owned));
    const std::wstring source = L"![local](cover.bmp)\n\n![remote](HTTPS://EXAMPLE.INVALID/Exact.bmp?q=Value)\n";
    editor->SetText(source);
    RenderEditor(window);
    std::vector<RichImageRequest> requests(0u);
    editor->TakePendingImageRequests(requests);
    Require(! editor->RemoteImagesEnabled() && requests.size() == 1u && requests[0].SourceKind() == RichImageSourceKind::LocalFile &&
                requests[0].FilePath() == L"D:\\Writing\\cover.bmp" && requests[0].Source() == requests[0].FilePath(),
            "remote image requests are absent by default while local requests retain their explicit file base");
    const auto local     = requests[0];
    const auto revision  = editor->Snapshot();
    const auto selection = editor->GetSelection();
    constexpr std::array<std::byte, 4> red{std::byte{0}, std::byte{0}, std::byte{255}, std::byte{255}};
    constexpr std::array<std::byte, 4> blue{std::byte{255}, std::byte{0}, std::byte{0}, std::byte{255}};
    std::shared_ptr<const RichImage> localPixels, remotePixels;
    RequireSucceeded(RichImage::CreatePbgra(1, 1, red, localPixels), "local privacy-policy image fixture");
    RequireSucceeded(RichImage::CreatePbgra(1, 1, blue, remotePixels), "remote privacy-policy image fixture");
    editor->SetRemoteImagesEnabled(true);
    Require(! local.Cancelled() && editor->CompleteImageRequest(local, localPixels),
            "opt-in preserves a dispatched local job and accepts its completion before policy preparation");
    RenderEditor(window);
    editor->TakePendingImageRequests(requests);
    Require(editor->RemoteImagesEnabled() && requests.size() == 1u && requests[0].SourceKind() == RichImageSourceKind::RemoteHttp &&
                requests[0].Source() == L"https://example.invalid/Exact.bmp?q=Value" && requests[0].FilePath().empty(),
            "explicit opt-in emits an immutable HTTP source with exact path/query and no misleading local path");
    const auto remote = requests[0];
    Require(editor->CompleteImageRequest(remote, remotePixels), "current opted-in remote pixels publish only on their owner");
    RenderEditor(window);
    Require(editor->GetImageResourceStatistics().readySources == 2u && editor->GetImageResourceStatistics().decodedBytes == 8u,
            "local and remote resources share the canonical decoded memory budget");
    editor->SetRemoteImagesEnabled(false);
    Require(! editor->RemoteImagesEnabled() && editor->GetImageResourceStatistics().readySources == 1u &&
                editor->GetImageResourceStatistics().decodedBytes == 4u && ! editor->CompleteImageRequest(remote, remotePixels),
            "opt-out immediately evicts remote pixels and rejects old completion while retaining local pixels");
    RenderEditor(window);
    editor->TakePendingImageRequests(requests);
    Require(requests.empty(), "off-by-default/disabled remote sources do not form a retry loop");
    editor->SetRemoteImagesEnabled(true);
    RenderEditor(window);
    editor->TakePendingImageRequests(requests);
    Require(requests.size() == 1u && requests[0] != remote && ! requests[0].Cancelled(), "a later opt-in owns a new remote request identity");
    const auto pending = requests[0];
    editor->SetRemoteImagesEnabled(false);
    Require(pending.Cancelled() && ! editor->CompleteImageRequest(pending, remotePixels),
            "disabling cancels an in-flight remote request before any later owner preparation");
    RenderEditor(window);
    Require(editor->GetText() == source && editor->Snapshot().IsSameRevision(revision) && editor->GetSelection() == selection && ! editor->CanUndo(),
            "all privacy transitions retain exact source, revision, selection and history");
    using DxUi::RichText::Detail::ResolveRemoteImageSource;
    for (const auto* invalid : {L"http://",
                                L"//example.invalid/a.png",
                                L"http://user:secret@example.invalid/a",
                                L"http://example.invalid/a#fragment",
                                L"http://example.invalid/a%",
                                L"http://example.invalid:0/a",
                                L"http://example.invalid:65536/a",
                                L"http://example.invalid\\a",
                                L"data:image/png,a",
                                L"http://example.invalid/a\r\nCookie: secret"})
        Require(! ResolveRemoteImageSource(invalid), "credentialed, ambiguous and unsupported sources are never remote image requests");
}
void CheckRichTextEditorEndKeepsCaretAtSoftWrapEnd(bool markdown)
{
    AttachedHostWindow window;
    const std::wstring text = L"alpha bravo charlie delta echo foxtrot golf hotel india juliet kilo lima mike november oscar papa quebec romeo sierra";
    auto owned              = std::make_unique<RichTextEditor>(text);
    auto* editor            = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(markdown);
    window.Host().SetRoot(std::move(owned));
    RenderEditor(window);
    window.Host().SetFocusControl(editor, false); // Logical focus only: no desktop takeover.
    editor->SetSelection({0u, 0u});
    const auto caretAt = [&](size_t source)
    {
        const auto rectangle = editor->TryGetTextInputCaretRect(window.Host(), source);
        Require(rectangle.has_value(), "prepared wrapped caret geometry");
        return rectangle.value();
    };
    const auto start = caretAt(0u);
    Require(editor->OnKeyDown(window.Host(), VK_END, 0u), "End on a wrapped line");
    const auto wrap = editor->GetSelection().caret;
    Require(wrap > 0u && wrap < text.size() && editor->GetSelection() == Selection{wrap, wrap}, "End stops at the soft wrap of the first visual line");
    const auto upper = caretAt(wrap);
    Require(upper.top == start.top && upper.left > start.left + 40.0f, "End puts the caret at the end of the upper line, not the start of the next");
    Require(editor->OnKeyDown(window.Host(), VK_END, 0u) && editor->GetSelection().caret == wrap && caretAt(wrap).top == start.top,
            "a repeated End stays at the end of the same visual line");
    Require(editor->OnKeyDown(window.Host(), VK_HOME, 0u) && editor->GetSelection().caret == 0u, "Home from the upper line end returns to its start");
    Require(editor->OnKeyDown(window.Host(), VK_END, 0u) && editor->OnKeyDown(window.Host(), VK_DOWN, 0u) &&
                caretAt(editor->GetSelection().caret).top > upper.top &&
                caretAt(editor->GetSelection().caret).top < upper.top + 2.5f * (upper.bottom - upper.top),
            "Down from the upper line end moves exactly one visual line");
    editor->SetSelection({wrap, wrap});
    Require(caretAt(wrap).top > start.top, "a programmatic caret at the same offset keeps the downstream line start");
    editor->SetSelection({0u, 0u});
    Require(editor->OnKeyDown(window.Host(), VK_END, MK_SHIFT) && editor->GetSelection() == Selection{0u, wrap} && caretAt(wrap).top == start.top,
            "Shift+End extends to the upper line end with the same affinity");
    editor->SetSelection({0u, 0u});
    Require(editor->OnKeyDown(window.Host(), VK_END, 0u) && editor->OnKeyDown(window.Host(), VK_RIGHT, 0u) && editor->OnKeyDown(window.Host(), VK_LEFT, 0u) &&
                editor->GetSelection().caret == wrap && caretAt(wrap).top > start.top,
            "arrow movement back to the wrap offset does not reuse the earlier upstream affinity");
    Require(editor->OnKeyDown(window.Host(), VK_END, 0u) && editor->GetText() == text && ! editor->CanUndo(),
            "caret affinity never changes the source model or its history");
}
void TestRichTextEditorEndKeepsCaretAtSoftWrapEnd()
{
    CheckRichTextEditorEndKeepsCaretAtSoftWrapEnd(false);
    CheckRichTextEditorEndKeepsCaretAtSoftWrapEnd(true);
}
void TestRichTextEditorGraphicalParagraphKeys()
{
    AttachedHostWindow window;
    const std::wstring text = L"# Lead\r\n\r\n**First** paragraph with multiple visible lines for the caret to move over.\r\n\r\n"
                              L"> Second paragraph with different presentation.\r\n\r\nLast paragraph.";
    auto owned              = std::make_unique<RichTextEditor>(text);
    auto* editor            = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto& host = window.Host();
    host.SetRoot(std::move(owned));
    RenderEditor(window);
    host.SetFocusControl(editor, false);

    const auto first = text.find(L"First"), inside = text.find(L"multiple"), firstEnd = text.find(L"\r\n", inside);
    const auto second = text.find(L"Second"), last = text.find(L"Last");
    editor->SetSelection({inside, inside});
    Require(editor->OnKeyDown(host, VK_UP, MK_CONTROL) && editor->GetSelection() == Selection{first, first},
            "Ctrl+Up moves to the start of the visible paragraph body");
    Require(editor->OnKeyDown(host, VK_UP, MK_CONTROL) && editor->GetSelection() == Selection{2u, 2u},
            "Ctrl+Up from a paragraph start reaches the previous visible heading");
    Require(editor->OnKeyDown(host, VK_DOWN, MK_CONTROL) && editor->GetSelection() == Selection{first, first} && editor->OnKeyDown(host, VK_DOWN, MK_CONTROL) &&
                editor->GetSelection() == Selection{second, second} && editor->OnKeyDown(host, VK_DOWN, MK_CONTROL) &&
                editor->GetSelection() == Selection{last, last},
            "Ctrl+Down walks visible paragraphs, including a quote body, in document order");
    editor->SetSelection({inside, inside});
    Require(editor->OnKeyDown(host, VK_DOWN, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == Selection{inside, firstEnd},
            "Ctrl+Shift+Down extends to the end of the current paragraph");
    Require(editor->OnKeyDown(host, VK_UP, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == Selection{inside, first},
            "Ctrl+Shift+Up keeps the anchor and reverses the visible selection");
    Require(editor->OnKeyDown(host, VK_END, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == Selection{inside, text.size()} &&
                editor->OnKeyDown(host, VK_HOME, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == Selection{inside, 0u},
            "Ctrl+Shift+Home and End extend to document boundaries without moving the anchor");
    Require(editor->GetText() == text && ! editor->CanUndo() && host.GetFocusControl() == editor,
            "paragraph shortcuts preserve source, history and editor focus");
    Require(editor->OnKeyDown(host, VK_HOME, MK_CONTROL) && editor->GetSelection() == Selection{2u, 2u} && editor->OnKeyDown(host, VK_BACK, 0u) &&
                editor->GetText() == text.substr(2u) && editor->Undo() && editor->GetText() == text,
            "Ctrl+Home reaches the visible title boundary and Backspace demotes it as one undoable edit");
}
void TestRichTextEditorModifiedVisualErase()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto& host = window.Host();
    host.SetRoot(std::move(owned));
    for (const bool backwards : {false, true})
    {
        const UINT key   = backwards ? VK_BACK : VK_DELETE;
        const auto caret = backwards ? 6u : 2u;
        editor->SetText(L"**word**\r\n");
        RenderEditor(window);
        editor->SetSelection({caret, caret});
        Require(editor->OnKeyDown(host, key, MK_CONTROL) && editor->GetText() == L"\r\n" && editor->GetSelection() == Selection{0u, 0u},
                "word erase drops the empty graphical decoration in either direction");
        Require(editor->Undo() && editor->GetText() == L"**word**\r\n" && editor->GetSelection() == Selection{caret, caret},
                "one undo restores the exact source and caret");

        RenderEditor(window);
        Require(editor->OnKeyDown(host, key, 0u) && editor->GetText() == (backwards ? L"**wor**\r\n" : L"**ord**\r\n"),
                "character erase preserves a wrapper whose body is still visible");
        Require(editor->OnKeyDown(host, key, MK_CONTROL) && editor->GetText() == L"\r\n" && editor->GetSelection() == Selection{0u, 0u},
                "rapid word erase before reflow clears the remaining text and decoration together");
        Require(editor->Undo() && editor->GetText() == (backwards ? L"**wor**\r\n" : L"**ord**\r\n"),
                "undo separates rapid word deletion from the preceding character deletion");

        const auto punctuated = backwards ? L"**caf\u00e9!**\r\n" : L"**!caf\u00e9**\r\n";
        const auto initial    = backwards ? 7u : 2u;
        editor->SetText(punctuated);
        RenderEditor(window);
        editor->SetSelection({initial, initial});
        Require(editor->OnKeyDown(host, key, 0u) && editor->GetText() == L"**caf\u00e9**\r\n" && editor->GetSelection() == Selection{caret, caret} &&
                    ! editor->GetAcknowledgedSemanticDocument(host),
                "punctuation is a separate grapheme at either inline boundary");
        Require(editor->OnKeyDown(host, key, MK_CONTROL) && editor->GetText() == L"\r\n" && editor->GetSelection() == Selection{0u, 0u},
                "rapid word deletion still owns the wrapper after punctuation");
        Require(editor->Undo() && editor->GetText() == L"**caf\u00e9**\r\n" && editor->GetSelection() == Selection{caret, caret} && editor->Undo() &&
                    editor->GetText() == punctuated && editor->GetSelection() == Selection{initial, initial} && editor->Redo() && editor->Redo() &&
                    editor->GetText() == L"\r\n" && editor->GetSelection() == Selection{0u, 0u},
                "punctuation and word edits retain separate undo and redo boundaries");

        editor->SetText(L"one **two**");
        RenderEditor(window);
        const Selection extended = backwards ? Selection{6u, 0u} : Selection{0u, 6u};
        editor->SetSelection({extended.anchor, extended.anchor});
        Require(editor->OnKeyDown(host, backwards ? VK_LEFT : VK_RIGHT, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == extended,
                "word extension reaches the next visible edge past a bold opener in either direction");
        Require(editor->OnKeyDown(host, key, 0u) && editor->GetText() == L"**two**" && editor->GetSelection() == Selection{0u, 0u},
                "erasing the selection leaves the next word's markup intact");
        Require(editor->Undo() && editor->GetText() == L"one **two**" && editor->GetSelection() == extended && editor->Redo() &&
                    editor->GetText() == L"**two**" && editor->GetSelection() == Selection{0u, 0u},
                "undo restores the directional selection and redo restores the deletion");
        Require(editor->Undo(), "restore the original source for an explicit source selection");
        RenderEditor(window);
        editor->SetSelection({extended.anchor, extended.anchor});
        Require(editor->OnKeyDown(host, backwards ? VK_LEFT : VK_RIGHT, MK_CONTROL | MK_SHIFT) && editor->GetSelection() == extended,
                "recreate a graphical selection before explicitly replacing it at the same offsets");
        editor->SetSelection(extended);
        Require(editor->OnKeyDown(host, key, 0u) && editor->GetText() == L"two**" && editor->Undo() && editor->GetText() == L"one **two**",
                "an explicit source interval owns the exact supplied offsets, including the opening markers");
    }
}
void TestRichTextEditorSpellingSquiggleIsContinuousAcrossThemes()
{
    constexpr std::wstring_view source = L"spellcheckerwavefixture";
    for (unsigned variant = 0u; variant < 3u; ++variant)
    {
        AttachedHostWindow window;
        auto theme         = MakeDefaultThemePalette(variant == 1u);
        theme.highContrast = variant == 2u;
        window.Host().SetTheme(theme);
        auto owned   = std::make_unique<RichTextEditor>(std::wstring(source));
        auto* editor = owned.get();
        editor->SetViewMode(ViewMode::Source);
        window.Host().SetRoot(std::move(owned));
        const float scale = window.Host().GetDpi() / 96.f;
        Require(
            SetWindowPos(
                window.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(220.f * scale), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) !=
                FALSE,
            "spelling sample has room for a single line");
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        RenderEditor(window);

        WindowHostBitmapCapture plain, marked;
        Require(window.Host().DebugCaptureBitmap(plain), "capture undecorated spelling sample without activation");
        const auto first = editor->TryGetTextInputCaretRect(window.Host(), 0u);
        const auto last  = editor->TryGetTextInputCaretRect(window.Host(), source.size());
        Require(first && last, "spelling sample exposes its actual text range");

        const std::array squiggle{
            RichTextDecoration{0u, 11u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Error, RichTextAnnotationKind::SpellingError},
            RichTextDecoration{
                11u, source.size() - 11u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Error, RichTextAnnotationKind::SpellingError},
        };
        Require(SUCCEEDED(editor->TrySetDecorations(editor->Snapshot(), squiggle)), "install spelling squiggle on the current source revision");
        RenderEditor(window);
        Require(window.Host().DebugCaptureBitmap(marked), "capture spelling squiggle without activation");
        Require(plain.widthPx == marked.widthPx && plain.heightPx == marked.heightPx, "paired spelling captures use the same raster dimensions");

        const auto xFirst = std::max(0, static_cast<int>(std::ceil(first->left * scale) + 1.f));
        const auto xLast  = std::min(static_cast<int>(plain.widthPx), static_cast<int>(std::floor(last->left * scale) - 1.f));
        const auto yFirst = std::max(0, static_cast<int>(std::floor((first->top - 2.f) * scale)));
        const auto yLast  = std::min(static_cast<int>(plain.heightPx), static_cast<int>(std::ceil((first->bottom + 7.f) * scale)));
        Require(xLast - xFirst > static_cast<int>(10.f * scale) && yLast > yFirst, "actual spelling range fits inside the captured surface");

        std::vector<float> centerY(static_cast<size_t>(xLast - xFirst), -1.f);
        for (int x = xFirst; x < xLast; ++x)
        {
            float yTotal{};
            unsigned changed{};
            for (int y = yFirst; y < yLast; ++y)
            {
                const auto pixel      = (static_cast<size_t>(y) * plain.widthPx + static_cast<size_t>(x)) * 4u;
                const auto difference = std::max({std::abs(static_cast<int>(plain.bgraPixels[pixel]) - static_cast<int>(marked.bgraPixels[pixel])),
                                                  std::abs(static_cast<int>(plain.bgraPixels[pixel + 1u]) - static_cast<int>(marked.bgraPixels[pixel + 1u])),
                                                  std::abs(static_cast<int>(plain.bgraPixels[pixel + 2u]) - static_cast<int>(marked.bgraPixels[pixel + 2u]))});
                if (difference > 32)
                {
                    yTotal += static_cast<float>(y);
                    ++changed;
                }
            }
            if (changed != 0u)
                centerY[static_cast<size_t>(x - xFirst)] = yTotal / static_cast<float>(changed);
        }

        float lowest  = std::numeric_limits<float>::max();
        float highest = std::numeric_limits<float>::lowest();
        unsigned directionChanges{};
        int priorDirection{};
        for (size_t column = 0u; column < centerY.size(); ++column)
        {
            const float y = centerY[column];
            Require(y >= 0.f, "squiggle ink spans every column of the actual text range");
            lowest  = std::min(lowest, y);
            highest = std::max(highest, y);
            if (column == 0u)
                continue;
            const float step = y - centerY[column - 1u];
            Require(std::abs(step) <= 2.5f * scale, "adjacent squiggle columns join without a discontinuous jump");
            const int direction = (step > .15f * scale) - (step < -.15f * scale);
            if (direction != 0)
            {
                if (priorDirection != 0 && direction != priorDirection)
                    ++directionChanges;
                priorDirection = direction;
            }
        }
        const float periods = static_cast<float>(centerY.size()) / (5.f * scale);
        Require(highest - lowest >= .9f * scale && highest - lowest <= 3.f * scale, "squiggle has a visible, controlled peak-to-trough height");
        Require(static_cast<float>(directionChanges) >= 1.4f * periods && static_cast<float>(directionChanges) <= 2.6f * periods,
                "squiggle alternates smooth crests and troughs across the word");
    }
}
void TestRichTextEditorNativeCodeCopy()
{
    AttachedHostWindow window;
    RichEditorClipboard clipboard;
    const std::wstring source = L"```cpp\r\n  int x = 1;\r\n```\r\n";
    auto owned                = std::make_unique<RichTextEditor>(source);
    auto* editor              = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto appearance                 = editor->GetAppearance();
    appearance.markdownPresentation = MarkdownPresentationStyle::Subtle;
    editor->SetAppearance(appearance);
    Require(editor->TrySetNativeCodeCopy(L"Copy code") == SourceResult::Success, "enable the localized native action");
    auto& host = window.Host();
    host.SetRoot(std::move(owned));
    RenderEditor(window);
    host.DebugSetAnimationClockForTest(1000u);
    const auto document = editor->GetAcknowledgedSemanticDocument(host);
    Require(bool(document), "current code publication");
    const auto elements = document->Elements();
    const auto found    = std::ranges::find(elements, SemanticRole::Code, &SemanticElement::role);
    Require(found != elements.end(), "fixture publishes a code block");
    const auto element = static_cast<std::size_t>(found - elements.begin());
    const auto button  = editor->GetSemanticCodeCopyBounds(host, element);
    Require(button.has_value(), "code action has a prepared header target");
    const auto selection = Selection{source.find(L"int"), source.find(L"int") + 3u};
    editor->SetSelection(selection);
    const auto* focus = host.GetFocusControl();

    clipboard.text = L"keep";
    clipboard.busy = true;
    Require(editor->InvokeSemanticCodeCopy(host, document, element) == E_FAIL && clipboard.text == L"keep" && ! editor->Tick(host, 1050u),
            "clipboard refusal keeps the prior payload and leaves confirmation inactive");
    clipboard.busy = false;
    Require(editor->OnKeyDown(host, 'C', MK_CONTROL | MK_SHIFT) && clipboard.text == L"  int x = 1;\n",
            "keyboard copies the code body with indentation and without language, fences or line numbers");
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    // One picture of the editor, and whether its paint counted a mark that is still being drawn.
    const auto drawsMark = [&window, &host](WindowHostBitmapCapture& picture)
    {
        RenderEditor(window);
        const DxUi::Detail::WorkCounterScope scope;
        Require(host.DebugCaptureBitmap(picture), "capture the copied mark");
        return scope.Delta().frame.motionOffsetPaints != 0u;
    };
    WindowHostBitmapCapture partly{};
    WindowHostBitmapCapture whole{};
    Require(host.DebugHasActiveAnimationSubscription() && editor->Tick(host, 1050u) && drawsMark(partly) && editor->Tick(host, 1159u),
            "confirmation draws its check on the host clock");
    Require(! editor->Tick(host, 1160u) && ! drawsMark(whole) && partly.bgraPixels != whole.bgraPixels, "the check is whole after 160 ms");
    Require(editor->GetSelection() == selection && editor->GetText() == source && host.GetFocusControl() == focus && ! editor->CanUndo(),
            "copy leaves the source, selection, focus and undo history intact");

    // Turned in mid-draw, and from the copy on: a mark being drawn is a movement, so both reduced forms show it whole at once.
    for (const MotionMode form : {MotionMode::Reduce, MotionMode::Remove})
    {
        auto palette              = host.GetTheme();
        palette.reducedMotion     = false;
        palette.reducedMotionForm = form;
        host.SetTheme(palette);
        RenderEditor(window);
        Require(editor->InvokeSemanticCodeCopy(host, editor->GetAcknowledgedSemanticDocument(host), element) == S_OK && editor->Tick(host, 1050u),
                "full motion draws the check again");
        palette.reducedMotion = true;
        host.SetTheme(palette);
        RenderEditor(window);
        WindowHostBitmapCapture turned{};
        Require(! editor->Tick(host, 1066u) && ! drawsMark(turned), "a theme turned to reduced motion shows the whole check at the next tick");
        for (int tick = 0; tick < 8 && host.DebugHasActiveAnimationSubscription(); ++tick)
            static_cast<void>(host.DebugAnimationTickForTest(1066u));
        Require(! host.DebugHasActiveAnimationSubscription(), "nothing asks for a tick before the copy");
        Require(editor->InvokeSemanticCodeCopy(host, editor->GetAcknowledgedSemanticDocument(host), element) == S_OK, "copy under reduced motion");
        WindowHostBitmapCapture first{};
        Require(! drawsMark(first) && first.bgraPixels == turned.bgraPixels, "the first frame after the copy shows the whole check");
        Require(! host.DebugHasActiveAnimationSubscription() && ! editor->Tick(host, 1050u), "no tick is asked for the check");
    }
    const auto current = editor->GetAcknowledgedSemanticDocument(host);
    Require(editor->TrySetNativeCodeCopy(L"") == SourceResult::Success && editor->InvokeSemanticCodeCopy(host, current, element) == UIA_E_ELEMENTNOTAVAILABLE,
            "disabling the native copy retires the previous action");
}
void TestRichTextEditorCodeFenceColorsFirstTokenBudget()
{
    std::wstring code;
    for (unsigned token = 0u; token < 5000u; ++token)
        code += L"int ";
    std::vector<CodeToken> tokens;
    Require(TokenizeBuiltinCode(L"cpp", code, tokens) && tokens.size() == MaximumCodeTokens, "a 5,000-token fence keeps its first 4,096 tokens");
    Require(tokens.front().text.first == 0u && tokens.front().text.last == 3u && tokens.back().text.first == 4u * 4095u &&
                tokens.back().text.last == 4u * 4095u + 3u && tokens.back().role == CodeTokenRole::Keyword,
            "the retained tokens are the leading tokens in source order");
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    static thread_local bool keepOneToken = false;
    const auto restorePolicy              = wil::scope_exit([]() noexcept { keepOneToken = false; });
    const auto tokenize                   = +[](std::wstring_view language, std::wstring_view text, std::vector<CodeToken>& output)
    {
        if (! TokenizeBuiltinCode(language, text, output))
            return false;
        if (keepOneToken && output.size() > 1u)
            output.resize(1u);
        return true;
    };
    editor->SetCodeTokenizer(tokenize);
    window.Host().SetRoot(std::move(owned));
    editor->SetText(L"```cpp\n" + code + L"\n```\n");
    const auto prepareCodeInk = [&]
    {
        for (unsigned turn = 0u; turn < 1024u; ++turn)
        {
            RenderEditor(window);
            window.PumpMessages();
            if (! editor->DebugGetState().codeInkPreparationPending)
                break;
        }
    };
    prepareCodeInk();
    const auto debug = editor->DebugGetState();
    Require(! debug.codeInkPreparationPending && debug.codeInkRangeCount == MaximumCodeTokens,
            "the editor colors the first 4,096 tokens of an oversized fence");
    keepOneToken = true;
    editor->SetCodeTokenizer(tokenize);
    prepareCodeInk();
    const auto refreshed = editor->DebugGetState();
    Require(! refreshed.codeInkPreparationPending && refreshed.codeInkRangeCount == 1u,
            "setting the same function again recolors the fence with its updated rules");
}

void TestRichTextEditorNullBrushesSurvivePartialAndCompletePaint()
{
    using namespace DxUi;
    std::wstring seed;
    for (size_t line = 0u; line < 640u; ++line)
        seed += L"Line " + std::to_wstring(line) + L" has bold words and whitespace marks for partial and complete paint.\r\n";

    AttachedHostWindow window;
    ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
    auto root    = std::make_unique<Panel>();
    auto* editor = root->AddChild<RichTextEditor>(seed);
    editor->SetBounds(window.Host().GetClientBoundsDip());
    window.Host().SetRoot(std::move(root));
    editor->SetViewMode(ViewMode::Source);
    auto appearance                   = editor->GetAppearance();
    appearance.sourceLineNumbers      = true;
    appearance.sourceWhitespaceMarks  = true;
    appearance.colorizeMarkdownSource = true;
    editor->SetAppearance(appearance);
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady, "editor completes initial layout before partial reflow");

    // Force a reflow into a viewport-first partial publication.
    appearance.bodyFontSizeDip = 17.25f;
    appearance.codeFontSizeDip = 16.75f;
    editor->SetAppearance(appearance);
    const DxUi::Detail::WorkCounterScope partialCounters;
    for (size_t turn = 0u; turn < 64u && partialCounters.Delta().rich.viewportPublications == 0u; ++turn)
        Require(window.Host().RenderInitialFrameForShow(), "advance until partial publication appears");
    const auto partialState = editor->DebugGetState();
    Require(partialCounters.Delta().rich.viewportPublications == 1u && partialState.preparationPending && ! partialState.layoutReady,
            "partial publication is active while full layout stays pending");

    // Inject null solid brushes while painting the active partial publication.
    auto* const dc = window.Host().GetDeviceContext();
    Require(dc != nullptr, "native host keeps an active D2D device context after initial layout");
    window.Host().DebugSetForceNullSolidBrushes(true);
    DxUi::RichText::Detail::testRichLayoutDrawCalls = 0u;
    dc->BeginDraw();
    static_cast<const Control*>(editor)->Paint(window.Host());
    RequireSucceeded(dc->EndDraw(), "partial null-brush paint ends D2D draw cleanly");
    window.Host().DebugSetForceNullSolidBrushes(false);
    Require(DxUi::RichText::Detail::testRichLayoutDrawCalls == 0u, "partial null-brush paint omits layout draws without FailContract");
    Require(editor->GetText() == seed && ! editor->DebugGetState().layoutReady, "partial null-brush paint preserves source and does not corrupt layout state");

    // Verify DrawPartial executes cleanly once brushes are available again.
    dc->BeginDraw();
    static_cast<const Control*>(editor)->Paint(window.Host());
    RequireSucceeded(dc->EndDraw(), "partial paint with valid brushes succeeds cleanly");
    Require(DxUi::RichText::Detail::testRichLayoutDrawCalls > 0u, "partial paint issues layout draws once solid brushes are available");

    // Finish complete layout preparation and test rich + source modes with decorations, highlights, selection, focus & caret.
    RenderEditor(window);
    Require(editor->DebugGetState().layoutReady, "full layout finishes cleanly after partial null-brush paint");

    const std::wstring richDoc = L"# Title\n\n> Quoted block with `code` and ==marked== text.\n\n"
                                 L"```flowchart\nA[Start] --> B[End]\n```\n\nLine with   tabs\tand highlight.\n";
    for (const auto mode : {ViewMode::Source, ViewMode::Rich})
    {
        editor->SetViewMode(mode);
        editor->SetText(richDoc);
        auto modeAppearance                  = editor->GetAppearance();
        modeAppearance.sourceLineNumbers     = (mode == ViewMode::Source);
        modeAppearance.sourceWhitespaceMarks = (mode == ViewMode::Source);
        modeAppearance.markdownPresentation  = RichText::MarkdownPresentationStyle::Subtle;
        editor->SetAppearance(modeAppearance);
        const std::vector<RichTextDecoration> decorations{
            RichTextDecoration{0u, 5u, RichTextDecorationKind::Background, RichTextDecorationRole::Accent},
            RichTextDecoration{7u, 12u, RichTextDecorationKind::Foreground, RichTextDecorationRole::Warning},
            RichTextDecoration{13u, 18u, RichTextDecorationKind::Underline, RichTextDecorationRole::Error},
            RichTextDecoration{19u, 24u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Accent},
        };
        editor->SetDecorations(editor->Snapshot(), decorations);
        const std::vector<RichTextSourceHighlight> highlights{
            RichTextSourceHighlight{2u, 10u, true},
            RichTextSourceHighlight{12u, 6u, false},
        };
        editor->SetSourceHighlights(highlights);
        editor->SetSelection({2u, 14u});
        window.Host().SetFocusControl(editor, false);
        RenderEditor(window);
        Require(editor->DebugGetState().layoutReady, "complete layout ready before complete-paint null-brush check");

        WindowHostBitmapCapture baseline{};
        Require(window.Host().DebugCaptureBitmap(baseline), "baseline complete-layout capture succeeds");
        const auto genBefore = editor->DebugGetState().layoutGeneration;
        const auto advBefore = editor->DebugGetState().preparationAdvances;

        window.Host().DebugSetForceNullSolidBrushes(true);
        DxUi::RichText::Detail::testRichLayoutDrawCalls = 0u;
        WindowHostBitmapCapture nullComplete{};
        Require(window.Host().DebugCaptureBitmap(nullComplete), "complete-layout paint completes with every solid brush forced null");
        window.Host().DebugSetForceNullSolidBrushes(false);
        Require(nullComplete.widthPx > 0u && nullComplete.heightPx > 0u, "complete null-brush capture is non-empty");
        Require(DxUi::RichText::Detail::testRichLayoutDrawCalls == 0u,
                "missing required solid brushes omit RichText layout draws instead of passing nulls or failing contract");
        Require(editor->DebugGetState().layoutGeneration == genBefore && editor->DebugGetState().preparationAdvances == advBefore,
                "complete-layout null-brush paint keeps layout accounting intact");

        window.Host().DebugSimulateDeviceLoss();
        RenderEditor(window);
        WindowHostBitmapCapture recovered{};
        Require(window.Host().DebugCaptureBitmap(recovered), "editor renders cleanly after device resource recreation");
        Require(recovered.widthPx == baseline.widthPx && recovered.heightPx == baseline.heightPx && recovered.bgraPixels == baseline.bgraPixels,
                "recreated resources produce pixel-identical output to baseline");
    }
}

void TestRichTextEditorViewportStabilityOnBoundsAndTallClick()
{
    std::wstring doc = L"# Top Heading\n\n";
    for (int i = 0; i < 40; ++i)
        doc += L"Leading context paragraph number " + std::to_wstring(i) + L" with enough prose to wrap cleanly.\n\n";
    doc += L"## Tall Diagram Section\n\n"
           L"```mermaid\nflowchart TD\n"
           L"A[Step 1] --> B[Step 2]\nB --> C[Step 3]\nC --> D[Step 4]\n"
           L"D --> E[Step 5]\nE --> F[Step 6]\nF --> G[Step 7]\nG --> H[Step 8]\n"
           L"```\n\n";
    for (int i = 0; i < 20; ++i)
        doc += L"Trailing context paragraph number " + std::to_wstring(i) + L" after the diagram.\n\n";

    // 1. Height-only resize preserves scrollDip with off-screen caret in both Rich and Source views.
    for (const auto mode : {ViewMode::Source, ViewMode::Rich})
    {
        AttachedHostWindow window;
        auto owned   = std::make_unique<RichTextEditor>(doc);
        auto* editor = owned.get();
        editor->SetViewMode(mode);
        if (mode == ViewMode::Rich)
        {
            editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
            editor->SetMarkdownRenderingEnabled(true);
            auto appearance                 = editor->GetAppearance();
            appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
            editor->SetAppearance(appearance);
        }
        window.Host().SetRoot(std::move(owned));
        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 720, 420, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "set initial host size");
        window.PumpMessages();
        RenderEditor(window);
        editor->SetSelection({0u, 0u});
        RenderEditor(window);
        Require(editor->SetScrollOffsetDip(420.0f), "scroll past caret");
        RenderEditor(window);
        const float scrollBefore = editor->DebugGetState().scrollOffsetDip;
        Require(scrollBefore > 200.0f, "editor scrolled far below caret");

        // Height-only change (same width) must not jump back to caret 0.
        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 720, 320, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "shrink host height only");
        window.PumpMessages();
        RenderEditor(window);
        const float scrollAfterShrink = editor->DebugGetState().scrollOffsetDip;
        Require(std::abs(scrollAfterShrink - scrollBefore) < 2.0f, "height-only bounds change preserves scroll offset instead of jumping to caret");
        Require(editor->GetSelection().caret == 0u, "caret remains at offset 0");
    }

    // 2. Width-changing resize in Rich/Compose mode preserves the visible reading anchor.
    {
        AttachedHostWindow window;
        auto owned   = std::make_unique<RichTextEditor>(doc);
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        auto appearance                 = editor->GetAppearance();
        appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
        editor->SetAppearance(appearance);
        window.Host().SetRoot(std::move(owned));
        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 820, 420, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "set initial wide host size");
        window.PumpMessages();
        RenderEditor(window);
        editor->SetSelection({0u, 0u});
        const auto target = doc.find(L"## Tall Diagram Section");
        Require(target != std::wstring::npos, "find section anchor");
        Require(editor->ScrollSourceRangeIntoView(window.Host(), target, target + 8u, true), "scroll to section with caret at 0");
        RenderEditor(window);
        const auto beforeVisible = editor->GetVisibleSourceRange(window.Host());
        Require(beforeVisible && beforeVisible->first > 200u, "visible range is well below caret 0 before reflow");

        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 620, 420, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "narrow host width");
        window.PumpMessages();
        RenderEditor(window);
        const auto afterVisible = editor->GetVisibleSourceRange(window.Host());
        Require(afterVisible && afterVisible->first > 200u && editor->DebugGetState().scrollOffsetDip > 200.0f,
                "width-changing reflow in Rich mode preserves visible reading anchor instead of jumping to caret 0");
    }

    // 3. Clicking a tall Mermaid diagram already partially visible in viewport does not yank scroll.
    {
        AttachedHostWindow window;
        auto owned   = std::make_unique<RichTextEditor>(doc);
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        auto appearance                 = editor->GetAppearance();
        appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
        editor->SetAppearance(appearance);
        window.Host().SetRoot(std::move(owned));
        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 720, 320, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "set short host for tall diagram");
        window.PumpMessages();
        RenderEditor(window);
        editor->SetSelection({0u, 0u});
        RenderEditor(window);
        const auto semantic = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(semantic != nullptr, "semantic document acknowledged");
        const auto diagramIt = std::ranges::find(semantic->Elements(), SemanticRole::Diagram, &SemanticElement::role);
        Require(diagramIt != semantic->Elements().end(), "diagram element present");
        const auto diagramIdx = static_cast<size_t>(diagramIt - semantic->Elements().begin());
        Require(editor->ScrollSourceRangeIntoView(window.Host(), diagramIt->source.first, diagramIt->source.first, true), "scroll diagram to viewport");
        RenderEditor(window);
        const float scrollAtDiagram = editor->DebugGetState().scrollOffsetDip;
        // Nudge slightly down so the diagram top is above viewport top while still partially visible.
        Require(editor->SetScrollOffsetDip(scrollAtDiagram + 36.0f), "offset slightly into tall diagram");
        RenderEditor(window);
        const float clickScrollBefore = editor->DebugGetState().scrollOffsetDip;
        const auto bounds             = editor->GetSemanticElementBounds(window.Host(), diagramIdx, true);
        Require(bounds.has_value(), "partially visible diagram has bounds");
        const D2D1_POINT_2F clickPt{(bounds->left + bounds->right) * 0.5f, (bounds->top + bounds->bottom) * 0.5f};
        Require(editor->OnMouseDown(window.Host(), clickPt, false, 0u), "click tall diagram");
        editor->OnMouseUp(window.Host(), clickPt, false, 0u);
        RenderEditor(window);
        const float clickScrollAfter = editor->DebugGetState().scrollOffsetDip;
        Require(std::abs(clickScrollAfter - clickScrollBefore) < 2.0f, "clicking a visible tall diagram does not jump the viewport");
    }

    // 4. Toggling a read-only AlwaysInteractive task checkbox does not jump to an off-screen caret.
    {
        std::wstring taskDoc = L"# Tasks\n\n";
        for (int i = 0; i < 40; ++i)
            taskDoc += L"Filler paragraph " + std::to_wstring(i) + L" above the checklist.\n\n";
        const auto taskOffset = taskDoc.size();
        taskDoc += L"- [ ] Toggle me without jumping\n\n";
        for (int i = 0; i < 20; ++i)
            taskDoc += L"Filler paragraph " + std::to_wstring(i) + L" below the checklist.\n\n";

        AttachedHostWindow window;
        auto owned   = std::make_unique<RichTextEditor>(taskDoc);
        auto* editor = owned.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetReadOnly(true);
        editor->SetTaskTogglePolicy(RichTextTaskTogglePolicy::AlwaysInteractive);
        window.Host().SetRoot(std::move(owned));
        Require(SetWindowPos(window.Hwnd(), nullptr, 0, 0, 720, 320, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "set task host size");
        window.PumpMessages();
        RenderEditor(window);
        editor->SetSelection({0u, 0u});
        Require(editor->ScrollSourceRangeIntoView(window.Host(), taskOffset, taskOffset + 10u, true), "scroll to task item");
        RenderEditor(window);
        const float scrollBefore = editor->DebugGetState().scrollOffsetDip;
        const auto semantic      = editor->GetAcknowledgedSemanticDocument(window.Host());
        Require(semantic != nullptr, "task semantic document acknowledged");
        const auto taskIt = std::ranges::find(semantic->Elements(), SemanticRole::Task, &SemanticElement::role);
        Require(taskIt != semantic->Elements().end(), "task element present");
        const auto taskBounds = editor->GetSemanticElementBounds(window.Host(), static_cast<size_t>(taskIt - semantic->Elements().begin()), true);
        Require(taskBounds.has_value(), "task checkbox visible");
        const D2D1_POINT_2F taskPt{(taskBounds->left + taskBounds->right) * 0.5f, (taskBounds->top + taskBounds->bottom) * 0.5f};
        Require(editor->OnMouseDown(window.Host(), taskPt, false, 0u), "press task checkbox");
        editor->OnMouseUp(window.Host(), taskPt, false, 0u);
        RenderEditor(window);
        Require(editor->GetText().find(L"- [x] Toggle me") != std::wstring::npos, "read-only AlwaysInteractive task toggled");
        Require(std::abs(editor->DebugGetState().scrollOffsetDip - scrollBefore) < 2.0f, "task toggle preserves scroll with off-screen caret");
    }
}
} // namespace

void RunRichTextEditorTests()
{
    ScopedNonActivatingTestWindows nonActivating;
    DXUI_RUN_TEST(TestRichTextEditorEndKeepsCaretAtSoftWrapEnd);
    DXUI_RUN_TEST(TestRichTextEditorGraphicalParagraphKeys);
    DXUI_RUN_TEST(TestRichTextEditorModifiedVisualErase);
    DXUI_RUN_TEST(TestRichTextEditorNativeCodeCopy);
    DXUI_RUN_TEST(TestRichTextEditorSpellingSquiggleIsContinuousAcrossThemes);
    DXUI_RUN_TEST(TestRichTextEditorCodeFenceColorsFirstTokenBudget);
    DXUI_RUN_TEST(TestRichTextEditorNullBrushesSurvivePartialAndCompletePaint);
    DXUI_RUN_TEST(TestRichTextEditorTransactionsAndValidation);
    DXUI_RUN_TEST(TestRichTextEditorDocumentExchangeRetainsIndependentHistory);
    DXUI_RUN_TEST(TestRichTextEditorBlockInsertWrapsExactSelection);
    DXUI_RUN_TEST(TestRichTextEditorBlockInsertDeclinesAtomically);
    DXUI_RUN_TEST(TestRichTextEditorUnicodeCharacterTransactions);
    DXUI_RUN_TEST(TestRichTextEditorEnterPreservesDocumentLineEndings);
    DXUI_RUN_TEST(TestRichTextEditorFormattingAndModePreserveSource);
    DXUI_RUN_TEST(TestRichTextEditorCallbackRetirementAndFailure);
    DXUI_RUN_TEST(TestRichTextEditorSelectionPublicationAndRetirement);
    DXUI_RUN_TEST(TestRichTextEditorCommittedTextThenSelectionCallbacks);
    DXUI_RUN_TEST(TestRichTextEditorSelectionGestureAndTextServicePublication);
    DXUI_RUN_TEST(TestRichTextEditorNativeHostAndLayoutReuse);
    DXUI_RUN_TEST(TestRichTextEditorMarkdownPresentationAppearance);
    DXUI_RUN_TEST(TestRichTextEditorPreparedSourceInkPreservesGeometryAndSelection);
    DXUI_RUN_TEST(TestRichTextEditorDocumentFocusChromeDoesNotRetireTextGeometry);
    DXUI_RUN_TEST(TestRichTextEditorNativeUnicodeRoutingAndNavigation);
    DXUI_RUN_TEST(TestRichTextEditorClipboardAtomicityAndSourceContract);
    DXUI_RUN_TEST(TestRichTextEditorPointerGestureExclusion);
    DXUI_RUN_TEST(TestRichTextEditorFocusPreservesReadingPosition);
    DXUI_RUN_TEST(TestRichTextEditorScrollAndHostClock);
    DXUI_RUN_TEST(TestRichTextEditorSelectionDrawWork);
    DXUI_RUN_TEST(TestRichTextEditorCatalogAndRebinding);
    // Repeated timing is an explicit diagnostic. Ordinary native behavior is
    // independently covered below; Debug/ASan need not repeat five timing trials.
    if (GetDxUiTestFilter().active)
        DXUI_RUN_TEST(TestRichTextEditorRetainedPreparationFixedTrials);
    DXUI_RUN_TEST(TestRichTextEditorNativeChunkReuseAndRetirement);
    DXUI_RUN_TEST(TestRichTextEditorNativeCompatibilityWorkIsReported);
    DXUI_RUN_TEST(TestRichTextEditorNativeCooperativePreparation);
    DXUI_RUN_TEST(TestRichTextEditorWindowHostBorrowedScheduler);
    DXUI_RUN_TEST(TestRichTextEditorNativeViewportFirstWindowRefusesStaleGeometry);
    DXUI_RUN_TEST(TestRichTextEditorNativeMessageSchedulingAndFailure);
    DXUI_RUN_TEST(TestRichTextEditorNativeDenseSourceAndSplitScheduling);
    DXUI_RUN_TEST(TestRichTextEditorNativeHostVisibilityAndZeroHeight);
    DXUI_RUN_TEST(TestRichTextEditorNativePreparationCanReplaceRoot);
    DXUI_RUN_TEST(TestRichTextEditorNativeLosslessMarkdownPreparation);
    DXUI_RUN_TEST(TestRichTextEditorNativeBlockGrammarAndIdentity);
    DXUI_RUN_TEST(TestRichTextEditorNativeInlineGrammarAndReferenceEdits);
    DXUI_RUN_TEST(TestRichTextEditorNativeFrontMatterFencesAndSourceEdits);
    DXUI_RUN_TEST(TestRichTextEditorNativeFlowchartRenderingAndFallbacks);
    DXUI_RUN_TEST(TestRichTextEditorNativeDiagramViewCapacityRecovery);
    DXUI_RUN_TEST(TestRichTextEditorNativeDiagramSelectionRaster);
    DXUI_RUN_TEST(TestRichTextEditorDiagramStructureUsesContentInk);
    DXUI_RUN_TEST(TestRichTextEditorDiagramExportRespectsHighContrast);
    DXUI_RUN_TEST(TestRichTextEditorNativeFootnoteBlockSourceEdits);
    DXUI_RUN_TEST(TestRichTextEditorNativeFootnoteResolutionAndSourceEdits);
    DXUI_RUN_TEST(TestRichTextEditorNativeParserCapacitySourceFallback);
    DXUI_RUN_TEST(TestRichTextEditorNativeRetainedObjectSourceEditing);
    DXUI_RUN_TEST(TestRichTextEditorNativeImagePathPaste);
    DXUI_RUN_TEST(TestRichTextEditorNativeRectangularTablePaste);
    DXUI_RUN_TEST(TestRichTextEditorGraphicalTableRange);
    DXUI_RUN_TEST(TestRichTextEditorNativeFileReferencePaste);
    DXUI_RUN_TEST(TestRichTextNativeImageDecoder);
    DXUI_RUN_TEST(TestRichTextEditorNativeImageResources);
    DXUI_RUN_TEST(TestRichTextEditorRemoteImagePolicy);
    DXUI_RUN_TEST(TestRichTextEditorNetworkFileImagePolicy);
    DXUI_RUN_TEST(TestRichTextEditorNativeImagePixels);
    DXUI_RUN_TEST(TestRichTextEditorViewportStabilityOnBoundsAndTallClick);
}
