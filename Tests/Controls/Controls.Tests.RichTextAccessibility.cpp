#include "Controls.Tests.RichTextAccessibility.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.MarkdownSyntaxAccess.h"
#include "Controls/DxUi.RichSemanticGeometry.h"
#include "Embedded.Tests.EmbeddedUiaBridge.h"
#include "GraphicsFixture.h"
#include "Support.Tests.DiagramFitSamples.h"
#include "Support.Tests.FailureHost.h"
#include "Support.Tests.RichImageResources.h"
#include "Support.Tests.UiaTestClient.h"
#include <cmath>
#include <limits>
#include <thread>

namespace
{
using namespace DxUi;
constexpr std::wstring_view EditorId = L"rich.source";
// The parse whose storage a publication reads: two publications share their parse exactly when it is the same.
const void* ParsedStorage(const RichText::MarkdownSyntax& syntax) noexcept
{
    return RichText::Detail::MarkdownSyntaxAccess::ParsedStorage(syntax);
}
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RichAccessibilityEditor final : public RichTextEditor
{
public:
    using RichTextEditor::ExportTextInputState;
    using RichTextEditor::GetTextInputRangeRects;
    using RichTextEditor::GetTextInputViewportRect;
    using RichTextEditor::HitTestTextInputPoint;
    using RichTextEditor::ImportTextInputState;
    using RichTextEditor::RichTextEditor;
    // Exercise the same protected binding boundary used by retained owners,
    // without moving the desktop or replacing the source/CPU semantic graph.
    void RebindForTest(ControlHost* host) noexcept
    {
        PropagateHost(host);
    }
};
#pragma warning(pop)

// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626)
struct RichAccessibilityFixture
{
    explicit RichAccessibilityFixture(
        bool embedded, bool markdownAnalysis = false, bool semanticRendering = false, UINT inputWidth = 480u, bool inScrollPanel = false)
        : embedded(embedded),
          viewportWidth(inputWidth)
    {
        if (embedded)
        {
            RequireSucceeded(gpu.Create(), "rich UIA borrowed WARP device");
            std::shared_ptr<GraphicsDevice> graphics;
            RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "rich UIA shared graphics");
            RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach rich UIA embedded view");
            controls = &view.Controls();
        }
        else
        {
            window = std::make_unique<AttachedHostWindow>();
            if (viewportWidth > 480)
                Require(SetWindowPos(window->Hwnd(), nullptr, 0, 0, static_cast<int>(viewportWidth), 240, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) != FALSE,
                        "size offscreen rich accessibility fixture without activation");
            controls = &window->Host();
        }
        std::unique_ptr<Control> root;
        if (inScrollPanel)
        {
            // W5.3: the editor lower inside a ScrollPanel (the root) whose content is taller than its viewport.
            auto panel  = std::make_unique<ScrollPanel>();
            scrollPanel = panel.get();
            panel->SetContentHeight(700.0f);
            editor = panel->AddChild<RichAccessibilityEditor>(L"**alpha**\r\nbeta");
            editor->SetBounds(D2D1::RectF(0.0f, 60.0f, 440.0f, 360.0f));
            root = std::move(panel);
        }
        else
        {
            auto own = std::make_unique<RichAccessibilityEditor>(L"**alpha**\r\nbeta");
            editor   = own.get();
            root     = std::move(own);
        }
        if (markdownAnalysis || semanticRendering)
            editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::CommonMark0312);
        if (semanticRendering)
            editor->SetMarkdownRenderingEnabled(true);
        editor->SetAccessibleName(L"Markdown editor");
        editor->SetAccessibleAutomationId(std::wstring(EditorId));
        controls->SetRoot(std::move(root));
        if (embedded)
        {
            RequireSucceeded(PrepareEmbeddedContentForTests(view, viewportWidth, 240), "prepare rich UIA view");
            bridge = std::make_unique<EmbeddedUiaTest::Bridge>(view, viewportWidth, 240);
            RequireSucceeded(bridge->Attach(false, 0x524943480001ull), "attach rich application accessibility bridge");
            RequireSucceeded(view.GetAccessibilityProvider(provider.put()), "embedded rich root provider");
        }
        else
        {
            Require(PrepareNativeContentForTests(*controls), "prepare native rich UIA pixels");
            provider.attach(CreateWindowHostAccessibilityProvider(window->Hwnd()));
        }
        controls->SetFocusControl(editor, false);
        Publish();
    }
    ~RichAccessibilityFixture()
    {
        provider.reset();
        bridge.reset();
        view.Detach();
    }
    void Publish()
    {
        if (embedded)
        {
            RequireSucceeded(PrepareEmbeddedContentForTests(view, viewportWidth, 240), "prepare rich source publication");
            RequireSucceeded(bridge->Update(), "publish rich embedded semantics");
        }
        else
        {
            Require(PrepareNativeContentForTests(*controls), "prepare native rich source publication");
            controls->RefreshAccessibilitySnapshot();
        }
        Pump();
    }
    void PrepareAfterScroll()
    {
        // The provider owns scroll-induced snapshot publication. A caller may
        // prepare content but must not repair the provider with an explicit
        // RefreshAccessibilitySnapshot or application bridge Update.
        if (embedded)
            RequireSucceeded(PrepareEmbeddedContentForTests(view, viewportWidth, 240), "prepare scrolled rich source content only");
        else
            Require(PrepareNativeContentForTests(*controls), "prepare scrolled native rich source content only");
        Pump();
    }
    void Pump() const
    {
        if (window)
            window->PumpMessages();
        else
            bridge->Pump();
    }
    void PublishVisuals()
    {
        // Only pixel/AST assertions drain optional work. UIA text and geometry
        // tests deliberately retain Publish's earlier content-ready boundary.
        for (unsigned turn = 0u; turn < 1024u; ++turn)
        {
            Publish();
            const auto state = editor->DebugGetState();
            if (! state.markdownPreparationPending && ! state.sourceInkPreparationPending && ! state.codeInkPreparationPending &&
                ! state.sourceGuidesPreparationPending)
                return;
        }
        Require(false, "bounded rich UIA fixture visual publication finishes");
    }
    HWND Hwnd() const
    {
        return window ? window->Hwnd() : bridge->Hwnd();
    }
    wil::com_ptr_nothrow<IRawElementProviderSimple> Simple()
    {
        // Semantic point hit-testing returns the innermost fragment. Acquire
        // the document by its application identity instead of guessing a pixel
        // which happens to avoid a heading/link/table cell.
        if (editor->IsMarkdownRenderingEnabled())
        {
            wil::com_ptr_nothrow<IRawElementProviderSimple> root;
            RequireSucceeded(provider.query_to(root.put()), "semantic root simple provider");
            wil::unique_variant id;
            RequireSucceeded(root->GetPropertyValue(UIA_AutomationIdPropertyId, &id), "semantic root identity");
            if (id.vt == VT_BSTR && std::wstring_view(id.bstrVal, SysStringLen(id.bstrVal)) == EditorId)
                return root;
            wil::com_ptr_nothrow<IRawElementProviderFragment> child;
            wil::com_ptr_nothrow<IRawElementProviderFragment> rootFragment;
            RequireSucceeded(provider.query_to(rootFragment.put()), "application root fragment");
            RequireSucceeded(rootFragment->Navigate(NavigateDirection_FirstChild, child.put()), "application document child");
            Require(child != nullptr, "embedded document is reachable before its semantic parts");
            root.reset();
            RequireSucceeded(child.query_to(root.put()), "document simple provider");
            return root;
        }
        wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
        if (window)
            fragment = GetProviderAtDipPoint(window->Hwnd(), *controls, *provider.get(), 30, 20, "native rich point provider");
        else
            RequireSucceeded(provider->ElementProviderFromPoint(-31970, -31980, fragment.put()), "embedded rich point provider");
        Require(fragment != nullptr, "rich editor is reachable from its root");
        wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
        RequireSucceeded(fragment.query_to(simple.put()), "rich simple provider");
        return simple;
    }
    bool embedded;
    UINT viewportWidth;
    GraphicsFixture gpu;
    EmbeddedHost view;
    std::unique_ptr<AttachedHostWindow> window;
    std::unique_ptr<EmbeddedUiaTest::Bridge> bridge;
    ControlHost* controls           = nullptr;
    RichAccessibilityEditor* editor = nullptr;
    ScrollPanel* scrollPanel        = nullptr;
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> provider;
};
#pragma warning(pop)

void SourceAndRanges(bool embedded, bool markdownAnalysis = false)
{
    RichAccessibilityFixture fixture(embedded, markdownAnalysis);
    auto simple = fixture.Simple();
    Require(ReadProviderLongProperty(*simple.get(), UIA_ControlTypePropertyId, "rich UIA role") == UIA_DocumentControlTypeId,
            "rich editor has Document semantics");
    fixture.editor->SetAccessibilityRole(AccessibilityRole::Status);
    fixture.Publish();
    Require(ReadProviderLongProperty(*simple.get(), UIA_ControlTypePropertyId, "explicit rich UIA role") == UIA_StatusBarControlTypeId,
            "rich editor preserves the base control's explicit accessibility role override");
    fixture.editor->SetAccessibilityRole(AccessibilityRole::Default);
    fixture.Publish();
    wil::com_ptr_nothrow<ITextProvider> text;
    wil::com_ptr_nothrow<ITextProvider2> text2;
    wil::com_ptr_nothrow<ITextEditProvider> edits;
    RequireSucceeded(simple.query_to(text.put()), "rich TextPattern");
    RequireSucceeded(simple.query_to(text2.put()), "rich TextPattern2");
    RequireSucceeded(simple.query_to(edits.put()), "rich TextEditPattern");
    wil::com_ptr_nothrow<IUnknown> value;
    RequireSucceeded(simple->GetPatternProvider(UIA_ValuePatternId, value.put()), "query rich multiline Value availability");
    Require(! value, "multiline document edits use TextPattern rather than a duplicate Value");
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(text->get_DocumentRange(document.put()), "rich source document range");
    Require(ReadTextRangeText(*document.get(), -1, "read exact source") == fixture.editor->GetText(), "UIA text preserves markers and CRLF");
    if (embedded)
    {
        EmbeddedTextInputSnapshot snapshot;
        Require(fixture.view.ReadTextInput(snapshot) == S_OK, "read rich composition source identity");
        auto preview = snapshot.state;
        preview.text.insert(4, L"\u4eee");
        preview.caretIndex = 5;
        preview.selectionAnchorIndex.reset();
        preview.compositionStartIndex      = 4;
        preview.compositionEndIndex        = 5;
        preview.conversionTargetStartIndex = 4;
        preview.conversionTargetEndIndex   = 5;
        Require(fixture.view.ApplyTextInput(snapshot.revision, preview, EmbeddedTextInputAction::Preview) == S_OK, "preview rich UIA composition");
        fixture.Publish();
        wil::com_ptr_nothrow<ITextRangeProvider> composition, conversion;
        RequireSucceeded(edits->GetActiveComposition(composition.put()), "rich TextEdit active composition");
        RequireSucceeded(edits->GetConversionTarget(conversion.put()), "rich TextEdit conversion target");
        Require(composition && conversion && ReadTextRangeText(*composition.get(), -1, "composition source") == L"\u4eee" &&
                    ReadTextRangeText(*conversion.get(), -1, "conversion source") == L"\u4eee",
                "TextEdit ranges use exact source ACPs through the rich projection");
        Require(fixture.view.ReadTextInput(snapshot) == S_OK, "read composition cancellation revision");
        Require(fixture.view.ApplyTextInput(snapshot.revision, {}, EmbeddedTextInputAction::Cancel) == S_OK, "cancel rich UIA composition");
        fixture.Publish();
        RequireSucceeded(edits->GetActiveComposition(composition.put()), "read retired composition range");
        Require(! composition, "cancelled composition leaves no active TextEdit range");
    }
    wil::com_ptr_nothrow<ITextRangeProvider> hidden;
    RequireSucceeded(document->Clone(hidden.put()), "clone source range");
    RequireSucceeded(hidden->MoveEndpointByRange(TextPatternRangeEndpoint_End, document.get(), TextPatternRangeEndpoint_Start), "collapse cloned range");
    int moved = 0;
    RequireSucceeded(hidden->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, 2, &moved), "select hidden opening marker");
    Require(ReadTextRangeText(*hidden.get(), -1, "hidden source") == L"**", "hidden source remains accessible");
    SAFEARRAY* bounds = nullptr;
    RequireSucceeded(hidden->GetBoundingRectangles(&bounds), "hidden marker geometry");
    Require(bounds && bounds->rgsabound[0].cElements == 0, "hidden marker range has no invented pixel rectangle");
    SafeArrayDestroy(bounds);
    fixture.editor->SetViewMode(RichText::ViewMode::Source);
    fixture.Publish();
    bounds = nullptr;
    RequireSucceeded(hidden->GetBoundingRectangles(&bounds), "visible marker geometry");
    Require(bounds && bounds->rgsabound[0].cElements >= 4, "source mode exposes marker rectangles");
    SafeArrayDestroy(bounds);
    RequireSucceeded(hidden->Select(), "UIA selects exact source range");
    Require(fixture.editor->GetSelection() == RichText::Selection{0, 2}, "UIA selection uses source ACPs");
    fixture.editor->SetSelection({8, 2});
    fixture.Publish();
    BOOL active = FALSE;
    wil::com_ptr_nothrow<ITextRangeProvider> caret;
    RequireSucceeded(text2->GetCaretRange(&active, caret.put()), "backward selection caret range");
    if (embedded)
    {
        Require(! active, "embedded caret follows the application's inactive keyboard-focus acknowledgement");
        RequireSucceeded(fixture.bridge->Update(true), "application acknowledges embedded keyboard focus without taking desktop focus");
        RequireSucceeded(text2->GetCaretRange(&active, caret.put()), "acknowledged embedded caret range");
    }
    Require(active && ReadTextRangeText(*caret.get(), -1, "caret text").empty(), "active caret is degenerate");
    RequireSucceeded(caret->CompareEndpoints(TextPatternRangeEndpoint_Start, hidden.get(), TextPatternRangeEndpoint_End, &moved), "compare source caret");
    Require(moved == 0, "backward selection caret follows caret rather than sorted selection end");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    VARIANT attribute{};
    RequireSucceeded(document->GetAttributeValue(UIA_IsReadOnlyAttributeId, &attribute), "read rich read-only text attribute");
    Require(attribute.vt == VT_BOOL && attribute.boolVal, "read-only text state follows the control");
    VariantClear(&attribute);
    RequireSucceeded(hidden->Select(), "read-only document still permits selection");
    fixture.editor->SetEnabled(false);
    fixture.Publish();
    Require(hidden->Select() == UIA_E_ELEMENTNOTENABLED, "disabled editor rejects UIA selection action");
    fixture.editor->SetEnabled(true);
    fixture.editor->SetReadOnly(false);
    fixture.editor->SetText(L"\U0001f600\r\nx");
    fixture.Publish();
    Require(ReadTextRangeText(*document.get(), -1, "retained source range after replacement") == fixture.editor->GetText(),
            "retained source range reads current published text with bounded offsets");
    Require(ReadTextRangeText(*document.get(), 1, "bounded supplementary text").empty(), "bounded UIA text never splits a supplementary scalar");
    Require(ReadTextRangeText(*hidden.get(), -1, "retained two-unit source range") == L"\U0001f600",
            "retained range source and projected geometry share the current revision");
    Require(hidden->MoveEndpointByRange(TextPatternRangeEndpoint_Start, nullptr, TextPatternRangeEndpoint_End) == E_INVALIDARG,
            "endpoint movement rejects an unrelated/missing range");
    std::wstring lines;
    for (int index = 0; index < 80; ++index)
        lines += L"a long wrapped line alpha beta gamma delta epsilon\r\n";
    fixture.editor->SetText(lines);
    fixture.Publish();
    SAFEARRAY* visible = nullptr;
    RequireSucceeded(text->GetVisibleRanges(&visible), "visible source ranges");
    Require(visible && visible->rgsabound[0].cElements == 1, "one contiguous set of visible wrapped lines");
    LONG zero = 0;
    wil::com_ptr_nothrow<IUnknown> unknown;
    RequireSucceeded(SafeArrayGetElement(visible, &zero, unknown.put_void()), "read visible source range");
    SafeArrayDestroy(visible);
    wil::com_ptr_nothrow<ITextRangeProvider> visibleRange;
    RequireSucceeded(unknown.query_to(visibleRange.put()), "visible source range interface");
    const auto visibleText = ReadTextRangeText(*visibleRange.get(), -1, "visible source text");
    Require(! visibleText.empty() && visibleText.size() < lines.size(), "GetVisibleRanges excludes scrolled-off document lines");
    fixture.controls->SetRoot(std::make_unique<Label>(L"successor"));
    fixture.Publish();
    BSTR retired = nullptr;
    Require(document->GetText(-1, &retired) == UIA_E_ELEMENTNOTAVAILABLE && ! retired, "retained range disconnects after source owner replacement");
    Require(text2->GetCaretRange(&active, caret.put()) == UIA_E_ELEMENTNOTAVAILABLE, "retained caret provider never binds to successor");
}

UiaTest::ElementId FindEditor(UiaTest::Client& client, UiaTest::ElementId element, size_t depth = 0)
{
    Require(depth < 5, "rich UIA client tree walk is bounded");
    if (client.Describe(element).automationId == EditorId)
        return element;
    for (const auto child : client.Children(element))
        if (const auto found = FindEditor(client, child, depth + 1))
            return found;
    return 0;
}

void ClientNavigationAndEvents(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    UiaTest::Client client(fixture.Hwnd(), {.automationEvents = {UIA_Text_TextChangedEventId, UIA_Text_TextSelectionChangedEventId}}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0 && client.Describe(editor).controlType == UIA_DocumentControlTypeId, "real client reaches rich Document through application parents");
    const auto enclosing = client.TextEnclosingElement(editor);
    Require(enclosing && client.Same(editor, *enclosing), "client document range encloses the same reachable editor");
    const auto mark = client.Mark();
    fixture.editor->SetSelection({2, 7});
    Require(fixture.editor->ReplaceSelection(L"bravo"), "commit rich edit while UIA client listens");
    fixture.Publish();
    Require(client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                             [&]
    {
        const auto events = client.DistinctSince(mark);
        return std::ranges::any_of(events, [](const auto& event) { return event.id == UIA_Text_TextChangedEventId && event.automationId == EditorId; });
    }),
            "client hears committed source TextChanged on the reachable editor");
    const auto source = client.DocumentText(editor);
    Require(source == fixture.editor->GetText(), "real client reads the committed Unicode Markdown source");
    Require(client.TextCaretPosition(editor) == fixture.editor->GetSelection().caret,
            "real TextPattern2 client reads the mapped source caret through endpoint movement");
    const auto selectionChanged = [&](uint64_t since)
    {
        return client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                [&]
        {
            const auto events = client.DistinctSince(since);
            return std::ranges::any_of(events,
                                       [](const auto& event) { return event.id == UIA_Text_TextSelectionChangedEventId && event.automationId == EditorId; });
        });
    };
    auto selectionMark = client.Mark();
    RequireSucceeded(client.ExecuteTextRangeCommand(editor, L"beta", UiaTest::TextRangeCommand::AddToSelection), "client adds a source selection");
    fixture.Publish();
    Require(selectionChanged(selectionMark) && client.TextSelectionText(editor) == L"beta", "client reads added selection and hears its event");
    selectionMark = client.Mark();
    RequireSucceeded(client.ExecuteTextRangeCommand(editor, L"beta", UiaTest::TextRangeCommand::RemoveFromSelection), "client removes source selection");
    fixture.Publish();
    Require(selectionChanged(selectionMark) && client.TextSelectionText(editor).empty(), "client reads removed selection and hears its event");
    RequireSucceeded(client.ExecuteTextRangeCommand(editor, L"beta", UiaTest::TextRangeCommand::ScrollToTop), "client scrolls source range through transport");
    fixture.Publish();
    Require(client.DocumentText(editor) == source, "client scrolling preserves source text");
}

wil::com_ptr_nothrow<ITextProvider> TextProvider(RichAccessibilityFixture& fixture)
{
    wil::com_ptr_nothrow<ITextProvider> text;
    RequireSucceeded(fixture.Simple().query_to(text.put()), "rich command text provider");
    return text;
}
wil::com_ptr_nothrow<ITextRangeProvider> AsciiRange(ITextProvider& text, size_t first, size_t last)
{
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text.get_DocumentRange(range.put()), "command document range");
    RequireSucceeded(range->MoveEndpointByRange(TextPatternRangeEndpoint_End, range.get(), TextPatternRangeEndpoint_Start), "collapse command range");
    int moved = 0;
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, static_cast<int>(last), &moved), "command range end");
    Require(moved == static_cast<int>(last), "ASCII range end moved exactly");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, static_cast<int>(first), &moved), "command range start");
    Require(moved == static_cast<int>(first), "ASCII range start moved exactly");
    return range;
}
wil::com_ptr_nothrow<ITextRangeProvider> FindRange(ITextRangeProvider& document, std::wstring_view needle, bool backward = false, bool ignoreCase = false)
{
    wil::unique_bstr value(SysAllocStringLen(needle.data(), static_cast<UINT>(needle.size())));
    wil::com_ptr_nothrow<ITextRangeProvider> found;
    RequireSucceeded(document.FindText(value.get(), backward, ignoreCase, found.put()), "find source range");
    return found;
}
size_t RectangleValues(ITextRangeProvider& range)
{
    SAFEARRAY* rectangles = nullptr;
    RequireSucceeded(range.GetBoundingRectangles(&rectangles), "range rectangle array");
    Require(rectangles != nullptr, "rectangle array is present even when empty");
    const size_t count = rectangles->rgsabound[0].cElements;
    SafeArrayDestroy(rectangles);
    return count;
}

void SelectionCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    fixture.editor->SetText(L"0123456789ABCDEFG");
    fixture.editor->ReplaceSelection(L"x");
    Require(fixture.editor->Undo() && fixture.editor->CanRedo(), "selection fixture retains redo history");
    fixture.Publish();
    auto text = TextProvider(fixture);
    SupportedTextSelection supported{};
    RequireSucceeded(text->get_SupportedTextSelection(&supported), "single-selection capability");
    Require(supported == SupportedTextSelection_Single, "range commands do not claim disjoint selection support");
    auto left   = AsciiRange(*text.get(), 2, 4);
    auto right  = AsciiRange(*text.get(), 6, 8);
    auto middle = AsciiRange(*text.get(), 4, 6);
    auto whole  = AsciiRange(*text.get(), 0, 12);
    auto caret  = AsciiRange(*text.get(), 10, 10);
    int changes = 0;
    fixture.editor->SetOnTextChanged([&] { ++changes; });
    const auto revision = fixture.editor->Revision();
    fixture.editor->SetSelection({6, 4});
    fixture.Publish();
    RequireSucceeded(left->AddToSelection(), "add touching prefix to backward selection");
    Require(fixture.editor->GetSelection() == RichText::Selection{6, 2}, "prefix union preserves backward caret");
    fixture.Publish();
    RequireSucceeded(right->AddToSelection(), "add touching suffix");
    Require(fixture.editor->GetSelection() == RichText::Selection{8, 2}, "suffix union preserves backward caret");
    fixture.Publish();
    RequireSucceeded(left->AddToSelection(), "adding contained range is idempotent");
    Require(caret->RemoveFromSelection() == S_OK, "removing empty range is a no-op");
    Require(middle->RemoveFromSelection() == UIA_E_INVALIDOPERATION, "middle subtraction rejects two islands");
    Require(fixture.editor->GetSelection() == RichText::Selection{8, 2}, "rejected subtraction leaves selection intact");
    RequireSucceeded(left->RemoveFromSelection(), "remove selected prefix");
    Require(fixture.editor->GetSelection() == RichText::Selection{8, 4}, "prefix subtraction preserves direction");
    fixture.Publish();
    RequireSucceeded(right->RemoveFromSelection(), "remove selected suffix");
    Require(fixture.editor->GetSelection() == RichText::Selection{6, 4}, "suffix subtraction preserves direction");
    fixture.Publish();
    Require(caret->AddToSelection() == S_OK && fixture.editor->GetSelection() == RichText::Selection{10, 10}, "degenerate add moves insertion point");
    fixture.Publish();
    RequireSucceeded(left->AddToSelection(), "adding to insertion point creates a selection");
    fixture.Publish();
    Require(right->AddToSelection() == UIA_E_INVALIDOPERATION, "disjoint addition is rejected");
    Require(right->RemoveFromSelection() == S_OK && fixture.editor->GetSelection() == RichText::Selection{2, 4}, "nonoverlap subtraction changes nothing");
    RequireSucceeded(whole->RemoveFromSelection(), "remove entire selection");
    Require(fixture.editor->GetSelection() == RichText::Selection{4, 4}, "whole subtraction keeps the active insertion point");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    RequireSucceeded(left->AddToSelection(), "read-only permits source selection");
    fixture.Publish();
    RequireSucceeded(left->RemoveFromSelection(), "read-only permits selection removal");
    fixture.editor->SetEnabled(false);
    fixture.Publish();
    Require(left->AddToSelection() == UIA_E_ELEMENTNOTENABLED && left->RemoveFromSelection() == UIA_E_ELEMENTNOTENABLED,
            "disabled rejects both selection commands");
    fixture.editor->SetEnabled(true);
    fixture.editor->SetSelection({3, 6});
    fixture.Publish();
    auto overlap = AsciiRange(*text.get(), 5, 9);
    RequireSucceeded(overlap->AddToSelection(), "partially overlapping addition");
    Require(fixture.editor->GetSelection() == RichText::Selection{3, 9}, "overlap extends the existing contiguous selection");
    fixture.Publish();
    RequireSucceeded(overlap->RemoveFromSelection(), "partially overlapping subtraction");
    Require(fixture.editor->GetSelection() == RichText::Selection{3, 5}, "overlap truncates only the selected suffix");
    fixture.editor->SetVisible(false);
    fixture.Publish();
    Require(left->AddToSelection() == UIA_E_ELEMENTNOTAVAILABLE && left->RemoveFromSelection() == UIA_E_ELEMENTNOTAVAILABLE,
            "hidden editor has no actionable source range");
    Require(fixture.editor->Revision() == revision && fixture.editor->CanRedo() && ! fixture.editor->CanUndo() && changes == 0,
            "selection-only commands preserve source revision, redo and notifications");
    fixture.controls->SetRoot(std::make_unique<RichTextEditor>(L"replacement"));
    fixture.Publish();
    Require(left->AddToSelection() == UIA_E_ELEMENTNOTAVAILABLE && left->RemoveFromSelection() == UIA_E_ELEMENTNOTAVAILABLE,
            "retained selection commands cannot reach same-path replacement");
}

void SearchCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    fixture.editor->SetText(L"**Alpha** alpha ALPHA\r\n\u03a9mega \U0001f600");
    fixture.Publish();
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(text->get_DocumentRange(document.put()), "search document");
    auto first = FindRange(*document.get(), L"alpha", false, true);
    auto last  = FindRange(*document.get(), L"alpha", true, true);
    auto exact = FindRange(*document.get(), L"alpha");
    Require(first && last && exact, "forward/backward/exact search finds source matches");
    Require(ReadTextRangeText(*first.get(), -1, "first match") == L"Alpha" && ReadTextRangeText(*last.get(), -1, "last match") == L"ALPHA" &&
                ReadTextRangeText(*exact.get(), -1, "case-sensitive match") == L"alpha",
            "ordinal search respects direction and case");
    Require(! FindRange(*exact.get(), L"Alpha") && ! FindRange(*document.get(), L"absent"), "search is confined to its range and no-match returns null");
    Require(FindRange(*document.get(), L"**") != nullptr, "search includes hidden Markdown delimiters");
    Require(FindRange(*document.get(), L"\u03c9MEGA", false, true) != nullptr, "case-insensitive search handles Unicode outside ASCII");
    Require(FindRange(*document.get(), L"\U0001f600") != nullptr && ! FindRange(*document.get(), L"\r"), "search preserves scalar and CRLF boundaries");
    wil::com_ptr_nothrow<ITextRangeProvider> found;
    Require(document->FindText(nullptr, FALSE, FALSE, found.put()) == E_INVALIDARG && ! found, "null/empty search is rejected");
    wil::unique_bstr malformed(SysAllocStringLen(L"\xd800", 1));
    Require(document->FindText(malformed.get(), FALSE, FALSE, found.put()) == E_INVALIDARG && ! found, "malformed Unicode search is rejected");
    Require(document->FindText(nullptr, FALSE, FALSE, nullptr) == E_POINTER, "search validates output pointer");
    VARIANT attribute{};
    attribute.vt      = VT_BOOL;
    attribute.boolVal = VARIANT_FALSE;
    RequireSucceeded(exact->FindAttribute(UIA_IsReadOnlyAttributeId, attribute, FALSE, found.put()), "uniform writable attribute search");
    BOOL same = FALSE;
    Require(found && SUCCEEDED(found->Compare(exact.get(), &same)) && same, "attribute match returns the entire bounded range");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    RequireSucceeded(document->FindAttribute(UIA_IsReadOnlyAttributeId, attribute, TRUE, found.put()), "attribute mismatch");
    Require(! found, "read-only mismatch returns no range");
    attribute.boolVal = VARIANT_TRUE;
    RequireSucceeded(document->FindAttribute(UIA_IsReadOnlyAttributeId, attribute, TRUE, found.put()), "uniform read-only attribute search");
    Require(found != nullptr, "attribute search reads the current publication");
    Require(document->FindAttribute(UIA_FontNameAttributeId, attribute, FALSE, found.put()) == UIA_E_NOTSUPPORTED && ! found,
            "unsupported rich attribute search is explicit");
    attribute.vt = VT_I4;
    Require(document->FindAttribute(UIA_IsReadOnlyAttributeId, attribute, FALSE, found.put()) == E_INVALIDARG, "attribute type is validated");
    fixture.editor->SetText(L"delta");
    fixture.Publish();
    Require(FindRange(*document.get(), L"delta") != nullptr, "retained search range uses bounded current source");
    fixture.controls->SetRoot(std::make_unique<Label>(L"successor"));
    fixture.Publish();
    Require(document->FindAttribute(UIA_IsReadOnlyAttributeId, attribute, FALSE, found.put()) == UIA_E_ELEMENTNOTAVAILABLE &&
                document->FindText(nullptr, FALSE, FALSE, found.put()) == UIA_E_ELEMENTNOTAVAILABLE,
            "search disconnects before accessing a retired owner");
}

void ScrollingCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    std::wstring source;
    for (int index = 0; index < 80; ++index)
        source += L"**line" + std::to_wstring(index) + L"** alpha beta gamma delta\r\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(text->get_DocumentRange(document.put()), "scroll document");
    Require(ReadTextRangeText(*document.get(), -1, "positioned source document") == source,
            "private chunk-origin units never enter native or embedded UIA document text");
    auto target = FindRange(*document.get(), L"line40");
    Require(target && RectangleValues(*target.get()) == 0, "offscreen target starts without visible rectangles");
    const auto selection = fixture.editor->GetSelection();
    const auto revision  = fixture.editor->Revision();
    RequireSucceeded(target->ScrollIntoView(TRUE), "align source range to top");
    if (! embedded)
    {
        // Bounding rectangles may read live editor geometry. Visible ranges
        // instead consume the published snapshot, so this query cannot hide a
        // missing scroll publication behind a correct live rectangle.
        SAFEARRAY* rawVisible       = nullptr;
        const HRESULT visibleResult = text->GetVisibleRanges(&rawVisible);
        unique_safearray visible(rawVisible);
        RequireSucceeded(visibleResult, "query published visible ranges after native scrolling");
        Require(visible && visible->rgsabound[0].cElements == 1, "native scroll publishes one visible source interval");
        LONG first = 0;
        wil::com_ptr_nothrow<IUnknown> unknown;
        RequireSucceeded(SafeArrayGetElement(visible.get(), &first, unknown.put_void()), "read published native visible interval");
        wil::com_ptr_nothrow<ITextRangeProvider> visibleRange;
        RequireSucceeded(unknown.query_to(visibleRange.put()), "published native visible range interface");
        const auto visibleText = ReadTextRangeText(*visibleRange.get(), -1, "read published native visible source");
        Require(visibleText.find(L"line40") != std::wstring::npos, "ScrollIntoView publishes its current visible source range before caller refresh");
    }
    Require(RectangleValues(*target.get()) >= 4, "ScrollIntoView publishes visible rectangles before any caller snapshot refresh");
    fixture.PrepareAfterScroll();
    const float topOffset = fixture.editor->DebugGetState().scrollOffsetDip;
    Require(topOffset > 0 && RectangleValues(*target.get()) >= 4, "top scroll reveals mapped source geometry");
    RequireSucceeded(target->ScrollIntoView(FALSE), "align source range to bottom");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->DebugGetState().scrollOffsetDip < topOffset && RectangleValues(*target.get()) >= 4, "bottom alignment uses the lower range edge");
    auto hidden       = FindRange(*document.get(), L"**");
    const auto offset = fixture.editor->DebugGetState().scrollOffsetDip;
    Require(hidden && SUCCEEDED(hidden->ScrollIntoView(TRUE)), "hidden-only range scroll succeeds without fabricated geometry");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->DebugGetState().scrollOffsetDip == offset && RectangleValues(*hidden.get()) == 0,
            "offscreen hidden markers do not jump the viewport");
    RequireSucceeded(document->ScrollIntoView(TRUE), "oversized range aligns first edge");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->DebugGetState().scrollOffsetDip == 0, "document top is clamped");
    RequireSucceeded(document->ScrollIntoView(FALSE), "oversized range aligns last edge");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->DebugGetState().scrollOffsetDip > topOffset, "oversized range bottom reveals end of document");
    wil::com_ptr_nothrow<ITextProvider2> text2;
    RequireSucceeded(text.query_to(text2.put()), "scroll caret provider");
    wil::com_ptr_nothrow<ITextRangeProvider> caret;
    BOOL active = FALSE;
    RequireSucceeded(text2->GetCaretRange(&active, caret.put()), "source insertion point to reveal");
    RequireSucceeded(caret->ScrollIntoView(TRUE), "scroll degenerate source range");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->DebugGetState().scrollOffsetDip == 0, "caret scroll reveals first line without moving insertion point");
    fixture.editor->SetViewMode(RichText::ViewMode::Source);
    fixture.editor->SetFlowDirection(FlowDirection::RightToLeft);
    fixture.Publish();
    RequireSucceeded(target->ScrollIntoView(FALSE), "scroll source mode with RTL flow");
    fixture.PrepareAfterScroll();
    Require(RectangleValues(*target.get()) >= 4, "RTL source range is visible after scrolling");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    RequireSucceeded(target->ScrollIntoView(TRUE), "read-only document remains scrollable");
    fixture.PrepareAfterScroll();
    Require(fixture.editor->GetSelection() == selection && fixture.editor->Revision() == revision && fixture.editor->GetText() == source,
            "scrolling changes neither source nor selection nor history");
    Require(! fixture.editor->ScrollSourceRangeIntoView(*fixture.controls, source.size() + 1, source.size() + 1, true),
            "public scroll rejects invalid source bounds");
    RichText::Document primary(source);
    Require(fixture.editor->SynchronizeReadOnlySourceSnapshot(primary.Snapshot(), {0u, 0u}), "seed source mirror from primary");
    fixture.Publish();
    const auto middle = source.find(L"line40");
    Require(fixture.editor->ScrollSourceRangeIntoView(*fixture.controls, middle, middle, true), "scroll source mirror independently");
    fixture.Publish();
    const auto mirrorOffset = fixture.editor->DebugGetState().scrollOffsetDip;
    Require(mirrorOffset > 0.0f, "source mirror has a nonzero independent scroll offset");
    primary.SetSelection({primary.Length(), primary.Length()});
    Require(primary.ReplaceSelection(L"tail"), "edit primary outside the mirror viewport");
    Require(fixture.editor->SynchronizeReadOnlySourceSnapshot(primary.Snapshot(), {0u, 0u}), "synchronize changed primary snapshot");
    fixture.Publish();
    const auto mirrorState = fixture.editor->DebugGetState();
    Require(mirrorState.scrollOffsetDip == mirrorOffset && mirrorState.reusedGeometryChunks > 0u,
            "source synchronization preserves independent scroll and reuses unchanged positioned chunks");
    fixture.editor->SetText(L"");
    fixture.Publish();
    RequireSucceeded(text->get_DocumentRange(document.put()), "empty source range");
    RequireSucceeded(document->ScrollIntoView(TRUE), "empty document scroll to top");
    RequireSucceeded(document->ScrollIntoView(FALSE), "empty document scroll to bottom");
    fixture.Publish();
    Require(fixture.editor->DebugGetState().scrollOffsetDip == 0, "empty document remains clamped at origin");
    fixture.editor->SetEnabled(false);
    fixture.Publish();
    Require(target->ScrollIntoView(TRUE) == UIA_E_ELEMENTNOTENABLED, "disabled editor rejects range scrolling");
    fixture.controls->SetRoot(std::make_unique<RichTextEditor>(L"replacement"));
    fixture.Publish();
    Require(target->ScrollIntoView(TRUE) == UIA_E_ELEMENTNOTAVAILABLE, "retained scroll range never acts on replacement");
}

void RemainingRangeCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    fixture.editor->SetText(std::wstring(180, L'x') + L" tail\r\nlast\r\n");
    fixture.Publish();
    auto text  = TextProvider(fixture);
    auto range = AsciiRange(*text.get(), 0, 1);
    RequireSucceeded(range->ExpandToEnclosingUnit(TextUnit_Line), "expand prepared wrapped visual line");
    const auto firstLine = ReadTextRangeText(*range.get(), -1, "first wrapped line");
    Require(! firstLine.empty() && firstLine.size() < 180, "Line unit follows wrapping rather than the whole logical paragraph");
    int moved = 0;
    RequireSucceeded(range->Move(TextUnit_Line, 1, &moved), "move a wrapped visual line");
    Require(moved == 1, "visual line move reports one unit");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Line, 1, &moved), "move endpoint by visual line");
    Require(moved == 1, "visual endpoint move reports one unit");
    wil::com_ptr_nothrow<ITextRangeProvider> clone;
    RequireSucceeded(range->Clone(clone.put()), "clone moved source range");
    BOOL same = FALSE;
    RequireSucceeded(range->Compare(clone.get(), &same), "compare cloned range");
    Require(same, "clone preserves endpoints");
    RequireSucceeded(clone->MoveEndpointByRange(TextPatternRangeEndpoint_Start, range.get(), TextPatternRangeEndpoint_End), "collapse crossing start endpoint");
    Require(ReadTextRangeText(*clone.get(), -1, "collapsed endpoint").empty(), "crossing endpoints collapse range");
    SAFEARRAY* children = nullptr;
    RequireSucceeded(range->GetChildren(&children), "source range children");
    Require(children && children->rgsabound[0].cElements == 0, "source-only range has no invented embedded children");
    SafeArrayDestroy(children);
    BSTR invalid = nullptr;
    Require(range->GetText(-2, &invalid) == E_INVALIDARG && ! invalid, "invalid text length rejected");
    Require(range->ExpandToEnclosingUnit(static_cast<TextUnit>(99)) == E_INVALIDARG && range->Move(static_cast<TextUnit>(99), 1, &moved) == E_INVALIDARG &&
                range->MoveEndpointByUnit(static_cast<TextPatternRangeEndpoint>(99), TextUnit_Word, 1, &moved) == E_INVALIDARG,
            "unit and endpoint enums are validated");
    fixture.editor->SetText(L"\U0001f600\r\nalpha beta");
    fixture.Publish();
    RequireSucceeded(text->get_DocumentRange(range.put()), "Unicode command range");
    RequireSucceeded(range->MoveEndpointByRange(TextPatternRangeEndpoint_End, range.get(), TextPatternRangeEndpoint_Start), "Unicode caret start");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, 2, &moved), "Unicode/CRLF character movement");
    Require(moved == 2 && ReadTextRangeText(*range.get(), -1, "Unicode unit text") == L"\U0001f600\r\n", "character movement preserves scalar and CRLF units");
    RequireSucceeded(range->ExpandToEnclosingUnit(TextUnit_Document), "expand document");
    Require(ReadTextRangeText(*range.get(), -1, "whole document") == fixture.editor->GetText(), "document expansion uses current exact source");
    RequireSucceeded(range->Move(TextUnit_Document, 1, &moved), "whole document cannot move beyond itself");
    Require(moved == 0, "document movement reports actual bounded count");
    auto word = FindRange(*range.get(), L"alpha");
    Require(word != nullptr, "word movement fixture starts at alpha");
    RequireSucceeded(word->ExpandToEnclosingUnit(TextUnit_Format), "unsupported format promotes to word");
    Require(ReadTextRangeText(*word.get(), -1, "expanded word").starts_with(L"alpha"), "format fallback encloses the source word");
    RequireSucceeded(word->Move(TextUnit_Word, 1, &moved), "move nondegenerate word range");
    Require(moved == 1 && ReadTextRangeText(*word.get(), -1, "next word").starts_with(L"beta"), "word movement selects next word and reports count");
    for (const auto unit : {TextUnit_Paragraph, TextUnit_Page})
    {
        RequireSucceeded(word->ExpandToEnclosingUnit(unit), "unsupported paragraph/page promotes to document");
        Require(ReadTextRangeText(*word.get(), -1, "promoted unit") == fixture.editor->GetText(), "coarser unit fallback encloses exact source document");
    }
    Require(range->Compare(nullptr, &same) == E_INVALIDARG &&
                range->CompareEndpoints(static_cast<TextPatternRangeEndpoint>(99), word.get(), TextPatternRangeEndpoint_Start, &moved) == E_INVALIDARG,
            "comparison validates target and endpoint arguments");
}

void ThreadedRangeCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    fixture.editor->SetText(L"0123456789ABCDEFG");
    fixture.Publish();
    auto text              = TextProvider(fixture);
    auto range             = AsciiRange(*text.get(), 2, 5);
    std::atomic<bool> done = false;
    std::array<HRESULT, 3> results{};
    std::jthread worker([&]
    {
        results[0] = range->AddToSelection();
        results[1] = range->RemoveFromSelection();
        results[2] = range->ScrollIntoView(TRUE);
        done.store(true, std::memory_order_release);
    });
    const auto deadline = GetTickCount64() + 12000;
    while (! done.load(std::memory_order_acquire) && GetTickCount64() < deadline)
    {
        fixture.Pump();
        Sleep(1);
    }
    Require(done.load(std::memory_order_acquire), "foreign-thread range commands finish within bounded dispatch");
    worker.join();
    for (const auto result : results)
        Require(result == (embedded ? RPC_E_WRONG_THREAD : S_OK), "native dispatches to owner; embedded refuses foreign-thread mutation");
    Require(fixture.editor->GetSelection() == (embedded ? RichText::Selection{0, 0} : RichText::Selection{5, 5}),
            "thread ownership preserves expected selection");
}

template <typename Test> void EmbeddedCase(Test test)
{
    RequireSucceeded(DxUiFailureTests::RunRetainedAccessibilitySta(
                         [test]
    {
        TestSupport::ScopedWindowActivationBlocker activation;
        Require(activation.Start(), "rich embedded tests refuse desktop activation");
        test(true);
    }),
                     "run rich embedded accessibility in a retained application STA");
}
void TestRichTextAccessibilityWindowSourceAndRanges()
{
    SourceAndRanges(false);
}
#if DXUI_ENABLE_DIAGNOSTICS
void RichAccessibilityFontFailure(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    auto simple             = fixture.Simple();
    const auto oldName      = ReadProviderStringProperty(*simple.get(), UIA_NamePropertyId, "read the published rich accessible name");
    const auto oldText      = fixture.editor->GetText();
    const auto oldSelection = fixture.editor->GetSelection();
    const auto oldRevision  = fixture.editor->Revision();
    DebugSetRichAccessibilityFontFailureForTest(E_FAIL);
    const auto restore = wil::scope_exit([] { DebugSetRichAccessibilityFontFailureForTest(S_OK); });
    fixture.editor->SetAccessibleName(L"Changed rich name");
    if (embedded)
    {
        RequireSucceeded(PrepareEmbeddedContentForTests(fixture.view, fixture.viewportWidth, 240), "prepare embedded rich name change");
        Require(fixture.bridge->Update() == E_FAIL, "embedded snapshot boundary reports a font SDK failure");
    }
    else
        fixture.controls->RefreshAccessibilitySnapshot();
    const auto during =
        ReadProviderStringProperty(*simple.get(), UIA_NamePropertyId, "held provider retains its previous coherent snapshot after font failure");
    Require(during == oldName && DebugGetRichAccessibilityFontFailureCountForTest() > 0u, "actual font-query failure leaves the old accessible name published");
    Require(fixture.editor->GetText() == oldText && fixture.editor->GetSelection() == oldSelection && fixture.editor->Revision() == oldRevision &&
                ! fixture.editor->CanUndo(),
            "failed accessibility publication leaves source, selection and history unchanged");
    DebugSetRichAccessibilityFontFailureForTest(S_OK);
    if (embedded)
        Require(fixture.bridge->Update() == S_OK, "embedded snapshot publication retries after font recovery");
    else
        fixture.controls->RefreshAccessibilitySnapshot();
    const auto after = ReadProviderStringProperty(*simple.get(), UIA_NamePropertyId, "read the recovered rich accessible name");
    Require(after == L"Changed rich name", "font recovery publishes the current snapshot");
}
void TestRichTextAccessibilityWindowFontFailure()
{
    RichAccessibilityFontFailure(false);
}
void TestRichTextAccessibilityEmbeddedFontFailure()
{
    EmbeddedCase([](bool embedded) { RichAccessibilityFontFailure(embedded); });
}
#endif
void TestRichTextAccessibilityEmbeddedSourceAndRanges()
{
    EmbeddedCase([](bool embedded) { SourceAndRanges(embedded); });
}
void TestRichTextAccessibilityWindowClientNavigationAndEvents()
{
    ClientNavigationAndEvents(false);
}
void SourceTransactionClient(bool embedded, bool semanticRendering = false)
{
    RichAccessibilityFixture fixture(embedded, true, semanticRendering);
    Require(! semanticRendering || fixture.editor->GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic,
            "semantic client fixture has acknowledged current native geometry");
    UiaTest::Client client(fixture.Hwnd(), {.automationEvents = {UIA_Text_TextChangedEventId}}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0, "transaction client reaches the editor through application parents");
    const auto original  = fixture.editor->Snapshot();
    const auto revision  = fixture.editor->Revision();
    const auto oldSyntax = fixture.editor->GetMarkdownSyntax();
    size_t notifications = 0u;
    fixture.editor->SetOnTextChanged([&] { ++notifications; });
    const std::array edits{RichText::SourceEdit{{2u, 7u}, L"bravo"}, RichText::SourceEdit{{11u, 15u}, L"GAMM"}};
    const auto mark = client.Mark();
    Require(fixture.editor->ApplySourceEdits(original, revision, edits, {7u, 2u}) && notifications == 1u,
            "two source replacements notify once before client publication");
    fixture.Publish();
    Require(client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                             [&]
    {
        const auto events = client.DistinctSince(mark);
        return std::ranges::any_of(events, [](const auto& event) { return event.id == UIA_Text_TextChangedEventId && event.automationId == EditorId; });
    }),
            "real native/embedded client hears the atomic source change");
    Require(client.DocumentText(editor) == L"**bravo**\r\nGAMM" && client.TextSelectionText(editor) == L"bravo" && client.TextCaretPosition(editor) == 2u,
            "client text, backward selection and caret share the complete committed source");
    const auto syntax = fixture.editor->GetMarkdownSyntax();
    Require(syntax && syntax->Source() == fixture.editor->GetText() && oldSyntax && oldSyntax->Source() == original.Text(),
            "UIA publication and new syntax agree while the prior immutable source survives");
    Require(fixture.editor->Undo() && notifications == 2u, "client transaction has one undo entry");
    fixture.Publish();
    Require(client.DocumentText(editor) == original.Text() && ! fixture.editor->CanUndo(), "one undo restores both client-visible source replacements");
    if (semanticRendering)
    {
        fixture.editor->SetSelection({7u, 2u});
        const auto structuralMark = client.Mark();
        RichText::MarkdownCommandRequest request;
        request.command = RichText::MarkdownCommand::ToggleStyle;
        Require(fixture.editor->ExecuteMarkdownCommand(request) == RichText::MarkdownCommandStatus::Changed && notifications == 3u,
                "native/embedded structural command notifies once before UIA publication");
        fixture.Publish();
        Require(client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                 [&]
        {
            const auto events = client.DistinctSince(structuralMark);
            return std::ranges::any_of(events, [](const auto& event) { return event.id == UIA_Text_TextChangedEventId && event.automationId == EditorId; });
        }),
                "actual application UIA client receives structural command event");
        Require(client.DocumentText(editor) == L"alpha\r\nbeta" && client.TextSelectionText(editor) == L"alpha" && client.TextCaretPosition(editor) == 0u,
                "UIA structural selection exposes exact raw source and backward caret after marker removal");
        Require(fixture.editor->Undo(), "UIA structural one-step undo");
        fixture.Publish();
        Require(client.DocumentText(editor) == original.Text() && ! fixture.editor->CanUndo(), "UIA undo restores hidden source spelling");
    }
}
void TestRichTextAccessibilityWindowSourceTransactionClient()
{
    SourceTransactionClient(false);
}
void TestRichTextAccessibilityEmbeddedSourceTransactionClient()
{
    EmbeddedCase([](bool embedded) { SourceTransactionClient(embedded); });
}
void TestRichTextAccessibilityWindowSemanticRenderingClient()
{
    SourceTransactionClient(false, true);
}
void TestRichTextAccessibilityEmbeddedSemanticRenderingClient()
{
    EmbeddedCase([](bool embedded) { SourceTransactionClient(embedded, true); });
}
void SourceCaretSitesClient(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
    const std::wstring source = L"\r\n>\r\n- \r\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0 && client.DocumentText(editor) == source, "real UIA client reaches exact empty-container source");
    const auto screenPoint = [&](D2D1_POINT_2F point)
    {
        if (embedded)
            return POINT{static_cast<LONG>(std::lround(point.x - 32000.0f)), static_cast<LONG>(std::lround(point.y - 32000.0f))};
        return ClientPointToScreenForTest(fixture.Hwnd(),
                                          {static_cast<LONG>(std::lround(fixture.window->Host().DipsToPixels(point.x))),
                                           static_cast<LONG>(std::lround(fixture.window->Host().DipsToPixels(point.y)))},
                                          "empty source UIA point transport");
    };
    const auto emptySyntax = fixture.editor->GetMarkdownSyntax();
    for (const auto& line : emptySyntax->EmptyLines())
    {
        fixture.editor->SetSelection({line.insertion, line.insertion});
        fixture.Publish();
        const auto caret = fixture.editor->TryGetTextInputCaretRect(*fixture.controls, line.insertion);
        Require(caret.has_value(), "empty source UIA caret has current geometry");
        const auto point = screenPoint(D2D1::Point2F(caret->left, (caret->top + caret->bottom) * .5f));
        Require(client.TextCaretPosition(editor) == line.insertion && client.TextPositionFromPoint(editor, point) == line.insertion,
                "real native/embedded UIA caret and RangeFromPoint preserve exact empty-line ACPs");
        Require(fixture.editor->OnMouseDoubleClick(*fixture.controls, D2D1::Point2F(caret->left, (caret->top + caret->bottom) * .5f), false, 0u),
                "double-click empty source line through native/embedded control");
        fixture.Publish();
        Require(client.TextCaretPosition(editor) == line.insertion && client.TextSelectionText(editor).empty() && client.DocumentText(editor) == source,
                "real UIA client sees a collapsed empty-line double-click without adjacent word selection or source mutation");
    }
    const std::wstring table = L"| a | b | c |\n| - | - | - |\n| value |\n";
    fixture.editor->SetText(table);
    fixture.Publish();
    const auto viewport   = fixture.editor->TryGetTextInputViewportRect();
    const auto value      = table.find(L"value");
    const auto rectangles = fixture.editor->TryGetTextInputRangeRects(*fixture.controls, value, value + 5u);
    Require(viewport && rectangles && ! rectangles->empty(), "padded UIA cell fixture has native glyph bounds");
    const auto point = D2D1::Point2F(viewport->left + (viewport->right - viewport->left) * .8f, rectangles->front().top + 5.0f);
    Require(fixture.editor->OnMouseDown(*fixture.controls, point, false, 0u), "choose last padded UIA cell");
    static_cast<void>(fixture.editor->OnMouseUp(*fixture.controls, point, false, 0u));
    fixture.Publish();
    Require(fixture.editor->OnMouseDoubleClick(*fixture.controls, point, false, 0u), "double-click last padded UIA cell");
    fixture.Publish();
    Require(client.DocumentText(editor) == table && client.TextCaretPosition(editor) == table.rfind(L'\n') &&
                client.TextPositionFromPoint(editor, screenPoint(point)) == table.rfind(L'\n') && ! fixture.editor->CanUndo(),
            "real UIA client observes source-exact padded cell text, caret and pointer with unchanged history");
}
void TestRichTextAccessibilityWindowSourceCaretSitesClient()
{
    SourceCaretSitesClient(false);
}
void NativeHtmlAndMarkersClient(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    const std::wstring source = L"9. [Markdown](local)\r\n10. <b>native</b>\r\n\r\n<p><a href='#target' title='hint'>label</a><br/>&fjlig;</p>\r\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0 && client.DocumentText(editor) == source, "real UIA client sees complete raw HTML/list/link source rather than native display");
    const auto label = source.find(L"label");
    fixture.editor->SetSelection({label, label + 5u});
    fixture.Publish();
    Require(client.TextSelectionText(editor) == L"label", "native HTML link selection retains exact source text in the actual client");
    fixture.editor->SetSelection({label, label});
    fixture.Publish();
    const auto caret = fixture.editor->TryGetTextInputCaretRect(*fixture.controls, label);
    Require(caret.has_value(), "native HTML client caret geometry exists");
    const auto point    = D2D1::Point2F(caret->left + .1f, caret->top + (caret->bottom - caret->top) * .5f);
    const auto toScreen = [&](D2D1_POINT_2F location)
    {
        if (embedded)
            return POINT{static_cast<LONG>(std::lround(location.x - 32000.0f)), static_cast<LONG>(std::lround(location.y - 32000.0f))};
        return ClientPointToScreenForTest(fixture.Hwnd(),
                                          {static_cast<LONG>(std::lround(fixture.window->Host().DipsToPixels(location.x))),
                                           static_cast<LONG>(std::lround(fixture.window->Host().DipsToPixels(location.y)))},
                                          "native HTML client source point");
    };
    Require(client.TextCaretPosition(editor) == label && client.TextPositionFromPoint(editor, toScreen(point)) == label,
            "actual UIA caret and RangeFromPoint share native HTML source geometry");
    const auto revision = fixture.editor->Revision();
    Require(fixture.editor->OnMouseDoubleClick(*fixture.controls, point, false, 0u), "double-click native HTML link label");
    fixture.Publish();
    Require(client.TextSelectionText(editor) == L"label" && client.DocumentText(editor) == source && fixture.editor->Revision() == revision &&
                ! fixture.editor->CanUndo(),
            "HTML link double-click selects its raw label without activation/source mutation");
    fixture.editor->SetSelection({0u, 0u});
    fixture.Publish();
    RequireSucceeded(client.ExecuteTextRangeCommand(editor, L"href='#target'", UiaTest::TextRangeCommand::AddToSelection),
                     "select hidden HTML destination through actual TextPattern");
    fixture.Publish();
    Require(client.TextSelectionText(editor) == L"href='#target'", "hidden HTML attributes remain searchable/selectable raw UIA source");
    RequireSucceeded(client.ExecuteTextRangeCommand(editor, L"label", UiaTest::TextRangeCommand::ScrollToTop), "scroll native HTML label source range");
    fixture.Publish();
    Require(client.DocumentText(editor) == source && ! fixture.editor->CanUndo(), "native HTML source-range scrolling preserves source/history");
    const std::wstring empty = L"<p><b></b></p>\n";
    fixture.editor->SetText(empty);
    fixture.Publish();
    fixture.editor->SetSelection({6u, 6u});
    fixture.Publish();
    const auto emptyCaret = fixture.editor->TryGetTextInputCaretRect(*fixture.controls, 6u);
    Require(emptyCaret.has_value(), "empty native HTML client caret geometry exists");
    const auto emptyPoint = D2D1::Point2F(emptyCaret->left, emptyCaret->top + (emptyCaret->bottom - emptyCaret->top) * .5f);
    Require(fixture.editor->OnMouseDoubleClick(*fixture.controls, emptyPoint, false, 0u), "double-click empty native HTML insertion");
    fixture.Publish();
    Require(client.DocumentText(editor) == empty && client.TextCaretPosition(editor) == 6u &&
                client.TextPositionFromPoint(editor, toScreen(emptyPoint)) == 6u && client.TextSelectionText(editor).empty() && ! fixture.editor->CanUndo(),
            "real native/embedded client observes the interior empty HTML insertion with no invented source/history");
    std::array<float, 3u> caretX{};
    const std::array<std::wstring, 3u> aligned = {L"<p align=\"left\">word</p>\n", L"<div align=\"center\">word</div>\n", L"<p align=\"right\">word</p>\n"};
    for (std::size_t index = 0u; index < aligned.size(); ++index)
    {
        fixture.editor->SetText(aligned[index]);
        fixture.Publish();
        const auto word = aligned[index].find(L"word");
        fixture.editor->SetSelection({word, word + 4u});
        fixture.Publish();
        const auto position = fixture.editor->TryGetTextInputCaretRect(*fixture.controls, word);
        Require(position && client.DocumentText(editor) == aligned[index] && client.TextSelectionText(editor) == L"word",
                "native and embedded clients retain the aligned wrapper and selected exact source");
        caretX[index] = position->left;
    }
    Require(caretX[0u] + 40.f < caretX[1u] && caretX[1u] + 40.f < caretX[2u],
            "native and embedded aligned HTML caret geometry follows physical left, center and right placement");
    const std::wstring scripts = L"<p>x<sup>hello</sup> y<sub>world</sub></p>\n";
    fixture.editor->SetText(scripts);
    fixture.Publish();
    const auto superInfo = client.InspectTextRange(editor, L"hello", {UIA_IsSuperscriptAttributeId, UIA_IsSubscriptAttributeId, UIA_FontSizeAttributeId});
    const auto subInfo   = client.InspectTextRange(editor, L"world", {UIA_IsSuperscriptAttributeId, UIA_IsSubscriptAttributeId, UIA_FontSizeAttributeId});
    const auto bodyInfo  = client.InspectTextRange(editor, L"x", {UIA_FontSizeAttributeId});
    Require(superInfo.attributes[0].type == VT_BOOL && superInfo.attributes[0].number == 1.0 && superInfo.attributes[1].number == 0.0 &&
                subInfo.attributes[0].number == 0.0 && subInfo.attributes[1].type == VT_BOOL && subInfo.attributes[1].number == 1.0 &&
                std::abs(superInfo.attributes[2].number / bodyInfo.attributes[0].number - .75) < .001 &&
                std::abs(subInfo.attributes[2].number / bodyInfo.attributes[0].number - .75) < .001,
            "actual UIA clients receive script flags and the scaled font size from exact source ranges");
    const auto word = scripts.find(L"hello");
    fixture.editor->SetSelection({word, word + 5u});
    fixture.Publish();
    Require(client.DocumentText(editor) == scripts && client.TextSelectionText(editor) == L"hello",
            "native and embedded clients expose exact authored script source and selection");
    Require(fixture.editor->ReplaceSelection(L"globe") && fixture.editor->GetText() == L"<p>x<sup>globe</sup> y<sub>world</sub></p>\n" &&
                fixture.editor->Undo() && fixture.editor->GetText() == scripts,
            "script text edits and undo preserve exact HTML delimiters and source");
    fixture.Publish();
}
void TestRichTextAccessibilityWindowNativeHtmlAndMarkersClient()
{
    NativeHtmlAndMarkersClient(false);
}
void TestRichTextAccessibilityEmbeddedNativeHtmlAndMarkersClient()
{
    EmbeddedCase(NativeHtmlAndMarkersClient);
}
void TestRichTextAccessibilityEmbeddedSourceCaretSitesClient()
{
    EmbeddedCase(SourceCaretSitesClient);
}
void TestRichTextAccessibilityEmbeddedClientNavigationAndEvents()
{
    EmbeddedCase(ClientNavigationAndEvents);
}
void TestRichTextAccessibilityWindowSelectionCommands()
{
    SelectionCommands(false);
}
void TestRichTextAccessibilityEmbeddedSelectionCommands()
{
    EmbeddedCase(SelectionCommands);
}
void TestRichTextAccessibilityWindowSearchCommands()
{
    SearchCommands(false);
}
void TestRichTextAccessibilityEmbeddedSearchCommands()
{
    EmbeddedCase(SearchCommands);
}
void TestRichTextAccessibilityWindowScrollingCommands()
{
    ScrollingCommands(false);
}
void TestRichTextAccessibilityEmbeddedScrollingCommands()
{
    EmbeddedCase(ScrollingCommands);
}
void TestRichTextAccessibilityWindowRemainingRangeCommands()
{
    RemainingRangeCommands(false);
}
void TestRichTextAccessibilityEmbeddedRemainingRangeCommands()
{
    EmbeddedCase(RemainingRangeCommands);
}
void TestRichTextAccessibilityWindowThreadedRangeCommands()
{
    ThreadedRangeCommands(false);
}
void TestRichTextAccessibilityEmbeddedThreadedRangeCommands()
{
    EmbeddedCase(ThreadedRangeCommands);
}
void UnicodeGraphemeCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    for (const std::wstring cluster : {L"\u1100\u1161\u11a8", L"\u0915\u094d\u0915", L"\U0001f469\u200d\U0001f469\u200d\U0001f467", L"a\u200d", L"\u0600x"})
    {
        const std::wstring source = L"A" + cluster + L"B";
        fixture.editor->SetViewMode(RichText::ViewMode::Source);
        fixture.editor->SetText(source);
        fixture.Publish();
        auto simple = fixture.Simple();
        wil::com_ptr_nothrow<ITextProvider> text;
        RequireSucceeded(simple.query_to(text.put()), "Unicode17 rich TextPattern");
        wil::com_ptr_nothrow<ITextRangeProvider> range;
        RequireSucceeded(text->get_DocumentRange(range.put()), "Unicode17 exact source range");
        RequireSucceeded(range->MoveEndpointByRange(TextPatternRangeEndpoint_End, range.get(), TextPatternRangeEndpoint_Start),
                         "collapse source range before Unicode characters");
        int moved = 0;
        RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, 1, &moved), "move source start past ASCII prefix");
        Require(moved == 1, "one prefix grapheme moved");
        RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, 1, &moved), "extend one complete Unicode grapheme");
        wil::unique_bstr selected;
        RequireSucceeded(range->GetText(-1, selected.put()), "read Unicode source unit");
        Require(moved == 1 && std::wstring_view(selected.get(), SysStringLen(selected.get())) == cluster,
                "UIA Character uses the shared Unicode17 boundary policy");
        RequireSucceeded(range->Select(), "select complete source grapheme");
        const auto end = 1u + cluster.size();
        Require(fixture.editor->GetSelection() == RichText::Selection{1u, end}, "UIA selection preserves complete grapheme source offsets");
        fixture.editor->SetSelection({end, end});
        fixture.Publish();
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_LEFT, 0) && fixture.editor->GetSelection().caret == 1u,
                "native/embedded rich left crosses the whole grapheme");
        fixture.editor->SetSelection({end, end});
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_BACK, 0) && fixture.editor->GetText() == L"AB",
                "native/embedded backspace deletes exactly one grapheme");
        Require(fixture.editor->Undo() && fixture.editor->GetText() == source, "Unicode deletion is one reversible source transaction");
    }
}
void TestRichTextAccessibilityWindowUnicode17Commands()
{
    UnicodeGraphemeCommands(false);
}
void TestRichTextAccessibilityEmbeddedUnicode17Commands()
{
    EmbeddedCase(UnicodeGraphemeCommands);
}
void InteriorAcpDeletion(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    fixture.editor->SetViewMode(RichText::ViewMode::Source);
    for (const std::wstring element : {L"a\u0301", L"\u1100\u1161\u11a8", L"\u0915\u094d\u0915", L"\U0001f469\u200d\U0001f4bb", L"\U0001f1e6\U0001f1e7"})
    {
        const auto source   = L"A" + element + L"B";
        const auto interior = 1u + StepToNextCodePoint(element, 0u);
        Require(interior < 1u + element.size(), "fixture contains a valid scalar ACP inside a complete grapheme");
        for (const auto key : {VK_BACK, VK_DELETE})
        {
            fixture.editor->SetText(source);
            fixture.editor->SetSelection({interior, interior});
            fixture.Publish();
            Require(fixture.editor->GetSelection() == RichText::Selection{interior, interior},
                    "explicit source ACP remains unsnapped before keyboard deletion");
            Require(fixture.editor->OnKeyDown(*fixture.controls, static_cast<UINT>(key), 0), "rich keyboard handles interior ACP deletion");
            std::cout << "rich interior embedded=" << embedded << " key=" << key << " resultUnits=" << fixture.editor->GetText().size() << '\n';
            Require(fixture.editor->GetText() == L"AB" && fixture.editor->GetSelection() == RichText::Selection{1u, 1u},
                    "collapsed rich deletion removes the complete containing grapheme");
            Require(fixture.editor->Undo() && fixture.editor->GetText() == source && fixture.editor->GetSelection() == RichText::Selection{interior, interior},
                    "rich undo restores both source and the original interior ACP");
            Require(fixture.editor->Redo() && fixture.editor->GetText() == L"AB", "rich redo repeats the one grapheme transaction");
        }
    }
    // Explicit noncollapsed source intervals keep their exact scalar meaning.
    fixture.editor->SetText(L"Aa\u0301B");
    fixture.editor->SetSelection({2u, 3u});
    fixture.Publish();
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_DELETE, 0) && fixture.editor->GetText() == L"AaB",
            "explicit noncollapsed source selection may remove a combining mark without expanding");
}
void TestRichTextAccessibilityWindowInteriorAcpDeletion()
{
    InteriorAcpDeletion(false);
}
void TestRichTextAccessibilityEmbeddedInteriorAcpDeletion()
{
    EmbeddedCase(InteriorAcpDeletion);
}
void BulkCharacterCommands(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    std::wstring source;
    constexpr int elements = 32768;
    for (int index = 0; index < elements; ++index)
        source += L"a\u0301";
    fixture.editor->SetText(source);
    fixture.editor->SetViewMode(RichText::ViewMode::Source);
    fixture.Publish();
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text->get_DocumentRange(range.put()), "maximum-source character range");
    RequireSucceeded(range->MoveEndpointByRange(TextPatternRangeEndpoint_End, range.get(), TextPatternRangeEndpoint_Start), "collapse maximum-source range");
    int moved = 0;
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, INT_MAX, &moved), "bulk character end reaches source limit");
    Require(moved == elements && ReadTextRangeText(*range.get(), -1, "maximum character range text") == source,
            "provider reports actual complete graphemes rather than requested count or UTF16 units");
    Require(fixture.editor->GetSelection() == RichText::Selection{0, 0} && ! fixture.editor->CanUndo(),
            "moving range endpoints changes neither editor selection nor history");
    RequireSucceeded(range->Select(), "select maximum character range");
    Require(fixture.editor->GetSelection() == RichText::Selection{0, source.size()}, "explicit selection applies the full source range");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, INT_MAX, &moved), "bulk start collapses at end");
    Require(moved == elements && ReadTextRangeText(*range.get(), -1, "collapsed end").empty(), "crossing start collapses the provider range at end");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Character, INT_MIN, &moved), "bulk end returns to source start");
    Require(moved == -elements && ReadTextRangeText(*range.get(), -1, "collapsed start").empty(),
            "INT_MIN movement preserves the exact negative count and collapse");
    RequireSucceeded(range->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Character, INT_MIN, &moved), "bulk start stays bounded at start");
    Require(moved == 0, "a boundary endpoint reports zero actual movement");
    Require(fixture.editor->GetText() == source && fixture.editor->GetSelection() == RichText::Selection{0, source.size()} && ! fixture.editor->CanUndo(),
            "bulk range commands preserve exact source, explicit selection and empty history in either host");
}
void TestRichTextAccessibilityWindowBulkCharacterCommands()
{
    BulkCharacterCommands(false);
}
void TestRichTextAccessibilityEmbeddedBulkCharacterCommands()
{
    EmbeddedCase(BulkCharacterCommands);
}
void PendingPreparationGeometry(bool embedded, bool markdownAnalysis = false)
{
    RichAccessibilityFixture fixture(embedded, markdownAnalysis);
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text->get_DocumentRange(range.put()), "retain document range before cooperative source change");
    std::wstring source;
    for (size_t line = 0u; line < 1024u; ++line)
        source += L"line **bold** a\u0301 \U0001f600 text\r\n";
    fixture.editor->SetText(source);
    if (embedded)
        Require(fixture.view.Prepare(480, 240) == S_FALSE, "embedded UIA fixture yields pending source");
    else
        Require(fixture.controls->RenderInitialFrameForShow(), "native UIA fixture advances once");
    const auto advances       = fixture.editor->DebugGetState().preparationAdvances;
    const auto parserAdvances = fixture.editor->DebugGetState().markdownPreparationAdvances;
    if (markdownAnalysis)
        Require(fixture.editor->DebugGetState().markdownPreparationPending && ! fixture.editor->GetMarkdownSyntax(),
                "analysis-enabled UIA fixture actually awaits parser completion");
    Require(fixture.editor->DebugGetState().preparationPending, "UIA fixture really has uncompleted glyph work");
    using UniqueArray = wil::unique_any<SAFEARRAY*, decltype(&::SafeArrayDestroy), ::SafeArrayDestroy>;
    UniqueArray bounds;
    RequireSucceeded(range->GetBoundingRectangles(bounds.put()), "pending UIA range bounds query");
    Require(bounds && bounds.get()->cDims == 1u && bounds.get()->rgsabound[0].cElements == 0u,
            "pending rich ranges never fabricate viewport-sized glyph bounds");
    Require(range->ScrollIntoView(TRUE) == UIA_E_INVALIDOPERATION, "pending range scrolling reports unavailable geometry");
    if (embedded)
    {
        wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> fresh;
        Require(fixture.view.GetAccessibilityProvider(fresh.put()) == S_FALSE && ! fresh,
                "embedded current provider acquisition waits for coherent preparation");
    }
    else
    {
        std::atomic<bool> done = false;
        HRESULT result         = E_FAIL;
        ULONG elements         = 1u;
        std::jthread worker([&]
        {
            UniqueArray dispatched;
            result = range->GetBoundingRectangles(dispatched.put());
            if (dispatched)
                elements = dispatched.get()->rgsabound[0].cElements;
            done.store(true, std::memory_order_release);
        });
        const auto deadline = GetTickCount64() + 12000u;
        while (! done.load(std::memory_order_acquire) && GetTickCount64() < deadline)
        {
            fixture.Pump();
            Sleep(1);
        }
        Require(done.load(std::memory_order_acquire), "native pending bounds dispatch completes within its independent deadline");
        worker.join();
        Require(result == S_OK && elements == 0u, "foreign-thread native bounds also avoid the generic viewport fallback");
    }
    Require(fixture.editor->DebugGetState().preparationAdvances == advances && fixture.editor->GetText() == source,
            "UIA owner/foreign-thread queries neither advance staging nor rewrite source");
    Require(fixture.editor->DebugGetState().markdownPreparationAdvances == parserAdvances, "UIA commands do not drain the independent lossless parser");
    fixture.Publish();
    RequireSucceeded(text->get_DocumentRange(range.put()), "read document range after current source publication");
    Require(ReadTextRangeText(*range.get(), -1, "current cooperative UIA source") == source, "published UIA text is the latest exact source");
    bounds.reset();
    RequireSucceeded(range->GetBoundingRectangles(bounds.put()), "current UIA glyph bounds");
    Require(bounds && bounds.get()->rgsabound[0].cElements > 0u, "current geometry replaces unavailable pending bounds");
}
void TestRichTextAccessibilityWindowPendingPreparationGeometry()
{
    PendingPreparationGeometry(false);
}
void TestRichTextAccessibilityEmbeddedPendingPreparationGeometry()
{
    EmbeddedCase([](bool embedded) { PendingPreparationGeometry(embedded); });
}
void CountedNulSource(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true);
    const std::wstring source(L"A\0B", 3u);
    fixture.editor->SetText(source);
    fixture.editor->SetViewMode(ViewMode::Source);
    fixture.Publish();
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(text->get_DocumentRange(document.put()), "counted-NUL UIA document");
    Require(ReadTextRangeText(*document.get(), -1, "counted-NUL UIA text") == source, "UIA returns the complete counted source including and after NUL");
    const auto findCounted = [&](std::wstring_view expected, BOOL backwards, BOOL ignoreCase)
    {
        wil::unique_bstr needle(SysAllocStringLen(expected.data(), static_cast<UINT>(expected.size())));
        Require(bool(needle), "counted-NUL UIA search needle allocation");
        wil::com_ptr_nothrow<ITextRangeProvider> found;
        RequireSucceeded(document->FindText(needle.get(), backwards, ignoreCase, found.put()), "counted-NUL UIA FindText result");
        Require(bool(found), "UIA FindText returns the counted-NUL match");
        const auto result = ReadTextRangeText(*found.get(), -1, "counted-NUL search result");
        Require(result.size() == expected.size() &&
                    CompareStringOrdinal(result.data(), static_cast<int>(result.size()), expected.data(), static_cast<int>(expected.size()), ignoreCase) ==
                        CSTR_EQUAL,
                "UIA FindText uses the complete counted BSTR needle");
    };
    findCounted(source, FALSE, FALSE);
    findCounted(std::wstring_view(L"\0B", 2u), TRUE, FALSE);
    findCounted(std::wstring_view(L"a\0b", 3u), FALSE, TRUE);
    fixture.editor->SetViewMode(ViewMode::Rich);
    fixture.Publish();
    RequireSucceeded(text->get_DocumentRange(document.put()), "counted-NUL v0 UIA document");
    findCounted(source, FALSE, FALSE);
    TextInputState state;
    Require(fixture.editor->ExportTextInputState(state) && state.text == source, "text services export counted NUL without truncation");
    state.text       = std::wstring(L"x\0yz", 4u);
    state.caretIndex = 4u;
    Require(fixture.editor->ImportTextInputState(*fixture.controls, state, true) && fixture.editor->GetText() == state.text && fixture.editor->Undo() &&
                fixture.editor->GetText() == source,
            "counted text-service edits preserve the NUL and remain reversible");
    fixture.Publish();
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    fixture.editor->SetViewMode(ViewMode::Rich);
    fixture.editor->SetMarkdownRenderingEnabled(true);
    fixture.Publish();
    Require(fixture.editor->GetText() == source && fixture.editor->GetMarkdownSyntax() && fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls),
            "Rich projection accepts counted raw source while retaining its exact spelling");
    RequireSucceeded(text->get_DocumentRange(document.put()), "counted-NUL semantic UIA document");
    findCounted(source, TRUE, FALSE);
}
void TestRichTextAccessibilityWindowCountedNul()
{
    CountedNulSource(false);
}
void TestRichTextAccessibilityEmbeddedCountedNul()
{
    EmbeddedCase([](bool embedded) { CountedNulSource(embedded); });
}

