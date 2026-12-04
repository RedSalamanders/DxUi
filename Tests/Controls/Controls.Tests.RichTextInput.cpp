#include "Controls.Tests.RichTextInput.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.RichSourceWindow.h"
#include "EmbeddedTextClient.h"
#include "GraphicsFixture.h"
#include "RichImageLoader.h"
#include "Support.Tests.ClipboardFixture.h"
#include "Support.Tests.FatalChildren.h"
#include "Support.Tests.RichFileDrop.h"
#include "Support.Tests.RichImagePaths.h"
#include "Support.Tests.RichImageResources.h"
#include "Support.Tests.RichTextStateReplacement.h"
#include "Support/WorkCounters.h"
#include <DxUi/Embedded.h>
#include <DxUi/Failure.h>
#include <DxUi/FileDrop.h>
#include <atomic>
#include <exception>
#include <imm.h>
#include <optional>
#include <stdexcept>
#include <thread>

namespace
{
using namespace DxUi;
using namespace DxUi::RichText;
using namespace RichFileDropTests;

// Expose the protected adapter to exercise malformed service input independently
// of TSF's own validation. Production callers go through ControlHost/EmbeddedHost.
using ServiceRichEditor = RichTextStateReplacementTests::ServiceEditor;

// The suite's WIC helper may retain an MTA on the caller. Run STA-only adapter
// fixtures on their own thread without changing that caller's apartment.
void RunFileDropApartmentFixture(DWORD model, void (*test)())
{
    APTTYPE before{};
    APTTYPEQUALIFIER beforeQualifier{};
    const HRESULT beforeResult = CoGetApartmentType(&before, &beforeQualifier);
    std::exception_ptr failure;
    std::thread worker([&]
    {
        try
        {
            const HRESULT initialized = CoInitializeEx(nullptr, model);
            RequireSucceeded(initialized, "initialize isolated file-drop apartment");
            const auto apartment = wil::scope_exit([] { CoUninitialize(); });
            // These direct OLE calls supply synthetic key flags. The adapter also
            // reads Alt from this worker's message-thread keyboard; do not inherit
            // a modifier held when the worker was created. No hardware state or
            // other thread is changed, and this fixture does not take focus.
            BYTE previousKeys[256]{};
            BYTE neutralKeys[256]{};
            Require(GetKeyboardState(previousKeys) != FALSE, "read the isolated OLE worker keyboard");
            Require(SetKeyboardState(neutralKeys) != FALSE, "initialize the isolated OLE worker keyboard");
            const auto keyboard = wil::scope_exit([&] { static_cast<void>(SetKeyboardState(previousKeys)); });
            test();
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Report test failures on the caller thread.
        }
    });
    worker.join();
    APTTYPE after{};
    APTTYPEQUALIFIER afterQualifier{};
    const HRESULT afterResult = CoGetApartmentType(&after, &afterQualifier);
    Require(afterResult == beforeResult && (FAILED(beforeResult) || (before == after && beforeQualifier == afterQualifier)),
            "file-drop worker fixture preserves its caller's COM apartment");
    if (failure)
        std::rethrow_exception(failure);
}

void RunFileDropAdapterOnSta(void (*test)())
{
    RunFileDropApartmentFixture(COINIT_APARTMENTTHREADED, test);
}

void RichTextOleSourceMoveOnSta()
{
    class Receiver final : public RichFileDropReceiver
    {
    public:
        Receiver()                           = default;
        Receiver(const Receiver&)            = delete;
        Receiver& operator=(const Receiver&) = delete;
        Receiver(Receiver&&)                 = delete;
        Receiver& operator=(Receiver&&)      = delete;
        RichTextEditor editor{L"one two three"};
        std::optional<RichTextSourceMove> move;
        IDataObject* expected = nullptr;
        bool Preview(POINTL) noexcept override
        {
            return false;
        }
        bool Drop(POINTL, IDataObject&, RichFileDropGuard) noexcept override
        {
            return false;
        }
        bool PreviewText(POINTL) noexcept override
        {
            return move.has_value();
        }
        bool DropText(POINTL, IDataObject& data, RichFileDropGuard guard) noexcept override
        {
            if (&data != expected || ! move || (guard.current && ! guard.current(guard.context)))
                return false;
            try
            {
                return editor.MoveSelectedSource(*move, 13u);
            }
            catch (const std::bad_alloc&)
            {
                Failure::FailAllocation();
            }
            catch (const std::exception&)
            {
                // A refused source move leaves the target unchanged.
                return false;
            }
        }
    };
    auto receiver = std::make_shared<Receiver>();
    receiver->editor.SetSelection({4u, 7u});
    receiver->move = receiver->editor.BeginSourceMove();
    wil::com_ptr_nothrow<IDataObject> data;
    wil::com_ptr_nothrow<IDropSource> source;
    RequireSucceeded(CreateRichTextDragData(L"two", data.put()), "create owned text data");
    wil::com_ptr_nothrow<IDataObject> invalid;
    const std::wstring embeddedNull(L"a\0b", 3u);
    Require(CreateRichTextDragData(embeddedNull, invalid.put()) == E_INVALIDARG && ! invalid,
            "Unicode OLE text refuses embedded NUL without publishing an object");
    RequireSucceeded(CreateRichTextDragSource(source.put()), "create OLE text drag source");
    receiver->expected = data.get();
    FORMATETC format{CF_UNICODETEXT, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    Require(data->GetData(&format, &medium) == S_OK, "text data supplies an owned Unicode medium");
    const auto release   = wil::scope_exit([&] { ReleaseStgMedium(&medium); });
    const auto* contents = static_cast<const wchar_t*>(GlobalLock(medium.hGlobal));
    Require(contents && std::wstring_view(contents) == L"two", "OLE Unicode payload preserves exact selected text");
    static_cast<void>(GlobalUnlock(medium.hGlobal));
    Require(source->QueryContinueDrag(TRUE, MK_LBUTTON) == DRAGDROP_S_CANCEL && source->QueryContinueDrag(FALSE, 0u) == DRAGDROP_S_DROP,
            "escape cancels and primary release completes the drag");
    RichFileDropAdapter adapter;
    RequireSucceeded(adapter.Attach(receiver), "attach combined file and text target");
    DWORD effect = DROPEFFECT_MOVE;
    Require(adapter.Target()->DragEnter(data.get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_MOVE, "target admits the same-editor text move");
    effect = DROPEFFECT_MOVE;
    Require(adapter.Target()->Drop(data.get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_MOVE && receiver->editor.GetText() == L"one  threetwo" &&
                receiver->editor.Undo() && receiver->editor.GetText() == L"one two three",
            "OLE drop commits one exact undoable transaction");
    receiver->editor.SetSelection({4u, 7u});
    receiver->move = receiver->editor.BeginSourceMove();
    BYTE priorKeys[256]{};
    Require(GetKeyboardState(priorKeys) != FALSE, "read the OLE modifier control state");
    BYTE altKeys[256]{};
    altKeys[VK_MENU] = 0x80u;
    Require(SetKeyboardState(altKeys) != FALSE, "set Alt only on the isolated OLE worker");
    const auto restoreKeys = wil::scope_exit([&] { static_cast<void>(SetKeyboardState(priorKeys)); });
    effect                 = DROPEFFECT_MOVE;
    Require(adapter.Target()->DragEnter(data.get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_NONE, "Alt still refuses the same-editor text move");
    Require(adapter.Target()->DragLeave() == S_OK, "leave the Alt-refused OLE target");
    Require(SetKeyboardState(priorKeys) != FALSE, "restore the isolated OLE modifier control state");
    effect = DROPEFFECT_MOVE;
    Require(adapter.Target()->DragEnter(data.get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_MOVE, "new move is offered");
    receiver->editor.CancelSourceMove();
    effect = DROPEFFECT_MOVE;
    Require(adapter.Target()->Drop(data.get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_NONE && receiver->editor.GetText() == L"one two three",
            "a cancelled token refuses the drop without changing source");
}

void TestRichTextOleSourceMove()
{
    RunFileDropAdapterOnSta(RichTextOleSourceMoveOnSta);
}

void TestRichTextOleFileListOwnership()
{
    auto data = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "OLE file list test object allocation");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0D:\\file.txt\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    TextClipboardContent content;
    Require(ReadDataObjectFilePaths(data.Get(), content) == S_OK && content.filePaths.size() == 2u && data->calls == 1u && data->releases == 1u,
            "OLE medium is fetched once, decoded in order and released through pUnkForRelease");
    data->bytes.resize(256u * 1024u + 1u);
    Require(ReadDataObjectFilePaths(data.Get(), content) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && content.filePaths.size() == 2u && data->releases == 2u,
            "oversized medium is rejected before decoding and leaves the owned output unchanged");
    data->bytes = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    DROPFILES header{};
    std::memcpy(&header, data->bytes.data(), sizeof(header));
    header.fWide = FALSE;
    std::memcpy(data->bytes.data(), &header, sizeof(header));
    Require(FAILED(ReadDataObjectFilePaths(data.Get(), content)) && content.filePaths.size() == 2u && data->releases == 3u,
            "ANSI payload is refused atomically and still releases its medium");
    constexpr wchar_t invalidUnicode[] = {L'C', L':', L'\\', wchar_t(0xd800), L'\0', L'\0'};
    data->bytes                        = RichImagePathTests::DropBuffer(std::wstring_view(invalidUnicode, std::size(invalidUnicode)));
    Require(FAILED(ReadDataObjectFilePaths(data.Get(), content)) && content.filePaths.size() == 2u && data->releases == 4u,
            "malformed Unicode rejects the entire list and releases the medium");
    constexpr wchar_t unterminated[] = {L'C', L':', L'\\', L'a', L'b', L'\0'};
    data->bytes                      = RichImagePathTests::DropBuffer(std::wstring_view(unterminated, std::size(unterminated)));
    Require(FAILED(ReadDataObjectFilePaths(data.Get(), content)) && content.filePaths.size() == 2u && data->releases == 5u,
            "a missing list terminator leaves the prior output intact and releases the medium");
    std::wstring overCount;
    for (std::size_t i = 0u; i != TextClipboardContent::MaximumFiles + 1u; ++i)
    {
        overCount.append(L"C:\\a.txt");
        overCount.push_back(L'\0');
    }
    overCount.push_back(L'\0');
    data->bytes = RichImagePathTests::DropBuffer(overCount);
    Require(ReadDataObjectFilePaths(data.Get(), content) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW) && content.filePaths.size() == 2u && data->releases == 6u,
            "over-count lists are rejected atomically and release the medium");
    data->getDataResult = E_ACCESSDENIED;
    Require(ReadDataObjectFilePaths(data.Get(), content) == E_ACCESSDENIED && content.filePaths.size() == 2u && data->releases == 6u,
            "GetData failure preserves the owned output and releases no unacquired medium");
    data->getDataResult = E_OUTOFMEMORY;
    Require(ReadDataObjectFilePaths(data.Get(), content) == E_OUTOFMEMORY && content.filePaths.size() == 2u && data->releases == 6u,
            "transport allocation failure preserves the prior owned output");
}
void RichTextOleAdapterRevocationOnSta()
{
    auto data = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "OLE adapter test object allocation");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    auto receiver            = std::make_shared<DropReceiver>();
    RichFileDropAdapter adapter;
    HRESULT mtaAttach           = S_OK;
    HRESULT uninitializedAttach = S_OK;
    std::thread apartmentCheck([&]
    {
        RichFileDropAdapter foreign;
        uninitializedAttach       = foreign.Attach(receiver);
        const HRESULT initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        if (SUCCEEDED(initialized))
        {
            mtaAttach = foreign.Attach(receiver);
            CoUninitialize();
        }
        else
            mtaAttach = initialized;
    });
    apartmentCheck.join();
    Require((uninitializedAttach == CO_E_NOTINITIALIZED || uninitializedAttach == RPC_E_WRONG_THREAD) && mtaAttach == RPC_E_WRONG_THREAD,
            "an uninitialized or MTA thread cannot attach an OLE drop target");
    RequireSucceeded(adapter.Attach(receiver), "attach revocable OLE adapter");
    wil::com_ptr<IDropTarget> retained = adapter.Target();
    DWORD effect                       = DROPEFFECT_COPY;
    Require(retained->DragEnter(data.Get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_COPY && data->queries == 1u && data->calls == 0u,
            "drag enter queries the offered format without fetching the file list");
    effect = DROPEFFECT_COPY;
    Require(retained->DragOver(MK_SHIFT, {}, &effect) == S_OK && effect == DROPEFFECT_NONE && data->calls == 0u,
            "shift drag refuses move semantics without reading data");
    data->duringGetData = [&]
    {
        DWORD nested = DROPEFFECT_COPY;
        Require(retained->Drop(data.Get(), 0u, {}, &nested) == S_OK && nested == DROPEFFECT_NONE, "nested drop is refused");
        adapter.Detach();
    };
    effect = DROPEFFECT_COPY;
    Require(retained->Drop(data.Get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_NONE && receiver->commits == 0u && data->releases == 1u,
            "revocation during GetData prevents commit and releases the acquired medium");
    effect = DROPEFFECT_COPY;
    Require(retained->DragOver(0u, {}, &effect) == S_OK && effect == DROPEFFECT_NONE, "retained COM target stays inert after explicit detach");
    data->duringGetData = {};
    RequireSucceeded(adapter.Attach(receiver), "reattach with a new adapter generation");
    retained          = adapter.Target();
    data->duringQuery = [&] { adapter.Detach(); };
    effect            = DROPEFFECT_COPY;
    Require(retained->DragEnter(data.Get(), 0u, {}, &effect) == S_OK && effect == DROPEFFECT_NONE && receiver->commits == 0u,
            "revoke during QueryGetData cannot publish a stale accepting target");
}
void TestRichTextOleAdapterRevocation()
{
    RunFileDropAdapterOnSta(RichTextOleAdapterRevocationOnSta);
    Require(DxUiFailureTests::ExpectFatalChild(L"filedrop-enter-callback"), "drag-enter callback fails at its origin");
    Require(DxUiFailureTests::ExpectFatalChild(L"filedrop-over-callback"), "drag-over callback fails at its origin");
    Require(DxUiFailureTests::ExpectFatalChild(L"filedrop-drop-callback"), "drop callback fails at its origin");
}

void RichTextEmbeddedFileDropCoordinatesOnSta();

void TestRichTextOleAdapterFromMta()
{
    RunFileDropApartmentFixture(COINIT_MULTITHREADED,
                                []
    {
        RunFileDropAdapterOnSta(RichTextOleSourceMoveOnSta);
        RunFileDropAdapterOnSta(RichTextOleAdapterRevocationOnSta);
        RunFileDropAdapterOnSta(RichTextEmbeddedFileDropCoordinatesOnSta);
    });
}

void TestRichTextOleAdapterWorkerException()
{
    for (const DWORD model : {COINIT_APARTMENTTHREADED, COINIT_MULTITHREADED})
    {
        bool propagated = false;
        try
        {
            RunFileDropApartmentFixture(model, [] { throw std::logic_error("worker failure"); });
        }
        catch (const std::logic_error& error)
        {
            propagated = std::string_view(error.what()) == "worker failure";
        }
        Require(propagated, "worker exception is propagated after its apartment is released");
    }
}

thread_local bool dropNotificationFatalChild = false;
// Keep fatal callback symbols distinct under Release ICF and LTCG.
static std::atomic<unsigned> controlFatalOriginMarker{};
__declspec(noinline) void RichDropNotificationOrigin(const std::runtime_error& error)
{
    controlFatalOriginMarker.store(215u, std::memory_order_relaxed);
    throw error;
}
template <typename Prepare, typename Preview, typename Commit>
void CheckFileDropInsertion(ControlHost& host, RichTextEditor& editor, Prepare&& prepare, Preview&& preview, Commit&& commit, const wchar_t* fatalCase)
{
    size_t notifications{};
    editor.SetOnTextChanged([&] { ++notifications; });
    const auto caret = editor.TryGetTextInputCaretRect(host, 2u);
    Require(caret.has_value(), "file drop source caret is prepared");
    const auto point = D2D1::Point2F(caret->left + .01f, (caret->top + caret->bottom) * .5f);
    auto data        = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "file drop private data object");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    Require(preview(point), "prepared unfocused editor accepts file-drop preview");
    Require(commit(point, *data.Get()), "file reference commits at the proposed source caret");
    Require(editor.GetText() == L"al![a](a.png)pha" && ! host.GetFocusControl() && notifications == 1u,
            "drop inserts once without replacing selection or taking focus");
    prepare();
    const auto insertedDocument = editor.GetSemanticDocument();
    Require(insertedDocument && std::ranges::any_of(insertedDocument->Elements(), [](const auto& element) { return element.role == SemanticRole::Image; }),
            "dropped image publishes a source-backed semantic image");
    std::vector<RichImageRequest> requests(0u);
    editor.TakePendingImageRequests(requests);
    Require(requests.size() == 1u && requests.front().FilePath() == L"C:\\docs\\a.png", "dropped image queues the caller-owned resource request");
    Require(editor.Undo() && editor.GetText() == L"alpha" && editor.GetSelection() == Selection{5u, 0u},
            "one undo restores original source and backward selection");
    Require(notifications == 2u, "drop and undo each publish one change");
    prepare();
    const auto staleCaret = editor.TryGetTextInputCaretRect(host, 2u);
    Require(staleCaret.has_value(), "stale drop fixture prepares a source caret");
    const auto stalePoint = D2D1::Point2F(staleCaret->left + .01f, (staleCaret->top + staleCaret->bottom) * .5f);
    data->duringGetData   = [&]
    {
        editor.SetSelection({1u, 1u});
        editor.SetSelection({5u, 0u});
    };
    Require(! commit(stalePoint, *data.Get()) && editor.GetText() == L"alpha" && editor.GetSelection() == Selection{5u, 0u} && notifications == 2u,
            "selection supersession during GetData rejects even when the directional value is restored");
    data->duringGetData      = {};
    const std::wstring table = L"a | b | c\n- | - | -\nx\n";
    editor.SetText(table);
    editor.SetSelection({table.size(), 0u});
    prepare();
    const auto value    = table.rfind(L'x');
    const auto bounds   = editor.TryGetTextInputRangeRects(host, value, value + 1u);
    const auto viewport = editor.TryGetTextInputViewportRect();
    Require(bounds && ! bounds->empty() && viewport, "padded drop cell has prepared geometry");
    const auto padded         = D2D1::Point2F((viewport->left + viewport->right) * .5f, (bounds->front().top + bounds->front().bottom) * .5f);
    constexpr wchar_t mixed[] = L"C:\\docs\\a.png\0C:\\docs\\b.pdf\0";
    data->bytes               = RichImagePathTests::DropBuffer(std::wstring_view(mixed, std::size(mixed)));
    Require(preview(padded) && commit(padded, *data.Get()), "drop materializes the targeted padded cell");
    Require(editor.GetText() == L"a | b | c\n- | - | -\nx | ![a](a.png) [b\\.pdf](b.pdf)\n", "padded drop preserves table and ordered references");
    Require(editor.Undo() && editor.GetText() == table && editor.GetSelection() == Selection{table.size(), 0u},
            "padded drop undo restores the unrelated backward selection");
    const std::wstring listSource = L"- item\n- next\n";
    editor.SetText(listSource);
    editor.SetSelection({listSource.size(), 0u});
    prepare();
    const auto listCaret = editor.TryGetTextInputCaretRect(host, 6u);
    Require(listCaret.has_value(), "list drop caret is prepared");
    const auto listPoint = D2D1::Point2F(listCaret->left + .01f, (listCaret->top + listCaret->bottom) * .5f);
    Require(preview(listPoint) && commit(listPoint, *data.Get()), "multi-file drop enters the selected list item");
    Require(editor.GetText() == L"- item![a](a.png)\n  \n  [b\\.pdf](b.pdf)\n- next\n", "drop retains the list item's continuation context");
    Require(editor.Undo() && editor.GetText() == listSource && editor.GetSelection() == Selection{listSource.size(), 0u},
            "list drop undo restores its unrelated selection");
    const std::wstring unicode = L"a\U0001f469\u200d\U0001f4bbz";
    editor.SetText(unicode);
    prepare();
    const auto emoji = editor.TryGetTextInputRangeRects(host, 1u, unicode.size() - 1u);
    Require(emoji && ! emoji->empty(), "Unicode drop fixture has prepared emoji geometry");
    const auto emojiPoint =
        D2D1::Point2F(emoji->front().left + (emoji->front().right - emoji->front().left) * .25f, (emoji->front().top + emoji->front().bottom) * .5f);
    data->bytes = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    Require(preview(emojiPoint) && commit(emojiPoint, *data.Get()), "Unicode grapheme drop commits at a prepared stop");
    Require(editor.GetText() == L"a![a](a.png)\U0001f469\u200d\U0001f4bbz" || editor.GetText() == L"a\U0001f469\u200d\U0001f4bb![a](a.png)z",
            "drop never splits an emoji ZWJ grapheme");
    Require(editor.Undo() && editor.GetText() == unicode, "Unicode drop restores exact source in one undo");
    editor.SetText(L"before $x$ after");
    prepare();
    const auto document = editor.GetSemanticDocument();
    Require(document != nullptr, "object drop fixture publishes semantic geometry");
    const auto object = std::ranges::find(document->Elements(), SemanticRole::Math, &SemanticElement::role);
    Require(object != document->Elements().end(), "object drop fixture has a native formula");
    const auto objectBounds = editor.GetSemanticElementBounds(host, static_cast<size_t>(object - document->Elements().begin()));
    Require(objectBounds.has_value(), "object drop fixture has visible bounds");
    const auto inside = D2D1::Point2F((objectBounds->left + objectBounds->right) * .5f, (objectBounds->top + objectBounds->bottom) * .5f);
    const auto reads  = data->calls;
    Require(! preview(inside) && ! commit(inside, *data.Get()) && data->calls == reads, "object interiors reject before reading the data object");
    editor.SetText(L"alpha");
    prepare();
    const auto notifyCaret = editor.TryGetTextInputCaretRect(host, 2u);
    Require(notifyCaret.has_value(), "notification failure fixture has prepared geometry");
    const auto notifyPoint = D2D1::Point2F(notifyCaret->left + .01f, (notifyCaret->top + notifyCaret->bottom) * .5f);
    if (dropNotificationFatalChild)
    {
        editor.SetOnTextChanged([]
        {
            const std::runtime_error error("drop notification test");
            RichDropNotificationOrigin(error);
        });
        static_cast<void>(commit(notifyPoint, *data.Get()));
        Require(false, "drop notification child must terminate");
    }
    Require(DxUiFailureTests::ExpectFatalChild(fatalCase), "file drop notification exception is fatal in its owned child");
    editor.SetOnTextChanged({});
}
void TestRichTextNativeFileDropInsertion()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<RichTextEditor>(L"alpha");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    window.Host().SetRoot(std::move(owned));
    editor->SetSelection({5u, 0u});
    Require(PrepareNativeContentForTests(window.Host()), "native file drop geometry settles");
    CheckFileDropInsertion(window.Host(), *editor, [&] { Require(PrepareNativeContentForTests(window.Host()), "native drop re-prepares"); }, [&](auto point) {
        return window.Host().PreviewFileDrop(point);
    }, [&](auto point, auto& data) { return window.Host().CommitFileDrop(point, data); }, L"native-drop-notification");
    editor->SetText(L"alpha");
    Require(PrepareNativeContentForTests(window.Host()), "retiring drop fixture prepares");
    const auto caret = editor->TryGetTextInputCaretRect(window.Host(), 2u);
    Require(caret.has_value(), "retiring drop has current caret");
    const auto point    = D2D1::Point2F(caret->left + .01f, (caret->top + caret->bottom) * .5f);
    const auto lifetime = GetControlLifetimeToken(*editor);
    editor->SetOnTextChanged([&] { window.Host().SetRoot({}); });
    auto data = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "retiring drop data object");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    Require(window.Host().CommitFileDrop(point, *data.Get()) && lifetime.expired(),
            "a committed drop reports success even when notification retires its editor");
}
void TestRichTextEmbeddedFileDropInsertion()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "file drop borrowed WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "file drop shared graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "file drop embedded view");
    auto owned   = std::make_unique<RichTextEditor>(L"alpha");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    view.Controls().SetRoot(std::move(owned));
    editor->SetSelection({5u, 0u});
    for (unsigned turn = 0u; turn < 1024u && view.NeedsPreparation(); ++turn)
        RequireSucceeded(view.Prepare(640u, 240u), "file drop prepares view");
    Require(! view.NeedsPreparation(), "file drop geometry settles");
    CheckFileDropInsertion(view.Controls(),
                           *editor,
                           [&]
    {
        for (unsigned turn = 0u; turn < 1024u && view.NeedsPreparation(); ++turn)
            RequireSucceeded(view.Prepare(640u, 240u), "embedded drop re-prepares");
        Require(! view.NeedsPreparation(), "embedded drop geometry settles after edit");
    },
                           [&](auto point) { return view.PreviewFileDrop(point); },
                           [&](auto point, auto& data) { return view.CommitFileDrop(point, data); },
                           L"embedded-drop-notification");
    editor->SetText(L"alpha");
    for (unsigned turn = 0u; turn < 1024u && view.NeedsPreparation(); ++turn)
        RequireSucceeded(view.Prepare(640u, 240u), "visibility drop fixture prepares");
    const auto caret = editor->TryGetTextInputCaretRect(view.Controls(), 2u);
    Require(caret.has_value(), "visibility drop has a current caret");
    const auto point = D2D1::Point2F(caret->left + .01f, (caret->top + caret->bottom) * .5f);
    auto data        = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "visibility drop data object");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    data->duringGetData      = [&] { view.SetVisible(false); };
    Require(! view.CommitFileDrop(point, *data.Get()) && editor->GetText() == L"alpha" && data->releases == 1u,
            "hide during GetData rejects the stale embedded view and releases its medium");
    view.SetVisible(true);
    for (unsigned turn = 0u; turn < 1024u && view.NeedsPreparation(); ++turn)
        RequireSucceeded(view.Prepare(640u, 240u), "detachment drop fixture prepares");
    const auto currentCaret = editor->TryGetTextInputCaretRect(view.Controls(), 2u);
    Require(currentCaret.has_value(), "detachment drop has current geometry");
    const auto currentPoint = D2D1::Point2F(currentCaret->left + .01f, (currentCaret->top + currentCaret->bottom) * .5f);
    const auto lifetime     = GetControlLifetimeToken(*editor);
    data->duringGetData     = [&] { view.Detach(); };
    Require(! view.CommitFileDrop(currentPoint, *data.Get()) && lifetime.expired() && data->releases == 2u,
            "detach during GetData retires the target without dereferencing it and releases its medium");
}
void RichTextEmbeddedFileDropCoordinatesOnSta()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "two-view drop graphics device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "two-view drop graphics pool");
    EmbeddedHost first, second;
    RequireSucceeded(first.Attach(graphics, StoppedTestClock()), "first drop view attaches");
    RequireSucceeded(second.Attach(graphics, StoppedTestClock()), "second drop view attaches");
    RichTextEditor* editors[2]{};
    EmbeddedHost* views[] = {&first, &second};
    for (size_t i = 0u; i < 2u; ++i)
    {
        auto editor = std::make_unique<RichTextEditor>(L"alpha");
        editors[i]  = editor.get();
        editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
        editor->SetMarkdownRenderingEnabled(true);
        editor->SetDocumentFilePath(L"C:\\docs\\note.md");
        views[i]->Controls().SetRoot(std::move(editor));
        for (unsigned turn = 0u; turn < 1024u && views[i]->NeedsPreparation(); ++turn)
            RequireSucceeded(views[i]->Prepare(600u, 300u, 144.f), "offset drop view prepares at 144 DPI");
        Require(! views[i]->NeedsPreparation(), "offset drop view settles");
    }
    class Receiver final : public RichFileDropReceiver
    {
    public:
        EmbeddedHost* views[2]{};
        bool Preview(POINTL point) noexcept override
        {
            const auto index = point.x >= 700 ? 1u : 0u;
            const auto x     = static_cast<float>(point.x - (index ? 700 : 0)) * 96.f / 144.f;
            const auto y     = static_cast<float>(point.y - 40) * 96.f / 144.f;
            return views[index]->PreviewFileDrop(D2D1::Point2F(x, y));
        }
        bool Drop(POINTL point, IDataObject& data, RichFileDropGuard guard) noexcept override
        {
            const auto index = point.x >= 700 ? 1u : 0u;
            const auto x     = static_cast<float>(point.x - (index ? 700 : 0)) * 96.f / 144.f;
            const auto y     = static_cast<float>(point.y - 40) * 96.f / 144.f;
            return views[index]->CommitFileDrop(D2D1::Point2F(x, y), data, guard.current, guard.context);
        }
    };
    auto receiver      = std::make_shared<Receiver>();
    receiver->views[0] = &first;
    receiver->views[1] = &second;
    RichFileDropAdapter adapter;
    RequireSucceeded(adapter.Attach(receiver), "application router attaches");
    const auto caret = editors[1]->TryGetTextInputCaretRect(second.Controls(), 2u);
    Require(caret.has_value(), "second view exposes prepared caret");
    const POINTL point{700 + static_cast<LONG>((caret->left + .01f) * 1.5f), 40 + static_cast<LONG>((caret->top + caret->bottom) * .75f)};
    auto data = Microsoft::WRL::Make<DropDataObject>();
    Require(data != nullptr, "two-view drop data object");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0";
    data->bytes              = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    DWORD effect             = DROPEFFECT_COPY;
    Require(adapter.Target()->DragEnter(data.Get(), 0u, point, &effect) == S_OK && effect == DROPEFFECT_COPY,
            "application routing converts an offset 144-DPI view for preview");
    effect = DROPEFFECT_COPY;
    Require(adapter.Target()->Drop(data.Get(), 0u, point, &effect) == S_OK && effect == DROPEFFECT_COPY && editors[0]->GetText() == L"alpha" &&
                editors[1]->GetText() == L"al![a](a.png)pha",
            "only the routed view receives the source insertion");
    adapter.Detach();
}

