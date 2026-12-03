#pragma once
// UI Automation snapshot residency (W9.7 of the performance and motion plan), on the FX12 10,000-control form with one client.
// Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.AccessibilityBuildCost.h (it uses that header's Client); the
// Embedded suite runs it, and alone with --test-accessibility-residency.
#include "Embedded.Tests.AccessibilityBuildCost.h"

#include <atomic>
#include <thread>

namespace AccessibilityResidency
{
// The first text field of a tree, in tree order.
[[nodiscard]] inline DxUi::TextField* FindFirstTextField(DxUi::Control& control)
{
    if (auto* const field = dynamic_cast<DxUi::TextField*>(&control))
        return field;
    for (size_t index = 0u; index < control.GetLogicalChildCount(); ++index)
        if (DxUi::Control* const child = control.GetLogicalChild(index))
            if (auto* const found = FindFirstTextField(*child))
                return found;
    return nullptr;
}

// What the heap frees when `held` is the last reference to a generation that nothing else shares blocks with beyond `others`.
[[nodiscard]] inline ptrdiff_t FreedWhenReleased(std::shared_ptr<const void>& held)
{
    countLiveBytes        = true;
    const ptrdiff_t start = liveBytes;
    held.reset();
    const ptrdiff_t freed = start - liveBytes;
    countLiveBytes        = false;
    return freed;
}

inline void Describe(const char* what, const DxUi::AccessibilityHeldGenerationsForTest& held)
{
    const auto bytes = [](const std::shared_ptr<const void>& generation) { return DxUi::DebugGetAccessibilityGenerationBytesForTest(generation); };
    std::cout << "W9.7 " << what << ": current " << bytes(held.current) << " B; event baseline " << (held.eventBaseline ? "held" : "none")
              << (held.eventBaseline == held.current ? " (the current one)" : "") << "; stand-in " << (held.diffBaseline ? "held" : "none")
              << "; structure notification " << (held.structureNotification ? "held" : "none") << std::endl;
}

// FX12's rows in one ScrollPanel, with or without each row's text field, one client: the bytes of its published generation.
__declspec(noinline) inline DxUi::AccessibilityGenerationBreakdownForTest FormGenerationBytes(size_t rows, bool textFields, size_t& records)
{
    AccessibilityBuildCost::View v;
    auto root    = std::make_unique<DxUi::Panel>();
    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(8.0f, 8.0f, 792.0f, 592.0f));
    for (size_t row = 0u; row < rows; ++row)
    {
        const float top    = 12.0f + static_cast<float>(row) * 32.0f;
        const float bottom = top + 28.0f;
        auto* label        = scroll->AddChild<DxUi::Label>(std::format(L"Field {:04}", row));
        label->SetBounds(D2D1::RectF(16.0f, top, 176.0f, bottom));
        if (textFields)
            scroll->AddChild<DxUi::TextField>(std::format(L"Value of field {}", row))->SetBounds(D2D1::RectF(184.0f, top, 424.0f, bottom));
        auto* checkbox = scroll->AddChild<DxUi::Checkbox>(L"Enabled");
        checkbox->SetChecked(row % 2u == 0u);
        checkbox->SetBounds(D2D1::RectF(432.0f, top, 552.0f, bottom));
        auto* toggle = scroll->AddChild<DxUi::Toggle>(L"Sync");
        toggle->SetChecked(row % 3u == 0u);
        toggle->SetBounds(D2D1::RectF(560.0f, top, 680.0f, bottom));
        scroll->AddChild<DxUi::Button>(L"Apply")->SetBounds(D2D1::RectF(688.0f, top, 788.0f, bottom));
    }
    scroll->SetContentHeight(static_cast<float>(rows) * 32.0f + 8.0f);
    v.view.Controls().SetRoot(std::move(root));
    v.Prepare();
    AccessibilityBuildCost::Client client(v.view, 0x5739000000000002ull, AccessibilityBuildCost::View::kWidth, AccessibilityBuildCost::View::kHeight);
    static_cast<void>(client.Publish());
    records = rows * (textFields ? 5u : 4u) + 2u;
    return DxUi::DebugGetAccessibilityGenerationBreakdownForTest(DxUi::DebugGetAccessibilityHeldGenerationsForTest(v.view.Controls()).current);
}