void ReadOnlySourceSnapshotSynchronization(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true);
    auto* mirror = static_cast<RichAccessibilityEditor*>(fixture.editor);
    mirror->SetText(L"old");
    Require(mirror->ReplaceSelection(L"seed ") && mirror->CanUndo(), "seed independent target history");
    mirror->SetViewMode(ViewMode::Source);
    mirror->SetReadOnly(true);
    auto appearance                   = mirror->GetAppearance();
    appearance.colorizeMarkdownSource = true;
    mirror->SetAppearance(appearance);
    Document primary(L"# Snapshot\r\n\r\n**Body 世界 😀** [link](https://example.invalid/path)\r\nlast");
    Require(primary.ReplaceSelection(L"prefix "), "seed primary history");
    primary.SetSelection({primary.Length(), primary.Length()});
    Require(primary.ReplaceSelection(L"\r\nfinal"), "retain primary CRLF history");
    const auto source = primary.Snapshot();
    const auto exact  = primary.Text();
    const Selection selection{exact.find(L"世界"), exact.find(L"世界") + 2u};
    primary.SetSelection(selection);
    const auto primaryRevision = primary.Revision();
    const auto targetBefore    = mirror->Snapshot();
    const auto targetRevision  = mirror->Revision();
    const auto targetSelection = mirror->GetSelection();
    mirror->SetViewMode(ViewMode::Rich);
    Require(! mirror->SynchronizeReadOnlySourceSnapshot(source, selection), "rich target refuses source-only adoption");
    mirror->SetViewMode(ViewMode::Source);
    mirror->SetReadOnly(false);
    Require(! mirror->SynchronizeReadOnlySourceSnapshot(source, selection), "editable target refuses read-only adoption");
    mirror->SetReadOnly(true);
    Require(mirror->Snapshot().IsSameRevision(targetBefore) && mirror->Revision() == targetRevision && mirror->GetSelection() == targetSelection &&
                mirror->CanUndo(),
            "profile refusals preserve target source, selection, revision and history");

    unsigned notifications = 0u;
    bool coherent          = false;
    mirror->SetOnSelectionChanged([&]
    {
        ++notifications;
        coherent = mirror->Snapshot().IsSameRevision(source) && mirror->GetText() == exact && mirror->GetSelection() == selection;
    });
    Require(fixture.controls->GetFocusControl() == mirror, "logical focus is retained without desktop activation");
    Require(mirror->SynchronizeReadOnlySourceSnapshot(source, selection), "read-only target shares immutable source");
    Require(coherent && notifications == 1u && mirror->Snapshot().IsSameRevision(source) && mirror->GetText() == exact && mirror->GetSelection() == selection &&
                mirror->Revision() == targetRevision + 1u && mirror->Revision() != primaryRevision && ! mirror->CanUndo() && ! mirror->CanRedo(),
            "adoption commits exact source/selection and clears only the target history at its own revision");
    Require(primary.Snapshot().IsSameRevision(source) && primary.Revision() == primaryRevision && primary.GetSelection() == selection && primary.CanUndo(),
            "primary source, selection, revision and history remain independent");
    Require(mirror->SynchronizeReadOnlySourceSnapshot(source, selection) && mirror->Revision() == targetRevision + 1u && notifications == 1u,
            "same snapshot and selection are idempotent");
    const Selection backward{exact.find(L"last") + 4u, exact.find(L"last")};
    Require(mirror->SynchronizeReadOnlySourceSnapshot(source, backward) && mirror->GetSelection() == backward && mirror->Revision() == targetRevision + 1u &&
                notifications == 2u,
            "same snapshot follows canonical backward-selection semantics without replacing source");
    const auto emoji = exact.find(L"😀");
    const auto crlf  = exact.find(L"\r\n");
    const SourceSnapshot invalid;
    Require(! mirror->SynchronizeReadOnlySourceSnapshot(source, {emoji + 1u, emoji + 1u}) &&
                ! mirror->SynchronizeReadOnlySourceSnapshot(source, {crlf + 1u, crlf + 1u}) &&
                ! mirror->SynchronizeReadOnlySourceSnapshot(source, {source.Length() + 1u, source.Length() + 1u}) &&
                ! mirror->SynchronizeReadOnlySourceSnapshot(invalid, {}),
            "surrogate, CRLF, range and absent-snapshot refusals are atomic");
    Require(mirror->Snapshot().IsSameRevision(source) && mirror->Revision() == targetRevision + 1u && mirror->GetSelection() == backward &&
                notifications == 2u && ! mirror->CanUndo(),
            "invalid requests change neither source nor notifications/history");
    mirror->SetSelection(selection);
    TextInputState exported;
    Require(mirror->ExportTextInputState(exported) && exported.readOnly && exported.text == exact && exported.caretIndex == selection.caret &&
                exported.selectionAnchorIndex == selection.anchor && fixture.controls->GetFocusControl() == mirror,
            "focused native/embedded text export preserves exact read-only source ACPs");
    fixture.Publish();
    const auto syntax      = mirror->GetMarkdownSyntax();
    const auto visualLines = mirror->GetSourceVisualLineRanges(*fixture.controls);
    Require(syntax && syntax->Source() == exact && syntax->Revision() == mirror->Revision() && visualLines && ! visualLines.value().empty() &&
                mirror->DebugGetState().sourceInkRangeCount > 0u && ! mirror->DebugGetState().sourceInkPreparationPending,
            "independent syntax and source ink finish at the target's local revision");
    auto simple = fixture.Simple();
    wil::com_ptr_nothrow<ITextProvider> text;
    RequireSucceeded(simple.query_to(text.put()), "adopted read-only TextPattern");
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(text->get_DocumentRange(document.put()), "adopted document range");
    Require(ReadTextRangeText(*document.get(), -1, "adopted UIA source") == exact, "UIA exposes unchanged exact source");
    wil::unique_variant attribute;
    RequireSucceeded(document->GetAttributeValue(UIA_IsReadOnlyAttributeId, &attribute), "adopted UIA read-only attribute");
    Require(attribute.vt == VT_BOOL && attribute.boolVal == VARIANT_TRUE, "UIA read-only attribute survives adoption");

    WindowHostBitmapCapture adopted;
    if (! embedded)
    {
        ShowWindow(fixture.Hwnd(), SW_SHOWNOACTIVATE);
        fixture.Publish();
        Require(fixture.controls->DebugCaptureBitmap(adopted), "capture adopted source ink without activation");
    }
    mirror->SetOnSelectionChanged({});
    mirror->SetText(exact);
    mirror->SetSelection(selection);
    fixture.Publish();
    const auto oracleSyntax = mirror->GetMarkdownSyntax();
    Require(oracleSyntax && oracleSyntax != syntax && oracleSyntax->Revision() == mirror->Revision() && oracleSyntax->Source() == syntax->Source() &&
                oracleSyntax->Blocks().size() == syntax->Blocks().size() && oracleSyntax->Inlines().size() == syntax->Inlines().size() &&
                mirror->GetSourceVisualLineRanges(*fixture.controls) == visualLines,
            "ordinary SetText oracle prepares the same source structure and visual line ranges independently");
    for (size_t i = 0u; i < syntax->Inlines().size(); ++i)
    {
        const auto& actual   = syntax->Inlines()[i];
        const auto& expected = oracleSyntax->Inlines()[i];
        Require(actual.kind == expected.kind && actual.source == expected.source && actual.value == expected.value,
                "snapshot adoption preserves each inline role, source range and value");
    }
    if (! embedded)
    {
        WindowHostBitmapCapture oracle, plain;
        Require(fixture.controls->DebugCaptureBitmap(oracle) && oracle.widthPx == adopted.widthPx && oracle.heightPx == adopted.heightPx &&
                    oracle.bgraPixels == adopted.bgraPixels,
                "adopted source glyph ink exactly matches ordinary SetText pixels");
        appearance.colorizeMarkdownSource = false;
        mirror->SetAppearance(appearance);
        fixture.Publish();
        Require(fixture.controls->DebugCaptureBitmap(plain) && plain.bgraPixels != oracle.bgraPixels,
                "the parity oracle contains actual syntax-colored glyphs");
    }

    RichAccessibilityEditor detached;
    detached.SetViewMode(ViewMode::Source);
    detached.SetReadOnly(true);
    const auto detachedRevision = detached.Revision();
    Require(detached.SynchronizeReadOnlySourceSnapshot(source, backward) && detached.Snapshot().IsSameRevision(source) && detached.GetSelection() == backward &&
                detached.Revision() == detachedRevision + 1u,
            "detached read-only setters share the same source contract without a private HWND");
    const std::wstring retained = L"Owner released\r\n世界 😀";
    {
        Document temporary(retained);
        Require(detached.SynchronizeReadOnlySourceSnapshot(temporary.Snapshot(), {retained.size(), retained.size()}),
                "adopt a snapshot whose only source owner is about to retire");
    }
    Require(detached.GetText() == retained && detached.GetSelection() == Selection{retained.size(), retained.size()},
            "the target retains immutable source storage after the source owner and temporary snapshot are released");
    const auto lifetime = GetControlLifetimeToken(*mirror);
    bool retired        = false;
    mirror->SetOnSelectionChanged([&]
    {
        retired = true;
        fixture.controls->SetRoot(std::make_unique<Label>(L"replacement root"));
    });
    Require(mirror->SynchronizeReadOnlySourceSnapshot(source, backward) && retired && lifetime.expired(),
            "a selection callback can retire the target root without post-retirement member access");
    fixture.editor = nullptr;

    // DXUI-SM-06: SynchronizeReadOnlySourceSnapshot clears prior rejection caches so adopting valid source prepares cleanly.
    const std::wstring validAfterRejection = L"Recovered source\nline 2";
    Document validDoc(validAfterRejection);
    Require(detached.SynchronizeReadOnlySourceSnapshot(validDoc.Snapshot(), {0u, 0u}) && detached.GetText() == validAfterRejection &&
                detached.Snapshot().IsSameRevision(validDoc.Snapshot()),
            "DXUI-SM-06 SynchronizeReadOnlySourceSnapshot resets prior rejection state before adoption");
}
void TestRichTextAccessibilityWindowReadOnlySnapshotSynchronization()
{
    ReadOnlySourceSnapshotSynchronization(false);
}
void TestRichTextAccessibilityEmbeddedReadOnlySnapshotSynchronization()
{
    EmbeddedCase([](bool embedded) { ReadOnlySourceSnapshotSynchronization(embedded); });
}
void ReadOnlyParsedSnapshotAdoption(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true);
    auto* mirror      = static_cast<RichAccessibilityEditor*>(fixture.editor);
    std::wstring text = L"# Shared source\r\n\r\n**世界 😀** [link](https://example.test) &amp; text\r\n";
    for (unsigned line = 0u; line < 30u; ++line)
        text += L"A **colored** source line\r\n";
    Document primary(text);
    const auto source = primary.Snapshot();
    MarkdownParser parser;
    parser.Begin(source, 900u, MarkdownProfile::CommonMark0312);
    for (unsigned turn = 0u; parser.HasPendingPreparation() && turn < 4096u; ++turn)
        parser.Advance(17u);
    auto owner = parser.Published();
    Require(owner && ! parser.HasPendingPreparation(), "source analysis finishes independently");
    const Selection selection{text.size() - 8u, text.size() - 3u};
    mirror->SetViewMode(ViewMode::Source);
    mirror->SetReadOnly(true);
    auto appearance                   = mirror->GetAppearance();
    appearance.colorizeMarkdownSource = true;
    mirror->SetAppearance(appearance);
    Require(mirror->SynchronizeReadOnlySourceSnapshot(source, selection), "target holds the exact source snapshot before parse reuse");
    fixture.PublishVisuals();
    Require(mirror->SetScrollOffsetDip(120.0f), "scroll the prepared source view before syntax adoption");
    fixture.PublishVisuals();
    const auto independent = mirror->GetMarkdownSyntax();
    const auto lines       = mirror->GetSourceVisualLineRanges(*fixture.controls);
    const auto before      = mirror->DebugGetState();
    Require(independent && ParsedStorage(*independent) != ParsedStorage(*owner) && before.scrollOffsetDip > 0.0f && before.sourceInkRangeCount > 0u,
            "ordinary fallback independently parses and colors a scrolled source view");
    WindowHostBitmapCapture oracle;
    if (! embedded)
    {
        ShowWindow(fixture.Hwnd(), SW_SHOWNOACTIVATE);
        fixture.Publish();
        Require(fixture.controls->DebugCaptureBitmap(oracle), "capture independent source color oracle without activation");
    }
    const auto revision = mirror->Revision();
    unsigned notifications{};
    mirror->SetOnTextChanged([&] { ++notifications; });
    mirror->SetOnSelectionChanged([&] { ++notifications; });
    Document equalSpelling(text);
    Require(mirror->TryAdoptReadOnlyMarkdownSyntax(equalSpelling.Snapshot(), owner) == S_FALSE &&
                mirror->TryAdoptReadOnlyMarkdownSyntax(source, {}) == S_FALSE && mirror->GetMarkdownSyntax() == independent,
            "different immutable identity and absent syntax refuse without replacing the target parse");
    Require(mirror->TryAdoptReadOnlyMarkdownSyntax(source, owner) == S_OK, "compatible completed syntax is adopted");
    const auto adopted = mirror->GetMarkdownSyntax();
    const auto staged  = mirror->DebugGetState();
    Require(adopted && adopted != owner && ParsedStorage(*adopted) == ParsedStorage(*owner) && adopted->Revision() == revision &&
                adopted->DocumentIdentity() != owner->DocumentIdentity(),
            "target shares the immutable AST with its own local revision and document namespace");
    Require(staged.layoutReady && staged.preparationAdvances == before.preparationAdvances && staged.scrollOffsetDip == before.scrollOffsetDip &&
                mirror->GetSourceVisualLineRanges(*fixture.controls) == lines && mirror->GetSelection() == selection &&
                mirror->Snapshot().IsSameRevision(source) && mirror->Revision() == revision && ! mirror->CanUndo() && notifications == 0u,
            "adoption preserves ready literal geometry, scroll, selection, source, history and notifications");
    fixture.PublishVisuals();
    const auto after = mirror->DebugGetState();
    Require(after.sourceInkRangeCount == before.sourceInkRangeCount && after.markdownPreparationAdvances == before.markdownPreparationAdvances &&
                after.preparationAdvances == before.preparationAdvances && after.scrollOffsetDip == before.scrollOffsetDip &&
                ! after.sourceInkPreparationPending && fixture.controls->GetFocusControl() == mirror,
            "shared syntax recolors without parser/glyph work or logical focus changes");
    if (! embedded)
    {
        WindowHostBitmapCapture actual;
        Require(fixture.controls->DebugCaptureBitmap(actual) && actual.widthPx == oracle.widthPx && actual.heightPx == oracle.heightPx &&
                    actual.bgraPixels == oracle.bgraPixels,
                "shared AST source ink exactly matches the independent parser pixels");
    }
    TextInputState exported;
    Require(mirror->ExportTextInputState(exported) && exported.text == text && exported.readOnly && exported.caretIndex == selection.caret &&
                exported.selectionAnchorIndex == selection.anchor && notifications == 0u,
            "read-only text export retains exact UTF-16 source ACPs without edit notifications");
    auto simple = fixture.Simple();
    wil::com_ptr_nothrow<ITextProvider> provider;
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(simple.query_to(provider.put()), "shared syntax source TextPattern");
    RequireSucceeded(provider->get_DocumentRange(document.put()), "shared syntax source document range");
    Require(ReadTextRangeText(*document.get(), -1, "shared syntax exact UIA source") == text, "UIA source remains exact after syntax reuse");
    Require(mirror->TryAdoptReadOnlyMarkdownSyntax(source, owner) == S_OK && mirror->GetMarkdownSyntax() == adopted,
            "repeated same-owner adoption is publication-idempotent");
    parser.Clear();
    owner.reset();
    Require(adopted->Source() == text && ! adopted->Nodes().empty(), "target publication outlives the primary parser");
    mirror->SetOnTextChanged({});
    mirror->SetOnSelectionChanged({});
    mirror->SetText(L"**ordinary fallback**");
    fixture.PublishVisuals();
    Require(mirror->GetMarkdownSyntax() && ParsedStorage(*mirror->GetMarkdownSyntax()) != ParsedStorage(*adopted) &&
                mirror->GetMarkdownSyntax()->DocumentIdentity() != adopted->DocumentIdentity() && mirror->DebugGetState().sourceInkRangeCount > 0u,
            "a later unrelated source independently parses with a new identity and full source coloring");
}
void TestRichTextAccessibilityWindowReadOnlyParsedSnapshotAdoption()
{
    ReadOnlyParsedSnapshotAdoption(false);
}
void TestRichTextAccessibilityEmbeddedReadOnlyParsedSnapshotAdoption()
{
    EmbeddedCase([](bool embedded) { ReadOnlyParsedSnapshotAdoption(embedded); });
}
void TestRichTextAccessibilityWindowMarkdownSourceAndRanges()
{
    SourceAndRanges(false, true);
    PendingPreparationGeometry(false, true);
}
void TestRichTextAccessibilityEmbeddedMarkdownSourceAndRanges()
{
    EmbeddedCase([](bool embedded)
    {
        SourceAndRanges(embedded, true);
        PendingPreparationGeometry(embedded, true);
    });
}
wil::com_ptr_nothrow<IRawElementProviderSimple> FindSemanticPart(IRawElementProviderSimple& root, CONTROLTYPEID type, unsigned depth = 0u)
{
    Require(depth < 16u, "semantic provider tree has bounded ownership depth");
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment, child;
    RequireSucceeded(root.QueryInterface(IID_PPV_ARGS(fragment.put())), "semantic fragment interface");
    RequireSucceeded(fragment->Navigate(NavigateDirection_FirstChild, child.put()), "first semantic child");
    while (child)
    {
        wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
        RequireSucceeded(child.query_to(simple.put()), "semantic child simple interface");
        if (ReadProviderLongProperty(*simple.get(), UIA_ControlTypePropertyId, "semantic child role") == type)
            return simple;
        auto nested = FindSemanticPart(*simple.get(), type, depth + 1u);
        if (nested)
            return nested;
        wil::com_ptr_nothrow<IRawElementProviderFragment> next;
        RequireSucceeded(child->Navigate(NavigateDirection_NextSibling, next.put()), "next semantic sibling");
        child = std::move(next);
    }
    return {};
}
UiaTest::ElementId FindClientPart(UiaTest::Client& client, UiaTest::ElementId parent, CONTROLTYPEID type, unsigned depth = 0u)
{
    Require(depth < 16u, "actual client semantic walk is bounded");
    for (const auto child : client.Children(parent))
    {
        const auto owner = client.Navigate(child, UiaTest::Direction::Parent);
        Require(owner && client.Same(*owner, parent), "actual semantic child navigates back to its application-reachable parent");
        if (client.Describe(child).controlType == type)
            return child;
        if (const auto found = FindClientPart(client, child, type, depth + 1u))
            return found;
    }
    return 0u;
}
void RichEditorPresentationAndLinkCues(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    const std::wstring source = L"lead \U0001f600 before [alpha **bold** omega](local) after.\r\n\r\n"
                                L"<a href=\"local\"><u>marked</u> label</a>\r\n\r\n# Heading\r\n\r\n`code`\r\n\r\nlast paragraph";
    fixture.editor->SetText(source);
    // Georgia, drawn below at 16 DIP in frames the frame verifier checks, is rasterized differently for about half a second
    // after its first use on the machine (Testing_Validation.md, "Frame verifier"): it is painted once here, and the frames that
    // use it come at least a second later.
    const auto warmAppearance = fixture.editor->GetAppearance();
    {
        auto georgia            = warmAppearance;
        georgia.bodyFontFamily  = L"Georgia";
        georgia.bodyFontSizeDip = 16.0f;
        fixture.editor->SetAppearance(georgia);
        fixture.Publish();
        fixture.editor->SetAppearance(warmAppearance);
    }
    const uint64_t georgiaWarmedAt = GetTickCount64();
    fixture.Publish();
    auto* editor     = static_cast<RichAccessibilityEditor*>(fixture.editor);
    const auto alpha = source.find(L"alpha"), bold = source.find(L"bold"), marked = source.find(L"marked");
    Require(editor->GetLinkUnderlinePolicy() == RichTextLinkUnderlinePolicy::Always && editor->IsLinkUnderlineVisible(alpha),
            "default presentation preserves persistent link underline");
    Require(! editor->IsLinkUnderlineVisible(alpha - 1u) && ! editor->IsLinkUnderlineVisible(0u),
            "plain source gaps and syntax never inherit the following run's underline");
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto owner = FindEditor(client, client.Root());
    Require(owner && FindClientPart(client, owner, UIA_HyperlinkControlTypeId), "actual client reaches inert hyperlink children");
    const auto initialGeneration = editor->DebugGetState().layoutGeneration;
    editor->SetLinkUnderlinePolicy(RichTextLinkUnderlinePolicy::HoverOrCaret);
    fixture.Publish();
    Require(! editor->IsLinkUnderlineVisible(alpha) && editor->IsLinkUnderlineVisible(marked),
            "hover policy suppresses link decoration while preserving explicit nested underline");
    auto info = client.InspectTextRange(owner, L"alpha", {UIA_UnderlineStyleAttributeId});
    Require(info.attributes[0].number == static_cast<double>(TextDecorationLineStyle_None), "actual client observes inactive link underline None");
    editor->SetSelection({bold + 1u, bold + 1u});
    fixture.Publish();
    Require(editor->IsLinkUnderlineVisible(alpha) && editor->IsLinkUnderlineVisible(bold), "caret inside one style segment decorates the whole semantic link");
    info = client.InspectTextRange(owner, L"alpha", {UIA_UnderlineStyleAttributeId});
    Require(info.attributes[0].number == static_cast<double>(TextDecorationLineStyle_Single), "actual client sees caret-dependent underline");
    editor->SetSelection({0u, 0u});
    fixture.Publish();
    const auto rectangles = editor->GetTextInputRangeRects(*fixture.controls, alpha, alpha + 5u);
    Require(rectangles && ! rectangles->empty(), "prepared source glyph geometry remains available");
    const auto rect  = rectangles->front();
    const auto point = D2D1::Point2F(rect.left + .1f, (rect.top + rect.bottom) * .5f);
    const auto hit   = editor->HitTestTextInputPoint(*fixture.controls, point);
    Require(hit && hit.value() == alpha, "native/embedded glyph hit uses unchanged exact source coordinates");
    static_cast<void>(editor->OnMouseMove(*fixture.controls, point, 0u));
    fixture.Publish();
    Require(editor->IsLinkUnderlineVisible(alpha), "actual glyph hover decorates the whole link");
    info = client.InspectTextRange(owner, L"bold", {UIA_UnderlineStyleAttributeId});
    Require(info.attributes[0].number == static_cast<double>(TextDecorationLineStyle_Single), "actual client sees hover across another style segment");
    const auto viewport = editor->GetTextInputViewportRect();
    Require(viewport.has_value(), "rich text viewport");
    static_cast<void>(editor->OnMouseMove(*fixture.controls, D2D1::Point2F(viewport->right - .1f, point.y), 0u));
    fixture.Publish();
    Require(! editor->IsLinkUnderlineVisible(alpha), "blank space beside a link is not a glyph hover");
    static_cast<void>(editor->OnMouseMove(*fixture.controls, point, 0u));
    static_cast<void>(editor->OnMouseLeave(*fixture.controls));
    fixture.Publish();
    Require(! editor->IsLinkUnderlineVisible(alpha), "pointer leave retires the link cue");
    Require(editor->DebugGetState().layoutGeneration == initialGeneration && editor->GetText() == source && ! editor->CanUndo(),
            "pointer/caret decoration preserves geometry generation, source and history");
    auto palette               = fixture.controls->GetTheme();
    const auto originalPalette = palette;
    palette.highContrast       = true;
    fixture.controls->SetTheme(palette);
    editor->SetFocusModeEnabled(true);
    fixture.Publish();
    Require(editor->IsLinkUnderlineVisible(alpha), "high contrast forces persistent link cues");
    info = client.InspectTextRange(owner, L"alpha", {UIA_UnderlineStyleAttributeId});
    Require(info.attributes[0].number == static_cast<double>(TextDecorationLineStyle_Single), "high contrast UIA agrees with visible link cues");
    fixture.controls->SetTheme(originalPalette);
    auto appearance                           = editor->GetAppearance();
    appearance.drawBorder                     = false;
    appearance.blendWithWindowBackground      = true;
    appearance.maximumTextWidthDip            = 160.0f;
    appearance.paddingDip                     = 12.0f;
    appearance.bodyFontFamily                 = L"Georgia";
    appearance.codeFontFamily                 = L"Consolas";
    appearance.bodyFontSizeDip                = 16.0f;
    appearance.codeFontSizeDip                = 13.5f;
    appearance.lineHeightMultiplier           = 1.65f;
    appearance.headingFontSizeDip[0]          = 34.0f;
    appearance.headingFontSizeDip[1]          = 23.0f;
    appearance.headingLineHeightMultiplier[0] = 1.2f;
    appearance.headingLineHeightMultiplier[1] = 1.3f;
    appearance.useAccentLinkColor             = true;
    auto heldLink                             = FindSemanticPart(*fixture.Simple().get(), UIA_HyperlinkControlTypeId);
    Require(heldLink != nullptr, "hold a reachable hyperlink before typography reflow");
    while (GetTickCount64() - georgiaWarmedAt < 1000u) // a bounded wait, messages pumped: Georgia's first-use window is past
        fixture.Pump();
    editor->SetAppearance(appearance);
    Require(! editor->DebugGetState().layoutReady, "typography/column changes retire old native geometry");
    fixture.Publish();
    Require(ReadProviderLongProperty(*heldLink.get(), UIA_ControlTypePropertyId, "held hyperlink after typography reflow") == UIA_HyperlinkControlTypeId,
            "appearance-only reflow preserves held semantic provider identity");
    const auto column = editor->GetTextInputViewportRect();
    Require(column && std::abs(column->right - column->left - 160.0f) < .01f, "shared viewport owns bounded text width");
    const auto bodyInfo    = client.InspectTextRange(owner, L"lead", {UIA_FontSizeAttributeId, UIA_FontNameAttributeId});
    const auto codeInfo    = client.InspectTextRange(owner, L"code", {UIA_FontSizeAttributeId, UIA_FontNameAttributeId});
    const auto headingInfo = client.InspectTextRange(owner, L"Heading", {UIA_FontSizeAttributeId});
    Require(std::abs(bodyInfo.attributes[0].number - 12.0) < .001 && bodyInfo.attributes[1].text == L"Georgia" &&
                std::abs(codeInfo.attributes[0].number - 10.125) < .001 && codeInfo.attributes[1].text == L"Consolas" &&
                std::abs(headingInfo.attributes[0].number - 25.5) < .001,
            "actual UIA font metrics match body/code/per-level heading options");
    const auto generation = editor->DebugGetState().layoutGeneration;
    const std::array highlights{RichTextSourceHighlight{alpha, 5u, false}, RichTextSourceHighlight{bold, 4u, true}};
    editor->SetSourceHighlights(highlights);
    fixture.Publish();
    Require(editor->GetSourceHighlights().size() == 2u && editor->DebugGetState().layoutGeneration == generation,
            "find highlights and focus paint reuse native geometry");
    auto invalid            = appearance;
    invalid.bodyFontSizeDip = std::numeric_limits<float>::quiet_NaN();
    bool rejected           = editor->TrySetAppearance(invalid) == RichText::SourceResult::InvalidSource;
    Require(rejected && editor->GetAppearance() == appearance, "invalid appearance is atomically rejected");
    const std::array malformed{RichTextSourceHighlight{source.find(L"\U0001f600") + 1u, 1u, false}};
    rejected = editor->TrySetSourceHighlights(malformed) == RichText::SourceResult::InvalidRange;
    Require(rejected && editor->GetSourceHighlights().size() == 2u, "highlight cannot split a UTF-16 scalar");
    editor->SetSelection({alpha, alpha});
    Require(editor->ReplaceSelection(L"!") && editor->GetSourceHighlights().empty(), "source mutation retires all stale highlights");
    Require(editor->Undo() && editor->GetText() == source, "presentation preserves atomic source undo");
    fixture.Publish();
    editor->SetVisible(false);
    fixture.Publish();
    Require(! editor->IsLinkUnderlineVisible(alpha), "hidden editor exposes no stale link cue");
    editor->SetVisible(true);
    fixture.Publish();
    editor->SetViewMode(ViewMode::Source);
    fixture.Publish();
    Require(editor->GetText() == source && ! editor->GetAcknowledgedSemanticDocument(*fixture.controls),
            "source mode preserves exact raw text and retires semantic decoration");
    appearance.colorizeMarkdownSource = true;
    editor->SetAppearance(appearance);
    fixture.Publish();
    Require(client.DocumentText(owner) == source, "actual UIA source stays available before optional ink finishes");
    for (unsigned turn = 0u; editor->DebugGetState().sourceInkRangeCount == 0u && turn < 1024u; ++turn)
        fixture.Publish();
    Require(editor->DebugGetState().sourceInkRangeCount > 0u && client.DocumentText(owner) == source,
            "native/embedded source ink keeps actual UIA text exact, including delimiters and original line endings");
    editor->SetSelection({alpha, alpha + 5u});
    fixture.Publish();
    Require(client.TextSelectionText(owner) == L"alpha" && client.TextCaretPosition(owner) == alpha + 5u && ! editor->CanUndo(),
            "syntax ink never replaces source selection, text-service offsets or history");
}
void TestRichTextAccessibilityWindowPresentationAndLinkCues()
{
    RichEditorPresentationAndLinkCues(false);
}
void TestRichTextAccessibilityEmbeddedPresentationAndLinkCues()
{
    EmbeddedCase(RichEditorPresentationAndLinkCues);
}
void RichEditorSelectionNotifications(bool embedded)
{
    RichAccessibilityFixture fixture(embedded);
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto owner = FindEditor(client, client.Root());
    Require(owner != 0u, "selection callback fixture is application-reachable");
    size_t calls        = 0u;
    bool pointerGesture = false;
    RichText::Selection published{};
    fixture.editor->SetOnSelectionChanged([&]
    {
        ++calls;
        published      = fixture.editor->GetSelection();
        pointerGesture = fixture.editor->IsSelectionGestureActive();
    });
    RequireSucceeded(client.ExecuteTextRangeCommand(owner, L"beta", UiaTest::TextRangeCommand::AddToSelection), "actual client selects source beta");
    const auto detail =
        std::format("UIA source selection callback: calls={}, anchor={}, caret={}, gesture={}", calls, published.anchor, published.caret, pointerGesture);
    Require(calls == 1u && ! pointerGesture && published == RichText::Selection{11u, 15u}, detail.c_str());
    fixture.Publish();
    Require(client.TextSelectionText(owner) == L"beta", "actual client reads source selection after owner snapshot publication");
    RequireSucceeded(client.ExecuteTextRangeCommand(owner, L"beta", UiaTest::TextRangeCommand::AddToSelection), "actual client repeats beta selection");
    Require(calls == 1u, "identical UIA selection does not duplicate consumer notification");
    RequireSucceeded(client.ExecuteTextRangeCommand(owner, L"beta", UiaTest::TextRangeCommand::RemoveFromSelection), "actual client removes source beta");
    Require(calls == 2u && published.anchor == published.caret && ! fixture.editor->CanUndo(),
            "UIA deselection uses canonical publication without changing source history");
    fixture.Publish();
    Require(client.TextSelectionText(owner).empty(), "actual client reads deselection from the published owner snapshot");
}
void TestRichTextAccessibilityWindowSelectionNotifications()
{
    RichEditorSelectionNotifications(false);
}
void TestRichTextAccessibilityEmbeddedSelectionNotifications()
{
    EmbeddedCase(RichEditorSelectionNotifications);
}
void RichEditorAcknowledgementIsPerEditor(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded);
    const std::wstring source = L"inline $x$ formula\r\n\r\nsecond paragraph";
    auto panel                = std::make_unique<Panel>();
    auto* editor              = panel->AddChild<RichAccessibilityEditor>(source);
    editor->SetBounds(D2D1::RectF(0.0f, 0.0f, 440.0f, 120.0f));
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto* preview = panel->AddChild<RichTextEditor>(L"preview");
    preview->SetBounds(D2D1::RectF(0.0f, 130.0f, 440.0f, 230.0f));
    fixture.editor = editor;
    fixture.controls->SetRoot(std::move(panel));
    fixture.controls->SetFocusControl(editor, false);
    fixture.Publish();
    const auto document = editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(document != nullptr, "two-editor owner fixture acknowledges initial semantic geometry");
    const auto math =
        std::find_if(document->Elements().begin(), document->Elements().end(), [](const auto& element) { return element.role == SemanticRole::Math; });
    Require(math != document->Elements().end() && source.substr(math->source.first, math->source.last - math->source.first) == L"$x$",
            "acknowledged semantic math retains exact inline source envelope");
    const auto index = static_cast<size_t>(math - document->Elements().begin());
    editor->SetOnSelectionChanged([&] { preview->SetText(L"pending equation preview"); });
    editor->SetSelection({math->source.first, math->source.first});
    Require(fixture.controls->HasPendingContentPreparation() && editor->GetAcknowledgedSemanticDocument(*fixture.controls) == document &&
                editor->GetSemanticElementBounds(*fixture.controls, index).has_value(),
            "selection-triggered sibling preparation cannot revoke current main semantic geometry or math source");
    const auto ranges = editor->GetTextInputRangeRects(*fixture.controls, 0u, 6u);
    Require(ranges && ! ranges->empty(), "own source geometry stays usable while a sibling is pending");
    Require(editor->OnKeyDown(*fixture.controls, VK_DOWN, 0u) && editor->GetSelection().caret > math->source.first,
            "own prepared vertical navigation remains available during sibling work");
    ControlHost foreign;
    Require(! editor->GetAcknowledgedSemanticDocument(foreign), "foreign host never acknowledges the editor's geometry");
    editor->SetOnSelectionChanged({});
    editor->SetBounds(D2D1::RectF(0.0f, 0.0f, 320.0f, 120.0f));
    Require(! editor->GetAcknowledgedSemanticDocument(*fixture.controls), "own width reflow still rejects stale semantic geometry");
    fixture.Publish();
    editor->SetSelection({0u, 0u});
    Require(editor->ReplaceSelection(L"!") && ! editor->GetAcknowledgedSemanticDocument(*fixture.controls),
            "own source mutation immediately rejects old geometry even when a sibling is also preparing");
    Require(editor->Undo() && editor->GetText() == source && ! editor->GetAcknowledgedSemanticDocument(*fixture.controls),
            "undo retains exact source but still needs own current geometry acknowledgement");
    fixture.Publish();
    Require(editor->GetAcknowledgedSemanticDocument(*fixture.controls) != nullptr, "owner preparation restores acknowledgement without depending on siblings");
}
void TestRichTextAccessibilityWindowAcknowledgementIsPerEditor()
{
    RichEditorAcknowledgementIsPerEditor(false);
}
void TestRichTextAccessibilityEmbeddedAcknowledgementIsPerEditor()
{
    EmbeddedCase(RichEditorAcknowledgementIsPerEditor);
}
void SemanticAttributesAndFormats(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
    const std::wstring source = L"# Head\r\n\r\n**bold &fjlig; \U0001f600** plain *slant* ~~gone~~ `code` [label](#local) **last**\r\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple = fixture.Simple();
    wil::com_ptr_nothrow<ITextProvider> pattern;
    RequireSucceeded(simple.query_to(pattern.put()), "semantic text pattern");
    wil::com_ptr_nothrow<ITextRangeProvider> document;
    RequireSucceeded(pattern->get_DocumentRange(document.put()), "semantic source document range");
    const auto find = [&](std::wstring_view value)
    {
        wil::unique_bstr needle(SysAllocStringLen(value.data(), static_cast<UINT>(value.size())));
        wil::com_ptr_nothrow<ITextRangeProvider> range;
        RequireSucceeded(document->FindText(needle.get(), FALSE, FALSE, range.put()), "find exact formatted source");
        Require(range != nullptr, "expected formatted source found");
        return range;
    };
    auto bold = find(L"bold");
    RequireSucceeded(bold->ExpandToEnclosingUnit(TextUnit_Format), "expand prepared source Format");
    Require(ReadTextRangeText(*bold.get(), -1, "raw Format text") == L"bold &fjlig; \U0001f600", "Format retains full raw entity and supplementary owner");
    VARIANT weight{};
    weight.vt   = VT_I4;
    weight.lVal = 700;
    wil::com_ptr_nothrow<ITextRangeProvider> found;
    RequireSucceeded(document->FindAttribute(UIA_FontWeightAttributeId, weight, FALSE, found.put()), "find bold source attribute");
    Require(found && ReadTextRangeText(*found.get(), -1, "found bold source") == L"bold &fjlig; \U0001f600", "FindAttribute uses exact source spans");
    found.reset();
    RequireSucceeded(document->FindAttribute(UIA_FontWeightAttributeId, weight, TRUE, found.put()), "backward attribute search");
    Require(found && ReadTextRangeText(*found.get(), -1, "last bold source") == L"last", "backward attribute search finds the final matching span");
    weight.vt = VT_BOOL;
    Require(document->FindAttribute(UIA_FontWeightAttributeId, weight, FALSE, found.put()) == E_INVALIDARG && ! found, "attribute type mismatch clears result");
    Require(document->FindAttribute(UIA_AnimationStyleAttributeId, weight, FALSE, found.put()) == UIA_E_NOTSUPPORTED, "unsupported attributes stay explicit");
    auto caret = find(L"bold");
    RequireSucceeded(caret->MoveEndpointByRange(TextPatternRangeEndpoint_End, caret.get(), TextPatternRangeEndpoint_Start), "collapse source Format caret");
    int moved = 0;
    RequireSucceeded(caret->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Format, INT_MAX, &moved), "bounded Format endpoint to source end");
    Require(moved > 0 && ReadTextRangeText(*caret.get(), -1, "Format suffix") == source.substr(source.find(L"bold")),
            "large Format movement reaches exact source end");
    RequireSucceeded(caret->MoveEndpointByUnit(TextPatternRangeEndpoint_Start, TextUnit_Format, INT_MIN, &moved), "bounded Format endpoint to source start");
    Require(moved < 0 && ReadTextRangeText(*caret.get(), -1, "full Format source") == source, "INT_MIN Format movement has no overflow");
    RequireSucceeded(bold->Move(TextUnit_Format, 1, &moved), "next source format run");
    Require(moved == 1 && ReadTextRangeText(*bold.get(), -1, "regular delimiter Format").starts_with(L"** plain *"),
            "Format movement includes hidden syntax as regular source");
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0u, "formatted client reaches source document");
    const auto boldInfo = client.InspectTextRange(editor, L"bold", {UIA_FontWeightAttributeId, UIA_IsItalicAttributeId, UIA_StyleIdAttributeId}, true);
    Require(boldInfo.text == L"bold &fjlig; \U0001f600" && boldInfo.attributes[0].type == VT_I4 && boldInfo.attributes[0].number == 700.0 &&
                boldInfo.attributes[1].type == VT_BOOL && boldInfo.attributes[1].number == 0.0 && boldInfo.attributes[2].number == StyleId_Normal,
            "actual UIA client reads typed style values and raw Format expansion");
    const auto heading = client.InspectTextRange(editor, L"Head", {UIA_StyleIdAttributeId, UIA_FontWeightAttributeId, UIA_FontSizeAttributeId});
    const auto plain   = client.InspectTextRange(editor, L"plain", {UIA_FontSizeAttributeId, UIA_FontNameAttributeId});
    Require(heading.attributes[0].number == StyleId_Heading1 && heading.attributes[1].number == 600.0 &&
                std::abs(heading.attributes[2].number / plain.attributes[0].number - 1.9) < 0.001,
            "heading level, native semibold and point size agree with rendered typography");
    const auto italic = client.InspectTextRange(editor, L"slant", {UIA_IsItalicAttributeId});
    const auto strike = client.InspectTextRange(editor, L"gone", {UIA_StrikethroughStyleAttributeId});
    const auto code   = client.InspectTextRange(editor, L"code", {UIA_FontNameAttributeId});
    const auto link   = client.InspectTextRange(editor, L"label", {UIA_UnderlineStyleAttributeId});
    Require(italic.attributes[0].number == 1.0 && strike.attributes[0].number == static_cast<double>(TextDecorationLineStyle_Single) &&
                ! code.attributes[0].text.empty() && code.attributes[0].text != plain.attributes[1].text &&
                link.attributes[0].number == static_cast<double>(TextDecorationLineStyle_Single),
            "real client observes italic, strike, monospace and link underline");
    const auto all = client.InspectTextRange(editor, {}, {UIA_FontWeightAttributeId, UIA_AnimationStyleAttributeId});
    Require(all.text == source && all.attributes[0].mixed && all.attributes[1].unsupported, "mixed and unsupported UIA sentinels survive actual transport");
    Require(ReadProviderLongProperty(*simple.get(), UIA_ControlTypePropertyId, "source provider stays document") == UIA_DocumentControlTypeId,
            "structured children do not replace the Document text provider");
    fixture.editor->SetViewMode(RichText::ViewMode::Source);
    fixture.Publish();
    const auto sourceInfo = client.InspectTextRange(editor, L"bold", {UIA_FontWeightAttributeId});
    Require(sourceInfo.attributes[0].unsupported && ! fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls),
            "source mode retires semantic attributes without inventing style for raw source pixels");
}
void SemanticFrontMatterDiagnostics(bool embedded)
{
    for (const bool yaml : {true, false})
    {
        RichAccessibilityFixture fixture(embedded, true, true);
        auto* sourceAdapter = static_cast<RichAccessibilityEditor*>(fixture.editor);
        fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        const std::wstring source            = yaml ? L"\ufeff---\r\nkey: value\r\n" : L"\ufeff+++\r\nkey = 'value'\r\n";
        const std::wstring_view expectedHelp = yaml ? L"Missing closing YAML front matter fence." : L"Missing closing TOML front matter fence.";
        const auto fence                     = yaml ? L"---" : L"+++";
        fixture.editor->SetText(source);
        fixture.Publish();
        auto simple   = fixture.Simple();
        auto metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        Require(metadata && ReadProviderStringProperty(*metadata.get(), UIA_HelpTextPropertyId, "metadata diagnostic help") == expectedHelp,
                "native/embedded semantic metadata exposes an actual missing-fence explanation");
        UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
        const auto editor = FindEditor(client, client.Root());
        const auto child  = FindClientPart(client, editor, UIA_GroupControlTypeId);
        Require(child && client.StringProperty(child, UIA_HelpTextPropertyId) == expectedHelp && client.TextRangeFromChild(editor, child) == source,
                "actual native/application-bridged clients reach diagnostic help and the exact raw metadata range");
        const auto closed = source + fence + L"\r\n# Body\r\n";
        fixture.editor->SetText(closed);
        const auto retired = [](IRawElementProviderSimple& element)
        {
            VARIANT value{};
            const auto clear = wil::scope_exit([&] noexcept { VariantClear(&value); });
            return element.GetPropertyValue(UIA_HelpTextPropertyId, &value) == UIA_E_ELEMENTNOTAVAILABLE;
        };
        Require(retired(*metadata.get()), "source change immediately retires the old diagnostic fragment");
        {
            // Query the provider directly before pumping the client/host queue, so
            // asynchronous owner preparation cannot erase this pending-state case.
            wil::com_ptr_nothrow<ITextProvider> text;
            RequireSucceeded(simple.query_to(text.put()), "pending source text provider");
            wil::com_ptr_nothrow<ITextRangeProvider> range;
            RequireSucceeded(text->get_DocumentRange(range.put()), "pending source document range");
            SAFEARRAY* children = nullptr;
            VARIANT font{};
            const auto clear = wil::scope_exit([&] noexcept
            {
                if (children)
                    SafeArrayDestroy(children);
                VariantClear(&font);
            });
            RequireSucceeded(range->GetChildren(&children), "pending semantic children");
            RequireSucceeded(range->GetAttributeValue(UIA_FontNameAttributeId, &font), "pending semantic font");
            wil::com_ptr_nothrow<IUnknown> unsupported;
            RequireSucceeded(UiaGetReservedNotSupportedValue(unsupported.put()), "reserved unsupported attribute");
            Require((! children || ! children->rgsabound[0].cElements) && font.vt == VT_UNKNOWN && font.punkVal == unsupported.get(),
                    "pending source withdraws semantic children and formatting without rebuilding a snapshot on the input path");
        }
        UiaTest::ElementInfo retiredInfo;
        Require(client.TryDescribe(child, retiredInfo) == UIA_E_ELEMENTNOTAVAILABLE, "actual foreign UIA queries reject an older metadata epoch");
        fixture.Publish();
        const auto replacement = FindClientPart(client, editor, UIA_GroupControlTypeId);
        Require(replacement && client.StringProperty(replacement, UIA_HelpTextPropertyId) == L"Invoke or press F2 to edit exact source." &&
                    fixture.editor->GetMarkdownSyntax()->Diagnostics().empty() && fixture.editor->GetText() == closed && ! fixture.editor->CanUndo(),
                "closing metadata replaces its diagnostic with source-entry help without rewriting source or fabricating history");
        metadata        = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        const auto held = fixture.editor->GetSemanticDocument();
        fixture.editor->SetViewMode(RichText::ViewMode::Source);
        Require(retired(*metadata.get()), "presentation retirement invalidates semantic fragments before publication");
        fixture.editor->SetViewMode(RichText::ViewMode::Rich);
        fixture.Publish();
        Require(fixture.editor->GetSemanticDocument() == held && retired(*metadata.get()),
                "reusing an unchanged CPU document cannot resurrect a fragment from an older presentation epoch");
        metadata         = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        const auto value = closed.find(L"value");
        fixture.editor->SetSelection({value, value + 5u});
        Require(fixture.editor->ReplaceSelection(L"changed") && retired(*metadata.get()),
                "ordinary source transactions retire semantic fragments without waiting for glyph preparation");
        fixture.Publish();
        metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        Require(fixture.editor->Undo() && fixture.editor->GetText() == closed && retired(*metadata.get()),
                "undo also retires the previous semantic epoch immediately");
        fixture.Publish();
        metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        TextInputState entry;
        Require(sourceAdapter->ExportTextInputState(entry), "export metadata source for a synthetic input-service preview");
        const bool canRedo         = fixture.editor->CanRedo();
        entry.selectionAnchorIndex = entry.caretIndex = 0u;
        Require(sourceAdapter->ImportTextInputState(*fixture.controls, entry, false) && ! retired(*metadata.get()),
                "selection-only service imports preserve a current semantic identity");
        auto preview = entry;
        preview.text.replace(value, 5u, L"preview");
        Require(sourceAdapter->ImportTextInputState(*fixture.controls, preview, false) && retired(*metadata.get()),
                "non-notifying input-service previews retire semantic source without a text-change delegate");
        Require(sourceAdapter->ImportTextInputState(*fixture.controls, entry, false) && fixture.editor->GetText() == closed &&
                    fixture.editor->CanRedo() == canRedo,
                "preview cancellation restores exact metadata and preserves redo");
        fixture.Publish();
        metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
        sourceAdapter->RebindForTest(nullptr);
        Require(retired(*metadata.get()), "host retirement invalidates fragments even before another snapshot is built");
        sourceAdapter->RebindForTest(fixture.controls);
        fixture.Publish();
        Require(retired(*metadata.get()), "same-host rebinding cannot resurrect an older semantic epoch");
    }
}
wil::com_ptr_nothrow<IRawElementProviderSimple> FindNamedSemanticPart(IRawElementProviderSimple& root,
                                                                      std::wstring_view name,
                                                                      unsigned depth     = 0u,
                                                                      CONTROLTYPEID type = 0)
{
    Require(depth < 24u, "named semantic provider walk is bounded");
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment, child;
    RequireSucceeded(root.QueryInterface(IID_PPV_ARGS(fragment.put())), "named semantic fragment");
    RequireSucceeded(fragment->Navigate(NavigateDirection_FirstChild, child.put()), "named first child");
    while (child)
    {
        wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
        RequireSucceeded(child.query_to(simple.put()), "named child simple");
        if (ReadProviderStringProperty(*simple.get(), UIA_NamePropertyId, "named semantic part") == name &&
            (! type || ReadProviderLongProperty(*simple.get(), UIA_ControlTypePropertyId, "named semantic part type") == type))
            return simple;
        auto nested = FindNamedSemanticPart(*simple.get(), name, depth + 1u, type);
        if (nested)
            return nested;
        wil::com_ptr_nothrow<IRawElementProviderFragment> next;
        RequireSucceeded(child->Navigate(NavigateDirection_NextSibling, next.put()), "named next sibling");
        child = std::move(next);
    }
    return {};
}
void SemanticDiagramAlternatives(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true, 800);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"```mermaid\ngraph TD;A[\"Unicode \u03b2\"]-->B\n```\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple = fixture.Simple();
    auto image  = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(image != nullptr, "both hosts expose a native diagram Image child after geometry acknowledgement");
    const auto name = ReadProviderStringProperty(*image.get(), UIA_NamePropertyId, "diagram alternative");
    Require(name.starts_with(L"Flowchart,") && name.find(L"Unicode \u03b2") != std::wstring::npos && name.find(L"Connections:") != std::wstring::npos,
            "diagram alternative describes Unicode labels and graph relationships");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text->RangeFromChild(image.get(), range.put()), "native diagram source range");
    Require(ReadTextRangeText(*range.get(), -1, "diagram exact raw fence") == source, "diagram UIA child owns the complete exact original fence");
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    RequireSucceeded(image.query_to(fragment.put()), "diagram fragment");
    UiaRect bounds{};
    RequireSucceeded(fragment->get_BoundingRectangle(&bounds), "diagram measured bounds");
    Require(bounds.width > 0.0 && bounds.height > 0.0, "native diagram UIA bounds are measured geometry");
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    const auto actual = FindClientPart(client, editor, UIA_ImageControlTypeId);
    Require(actual && client.TextRangeFromChild(editor, actual) == source, "actual native/application-bridged clients read original source behind the graphic");
    fixture.editor->SetText(source + L"tail\n");
    wil::unique_variant retired;
    Require(image->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "source changes immediately retire old native image providers");
    fixture.Publish();
    image = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(image != nullptr, "a replacement graph exposes a new live provider");
    fixture.editor->SetMarkdownRenderingEnabled(false);
    Require(image->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "presentation withdrawal retires native graphic providers");
    fixture.editor->SetMarkdownRenderingEnabled(true);
    fixture.Publish();
    Require(image->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "restoring presentation cannot resurrect an old graphic provider");
    const std::wstring sequence = L"```mermaid\nsequenceDiagram\nparticipant A as Alpha\nparticipant B as Beta\nA->>B: hello\nB-->>A: reply\n```\n";
    fixture.editor->SetText(sequence);
    fixture.Publish();
    const auto sequenceImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(sequenceImage != nullptr, "sequence is exposed as an acknowledged native image provider");
    const auto sequenceName = ReadProviderStringProperty(*sequenceImage.get(), UIA_NamePropertyId, "sequence alternative");
    Require(sequenceName.starts_with(L"Sequence diagram") && sequenceName.find(L"Alpha") != std::wstring::npos &&
                sequenceName.find(L"Beta") != std::wstring::npos && sequenceName.find(L"hello") != std::wstring::npos &&
                sequenceName.find(L"reply") != std::wstring::npos && sequenceName.find(L"reply") > sequenceName.find(L"hello"),
            "sequence provider exposes participants and message order");
    wil::com_ptr_nothrow<ITextRangeProvider> sequenceRange;
    RequireSucceeded(text->RangeFromChild(sequenceImage.get(), sequenceRange.put()), "sequence source range");
    Require(ReadTextRangeText(*sequenceRange.get(), -1, "sequence exact raw fence") == sequence, "sequence UIA range owns the original fence");
    const std::wstring pie = L"```mermaid\npie title Inventory\n\"One\": 25\n\"Three\": 75\n```\n";
    fixture.editor->SetText(pie);
    fixture.Publish();
    const auto pieImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(pieImage != nullptr, "pie is exposed as an acknowledged native image provider");
    const auto pieName = ReadProviderStringProperty(*pieImage.get(), UIA_NamePropertyId, "pie alternative");
    Require(pieName.starts_with(L"Pie chart: Inventory") && pieName.find(L"One: 25") != std::wstring::npos && pieName.find(L"Three: 75") != std::wstring::npos,
            "pie provider exposes the title and source values");
    wil::com_ptr_nothrow<ITextRangeProvider> pieRange;
    RequireSucceeded(text->RangeFromChild(pieImage.get(), pieRange.put()), "pie source range");
    Require(ReadTextRangeText(*pieRange.get(), -1, "pie exact raw fence") == pie, "pie UIA range owns the original fence");
    const std::wstring er = L"```mermaid\nerDiagram\nCUSTOMER ||--o{ ORDER : places\n```\n";
    fixture.editor->SetText(er);
    fixture.Publish();
    const auto erImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(erImage != nullptr, "ER diagram is exposed as an acknowledged native image provider");
    const auto erName = ReadProviderStringProperty(*erImage.get(), UIA_NamePropertyId, "ER alternative");
    Require(erName.starts_with(L"Entity relationship diagram") && erName.find(L"CUSTOMER [1]") != std::wstring::npos &&
                erName.find(L"ORDER [0..*]") != std::wstring::npos,
            "ER provider exposes entity multiplicities");
    wil::com_ptr_nothrow<ITextRangeProvider> erRange;
    RequireSucceeded(text->RangeFromChild(erImage.get(), erRange.put()), "ER source range");
    Require(ReadTextRangeText(*erRange.get(), -1, "ER exact raw fence") == er, "ER UIA range owns the original fence");
    const std::wstring gantt = L"```mermaid\ngantt\ntitle Release\nsection Build\nCompile : 2024-02-27, 3d\n```\n";
    fixture.editor->SetText(gantt);
    fixture.Publish();
    const auto ganttImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(ganttImage != nullptr, "Gantt chart is exposed as an acknowledged native image provider");
    const auto ganttName = ReadProviderStringProperty(*ganttImage.get(), UIA_NamePropertyId, "Gantt alternative");
    Require(ganttName.starts_with(L"Gantt chart: Release") && ganttName.find(L"Build / Compile: 2024-02-27, 3d") != std::wstring::npos,
            "Gantt provider exposes section and source dates");
    wil::com_ptr_nothrow<ITextRangeProvider> ganttRange;
    RequireSucceeded(text->RangeFromChild(ganttImage.get(), ganttRange.put()), "Gantt source range");
    Require(ReadTextRangeText(*ganttRange.get(), -1, "Gantt exact raw fence") == gantt, "Gantt UIA range owns the original fence");
    const std::wstring mind = L"```mermaid\nmindmap\n  root((Central))\n    First\n      Leaf\n    Second\n```\n";
    fixture.editor->SetText(mind);
    fixture.Publish();
    const auto mindImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(mindImage != nullptr, "Mind map is exposed as an acknowledged native image provider");
    const auto mindName = ReadProviderStringProperty(*mindImage.get(), UIA_NamePropertyId, "Mind map alternative");
    Require(mindName.starts_with(L"Mind map. Nodes: ") && mindName.find(L"Central") != std::wstring::npos && mindName.find(L"Leaf") != std::wstring::npos &&
                mindName.find(L"Second") != std::wstring::npos,
            "Mind map provider exposes hierarchy labels");
    wil::com_ptr_nothrow<ITextRangeProvider> mindRange;
    RequireSucceeded(text->RangeFromChild(mindImage.get(), mindRange.put()), "Mind map source range");
    Require(ReadTextRangeText(*mindRange.get(), -1, "Mind map exact raw fence") == mind, "Mind map UIA range owns the original fence");
    const std::wstring mathFence = L"```math\n\\frac{1}{2}\n```\n";
    fixture.editor->SetText(mathFence);
    fixture.Publish();
    const auto mathImage = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(mathImage != nullptr, "display math fence exposes its native image provider");
    const auto mathName = ReadProviderStringProperty(*mathImage.get(), UIA_NamePropertyId, "display math alternative");
    Require(mathName.find(L"\\frac{1}{2}") != std::wstring::npos, "display math alternative retains authored TeX");
    wil::com_ptr_nothrow<ITextRangeProvider> mathRange;
    RequireSucceeded(text->RangeFromChild(mathImage.get(), mathRange.put()), "display math fence source range");
    Require(ReadTextRangeText(*mathRange.get(), -1, "display math fence exact source") == mathFence, "display math UIA range owns the complete original fence");

    RichAccessibilityFixture narrow(embedded, true, true, 320);
    narrow.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring compactSource = L"```mermaid\ngraph TD;A\n```\n";
    narrow.editor->SetText(compactSource + L"\n" + gantt);
    narrow.Publish();
    const auto narrowText = TextProvider(narrow);
    const auto thinGantt  = FindNamedSemanticPart(*narrow.Simple().get(), ganttName, 0u, UIA_ImageControlTypeId);
    Require(thinGantt != nullptr, "the fitted timeline retains its Image provider and authored alternative in the narrow pane");
    wil::com_ptr_nothrow<ITextRangeProvider> fittedGanttRange;
    RequireSucceeded(narrowText->RangeFromChild(thinGantt.get(), fittedGanttRange.put()), "fitted Gantt source range");
    Require(ReadTextRangeText(*fittedGanttRange.get(), -1, "fitted Gantt source") == gantt,
            "fitting preserves the timeline's exact source fence for assistive clients");

    // Exceed the intrinsic geometry budget with wide ranks at admitted typography.
    auto appearance            = narrow.editor->GetAppearance();
    appearance.bodyFontSizeDip = 512.0f;
    narrow.editor->SetAppearance(appearance);
    const auto oversized = L"```mermaid\n" + SemanticDiagramTests::LayoutCapacityBody() + L"\n```\n";
    const auto combined  = compactSource + L"\n" + oversized;
    narrow.editor->SetText(combined);
    narrow.Publish();
    const auto narrowRoot = narrow.Simple();
    const auto smallImage = FindSemanticPart(*narrowRoot.get(), UIA_ImageControlTypeId);
    Require(smallImage && ReadProviderStringProperty(*smallImage.get(), UIA_NamePropertyId, "narrow graph alternative").starts_with(L"Flowchart,"),
            "a fitting graph remains native when the adjacent graph exceeds the intrinsic budget");
    wil::com_ptr_nothrow<ITextRangeProvider> smallRange, fullRange;
    RequireSucceeded(narrowText->RangeFromChild(smallImage.get(), smallRange.put()), "narrow fitting graph source");
    Require(ReadTextRangeText(*smallRange.get(), -1, "narrow fitting graph source") == compactSource, "the retained graphic owns its exact source fence");
    RequireSucceeded(narrowText->get_DocumentRange(fullRange.put()), "narrow complete source");
    Require(ReadTextRangeText(*fullRange.get(), -1, "narrow complete source") == combined && narrow.editor->GetText() == combined,
            "capacity fallback preserves both complete fences and the surrounding source exactly");
    const auto narrowDocument = narrow.editor->GetAcknowledgedSemanticDocument(*narrow.controls);
    Require(narrowDocument && std::ranges::count(narrowDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role) == 1 &&
                narrowDocument->Diagnostics().size() == 1u && narrowDocument->Diagnostics().front().kind == SemanticDiagnosticKind::DiagramCapacity &&
                narrowDocument->Diagnostics().front().source.first == compactSource.size() + 1u,
            "capacity fallback belongs to the oversized graph while the fitting diagram remains native");
}
void SemanticMathLiteralFallback(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const auto verify = [&](const std::wstring& source,
                            std::wstring_view expression,
                            std::wstring_view helpText,
                            std::wstring_view linkTitle,
                            SemanticDiagnosticKind expectedDiagnostic)
    {
        fixture.editor->SetText(source);
        fixture.Publish();
        auto simple = fixture.Simple();
        auto math   = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
        Require(math != nullptr, "literal math has an Image child");
        const auto actualType = ReadProviderLongProperty(*math.get(), UIA_ControlTypePropertyId, "literal math UIA control type");
        const auto actualName = ReadProviderStringProperty(*math.get(), UIA_NamePropertyId, "literal math UIA name");
        const auto actualHelp = ReadProviderStringProperty(*math.get(), UIA_HelpTextPropertyId, "literal math UIA help");
        if (actualType != UIA_ImageControlTypeId || actualName != expression || actualHelp != helpText)
        {
            std::wcerr << L"literal math provider actual type=";
            std::wcerr << actualType;
            std::wcerr << L" name=";
            std::wcerr << std::wstring_view(actualName).substr(0u, 120u);
            std::wcerr << L" help=";
            std::wcerr << actualHelp;
            std::wcerr << L" expected help=";
            std::wcerr << helpText;
            std::wcerr << L'\n';
        }
        Require(actualType == UIA_ImageControlTypeId, "literal math retains its Image role");
        Require(actualName == expression, "literal math retains its TeX interior name");
        Require(actualHelp == helpText, "literal math retains failure-specific help text");
        const auto delimiter = source.find(expression);
        Require(delimiter != std::wstring::npos, "literal math source has the expected TeX interior");
        const auto delimiterUnits = delimiter >= 2u && source[delimiter - 1u] == L'$' && source[delimiter - 2u] == L'$' ? 4u : 2u;
        const auto semantic       = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(semantic && std::ranges::any_of(semantic->Elements(),
                                                [&](const auto& element)
        {
            return element.role == SemanticRole::Math && element.name == expression &&
                   element.source.last - element.source.first == expression.size() + delimiterUnits;
        }),
                "literal math remains a semantic Math element over its complete source envelope");
        const MarkdownRange expectedRange{delimiter - delimiterUnits / 2u, delimiter + expression.size() + delimiterUnits / 2u};
        Require(std::ranges::any_of(semantic->Diagnostics(),
                                    [&](const auto& diagnostic) { return diagnostic.kind == expectedDiagnostic && diagnostic.source == expectedRange; }),
                "literal math HelpText agrees with its independently expected diagnostic kind and exact source owner");
        auto text = TextProvider(fixture);
        wil::com_ptr_nothrow<ITextRangeProvider> raw;
        RequireSucceeded(text->RangeFromChild(math.get(), raw.put()), "literal math exact raw source range");
        Require(ReadTextRangeText(*raw.get(), -1, "literal math source") == source.substr(delimiter - delimiterUnits / 2u, expression.size() + delimiterUnits),
                "UIA Math child exposes the exact original delimiters and TeX source");
        wil::com_ptr_nothrow<ITextRangeProvider> whole;
        RequireSucceeded(text->get_DocumentRange(whole.put()), "literal math full source range");
        Require(ReadTextRangeText(*whole.get(), -1, "literal math full document") == source,
                "literal math fallback leaves complete raw document text unchanged");
        auto link = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
        Require(link && ReadProviderStringProperty(*link.get(), UIA_HelpTextPropertyId, "adjacent link title") == linkTitle,
                "math fallback leaves an adjacent Markdown link title unchanged");
    };

    const std::wstring unsupportedExpression = L"\\unknown{x}";
    const std::wstring unsupportedSource     = L"before $" + unsupportedExpression + L"$ and [link](https://example.test \"original title\") after\r\n";
    verify(unsupportedSource,
           unsupportedExpression,
           L"Unsupported native equation. Exact source is preserved.",
           L"original title",
           SemanticDiagnosticKind::UnsupportedMath);

    const std::wstring capacityExpression = L"\\text{" + std::wstring(1400u, L'm') + L"}";
    const std::wstring capacitySource     = L"before $" + capacityExpression + L"$ after [link](https://example.test \"capacity title\")\r\n";
    auto appearance                       = fixture.editor->GetAppearance();
    appearance.bodyFontSizeDip            = 96.f;
    fixture.editor->SetAppearance(appearance);
    verify(capacitySource,
           capacityExpression,
           L"Equation exceeds native object capacity. Exact source is preserved.",
           L"capacity title",
           SemanticDiagnosticKind::MathCapacity);
}
void SemanticAccessibilityLabels(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"before $\\unknown{x}$ and [link](https://example.test \"Authored title\") after\r\n";
    fixture.editor->SetText(source);
    Require(fixture.editor->ReplaceSelection(L"x") && fixture.editor->Undo(), "localized UIA fixture retains redo history");
    fixture.editor->SetSelection({5u, 2u});
    fixture.Publish();
    auto simple   = fixture.Simple();
    auto original = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(original != nullptr, "localized UIA fixture has a source-bearing math child");
    const auto held      = fixture.editor->GetSemanticDocument();
    const auto revision  = fixture.editor->Revision();
    const auto selection = fixture.editor->GetSelection();
    const auto focus     = fixture.controls->GetFocusControl();
    unsigned changes{};
    fixture.editor->SetOnTextChanged([&] { ++changes; });
    const std::array entries{AccessibilityTextOverride{AccessibilityTextId::UnsupportedEquation, L"Équation non prise en charge; source conservée."},
                             AccessibilityTextOverride{AccessibilityTextId::ExitSource, L"Quitter la source exacte avec Échap."}};
    const auto labels = std::make_shared<const AccessibilityLabels>(entries);
    if (embedded)
        Require(! fixture.view.NeedsPreparation(), "localized embedded view is settled before changing labels");
    fixture.editor->SetAccessibilityLabels(labels);
    if (embedded)
        Require(fixture.view.NeedsPreparation(), "changing labels schedules embedded semantic preparation");
    wil::unique_variant retired;
    Require(original->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "changing labels immediately withdraws an older semantic provider");
    Require(fixture.editor->GetAccessibilityLabels() == labels && fixture.editor->GetText() == source && fixture.editor->Revision() == revision &&
                fixture.editor->GetSelection() == selection && fixture.editor->CanRedo() && ! fixture.editor->CanUndo() && changes == 0u &&
                fixture.controls->GetFocusControl() == focus,
            "localization preserves exact source, directional selection, redo, notifications and focus");
    fixture.Publish();
    auto math = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(math && ReadProviderStringProperty(*math.get(), UIA_NamePropertyId, "localized math name") == L"\\unknown{x}" &&
                ReadProviderStringProperty(*math.get(), UIA_HelpTextPropertyId, "localized math help") == entries[0u].text,
            "UIA uses localized library help while the authored equation name remains exact");
    auto link = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
    Require(link && ReadProviderStringProperty(*link.get(), UIA_HelpTextPropertyId, "authored link help") == L"Authored title",
            "localization cannot replace an authored link title");
    const auto localized = fixture.editor->GetSemanticDocument();
    if (embedded)
        Require(! fixture.view.NeedsPreparation(), "localized embedded view is settled after publication");
    fixture.editor->SetAccessibilityLabels(labels);
    if (embedded)
        Require(! fixture.view.NeedsPreparation(), "reusing the same label identity does not reschedule preparation");
    Require(fixture.editor->GetSemanticDocument() == localized &&
                ReadProviderStringProperty(*math.get(), UIA_HelpTextPropertyId, "unchanged dictionary help") == entries[0u].text,
            "setting the same immutable dictionary keeps the current semantic identity");
    wil::com_ptr_nothrow<IUnknown> pattern;
    RequireSucceeded(math->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "localized source-entry pattern");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())), "localized math offers source entry");
    RequireSucceeded(invoke->Invoke(), "enter localized equation source");
    fixture.Publish();
    auto raw = FindNamedSemanticPart(*simple.get(), L"$\\unknown{x}$");
    Require(raw && ReadProviderStringProperty(*raw.get(), UIA_HelpTextPropertyId, "localized source-exit help") == entries[1u].text,
            "the source-exit hint uses the immutable document dictionary");
    const auto region = fixture.editor->GetSemanticSourceRegion();
    fixture.editor->SetAccessibilityLabels(nullptr);
    Require(raw->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE && fixture.editor->GetSemanticSourceRegion() == region &&
                fixture.editor->GetText() == source && fixture.editor->Revision() == revision && fixture.editor->CanRedo() && changes == 0u,
            "restoring default labels retires old UIA while preserving source editing and history");
    fixture.Publish();
    raw = FindNamedSemanticPart(*simple.get(), L"$\\unknown{x}$");
    Require(raw &&
                ReadProviderStringProperty(*raw.get(), UIA_HelpTextPropertyId, "default source-exit help") ==
                    AccessibilityLabels::Default(AccessibilityTextId::ExitSource) &&
                held && ! held->AccessibilityLabelSet() && localized->AccessibilityLabelSet() == labels,
            "default hints are restored and held publications retain their own label lifetime");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> whole;
    RequireSucceeded(text->get_DocumentRange(whole.put()), "localized full source range");
    Require(ReadTextRangeText(*whole.get(), -1, "localized document text") == source, "UIA text retains exact source independently of help localization");
}
void SemanticPaperHeading(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"before [link](https://example.test) after\r\n";
    fixture.editor->SetText(source);
    auto appearance  = fixture.editor->GetAppearance();
    appearance.paper = PaperLayout{.widthDip = 400.f, .heightDip = 500.f, .leftDip = 20.f, .topDip = 20.f, .rightDip = 20.f, .bottomDip = 20.f};
    fixture.editor->SetAppearance(appearance);
    fixture.Publish();
    auto simple = fixture.Simple();
    // The heading arrives, is replaced by another object, and goes.
    for (const auto* title : {L"First", L"Second", static_cast<const wchar_t*>(nullptr)})
    {
        auto link = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
        Require(link && ReadProviderStringProperty(*link.get(), UIA_NamePropertyId, "paper link name") == L"link",
                "the paper heading fixture has a current link child");
        std::shared_ptr<PaperHeading> heading;
        if (title)
        {
            heading        = std::make_shared<PaperHeading>();
            heading->title = title;
        }
        appearance.paperHeading = heading;
        fixture.editor->SetAppearance(appearance);
        wil::unique_variant retired;
        Require(link->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
                "changing the paper heading immediately withdraws an older semantic provider");
        Require(fixture.editor->GetText() == source, "the paper heading never changes the source");
        fixture.Publish();
    }
}
void SemanticDecodedImages(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    if (fixture.window)
    {
        const auto scale = fixture.controls->GetDpi() / 96.f;
        Require(
            SetWindowPos(
                fixture.Hwnd(), nullptr, 0, 0, static_cast<int>(640.f * scale), static_cast<int>(320.f * scale), SWP_NOMOVE | SWP_NOACTIVATE | SWP_NOZORDER) !=
                FALSE,
            "decoded image UIA fixture viewport");
    }
    fixture.editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    const std::wstring source = L"![\u6771\U0001f600](image.png)";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple = fixture.Simple();
    auto old    = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(old != nullptr, "image alternative is accessible before decoding");
    std::vector<RichImageRequest> requests(0u);
    fixture.editor->TakePendingImageRequests(requests);
    Require(requests.size() == 1u && fixture.editor->CompleteImageRequest(requests[0], RichImageResourceTests::Picture()),
            "UIA fixture accepts current decoded pixels");
    wil::unique_variant retired;
    Require(old->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "image geometry publication retires old fragments at the same source revision");
    fixture.Publish();
    auto image = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    Require(image && ReadProviderStringProperty(*image.get(), UIA_NamePropertyId, "decoded image alternative") == L"\u6771\U0001f600",
            "decoded image keeps its Unicode accessible alternative");
    wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
    RequireSucceeded(image.query_to(fragment.put()), "decoded image fragment");
    UiaRect bounds{};
    RequireSucceeded(fragment->get_BoundingRectangle(&bounds), "decoded image measured UIA bounds");
    const auto scale = fixture.controls->GetDpi() / 96.0;
    Require(std::abs(bounds.width - 96.0 * scale) < 0.25 && std::abs(bounds.height - 64.0 * scale) < 0.25,
            "UIA reports actual image pixels instead of alt glyph or full line-cell dimensions");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text->RangeFromChild(image.get(), range.put()), "decoded image exact source range");
    Require(ReadTextRangeText(*range.get(), -1, "decoded image raw syntax") == source, "image text ranges retain exact Markdown source");
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    const auto actual = FindClientPart(client, editor, UIA_ImageControlTypeId);
    Require(actual && client.TextRangeFromChild(editor, actual) == source,
            "actual native and application-bridged UIA clients retain source behind decoded pixels");
    fixture.editor->SetText(source + L" tail");
    Require(image->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "source change retires decoded-image children immediately");
}
void SemanticObjectSourceEditing(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring fence = L"```mermaid\r\ngraph TD;A-->B\r\n```\r\n";
    const auto source        = fence + L"\r\nafter **bold**\r\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple = fixture.Simple();
    auto image  = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    wil::com_ptr_nothrow<IUnknown> pattern;
    RequireSucceeded(image->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "diagram source-edit Invoke pattern");
    Require(pattern != nullptr, "source-bearing diagram advertises exact source entry");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    RequireSucceeded(pattern.query_to(invoke.put()), "diagram source-entry action");
    const auto revision    = fixture.editor->Revision();
    auto* focus            = fixture.controls->GetFocusControl();
    std::atomic<bool> done = false;
    HRESULT dispatched     = E_FAIL;
    std::jthread worker([&]
    {
        dispatched = invoke->Invoke();
        done.store(true, std::memory_order_release);
    });
    const auto deadline = GetTickCount64() + 12000u;
    while (! done.load(std::memory_order_acquire) && GetTickCount64() < deadline)
    {
        fixture.Pump();
        Sleep(1u);
    }
    Require(done.load(std::memory_order_acquire), "source Invoke owner dispatch completes within the independent deadline");
    worker.join();
    Require(dispatched == (embedded ? RPC_E_WRONG_THREAD : S_OK),
            "native source actions dispatch to their owner; embedded actions reject foreign-thread mutation");
    if (embedded)
        RequireSucceeded(invoke->Invoke(), "owner-thread embedded source entry");
    Require(fixture.editor->GetSemanticSourceRegion() && fixture.editor->GetText() == source && fixture.editor->Revision() == revision &&
                ! fixture.editor->CanUndo() && fixture.controls->GetFocusControl() == focus,
            "source Invoke changes presentation without source/history or focus mutation");
    wil::unique_variant retired;
    Require(image->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE && invoke->Invoke() == UIA_E_ELEMENTNOTAVAILABLE,
            "entry immediately retires old semantic providers before new geometry or a new snapshot is published");
    fixture.Publish();
    auto raw = FindNamedSemanticPart(*simple.get(), fence);
    Require(raw != nullptr, "active source editor has an independently reachable named semantic child");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    RequireSucceeded(text->RangeFromChild(raw.get(), range.put()), "raw object source range");
    Require(ReadTextRangeText(*range.get(), -1, "raw source object text") == fence, "raw source UIA range includes exact fences and CRLF");
    pattern.reset();
    RequireSucceeded(raw->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "raw editor finish Invoke pattern");
    Require(pattern != nullptr, "the active source child advertises a reverse presentation action");
    invoke.reset();
    RequireSucceeded(pattern.query_to(invoke.put()), "raw editor finish action");
    fixture.editor->SetEnabled(false);
    fixture.Publish();
    Require(invoke->Invoke() == UIA_E_ELEMENTNOTENABLED, "disabled raw source actions cannot mutate owner presentation");
    fixture.editor->SetEnabled(true);
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    RequireSucceeded(invoke->Invoke(), "read-only source inspection can finish through UIA");
    Require(! fixture.editor->GetSemanticSourceRegion() && fixture.editor->GetText() == source && ! fixture.editor->CanUndo() &&
                raw->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "finishing source inspection retires its raw provider without rewriting source");
    fixture.Publish();
    image = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
    pattern.reset();
    RequireSucceeded(image->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "restored image source pattern");
    invoke.reset();
    RequireSucceeded(pattern.query_to(invoke.put()), "restored image source action");
    RequireSucceeded(invoke->Invoke(), "enabled read-only image permits source inspection");
    fixture.Publish();
    raw           = FindNamedSemanticPart(*simple.get(), fence);
    auto* adapter = static_cast<RichAccessibilityEditor*>(fixture.editor);
    adapter->RebindForTest(nullptr);
    Require(raw->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "detachment immediately retires a source editor provider");
    adapter->RebindForTest(fixture.controls);
    fixture.Publish();
    Require(raw->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "rebinding cannot resurrect old source presentation providers");
}
void SemanticInlineMathSourceEditing(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    fixture.editor->SetText(L"before **bold $x$ after** end");
    fixture.Publish();
    auto simple = fixture.Simple();
    auto math   = FindNamedSemanticPart(*simple.get(), L"x");
    Require(math != nullptr, "inline math exposes a semantic provider");
    wil::com_ptr_nothrow<IUnknown> pattern;
    RequireSucceeded(math->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "inline math source Invoke pattern");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())), "inline math has an invoke action");
    const auto revision = fixture.editor->Revision();
    RequireSucceeded(invoke->Invoke(), "UIA enters inline math source");
    wil::unique_variant retired;
    Require(math->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "inline source entry retires the original provider");
    fixture.Publish();
    auto raw = FindNamedSemanticPart(*simple.get(), L"$x$");
    Require(raw != nullptr && fixture.editor->GetSemanticSourceRegion()->kind == MarkdownSourceRegionKind::Inline,
            "UIA source editor exposes the exact inline envelope");
    pattern.reset();
    RequireSucceeded(raw->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "inline source exit pattern");
    invoke.reset();
    Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())), "inline source offers a reverse action");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    Require(! fixture.editor->ReplaceSelection(L"x"), "read-only inline inspection cannot edit source");
    RequireSucceeded(invoke->Invoke(), "read-only inline source inspection can exit");
    Require(! fixture.editor->GetSemanticSourceRegion() && fixture.editor->Revision() == revision && ! fixture.editor->CanUndo(),
            "UIA entry and exit do not edit source or history");
    fixture.Publish();
    math = FindNamedSemanticPart(*simple.get(), L"x");
    pattern.reset();
    RequireSucceeded(math->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "read-only math source pattern");
    invoke.reset();
    Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())), "read-only math source action");
    RequireSucceeded(invoke->Invoke(), "read-only math permits source inspection");
    fixture.Publish();
    raw = FindNamedSemanticPart(*simple.get(), L"$x$");
    Require(raw != nullptr, "read-only inline source is published");
    auto* adapter = static_cast<RichAccessibilityEditor*>(fixture.editor);
    adapter->RebindForTest(nullptr);
    Require(raw->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "detaching retires the active inline source provider");
    adapter->RebindForTest(fixture.controls);
}
void SemanticInlineLinkImageSourceEditing(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    unsigned activations = 0u;
    fixture.editor->SetOnLinkActivated([&](const RichTextLinkActivation&) { ++activations; });
    for (const auto& example : {std::pair{std::wstring_view(L"[label](https://example.invalid)"), MarkdownInlineSourceKind::Link},
                                std::pair{std::wstring_view(L"![alt](picture.png)"), MarkdownInlineSourceKind::Image}})
    {
        std::wstring source(L"before **left ");
        source.append(example.first);
        source += L" right** after";
        fixture.editor->SetText(source);
        fixture.Publish();
        auto simple = fixture.Simple();
        auto part   = FindNamedSemanticPart(*simple.get(), example.second == MarkdownInlineSourceKind::Link ? L"label" : L"alt");
        Require(part != nullptr, "inline link or image has a semantic provider");
        wil::com_ptr_nothrow<IUnknown> pattern;
        if (example.second == MarkdownInlineSourceKind::Link)
        {
            RequireSucceeded(part->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "link activation Invoke pattern");
            wil::com_ptr_nothrow<IInvokeProvider> invoke;
            Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())), "registered link retains Invoke");
            RequireSucceeded(invoke->Invoke(), "Invoke activates the link");
            Require(activations == 1u && ! fixture.editor->GetSemanticSourceRegion(), "link Invoke never changes into source editing");
        }
        else
        {
            RequireSucceeded(part->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "image Invoke query");
            Require(! pattern, "image source editing does not manufacture an Invoke action");
        }
        pattern.reset();
        RequireSucceeded(part->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put()), "inline source expansion pattern");
        wil::com_ptr_nothrow<IExpandCollapseProvider> expansion;
        Require(pattern && SUCCEEDED(pattern.query_to(expansion.put())), "inline object offers source expansion");
        ExpandCollapseState state{};
        RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read collapsed inline source state");
        Require(state == ExpandCollapseState_Collapsed, "ordinary inline object starts collapsed");
        const auto revision    = fixture.editor->Revision();
        std::atomic<bool> done = false;
        HRESULT dispatched     = E_FAIL;
        std::jthread worker([&]
        {
            dispatched = expansion->Expand();
            done.store(true, std::memory_order_release);
        });
        const auto deadline = GetTickCount64() + 12000u;
        while (! done.load(std::memory_order_acquire) && GetTickCount64() < deadline)
        {
            fixture.Pump();
            Sleep(1u);
        }
        Require(done.load(std::memory_order_acquire), "inline source expansion owner dispatch completes");
        worker.join();
        Require(dispatched == (embedded ? RPC_E_WRONG_THREAD : S_OK), "native expansion dispatches and embedded expansion rejects a foreign thread");
        if (embedded)
            RequireSucceeded(expansion->Expand(), "owner-thread embedded inline source expansion");
        wil::unique_variant retired;
        Require(part->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
                "inline source expansion retires the previous semantic provider");
        fixture.Publish();
        auto raw          = FindNamedSemanticPart(*simple.get(), example.first);
        const auto region = fixture.editor->GetSemanticSourceRegion();
        Require(raw && region && region->kind == MarkdownSourceRegionKind::Inline && region->inlineKind == example.second,
                "UIA source expansion exposes the exact inline owner");
        pattern.reset();
        RequireSucceeded(raw->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put()), "inline source collapse pattern");
        expansion.reset();
        Require(pattern && SUCCEEDED(pattern.query_to(expansion.put())), "inline source offers a separate collapse action");
        RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read expanded inline source state");
        Require(state == ExpandCollapseState_Expanded, "inline source reports expanded state");
        wil::unique_variant help;
        RequireSucceeded(raw->GetPropertyValue(UIA_HelpTextPropertyId, &help), "read inline source exit help");
        Require(help.vt == VT_BSTR && std::wstring_view(help.bstrVal).find(L"Invoke") == std::wstring_view::npos &&
                    std::wstring_view(help.bstrVal).find(L"Esc") != std::wstring_view::npos,
                "inline source exit help does not suggest an unavailable Invoke action");
        fixture.editor->SetReadOnly(true);
        fixture.Publish();
        Require(! fixture.editor->ReplaceSelection(L"x"), "read-only object source cannot mutate");
        RequireSucceeded(expansion->Collapse(), "read-only object source can collapse");
        Require(! fixture.editor->GetSemanticSourceRegion() && fixture.editor->Revision() == revision && ! fixture.editor->CanUndo(),
                "UIA inline source inspection preserves source and history");
        fixture.editor->SetReadOnly(false);
    }
}
bool SemanticInlineStateEvents(bool embedded)
{
    bool observed = true;
    for (const auto& example : {std::pair{std::wstring_view(L"[label](https://example.invalid)"), std::wstring_view(L"label")},
                                std::pair{std::wstring_view(L"![alt](picture.png)"), std::wstring_view(L"alt")}})
    {
        RichAccessibilityFixture fixture(embedded, true, true);
        fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
        // Distinguish the inline child's name from its enclosing paragraph's rendered text.
        const std::wstring source = L"Before " + std::wstring(example.first) + L" after";
        fixture.editor->SetText(source);
        fixture.Publish();
        auto simple = fixture.Simple();
        UiaTest::Client client(fixture.Hwnd(), {.properties = {UIA_ExpandCollapseExpandCollapseStatePropertyId}}, [&] { fixture.Pump(); });
        std::atomic_size_t publicationAttempts{};
        DebugSetAccessibilityPropertyEventHookForTest(
            [](long property, void* context) noexcept
        {
            if (property == UIA_ExpandCollapseExpandCollapseStatePropertyId)
                static_cast<std::atomic_size_t*>(context)->fetch_add(1u, std::memory_order_relaxed);
        },
            &publicationAttempts);
        const auto clearPublicationHook = wil::scope_exit([] { DebugSetAccessibilityPropertyEventHookForTest(nullptr, nullptr); });
        const auto stateSince           = [&](size_t mark, ExpandCollapseState expected)
        {
            return client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                    [&]
            {
                const auto events = client.DistinctSince(mark);
                return std::ranges::any_of(events,
                                           [&](const auto& event)
                {
                    return event.kind == UiaTest::EventKind::Property && event.id == UIA_ExpandCollapseExpandCollapseStatePropertyId &&
                           event.value == std::to_wstring(expected);
                });
            });
        };
        const auto noStateSince = [&](size_t mark)
        {
            client.Settle(300u);
            const auto events = client.DistinctSince(mark);
            return std::ranges::none_of(events, [](const auto& event) {
                return event.kind == UiaTest::EventKind::Property && event.id == UIA_ExpandCollapseExpandCollapseStatePropertyId;
            });
        };
        const auto action = [&](std::wstring_view name)
        {
            auto part = FindNamedSemanticPart(*simple.get(), name);
            wil::com_ptr_nothrow<IUnknown> pattern;
            Require(part && SUCCEEDED(part->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern,
                    "inline state fixture reaches its current source action");
            wil::com_ptr_nothrow<IExpandCollapseProvider> expansion;
            RequireSucceeded(pattern.query_to(expansion.put()), "inline state fixture expand pattern");
            return expansion;
        };
        const auto sourceRevision = fixture.editor->Revision();
        auto expansion            = action(example.second);
        auto mark                 = client.Mark();
        RequireSucceeded(expansion->Expand(), "expand the actual inline source owner");
        fixture.Publish();
        observed                    = stateSince(mark, ExpandCollapseState_Expanded) && observed;
        const auto beforeIdempotent = publicationAttempts.load(std::memory_order_relaxed);
        expansion                   = action(example.first);
        mark                        = client.Mark();
        RequireSucceeded(expansion->Expand(), "an already expanded source action is idempotent");
        fixture.Publish();
        client.Settle(300u);
        // UIA can deliver a prior event twice, even across a client mark. The
        // owner hook observes actual publication attempts rather than transport duplicates.
        observed = publicationAttempts.load(std::memory_order_relaxed) == beforeIdempotent && observed;
        fixture.editor->SetReadOnly(true);
        fixture.Publish();
        expansion = action(example.first);
        mark      = client.Mark();
        RequireSucceeded(expansion->Collapse(), "read-only source inspection still collapses");
        fixture.Publish();
        observed = stateSince(mark, ExpandCollapseState_Collapsed) && observed;
        Require(fixture.editor->GetText() == source && fixture.editor->Revision() == sourceRevision && ! fixture.editor->CanUndo(),
                "inline state notifications preserve exact source, revision and history");
        fixture.editor->SetReadOnly(false);
        fixture.Publish();
        static_cast<void>(client.WaitOutTheStream());
        expansion                     = action(example.second);
        mark                          = client.Mark();
        const auto beforeSupersession = publicationAttempts.load(std::memory_order_relaxed);
        RequireSucceeded(expansion->Expand(), "admit source expansion before independent source supersession");
        Require(! fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls), "source supersession fixture still has an unpublished action");
        fixture.editor->SetText(L"replacement");
        fixture.Publish();
        observed = noStateSince(mark) && publicationAttempts.load(std::memory_order_relaxed) == beforeSupersession && observed;
        Require(fixture.editor->GetText() == L"replacement", "superseded notification never edits the replacement");
        fixture.editor->SetText(source);
        fixture.Publish();
        static_cast<void>(client.WaitOutTheStream());
        expansion               = action(example.second);
        mark                    = client.Mark();
        const auto beforeRebind = publicationAttempts.load(std::memory_order_relaxed);
        RequireSucceeded(expansion->Expand(), "admit source expansion before same-control detach/rebind");
        Require(! fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls), "rebind fixture still has an unpublished action");
        auto* adapter = static_cast<RichAccessibilityEditor*>(fixture.editor);
        adapter->RebindForTest(nullptr);
        adapter->RebindForTest(fixture.controls);
        const bool dark = fixture.controls->GetTheme().windowBackground.r < .5f;
        fixture.controls->SetTheme(MakeDefaultThemePalette(! dark));
        fixture.Publish();
        observed = noStateSince(mark) && publicationAttempts.load(std::memory_order_relaxed) == beforeRebind && observed;
    }
    return observed;
}
void SemanticWikiActivation(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    fixture.editor->SetMarkdownRenderingEnabled(true);
    const std::wstring source = L"[[#application|wiki label]]";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple                  = fixture.Simple();
    const auto sameNameParagraph = FindNamedSemanticPart(*simple.get(), L"wiki label");
    Require(sameNameParagraph &&
                ReadProviderLongProperty(*sameNameParagraph.get(), UIA_ControlTypePropertyId, "same-name paragraph type") == UIA_TextControlTypeId,
            "the same-name paragraph precedes the nested wiki hyperlink");
    auto link = FindNamedSemanticPart(*simple.get(), L"wiki label", 0u, UIA_HyperlinkControlTypeId);
    wil::com_ptr_nothrow<IUnknown> pattern;
    Require(link && SUCCEEDED(link->GetPatternProvider(UIA_InvokePatternId, pattern.put())) && ! pattern,
            "unresolved wiki fragment has no implicit heading Invoke");
    const auto revision  = fixture.editor->Revision();
    const auto selection = fixture.editor->GetSelection();
    unsigned calls{};
    fixture.editor->SetOnLinkActivated([&](const RichTextLinkActivation& value)
    {
        Require(value.wiki && value.destination == L"#application" && value.label == L"wiki label", "wiki UIA intent preserves target and label");
        ++calls;
    });
    fixture.Publish();
    link = FindNamedSemanticPart(*simple.get(), L"wiki label", 0u, UIA_HyperlinkControlTypeId);
    Require(link != nullptr, "the current application-resolved wiki hyperlink is present");
    RequireSucceeded(link->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "application-resolved wiki Invoke pattern");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    Require(pattern && SUCCEEDED(pattern.query_to(invoke.put())) && SUCCEEDED(invoke->Invoke()) && calls == 1u,
            "wiki UIA activation delegates exactly once to the application");
    Require(fixture.editor->GetText() == source && fixture.editor->Revision() == revision && fixture.editor->GetSelection() == selection &&
                ! fixture.editor->CanUndo(),
            "wiki UIA activation preserves source, selection, revision and history");
}
bool SemanticDisclosure(bool embedded)
{
    bool expandedEvent = false, collapsedEvent = false;
    {
        using namespace RichText;
        RichAccessibilityFixture fixture(embedded, true, true);
        fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        const std::wstring source = L"<details>\n<summary>More</summary>\nBody text\n</details>\n";
        fixture.editor->SetText(source);
        fixture.editor->SetSelection({3u, 3u});
        fixture.Publish();
        auto root = fixture.Simple();
        auto part = FindNamedSemanticPart(*root.get(), L"More");
        Require(part != nullptr, "native/embedded collapsed disclosure exposes its authored summary");
        wil::unique_variant role;
        RequireSucceeded(part->GetPropertyValue(UIA_ControlTypePropertyId, &role), "read disclosure control type");
        Require(role.vt == VT_I4 && role.lVal == UIA_ButtonControlTypeId, "disclosure summary is an actionable button");
        wil::com_ptr_nothrow<IUnknown> pattern;
        RequireSucceeded(part->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put()), "get disclosure expand pattern");
        wil::com_ptr_nothrow<IExpandCollapseProvider> expansion;
        Require(pattern && SUCCEEDED(pattern.query_to(expansion.put())), "summary exposes ExpandCollapse");
        ExpandCollapseState state{};
        RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read collapsed disclosure");
        Require(state == ExpandCollapseState_Collapsed &&
                    fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"Body text") == std::wstring::npos,
                "collapsed disclosure omits only its body from presentation");
        const auto revision = fixture.editor->Revision();
        UiaTest::Subscription stateSubscription;
        stateSubscription.properties = {UIA_ExpandCollapseExpandCollapseStatePropertyId};
        UiaTest::Client stateClient(fixture.Hwnd(), std::move(stateSubscription), [&] { fixture.Pump(); });
        const auto stateMark = stateClient.Mark();
        RequireSucceeded(expansion->Expand(), "expand disclosure");
        fixture.Publish();
        expandedEvent = stateClient.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                              [&]
        {
            const auto events = stateClient.DistinctSince(stateMark);
            return std::ranges::any_of(events,
                                       [](const auto& event)
            {
                return event.kind == UiaTest::EventKind::Property && event.id == UIA_ExpandCollapseExpandCollapseStatePropertyId && event.name == L"More" &&
                       event.value == std::to_wstring(ExpandCollapseState_Expanded);
            });
        });
        auto opened   = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(opened && opened->Map().Display().find(L"Body text") != std::wstring::npos && fixture.editor->GetText() == source &&
                    fixture.editor->Revision() == revision && fixture.editor->GetSelection() == Selection{3u, 3u} && ! fixture.editor->CanUndo(),
                "expansion reveals body without changing source, selection, revision or history");
        part = FindNamedSemanticPart(*root.get(), L"More");
        pattern.reset();
        expansion.reset();
        Require(part && SUCCEEDED(part->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern &&
                    SUCCEEDED(pattern.query_to(expansion.put())),
                "expanded disclosure has a fresh action provider");
        RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read expanded disclosure");
        Require(state == ExpandCollapseState_Expanded, "expanded state is acknowledged");
        const auto collapseMark = stateClient.Mark();
        RequireSucceeded(expansion->Collapse(), "collapse disclosure");
        fixture.Publish();
        collapsedEvent = stateClient.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                               [&]
        {
            const auto events = stateClient.DistinctSince(collapseMark);
            return std::ranges::any_of(events,
                                       [](const auto& event)
            {
                return event.kind == UiaTest::EventKind::Property && event.id == UIA_ExpandCollapseExpandCollapseStatePropertyId && event.name == L"More" &&
                       event.value == std::to_wstring(ExpandCollapseState_Collapsed);
            });
        });
        Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"Body text") == std::wstring::npos,
                "collapse hides the body again");
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_TAB, MK_CONTROL) && fixture.editor->OnKeyDown(*fixture.controls, VK_SPACE, 0u),
                "keyboard navigation and Space expand the summary without foreground input");
        fixture.Publish();
        Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"Body text") != std::wstring::npos &&
                    fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
                "keyboard disclosure remains a view-only transition");
        opened             = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        const auto summary = std::ranges::find(opened->Elements(), SemanticRole::Disclosure, &SemanticElement::role);
        Require(summary != opened->Elements().end(), "expanded summary owns mouse target");
        const auto index  = static_cast<std::size_t>(summary - opened->Elements().begin());
        const auto bounds = fixture.editor->GetSemanticElementBounds(*fixture.controls, index);
        Require(bounds &&
                    fixture.editor->OnMouseDown(*fixture.controls, {(bounds->left + bounds->right) * .5f, (bounds->top + bounds->bottom) * .5f}, false, 0u),
                "mouse hit on authored summary activates disclosure");
        fixture.Publish();
        Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"Body text") == std::wstring::npos &&
                    fixture.editor->GetText() == source && fixture.editor->Revision() == revision && ! fixture.editor->CanUndo(),
                "mouse collapse preserves source and history");
        const std::wstring replacement = L"<details open>\n<summary>More</summary>\nReplacement body\n</details>\n";
        fixture.editor->SetText(replacement);
        fixture.Publish();
        const auto replaced = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(replaced && replaced->Map().Display().find(L"Replacement body") != std::wstring::npos && fixture.editor->GetText() == replacement &&
                    ! fixture.editor->CanUndo(),
                "a full source replacement retires old disclosure view state and honors the new open attribute");
        part = FindNamedSemanticPart(*root.get(), L"More");
        pattern.reset();
        expansion.reset();
        Require(part && SUCCEEDED(part->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern &&
                    SUCCEEDED(pattern.query_to(expansion.put())),
                "replacement summary exposes disclosure action");
        RequireSucceeded(expansion->Collapse(), "collapse replacement before independent edit");
        fixture.Publish();
        fixture.editor->SetSelection({replacement.size(), replacement.size()});
        Require(fixture.editor->ReplaceSelection(L"\nTail"), "append an independent source edit");
        fixture.Publish();
        const auto edited = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(edited && edited->Map().Display().find(L"Replacement body") == std::wstring::npos && fixture.editor->CanUndo(),
                "an independent source edit keeps surviving disclosure presentation and ordinary history");
    }
    // The caller reports failure after EmbeddedCase has also drained its apartment and module registration.
    return expandedEvent && collapsedEvent;
}
void SemanticOptionalDefinitionsAndAbbreviations(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const auto extensions = MarkdownExtensions::RichAll | MarkdownExtensions::DefinitionLists | MarkdownExtensions::Abbreviations;
    fixture.editor->SetMarkdownAnalysisExtensions(extensions);
    const std::wstring source = L"HTML document\n\n*[HTML]: Hyper Text Markup Language\n\nTerm\n: description\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    const auto document = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(document && document->Syntax()->Source() == source && document->Map().Display().find(L"*[HTML]:") == std::wstring::npos,
            "optional semantic extensions retain the exact source while hiding the abbreviation declaration");
    auto root         = fixture.Simple();
    auto abbreviation = FindNamedSemanticPart(*root.get(), L"HTML");
    Require(abbreviation && ReadProviderStringProperty(*abbreviation.get(), UIA_HelpTextPropertyId, "abbreviation expansion") == L"Hyper Text Markup Language",
            "native and embedded UIA expose authored abbreviation expansion as help");
    Require(FindSemanticPart(*root.get(), UIA_ListControlTypeId) != nullptr && FindNamedSemanticPart(*root.get(), L"Term") != nullptr,
            "definition list and term are exposed as semantic structure");
    const auto definitionStart = source.find(L"*[HTML]:");
    fixture.editor->SetSelection({definitionStart + 2u, definitionStart + 2u});
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F2, 0u), "F2 opens the hidden abbreviation declaration");
    fixture.Publish();
    const auto region = fixture.editor->GetSemanticSourceRegion();
    Require(region && region->source.first == definitionStart && fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
            "hidden declaration F2 exposes its exact source without changing history");
    const auto colon = source.find(L':', definitionStart);
    fixture.editor->SetSelection({colon, colon + 1u});
    Require(fixture.editor->ReplaceSelection(L""), "declaration can be edited into an invalid form");
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_ESCAPE, 0u), "Escape exits abbreviation source editing");
    fixture.Publish();
    const auto invalidDefinition = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(invalidDefinition && invalidDefinition->Map().Display().find(L"*[HTML] Hyper") != std::wstring::npos &&
                std::ranges::none_of(invalidDefinition->Elements(), [](const auto& element) { return element.role == SemanticRole::Abbreviation; }),
            "invalid declaration is visible and no stale abbreviation survives");
    Require(fixture.editor->Undo() && fixture.editor->GetText() == source, "one Undo restores the original declaration");
    fixture.Publish();
    const auto restored = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(restored && std::ranges::any_of(restored->Elements(), [](const auto& element) { return element.role == SemanticRole::Abbreviation; }),
            "undo restores abbreviation semantics");
    const auto revision = fixture.editor->Revision();
    fixture.editor->SetMarkdownAnalysisExtensions(std::nullopt);
    fixture.Publish();
    const auto ordinary = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(ordinary && ordinary->Syntax()->Source() == source && ordinary->Map().Display().find(L"*[HTML]:") != std::wstring::npos &&
                fixture.editor->Revision() == revision && ! fixture.editor->CanUndo(),
            "disabling the optional extensions restores ordinary presentation without changing source or history");
    wil::unique_variant retired;
    Require(abbreviation->GetPropertyValue(UIA_HelpTextPropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "extension configuration change retires the previous abbreviation provider");
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::Gfm029);
    Require(! fixture.editor->GetMarkdownAnalysisExtensions(), "changing profiles resets the explicit extension mask");
    const bool invalid = fixture.editor->TrySetMarkdownAnalysisExtensions(MarkdownExtensions::Abbreviations) == RichText::SourceResult::InvalidArgument;
    Require(invalid && fixture.editor->GetMarkdownAnalysisProfile() == MarkdownProfile::Gfm029 && ! fixture.editor->GetMarkdownAnalysisExtensions(),
            "non-RichMarkdown profiles refuse rich-only extension bits atomically");
}
void SemanticProperties(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    for (const std::wstring source : {L"---\nname: \u03b2\ncount: 2\n---\n\nAfter\n", L"+++\nname = \"\u03b2\"\ncount = 2\n+++\n\nAfter\n"})
    {
        fixture.editor->SetText(source);
        fixture.editor->SetSelection({2u, 2u});
        fixture.Publish();
        auto root   = fixture.Simple();
        auto header = FindNamedSemanticPart(*root.get(), L"Properties");
        wil::com_ptr_nothrow<IUnknown> pattern;
        Require(header && SUCCEEDED(header->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern,
                "validated metadata has a Properties disclosure action");
        wil::com_ptr_nothrow<IExpandCollapseProvider> expansion;
        Require(SUCCEEDED(pattern.query_to(expansion.put())), "properties action exposes ExpandCollapse");
        ExpandCollapseState state{};
        RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read properties state");
        const auto original = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(state == ExpandCollapseState_Collapsed && original && original->Map().Display().find(L"name") == std::wstring::npos &&
                    TextCopy(original->Map().Display()).ends_with(L"After\n"),
                "validated properties start collapsed without hiding adjacent content");
        const auto revision = fixture.editor->Revision();
        RequireSucceeded(expansion->Expand(), "expand validated properties");
        fixture.Publish();
        const auto expanded = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(expanded && expanded->Map().Display().find(L"name") != std::wstring::npos && fixture.editor->GetText() == source &&
                    fixture.editor->Revision() == revision && fixture.editor->GetSelection() == Selection{2u, 2u} && ! fixture.editor->CanUndo(),
                "properties expansion is presentation-only and preserves exact source, selection and history");
        fixture.editor->SetSelection({source.find(L'\u03b2'), source.find(L'\u03b2')});
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F2, 0u), "F2 enters exact front-matter source");
        fixture.Publish();
        Require(fixture.editor->GetSemanticSourceRegion().has_value() && fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
                "front-matter source entry retains the exact envelope and history");
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_ESCAPE, 0u), "Escape exits front-matter source");
        fixture.Publish();
        Require(! fixture.editor->GetSemanticSourceRegion() && fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
                "source inspection never rewrites properties");
    }
}
void SemanticCallouts(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"> [!tip]- Closed title\n> hidden **body**\n";
    fixture.editor->SetText(source);
    fixture.editor->SetSelection({2u, 2u});
    fixture.Publish();
    auto root  = fixture.Simple();
    auto group = FindNamedSemanticPart(*root.get(), L"Closed title");
    wil::unique_variant role;
    Require(group && SUCCEEDED(group->GetPropertyValue(UIA_ControlTypePropertyId, &role)) && role.vt == VT_I4 && role.lVal == UIA_GroupControlTypeId,
            "callout is a named semantic group");
    auto summary = FindNamedSemanticPart(*group.get(), L"Closed title");
    wil::com_ptr_nothrow<IUnknown> pattern;
    Require(summary && SUCCEEDED(summary->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern,
            "foldable callout has a distinct summary action");
    wil::com_ptr_nothrow<IExpandCollapseProvider> expansion;
    Require(SUCCEEDED(pattern.query_to(expansion.put())), "callout summary offers ExpandCollapse");
    ExpandCollapseState state{};
    RequireSucceeded(expansion->get_ExpandCollapseState(&state), "read callout state");
    Require(state == ExpandCollapseState_Collapsed &&
                fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"hidden") == std::wstring::npos,
            "minus callout starts collapsed");
    const auto revision = fixture.editor->Revision();
    RequireSucceeded(expansion->Expand(), "expand callout");
    fixture.Publish();
    const auto opened = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(opened && opened->Map().Display().find(L"hidden body") != std::wstring::npos && fixture.editor->GetText() == source &&
                fixture.editor->Revision() == revision && fixture.editor->GetSelection() == Selection{2u, 2u} && ! fixture.editor->CanUndo(),
            "callout expansion reveals rich content without changing source or history");
    group   = FindNamedSemanticPart(*root.get(), L"Closed title");
    summary = FindNamedSemanticPart(*group.get(), L"Closed title");
    pattern.reset();
    expansion.reset();
    Require(summary && SUCCEEDED(summary->GetPatternProvider(UIA_ExpandCollapsePatternId, pattern.put())) && pattern &&
                SUCCEEDED(pattern.query_to(expansion.put())),
            "expanded callout exposes a fresh summary provider");
    RequireSucceeded(expansion->Collapse(), "collapse callout");
    fixture.Publish();
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_TAB, MK_CONTROL) && fixture.editor->OnKeyDown(*fixture.controls, VK_SPACE, 0u),
            "callout supports keyboard navigation and expansion");
    fixture.Publish();
    Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Map().Display().find(L"hidden body") != std::wstring::npos &&
                fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
            "keyboard callout action retains source and history");
}
#if DXUI_ENABLE_DIAGNOSTICS
void SemanticHtmlScriptFallback(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"# Before\n\n<p>x<sup>emoji</sup></p>\n\n**After**\n";
    fixture.editor->SetText(source);
    fixture.editor->SetSelection({2u, 2u});
    const auto previous                               = RichText::Detail::testRichScriptTargetUnsupported;
    const auto restore                                = wil::scope_exit([=]() noexcept { RichText::Detail::testRichScriptTargetUnsupported = previous; });
    RichText::Detail::testRichScriptTargetUnsupported = true;
    fixture.Publish();
    const auto fallback = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(fallback && fallback->Syntax()->Source() == source && fallback->Map().Display().find(L"<p>x<sup>emoji</sup></p>") != std::wstring::npos &&
                TextCopy(fallback->Map().Display()).ends_with(L"After\n") && fallback->Diagnostics().empty(),
            "native and embedded unsupported targets retain only the exact HTML leaf as source");
    const auto advances = fixture.editor->DebugGetState().preparationAdvances;
    fixture.Publish();
    Require(fixture.editor->DebugGetState().preparationAdvances == advances && fixture.editor->GetSelection() == Selection{2u, 2u} &&
                ! fixture.editor->CanUndo(),
            "unsupported HTML fallback is idle and preserves selection/history");
    RichText::Detail::testRichScriptTargetUnsupported = false;
    auto appearance                                   = fixture.editor->GetAppearance();
    appearance.bodyFontSizeDip += 1.f;
    fixture.editor->SetAppearance(appearance);
    fixture.Publish();
    const auto recovered = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(recovered && recovered != fallback && recovered->Map().Display().find(L"xemoji") != std::wstring::npos && fixture.editor->GetText() == source &&
                fixture.editor->GetSelection() == Selection{2u, 2u} && ! fixture.editor->CanUndo(),
            "typography-key change retries and restores native HTML scripts");
}
#endif
void SemanticDiagnosticSelection(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    fixture.editor->SetText(L"first[^missing] and second[^other]\n");
    fixture.Publish();
    const auto syntax = fixture.editor->GetMarkdownSyntax();
    Require(syntax && syntax->Diagnostics().size() == 2u, "diagnostic traversal fixture has two source diagnostics");
    const auto first    = syntax->Diagnostics()[0].source;
    const auto second   = syntax->Diagnostics()[1].source;
    const auto revision = fixture.editor->Revision();
    const auto focus    = fixture.controls->GetFocusControl();
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F8, 0u) && fixture.editor->GetSelection() == Selection{first.first, first.last},
            "F8 selects the first exact source diagnostic");
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F8, 0u) && fixture.editor->GetSelection() == Selection{second.first, second.last},
            "F8 selects the next source diagnostic");
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F8, MK_SHIFT) && fixture.editor->GetSelection() == Selection{first.first, first.last},
            "Shift+F8 selects the previous diagnostic");
    Require(fixture.editor->Revision() == revision && ! fixture.editor->CanUndo() && fixture.controls->GetFocusControl() == focus,
            "diagnostic navigation changes neither source, history nor focus");
    fixture.editor->SetText(L"changed");
    Require(! fixture.editor->SelectMarkdownDiagnostic(*fixture.controls), "stale diagnostic publication cannot act after source replacement");
}
void TestRichTextAccessibilityWindowDiagnosticSelection()
{
    SemanticDiagnosticSelection(false);
}
void TestRichTextAccessibilityEmbeddedDiagnosticSelection()
{
    EmbeddedCase([](bool embedded) { SemanticDiagnosticSelection(embedded); });
}