void TestRichTextEmbeddedFileDropCoordinates()
{
    RunFileDropAdapterOnSta(RichTextEmbeddedFileDropCoordinatesOnSta);
}

void TestRichTextApplicationImageLoading()
{
    AttachedHostWindow window;
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "application image loader WARP");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "application image loader pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "application image loader view");
    auto owned   = std::make_unique<RichTextEditor>();
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    view.Controls().SetRoot(std::move(owned));
    view.Controls().SetFocusControl(editor, false);
    const auto prepare = [&]
    {
        for (unsigned turn = 0u; turn < 2048u; ++turn)
        {
            RequireSucceeded(view.Prepare(gpu.width, gpu.height), "application image loader preparation");
            if (! view.NeedsPreparation())
                return;
        }
        Require(false, "image loader preparation settles");
    };
    std::array<wchar_t, MAX_PATH> temp{};
    const auto count = GetTempPathW(static_cast<DWORD>(temp.size()), temp.data());
    Require(count && count < temp.size(), "loader fixture bounded temporary path");
    GUID id{};
    RequireSucceeded(CoCreateGuid(&id), "loader fixture unique identity");
    std::array<wchar_t, 40u> guid{};
    Require(StringFromGUID2(id, guid.data(), static_cast<int>(guid.size())) > 0, "loader fixture GUID spelling");
    std::wstring path(temp.data(), count);
    path.append(L"DxUi-loader-\u6771\U0001f600-").append(guid.data()).append(L".png");
    editor->SetDocumentFilePath(std::wstring(temp.data(), count) + L"note.md");
    bool created{};
    const auto cleanup = wil::scope_exit([&] noexcept
    {
        if (created)
            DeleteFileW(path.c_str());
    });
    wil::com_ptr<IWICImagingFactory> factory;
    RequireSucceeded(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())), "loader fixture encoder factory");
    std::vector<BYTE> pixels(96u * 64u * 4u);
    for (std::size_t at = 0u; at < pixels.size(); at += 4u)
    {
        pixels[at]      = 200u;
        pixels[at + 1u] = 80u;
        pixels[at + 2u] = 20u;
        pixels[at + 3u] = 255u;
    }
    const auto encoded = RichImageTests::Encode(factory.get(), GUID_ContainerFormatPng, pixels, 96u, 64u);
    wil::unique_hfile file(
        CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY, nullptr));
    Require(static_cast<bool>(file), "loader fixture owns its new file");
    created = true;
    DWORD written{};
    Require(WriteFile(file.get(), encoded.data(), static_cast<DWORD>(encoded.size()), &written, nullptr) && written == encoded.size(),
            "loader fixture writes complete PNG");
    file.reset();
    prepare();
    EmbeddedTextInputSnapshot snapshot;
    RequireSucceeded(view.ReadTextInput(snapshot), "loader fixture source adapter");
    TextInputServices services;
    RequireSucceeded(services.Attach(window.Hwnd()), "loader clipboard application service");
    auto client = std::make_shared<EmbeddedTextClient>(view, window.Hwnd(), snapshot.focusId, 96.f);
    RequireSucceeded(services.SetClient(client), "loader actual sample text adapter");
    class Clipboard final : public TextClipboard
    {
    public:
        std::wstring value;
        HRESULT Read(HWND, std::wstring& output) noexcept override
        try
        {
            output = value;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        HRESULT Write(HWND, std::wstring_view) noexcept override
        {
            return E_NOTIMPL;
        }
    } clipboard;
    clipboard.value = L"\"" + path + L"\"";
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "actual clipboard-to-Markdown image insertion");
    prepare();
    const auto source   = editor->GetText();
    const auto revision = editor->Revision();
    std::vector<RichImageRequest> requests(0u);
    editor->TakePendingImageRequests(requests);
    Require(requests.size() == 1u && requests[0].FilePath() == path, "relative Unicode source resolves to the same physical image");
    constexpr UINT message  = WM_APP + 0x317u;
    constexpr WPARAM cookie = 0x72696368u;
    wil::unique_handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Require(static_cast<bool>(ready), "loader fixture message event");
    std::size_t messages{};
    window.SetApplicationMessageHandler([&](UINT current, WPARAM value, LPARAM, LRESULT& result)
    {
        if (current != message || value != cookie)
            return false;
        ++messages;
        SetEvent(ready.get());
        result = 0;
        return true;
    });
    RichImageLoader loader;
    RequireSucceeded(loader.Initialize(window.Hwnd(), message, cookie), "actual application-owned asynchronous image service");
    RequireSucceeded(loader.Submit(requests), "application submits bounded image work");
    RequireSucceeded(loader.Submit(requests), "duplicate application submission coalesces");
    const auto deadline = GetTickCount64() + 5000u;
    const HANDLE event  = ready.get();
    while (! messages)
    {
        const auto now = GetTickCount64();
        Require(now < deadline, "worker posts its owner completion within the fixture deadline");
        const auto wait = MsgWaitForMultipleObjectsEx(1u, &event, static_cast<DWORD>(deadline - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        Require(wait != WAIT_FAILED && wait != WAIT_TIMEOUT, "application image service wakes through the real owner queue");
        if (wait == WAIT_OBJECT_0 + 1u)
            window.PumpMessages(20u);
    }
    std::vector<RichImageLoader::Result> results(0u);
    loader.Drain(results);
    Require(results.size() == 1u && results[0].status == S_OK && results[0].image && editor->CompleteImageRequest(results[0].request, results[0].image),
            "one MTA decoded resource is marshaled and accepted on its owner");
    prepare();
    gpu.Bind();
    RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "asynchronous loaded image composition");
    std::vector<std::uint8_t> actual(0u);
    RequireSucceeded(gpu.Read(actual), "asynchronous loaded image pixels");
    RichImageResourceTests::Pixel(*editor, view.Controls(), actual, gpu.width, gpu.height, 1.f, Require);
    Require(editor->GetText() == source && editor->Revision() == revision && editor->Undo() && editor->GetText().empty() && ! editor->CanUndo(),
            "clipboard plus async display remains exactly one source transaction");
    window.SetApplicationMessageHandler({});
    loader.Shutdown();
    services.ClearClient();
    client->Disconnect();
    services.Detach();
}