// The element reached from `from` by each direction in turn.
[[nodiscard]] inline wil::com_ptr_nothrow<IRawElementProviderFragment> Walk(IRawElementProviderFragment* from, std::initializer_list<NavigateDirection> path)
{
    wil::com_ptr_nothrow<IRawElementProviderFragment> element(from);
    for (const NavigateDirection direction : path)
    {
        wil::com_ptr_nothrow<IRawElementProviderFragment> next;
        Hr(element->Navigate(direction, next.put()), "W9.7 navigate");
        Check(next != nullptr, "W9.7 the form has the element");
        element = std::move(next);
    }
    return element;
}

// The first text field among `start`, its next siblings and, failing that, the same of its first child, to three levels.
[[nodiscard]] inline wil::com_ptr_nothrow<IRawElementProviderFragment> FindEdit(IRawElementProviderFragment* start)
{
    wil::com_ptr_nothrow<IRawElementProviderFragment> level(start);
    for (size_t depth = 0u; depth < 3u && level; ++depth)
    {
        wil::com_ptr_nothrow<IRawElementProviderFragment> candidate = level;
        for (size_t sibling = 0u; sibling < 6u && candidate; ++sibling)
        {
            wil::com_ptr_nothrow<IRawElementProviderSimple> simple;
            wil::unique_variant type;
            if (SUCCEEDED(candidate.query_to(simple.put())) && SUCCEEDED(simple->GetPropertyValue(UIA_ControlTypePropertyId, &type)) && type.vt == VT_I4 &&
                type.lVal == UIA_EditControlTypeId)
                return candidate;
            wil::com_ptr_nothrow<IRawElementProviderFragment> next;
            if (FAILED(candidate->Navigate(NavigateDirection_NextSibling, next.put())))
                break;
            candidate = std::move(next);
        }
        wil::com_ptr_nothrow<IRawElementProviderFragment> child;
        if (FAILED(level->Navigate(NavigateDirection_FirstChild, child.put())))
            break;
        level = std::move(child);
    }
    return {};
}

[[nodiscard]] inline std::wstring RangeText(ITextRangeProvider& range, HRESULT* result = nullptr)
{
    wil::unique_bstr text;
    const HRESULT hr = range.GetText(-1, text.put());
    if (result)
        *result = hr;
    return SUCCEEDED(hr) && text ? std::wstring(text.get()) : std::wstring();
}

// The generations the library holds beside the published one.
[[nodiscard]] inline size_t DistinctGenerations(const DxUi::AccessibilityHeldGenerationsForTest& held)
{
    std::vector<const void*> seen;
    for (const auto* generation : {&held.current, &held.eventBaseline, &held.diffBaseline, &held.structureNotification})
        if (*generation && std::ranges::find(seen, generation->get()) == seen.end())
            seen.push_back(generation->get());
    return seen.size();
}