void SemanticLinkActivation(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    const std::wstring source = L"[outside](https://example.invalid/docs \"Reference\") [first](#hello-world) [second](#hello-world-1) [bad](#%GG)\n\n"
                                L"# Hello, World\n\nbody\n\n# Hello, World\n";
    fixture.editor->SetText(source);
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    const auto document = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    Require(document != nullptr, "link activation has acknowledged semantic geometry");
    const auto revision = fixture.editor->Revision();
    const auto focus    = fixture.controls->GetFocusControl();
    auto initialRoot    = fixture.Simple();
    auto initialOutside = FindNamedSemanticPart(*initialRoot.get(), L"outside");
    auto initialLocal   = FindNamedSemanticPart(*initialRoot.get(), L"first");
    wil::com_ptr_nothrow<IUnknown> initialPattern;
    Require(initialOutside && initialLocal, "external and local links are discoverable before registration");
    RequireSucceeded(initialOutside->GetPatternProvider(UIA_InvokePatternId, initialPattern.put()), "unregistered external link pattern");
    Require(! initialPattern, "external link is inert until a handler is registered");
    RequireSucceeded(initialLocal->GetPatternProvider(UIA_InvokePatternId, initialPattern.put()), "local fragment pattern");
    Require(bool(initialPattern), "local fragment remains invokable without an external handler");
    size_t calls{};
    fixture.editor->SetOnLinkActivated([&](const RichTextLinkActivation& activation)
    {
        Require(activation.destination == L"https://example.invalid/docs" && activation.title == L"Reference" &&
                    source.substr(activation.source.first, activation.source.last - activation.source.first).starts_with(L"[outside]"),
                "consumer receives the exact immutable destination, title and source ownership");
        ++calls;
    });
    fixture.Publish();
    initialPattern.reset();
    Require(initialOutside->GetPatternProvider(UIA_InvokePatternId, initialPattern.put()) == UIA_E_ELEMENTNOTAVAILABLE,
            "registration retires the previous immutable UIA publication");
    auto simple  = fixture.Simple();
    auto outside = FindNamedSemanticPart(*simple.get(), L"outside");
    Require(outside != nullptr, "external link has a real semantic provider");
    wil::com_ptr_nothrow<IUnknown> pattern;
    RequireSucceeded(outside->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "external hyperlink Invoke discovery");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    RequireSucceeded(pattern.query_to(invoke.put()), "external hyperlink Invoke interface");
    const auto selection = fixture.editor->GetSelection();
    RequireSucceeded(invoke->Invoke(), "read-only link delegates an activation intent");
    Require(calls == 1u && fixture.editor->GetSelection() == selection && fixture.controls->GetFocusControl() == focus,
            "external link activation neither edits source selection nor acquires focus");
    std::optional<std::pair<Selection, float>> origin;
    fixture.editor->SetOnHeadingLinkNavigated([&](Selection before, float scrollDip) { origin = std::pair{before, scrollDip}; });
    for (const auto name : {L"first", L"second"})
    {
        const auto link = std::ranges::find(document->Elements(), name, &SemanticElement::name);
        Require(link != document->Elements().end(), "local fragment link exists");
        const auto index  = static_cast<size_t>(link - document->Elements().begin());
        const auto before = fixture.editor->GetSelection();
        const auto scroll = fixture.editor->GetScrollInfo();
        origin.reset();
        Require(fixture.editor->NavigateSemanticElement(*fixture.controls, document, index), "local heading fragment is navigable while read-only");
        Require(origin && scroll && origin->first == before && origin->second == scroll->offsetDip, "local navigation publishes the exact origin once reached");
        const auto heading = name == std::wstring_view(L"first") ? source.find(L"Hello, World") : source.rfind(L"Hello, World");
        Require(fixture.editor->GetSelection() == Selection{heading, heading + 12u}, "duplicate heading fragments have deterministic distinct targets");
    }
    const auto bad       = std::ranges::find(document->Elements(), L"bad", &SemanticElement::name);
    const auto beforeBad = fixture.editor->GetSelection();
    origin.reset();
    Require(bad != document->Elements().end() &&
                ! fixture.editor->NavigateSemanticElement(*fixture.controls, document, static_cast<size_t>(bad - document->Elements().begin())) &&
                fixture.editor->GetSelection() == beforeBad && calls == 1u && fixture.editor->GetText() == source && fixture.editor->Revision() == revision &&
                ! fixture.editor->CanUndo() && ! origin,
            "malformed fragments refuse atomically and every navigation preserves source, history and external callback count");
    fixture.editor->SetOnLinkActivated({});
    Require(invoke->Invoke() == UIA_E_ELEMENTNOTAVAILABLE, "removing the handler retires the old action provider");
    fixture.Publish();
    simple  = fixture.Simple();
    outside = FindNamedSemanticPart(*simple.get(), L"outside");
    pattern.reset();
    RequireSucceeded(outside->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "removed external handler query");
    Require(! pattern, "external link returns to inert UIA semantics");
    fixture.editor->SetOnLinkActivated([&](const RichTextLinkActivation&) { fixture.controls->SetRoot({}); });
    fixture.Publish();
    simple  = fixture.Simple();
    outside = FindNamedSemanticPart(*simple.get(), L"outside");
    RequireSucceeded(outside->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "restored external handler query");
    invoke.reset();
    RequireSucceeded(pattern.query_to(invoke.put()), "restored external handler interface");
    const auto lifetime = GetControlLifetimeToken(*fixture.editor);
    RequireSucceeded(invoke->Invoke(), "a delegated link stays handled when the callback retires its editor");
    Require(lifetime.expired(), "link callback actually retired the owner");
    Require(invoke->Invoke() == UIA_E_ELEMENTNOTAVAILABLE, "retained link providers cannot invoke a replacement document");
}
void TestRichTextAccessibilityWindowLinkActivation()
{
    SemanticLinkActivation(false);
}
void TestRichTextAccessibilityEmbeddedLinkActivation()
{
    EmbeddedCase([](bool embedded) { SemanticLinkActivation(embedded); });
}
void SemanticCodeCopyAction(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    auto appearance                 = fixture.editor->GetAppearance();
    appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
    fixture.editor->SetAppearance(appearance);
    const std::wstring source = L"```cpp\nint x;\n```\n";
    fixture.editor->SetText(source);
    fixture.editor->SetSelection({9u, 9u});
    std::wstring copied;
    unsigned calls{};
    fixture.editor->SetOnCodeCopyRequested(
        [&](std::wstring_view code)
    {
        copied.assign(code);
        ++calls;
    },
        L"Copy example code");
    Require(fixture.editor->TrySetOnCodeCopyRequested([](std::wstring_view) {}, L"") == RichText::SourceResult::InvalidArgument &&
                fixture.editor->GetCodeCopyAccessibleName() == L"Copy example code",
            "invalid code-copy label returns a checked refusal and retains the prior callback label");
    fixture.Publish();
    auto root = fixture.Simple();
    auto copy = FindNamedSemanticPart(*root.get(), L"Copy example code");
    Require(copy && ReadProviderLongProperty(*copy.get(), UIA_ControlTypePropertyId, "copy button role") == UIA_ButtonControlTypeId,
            "native and embedded code copy is exposed as a named button");
    wil::com_ptr_nothrow<IUnknown> pattern;
    RequireSucceeded(copy->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "code copy Invoke availability");
    wil::com_ptr_nothrow<IInvokeProvider> invoke;
    RequireSucceeded(pattern.query_to(invoke.put()), "code copy Invoke interface");
    const auto selection = fixture.editor->GetSelection();
    const auto revision  = fixture.editor->Revision();
    RequireSucceeded(invoke->Invoke(), "invoke code copy intent");
    Require(calls == 1u && copied == L"int x;\n" && fixture.editor->GetSelection() == selection && fixture.editor->Revision() == revision &&
                fixture.editor->GetText() == source && ! fixture.editor->CanUndo(),
            "copy action sends rendered code without source, selection or history changes");
    fixture.editor->SetOnCodeCopyRequested({});
    Require(invoke->Invoke() == UIA_E_ELEMENTNOTAVAILABLE, "removed callback immediately retires old copy peer");
    fixture.Publish();
    root = fixture.Simple();
    Require(! FindNamedSemanticPart(*root.get(), L"Copy example code"), "unregistered code copy action is absent from accessibility tree");
}
void TestRichTextAccessibilityWindowCodeCopy()
{
    SemanticCodeCopyAction(false);
}
void TestRichTextAccessibilityEmbeddedCodeCopy()
{
    EmbeddedCase([](bool embedded) { SemanticCodeCopyAction(embedded); });
}
// W5.3: a code block and its copy button under a translated editor are found, and reported, where they are shown. The elements'
// rectangles are stored in the editor's own coordinates and resolve through the editor's scope, as its own rectangle does.
void TestRichTextAccessibilityWindowCodeElementsFollowRenderTransform()
{
    RichAccessibilityFixture fixture(false, true, true);
    auto appearance                 = fixture.editor->GetAppearance();
    appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
    fixture.editor->SetAppearance(appearance);
    fixture.editor->SetText(L"```cpp\nint x;\n```\n");
    fixture.editor->SetOnCodeCopyRequested([](std::wstring_view) {}, L"Copy example code");
    fixture.Publish();

    const auto rectOf = [](IRawElementProviderFragment& fragment, const char* context)
    {
        UiaRect rect{};
        RequireSucceeded(fragment.get_BoundingRectangle(&rect), context);
        return rect;
    };
    const auto at = [&](double x, double y, const char* context)
    {
        wil::com_ptr_nothrow<IRawElementProviderFragment> found;
        RequireSucceeded(fixture.provider->ElementProviderFromPoint(x, y, found.put()), context);
        Require(found != nullptr, context);
        return found;
    };

    auto root = fixture.Simple();
    auto copy = FindNamedSemanticPart(*root.get(), L"Copy example code");
    Require(copy != nullptr, "the code copy button is exposed before the transform");
    wil::com_ptr_nothrow<IRawElementProviderFragment> copyFragment, codeFragment;
    RequireSucceeded(copy.query_to(copyFragment.put()), "copy button fragment");
    RequireSucceeded(copyFragment->Navigate(NavigateDirection_Parent, codeFragment.put()), "copy button owner");
    Require(codeFragment != nullptr, "the code element owns its copy button");
    const UiaRect copyBefore = rectOf(*copyFragment.get(), "copy button rectangle before the transform");
    const UiaRect codeBefore = rectOf(*codeFragment.get(), "code element rectangle before the transform");
    Require(copyBefore.width > 0.0 && codeBefore.width > 0.0, "both elements are on screen before the transform");

    constexpr float kDx = 40.0f;
    constexpr float kDy = 30.0f;
    fixture.editor->SetRenderTransform(D2D1::Matrix3x2F::Translation(kDx, kDy), PropertyMotion::Immediate);
    fixture.Publish();
    const double dx = static_cast<double>(std::lround(fixture.controls->DipsToPixels(kDx)));
    const double dy = static_cast<double>(std::lround(fixture.controls->DipsToPixels(kDy)));

    const auto sameRect = [](const UiaRect& a, const UiaRect& b) noexcept
    {
        return std::abs(a.left - b.left) <= 1.5 && std::abs(a.top - b.top) <= 1.5 && std::abs(a.width - b.width) <= 1.5 && std::abs(a.height - b.height) <= 1.5;
    };
    const UiaRect copyShown = {copyBefore.left + dx, copyBefore.top + dy, copyBefore.width, copyBefore.height};
    const UiaRect codeShown = {codeBefore.left + dx, codeBefore.top + dy, codeBefore.width, codeBefore.height};

    // The copy button, where it is shown.
    auto hitCopy = at(copyShown.left + copyShown.width * 0.5, copyShown.top + copyShown.height * 0.5, "element at the shown copy button");
    wil::com_ptr_nothrow<IRawElementProviderSimple> hitCopySimple;
    RequireSucceeded(hitCopy.query_to(hitCopySimple.put()), "element at the shown copy button is a provider");
    Require(ReadProviderStringProperty(*hitCopySimple.get(), UIA_NamePropertyId, "name of the element at the shown copy button") == L"Copy example code",
            "the element at the shown position of the copy button is the copy element");
    const UiaRect copyReported = rectOf(*hitCopy.get(), "copy button rectangle under the transform");
    if (! sameRect(copyReported, copyShown))
        std::cout << "  W5.3 copy rectangle (" << copyReported.left << ", " << copyReported.top << ") expected (" << copyShown.left << ", " << copyShown.top
                  << ")\n";
    Require(sameRect(copyReported, copyShown), "the copy element's bounding rectangle is the shown rectangle");

    // The code block outside the button, where it is shown: the left edge of its row.
    auto hitCode = at(codeShown.left + 2.0, codeShown.top + codeShown.height * 0.5, "element at the shown code block");
    wil::com_ptr_nothrow<IRawElementProviderSimple> hitCodeSimple;
    RequireSucceeded(hitCode.query_to(hitCodeSimple.put()), "element at the shown code block is a provider");
    Require(ReadProviderStringProperty(*hitCodeSimple.get(), UIA_NamePropertyId, "name of the element at the shown code block") != L"Copy example code",
            "the element at the shown left edge of the code block is not the copy button");
    const UiaRect codeReported = rectOf(*hitCode.get(), "code element rectangle under the transform");
    if (! sameRect(codeReported, codeShown))
        std::cout << "  W5.3 code rectangle (" << codeReported.left << ", " << codeReported.top << ") expected (" << codeShown.left << ", " << codeShown.top
                  << ")\n";
    Require(sameRect(codeReported, codeShown), "the code element found at its shown position reports the shown rectangle");

    // Where the copy button was before it moved shows no copy button now.
    auto hitOld = at(copyBefore.left + copyBefore.width * 0.5, copyBefore.top + copyBefore.height * 0.5, "element at the former copy button position");
    wil::com_ptr_nothrow<IRawElementProviderSimple> hitOldSimple;
    RequireSucceeded(hitOld.query_to(hitOldSimple.put()), "element at the former copy button position is a provider");
    Require(ReadProviderStringProperty(*hitOldSimple.get(), UIA_NamePropertyId, "name of the element at the former position") != L"Copy example code",
            "the former position of the copy button no longer answers with it");
}
// W5.3: an annotation's bounding rectangle under a translated editor is the rectangle shown (stored in the editor's own coordinates).
void TestRichTextAccessibilityWindowAnnotationsFollowRenderTransform()
{
    RichAccessibilityFixture fixture(false, true, true);
    fixture.editor->SetText(L"alpha beta gamma");
    fixture.Publish();
    const auto source = fixture.editor->Snapshot();
    std::array decorations{RichTextDecoration{6u, 4u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Error}};
    decorations[0].annotation = RichTextAnnotationKind::SpellingError;
    fixture.editor->SetDecorations(source, decorations);
    fixture.Publish();

    const auto annotationRect = [&]()
    {
        auto text = TextProvider(fixture);
        wil::com_ptr_nothrow<ITextRangeProvider> document, range;
        RequireSucceeded(text->get_DocumentRange(document.put()), "annotation document range");
        wil::unique_bstr needle(SysAllocString(L"beta"));
        RequireSucceeded(document->FindText(needle.get(), FALSE, FALSE, range.put()), "annotation source range");
        wil::unique_variant objects;
        RequireSucceeded(range->GetAttributeValue(UIA_AnnotationObjectsAttributeId, &objects), "annotation objects");
        Require(objects.vt == (VT_ARRAY | VT_UNKNOWN) && objects.parray, "the annotated range has an annotation object");
        LONG first{};
        wil::com_ptr_nothrow<IUnknown> object;
        RequireSucceeded(SafeArrayGetElement(objects.parray, &first, object.put()), "annotation element");
        wil::com_ptr_nothrow<IRawElementProviderFragment> fragment;
        RequireSucceeded(object.query_to(fragment.put()), "annotation fragment");
        UiaRect rect{};
        RequireSucceeded(fragment->get_BoundingRectangle(&rect), "annotation bounding rectangle");
        return rect;
    };
    const UiaRect before = annotationRect();
    Require(before.width > 0.0 && before.height > 0.0, "the annotation is on screen before the transform");

    constexpr float kDx = 40.0f;
    constexpr float kDy = 30.0f;
    fixture.editor->SetRenderTransform(D2D1::Matrix3x2F::Translation(kDx, kDy), PropertyMotion::Immediate);
    fixture.Publish();
    const double dx        = static_cast<double>(std::lround(fixture.controls->DipsToPixels(kDx)));
    const double dy        = static_cast<double>(std::lround(fixture.controls->DipsToPixels(kDy)));
    const UiaRect after    = annotationRect();
    const UiaRect expected = {before.left + dx, before.top + dy, before.width, before.height};
    if (std::abs(after.left - expected.left) > 1.5 || std::abs(after.top - expected.top) > 1.5)
        std::cout << "  W5.3 annotation rectangle (" << after.left << ", " << after.top << ") expected (" << expected.left << ", " << expected.top << ")\n";
    Require(std::abs(after.left - expected.left) <= 1.5 && std::abs(after.top - expected.top) <= 1.5 && std::abs(after.width - expected.width) <= 1.5 &&
                std::abs(after.height - expected.height) <= 1.5,
            "the annotation's bounding rectangle is the shown rectangle under a translation");
}
// W5.3: the editor inside a ScrollPanel scrolled by a known offset, no transform: the element found at the shown position of the code
// block is the code element, and it reports the shown rectangle (the resolution through the editor's scope applies the scroll).
void TestRichTextAccessibilityWindowCodeElementsFollowScroll()
{
    RichAccessibilityFixture fixture(false, true, true, 480u, true);
    auto appearance                 = fixture.editor->GetAppearance();
    appearance.markdownPresentation = RichText::MarkdownPresentationStyle::Subtle;
    fixture.editor->SetAppearance(appearance);
    fixture.editor->SetText(L"```cpp\nint x;\n```\n");
    fixture.editor->SetOnCodeCopyRequested([](std::wstring_view) {}, L"Copy example code");
    fixture.PublishVisuals();

    const auto rectOf = [](IRawElementProviderFragment& fragment, const char* context)
    {
        UiaRect rect{};
        RequireSucceeded(fragment.get_BoundingRectangle(&rect), context);
        return rect;
    };
    wil::com_ptr_nothrow<IRawElementProviderSimple> rootSimple;
    RequireSucceeded(fixture.provider.query_to(rootSimple.put()), "window root simple provider");
    auto copy = FindNamedSemanticPart(*rootSimple.get(), L"Copy example code");
    Require(copy != nullptr, "the code copy button is exposed before the scroll");
    wil::com_ptr_nothrow<IRawElementProviderFragment> copyFragment, codeFragment;
    RequireSucceeded(copy.query_to(copyFragment.put()), "copy button fragment");
    RequireSucceeded(copyFragment->Navigate(NavigateDirection_Parent, codeFragment.put()), "copy button owner");
    Require(codeFragment != nullptr, "the code element owns its copy button");
    const UiaRect codeBefore = rectOf(*codeFragment.get(), "code element rectangle before the scroll");
    Require(codeBefore.width > 0.0, "the code element is on screen before the scroll");

    constexpr float kScroll = 40.0f;
    fixture.scrollPanel->SetScrollOffset(kScroll);
    Require(fixture.scrollPanel->GetScrollOffset() == kScroll, "the panel scrolled");
    fixture.Publish();
    const double dy         = static_cast<double>(std::lround(fixture.controls->DipsToPixels(kScroll)));
    const UiaRect codeShown = {codeBefore.left, codeBefore.top - dy, codeBefore.width, codeBefore.height};

    wil::com_ptr_nothrow<IRawElementProviderFragment> hit;
    RequireSucceeded(fixture.provider->ElementProviderFromPoint(codeShown.left + 2.0, codeShown.top + codeShown.height * 0.5, hit.put()),
                     "element at the shown code block");
    Require(hit != nullptr, "an element is found at the shown code block");
    wil::com_ptr_nothrow<IRawElementProviderSimple> hitSimple;
    RequireSucceeded(hit.query_to(hitSimple.put()), "element at the shown code block is a provider");
    const UiaRect reported = rectOf(*hit.get(), "code element rectangle after the scroll");
    // The element found is the code element: the one that owns the copy button (the same runtime identity).
    {
        auto copyNow = FindNamedSemanticPart(*rootSimple.get(), L"Copy example code");
        Require(copyNow != nullptr, "the copy button is still exposed after the scroll");
        wil::com_ptr_nothrow<IRawElementProviderFragment> copyNowFragment, codeNow;
        RequireSucceeded(copyNow.query_to(copyNowFragment.put()), "copy fragment after scroll");
        RequireSucceeded(copyNowFragment->Navigate(NavigateDirection_Parent, codeNow.put()), "copy owner after scroll");
        SAFEARRAY* hitId  = nullptr;
        SAFEARRAY* codeId = nullptr;
        RequireSucceeded(hit->GetRuntimeId(&hitId), "found element runtime id");
        RequireSucceeded(codeNow->GetRuntimeId(&codeId), "code element runtime id");
        const auto sameId = [](SAFEARRAY* a, SAFEARRAY* b)
        {
            LONG lowA{}, highA{}, lowB{}, highB{};
            if (! a || ! b || FAILED(SafeArrayGetLBound(a, 1, &lowA)) || FAILED(SafeArrayGetUBound(a, 1, &highA)) || FAILED(SafeArrayGetLBound(b, 1, &lowB)) ||
                FAILED(SafeArrayGetUBound(b, 1, &highB)) || highA - lowA != highB - lowB)
                return false;
            for (LONG i = 0; i <= highA - lowA; ++i)
            {
                int x{}, y{};
                LONG ia = lowA + i, ib = lowB + i;
                if (FAILED(SafeArrayGetElement(a, &ia, &x)) || FAILED(SafeArrayGetElement(b, &ib, &y)) || x != y)
                    return false;
            }
            return true;
        };
        const bool same = sameId(hitId, codeId);
        if (hitId)
            SafeArrayDestroy(hitId);
        if (codeId)
            SafeArrayDestroy(codeId);
        Require(same, "the element at the shown position of the code block is the code element");
    }
    std::cout << "  W5.3 scrolled: before (" << codeBefore.left << ", " << codeBefore.top << ", " << codeBefore.width << ", " << codeBefore.height
              << "), expected (" << codeShown.left << ", " << codeShown.top << "), reported (" << reported.left << ", " << reported.top << ", "
              << reported.width << ", " << reported.height << "), type " << ReadProviderLongProperty(*hitSimple.get(), UIA_ControlTypePropertyId, "found type")
              << "\n";
    Require(std::abs(reported.left - codeShown.left) <= 1.5 && std::abs(reported.top - codeShown.top) <= 1.5 &&
                std::abs(reported.width - codeShown.width) <= 1.5 && std::abs(reported.height - codeShown.height) <= 1.5,
            "the element at the shown code block reports the shown rectangle inside a scrolled panel");
}
void SemanticFootnoteNavigation(bool embedded)
{
    using namespace RichText;
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    const std::wstring source = L"[^n]: **body**\n\nmain[^n] again[^n]\n";
    fixture.editor->SetText(source);
    fixture.Publish();
    auto simple    = fixture.Simple();
    auto reference = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
    auto backlink1 = FindNamedSemanticPart(*simple.get(), L"Return to reference 1 for footnote 1");
    auto backlink2 = FindNamedSemanticPart(*simple.get(), L"Return to reference 2 for footnote 1");
    Require(reference && backlink1 && backlink2, "both hosts expose independently reachable footnote reference and repeated backlink providers");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextRangeProvider> referenceRange, backlinkRange;
    RequireSucceeded(text->RangeFromChild(reference.get(), referenceRange.put()), "numbered reference raw range");
    Require(ReadTextRangeText(*referenceRange.get(), -1, "raw reference spelling") == L"[^n]", "superscript UIA child retains the exact raw marker");
    RequireSucceeded(text->RangeFromChild(backlink2.get(), backlinkRange.put()), "generated backlink raw range");
    Require(ReadTextRangeText(*backlinkRange.get(), -1, "generated backlink source").empty(), "backlinks invent no raw text or replacement interval");
    wil::com_ptr_nothrow<IRawElementProviderSimple> enclosing;
    RequireSucceeded(backlinkRange->GetEnclosingElement(enclosing.put()), "explicit backlink enclosing identity");
    Require(ReadProviderStringProperty(*enclosing.get(), UIA_NamePropertyId, "explicit backlink identity") == L"Return to reference 2 for footnote 1",
            "equal-ACP generated children retain explicit RangeFromChild identity");
    wil::com_ptr_nothrow<IUnknown> invocation;
    RequireSucceeded(reference->GetPatternProvider(UIA_InvokePatternId, invocation.put()), "footnote Invoke availability");
    wil::com_ptr_nothrow<IInvokeProvider> forward, back1, back2;
    Require(invocation != nullptr, "internal footnote links advertise Invoke");
    RequireSucceeded(invocation.query_to(forward.put()), "forward Invoke");
    RequireSucceeded(backlink1.query_to(back1.put()), "first backlink Invoke");
    RequireSucceeded(backlink2.query_to(back2.put()), "second backlink Invoke");
    const auto revision = fixture.editor->Revision();
    const auto focus    = fixture.controls->GetFocusControl();
    const auto body     = source.find(L"**body**");
    const auto first = source.find(L"[^n]", source.find(L"main")), second = source.find(L"[^n]", first + 1u);
    const auto beforeKeyboard = fixture.editor->GetSelection();
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_TAB, MK_CONTROL) && fixture.editor->OnKeyDown(*fixture.controls, VK_TAB, MK_CONTROL) &&
                fixture.editor->GetSelection() == beforeKeyboard,
            "Ctrl+Tab traverses distinct generated backlinks without editing or inventing a source selection");
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_RETURN, MK_CONTROL) && fixture.editor->GetSelection() == Selection{second, second + 4u},
            "Ctrl+Enter activates the focused second generated backlink");
    Require(fixture.editor->OnKeyDown(*fixture.controls, VK_TAB, MK_CONTROL | MK_SHIFT) &&
                fixture.editor->OnKeyDown(*fixture.controls, VK_RETURN, MK_CONTROL) && fixture.editor->GetSelection() == Selection{second, second + 4u},
            "reverse traversal wraps to the last generated backlink after navigation");
    RequireSucceeded(forward->Invoke(), "forward internal navigation");
    Require(fixture.editor->GetSelection() == Selection{body, body}, "forward navigation enters the exact definition content source");
    RequireSucceeded(back1->Invoke(), "first repeated backlink");
    Require(fixture.editor->GetSelection() == Selection{first, first + 4u}, "first backlink selects its complete original marker");
    RequireSucceeded(back2->Invoke(), "second repeated backlink");
    Require(fixture.editor->GetSelection() == Selection{second, second + 4u}, "second backlink selects its distinct original marker");
    Require(fixture.editor->Revision() == revision && ! fixture.editor->CanUndo() && fixture.controls->GetFocusControl() == focus,
            "UIA navigation preserves source/history and logical focus");
    fixture.editor->SetReadOnly(true);
    fixture.Publish();
    RequireSucceeded(forward->Invoke(), "read-only footnote navigation");
    fixture.editor->SetReadOnly(false);
    fixture.Publish();
    std::atomic<bool> done = false;
    HRESULT dispatched     = E_FAIL;
    std::jthread worker([&]
    {
        dispatched = back2->Invoke();
        done.store(true, std::memory_order_release);
    });
    const auto deadline = GetTickCount64() + 12000u;
    while (! done.load(std::memory_order_acquire) && GetTickCount64() < deadline)
    {
        fixture.Pump();
        Sleep(1u);
    }
    Require(done.load(std::memory_order_acquire), "footnote Invoke dispatch completes within its independent deadline");
    worker.join();
    Require(dispatched == (embedded ? RPC_E_WRONG_THREAD : S_OK), "native footnote Invoke dispatches to owner while embedded refuses foreign mutation");
    fixture.editor->SetEnabled(false);
    fixture.Publish();
    Require(forward->Invoke() == UIA_E_ELEMENTNOTENABLED, "disabled footnote Invoke is unavailable");
    fixture.editor->SetEnabled(true);
    fixture.Publish();
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    const auto link   = FindClientPart(client, editor, UIA_HyperlinkControlTypeId);
    Require(link && client.TextRangeFromChild(editor, link) == L"[^n]",
            "actual native/application-bridged clients see exact source behind superscript references");
    fixture.editor->SetMarkdownRenderingEnabled(false);
    Require(forward->Invoke() == UIA_E_ELEMENTNOTAVAILABLE && back2->Invoke() == UIA_E_ELEMENTNOTAVAILABLE,
            "presentation withdrawal immediately retires internal navigation providers");
    fixture.editor->SetMarkdownRenderingEnabled(true);
    fixture.Publish();
    reference = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
    forward.reset();
    RequireSucceeded(reference.query_to(forward.put()), "navigation after presentation re-enable");
    const auto publication = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    auto* sourceAdapter    = static_cast<RichAccessibilityEditor*>(fixture.editor);
    sourceAdapter->RebindForTest(nullptr);
    sourceAdapter->RebindForTest(fixture.controls);
    fixture.Publish();
    Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls) == publication && forward->Invoke() == UIA_E_ELEMENTNOTAVAILABLE,
            "owner rebinding retires actions even when immutable CPU footnotes are reused");
    reference = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
    backlink2 = FindNamedSemanticPart(*simple.get(), L"Return to reference 2 for footnote 1");
    forward.reset();
    back2.reset();
    RequireSucceeded(reference.query_to(forward.put()), "navigation from rebound owner");
    RequireSucceeded(backlink2.query_to(back2.put()), "backlink from rebound owner");
    fixture.editor->SetText(source + L"changed");
    Require(forward->Invoke() == UIA_E_ELEMENTNOTAVAILABLE && back2->Invoke() == UIA_E_ELEMENTNOTAVAILABLE,
            "source mutation immediately retires old reference and backlink actions before another publication");
    for (const std::wstring_view nested : {L"- [^n]: note\n\nmain[^n]\n", L"> - [^n]: note\n\nmain[^n]\n", L"- outer\n  [^n]: note\n\nmain[^n]\n"})
    {
        fixture.editor->SetText(std::wstring(nested));
        fixture.Publish();
        auto sourceText  = TextProvider(fixture);
        const auto label = nested.find(L"[^n]");
        auto hidden      = AsciiRange(*sourceText.get(), label, label + 1u);
        wil::com_ptr_nothrow<IRawElementProviderSimple> owner;
        RequireSucceeded(hidden->GetEnclosingElement(owner.put()), "moved definition hidden-label source owner");
        bool inFooter{};
        for (unsigned depth = 0u; owner && depth < 12u; ++depth)
        {
            if (ReadProviderStringProperty(*owner.get(), UIA_NamePropertyId, "moved source ancestry") == L"Footnote 1")
            {
                inFooter = true;
                break;
            }
            wil::com_ptr_nothrow<IRawElementProviderFragment> fragment, parent;
            RequireSucceeded(owner.query_to(fragment.put()), "moved source fragment");
            RequireSucceeded(fragment->Navigate(NavigateDirection_Parent, parent.put()), "moved source semantic parent");
            owner.reset();
            if (parent)
                RequireSucceeded(parent.query_to(owner.put()), "moved source parent provider");
        }
        Require(inFooter, "hidden definition source belongs to the footer tree instead of its former declaration list");
        const auto outer = nested.find(L"outer");
        if (outer != std::wstring_view::npos)
        {
            const auto note = nested.find(L"note");
            auto mixed      = AsciiRange(*sourceText.get(), outer, note + 1u);
            owner.reset();
            RequireSucceeded(mixed->GetEnclosingElement(owner.put()), "source selection spanning retained list and moved footer");
            Require(ReadProviderLongProperty(*owner.get(), UIA_ControlTypePropertyId, "mixed source common ancestor") == UIA_DocumentControlTypeId,
                    "a source range containing original list text and moved footer text has the document as its common display ancestor");
        }
    }
    const std::wstring overlapping = L"one <a href='#x'>known[^n]</a>\n\n[^n]: note\n";
    fixture.editor->SetText(overlapping);
    fixture.Publish();
    auto literalRoot = fixture.Simple();
    auto onlyLink    = FindSemanticPart(*literalRoot.get(), UIA_HyperlinkControlTypeId);
    Require(onlyLink &&
                ReadProviderStringProperty(*onlyLink.get(), UIA_NamePropertyId, "nonoverlapping fallback action") == L"Return to reference 1 for footnote 1",
            "native/embedded overlapping HTML anchors retain literal source and expose only the footer's independent backlink action");
    wil::com_ptr_nothrow<IInvokeProvider> fallbackBacklink;
    RequireSucceeded(onlyLink.query_to(fallbackBacklink.put()), "literal source backlink Invoke");
    RequireSucceeded(fallbackBacklink->Invoke(), "backlink to literal overlapping anchor source");
    const auto marker = overlapping.find(L"[^n]");
    Require(fixture.editor->GetSelection() == Selection{marker, marker + 4u}, "literal fallback navigation still selects the exact original raw marker");
}
void TestRichSemanticStaleCellCreation()
{
#if DXUI_ENABLE_DIAGNOSTICS
    RichAccessibilityFixture fixture(false, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
    fixture.editor->SetText(L"| a | b |\n| - | - |\n| x | y |\n");
    fixture.Publish();
    auto simple = fixture.Simple();
    auto table  = FindSemanticPart(*simple.get(), UIA_TableControlTypeId);
    Require(table != nullptr, "semantic table exists for the peer creation race");
    wil::com_ptr_nothrow<IGridProvider> grid;
    RequireSucceeded(table.query_to(grid.put()), "semantic table exposes GridPattern");
    wil::unique_event entered(CreateEventW(nullptr, TRUE, FALSE, nullptr)), release(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Require(entered && release, "create semantic peer race events");
    DebugSetAccessibilityPeerCreationGateForTest(fixture.Hwnd(), entered.get(), release.get());
    std::atomic<HRESULT> result{E_PENDING};
    wil::com_ptr_nothrow<IRawElementProviderSimple> cell;
    std::jthread worker;
    bool armed         = true;
    const auto cleanup = wil::scope_exit([&]() noexcept
    {
        static_cast<void>(SetEvent(release.get()));
        if (worker.joinable())
            worker.join();
        if (armed)
            DebugSetAccessibilityPeerCreationGateForTest(nullptr, nullptr, nullptr);
    });
    worker             = std::jthread([&]() noexcept { result.store(grid->GetItem(0, 0, cell.put()), std::memory_order_release); });
    Require(WaitForSingleObject(entered.get(), 5000u) == WAIT_OBJECT_0, "pause semantic cell creation before its epoch check");
    fixture.editor->SetText(L"replacement");
    fixture.Publish();
    Require(SetEvent(release.get()) != FALSE, "resume retired semantic cell creation");
    worker.join();
    DebugSetAccessibilityPeerCreationGateForTest(nullptr, nullptr, nullptr);
    armed = false;
    Require(result.load(std::memory_order_acquire) == UIA_E_ELEMENTNOTAVAILABLE && ! cell,
            "a retired semantic cell reports unavailable instead of allocation failure");
#endif
}
bool SemanticStructureAndTasks(bool embedded)
{
    bool toggledEvent = false;
    {
        RichAccessibilityFixture fixture(embedded, true, true);
        fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
        const std::wstring source =
            L"# Head\n\n[label](https://example.invalid) ![image alt](image)\n\n- [ ] task\n\n| A | B | C |\n| --- | --- | --- |\n| value |\n";
        fixture.editor->SetText(source);
        fixture.editor->SetSelection({5u, 2u});
        fixture.Publish();
        auto simple = fixture.Simple();
        auto task   = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
        auto link   = FindSemanticPart(*simple.get(), UIA_HyperlinkControlTypeId);
        auto image  = FindSemanticPart(*simple.get(), UIA_ImageControlTypeId);
        auto table  = FindSemanticPart(*simple.get(), UIA_TableControlTypeId);
        Require(task && link && image && table, "native and embedded provider trees contain task/link/image/table structure");
        wil::com_ptr_nothrow<IUnknown> invocation;
        RequireSucceeded(link->GetPatternProvider(UIA_InvokePatternId, invocation.put()), "inert link pattern query");
        Require(! invocation && ReadProviderStringProperty(*image.get(), UIA_NamePropertyId, "image alternative") == L"image alt",
                "unhandled external links stay inert and images expose their native alternatives");
        wil::com_ptr_nothrow<ITextProvider> text;
        RequireSucceeded(simple.query_to(text.put()), "structured source pattern");
        wil::com_ptr_nothrow<ITextRangeProvider> taskRange, paddedRange;
        RequireSucceeded(text->RangeFromChild(task.get(), taskRange.put()), "task source from child");
        Require(ReadTextRangeText(*taskRange.get(), -1, "task raw range") == L"[ ]", "task child owns exact three-unit marker");
        Require(text->RangeFromChild(simple.get(), paddedRange.put()) == E_INVALIDARG && ! paddedRange, "foreign/nonchild element is rejected");
        wil::com_ptr_nothrow<IGridProvider> grid;
        RequireSucceeded(table.query_to(grid.put()), "semantic table provider");
        int rows = 0, columns = 0;
        RequireSucceeded(grid->get_RowCount(&rows), "semantic table rows");
        RequireSucceeded(grid->get_ColumnCount(&columns), "semantic table columns");
        Require(rows == 2 && columns == 3, "table includes header row and multiple generated padded cells");
        wil::com_ptr_nothrow<IRawElementProviderSimple> padded;
        RequireSucceeded(grid->GetItem(1, 1, padded.put()), "padded semantic table cell");
        wil::com_ptr_nothrow<IRawElementProviderSimple> invalidCell;
        Require(grid->GetItem(-1, 0, invalidCell.put()) == E_INVALIDARG && ! invalidCell, "invalid table coordinate fails");
        RequireSucceeded(text->RangeFromChild(padded.get(), paddedRange.put()), "padded cell source range");
        Require(ReadTextRangeText(*paddedRange.get(), -1, "padded raw source").empty(), "padding adds no invented source units");
        wil::com_ptr_nothrow<IRawElementProviderSimple> enclosing;
        RequireSucceeded(paddedRange->GetEnclosingElement(enclosing.put()), "padded affinity enclosing cell");
        Require(ReadProviderLongProperty(*enclosing.get(), UIA_ControlTypePropertyId, "padded enclosing type") == UIA_TextControlTypeId,
                "explicit RangeFromChild retains cell identity when multiple padded cells share an ACP");
        wil::com_ptr_nothrow<IGridItemProvider> firstEnclosingCell;
        RequireSucceeded(enclosing.query_to(firstEnclosingCell.put()), "padded enclosing grid item");
        int firstColumn = -1;
        RequireSucceeded(firstEnclosingCell->get_Column(&firstColumn), "first padded enclosing column");
        wil::com_ptr_nothrow<IRawElementProviderSimple> secondPadded;
        RequireSucceeded(grid->GetItem(1, 2, secondPadded.put()), "second cell at shared raw ACP");
        wil::com_ptr_nothrow<ITextRangeProvider> secondRange, secondClone;
        RequireSucceeded(text->RangeFromChild(secondPadded.get(), secondRange.put()), "second padded raw range");
        RequireSucceeded(secondRange->Clone(secondClone.put()), "clone distinct padded affinity");
        wil::com_ptr_nothrow<IRawElementProviderSimple> secondEnclosing;
        RequireSucceeded(secondClone->GetEnclosingElement(secondEnclosing.put()), "cloned second padded enclosing element");
        wil::com_ptr_nothrow<IGridItemProvider> secondEnclosingCell;
        RequireSucceeded(secondEnclosing.query_to(secondEnclosingCell.put()), "second padded enclosing grid item");
        int secondColumn = -1;
        RequireSucceeded(secondEnclosingCell->get_Column(&secondColumn), "second padded enclosing column");
        Require(firstColumn == 1 && secondColumn == 2 && ReadTextRangeText(*secondClone.get(), -1, "second padded source").empty(),
                "equal-ACP empty ranges and clones retain their distinct explicit child identity");
        wil::com_ptr_nothrow<IGridItemProvider> cell;
        RequireSucceeded(padded.query_to(cell.put()), "semantic table item");
        int row = -1, column = -1;
        RequireSucceeded(cell->get_Row(&row), "padded row coordinate");
        RequireSucceeded(cell->get_Column(&column), "padded column coordinate");
        Require(row == 1 && column == 1, "cell exposes semantic coordinates");
        SAFEARRAY* headers = nullptr;
        wil::com_ptr_nothrow<ITableItemProvider> tableItem;
        RequireSucceeded(padded.query_to(tableItem.put()), "semantic table header relation");
        RequireSucceeded(tableItem->GetColumnHeaderItems(&headers), "padded cell column header");
        Require(headers && headers->rgsabound[0].cElements == 1u, "each padded cell reaches its column header");
        SafeArrayDestroy(headers);
        wil::com_ptr_nothrow<IRawElementProviderFragment> taskFragment;
        RequireSucceeded(task.query_to(taskFragment.put()), "task bounds fragment");
        UiaRect bounds{};
        RequireSucceeded(taskFragment->get_BoundingRectangle(&bounds), "native task painted bounds");
        Require(bounds.width > 0.0 && bounds.height > 0.0, "task bounds follow acknowledged native geometry");
        UiaTest::Client client(
            fixture.Hwnd(), {.automationEvents = {UIA_Text_TextChangedEventId}, .properties = {UIA_ToggleToggleStatePropertyId}}, [&] { fixture.Pump(); });
        const auto editor      = FindEditor(client, client.Root());
        const auto clientTask  = FindClientPart(client, editor, UIA_CheckBoxControlTypeId);
        const auto clientTable = FindClientPart(client, editor, UIA_TableControlTypeId);
        Require(clientTask && clientTable && client.TextRangeFromChild(editor, clientTask) == L"[ ]" &&
                    client.TextRangeFromChild(editor, clientTable).find(L"| A | B | C |") != std::wstring::npos,
                "real UIA clients map reachable semantic children back to complete raw ranges");
        const auto all = client.InspectTextRange(editor, {});
        Require(client.Same(all.enclosing, editor) && all.children.size() >= 4u,
                "DocumentRange exposes immediate semantic children and the document enclosing element");
        const auto beforeSelection = fixture.editor->GetSelection();
        const auto mark            = client.Mark();
        RequireSucceeded(client.Toggle(clientTask), "actual native/embedded UIA task toggle");
        fixture.Publish();
        Require(fixture.editor->GetText().find(L"[x] task") != std::wstring::npos && fixture.editor->GetSelection() == beforeSelection &&
                    fixture.editor->CanUndo(),
                "task action changes one raw state character and preserves backward selection");
        Require(client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                 [&]
        {
            const auto events = client.DistinctSince(mark);
            return std::ranges::any_of(events, [](const auto& event) { return event.id == UIA_Text_TextChangedEventId && event.automationId == EditorId; });
        }),
                "task action publishes source TextChanged to the reachable client");
        toggledEvent = client.WaitUntil(UiaTest::Client::kNotificationDeadlineMs,
                                        [&]
        {
            const auto events = client.DistinctSince(mark);
            return std::ranges::any_of(events,
                                       [](const auto& event)
            {
                return event.kind == UiaTest::EventKind::Property && event.id == UIA_ToggleToggleStatePropertyId &&
                       event.controlType == UIA_CheckBoxControlTypeId && event.value == std::to_wstring(ToggleState_On);
            });
        });
        VARIANT retired{};
        Require(task->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "old semantic fragments retire at source publication");
        Require(fixture.editor->Undo() && fixture.editor->GetText() == source && fixture.editor->GetSelection() == beforeSelection,
                "one undo restores exact task spelling and selection");
        fixture.Publish();
        task = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
        wil::com_ptr_nothrow<IToggleProvider> toggle;
        RequireSucceeded(task.query_to(toggle.put()), "current task toggle pattern");
        fixture.editor->SetReadOnly(true);
        fixture.Publish();
        Require(toggle->Toggle() == UIA_E_INVALIDOPERATION, "read-only task action is rejected before mutation");
        fixture.editor->SetTaskTogglePolicy(RichTextTaskTogglePolicy::AlwaysInteractive);
        Require(toggle->Toggle() == UIA_E_ELEMENTNOTAVAILABLE, "changing task policy retires old task peers");
        fixture.Publish();
        task = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
        toggle.reset();
        RequireSucceeded(task.query_to(toggle.put()), "interactive read-only task toggle pattern");
        RequireSucceeded(toggle->Toggle(), "opt-in read-only task toggles through UIA");
        Require(fixture.editor->GetText() != source && fixture.editor->IsReadOnly(), "task policy changes only the marker while remaining read-only");
        fixture.editor->SetReadOnly(false);
        Require(fixture.editor->Undo() && fixture.editor->GetText() == source, "opt-in read-only task toggle records one undo transaction");
        fixture.editor->SetTaskTogglePolicy(RichTextTaskTogglePolicy::EditableOnly);
        fixture.Publish();
        task = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
        toggle.reset();
        RequireSucceeded(task.query_to(toggle.put()), "task peer after restoring default policy");
        fixture.editor->SetEnabled(false);
        fixture.Publish();
        Require(toggle->Toggle() == UIA_E_ELEMENTNOTENABLED && fixture.editor->GetText() == source, "disabled task action preserves exact source");
        fixture.editor->SetEnabled(true);
        fixture.Publish();
        const auto epoch = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        fixture.editor->SetMarkdownRenderingEnabled(false);
        fixture.Publish();
        fixture.editor->SetMarkdownRenderingEnabled(true);
        fixture.Publish();
        Require(epoch && fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls)->Identity() != epoch->Identity() &&
                    toggle->Toggle() == UIA_E_ELEMENTNOTAVAILABLE,
                "same-source rendering restart cannot resurrect old child identity");
        fixture.controls->SetRoot(std::make_unique<RichTextEditor>(L"replacement"));
        fixture.Publish();
        Require(table->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE, "root replacement disconnects structured parts");
    }
    return toggledEvent;
}
void SemanticActionComposition(bool nativeAdapter, bool footnote = false)
{
    // A borrowed surface provides prepared semantic geometry without an HWND.
    // Its native backend exercises the real IMM adapter without desktop focus;
    // attached-window IMM deliberately requires OS focus and is a separate gate.
    RichAccessibilityFixture fixture(true, true, true);
    if (nativeAdapter)
    {
        fixture.controls->SetTextInputBackend(TextInputBackend::Native);
        fixture.controls->SetFocusControl(fixture.editor, false);
    }
    fixture.editor->SetMarkdownAnalysisProfile(footnote ? RichText::MarkdownProfile::RichMarkdown : RichText::MarkdownProfile::Gfm029);
    const std::wstring source = footnote ? L"main[^n]\r\n\r\n[^n]: body\r\n" : L"- [ ] task\r\n";
    const auto insertion      = footnote ? 4u : 10u;
    fixture.editor->SetText(source);
    fixture.editor->SetSelection({insertion, insertion});
    fixture.Publish();
    auto simple = fixture.Simple();
    if (! nativeAdapter)
    {
        EmbeddedTextInputSnapshot snapshot;
        RequireSucceeded(fixture.view.ReadTextInput(snapshot), "read semantic task composition base");
        auto preview = snapshot.state;
        preview.text.insert(insertion, L"\u4eee");
        preview.caretIndex = insertion + 1u;
        preview.selectionAnchorIndex.reset();
        preview.compositionStartIndex = insertion;
        preview.compositionEndIndex   = insertion + 1u;
        RequireSucceeded(fixture.view.ApplyTextInput(snapshot.revision, preview, EmbeddedTextInputAction::Preview), "preview task source composition");
    }
    else
    {
        bool handled = false;
        fixture.controls->HandleMessage(nullptr, WM_IME_STARTCOMPOSITION, 0, 0, handled);
        Require(handled, "synthetic native semantic composition starts without taking focus");
        NativeTextInputImePayload payload;
        payload.hasCompositionString = true;
        payload.compositionString    = L"\u4eee";
        fixture.controls->DebugSetNativeTextInputImePayloadForTest(payload);
        fixture.controls->HandleMessage(nullptr, WM_IME_COMPOSITION, 0, GCS_COMPSTR, handled);
        Require(handled, "production native adapter accepts the synthetic source preview");
    }
    fixture.Publish();
    auto action              = FindSemanticPart(*simple.get(), footnote ? UIA_HyperlinkControlTypeId : UIA_CheckBoxControlTypeId);
    const auto previewSource = fixture.editor->GetText();
    HRESULT result{};
    if (footnote)
    {
        wil::com_ptr_nothrow<IInvokeProvider> invoke;
        RequireSucceeded(action.query_to(invoke.put()), "composing footnote action");
        result = invoke->Invoke();
    }
    else
    {
        wil::com_ptr_nothrow<IToggleProvider> toggle;
        RequireSucceeded(action.query_to(toggle.put()), "composing task action");
        result = toggle->Toggle();
    }
    Require(result == UIA_E_INVALIDOPERATION && fixture.editor->GetText() == previewSource && ! fixture.editor->CanUndo(),
            "active native/embedded composition blocks semantic task edits and footnote selection changes without history");
    if (! nativeAdapter)
    {
        EmbeddedTextInputSnapshot snapshot;
        RequireSucceeded(fixture.view.ReadTextInput(snapshot), "read cancellation identity");
        RequireSucceeded(fixture.view.ApplyTextInput(snapshot.revision, snapshot.state, EmbeddedTextInputAction::Cancel), "cancel semantic source preview");
    }
    else
    {
        bool handled = false;
        fixture.controls->HandleMessage(nullptr, WM_IME_ENDCOMPOSITION, 0, 0, handled);
        Require(handled, "native source preview cancels through production adapter");
    }
    fixture.Publish();
    Require(fixture.editor->GetText() == source && ! fixture.editor->CanUndo(), "composition cancellation restores exact CRLF task source");
}
void SemanticSourceActionComposition(bool nativeAdapter, bool inlineMath = false)
{
    using namespace RichText;
    for (const bool alreadyEditing : {false, true})
    {
        // Native IMM on a borrowed surface uses the production text store
        // without taking OS focus. Physical HWND IME remains a separate gate.
        RichAccessibilityFixture fixture(true, true, true);
        if (nativeAdapter)
        {
            fixture.controls->SetTextInputBackend(TextInputBackend::Native);
            fixture.controls->SetFocusControl(fixture.editor, false);
        }
        fixture.editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        const std::wstring source = inlineMath ? L"before $A$ after" : L"```mermaid\r\ngraph TD;A-->B\r\n```\r\n";
        const auto insertion      = source.find(L'A');
        fixture.editor->SetText(source);
        fixture.editor->SetSelection({insertion, insertion});
        fixture.Publish();
        if (alreadyEditing)
        {
            Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F2, 0u), "enter source before composition");
            fixture.editor->SetSelection({insertion, insertion});
            fixture.Publish();
        }
        if (nativeAdapter)
        {
            bool handled = false;
            fixture.controls->HandleMessage(nullptr, WM_IME_STARTCOMPOSITION, 0, 0, handled);
            Require(handled, "native source action composition starts");
            NativeTextInputImePayload payload;
            payload.hasCompositionString = true;
            payload.compositionString    = L"\u4eee";
            fixture.controls->DebugSetNativeTextInputImePayloadForTest(payload);
            fixture.controls->HandleMessage(nullptr, WM_IME_COMPOSITION, 0, GCS_COMPSTR, handled);
            Require(handled, "native source preview uses the production adapter");
        }
        else
        {
            EmbeddedTextInputSnapshot snapshot;
            RequireSucceeded(fixture.view.ReadTextInput(snapshot), "read object source composition base");
            auto preview = snapshot.state;
            preview.text.insert(insertion, L"\u4eee");
            preview.caretIndex = insertion + 1u;
            preview.selectionAnchorIndex.reset();
            preview.compositionStartIndex = insertion;
            preview.compositionEndIndex   = insertion + 1u;
            RequireSucceeded(fixture.view.ApplyTextInput(snapshot.revision, preview, EmbeddedTextInputAction::Preview), "embedded raw object preview");
        }
        fixture.Publish();
        const auto semantic = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
        Require(semantic != nullptr, "composing object retains acknowledged literal/native semantics");
        auto simple = fixture.Simple();
        wil::com_ptr_nothrow<IRawElementProviderSimple> object;
        for (std::size_t i = 0u; i < semantic->Elements().size(); ++i)
            if (semantic->SourceEditingRange(i))
            {
                object = FindNamedSemanticPart(*simple.get(), semantic->Elements()[i].name);
                break;
            }
        Require(object != nullptr, "composing source action remains a reachable fragment");
        wil::com_ptr_nothrow<IUnknown> pattern;
        RequireSucceeded(object->GetPatternProvider(UIA_InvokePatternId, pattern.put()), "composing source action pattern");
        wil::com_ptr_nothrow<IInvokeProvider> invoke;
        RequireSucceeded(pattern.query_to(invoke.put()), "composing source action");
        const auto previewSource = fixture.editor->GetText();
        Require(invoke->Invoke() == UIA_E_INVALIDOPERATION && ! fixture.editor->OnKeyDown(*fixture.controls, VK_F2, 0u) &&
                    fixture.editor->GetSemanticSourceRegion().has_value() == alreadyEditing && fixture.editor->GetText() == previewSource &&
                    ! fixture.editor->CanUndo(),
                "active native/embedded composition blocks both source entry and exit without source/history mutation");
        if (nativeAdapter)
        {
            bool handled = false;
            fixture.controls->HandleMessage(nullptr, WM_IME_ENDCOMPOSITION, 0, 0, handled);
            Require(handled, "native object source preview cancels");
        }
        else
        {
            EmbeddedTextInputSnapshot snapshot;
            RequireSucceeded(fixture.view.ReadTextInput(snapshot), "read object cancellation identity");
            RequireSucceeded(fixture.view.ApplyTextInput(snapshot.revision, snapshot.state, EmbeddedTextInputAction::Cancel),
                             "cancel embedded object source preview");
        }
        fixture.Publish();
        Require(fixture.editor->GetText() == source && ! fixture.editor->CanUndo() && fixture.editor->GetSemanticSourceRegion().has_value() == alreadyEditing,
                "composition cancellation restores exact source and its prior presentation session");
        Require(fixture.editor->OnKeyDown(*fixture.controls, VK_F2, 0u), "source presentation action works again after composition cancellation");
    }
}
void SemanticCompositionBindingAndRetirement(bool embedded)
{
    SemanticActionComposition(! embedded);
    SemanticActionComposition(! embedded, true);
    // This fixture separately qualifies the native HWND/application-bridged
    // semantic provider lifetime. Neither fixture takes desktop focus.
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::Gfm029);
    fixture.editor->SetText(L"- [ ] task\r\n");
    fixture.Publish();
    auto simple = fixture.Simple();
    auto task   = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
    wil::com_ptr_nothrow<IToggleProvider> toggle;
    RequireSucceeded(task.query_to(toggle.put()), "task before owner binding change");
    const auto publication = fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls);
    auto* editor           = static_cast<RichAccessibilityEditor*>(fixture.editor);
    editor->RebindForTest(nullptr);
    editor->RebindForTest(fixture.controls);
    fixture.Publish();
    Require(fixture.editor->GetAcknowledgedSemanticDocument(*fixture.controls) == publication && toggle->Toggle() == UIA_E_ELEMENTNOTAVAILABLE,
            "same-path same-source owner rebinding retires old fragments even when immutable CPU semantics are reused");
    task = FindSemanticPart(*simple.get(), UIA_CheckBoxControlTypeId);
    toggle.reset();
    RequireSucceeded(task.query_to(toggle.put()), "task from current owner binding");
    size_t notices = 0u;
    std::wstring observed;
    fixture.editor->SetOnTextChanged([&]
    {
        ++notices;
        observed = fixture.editor->GetText();
        fixture.controls->SetRoot(std::make_unique<Label>(L"retired by task callback"));
    });
    RequireSucceeded(toggle->Toggle(), "task callback may destroy its editor after commit");
    fixture.Publish();
    VARIANT retired{};
    Require(notices == 1u && observed == L"- [x] task\r\n" && task->GetPropertyValue(UIA_NamePropertyId, &retired) == UIA_E_ELEMENTNOTAVAILABLE,
            "reentrant destruction leaves one exact committed source edit and disconnects the old provider");
}
void TestRichTextAccessibilityWindowSemanticCompositionBindingAndRetirement()
{
    // The rootless native IMM probe also uses the application UIA bridge, which
    // requires an STA. The lifetime half still attaches an actual native HWND.
    EmbeddedCase([](bool) { SemanticCompositionBindingAndRetirement(false); });
}
void TestRichTextAccessibilityEmbeddedSemanticCompositionBindingAndRetirement()
{
    EmbeddedCase(SemanticCompositionBindingAndRetirement);
}
void TestRichTextAccessibilityWindowSemanticAttributesAndFormats()
{
    SemanticAttributesAndFormats(false);
}
void TestRichTextAccessibilityEmbeddedSemanticAttributesAndFormats()
{
    EmbeddedCase(SemanticAttributesAndFormats);
}
void TestRichTextAccessibilityWindowSemanticStructureAndTasks()
{
    static_cast<void>(
        CheckDxUiTestResult(SemanticStructureAndTasks(false), "semantic task publishes ToggleState from a reachable successor peer to an actual UIA client"));
}
void TestRichTextAccessibilityEmbeddedSemanticStructureAndTasks()
{
    bool emitted = false;
    EmbeddedCase([&](bool embedded) { emitted = SemanticStructureAndTasks(embedded); });
    static_cast<void>(CheckDxUiTestResult(emitted, "semantic task publishes ToggleState from a reachable successor peer to an actual UIA client"));
}
void SemanticTomlValidationDiagnostic(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetMarkdownAnalysisProfile(RichText::MarkdownProfile::RichMarkdown);
    fixture.editor->SetText(L"+++\nkey = 1\nkey = 2\n+++\n");
    fixture.Publish();
    auto simple   = fixture.Simple();
    auto metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
    Require(metadata && ReadProviderStringProperty(*metadata.get(), UIA_HelpTextPropertyId, "invalid TOML help") == L"Invalid TOML front matter.",
            "window and embedded metadata expose the validation diagnostic");
    fixture.editor->SetText(L"+++\nkey = 1\n+++\n");
    fixture.Publish();
    metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
    Require(metadata &&
                ReadProviderStringProperty(*metadata.get(), UIA_HelpTextPropertyId, "repaired TOML help") == L"Invoke or press F2 to edit exact source.",
            "a valid replacement retires the invalid-content explanation");
    fixture.editor->SetText(L"---\nkey: *missing\n---\n");
    fixture.Publish();
    metadata = FindSemanticPart(*simple.get(), UIA_GroupControlTypeId);
    Require(metadata &&
                ReadProviderStringProperty(*metadata.get(), UIA_HelpTextPropertyId, "YAML alias help") == L"YAML front matter contains an unresolved alias.",
            "window and embedded metadata explain an unresolved YAML alias");
}
void TestRichTextAccessibilityTomlValidationDiagnostic()
{
    SemanticTomlValidationDiagnostic(false);
    EmbeddedCase(SemanticTomlValidationDiagnostic);
}
void TestRichTextAccessibilityWindowSemanticFrontMatterDiagnostics()
{
    SemanticFrontMatterDiagnostics(false);
}
void TestRichTextAccessibilityEmbeddedSemanticFrontMatterDiagnostics()
{
    EmbeddedCase(SemanticFrontMatterDiagnostics);
}
void TestRichTextAccessibilityWindowDiagramAlternatives()
{
    SemanticDiagramAlternatives(false);
}
void TestRichTextAccessibilityWindowMathLiteralFallback()
{
    SemanticMathLiteralFallback(false);
}
void TestRichTextAccessibilityEmbeddedMathLiteralFallback()
{
    EmbeddedCase(SemanticMathLiteralFallback);
}
void TestRichTextAccessibilityWindowLocalizedLabels()
{
    SemanticAccessibilityLabels(false);
}
void TestRichTextAccessibilityEmbeddedLocalizedLabels()
{
    EmbeddedCase(SemanticAccessibilityLabels);
}
void TestRichTextAccessibilityWindowPaperHeading()
{
    SemanticPaperHeading(false);
}
void TestRichTextAccessibilityEmbeddedPaperHeading()
{
    EmbeddedCase(SemanticPaperHeading);
}
void TestRichTextAccessibilityWindowDecodedImages()
{
    SemanticDecodedImages(false);
}
void TestRichTextAccessibilityEmbeddedDecodedImages()
{
    EmbeddedCase(SemanticDecodedImages);
}
void TestRichTextAccessibilityEmbeddedDiagramAlternatives()
{
    EmbeddedCase(SemanticDiagramAlternatives);
}
void TestRichTextAccessibilityWindowObjectSourceEditing()
{
    SemanticObjectSourceEditing(false);
    SemanticInlineMathSourceEditing(false);
    SemanticInlineLinkImageSourceEditing(false);
    SemanticWikiActivation(false);
    if (! CheckDxUiTestResult(SemanticDisclosure(false), "semantic disclosure publishes Expanded and Collapsed to an actual UIA client"))
        return;
    SemanticCallouts(false);
    SemanticProperties(false);
    SemanticOptionalDefinitionsAndAbbreviations(false);
#if DXUI_ENABLE_DIAGNOSTICS
    SemanticHtmlScriptFallback(false);
#endif
}
void TestRichTextAccessibilityWindowInlineStateEvents()
{
    static_cast<void>(CheckDxUiTestResult(SemanticInlineStateEvents(false),
                                          "semantic inline source publishes changed states and suppresses idempotent, superseded and rebound states"));
}
void TestRichTextAccessibilityEmbeddedInlineStateEvents()
{
    bool observed = false;
    EmbeddedCase([&](bool embedded) { observed = SemanticInlineStateEvents(embedded); });
    static_cast<void>(
        CheckDxUiTestResult(observed, "semantic inline source publishes changed states and suppresses idempotent, superseded and rebound states"));
}
void TestRichTextAccessibilityEmbeddedObjectSourceEditing()
{
    EmbeddedCase(SemanticObjectSourceEditing);
    EmbeddedCase(SemanticInlineMathSourceEditing);
    EmbeddedCase(SemanticInlineLinkImageSourceEditing);
    EmbeddedCase(SemanticWikiActivation);
    bool emitted = false;
    EmbeddedCase([&](bool embedded) { emitted = SemanticDisclosure(embedded); });
    if (! CheckDxUiTestResult(emitted, "semantic disclosure publishes Expanded and Collapsed to an actual UIA client"))
        return;
    EmbeddedCase(SemanticCallouts);
    EmbeddedCase(SemanticProperties);
    EmbeddedCase(SemanticOptionalDefinitionsAndAbbreviations);
#if DXUI_ENABLE_DIAGNOSTICS
    EmbeddedCase(SemanticHtmlScriptFallback);
#endif
}
void TestRichTextAccessibilityWindowSourceEditingComposition()
{
    EmbeddedCase([](bool)
    {
        SemanticSourceActionComposition(true);
        SemanticSourceActionComposition(true, true);
    });
}
void TestRichTextAccessibilityEmbeddedSourceEditingComposition()
{
    EmbeddedCase([](bool)
    {
        SemanticSourceActionComposition(false);
        SemanticSourceActionComposition(false, true);
    });
}
void TestRichTextAccessibilityWindowFootnoteNavigation()
{
    SemanticFootnoteNavigation(false);
}
void TestRichTextAccessibilityEmbeddedFootnoteNavigation()
{
    EmbeddedCase(SemanticFootnoteNavigation);
}
void DecorationAnnotations(bool embedded)
{
    RichAccessibilityFixture fixture(embedded, true, true);
    fixture.editor->SetText(L"alpha beta **gamma** [target](https://example.invalid)");
    fixture.editor->SetSelection({10u, 6u});
    const std::array overrides{RichText::AccessibilityTextOverride{RichText::AccessibilityTextId::SpellingAnnotation, L"Orthographe"},
                               RichText::AccessibilityTextOverride{RichText::AccessibilityTextId::Annotation, L"Note locale"}};
    fixture.editor->SetAccessibilityLabels(std::make_shared<const RichText::AccessibilityLabels>(overrides));
    fixture.Publish();
    UiaTest::Client client(fixture.Hwnd(), {}, [&] { fixture.Pump(); });
    const auto editor = FindEditor(client, client.Root());
    Require(editor != 0u, "annotation client reaches its editor through application parents");
    const auto source    = fixture.editor->Snapshot();
    const auto selection = fixture.editor->GetSelection();
    auto retainedLink    = FindSemanticPart(*fixture.Simple().get(), UIA_HyperlinkControlTypeId);
    Require(retainedLink != nullptr, "annotation fixture retains an unrelated semantic link peer");
    std::array decorations{RichTextDecoration{6u, 4u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Error},
                           RichTextDecoration{6u, 4u, RichTextDecorationKind::Background, RichTextDecorationRole::Accent},
                           RichTextDecoration{13u, 5u, RichTextDecorationKind::Underline, RichTextDecorationRole::Warning}};
    fixture.editor->SetDecorations(source, decorations);
    fixture.Publish();
    const auto privateDecoration = client.InspectAnnotations(editor, L"beta");
    Require(privateDecoration.types.empty() && privateDecoration.objects.empty() && ! privateDecoration.mixedTypes,
            "decorations expose no annotation unless explicitly opted in");
    wil::unique_variant linkName;
    RequireSucceeded(retainedLink->GetPropertyValue(UIA_NamePropertyId, &linkName), "private decoration preserves existing semantic link peer");
    Require(linkName.vt == VT_BSTR && std::wstring_view(linkName.bstrVal, SysStringLen(linkName.bstrVal)) == L"target",
            "paint-only decoration changes retain unrelated semantic identities");
    decorations[0].annotation = RichTextAnnotationKind::SpellingError;
    decorations[1].annotation = RichTextAnnotationKind::Highlight;
    decorations[2].annotation = RichTextAnnotationKind::Generic;
    fixture.editor->SetDecorations(source, decorations);
    fixture.Publish();
    const auto beta = client.InspectAnnotations(editor, L"beta");
    Require(beta.types == std::vector<LONG>{AnnotationType_SpellingError, AnnotationType_Highlighted} && beta.objects.size() == 2u && ! beta.mixedTypes &&
                ! beta.mixedObjects,
            "actual native/embedded clients receive distinct annotation types and objects");
    for (const auto& annotation : beta.objects)
        Require(annotation.targetIsEditor && annotation.parentIsEditor && annotation.source == L"beta",
                "annotation target, raw parent and RangeFromAnnotation share the exact source owner");
    Require(beta.objects[0].name == L"Orthographe" && beta.objects[0].type == AnnotationType_SpellingError,
            "annotation type names use the immutable localization dictionary");
    const auto gamma = client.InspectAnnotations(editor, L"gamma");
    Require(gamma.types == std::vector<LONG>{AnnotationType_Unknown} && gamma.objects.size() == 1u && gamma.objects[0].name == L"Note locale" &&
                gamma.objects[0].source == L"gamma",
            "generic annotations have a real localized type name and preserve hidden Markdown source ACPs");
    const auto mixed = client.InspectAnnotations(editor, {});
    Require(mixed.mixedTypes && mixed.mixedObjects, "ranges crossing annotation boundaries report mixed types and objects");
    const auto format = client.InspectTextRange(editor, L"et", {}, true);
    Require(format.text == L"beta", "format navigation stops at annotation boundaries within a plain source style run");
    auto text = TextProvider(fixture);
    wil::com_ptr_nothrow<ITextProvider2> text2;
    RequireSucceeded(text.query_to(text2.put()), "annotation provider Text2");
    wil::com_ptr_nothrow<ITextRangeProvider> document, range;
    RequireSucceeded(text->get_DocumentRange(document.put()), "annotation exact document range");
    wil::unique_bstr needle(SysAllocString(L"beta"));
    RequireSucceeded(document->FindText(needle.get(), FALSE, FALSE, range.put()), "annotation beta source range");
    wil::unique_variant objects, types;
    RequireSucceeded(range->GetAttributeValue(UIA_AnnotationObjectsAttributeId, &objects), "provider annotation object transport");
    Require(objects.vt == (VT_ARRAY | VT_UNKNOWN) && objects.parray, "provider returns owned annotation SAFEARRAY");
    LONG first{};
    wil::com_ptr_nothrow<IUnknown> object;
    RequireSucceeded(SafeArrayGetElement(objects.parray, &first, object.put()), "retain annotation peer");
    wil::com_ptr_nothrow<IRawElementProviderSimple> peer;
    wil::com_ptr_nothrow<IAnnotationProvider> pattern;
    RequireSucceeded(object.query_to(peer.put()), "annotation simple peer");
    RequireSucceeded(object.query_to(pattern.put()), "annotation pattern peer");
    RequireSucceeded(range->GetAttributeValue(UIA_AnnotationTypesAttributeId, &types), "provider annotation types");
    wil::com_ptr_nothrow<ITextRangeProvider> found;
    RequireSucceeded(document->FindAttribute(UIA_AnnotationTypesAttributeId, types, FALSE, found.put()), "find annotated type run");
    Require(found && ReadTextRangeText(*found.get(), -1, "found annotation source") == L"beta", "annotation type search returns the complete exact run");
    Require(fixture.editor->Snapshot().IsSameRevision(source) && fixture.editor->GetSelection() == selection && ! fixture.editor->CanUndo(),
            "annotation publication and client queries preserve source, backward selection and history");
    auto invalid          = decorations;
    invalid[0].annotation = static_cast<RichTextAnnotationKind>(99);
    const bool rejected   = fixture.editor->TrySetDecorations(source, invalid) == E_INVALIDARG;
    int type{};
    Require(rejected && SUCCEEDED(pattern->get_AnnotationTypeId(&type)) && type == AnnotationType_SpellingError,
            "invalid annotation metadata leaves the prior immutable publication alive");
    decorations[0].annotation = RichTextAnnotationKind::GrammarError;
    fixture.editor->SetDecorations(source, decorations);
    fixture.Publish();
    Require(pattern->get_AnnotationTypeId(&type) == UIA_E_ELEMENTNOTAVAILABLE, "same-source replacement cannot retarget an old annotation provider");
    for (const bool overlapping : {false, true})
    {
        const std::array sameType{
            RichTextDecoration{
                6u, overlapping ? 3u : 2u, RichTextDecorationKind::Squiggle, RichTextDecorationRole::Error, RichTextAnnotationKind::SpellingError},
            RichTextDecoration{overlapping ? 7u : 8u,
                               overlapping ? 3u : 2u,
                               RichTextDecorationKind::Underline,
                               RichTextDecorationRole::Warning,
                               RichTextAnnotationKind::SpellingError}};
        fixture.editor->SetDecorations(source, sameType);
        fixture.Publish();
        const auto constantTypes = client.InspectAnnotations(editor, L"beta");
        Require(constantTypes.types == std::vector<LONG>{AnnotationType_SpellingError} && ! constantTypes.mixedTypes && constantTypes.mixedObjects,
                "adjacent and overlapping same-kind annotations retain constant Types while Objects vary");
    }
    fixture.editor->SetDecorations(source, {});
    fixture.Publish();
    fixture.editor->SetDecorations(source, decorations);
    fixture.Publish();
    Require(pattern->get_AnnotationTypeId(&type) == UIA_E_ELEMENTNOTAVAILABLE, "removal and re-addition cannot resurrect a retired annotation peer");
    fixture.editor->SetText(L"replacement");
    fixture.Publish();
    const auto retired = client.InspectAnnotations(editor, L"replacement");
    Require(retired.types.empty() && retired.objects.empty(), "source edits retire annotations in either host");
}
void TestRichTextAccessibilityWindowDecorationAnnotations()
{
    DecorationAnnotations(false);
}
void TestRichTextAccessibilityEmbeddedDecorationAnnotations()
{
    EmbeddedCase(DecorationAnnotations);
}
} // namespace