void TestRichTextApplicationImageLoaderLifecycle()
{
    using DxUi::RichText::Detail::RichImageResources;
    AttachedHostWindow window;
    constexpr UINT message  = WM_APP + 0x318u;
    constexpr WPARAM cookie = 0x696d6167u;
    std::size_t messages{};
    window.SetApplicationMessageHandler([&](UINT current, WPARAM value, LPARAM, LRESULT& result)
    {
        if (current != message || value != cookie)
            return false;
        ++messages;
        result = 0;
        return true;
    });
    const auto requestBatch = [](RichImageResources& resources, unsigned batch)
    {
        // Explicit resource admission supplies immutable network identities;
        // the sample transport still refuses them before any filesystem I/O.
        resources.SetRemoteImagesEnabled(true);
        std::wstring source(0u, L' ');
        for (unsigned index = 0u; index < 32u; ++index)
            source.append(L"![network](file://dxui-image-test.invalid/share/")
                .append(std::to_wstring(batch))
                .append(L"-")
                .append(std::to_wstring(index))
                .append(L".png)\n\n");
        resources.Begin(RichImageResourceTests::Semantic(source), {}, 1u, 1u);
        while (! resources.Advance())
        {
        }
        std::vector<RichImageRequest> requests(0u);
        resources.Take(requests);
        Require(requests.size() == 32u, "loader lifecycle fixture owns one maximum unique source batch");
        Require(std::ranges::all_of(requests,
                                    [](const auto& request) { return request.SourceKind() == RichImageSourceKind::NetworkFile && request.FilePath().empty(); }),
                "network lifecycle jobs retain classified identities without an ungated local path");
        return std::vector<RichImageRequest>(requests);
    };
    RichImageResources first, second, third;
    const auto firstJobs = requestBatch(first, 1u), secondJobs = requestBatch(second, 2u), thirdJobs = requestBatch(third, 3u);
    RichImageLoader loader;
    RequireSucceeded(loader.Initialize(window.Hwnd(), message, cookie), "bounded loader lifecycle owner");
    RequireSucceeded(loader.Submit(firstJobs), "maximum loader job batch");
    RequireSucceeded(loader.Submit(firstJobs), "queued/current/completed duplicate submissions coalesce");
    const auto waitForMessages = [&](std::size_t expected)
    {
        const auto deadline = GetTickCount64() + 5000u;
        while (messages < expected)
        {
            const auto now = GetTickCount64();
            Require(now < deadline, "bounded loader results reach the actual owner message queue");
            const auto wait = MsgWaitForMultipleObjectsEx(0u, nullptr, static_cast<DWORD>(deadline - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            Require(wait != WAIT_FAILED && wait != WAIT_TIMEOUT, "loader lifecycle wakes without polling or desktop focus");
            window.PumpMessages(20u);
        }
    };
    waitForMessages(firstJobs.size());
    // A full results queue stops the worker. Fill the independent pending queue
    // before draining it, making overflow deterministic without a thread sleep.
    RequireSucceeded(loader.Submit(secondJobs), "bounded pending queue while the completion queue is full");
    Require(loader.Submit(std::span(thirdJobs).first(1u)) == HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW),
            "excess submission fails without replacing previously queued work");
    std::vector<RichImageLoader::Result> results(0u);
    loader.Drain(results);
    Require(results.size() == 32u && messages == 32u, "each unique request posts exactly one result within the fixed completion bound");
    std::array<bool, 32u> seen{};
    for (const auto& result : results)
    {
        const auto found = std::ranges::find(firstJobs, result.request);
        Require(found != firstJobs.end(), "completion identity belongs to the submitted generation");
        const auto index = static_cast<std::size_t>(found - firstJobs.begin());
        Require(! seen[index] && result.status == E_ACCESSDENIED && ! result.image && first.Complete(result.request, {}),
                "default UNC policy declines every network request before I/O and delivers a unique alternative result");
        seen[index] = true;
    }
    Require(first.Statistics().failedSources == 32u && ! first.Statistics().decodedBytes, "policy refusal retains no decoded pixels or retry loop");
    // Fill results a second time, then release capacity through cancellation
    // instead of Drain. A valid third batch must wake without another Submit.
    waitForMessages(64u);
    RequireSucceeded(loader.Submit(thirdJobs), "current queued batch behind completed old-generation results");
    second.Cancel();
    loader.DiscardCancelled();
    waitForMessages(96u);
    loader.Drain(results);
    Require(results.size() == 32u && messages == 96u, "pruning cancelled results resumes every still-valid queued request exactly once");
    seen.fill(false);
    for (const auto& result : results)
    {
        const auto found = std::ranges::find(thirdJobs, result.request);
        Require(found != thirdJobs.end(), "resumed completion never belongs to a cancelled generation");
        const auto index = static_cast<std::size_t>(found - thirdJobs.begin());
        Require(! seen[index] && result.status == E_ACCESSDENIED && ! result.image && third.Complete(result.request, {}),
                "resumed results retain unique identity, policy and explicit fallback completion");
        seen[index] = true;
    }
    third.Cancel();
    loader.DiscardCancelled();
    Require(! loader.HasResults(), "cancelled queued/completing requests are pruned without an owner callback");
    loader.Shutdown();
    loader.Drain(results);
    Require(results.empty() && ! loader.HasResults() && loader.Submit(firstJobs) == HRESULT_FROM_WIN32(ERROR_CANCELLED),
            "closure retires queues and rejects new work as cancelled");
#if DXUI_ENABLE_DIAGNOSTICS
    // Events are owned outside the loader's lifetime; every path releases the
    // worker before loader teardown, including setup and assertion failures.
    wil::unique_handle entered(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    wil::unique_handle release(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    wil::unique_handle shutdownReturned(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Require(entered && release && shutdownReturned, "create owned decoder gate events");
    RichImageResources gatedResources;
    gatedResources.Begin(RichImageResourceTests::Semantic(L"![local](file:///C:/dxui-test-missing-gated-image.png)\n"), {}, 1u, 1u);
    while (! gatedResources.Advance())
    {
    }
    std::vector<RichImageRequest> gatedJobs;
    gatedResources.Take(gatedJobs);
    Require(gatedJobs.size() == 1u, "gated lifecycle fixture has one local decode request");
    HRESULT initializeResult{}, submitResult{}, closedResult{};
    DWORD enteredWait{}, releaseBeforeReturn{}, controllerWait{};
    bool cleared{};
    {
        RichImageLoader gatedLoader;
        const auto releaseOnExit = wil::scope_exit([&] noexcept { SetEvent(release.get()); });
        initializeResult         = gatedLoader.Initialize(window.Hwnd(), message, cookie);
        if (SUCCEEDED(initializeResult))
        {
            gatedLoader.SetDecoderGateForTests(entered.get(), release.get());
            submitResult = gatedLoader.Submit(gatedJobs);
            if (SUCCEEDED(submitResult))
            {
                enteredWait = WaitForSingleObject(entered.get(), 5000u);
                std::thread controller([&] noexcept
                {
                    controllerWait = WaitForSingleObject(shutdownReturned.get(), 5000u);
                    SetEvent(release.get());
                });
                gatedLoader.Shutdown();
                releaseBeforeReturn = WaitForSingleObject(release.get(), 0u);
                closedResult        = gatedLoader.Submit(gatedJobs);
                std::array<RichImageLoader::Result, 1u> remaining{};
                cleared = gatedLoader.Drain(remaining) == 0u && ! gatedLoader.HasResults();
                SetEvent(shutdownReturned.get());
                controller.join();
            }
        }
    }
    Require(SUCCEEDED(initializeResult) && SUCCEEDED(submitResult) && enteredWait == WAIT_OBJECT_0, "submitted local image reaches the gated decoder worker");
    Require(controllerWait == WAIT_OBJECT_0 && releaseBeforeReturn == WAIT_TIMEOUT && closedResult == HRESULT_FROM_WIN32(ERROR_CANCELLED) && cleared,
            "shutdown returns and retires its queues while a decoder is still gated");
#endif
    window.SetApplicationMessageHandler({});
}

void TestRichTextImageClipboardTransport()
{
    AttachedHostWindow window;
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"unicode fallback"), "structured transport fixture Unicode data");
    const auto priorOpens = clipboard.opens;
    Require(SystemTextClipboard().Write(window.Hwnd(), std::wstring_view(L"a\0b", 3u)) == E_INVALIDARG && clipboard.opens == priorOpens,
            "CF_UNICODETEXT refuses counted NUL before opening or replacing clipboard content");
    auto root    = std::make_unique<Panel>();
    auto* editor = root->AddChild<RichTextEditor>(std::wstring(L"a\0b", 3u));
    window.Host().SetRoot(std::move(root));
    editor->SetSelection({0u, 3u});
    const auto beforeCut      = editor->Snapshot();
    const auto beforeCutOpens = clipboard.opens;
    Require(editor->OnKeyDown(window.Host(), 'X', MK_CONTROL) && editor->Snapshot().IsSameRevision(beforeCut) &&
                editor->GetSelection() == RichText::Selection{0u, 3u} && ! editor->CanUndo() && clipboard.opens == beforeCutOpens,
            "a counted-NUL cut refuses before clipboard mutation and preserves source, selection and history");
    constexpr wchar_t list[] = L"C:\\docs\\a.png\0D:\\\u6771.jpg\0";
    const auto bytes         = RichImagePathTests::DropBuffer(std::wstring_view(list, std::size(list)));
    clipboard.fileData.reset(GlobalAlloc(GMEM_MOVEABLE, bytes.size()));
    Require(clipboard.fileData != nullptr, "structured clipboard fixture owns global storage");
    auto* data = GlobalLock(clipboard.fileData.get());
    Require(data != nullptr, "structured fixture locks storage");
    std::memcpy(data, bytes.data(), bytes.size());
    GlobalUnlock(clipboard.fileData.get());
    TextClipboardContent content;
    content.text = L"sentinel";
    auto opens = clipboard.opens, closes = clipboard.closes;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), content, true) == S_OK && content.filePaths.size() == 2u && content.text.empty(),
            "real structured transport prioritizes wide file lists over Unicode fallback");
    Require(clipboard.opens == opens + 1u && clipboard.closes == closes + 1u, "structured clipboard transfer owns one nonblocking open/close");
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), content, false) == S_OK && content.filePaths.empty() &&
                content.text == L"unicode fallback",
            "existing Unicode controls ignore CF_HDROP and retain their original text transport");
    clipboard.busy = true;
    opens          = clipboard.opens;
    closes         = clipboard.closes;
    Require(FAILED(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), content, true)) && content.text == L"unicode fallback" &&
                clipboard.opens == opens + 1u && clipboard.closes == closes,
            "busy structured read preserves output and never closes an unowned clipboard");
    clipboard.busy = false;
    data           = GlobalLock(clipboard.fileData.get());
    Require(data != nullptr, "structured fixture mutates header");
    static_cast<DROPFILES*>(data)->fWide = FALSE;
    GlobalUnlock(clipboard.fileData.get());
    Require(FAILED(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), content, true)) && content.text == L"unicode fallback",
            "malformed ANSI file list is explicit failure without silent text fallback");
    clipboard.fileData.reset();
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), content, true) == S_OK && content.filePaths.empty() &&
                content.text == L"unicode fallback",
            "absent files use the same-open Unicode fallback");
    editor->SetText(L"hello");
    editor->SetBounds(D2D1::RectF(8.0f, 8.0f, 400.0f, 120.0f));
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    auto appearance                = editor->GetAppearance();
    appearance.pasteUrlOnSelection = true;
    editor->SetAppearance(appearance);
    window.Host().SetFocusControl(editor, false);
    Require(PrepareNativeContentForTests(window.Host()), "prepare URL clipboard selection");
    editor->SetSelection({0u, 5u});
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"https://example.invalid/a"), "seed private URL clipboard");
    Require(bool(editor->GetMarkdownSyntax()), "URL clipboard fixture has current Markdown analysis");
    const bool handledUrl = editor->OnKeyDown(window.Host(), 'V', MK_CONTROL);
    Require(handledUrl && editor->GetText() == L"[hello](<https://example.invalid/a>)" && editor->Undo() && editor->GetText() == L"hello",
            "native URL paste uses one source transaction and undo");
    Require(PrepareNativeContentForTests(window.Host()), "prepare HTML clipboard selection");
    editor->SetSelection({0u, 5u});
    const std::string html =
        std::format("Version:1.0\r\nStartHTML:{:010}\r\nEndHTML:{:010}\r\nStartFragment:{:010}\r\nEndFragment:{:010}\r\n", 105, 117, 105, 117) + "<b>hello</b>";
    clipboard.htmlData.reset(GlobalAlloc(GMEM_MOVEABLE, html.size()));
    Require(bool(clipboard.htmlData), "allocate private HTML clipboard");
    auto* htmlMemory = GlobalLock(clipboard.htmlData.get());
    Require(htmlMemory != nullptr, "lock private HTML clipboard");
    {
        const auto unlock = wil::scope_exit([&]() noexcept { GlobalUnlock(clipboard.htmlData.get()); });
        std::memcpy(htmlMemory, html.data(), html.size());
    }
    editor->SetHtmlPasteConverter([](std::wstring_view value) -> std::optional<std::wstring>
    { return value == L"<b>hello</b>" ? std::optional<std::wstring>{L"**hello**"} : std::nullopt; });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"**hello**" && editor->Undo() && editor->GetText() == L"hello",
            "native HTML conversion takes precedence and remains one undo step");
    Require(PrepareNativeContentForTests(window.Host()), "prepare stale HTML clipboard");
    editor->SetSelection({0u, 5u});
    editor->SetHtmlPasteConverter([&](std::wstring_view) -> std::optional<std::wstring>
    {
        editor->SetText(L"new source");
        return L"stale";
    });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"new source",
            "native paste does not overwrite a reentrant source replacement");
}