// The three clauses of the gate on FX12's 10,000-control form with one client: the bytes a non-text control record and a whole
// generation take, what every generation held together takes after one value change, and the text copies a 64 Ki-unit field
// leaves behind.
__declspec(noinline) inline void TestFx12FormResidency()
{
    using namespace PerformanceFixtures;
    // Clause 1. The record's own bytes (hot core and the parts a non-text record holds, none) against what a control costs all-in.
    const DxUi::AccessibilityRecordBytesForTest record = DxUi::DebugGetAccessibilityRecordBytesForTest();
    size_t plainRecords = 0u, formRecords = 0u;
    const auto plainParts = FormGenerationBytes(2'000u, false, plainRecords);
    const uint64_t plain  = plainParts.total;
    const uint64_t form   = FormGenerationBytes(2'000u, true, formRecords).total;
    std::cout << "W9.7 per non-text control record: core " << record.core << " B, parts 0 B; all-in " << plain / plainRecords << " B per non-text control ("
              << plain << " B for " << plainRecords << " records), " << form / formRecords << " B averaged over the form with its text fields (" << form
              << " B for " << formRecords << " records; a text record adds " << (form - plain) / 2'000u << " B)" << std::endl;
    std::cout << "W9.7 where a non-text control's " << plain / plainRecords << " B go: records (core " << record.core << " B, spine, chunks) "
              << plainParts.records / plainRecords << ", name strings " << plainParts.strings / plainRecords << ", bounding rectangles and scroll scopes "
              << plainParts.rectangles / plainRecords << ", path index " << plainParts.paths / plainRecords << ", address, ordinal and fragment tables "
              << plainParts.addressAndOrdinal / plainRecords << ", label index " << plainParts.labelIndex / plainRecords << " (B per control)" << std::endl;
    // The gate's 512 B is the record's own bytes, its hot core and the parts it holds (a non-text record holds none); the strings,
    // rectangles and tables above are per control too and are printed beside it, so 376 B is not read as the cost of a control.
    Check(record.core <= 512u, "W9.7 gate: a non-text control record (core, no part) is at most 512 B");

    GraphicsFixture gpu;
    Hr(gpu.Create(), "W9.7 FX12 WARP device");
    const Variant* const variant = Fx12::kDefinition.FindVariant("form-10k");
    Check(variant != nullptr, "FX12 declares its 10,000-control form");
    EmbeddedInstance instance;
    instance.Instantiate(Fx12::kDefinition);
    Hr(instance.Create(gpu.device.get(), *variant), "W9.7 FX12 form-10k scene");
    for (size_t step = 0u; step < Fx12::kPhases[Fx12::kWarm].steps; ++step)
    {
        instance.Step(Fx12::kWarm, step);
        Hr(instance.Frame(gpu), "W9.7 FX12 warm frame");
    }
    // The 64 Ki-unit text is in the form before the whole build, so the build's block holds the field's record with it.
    DxUi::ControlHost& host      = instance.View().Controls();
    DxUi::TextField* const field = FindFirstTextField(*host.GetRoot());
    Check(field != nullptr, "W9.7 the form has a text field");
    field->SetText(std::wstring(65'536u, L'a'));
    Hr(instance.Frame(gpu), "W9.7 FX12 first text frame");
    DxUi::DebugResetAccessibilityIncrementalVerificationForTest();
    AccessibilityBuildCost::Client client(instance.View(), 0x5739000000000001ull, variant->width, variant->height);
    static_cast<void>(client.Publish());
    auto held                                                 = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    const DxUi::AccessibilityGenerationBreakdownForTest parts = DxUi::DebugGetAccessibilityGenerationBreakdownForTest(held.current);
    const uint64_t one                                        = parts.total;
    std::cout << "W9.7 one generation of the 10,000-control form: " << one << " B, " << one / 10'002u << " B per control all-in: records (cores, parts, spine) "
              << parts.records << ", name strings " << parts.strings << ", rectangles and scroll scopes " << parts.rectangles << ", path index " << parts.paths
              << ", address, ordinal and fragment tables " << parts.addressAndOrdinal << ", label index " << parts.labelIndex << std::endl;
    Describe("after the attachment", held);

    // Clause 2: one value change.
    auto before = held.current;
    held        = {};
    instance.Step(Fx12::kValue, 0u);
    Hr(instance.Frame(gpu), "W9.7 value frame");
    Check(client.Publish() == 1u, "W9.7 the value change publishes");
    held = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    Describe("after one value change", held);
    const uint64_t current = DxUi::DebugGetAccessibilityGenerationBytesForTest(held.current);
    Check(held.current != before, "W9.7 the value change published a new generation");
    Check(DistinctGenerations(held) == 1u && before.use_count() == 1, "W9.7 gate: after one value change the library holds the published generation alone");
    held                  = {};
    const ptrdiff_t freed = FreedWhenReleased(before); // what the generation before would add if a client held it
    const double ratio    = double(current + static_cast<uint64_t>((std::max<ptrdiff_t>)(freed, 0))) / double(one);
    std::cout << "W9.7 after one value change: current generation " << current << " B; the generation before it, if a client held it, adds " << freed
              << " B: all generations together " << ratio << " x one generation" << std::endl;
#if _ITERATOR_DEBUG_LEVEL == 0
    Check(ratio <= 1.1, "W9.7 gate: after one value change all generations together are at most 1.1 x one generation");
#endif

    // Clause 3: the 64 Ki-unit field, whose text is in the whole build, changes. The generation carrying the old text (the one
    // before, which the whole build's block and the field's record in it belong to) must not be pinned by the current one:
    // once the test lets it go, the heap frees the old 128 KiB.
    const DxUi::Detail::WorkCounterScope work;
    auto olderText = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host).current;
    field->SetText(std::wstring(65'536u, L'b'));
    Hr(instance.Frame(gpu), "W9.7 second text frame");
    Check(client.Publish() == 1u, "W9.7 the text change publishes");
    const uint64_t beforeTextBytes = DxUi::DebugGetAccessibilityGenerationBytesForTest(olderText); // now alone with the old text
    const uint64_t afterTextBytes  = DxUi::DebugGetAccessibilityGenerationBytesForTest(DxUi::DebugGetAccessibilityHeldGenerationsForTest(host).current);
    Check(DistinctGenerations(DxUi::DebugGetAccessibilityHeldGenerationsForTest(host)) == 1u && olderText.use_count() == 1,
          "W9.7 gate: after the text changed the library holds no generation that carries the previous text");
    const ptrdiff_t oldFreed = FreedWhenReleased(olderText);
    std::cout << "W9.7 a 64 Ki-unit field whose text is in the whole build changes: text copies " << work.Delta().accessibility.textCopies
              << ", the previous generation held alone frees " << oldFreed << " B (the old text is 131,072 B); the previous generation reports "
              << beforeTextBytes << " B, the published one " << afterTextBytes << " B" << std::endl;
    Check(work.Delta().accessibility.textCopies == 0u, "W9.7 gate: a 64 Ki-unit field is never copied into a record");
    Check(oldFreed >= 131'072, "W9.7 gate: the old 64 Ki-unit text is held by no generation but the one before it: the current generation keeps no copy");
    Check(DxUi::DebugGetAccessibilityIncrementalMismatchCountForTest() == 0u, "W9.7 every incremental publication equals a whole build");
}

// The last listener leaves (W9.7). A view unrequested while nobody listens records a change (a 64 Ki-unit field's new text);
// a listener arrives and the first provider call builds it, the baseline staying the generation before (an owed delta); the
// listener leaves, and the next provider call or update makes the baseline the published generation, so the older generation
// is held by nobody in the library: its 128 KiB of text is released with the reference a test kept. A text range and an
// element a client holds keep answering, and a returning listener finds the cycle with no publication lost or repeated.
__declspec(noinline) inline void TestTheLastListenerLeaves()
{
    using namespace PerformanceFixtures;
    GraphicsFixture gpu;
    Hr(gpu.Create(), "W9.7 listener WARP device");
    const Variant* const variant = Fx12::kDefinition.FindVariant("form-10k");
    EmbeddedInstance instance;
    instance.Instantiate(Fx12::kDefinition);
    Hr(instance.Create(gpu.device.get(), *variant), "W9.7 listener FX12 form-10k scene");
    for (size_t step = 0u; step < Fx12::kPhases[Fx12::kWarm].steps; ++step)
    {
        instance.Step(Fx12::kWarm, step);
        Hr(instance.Frame(gpu), "W9.7 listener warm frame");
    }
    DxUi::EmbeddedHost& view     = instance.View();
    DxUi::ControlHost& host      = view.Controls();
    DxUi::TextField* const field = FindFirstTextField(*host.GetRoot());
    Check(field != nullptr, "W9.7 the form has a text field");
    const std::wstring textA(65'536u, L'a'), textB(65'536u, L'b'), textC(65'536u, L'c'), textD(65'536u, L'd');
    field->SetText(textA);
    Hr(instance.Frame(gpu), "W9.7 first text frame");

    const std::optional<bool> outer = DxUi::DebugGetAccessibilitySystemListenersForTest();
    const auto restore              = wil::scope_exit([&] { DxUi::DebugSetAccessibilitySystemListenersForTest(outer); });
    DxUi::DebugSetAccessibilitySystemListenersForTest(false); // Nobody listens.
    DxUi::DebugResetAccessibilityIncrementalVerificationForTest();
    const DxUi::EmbeddedAccessibilityPlacement placement{{0.0, 0.0, double(variant->width), double(variant->height)}, true};
    auto site = std::make_shared<Fx6::Site>();
    Hr(view.AttachAccessibility(site, 0x5739000000000003ull, placement), "W9.7 attach");
    wil::com_ptr_nothrow<IRawElementProviderFragmentRoot> root;
    Hr(view.GetAccessibilityProvider(root.put()), "W9.7 root provider");
    site->root        = root.get();
    const auto detach = wil::scope_exit([&]
    {
        site->root = nullptr;
        root.reset();
        view.DisconnectAccessibility();
    });
    wil::com_ptr_nothrow<IRawElementProviderFragment> rootFragment;
    Hr(root.query_to(rootFragment.put()), "W9.7 root fragment");

    // The change recorded unheard: the view is unrequested, so the update builds nothing.
    field->SetText(textB);
    Hr(instance.Frame(gpu), "W9.7 second text frame");
    const uint64_t built = DxUi::DebugGetAccessibilityPublicationCountForTest();
    Check(SUCCEEDED(view.UpdateAccessibility(placement)), "W9.7 the change is recorded");
    Check(DxUi::DebugGetAccessibilityPublicationCountForTest() == built, "W9.7 an unrequested view with no listener builds nothing");

    // A listener arrives; the first provider call builds the recorded update and owes its delta.
    DxUi::DebugSetAccessibilitySystemListenersForTest(true);
    wil::com_ptr_nothrow<IRawElementProviderFragment> first = Walk(rootFragment.get(), {NavigateDirection_FirstChild});
    Check(DxUi::DebugGetAccessibilityPublicationCountForTest() == built + 1u, "W9.7 the first provider call builds the recorded update");
    auto held = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    Describe("a listener's first request", held);
    Check(DistinctGenerations(held) == 2u && held.eventBaseline != held.current, "W9.7 with a listener the event baseline is the generation before");
    const uint64_t withBaseline    = DxUi::DebugGetAccessibilityGenerationBytesForTest(held.current);
    auto older                     = held.eventBaseline;
    held                           = {};
    const long holdersWithListener = older.use_count();

    // The listener leaves; the next provider call releases the baseline.
    DxUi::DebugSetAccessibilitySystemListenersForTest(false);
    static_cast<void>(Walk(rootFragment.get(), {NavigateDirection_FirstChild}));
    held = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    Check(DistinctGenerations(held) == 1u && held.eventBaseline == held.current, "W9.7 when the listener left, only the published generation is held");
    const long holdersAfter = older.use_count();
    held                    = {};
    std::cout << "W9.7 the listener leaves: holders of the older generation " << holdersWithListener << " -> " << holdersAfter << " (the test's own is 1)"
              << std::endl;
    Check(holdersAfter == 1, "W9.7 nothing in the library holds the generation before the published one");
    const ptrdiff_t released = FreedWhenReleased(older);
    std::cout << "W9.7 releasing it frees " << released << " B (the previous 64 Ki text is 131,072 B), published generation " << withBaseline << " B"
              << std::endl;
    Check(released >= 131'072, "W9.7 the released generation carried the previous 64 Ki-unit text");

    // A text range and an element a client holds, then a change, and the listener cycle.
    DxUi::DebugSetAccessibilitySystemListenersForTest(true);
    wil::com_ptr_nothrow<IRawElementProviderFragment> fieldFragment = FindEdit(first.get());
    Check(fieldFragment != nullptr, "W9.7 the form's first element leads to its text field");
    wil::com_ptr_nothrow<IRawElementProviderSimple> fieldSimple;
    Hr(fieldFragment.query_to(fieldSimple.put()), "W9.7 field provider");
    wil::com_ptr_nothrow<IUnknown> pattern;
    Hr(fieldSimple->GetPatternProvider(UIA_TextPatternId, pattern.put()), "W9.7 text pattern");
    wil::com_ptr_nothrow<ITextProvider> text;
    Hr(pattern.query_to(text.put()), "W9.7 text interface");
    wil::com_ptr_nothrow<ITextRangeProvider> range;
    Hr(text->get_DocumentRange(range.put()), "W9.7 document range");
    Check(RangeText(*range.get()) == textB, "W9.7 the held range reads the field's text");
    auto pinned = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host).current; // the generation the range and the element pin
    field->SetText(textC);
    Hr(instance.Frame(gpu), "W9.7 third text frame");
    uint64_t before = DxUi::DebugGetAccessibilityPublicationCountForTest();
    Check(SUCCEEDED(view.UpdateAccessibility(placement)) && DxUi::DebugGetAccessibilityPublicationCountForTest() == before + 1u,
          "W9.7 a requested view with a listener publishes the change");
    DxUi::DebugSetAccessibilitySystemListenersForTest(false); // Leaves again.
    Check(view.UpdateAccessibility(placement) == S_FALSE, "W9.7 an unchanged update owes nothing once the listener left");
    held = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    Check(DistinctGenerations(held) == 1u && held.current != pinned, "W9.7 the library holds the published generation alone while a client holds an older one");
    held                        = {};
    HRESULT rangeResult         = E_FAIL;
    const std::wstring heldRead = RangeText(*range.get(), &rangeResult);
    std::cout << "W9.7 a held range after the listener left and the text changed: hr " << std::hex << static_cast<unsigned long>(rangeResult) << std::dec
              << ", " << heldRead.size() << " units" << std::endl;
    Check(SUCCEEDED(rangeResult) && (heldRead == textB || heldRead == textC || heldRead.empty()),
          "W9.7 a held text range answers with its generation's or the current text, or with nothing, and never reads freed memory");
    wil::unique_variant value;
    Hr(fieldSimple->GetPropertyValue(UIA_ValueValuePropertyId, &value), "W9.7 the held element's value");
    Check(value.vt == VT_BSTR || value.vt == VT_EMPTY, "W9.7 a held element answers");
    // Another thread reads the published snapshot while the library moves its baselines (owner-confined) across a cycle.
    std::atomic<bool> stop{false};
    std::atomic<uint64_t> reads{0u};
    std::thread worker([&]
    {
        while (! stop.load(std::memory_order_acquire))
        {
            const uint64_t bytes = DxUi::DebugGetAccessibilityGenerationBytesForTest(DxUi::DebugHoldAccessibilitySnapshotForTest(host));
            if (bytes != 0u)
                reads.fetch_add(1u, std::memory_order_relaxed);
        }
    });
    for (size_t turn = 0u; turn < 4u; ++turn)
    {
        DxUi::DebugSetAccessibilitySystemListenersForTest(turn % 2u == 0u);
        field->SetText(turn % 2u == 0u ? textD : textC);
        Hr(instance.Frame(gpu), "W9.7 cycle frame");
        Check(SUCCEEDED(view.UpdateAccessibility(placement)), "W9.7 cycle update");
    }
    stop.store(true, std::memory_order_release);
    worker.join();
    // Listener returns: the next change publishes once.
    DxUi::DebugSetAccessibilitySystemListenersForTest(true);
    field->SetText(textB);
    Hr(instance.Frame(gpu), "W9.7 returned-listener frame");
    before = DxUi::DebugGetAccessibilityPublicationCountForTest();
    Check(SUCCEEDED(view.UpdateAccessibility(placement)) && DxUi::DebugGetAccessibilityPublicationCountForTest() == before + 1u,
          "W9.7 a returned listener's change publishes once");
    held = DxUi::DebugGetAccessibilityHeldGenerationsForTest(host);
    Check(DistinctGenerations(held) == 1u, "W9.7 after the cycle one generation is held");
    held = {};
    range.reset();
    fieldSimple.reset();
    pattern.reset();
    text.reset();
    fieldFragment.reset();
    // `first` and `rootFragment` still belong to the pinned generation, so releasing the test's own reference is not the last one and the
    // heap frees nothing.
    const ptrdiff_t last = FreedWhenReleased(pinned);
    std::cout << "W9.7 a client releasing one reference while another to the same generation is held frees " << last << " B" << std::endl;
    Check(DxUi::DebugGetAccessibilityIncrementalMismatchCountForTest() == 0u, "W9.7 every incremental publication equals a whole build");
}

inline void Run()
{
    const bool wasVerifying = DxUi::DebugGetAccessibilityIncrementalVerificationForTest();
    DxUi::DebugSetAccessibilityIncrementalVerificationForTest(true);
    TestTheLastListenerLeaves();
    TestFx12FormResidency();
    DxUi::DebugSetAccessibilityIncrementalVerificationForTest(wasVerifying);
}
} // namespace AccessibilityResidency