void RunRichTextAccessibilityTests()
{
    ScopedNonActivatingTestWindows nonActivating;
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowDecorationAnnotations);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedDecorationAnnotations);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowPresentationAndLinkCues);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedPresentationAndLinkCues);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSelectionNotifications);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSelectionNotifications);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowAcknowledgementIsPerEditor);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedAcknowledgementIsPerEditor);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSemanticAttributesAndFormats);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSemanticCompositionBindingAndRetirement);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSemanticCompositionBindingAndRetirement);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSemanticAttributesAndFormats);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSemanticStructureAndTasks);
    DXUI_RUN_TEST(TestRichSemanticStaleCellCreation);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSemanticStructureAndTasks);
    DXUI_RUN_TEST(TestRichTextAccessibilityTomlValidationDiagnostic);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSemanticFrontMatterDiagnostics);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSemanticFrontMatterDiagnostics);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowFootnoteNavigation);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowCodeCopy);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedCodeCopy);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowCodeElementsFollowRenderTransform);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowAnnotationsFollowRenderTransform);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowCodeElementsFollowScroll);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowLinkActivation);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedLinkActivation);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowDiagramAlternatives);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowMathLiteralFallback);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedMathLiteralFallback);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowLocalizedLabels);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedLocalizedLabels);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowPaperHeading);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedPaperHeading);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowDecodedImages);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedDecodedImages);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowObjectSourceEditing);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedObjectSourceEditing);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowInlineStateEvents);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedInlineStateEvents);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSourceEditingComposition);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSourceEditingComposition);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedDiagramAlternatives);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedFootnoteNavigation);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSourceAndRanges);