namespace
{
// Independent format offers use Win32's standard headers, never the decoder under test.
wil::unique_hglobal ClipboardPriorityDib(bool v5)
{
    BITMAPV5HEADER header{};
    header.bV5Size        = v5 ? sizeof(BITMAPV5HEADER) : sizeof(BITMAPINFOHEADER);
    header.bV5Width       = 1;
    header.bV5Height      = 1;
    header.bV5Planes      = 1;
    header.bV5BitCount    = 32;
    header.bV5Compression = BI_RGB;
    header.bV5SizeImage   = 4;
    wil::unique_hglobal memory(GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, header.bV5Size + 4u));
    Require(bool(memory), "allocate independent priority bitmap offer");
    auto* bytes = GlobalLock(memory.get());
    Require(bytes != nullptr, "lock independent priority bitmap offer");
    {
        const auto unlock = wil::scope_exit([&]() noexcept { GlobalUnlock(memory.get()); });
        std::memcpy(bytes, &header, header.bV5Size);
    }
    return memory;
}
} // namespace
void TestRichClipboardFormatPreference()
{
    AttachedHostWindow window;
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    constexpr std::wstring_view offered = L"text \u6771\U0001f600\r\nline";
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), offered), "seed independent Unicode priority offer");
    clipboard.dibData   = ClipboardPriorityDib(false);
    clipboard.dibV5Data = ClipboardPriorityDib(true);
    TextClipboardContent result;
    auto opens = clipboard.opens, closes = clipboard.closes, unicode = clipboard.unicodeReads, dib = clipboard.dibReads, v5 = clipboard.dibV5Reads;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true) == S_OK && result.text == offered &&
                result.bitmapDib.empty() && clipboard.opens == opens + 1u && clipboard.closes == closes + 1u && clipboard.unicodeReads == unicode + 1u &&
                clipboard.dibReads == dib && clipboard.dibV5Reads == v5,
            "default priority selects exact Unicode in one ownership attempt without touching either bitmap");
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, false, TextClipboardPreference::ImageFirst) == S_OK &&
                result.text == offered && result.bitmapDib.empty() && clipboard.dibReads == dib && clipboard.dibV5Reads == v5,
            "image-first preference never enables a format the caller did not admit");
    opens   = clipboard.opens;
    closes  = clipboard.closes;
    unicode = clipboard.unicodeReads;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true, TextClipboardPreference::ImageFirst) == S_OK &&
                result.text.empty() && result.bitmapV5 && result.bitmapDib.size() == sizeof(BITMAPV5HEADER) + 4u && clipboard.opens == opens + 1u &&
                clipboard.closes == closes + 1u && clipboard.unicodeReads == unicode,
            "explicit image-first priority selects the independently offered DIBV5 without reading Unicode");
    const auto image = result.bitmapDib;
    opens            = clipboard.opens;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true, static_cast<TextClipboardPreference>(255u)) ==
                    E_INVALIDARG &&
                result.bitmapDib == image && clipboard.opens == opens,
            "invalid preference is rejected before ownership and leaves the owned result unchanged");
    constexpr wchar_t priorityPaths[] = L"C:\\docs\\picture.png\0";
    const auto paths                  = RichImagePathTests::DropBuffer(std::wstring_view(priorityPaths, std::size(priorityPaths)));
    clipboard.fileData.reset(GlobalAlloc(GMEM_MOVEABLE, paths.size()));
    Require(bool(clipboard.fileData), "allocate independent file-list priority offer");
    auto* data = GlobalLock(clipboard.fileData.get());
    Require(data != nullptr, "lock independent file-list priority offer");
    {
        const auto unlock = wil::scope_exit([&]() noexcept { GlobalUnlock(clipboard.fileData.get()); });
        std::memcpy(data, paths.data(), paths.size());
    }
    for (const auto preference : {TextClipboardPreference::TextFirst, TextClipboardPreference::ImageFirst})
        Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, true, false, true, preference) == S_OK &&
                    result.filePaths == std::vector<std::wstring>{L"C:\\docs\\picture.png"} && result.text.empty() && result.bitmapDib.empty(),
                "file-list priority is independent of text versus image policy");
    clipboard.fileData.reset();
    clipboard.dibV5Data.reset();
    clipboard.dibData.reset();
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true, TextClipboardPreference::ImageFirst) == S_OK &&
                result.text == offered && result.bitmapDib.empty(),
            "image-first falls back to exact Unicode when no bitmap is available");
    clipboard.dibData = ClipboardPriorityDib(false);
    data              = GlobalLock(clipboard.dibData.get());
    Require(data != nullptr, "lock bitmap for independent malformed-header case");
    {
        const auto unlock                             = wil::scope_exit([&]() noexcept { GlobalUnlock(clipboard.dibData.get()); });
        static_cast<BITMAPINFOHEADER*>(data)->biWidth = 0;
    }
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true, TextClipboardPreference::ImageFirst) == S_OK &&
                result.text == offered && result.bitmapDib.empty(),
            "a malformed bitmap falls through within the same ownership attempt");
    clipboard.dibData = ClipboardPriorityDib(false);
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L""), "seed valid empty Unicode offer");
    dib = clipboard.dibReads;
    v5  = clipboard.dibV5Reads;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true) == S_OK && result.text.empty() &&
                result.bitmapDib.empty() && clipboard.dibReads == dib && clipboard.dibV5Reads == v5,
            "an available empty Unicode offer does not silently choose an image");
    clipboard.data.reset();
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true) == S_OK && ! result.bitmapDib.empty(),
            "text-first still admits a bitmap-only offer");
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"a"), "seed Unicode storage for malformed-surrogate offer");
    data = GlobalLock(clipboard.data.get());
    Require(data != nullptr, "lock independent malformed Unicode offer");
    {
        const auto unlock              = wil::scope_exit([&]() noexcept { GlobalUnlock(clipboard.data.get()); });
        static_cast<wchar_t*>(data)[0] = static_cast<wchar_t>(0xd800u);
    }
    const auto beforeMalformed = result.bitmapDib;
    dib                        = clipboard.dibReads;
    v5                         = clipboard.dibV5Reads;
    Require(FAILED(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true)) && result.bitmapDib == beforeMalformed &&
                clipboard.dibReads == dib && clipboard.dibV5Reads == v5,
            "malformed preferred Unicode refuses atomically without trying an image instead");
    unicode = clipboard.unicodeReads;
    Require(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true, TextClipboardPreference::ImageFirst) == S_OK &&
                ! result.bitmapDib.empty() && clipboard.unicodeReads == unicode,
            "image-first chooses its valid admitted bitmap without accessing malformed lower-priority Unicode");
    clipboard.busy    = true;
    opens             = clipboard.opens;
    closes            = clipboard.closes;
    const auto before = result.bitmapDib;
    Require(FAILED(ReadTextClipboardContent(SystemTextClipboard(), window.Hwnd(), result, false, false, true)) && result.bitmapDib == before &&
                clipboard.opens == opens + 1u && clipboard.closes == closes,
            "ownership refusal preserves the prior complete result without closing another owner's clipboard");
}
void TestRichClipboardNativePreference()
{
    AttachedHostWindow window;
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    auto owned   = std::make_unique<RichTextEditor>(L"before chosen after");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    editor->SetBounds(D2D1::RectF(0.f, 0.f, 640.f, 240.f));
    unsigned imageCalls = 0;
    bool decline        = false;
    editor->SetBitmapPasteHandler([&](std::span<const std::byte> bytes, bool v5) -> std::optional<std::wstring>
    {
        Require(bytes.size() == sizeof(BITMAPINFOHEADER) + 4u && ! v5, "handler receives the independently offered owned packed DIB");
        ++imageCalls;
        return decline ? std::nullopt : std::optional<std::wstring>{L"C:\\docs\\picture.png"};
    });
    window.Host().SetRoot(std::move(owned));
    window.Host().SetFocusControl(editor, false);
    auto prepare = [&]
    {
        Require(PrepareNativeContentForTests(window.Host()), "prepare native clipboard priority source");
        editor->SetSelection({13u, 7u});
    };
    prepare();
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"pasted text"), "offer Unicode alongside the native image");
    clipboard.dibData = ClipboardPriorityDib(false);
    auto opens        = clipboard.opens;
    Require(window.Host().GetClipboardPreference() == TextClipboardPreference::TextFirst && editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) &&
                editor->GetText() == L"before pasted text after" && imageCalls == 0u && clipboard.opens == opens + 1u && editor->Undo() &&
                editor->GetText() == L"before chosen after" && editor->GetSelection() == RichText::Selection{13u, 7u},
            "native default pastes Unicode once and undo restores the directional selection without calling image handling");
    prepare();
    window.Host().SetClipboardPreference(TextClipboardPreference::ImageFirst);
    const auto interactionBeforeInvalid = window.Host().GetInteractionRevision();
    window.Host().SetClipboardPreference(static_cast<TextClipboardPreference>(255u));
    Require(window.Host().GetClipboardPreference() == TextClipboardPreference::ImageFirst && window.Host().GetInteractionRevision() == interactionBeforeInvalid,
            "invalid native preference is ignored without invalidating an input operation");
    opens = clipboard.opens;
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"before ![picture](picture.png) after" && imageCalls == 1u &&
                clipboard.opens == opens + 1u && editor->Undo() && editor->GetText() == L"before chosen after" &&
                editor->GetSelection() == RichText::Selection{13u, 7u},
            "application image-first option commits one image replacement and one undo step");
    prepare();
    decline             = true;
    const auto revision = editor->Revision();
    opens               = clipboard.opens;
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"before chosen after" && editor->Revision() == revision &&
                editor->GetSelection() == RichText::Selection{13u, 7u} && imageCalls == 2u && clipboard.opens == opens + 1u,
            "declining a selected image preserves source, selection and revision without a second text paste");
    Require(! editor->CanUndo() && editor->CanRedo(), "declined native image retains the exact undo/redo availability");
    window.Host().SetClipboardPreference(TextClipboardPreference::TextFirst);
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L""), "offer empty Unicode alongside image after decline");
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->Revision() == revision && editor->GetSelection() == RichText::Selection{13u, 7u} &&
                imageCalls == 2u,
            "native empty Unicode paste preserves selected source and never falls back to the bitmap");
    Require(! editor->CanUndo() && editor->CanRedo(), "empty native Unicode retains the exact undo/redo availability");
    prepare();
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"rich"), "offer Unicode for rich text plus bitmap coexistence");
    constexpr std::string_view html =
        "Version:1.0\r\nStartHTML:0000000105\r\nEndHTML:0000000116\r\nStartFragment:0000000105\r\nEndFragment:0000000116\r\n<b>rich</b>";
    clipboard.htmlData.reset(GlobalAlloc(GMEM_MOVEABLE, html.size()));
    Require(bool(clipboard.htmlData), "allocate independently spelled CF_HTML priority offer");
    auto* htmlBytes = GlobalLock(clipboard.htmlData.get());
    Require(htmlBytes != nullptr, "lock independently spelled CF_HTML priority offer");
    {
        const auto unlock = wil::scope_exit([&]() noexcept { GlobalUnlock(clipboard.htmlData.get()); });
        std::memcpy(htmlBytes, html.data(), html.size());
    }
    editor->SetHtmlPasteConverter([](std::wstring_view value) -> std::optional<std::wstring>
    { return value == L"<b>rich</b>" ? std::optional<std::wstring>{L"**rich**"} : std::nullopt; });
    Require(editor->OnKeyDown(window.Host(), 'V', MK_CONTROL) && editor->GetText() == L"before **rich** after" && imageCalls == 2u && editor->Undo() &&
                editor->GetText() == L"before chosen after" && editor->GetSelection() == RichText::Selection{13u, 7u},
            "text-first keeps admitted rich HTML conversion with a bitmap present, using one undoable source transaction");
}
void TestRichClipboardEmbeddedPreference()
{
    AttachedHostWindow window;
    ClipboardTransportFixture clipboard(window.Hwnd(), Require);
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "clipboard priority borrowed WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "clipboard priority shared graphics owner");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "clipboard priority embedded view");
    auto owned   = std::make_unique<RichTextEditor>(L"before chosen after");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    unsigned imageCalls = 0;
    bool decline        = false;
    editor->SetBitmapPasteHandler([&](std::span<const std::byte> bytes, bool v5) -> std::optional<std::wstring>
    {
        Require(bytes.size() == sizeof(BITMAPINFOHEADER) + 4u && ! v5, "embedded priority handler borrows the complete independent packed DIB");
        ++imageCalls;
        return decline ? std::nullopt : std::optional<std::wstring>{L"C:\\docs\\picture.png"};
    });
    view.Controls().SetRoot(std::move(owned));
    view.Controls().SetFocusControl(editor, false);
    auto prepare = [&]
    {
        for (unsigned turn = 0; turn < 1024u; ++turn)
        {
            RequireSucceeded(view.Prepare(640u, 240u), "prepare embedded priority source");
            if (! view.NeedsPreparation())
                return;
        }
        Require(false, "embedded priority source settles");
    };
    prepare();
    TextInputServices services;
    RequireSucceeded(services.Attach(window.Hwnd()), "priority service borrows its message owner");
    EmbeddedTextInputSnapshot snapshot;
    RequireSucceeded(view.ReadTextInput(snapshot), "priority embedded initial snapshot");
    auto client = std::make_shared<EmbeddedTextClient>(view, window.Hwnd(), snapshot.focusId, 96.f);
    RequireSucceeded(services.SetClient(client), "priority public embedded text adapter");
    editor->SetSelection({13u, 7u});
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L"pasted text"), "offer embedded Unicode alongside bitmap");
    clipboard.dibData = ClipboardPriorityDib(false);
    auto opens        = clipboard.opens;
    Require(services.GetClipboardPreference() == TextClipboardPreference::TextFirst && services.Clipboard(TextClipboardCommand::Paste) == S_OK &&
                editor->GetText() == L"before pasted text after" && imageCalls == 0u && clipboard.opens == opens + 1u && editor->Undo() &&
                editor->GetSelection() == RichText::Selection{13u, 7u},
            "embedded default chooses text once and undo restores directional source selection");
    prepare();
    services.SetClipboardPreference(TextClipboardPreference::ImageFirst);
    services.SetClipboardPreference(static_cast<TextClipboardPreference>(255u));
    Require(services.GetClipboardPreference() == TextClipboardPreference::ImageFirst, "invalid embedded preference keeps the last application choice");
    Require(services.Clipboard(TextClipboardCommand::Paste) == S_OK && editor->GetText() == L"before ![picture](picture.png) after" && imageCalls == 1u &&
                editor->Undo() && editor->GetText() == L"before chosen after" && editor->GetSelection() == RichText::Selection{13u, 7u},
            "embedded application image-first option commits one independently undoable image replacement");
    prepare();
    decline             = true;
    const auto revision = editor->Revision();
    opens               = clipboard.opens;
    Require(services.Clipboard(TextClipboardCommand::Paste) == S_FALSE && editor->Revision() == revision && editor->GetText() == L"before chosen after" &&
                editor->GetSelection() == RichText::Selection{13u, 7u} && imageCalls == 2u && clipboard.opens == opens + 1u,
            "embedded declined image cannot delete the selected source or start a second Unicode paste");
    Require(! editor->CanUndo() && editor->CanRedo(), "declined embedded image retains the exact undo/redo availability");
    services.SetClipboardPreference(TextClipboardPreference::TextFirst);
    RequireSucceeded(SystemTextClipboard().Write(window.Hwnd(), L""), "offer valid empty embedded Unicode");
    Require(services.Clipboard(TextClipboardCommand::Paste) == S_FALSE && editor->Revision() == revision &&
                editor->GetSelection() == RichText::Selection{13u, 7u} && imageCalls == 2u,
            "empty Unicode preserves embedded selected source rather than deleting it or choosing an image");
    Require(! editor->CanUndo() && editor->CanRedo(), "empty embedded Unicode retains the exact undo/redo availability");
    class LegacyOffer final : public TextClipboard, public BitmapStructuredTextClipboard
    {
    public:
        std::function<void()> afterRead;
        unsigned reads = 0;
        HRESULT Read(HWND, std::wstring&) noexcept override
        {
            return E_UNEXPECTED;
        }
        HRESULT Write(HWND, std::wstring_view) noexcept override
        {
            return E_NOTIMPL;
        }
        HRESULT ReadSelectedBitmapContent(HWND, TextClipboardContent& output, bool, bool, bool) noexcept override
        try
        {
            TextClipboardContent staged;
            staged.text = L"legacy text";
            staged.bitmapDib.resize(sizeof(BITMAPINFOHEADER) + 4u);
            BITMAPINFOHEADER header{};
            header.biSize      = sizeof(header);
            header.biWidth     = 1;
            header.biHeight    = 1;
            header.biPlanes    = 1;
            header.biBitCount  = 32;
            header.biSizeImage = 4;
            std::memcpy(staged.bitmapDib.data(), &header, sizeof(header));
            ++reads;
            if (afterRead)
                afterRead();
            output.Swap(staged);
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            return E_OUTOFMEMORY;
        }
    } legacy;
    Require(services.Clipboard(TextClipboardCommand::Paste, &legacy) == S_OK && editor->GetText() == L"before legacy text after" && legacy.reads == 1u &&
                imageCalls == 2u && editor->Undo() && editor->GetSelection() == RichText::Selection{13u, 7u},
            "legacy bitmap transport offering both formats receives text-first selection without a second read");
    prepare();
    const auto beforePolicyChange = editor->Revision();
    legacy.afterRead              = [&] { services.SetClipboardPreference(TextClipboardPreference::ImageFirst); };
    Require(services.Clipboard(TextClipboardCommand::Paste, &legacy) == S_FALSE && legacy.reads == 2u && editor->Revision() == beforePolicyChange &&
                editor->GetText() == L"before chosen after" && editor->GetSelection() == RichText::Selection{13u, 7u},
            "a reentrant service preference change during transport refuses the staged paste without source mutation");
    services.ClearClient();
    client->Disconnect();
    services.Detach();
}
void TestRichTextApplicationImageClipboard()
{
    AttachedHostWindow window;
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "application image clipboard WARP");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "application image clipboard pool");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "application image clipboard view");
    auto owned   = std::make_unique<RichTextEditor>(L"replace");
    auto* editor = owned.get();
    editor->SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor->SetMarkdownRenderingEnabled(true);
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    view.Controls().SetRoot(std::move(owned));
    view.Controls().SetFocusControl(editor, false);
    auto prepare = [&]
    {
        for (unsigned turn = 0u; turn < 1024u; ++turn)
        {
            RequireSucceeded(view.Prepare(640u, 240u), "application image clipboard prepares");
            if (! view.NeedsPreparation())
                return;
        }
        Require(false, "image clipboard preparation completed");
    };
    prepare();
    TextInputServices services;
    RequireSucceeded(services.Attach(window.Hwnd()), "image clipboard borrows application HWND");
    EmbeddedTextInputSnapshot snapshot;
    RequireSucceeded(view.ReadTextInput(snapshot), "image clipboard initial source snapshot");
    auto client = std::make_shared<EmbeddedTextClient>(view, window.Hwnd(), snapshot.focusId, 96.f);
    RequireSucceeded(services.SetClient(client), "image clipboard uses the sample's real public adapter");
    class Clipboard final : public TextClipboard, public StructuredTextClipboard
    {
    public:
        TextClipboardContent content;
        std::wstring written;
        std::function<void()> afterRead;
        std::function<void()> afterWrite;
        std::size_t reads{};
        HRESULT Read(HWND, std::wstring&) noexcept override
        {
            return E_UNEXPECTED;
        }
        HRESULT Write(HWND, std::wstring_view text) noexcept override
        try
        {
            written.assign(text);
            if (afterWrite)
                afterWrite();
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        HRESULT ReadContent(HWND, TextClipboardContent& result) noexcept override
        try
        {
            ++reads;
            TextClipboardContent staged(content);
            result.Swap(staged);
            if (afterRead)
                afterRead();
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    } clipboard;
    editor->SetText(L"x **bold** y");
    editor->SetSelection({4u, 8u});
    prepare();
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Cut, &clipboard), "embedded service performs semantic cut");
    Require(clipboard.written == L"bold" && editor->GetText() == L"x  y" && editor->Undo() && editor->GetText() == L"x **bold** y" &&
                editor->GetSelection() == Selection{4u, 8u},
            "embedded cut copies exact selection and removes its wrapper in one undo");
    prepare();
    clipboard.afterWrite = [&] { editor->SetSelection({0u, 1u}); };
    Require(services.Clipboard(TextClipboardCommand::Cut, &clipboard) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH) && editor->GetText() == L"x **bold** y" &&
                editor->GetSelection() == Selection{0u, 1u},
            "clipboard write changing selection cannot apply a stale semantic cut");
    clipboard.afterWrite = {};
    editor->SetText(L"replace");
    prepare();
    clipboard.content.text = L"a\r\nb\rc\n";
    editor->SetSelection({7u, 0u});
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "plain mixed-EOL paste traverses the application TSF adapter");
    Require(editor->GetText() == L"a\r\nb\rc\n" && editor->Undo() && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u} &&
                ! editor->CanUndo(),
            "embedded RichText paste preserves CRLF, CR and LF spelling in one undoable source transaction");
    clipboard.content.text.clear();
    clipboard.content.filePaths = {L"C:\\docs\\images\\\u6771\U0001f600.png"};
    editor->SetSelection({7u, 0u});
    prepare();
    std::size_t notices{};
    editor->SetOnTextChanged([&] { ++notices; });
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "structured image paste traverses production app TSF service");
    Require(editor->GetText() == L"![\u6771\U0001f600](images/%E6%9D%B1%F0%9F%98%80.png)" && notices == 1u,
            "one service commit inserts exact Unicode image source");
    Require(editor->Undo() && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u} && ! editor->CanUndo(),
            "service image paste restores backward selection in one undo");
    clipboard.content.filePaths = {L"C:\\docs\\a.png", L"C:\\docs\\files\\report.pdf", L"D:\\other.txt"};
    prepare();
    notices = 0u;
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "mixed references traverse the real embedded TSF service");
    Require(editor->GetText() == L"![a](a.png)\r\n\r\n[report\\.pdf](files/report.pdf)\r\n\r\n[other\\.txt](file:///D:/other.txt)" && notices == 1u,
            "embedded service preserves mixed order and chooses relative or absolute file destinations per item");
    Require(editor->Undo() && editor->GetText() == L"replace" && editor->GetSelection() == Selection{7u, 0u} && ! editor->CanUndo(),
            "embedded mixed paste restores source and backward selection in one undo");
    const std::wstring table = L"a | b | c\n- | - | -\nx\n";
    editor->SetText(table);
    prepare();
    const auto tableSyntax = editor->GetMarkdownSyntax();
    std::vector<size_t> cells(0u);
    for (size_t index = 0u; index < tableSyntax->Nodes().size(); ++index)
        if (tableSyntax->Nodes()[index].block.kind == MarkdownBlockKind::TableCell)
            cells.push_back(index);
    Require(cells.size() >= 6u, "padded file-paste fixture has three body cells");
    editor->SetSelection({table.size() - 1u, table.size() - 1u});
    MarkdownCommandRequest next;
    next.command    = MarkdownCommand::NextTableCell;
    next.targetCell = cells[3u];
    Require(editor->ExecuteMarkdownCommand(next) == MarkdownCommandStatus::Unchanged, "select first padded cell without materializing source");
    clipboard.content.filePaths = {L"C:\\docs\\a.png", L"C:\\docs\\b.pdf"};
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "file paste uses the prepared padded-cell site");
    Require(editor->GetText() == L"a | b | c\n- | - | -\nx | ![a](a.png) [b\\.pdf](b.pdf)\n",
            "embedded file paste materializes the intended padded cell and preserves its table");
    Require(editor->Undo() && editor->GetText() == table, "padded-cell file paste is one undo transaction");
    editor->SetText(L"replace");
    editor->SetSelection({7u, 0u});
    clipboard.content.filePaths.clear();
    clipboard.content.text = L"\"C:\\docs\\files\\report.pdf\"";
    prepare();
    RequireSucceeded(services.Clipboard(TextClipboardCommand::Paste, &clipboard), "embedded text path traverses the file-reference transform");
    Require(editor->GetText() == L"[report\\.pdf](files/report.pdf)" && editor->Undo() && editor->GetText() == L"replace",
            "embedded text file reference retains its full label and one undo boundary");
    clipboard.content.text.clear();
    clipboard.content.filePaths = {L"C:\\docs\\report.pdf"};
    for (unsigned mutation = 0u; mutation < 3u; ++mutation)
    {
        editor->SetSelection({7u, 0u});
        prepare();
        clipboard.afterRead = [&]
        {
            if (mutation == 0u)
                editor->SetSelection({1u, 1u});
            if (mutation == 1u)
                editor->SetDocumentFilePath(L"D:\\other.md");
            if (mutation == 2u)
                editor->SetText(L"newer");
        };
        const auto before = editor->Revision();
        Require(services.Clipboard(TextClipboardCommand::Paste, &clipboard) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH),
                "clipboard source/selection/location reentrancy rejects the stale transform");
        Require((mutation == 2u ? editor->GetText() == L"newer" : editor->GetText() == L"replace") && (mutation == 2u || editor->Revision() == before),
                "stale clipboard read cannot add a transaction");
    }
    clipboard.afterRead = {};
    // Exercise the application adapter with HTML enabled independently of files.
    class HtmlOnlyClient final : public TextInputClient, public TextClipboardPasteTransform, public TextClipboardHtmlPaste
    {
    public:
        explicit HtmlOnlyClient(std::shared_ptr<EmbeddedTextClient> value) : delegate(std::move(value))
        {
        }
        HRESULT Read(EmbeddedTextInputSnapshot& value) noexcept override
        {
            return delegate->Read(value);
        }
        HRESULT Apply(uint64_t revision, const NativeTextInputState& value, EmbeddedTextInputAction action) noexcept override
        {
            return delegate->Apply(revision, value, action);
        }
        void Cancel() noexcept override
        {
            delegate->Cancel();
        }
        HRESULT HitTest(POINT point, size_t& index) noexcept override
        {
            return delegate->HitTest(point, index);
        }
        HRESULT RangeBounds(size_t first, size_t last, RECT& bounds, bool& clipped) noexcept override
        {
            return delegate->RangeBounds(first, last, bounds, clipped);
        }
        HRESULT ViewportBounds(RECT& bounds) noexcept override
        {
            return delegate->ViewportBounds(bounds);
        }
        bool AcceptsFilePaths(const EmbeddedTextInputSnapshot&) const noexcept override
        {
            return false;
        }
        bool AcceptsHtml(const EmbeddedTextInputSnapshot&) const noexcept override
        {
            return true;
        }
        HRESULT TransformPaste(const EmbeddedTextInputSnapshot& value, const TextClipboardContent& content, std::wstring& replacement) noexcept override
        {
            return delegate->TransformPaste(value, content, replacement);
        }
        std::shared_ptr<EmbeddedTextClient> delegate;
    };
    class HtmlOnlyClipboard final : public TextClipboard, public SelectiveStructuredTextClipboard
    {
    public:
        size_t reads{};
        HRESULT Read(HWND, std::wstring&) noexcept override
        {
            return E_UNEXPECTED;
        }
        HRESULT Write(HWND, std::wstring_view) noexcept override
        {
            return E_NOTIMPL;
        }
        HRESULT ReadSelectedContent(HWND, TextClipboardContent& output, bool files, bool html) noexcept override
        try
        {
            if (files || ! html)
                return E_INVALIDARG;
            TextClipboardContent staged;
            staged.hasHtmlFragment = true;
            staged.htmlFragment    = L"<b>bold</b>";
            output.Swap(staged);
            ++reads;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
    } htmlClipboard;
    services.ClearClient();
    auto htmlClient = std::make_shared<HtmlOnlyClient>(client);
    RequireSucceeded(services.SetClient(htmlClient), "attach HTML-only embedded text client");
    editor->SetText(L"replace");
    editor->SetHtmlPasteConverter([](std::wstring_view value) -> std::optional<std::wstring>
    { return value == L"<b>bold</b>" ? std::optional<std::wstring>{L"**bold**"} : std::nullopt; });
    prepare();
    editor->SetSelection({7u, 0u});
    Require(services.Clipboard(TextClipboardCommand::Paste, &htmlClipboard) == S_OK && editor->GetText() == L"**bold**" && htmlClipboard.reads == 1u &&
                editor->Undo() && editor->GetText() == L"replace",
            "HTML-only embedded paste converts in one undoable transaction without file opt-in");
    prepare();
    editor->SetSelection({7u, 0u});
    editor->SetHtmlPasteConverter([](std::wstring_view) -> std::optional<std::wstring> { return std::nullopt; });
    const auto declinedRevision = editor->Revision();
    Require(services.Clipboard(TextClipboardCommand::Paste, &htmlClipboard) == S_FALSE && editor->GetText() == L"replace" &&
                editor->Revision() == declinedRevision && editor->GetSelection() == Selection{7u, 0u},
            "declining HTML without Unicode text leaves selected source untouched");
    editor->SetHtmlPasteConverter([](std::wstring_view) -> std::optional<std::wstring> { return std::optional<std::wstring>(std::in_place, 0u, L' '); });
    Require(services.Clipboard(TextClipboardCommand::Paste, &htmlClipboard) == S_OK && editor->GetText().empty() && editor->Undo() &&
                editor->GetText() == L"replace",
            "explicit empty conversion remains a deliberate undoable deletion");
    editor->SetHtmlPasteConverter({});
    services.ClearClient();
    RequireSucceeded(services.SetClient(client), "restore ordinary embedded text client");
    prepare();
    class BitmapClipboard final : public TextClipboard, public BitmapStructuredTextClipboard
    {
    public:
        BitmapClipboard() : bytes(0u)
        {
        }
        HRESULT Read(HWND, std::wstring&) noexcept override
        {
            return E_UNEXPECTED;
        }
        HRESULT Write(HWND, std::wstring_view) noexcept override
        {
            return E_NOTIMPL;
        }
        HRESULT ReadSelectedBitmapContent(HWND, TextClipboardContent& output, bool files, bool html, bool bitmap) noexcept override
        try
        {
            if (! files || html || ! bitmap)
                return E_INVALIDARG;
            TextClipboardContent staged;
            staged.bitmapDib.assign(bytes.begin(), bytes.end());
            output.Swap(staged);
            ++reads;
            return S_OK;
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        std::vector<std::byte> bytes;
        unsigned reads{};
    } bitmapClipboard;
    BITMAPINFOHEADER bitmapHeader{};
    bitmapHeader.biSize      = sizeof(bitmapHeader);
    bitmapHeader.biWidth     = 2;
    bitmapHeader.biHeight    = 2;
    bitmapHeader.biPlanes    = 1u;
    bitmapHeader.biBitCount  = 32u;
    bitmapHeader.biSizeImage = 16u;
    bitmapClipboard.bytes.resize(sizeof(bitmapHeader) + 16u);
    std::memcpy(bitmapClipboard.bytes.data(), &bitmapHeader, sizeof(bitmapHeader));
    editor->SetSelection({7u, 0u});
    editor->SetDocumentFilePath(L"C:\\docs\\note.md");
    editor->SetBitmapPasteHandler([](std::span<const std::byte>, bool) -> std::optional<std::wstring> { return L"C:\\docs\\bitmap.png"; });
    Require(services.Clipboard(TextClipboardCommand::Paste, &bitmapClipboard) == S_OK && bitmapClipboard.reads == 1u &&
                editor->GetText() == L"![bitmap](bitmap.png)" && editor->Undo() && editor->GetText() == L"replace",
            "application text service routes the optional bitmap transport and commits one undoable embedded paste");
    editor->SetBitmapPasteHandler({});
    prepare();
    editor->SetReadOnly(true);
    const auto reads = clipboard.reads;
    Require(services.Clipboard(TextClipboardCommand::Paste, &clipboard) == E_ACCESSDENIED && clipboard.reads == reads,
            "read-only service rejects file-reference paste before clipboard access");
    editor->SetReadOnly(false);
    prepare();
    RequireSucceeded(view.ReadTextInput(snapshot), "image clipboard composition snapshot");
    auto preview                  = snapshot.state;
    preview.compositionStartIndex = 0u;
    preview.compositionEndIndex   = 1u;
    RequireSucceeded(view.ApplyTextInput(snapshot.revision, preview, EmbeddedTextInputAction::Preview), "image clipboard opens source composition");
    Require(services.Clipboard(TextClipboardCommand::Paste, &clipboard) == S_FALSE && clipboard.reads == reads,
            "active composition rejects file-reference paste before clipboard access");
    services.ClearClient();
    client->Disconnect();
    services.Detach();
}

void TestRichTextTransientSourcePreservesHistory()
{
    Document document(L"base");
    document.SetSelection({4, 4});
    Require(document.ReplaceSelection(L"!") && document.Undo(), "fixture retains redo before composition");
    const auto revision = document.Revision();
    Require(document.ReplaceTransient(L"base\u4eee", {5, 5}), "preview changes source");
    Require(! document.CanUndo() && ! document.CanRedo() && document.Revision() > revision,
            "preview retains both histories but declines commands until entry restoration");
    Require(document.ReplaceTransient(L"base", {4, 4}) && document.CanRedo(), "cancel restores entry text without destroying redo");
    Require(document.Redo() && document.Text() == L"base!", "pre-composition redo still works");
    const auto before = document.Snapshot();
    bool changed      = true;
    Require(document.TryReplaceTransient(L"\U0001f600", {1, 1}, changed) == SourceResult::InvalidRange && ! changed, "split scalar preview must fail");
    Require(document.Text() == before.Text(), "rejected preview leaves source unchanged");
}

void TestRichTextServiceValidationAndGeometry()
{
    AttachedHostWindow window;
    auto editor = std::make_unique<ServiceRichEditor>(L"# **\u03b2\U0001f600**\r\nnext");
    auto* raw   = editor.get();
    window.Host().SetRoot(std::move(editor));
    Require(PrepareNativeContentForTests(window.Host()), "prepare native rich service geometry");
    window.Host().SetFocusControl(raw, false);
    TextInputState state;
    Require(raw->ExportTextInputState(state) && state.multiline && ! state.masked, "service exposes Unicode multiline source");
    const auto original = state;
    state.caretIndex    = 6; // Between the emoji's surrogate halves.
    Require(! raw->ImportTextInputState(window.Host(), state, true), "reject split supplementary ACP");
    state            = original;
    state.text       = std::wstring(1, 0xd800);
    state.caretIndex = 0;
    Require(! raw->ImportTextInputState(window.Host(), state, false), "reject malformed preview UTF-16");
    state.text = std::wstring(Document::MaximumUnits + 1, L'x');
    Require(! raw->ImportTextInputState(window.Host(), state, true), "reject oversized service transaction");
    Require(raw->GetText() == original.text && ! raw->CanUndo(), "invalid service changes are atomic");
    const auto hidden = raw->TryGetTextInputRangeRects(window.Host(), 0, 4);
    const auto glyph  = raw->TryGetTextInputRangeRects(window.Host(), 4, 5);
    Require(hidden && hidden->empty() && glyph && ! glyph->empty(), "hidden heading/bold markers have no pixels but source glyph has geometry");
    const auto caret = raw->TryGetTextInputCaretRect(window.Host(), 4);
    Require(caret.has_value(), "source caret maps through heading and inline projection");
    const auto hit = raw->TryHitTestTextInputPoint(window.Host(), {caret->left, (caret->top + caret->bottom) / 2});
    Require(hit && *hit == 4, "projected point maps back after hidden opening markers");
    raw->SetViewMode(ViewMode::Source);
    Require(PrepareNativeContentForTests(window.Host()), "prepare visible source markers");
    const auto source = raw->TryGetTextInputRangeRects(window.Host(), 0, 4);
    Require(source && ! source->empty(), "source mode exposes marker geometry");
    raw->SetReadOnly(true);
    state      = original;
    state.text = L"forbidden";
    Require(! raw->ImportTextInputState(window.Host(), state, true) && raw->GetText() == original.text, "read-only service writes are rejected");
    raw->SetVisible(false);
    Require(! raw->TryGetTextInputCaretRect(window.Host(), 0), "hidden editor retires service geometry");
}

void ImeMessage(ControlHost& host, UINT message, LPARAM flags = 0)
{
    bool handled = false;
    host.HandleMessage(nullptr, message, 0, flags, handled);
    Require(handled, "rootless native IMM message routes to production host adapter");
}

// A rootless ControlHost exercises the production IMM protocol without an HWND
// or keyboard focus. It does not qualify a real IME or its candidate window.
void TestRichTextNativeImeCommitCancelAndRetirement()
{
    ControlHost host;
    auto editor = std::make_unique<RichTextEditor>(L"**a**");
    auto* raw   = editor.get();
    host.SetRoot(std::move(editor));
    host.SetFocusControl(raw, false);
    raw->SetSelection({3, 3});
    size_t notices = 0;
    raw->SetOnTextChanged([&] { ++notices; });
    ImeMessage(host, WM_IME_STARTCOMPOSITION);
    NativeTextInputImePayload payload;
    payload.hasCompositionString = true;
    payload.compositionString    = L"\u4eee";
    host.DebugSetNativeTextInputImePayloadForTest(payload);
    ImeMessage(host, WM_IME_COMPOSITION, GCS_COMPSTR);
    Require(raw->GetText() == L"**a\u4eee**" && notices == 0 && ! raw->CanUndo(), "native preview is silent and creates no undo entry");
    ImeMessage(host, WM_IME_ENDCOMPOSITION);
    Require(raw->GetText() == L"**a**" && raw->GetSelection() == Selection{3, 3} && notices == 0, "native cancel restores exact source and selection");
    ImeMessage(host, WM_IME_STARTCOMPOSITION);
    host.DebugSetNativeTextInputImePayloadForTest(payload);
    ImeMessage(host, WM_IME_COMPOSITION, GCS_COMPSTR);
    payload                 = {};
    payload.hasResultString = true;
    payload.resultString    = L"\u4eee";
    host.DebugSetNativeTextInputImePayloadForTest(payload);
    ImeMessage(host, WM_IME_COMPOSITION, GCS_RESULTSTR);
    ImeMessage(host, WM_IME_ENDCOMPOSITION);
    Require(notices == 1 && raw->Undo() && raw->GetText() == L"**a**" && ! raw->CanUndo(), "native result equal to preview is one notifying undo transaction");
    raw->SetOnTextChanged([&] { host.SetRoot(std::make_unique<Label>(L"replacement")); });
    ImeMessage(host, WM_IME_STARTCOMPOSITION);
    host.DebugSetNativeTextInputImePayloadForTest(payload);
    ImeMessage(host, WM_IME_COMPOSITION, GCS_RESULTSTR);
    Require(dynamic_cast<Label*>(host.GetRoot()) && ! host.HasActiveNativeTextInputSession(), "native commit delegate can retire editor and text session");
}

void TestRichTextEmbeddedCompositionRevisionsAndRebinding()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "embedded rich input WARP fixture");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "shared rich input graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach embedded rich input view");
    auto root = std::make_unique<Panel>();
    auto* raw = root->AddChild<RichTextEditor>(L"**a**");
    raw->SetBounds(D2D1::RectF(0, 0, 400, 180));
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240), "prepare embedded rich input");
    view.Controls().SetFocusControl(raw, false);
    raw->SetSelection({3, 3});
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240), "prepare selected embedded input");
    size_t notices = 0;
    raw->SetOnTextChanged([&] { ++notices; });
    EmbeddedTextInputSnapshot before;
    Require(view.ReadTextInput(before) == S_OK && before.caretBoundsDip, "embedded source snapshot and prepared caret");
    auto preview                       = before.state;
    preview.text                       = L"**a\u4eee**";
    preview.caretIndex                 = 4;
    preview.compositionStartIndex      = 3;
    preview.compositionEndIndex        = 4;
    preview.conversionTargetStartIndex = 3;
    preview.conversionTargetEndIndex   = 4;
    Require(view.ApplyTextInput(before.revision, preview, EmbeddedTextInputAction::Preview) == S_OK, "embedded preview accepted");
    Require(raw->GetText() == preview.text && notices == 0 && ! raw->CanUndo(), "embedded preview preserves history and notification boundary");
    Require(view.ApplyTextInput(before.revision, preview, EmbeddedTextInputAction::Commit) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH),
            "stale service revision rejected");
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240), "prepare composition underline and geometry");
    RequireSucceeded(gpu.Resize(480, 240), "composition capture target");
    gpu.Bind();
    RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "composite prepared composition pixels");
    RequireSucceeded(gpu.Save(".build/test-artifacts/rich-d2d-composition.png"), "capture composition through the non-activating WARP harness");
    EmbeddedTextInputSnapshot live;
    Require(view.ReadTextInput(live) == S_OK && live.state.compositionStartIndex == 3, "composition range is published");
    Require(view.ApplyTextInput(live.revision, live.state, EmbeddedTextInputAction::Cancel) == S_OK, "embedded cancel accepted");
    Require(raw->GetText() == before.state.text && raw->GetSelection() == Selection{3, 3} && notices == 0,
            "embedded cancellation restores source and selection silently");
    Require(view.ReadTextInput(live) == S_OK, "read after cancellation");
    Require(view.ApplyTextInput(live.revision, preview, EmbeddedTextInputAction::Preview) == S_OK, "second preview");
    Require(view.ReadTextInput(live) == S_OK, "read final preview revision");
    auto result = preview;
    result.compositionStartIndex.reset();
    result.compositionEndIndex.reset();
    result.conversionTargetStartIndex.reset();
    result.conversionTargetEndIndex.reset();
    Require(view.ApplyTextInput(live.revision, result, EmbeddedTextInputAction::Commit) == S_OK && notices == 1, "embedded final preview commits exactly once");
    Require(raw->Undo() && raw->GetText() == before.state.text && ! raw->CanUndo(), "embedded composition is one undo entry");
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240, 144), "DPI reprepare retains input identity");
    Require(view.ReadTextInput(live) == S_OK && live.focusId == before.focusId, "DPI preserves focused service identity");
    raw->SetOnTextChanged([&] { view.Controls().SetRoot(std::make_unique<Label>(L"retired")); });
    auto committed       = live.state;
    committed.text       = L"replacement";
    committed.caretIndex = committed.text.size();
    committed.selectionAnchorIndex.reset();
    Require(view.ApplyTextInput(live.revision, committed, EmbeddedTextInputAction::Commit) == S_OK, "embedded commit tolerates destructive delegate");
    Require(view.ReadTextInput(live) == S_FALSE, "retired embedded editor has no readable text session");
}