#if DXUI_ENABLE_DIAGNOSTICS
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowFontFailure);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedFontFailure);
#endif
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSourceAndRanges);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowClientNavigationAndEvents);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedClientNavigationAndEvents);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSourceTransactionClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSourceTransactionClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSemanticRenderingClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSemanticRenderingClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSourceCaretSitesClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowNativeHtmlAndMarkersClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedNativeHtmlAndMarkersClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSourceCaretSitesClient);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSelectionCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSelectionCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowSearchCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedSearchCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowScrollingCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedScrollingCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowRemainingRangeCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedRemainingRangeCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowThreadedRangeCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedThreadedRangeCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowUnicode17Commands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedUnicode17Commands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowInteriorAcpDeletion);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedInteriorAcpDeletion);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowBulkCharacterCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedBulkCharacterCommands);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowPendingPreparationGeometry);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedPendingPreparationGeometry);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowMarkdownSourceAndRanges);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedMarkdownSourceAndRanges);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowCountedNul);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedCountedNul);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowDiagnosticSelection);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedDiagnosticSelection);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowReadOnlySnapshotSynchronization);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedReadOnlySnapshotSynchronization);
    DXUI_RUN_TEST(TestRichTextAccessibilityWindowReadOnlyParsedSnapshotAdoption);
    DXUI_RUN_TEST(TestRichTextAccessibilityEmbeddedReadOnlyParsedSnapshotAdoption);
}