void TestRichTextEmbeddedMappedGeometry()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "mapped rich input WARP fixture");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "mapped rich input graphics");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "attach mapped rich input");
    auto root    = std::make_unique<RichTextEditor>(L"**alpha**\r\n");
    auto* editor = root.get();
    view.Controls().SetRoot(std::move(root));
    RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240), "prepare mapped rich input");
    view.Controls().SetFocusControl(editor, false);
    std::wstring source = L"**alpha**\r\n";
    for (int line = 0; line < 80; ++line)
        source += L"wrapped Unicode \u03b2 \U0001f600 text across the viewport\r\n";
    editor->SetText(source);
    EmbeddedTextInputSnapshot snapshot;
    Require(view.ReadTextInput(snapshot) == S_OK && ! snapshot.caretBoundsDip, "dirty source publishes state while withholding stale geometry");
    D2D1_RECT_F bounds{};
    bool clipped = false;
    Require(view.GetTextInputRangeBounds(snapshot.revision, 0, source.size(), bounds, clipped) == S_FALSE, "geometry waits for coherent preparation");
    for (const float dpi : {96.0f, 144.0f})
    {
        RequireSucceeded(PrepareEmbeddedContentForTests(view, 480, 240, dpi), "prepare mapped geometry at DPI");
        Require(view.ReadTextInput(snapshot) == S_OK && snapshot.caretBoundsDip && snapshot.viewportBoundsDip, "prepared source geometry is available");
        Require(view.GetTextInputRangeBounds(snapshot.revision, 0, source.size(), bounds, clipped) == S_OK && clipped,
                "offscreen lines set the service clipping flag");
        Require(bounds.top >= snapshot.viewportBoundsDip->top && bounds.bottom <= snapshot.viewportBoundsDip->bottom,
                "service output clips to the prepared viewport");
        Require(view.GetTextInputRangeBounds(snapshot.revision, 0, 2, bounds, clipped) == S_OK && clipped && bounds.right == bounds.left,
                "hidden marker service range is pixel-empty");
        const auto caret = editor->TryGetTextInputCaretRect(view.Controls(), 2);
        Require(caret.has_value(), "mapped source caret exists");
        size_t index = 0;
        Require(view.HitTestTextInput(snapshot.revision, {caret->left, (caret->top + caret->bottom) / 2}, index) == S_OK && index == 2,
                "service point hit maps after hidden opening markers");
        const auto visible = editor->GetVisibleSourceRange(view.Controls());
        Require(visible && visible->second < source.size(), "visible source range excludes unshown wrapped lines");
    }
}

void TestRichTextEmbeddedPreviewRebinding()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "rebind rich input WARP fixture");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "rebind shared graphics");
    EmbeddedHost first, second;
    RequireSucceeded(first.Attach(graphics, StoppedTestClock()), "attach first rich input host");
    RequireSucceeded(second.Attach(graphics, StoppedTestClock()), "attach second rich input host");
    auto root    = std::make_unique<Panel>();
    auto* panel  = root.get();
    auto* editor = panel->AddChild<RichTextEditor>(L"kept");
    editor->SetBounds(D2D1::RectF(0, 0, 400, 180));
    first.Controls().SetRoot(std::move(root));
    RequireSucceeded(PrepareEmbeddedContentForTests(first, 480, 240), "prepare first rich input host");
    first.Controls().SetFocusControl(editor, false);
    editor->SetSelection({4, 4});
    Require(editor->ReplaceSelection(L"!"), "prior independent rich edit");
    EmbeddedTextInputSnapshot before;
    Require(first.ReadTextInput(before) == S_OK, "read first rich input identity");
    auto preview                  = before.state;
    preview.text                  = L"kept!\u4eee";
    preview.caretIndex            = 6;
    preview.compositionStartIndex = 5;
    preview.compositionEndIndex   = 6;
    Require(first.ApplyTextInput(before.revision, preview, EmbeddedTextInputAction::Preview) == S_OK, "preview before rebinding");
    auto retained = panel->TakeChild(0);
    Require(retained.get() == editor && editor->GetText() == L"kept!", "detach cancels owned preview before changing host binding");
    second.Controls().SetRoot(std::move(retained));
    RequireSucceeded(PrepareEmbeddedContentForTests(second, 480, 240, 144), "prepare rebound rich input editor");
    second.Controls().SetFocusControl(editor, false);
    Require(first.ApplyTextInput(before.revision, preview, EmbeddedTextInputAction::Commit) != S_OK, "old view cannot commit through a rebound editor");
    Require(editor->Undo() && editor->GetText() == L"kept", "rebinding preserves pre-composition undo history");
    EmbeddedTextInputSnapshot rebound;
    Require(second.ReadTextInput(rebound) == S_OK && ! rebound.state.compositionStartIndex, "new host publishes restored source with no inherited composition");
    editor->SetReadOnly(true);
    Require(second.ReadTextInput(rebound) == S_OK && rebound.state.readOnly, "read-only policy synchronizes immediately");
    preview                       = rebound.state;
    preview.text                  = L"forbidden";
    preview.caretIndex            = preview.text.size();
    preview.compositionStartIndex = 0;
    preview.compositionEndIndex   = preview.text.size();
    Require(second.ApplyTextInput(rebound.revision, preview, EmbeddedTextInputAction::Preview) == E_ACCESSDENIED && editor->GetText() == L"kept",
            "read-only composition cannot change source");
}
void NativeDropNotificationChild()
{
    RequireSucceeded(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "initialize native drop child apartment");
    const auto apartment       = wil::scope_exit([] { CoUninitialize(); });
    dropNotificationFatalChild = true;
    TestRichTextNativeFileDropInsertion();
}
void EmbeddedDropNotificationChild()
{
    RequireSucceeded(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "initialize embedded drop child apartment");
    const auto apartment       = wil::scope_exit([] { CoUninitialize(); });
    dropNotificationFatalChild = true;
    TestRichTextEmbeddedFileDropInsertion();
}
[[maybe_unused]] const bool dropNotificationChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase({L"native-drop-notification", "RichDropNotificationOrigin", NativeDropNotificationChild}) &&
    DxUiFailureTests::RegisterFatalChildCase({L"embedded-drop-notification", "RichDropNotificationOrigin", EmbeddedDropNotificationChild});
std::atomic<unsigned> fileDropOriginMarker{};
[[noreturn]] __declspec(noinline) void FileDropEnterFailureOrigin(const std::runtime_error& error)
{
    fileDropOriginMarker.store(1u, std::memory_order_relaxed);
    throw error;
}
[[noreturn]] __declspec(noinline) void FileDropOverFailureOrigin(const std::runtime_error& error)
{
    fileDropOriginMarker.store(2u, std::memory_order_relaxed);
    throw error;
}
[[noreturn]] __declspec(noinline) void FileDropDropFailureOrigin(const std::runtime_error& error)
{
    fileDropOriginMarker.store(3u, std::memory_order_relaxed);
    throw error;
}
class FaultingDropReceiver final : public RichFileDropReceiver
{
public:
    unsigned phase{};
    const std::runtime_error* error{};
    bool Preview(POINTL) noexcept override
    {
        if (phase == 2u)
            FileDropOverFailureOrigin(*error);
        return true;
    }
    bool Drop(POINTL, IDataObject&, RichFileDropGuard) noexcept override
    {
        if (phase == 3u)
            FileDropDropFailureOrigin(*error);
        return true;
    }
};
template <unsigned Phase> void FileDropCallbackChild()
{
    bool apartmentInitialized = false;
    const auto apartment      = wil::scope_exit([&]
    {
        if (apartmentInitialized)
            CoUninitialize();
    });
    std::optional<std::runtime_error> error;
    std::shared_ptr<FaultingDropReceiver> receiver;
    std::optional<RichFileDropAdapter> adapter;
    Microsoft::WRL::ComPtr<DropDataObject> data;
    DWORD effect = DROPEFFECT_COPY;
    {
        const DxUi::Failure::Scope setupScope;
        error.emplace(Phase == 1u ? "file drop enter" : Phase == 2u ? "file drop over" : "file drop drop");
        RequireSucceeded(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED), "initialize file-drop child apartment");
        apartmentInitialized = true;
        receiver             = std::make_shared<FaultingDropReceiver>();
        receiver->error      = &error.value();
        adapter.emplace();
        RequireSucceeded(adapter->Attach(receiver), "attach file-drop child receiver");
        data = Microsoft::WRL::Make<DropDataObject>();
        Require(data != nullptr, "create file-drop child data");
        if constexpr (Phase == 1u)
            data->duringQuery = [&error] { FileDropEnterFailureOrigin(error.value()); };
        else
            RequireSucceeded(adapter->Target()->DragEnter(data.Get(), 0u, {}, &effect), "enter file-drop child");
    }
    if constexpr (Phase == 1u)
        static_cast<void>(adapter->Target()->DragEnter(data.Get(), 0u, {}, &effect));
    if constexpr (Phase == 2u)
    {
        receiver->phase = 2u;
        effect          = DROPEFFECT_COPY;
        static_cast<void>(adapter->Target()->DragOver(0u, {}, &effect));
    }
    if constexpr (Phase == 3u)
    {
        receiver->phase = 3u;
        effect          = DROPEFFECT_COPY;
        static_cast<void>(adapter->Target()->Drop(data.Get(), 0u, {}, &effect));
    }
}
[[maybe_unused]] const bool fileDropCallbackChildrenRegistered =
    DxUiFailureTests::RegisterFatalChildCase(
        {L"filedrop-enter-callback", "FileDropEnterFailureOrigin", FileDropCallbackChild<1u>, DxUiFailureTests::FatalFaultClass::CppException, false}) &&
    DxUiFailureTests::RegisterFatalChildCase(
        {L"filedrop-over-callback", "FileDropOverFailureOrigin", FileDropCallbackChild<2u>, DxUiFailureTests::FatalFaultClass::CppException, false}) &&
    DxUiFailureTests::RegisterFatalChildCase(
        {L"filedrop-drop-callback", "FileDropDropFailureOrigin", FileDropCallbackChild<3u>, DxUiFailureTests::FatalFaultClass::CppException, false});
} // namespace

void TestRichTextNativeLocalizedServiceCommit()
{
    AttachedHostWindow window;
    auto owned   = std::make_unique<ServiceRichEditor>();
    auto* editor = owned.get();
    window.Host().SetRoot(std::move(owned));
    RichTextStateReplacementTests::Service(*editor, window.Host(), Require);
}
void TestRichTextEmbeddedLocalizedServiceCommit()
{
    GraphicsFixture gpu;
    RequireSucceeded(gpu.Create(), "localized service borrowed graphics fixture");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "localized service shared device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(graphics, StoppedTestClock()), "localized service embedded owner");
    auto owned   = std::make_unique<ServiceRichEditor>();
    auto* editor = owned.get();
    view.Controls().SetRoot(std::move(owned));
    RichTextStateReplacementTests::Service(*editor, view.Controls(), Require);
    Require(! view.Controls().GetHwnd(), "localized embedded service commit creates no control HWND");
}
void TestRichSourceWindowHomeEndAreBoundedAndMatchWholeDocument()
{
    using namespace DxUi::RichText::Detail;

    std::wstring longDocument;
    longDocument.reserve(72'000u);
    longDocument.append(L"# **First heading**\r\n");
    longDocument.append(L"```cpp\nint start = 0;\n```\r");
    longDocument.append(L"# \n# \r\n# **a**\n# \r");
    for (unsigned i = 0u; i < 1'200u; ++i)
    {
        if ((i % 40u) == 0u)
            longDocument.append(L"```text\nblock line\n```\n");
        else if ((i % 13u) == 0u)
            longDocument.append(L"# \n");
        else
            longDocument.append(L"Body *italic* **bold** `code` line paragraph text.\r\n");
    }
    longDocument.append(L"# \r");
    longDocument.append(L"```cpp\nint tail = 1;\n```\r\n");
    longDocument.append(L"Trailing *end* **mark**\r");

    std::vector<std::wstring> cases;
    cases.push_back(longDocument);
    cases.push_back(L"# **only-heading**\r# ");
    cases.push_back(L"# \r\n**");
    cases.push_back(L"lead\r# hidden-cr-seam\ntail\r# ");

    for (size_t caseIndex = 0u; caseIndex < cases.size(); ++caseIndex)
    {
        const std::wstring& text = cases[caseIndex];
        Document document(text);
        const auto snapshot = document.Snapshot();
        const auto full     = Project(snapshot, document.Revision(), ViewMode::Rich);

        std::vector<size_t> carets{0u, text.size()};
        if (text.size() > 64u)
        {
            carets.push_back(24u);
            carets.push_back(text.size() / 2u);
            carets.push_back(text.size() - 24u);
        }
        if (const size_t emptyMarker = text.find(L"# \r\n# "); emptyMarker != std::wstring::npos)
            carets.push_back(emptyMarker + 2u);
        if (const size_t fence = text.find(L"int tail = 1;"); fence != std::wstring::npos)
            carets.push_back(fence + 4u);

        for (const size_t rawCaret : carets)
        {
            size_t caret = (std::min)(rawCaret, text.size());
            while (caret > 0u && ! snapshot.IsBoundary(caret))
                --caret;
            for (const auto operation : {SourceWindowOperation::Home, SourceWindowOperation::End})
            {
                const size_t display  = operation == SourceWindowOperation::Home ? 0u : full.text.size();
                const bool trailing   = operation == SourceWindowOperation::End;
                const size_t expected = full.ToSource(display, trailing);

                const DxUi::Detail::WorkCounterScope scope;
                const auto actual = RichSourceWindowRange(snapshot, caret, operation);
                const auto delta  = scope.Delta();
                Require((trailing ? actual.last : actual.first) == expected,
                        "DX-04 bounded RichSourceWindow Home/End preserves whole-document caret mapping and affinity");
                if (caseIndex == 0u)
                {
                    Require(delta.rich.markdownLexicalUnitsScanned < text.size() / 2u,
                            "DX-04 RichSourceWindow Home/End scans a bounded edge window instead of the whole document");
                    Require(delta.rich.displayUnitsWritten < text.size() / 2u, "DX-04 RichSourceWindow Home/End projects only a bounded edge window");
                }
            }
        }
    }
}

void RunRichTextInputTests()
{
    DXUI_RUN_TEST(TestRichSourceWindowHomeEndAreBoundedAndMatchWholeDocument);
    ScopedNonActivatingTestWindows nonActivating;
    const HRESULT initialized = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Require(SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE, "rich input fixtures initialize or borrow a COM apartment for WIC");
    const auto apartment = wil::scope_exit([initialized]
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    DXUI_RUN_TEST(TestRichTextTransientSourcePreservesHistory);
    DXUI_RUN_TEST(TestRichTextApplicationImageClipboard);
    DXUI_RUN_TEST(TestRichTextApplicationImageLoading);
    DXUI_RUN_TEST(TestRichTextApplicationImageLoaderLifecycle);
    DXUI_RUN_TEST(TestRichTextImageClipboardTransport);
    DXUI_RUN_TEST(TestRichClipboardFormatPreference);
    DXUI_RUN_TEST(TestRichClipboardNativePreference);
    DXUI_RUN_TEST(TestRichClipboardEmbeddedPreference);
    DXUI_RUN_TEST(TestRichTextOleSourceMove);
    DXUI_RUN_TEST(TestRichTextOleFileListOwnership);
    DXUI_RUN_TEST(TestRichTextOleAdapterRevocation);
    DXUI_RUN_TEST(TestRichTextOleAdapterFromMta);
    DXUI_RUN_TEST(TestRichTextOleAdapterWorkerException);
    DXUI_RUN_TEST(TestRichTextEmbeddedFileDropInsertion);
    DXUI_RUN_TEST(TestRichTextNativeFileDropInsertion);
    DXUI_RUN_TEST(TestRichTextEmbeddedFileDropCoordinates);
    DXUI_RUN_TEST(TestRichTextNativeLocalizedServiceCommit);
    DXUI_RUN_TEST(TestRichTextEmbeddedLocalizedServiceCommit);
    DXUI_RUN_TEST(TestRichTextServiceValidationAndGeometry);
    DXUI_RUN_TEST(TestRichTextNativeImeCommitCancelAndRetirement);
    DXUI_RUN_TEST(TestRichTextEmbeddedCompositionRevisionsAndRebinding);
    DXUI_RUN_TEST(TestRichTextEmbeddedMappedGeometry);
    DXUI_RUN_TEST(TestRichTextEmbeddedPreviewRebinding);
}
