#pragma once
#include "Controls/DxUi.RichSemanticGeometry.h"
#include "Controls/DxUi.SemanticExtensions.h"
#include "Support.Tests.DiagramFitSamples.h"
#include "Support.Tests.PreparedFlowchart.h"
#include "Support.Tests.RichSemanticDocument.h"
#include <DxUi/DxUi.h>
#include <tuple>

namespace SemanticDiagramTests
{
using namespace DxUi;
using namespace DxUi::RichText;
using namespace DxUi::RichText::Detail;
struct Scenario
{
    std::wstring_view source;
    bool diagram{}, diagnostic{};
    SemanticDiagnosticKind issue{};
};
inline constexpr Scenario scenarios[] = {
    {L"```mermaid\ngraph TD;A-->B\n```\n", true},
    {L"~~~mermaid\ngraph LR;A-->|yes|B\n~~~", true},
    {L"> ```mermaid\r\n> graph LR;A-->|yes|B\r\n> ```\r\n", true},
    {L"- ```mermaid\n  graph TD;A-->B\n  ```\n", true},
    {L"ref[^n]\n\n[^n]: body\n    ```mermaid\n    graph TD;A-->B\n    ```\n", true},
    {L"```mermaid\ngraph BT;A[\"Unicode \u03b2 \U0001f600\"]-->B;B-->A;A-->A\n```", true},
    {L"```Mermaid\ngraph TD;A-->B\n```\n"},
    {L"```mermaidx\ngraph TD;A-->B\n```\n"},
    {L"```mermaid {theme:default}\ngraph TD;A-->B\n```\n", false, true, SemanticDiagnosticKind::UnsupportedDiagram},
    {L"```mermaid\nsequenceDiagram\nA->>B: hello\n```\n", true},
    {L"```mermaid\nsequenceDiagram\nloop later\n```\n", false, true, SemanticDiagnosticKind::UnsupportedDiagram},
    {L"```mermaid\ngraph TD;A-->\n```\n", false, true, SemanticDiagnosticKind::MalformedDiagram},
    {L"```mermaid\ngraph TD;\U0001f600-->A\n```\n", false, true, SemanticDiagnosticKind::MalformedDiagram},
    {L"```mermaid\ngraph TD\n```\n", false, true, SemanticDiagnosticKind::EmptyDiagram},
    {L"```mermaid\ngraph TD;A-->B\n", false, true, SemanticDiagnosticKind::UnclosedDiagram},
    {L"```mermaid\n%%{init: {}}%%\ngraph TD;A\n```\n", false, true, SemanticDiagnosticKind::UnsupportedDiagram},
};
template <typename Check> inline std::shared_ptr<const SemanticDocument> Complete(SemanticBuilder& builder, Check&& check)
{
    std::size_t turns{};
    while (builder.HasPendingPreparation())
    {
        const auto step = builder.Advance(7u);
        check(step.workUnits > 0u && step.workUnits <= 7u, "native semantic work respects each owner event allowance");
        check(++turns < 200000u, "native semantic preparation remains finite");
    }
    return builder.Published();
}
template <typename Check>
inline std::shared_ptr<const SemanticDocument> Build(std::wstring_view source, Check&& check, MarkdownProfile profile = MarkdownProfile::RichMarkdown)
{
    const auto syntax = RichSemanticDocumentTests::Parse(source, profile);
    SemanticBuilder builder;
    builder.Begin(syntax);
    return Complete(builder, check);
}
template <typename Check> inline void Core(Check&& check)
{
    for (const auto& scenario : scenarios)
    {
        const auto doc = Build(scenario.source, check);
        check(doc->Syntax()->Source() == scenario.source, "native semantics retain the exact original source and EOLs");
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == (scenario.diagram ? 1u : 0u) && doc->Diagnostics().size() == (scenario.diagnostic ? 1u : 0u),
              "native object/fallback classification matches independent expectations");
        if (scenario.diagram)
        {
            const auto& native  = diagrams.front();
            const auto& element = doc->Elements()[native.element];
            check(element.role == SemanticRole::Diagram && native.display.last - native.display.first == 1u &&
                      doc->Map().Display()[native.display.first] == L'\ufffc',
                  "prepared diagrams have one source-owning replacement character");
            check(element.name.find(L"A") != std::wstring::npos && element.name.find(L"Connections:") != std::wstring::npos,
                  "diagram alternative exposes node identities and graph relationships");
            check(native.bodyUnits.size() == native.graph->source.size(), "every normalized body unit retains original-source provenance");
            for (const auto& node : native.graph->nodes)
            {
                const auto raw = native.SourceRange(node.identifier);
                check(raw && doc->Syntax()->SliceInBlock(*raw) ==
                                 std::wstring_view(native.graph->source).substr(node.identifier.first, node.identifier.last - node.identifier.first),
                      "node IDs map through container prefixes and CRLF to their exact raw spelling");
            }
            for (auto source = element.source.first; source < element.source.last; ++source)
                if (IsEditBoundary(doc->Syntax()->Source(), source))
                    check(doc->Map().ToDisplay(source, MappingAffinity::Leading) == native.display.first,
                          "hidden raw fence positions retain atomic primary editing affinity");
        }
        if (scenario.diagnostic)
        {
            const auto& diagnostic = doc->Diagnostics().front();
            check(diagnostic.kind == scenario.issue && doc->Elements()[diagnostic.element].role == SemanticRole::Code &&
                      ! doc->Elements()[diagnostic.element].title.empty(),
                  "literal fallback retains its explicit typed diagnostic and accessible explanation");
            check(IsEditBoundary(doc->Syntax()->Source(), diagnostic.source.first) && IsEditBoundary(doc->Syntax()->Source(), diagnostic.source.last),
                  "native diagnostics never split Unicode scalars or original CRLF pairs");
            if (scenario.source.find(L"\U0001f600") != std::wstring_view::npos)
                check(doc->Syntax()->SliceInBlock(diagnostic.source) == L"\U0001f600",
                      "invalid non-ASCII identifier selects the complete supplementary scalar");
        }
    }
    for (const auto& [metadata, expectedName, expectedHelp] :
         {std::tuple{L"accTitle: System map\naccDescr: Describes the system\n", L"System map", L"Describes the system"},
          std::tuple{L"accTitle: System map\n", L"System map", L""},
          std::tuple{L"accDescr: Describes the system\n", L"", L"Describes the system"}})
    {
        const std::wstring source = std::wstring(L"```mermaid\ngraph TD\n") + metadata + L"A-->B\n```";
        const auto doc            = Build(source, check);
        const auto diagrams       = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Syntax()->Source() == source, "accessible metadata retains the original source");
        if (diagrams.size() != 1u)
            continue;
        const auto& element = doc->Elements()[diagrams.front().element];
        check(*expectedName ? element.name == expectedName : element.name.find(L"Connections:") != std::wstring::npos,
              "diagram name uses the authored title or generated graph summary");
        check(*expectedHelp ? element.title == expectedHelp : element.title.find(L"Connections:") != std::wstring::npos,
              "diagram help uses the authored description or generated graph summary");
    }
    {
        const auto doc      = Build(L"```mermaid\nclassDiagram\nInterface <|.. Implementation\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"Implementation implements Interface") != std::wstring::npos,
              "class realization exposes implementation semantics in the accessible alternative");
    }
    {
        const auto doc      = Build(L"```mermaid\nclassDiagram\nA \"1\" --> \"0..*\" B\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"A [1] \u2192 B [0..*]") != std::wstring::npos,
              "class cardinalities remain attached to the correct accessible endpoints");
    }
    {
        const auto doc      = Build(L"```mermaid\ngraph TD\nsubgraph O[Outer]\nsubgraph I[Inner]\nA-->B\nend\nend\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"Groups: Outer: A; B; Inner: A; B;") != std::wstring::npos,
              "nested group titles and memberships occur in the accessible graph alternative");
    }
    {
        const auto doc      = Build(L"```mermaid\nstateDiagram-v2\nstate Outer {\nstate Inner {\nA-->B\n}\n}\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"Groups: Outer: A; B; Inner: A; B;") != std::wstring::npos,
              "state composite hierarchy appears in the accessible graph alternative");
    }
    {
        const auto doc      = Build(L"```mermaid\nstateDiagram-v2\nS\nnote right of S: Review this state\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"S note: Review this state") != std::wstring::npos,
              "state notes expose their target and text in the accessible graph alternative");
    }
    {
        const auto doc      = Build(L"```mermaid\nstateDiagram-v2\nS\nnote left of S\nFirst line\nSecond line\nend note\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"S note: First line\nSecond line") != std::wstring::npos,
              "multiline notes retain their text and target in the accessible alternative");
    }
    {
        const auto doc      = Build(L"```mermaid\nclassDiagram\nWhole *-- Part\n```", check);
        const auto diagrams = SemanticExtensionAccess::Diagrams(*doc);
        check(diagrams.size() == 1u && doc->Elements()[diagrams.front().element].name.find(L"Part is part of Whole") != std::wstring::npos,
              "composition exposes whole and part in the accessible alternative");
    }
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        const auto doc = Build(scenarios[0u].source, check, profile);
        check(SemanticExtensionAccess::Diagrams(*doc).empty() && doc->Diagnostics().empty() && doc->Elements()[1u].role == SemanticRole::Code,
              "pinned base profiles do not acquire Mermaid semantics");
    }
    std::wstring many;
    for (std::size_t index = 0u; index <= SemanticExtensions::MaximumObjects; ++index)
        many += scenarios[0u].source;
    const auto limited = Build(many, check);
    check(SemanticExtensionAccess::Diagrams(*limited).size() == SemanticExtensions::MaximumObjects && limited->Diagnostics().size() == 1u &&
              limited->Diagnostics().front().kind == SemanticDiagnosticKind::DiagramCapacity,
          "document object admission occurs before preparing the next graph");
    for (const bool mathFirst : {false, true})
    {
        std::wstring formulas(0u, L' '), graphs(0u, L' ');
        for (std::size_t index = 0u; index < 100u; ++index)
            formulas.append(L"$x$ ");
        formulas.append(L"\n\n");
        for (std::size_t index = 0u; index < 29u; ++index)
            graphs.append(scenarios[0u].source);
        const auto mixed = Build(mathFirst ? formulas + graphs : graphs + formulas, check);
        check(SemanticExtensionAccess::Diagrams(*mixed).size() + SemanticExtensionAccess::Maths(*mixed).size() == SemanticExtensions::MaximumObjects &&
                  mixed->Diagnostics().size() == 1u,
              "math and diagrams share one source-ordered native object limit in either order");
        check(mixed->Diagnostics().front().kind == (mathFirst ? SemanticDiagnosticKind::DiagramCapacity : SemanticDiagnosticKind::MathCapacity),
              "the first object beyond the combined limit has the matching exact-source fallback diagnostic");
    }
    {
        std::wstring source(0u, L' ');
        for (std::size_t index = 0u; index < 126u; ++index)
            source.append(L"$x$ ");
        source.append(L"\n\n").append(scenarios[0u].source).append(L"\n![one](one.png) ![extra](extra.png \"Caption\") <img src='other.png' alt='other'>\n");
        const auto mixed  = Build(source, check);
        const auto images = SemanticExtensionAccess::Images(*mixed);
        check(SemanticExtensionAccess::Maths(*mixed).size() == 126u && SemanticExtensionAccess::Diagrams(*mixed).size() == 1u && images.size() == 1u &&
                  mixed->Diagnostics().size() == 2u && mixed->Syntax()->Source() == source,
              "math, diagrams, Markdown and HTML images share one admitted-object ceiling with exact source");
        for (const auto& diagnostic : mixed->Diagnostics())
            check(diagnostic.kind == SemanticDiagnosticKind::ImageCapacity && diagnostic.element < mixed->Elements().size() &&
                      mixed->Elements()[diagnostic.element].role == SemanticRole::Image && diagnostic.source.first < diagnostic.source.last,
                  "each over-capacity image reports its own source-ranged image diagnostic");
        const auto extra =
            std::ranges::find_if(mixed->Elements(), [](const auto& element) { return element.role == SemanticRole::Image && element.name == L"extra"; });
        check(extra != mixed->Elements().end() && extra->title == L"Caption" && mixed->Map().Display().find(L"[image: extra]") != std::wstring::npos,
              "over-capacity image preserves its authored title and visible alternative");
    }
    {
        std::wstring source = L"$\\input{x}$ ";
        for (std::size_t index = 0u; index < SemanticExtensions::MaximumObjects; ++index)
            source.append(L"![x](x.png) ");
        const auto mixed = Build(source, check);
        check(SemanticExtensionAccess::Images(*mixed).size() == SemanticExtensions::MaximumObjects && SemanticExtensionAccess::Maths(*mixed).empty() &&
                  mixed->Diagnostics().size() == 1u && mixed->Diagnostics()[0u].kind == SemanticDiagnosticKind::UnsupportedMath,
              "rejected math consumes no admitted-object slot");
    }
    {
        const std::wstring formula(4095u, L'+'); // 4095 atoms plus their root: independently counted 4096 records.
        std::wstring formulas(0u, L' ');
        for (unsigned index = 0u; index < 9u; ++index)
        {
            if (index < 4u)
                formulas.append(L"$").append(formula).append(L"$\n\n");
            else
                formulas.append(L"```math\n").append(formula).append(L"\n```\n\n");
        }
        const auto exact = Build(formulas, check);
        check(SemanticExtensionAccess::Maths(*exact).size() == 8u && exact->Diagnostics().size() == 1u &&
                  exact->Diagnostics()[0u].kind == SemanticDiagnosticKind::MathCapacity && exact->Syntax()->Source() == formulas,
              "inline and fenced math share the exact 32768-record document boundary and preserve the first refused source");
        const auto objects = std::wstring(L"![fixture](fixture.png)\n\n") + std::wstring(scenarios[0u].source) + L"\n";
        const auto first   = Build(objects + formulas, check);
        check(SemanticExtensionAccess::Maths(*first).size() == 7u && SemanticExtensionAccess::Images(*first).size() == 1u &&
                  SemanticExtensionAccess::Diagrams(*first).size() == 1u && first->Diagnostics().size() == 2u &&
                  std::ranges::all_of(first->Diagnostics(), [](const auto& issue) { return issue.kind == SemanticDiagnosticKind::MathCapacity; }),
              "image placements and graph records reserve the same ledger before later formulas are considered");
        // Eight formulas fill the ledger; remove the already refused ninth one
        // so only the later image and graph diagnostics remain.
        const auto lastFence = formulas.rfind(L"```math\n");
        const auto last      = Build(formulas.substr(0u, lastFence) + objects, check);
        check(SemanticExtensionAccess::Maths(*last).size() == 8u && SemanticExtensionAccess::Images(*last).empty() &&
                  SemanticExtensionAccess::Diagrams(*last).empty() && last->Diagnostics().size() == 2u &&
                  last->Diagnostics()[0u].kind == SemanticDiagnosticKind::ImageCapacity &&
                  last->Diagnostics()[1u].kind == SemanticDiagnosticKind::DiagramCapacity,
              "a full mathematical record ledger refuses later image and graph admission in source order");
    }
    const auto large = Build(L"```mermaid\n" + std::wstring(NativeFlowchartParser::MaximumSourceUnits + 1u, L' ') + L"\n```\n", check);
    check(SemanticExtensionAccess::Diagrams(*large).empty() && large->Diagnostics().size() == 1u &&
              large->Diagnostics().front().kind == SemanticDiagnosticKind::DiagramCapacity,
          "oversized graph bodies retain source without copying a parser model");
    SemanticBuilder builder;
    const auto oldSyntax = RichSemanticDocumentTests::Parse(L"old", MarkdownProfile::RichMarkdown);
    builder.Begin(oldSyntax);
    const auto old  = Complete(builder, check);
    const auto next = RichSemanticDocumentTests::Parse(L"```mermaid\ngraph TD;A[\"" + std::wstring(1000u, L'x') + L"\"]\n```\n", MarkdownProfile::RichMarkdown);
    builder.Begin(next);
    builder.Advance(8u);
    check(builder.HasPendingPreparation() && builder.Published() == old, "partial native parsing cannot publish a half-prepared semantic graph");
    builder.Cancel();
    check(builder.Published() == old && old->Syntax()->Source() == L"old", "native cancellation preserves held immutable semantics");
    builder.Begin(next);
    builder.Advance(4u);
    builder.Begin(oldSyntax);
    check(! builder.HasPendingPreparation() && builder.Published() == old, "replacement with the current publication rejects stale native completion");
}
template <typename Check> inline void Geometry(Check&& check)
{
    const auto real    = PreparedFlowchartTests::WriteFactory();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    const auto calls   = Microsoft::WRL::Make<NativeTextTests::CountingWriteFactory>(real.get());
    if (! calls)
        throw std::bad_alloc();
    for (const auto& scenario : scenarios)
    {
        if (! scenario.diagram)
            continue;
        const auto doc = Build(scenario.source, check);
        for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
        {
            LayoutOptions options;
            options.widthDip         = 1024.0f;
            options.readingDirection = direction;
            PreparedSemanticGeometry geometry;
            geometry.Begin(calls.Get(), doc, options, drawing.get(), {1u, 1u});
            std::size_t turns{};
            while (geometry.Pending())
            {
                const auto before = calls->layouts;
                const auto step   = geometry.Advance({1u, 3u});
                check(step.layoutsPrepared <= 1u && step.blockSteps <= 3u && calls->layouts - before == step.layoutsPrepared,
                      "object labels and the positioning paragraph share the same real SDK budget");
                check(++turns < 20000u, "native paragraph object preparation makes finite progress");
            }
            check(geometry.Ready() && geometry.HasNativeObjects(), "complete native objects acknowledge source-matched geometry");
            for (const auto& native : SemanticExtensionAccess::Diagrams(*doc))
            {
                const auto& element = doc->Elements()[native.element];
                const auto bounds   = geometry.ElementBounds(native.element);
                check(bounds && bounds->right > bounds->left && bounds->bottom > bounds->top && ! geometry.SourceRange(element.source).empty(),
                      "an exact raw fence range exposes the measured native object rectangle");
                for (auto at = element.source.first; at < element.source.last; ++at)
                    if (IsEditBoundary(doc->Syntax()->Source(), at))
                        check(geometry.SourceCaret(at).height <= options.fontSizeDip + 0.01f,
                              "opaque object caret height follows text instead of the full graphic");
            }
            std::size_t source{};
            for (const auto& line : geometry.SourceLines())
            {
                check(line.first == source && line.second >= line.first, "native visual lines remain an ordered source partition");
                source = line.second;
            }
            check(source == doc->Map().SourceLength(), "native visual line units cover every original source unit");
        }
    }
    const auto mathDocument = Build(L"$x^2$", check);
    const auto initialized  = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(initialized) && initialized != RPC_E_CHANGED_MODE)
        THROW_IF_FAILED(initialized);
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    wil::com_ptr<IWICBitmap> bitmap;
    THROW_IF_FAILED(imaging->CreateBitmap(512u, 256u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
    wil::com_ptr<ID2D1RenderTarget> target;
    const auto properties =
        D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
    LayoutOptions mathOptions;
    mathOptions.widthDip = 480.f;
    PreparedSemanticGeometry mathGeometry;
    check(mathGeometry.Begin(real.get(), mathDocument, mathOptions, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Pending,
          "initial native math geometry prepares asynchronously");
    while (mathGeometry.Pending())
        static_cast<void>(mathGeometry.Advance());
    check(mathGeometry.Begin(real.get(), mathDocument, mathOptions, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Complete,
          "identical math geometry reuses its publication");
    mathOptions.dpi = 192.f;
    check(mathGeometry.Begin(real.get(), mathDocument, mathOptions, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Pending,
          "a DPI change retires math geometry that may contain device corrections");
    while (mathGeometry.Pending())
        static_cast<void>(mathGeometry.Advance());
    check(mathGeometry.Begin(real.get(), mathDocument, mathOptions, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Complete,
          "the new DPI reuses only its own completed geometry");
    for (const auto invalidDpi : {0.f, 4097.f})
    {
        auto invalid = mathOptions;
        invalid.dpi  = invalidDpi;
        const bool rejected =
            mathGeometry.Begin(real.get(), mathDocument, invalid, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Failed &&
            mathGeometry.Result() == E_INVALIDARG;
        check(rejected &&
                  mathGeometry.Begin(real.get(), mathDocument, mathOptions, drawing.get(), {1u, 1u}, {}, target.get()) == LayoutPreparationStatus::Complete,
              "invalid DPI preserves the previous published native geometry");
    }
}
template <typename Check> inline void PositionedRaster(Check&& check)
{
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    check(SUCCEEDED(initialized) || initialized == RPC_E_CHANGED_MODE, "native paragraph raster imaging apartment");
    const auto apartment = wil::scope_exit([&]() noexcept
    {
        if (SUCCEEDED(initialized))
            CoUninitialize();
    });
    wil::com_ptr<IWICImagingFactory> imaging;
    THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
    const auto write   = PreparedFlowchartTests::WriteFactory();
    const auto drawing = PreparedFlowchartTests::DrawingFactory();
    for (const auto direction : {DWRITE_READING_DIRECTION_LEFT_TO_RIGHT, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT})
    {
        const auto doc = Build(L"```mermaid\ngraph TD;A[\"Unicode \\n\u03b2\"]-->|yes|B;B-->A\n```\n", check);
        LayoutOptions options;
        options.widthDip         = 480.0f;
        options.readingDirection = direction;
        PreparedSemanticGeometry positioned;
        positioned.Begin(write.get(), doc, options, drawing.get(), {1u, 1u});
        while (positioned.Pending())
            positioned.Advance({1u, 3u});
        const auto& object = SemanticExtensionAccess::Diagrams(*doc).front();
        const auto bounds  = positioned.ElementBounds(object.element);
        check(bounds.has_value(), "native source object bounds");
        PreparedFlowchart reference;
        reference.Begin(write.get(), drawing.get(), object.graph, options, {1u, 1u});
        PreparedFlowchartTests::Complete(reference, check);
        for (const auto dpi : {96.0f, 120.0f, 144.0f, 168.0f, 192.0f})
        {
            const auto render = [&](bool direct)
            {
                constexpr UINT width = 1024u, height = 700u, stride = width * 4u;
                wil::com_ptr<IWICBitmap> bitmap;
                THROW_IF_FAILED(imaging->CreateBitmap(width, height, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
                wil::com_ptr<ID2D1RenderTarget> target;
                THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(
                    bitmap.get(),
                    D2D1::RenderTargetProperties(
                        D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), dpi, dpi),
                    target.put()));
                target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
                wil::com_ptr<ID2D1SolidColorBrush> text, stroke, fill;
                THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.1f, .1f, .1f), text.put()));
                THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.2f, .4f, .7f), stroke.put()));
                THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(.9f, .95f, 1.f), fill.put()));
                target->BeginDraw();
                target->Clear(D2D1::ColorF(D2D1::ColorF::White));
                if (direct)
                    check(reference.Draw(target.get(), text.get(), stroke.get(), fill.get(), D2D1::Point2F(7.f + bounds->left, 5.f + bounds->top)),
                          "direct native reference raster");
                else
                    positioned.Draw(target.get(), text.get(), stroke.get(), {7.f, 5.f}, 0.f, 600.f, fill.get());
                THROW_IF_FAILED(target->EndDraw());
                std::vector<BYTE> bytes(stride * height);
                THROW_IF_FAILED(bitmap->CopyPixels(nullptr, stride, static_cast<UINT>(bytes.size()), bytes.data()));
                return std::vector<BYTE>(bytes);
            };
            // The direct service already has independent SDK shape/label oracles.
            // This comparison isolates paragraph positioning and proves that the
            // reserved inline object paints neither a glyph nor an extra frame.
            check(render(false) == render(true), "source-backed object pixels exactly match direct native painting at each DPI and text direction");
        }
    }
}

inline constexpr std::wstring_view SelectionSource = L"```mermaid\ngraph TD;A[\"\"]\n```\n";
inline ThemePalette SelectionPalette()
{
    auto palette         = MakeDefaultThemePalette(false);
    palette.highContrast = palette.reducedMotion = true;
    palette.inputFill                            = D2D1::ColorF(1.f, 1.f, 1.f, 1.f);
    palette.selectionFill = palette.selectionInactiveFill = D2D1::ColorF(0.f, .5f, 0.f, 1.f);
    palette.selectionText                                 = D2D1::ColorF(1.f, 1.f, 1.f, 1.f);
    return palette;
}
template <typename Check>
inline void SelectionPixels(RichTextEditor& editor, ControlHost& host, std::span<const uint8_t> pixels, UINT width, UINT height, float scale, Check&& check)
{
    const auto doc = editor.GetAcknowledgedSemanticDocument(host);
    check(doc && ! SemanticExtensionAccess::Diagrams(*doc).empty(), "selected native object remains acknowledged");
    const auto bounds = editor.GetSemanticElementBounds(host, SemanticExtensionAccess::Diagrams(*doc).front().element);
    check(bounds.has_value(), "selected native object retains measured bounds");
    // Empty-label rectangle: 8 DIP graph margin, then a point four DIP inside
    // the first node. Neither glyph ink nor antialiased borders cross it.
    const auto x = static_cast<UINT>((bounds->left + 12.f) * scale), y = static_cast<UINT>((bounds->top + 12.f) * scale);
    check(x < width && y < height && pixels.size() == static_cast<std::size_t>(width) * height * 4u, "native selection pixel is inside its actual capture");
    const auto at = (static_cast<std::size_t>(y) * width + x) * 4u;
    check(pixels[at] == 0u && pixels[at + 1u] >= 127u && pixels[at + 1u] <= 128u && pixels[at + 2u] == 0u && pixels[at + 3u] == 255u,
          "selected native node interiors preserve the opaque high-contrast selection fill instead of covering it with the input surface");
    check(editor.GetText() == SelectionSource && editor.GetSelection() == Selection{0u, SelectionSource.size()} && ! editor.CanUndo(),
          "diagram selection changes no source or history");
}

template <typename Prepare, typename Check> inline void Editor(RichTextEditor& editor, ControlHost& host, Prepare&& prepare, Check&& check)
{
    const std::wstring source = L"```mermaid\n" + LayoutCapacityBody() + L"\n```\n";
    editor.SetMarkdownAnalysisProfile(MarkdownProfile::RichMarkdown);
    editor.SetMarkdownRenderingEnabled(true);
    const auto originalAppearance = editor.GetAppearance();
    auto subtle                   = originalAppearance;
    subtle.markdownPresentation   = MarkdownPresentationStyle::Subtle;
    subtle.bodyFontSizeDip        = 16.0f;
    subtle.lineHeightMultiplier   = 1.65f;
    subtle.maximumTextWidthDip    = 740.0f;
    for (const auto& appearance : {originalAppearance, subtle})
    {
        editor.SetAppearance(appearance);
        for (const auto example : diagramFitSamples)
        {
            editor.SetText(std::wstring(example));
            for (const auto width : {480u, 801u})
            {
                prepare(width);
                const auto publication = editor.GetAcknowledgedSemanticDocument(host);
                check(publication && publication->Diagnostics().empty() && publication->Syntax()->Source() == example && ! editor.CanUndo(),
                      "each positive sample fits in ordinary and centered Compose typography without a diagnostic or source edits");
                const auto diagrams = SemanticExtensionAccess::Diagrams(*publication);
                check(diagrams.size() == 1u, "fitting publishes one native Diagram per positive sample");
                const auto bounds    = editor.GetSemanticElementBounds(host, diagrams.front().element);
                const auto placement = editor.GetSemanticElementBounds(host, diagrams.front().element, false);
                check(bounds && placement && bounds->right - bounds->left > 0.0f && bounds->right <= static_cast<float>(width) + 0.01f &&
                          bounds->bottom > bounds->top && bounds->top >= placement->top && bounds->bottom <= placement->bottom,
                      "the fitted drawing and its visible clip stay inside the editor at the reported widths");
            }
        }
    }
    editor.SetAppearance(originalAppearance);
    editor.SetText(source);
    prepare(480u);
    const auto wide = editor.GetAcknowledgedSemanticDocument(host);
    check(editor.GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic && wide, "retained native diagram geometry is acknowledged in both hosts");
    const auto wideBounds = editor.GetSemanticElementBounds(host, SemanticExtensionAccess::Diagrams(*wide).front().element);
    editor.SetSelection({1u, 2u});
    prepare(50u);
    const auto narrow = editor.GetAcknowledgedSemanticDocument(host);
    check(narrow && narrow->Diagnostics().empty() && SemanticExtensionAccess::Diagrams(*narrow).size() == 1u, "a narrow width preserves the native diagram");
    const auto narrowBounds = editor.GetSemanticElementBounds(host, SemanticExtensionAccess::Diagrams(*narrow).front().element);
    check(wideBounds && narrowBounds && narrowBounds->right <= 50.01f && (wideBounds->right - wideBounds->left) > (narrowBounds->right - narrowBounds->left) &&
              (wideBounds->bottom - wideBounds->top) > (narrowBounds->bottom - narrowBounds->top),
          "width-dependent layout and native hit geometry scale together");

    const auto normalAppearance         = editor.GetAppearance();
    auto oversizedTypography            = normalAppearance;
    oversizedTypography.bodyFontSizeDip = 512.0f;
    editor.SetAppearance(oversizedTypography);
    prepare(50u);
    const auto localFallback = [&]()
    {
        const auto doc = editor.GetAcknowledgedSemanticDocument(host);
        return editor.GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic && doc && doc->Syntax()->Source() == source &&
               SemanticExtensionAccess::Diagrams(*doc).empty() && doc->Diagnostics().size() == 1u &&
               doc->Diagnostics()[0u].kind == SemanticDiagnosticKind::DiagramCapacity && doc->Diagnostics()[0u].element < doc->Elements().size() &&
               doc->Elements()[doc->Diagnostics()[0u].element].role == SemanticRole::Code && doc->Map().Display() == source;
    };
    check(localFallback() && editor.GetText() == source && editor.GetSelection() == Selection{1u, 2u} && ! editor.CanUndo(),
          "view-capacity fallback is local to its exact diagram source and preserves selection and history");
    check(editor.TryGetTextInputCaretRect(host, 1u).has_value(), "local source fallback has usable raw-source caret geometry");
    const auto idle = editor.DebugGetState();
    for (unsigned turn = 0u; turn < 16u; ++turn)
        prepare(50u);
    const auto after = editor.DebugGetState();
    check(after.preparationAdvances == idle.preparationAdvances && after.markdownPreparationAdvances == idle.markdownPreparationAdvances &&
              after.semanticPreparationAdvances == idle.semanticPreparationAdvances,
          "identical rejected native view requests add no idle parse or layout work");
    editor.SetSelection({0u, 0u});
    check(editor.ReplaceSelection(L"unrelated\n\n"), "edit before a rejected native diagram");
    prepare(50u);
    const auto shifted = editor.GetAcknowledgedSemanticDocument(host);
    check(shifted && shifted->Diagnostics().size() == 1u && shifted->Diagnostics()[0].kind == SemanticDiagnosticKind::DiagramCapacity &&
              SemanticExtensionAccess::Diagrams(*shifted).empty() && editor.GetText() == L"unrelated\n\n" + source,
          "unchanged rejected diagram remains a local fallback after an unrelated edit shifts its source range");
    check(editor.Undo(), "unrelated edit can be undone");
    prepare(50u);
    check(localFallback(), "fallback survives undo of an unrelated edit");
    const auto raw = source.find(L'A');
    auto erased    = source;
    erased.erase(raw, 1u);
    for (const auto command : {0u, 1u, 2u})
    {
        editor.SetSelection(command == 0u ? Selection{raw, raw} : command == 1u ? Selection{raw + 1u, raw + 1u} : Selection{raw, raw + 1u});
        check(editor.OnKeyDown(host, command == 1u ? VK_BACK : VK_DELETE, 0u) && editor.GetText() == erased,
              "source fallback Delete/Backspace/selection deletion removes only the visible raw source instead of the complete native object");
        check(editor.Undo() && editor.GetText() == source, "fallback deletion is one reversible exact-source edit");
        prepare(50u);
        check(localFallback(), "undo retries exact-view capacity without losing local source fallback");
    }
    editor.SetAppearance(normalAppearance);
    prepare(480u);
    check(editor.GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic && editor.GetText() == source,
          "admitted typography recovers a valid graph without editing its syntax");
    const auto first = source.find(L'A');
    editor.SetSelection({first, first + 1u});
    check(editor.ReplaceSelection(L"Node") && editor.Undo() && editor.GetText() == source && editor.Redo(),
          "diagram source edits use the same Unicode transaction and undo/redo history");
    prepare(480u);
    editor.SetViewMode(ViewMode::Source);
    prepare(480u);
    check(editor.GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Disabled, "explicit source view retains its normal presentation status");
    editor.SetViewMode(ViewMode::Rich);
    prepare(480u);
    check(editor.GetMarkdownRenderingStatus() == MarkdownRenderingStatus::Semantic, "returning to rich view prepares the edited graph");
    editor.SetAppearance(oversizedTypography);
    editor.SetText(source + L"\n" + source);
    prepare(50u);
    const auto batch = editor.GetAcknowledgedSemanticDocument(host);
    check(batch && batch->Diagnostics().size() == 2u && SemanticExtensionAccess::Diagrams(*batch).empty(),
          "all oversized diagrams retain local capacity diagnostics");
    const auto combined = editor.GetText();
    check(combined == source + L"\n" + source, "batched fallback preserves the exact document");
    for (const auto& issue : batch->Diagnostics())
    {
        check(issue.kind == SemanticDiagnosticKind::DiagramCapacity && issue.element < batch->Elements().size(),
              "each refusal has a current source-backed owner");
        const auto& owner = batch->Elements()[issue.element];
        std::wstring buffer;
        const auto display = batch->Map().DisplayText(owner.display, buffer);
        check(owner.role == SemanticRole::Code && owner.source == issue.source &&
                  std::wstring_view(combined).substr(owner.source.first, owner.source.last - owner.source.first).starts_with(source) &&
                  display.starts_with(source),
              "each oversized diagram retains its complete literal fence");
    }
    const auto settledBatch = editor.DebugGetState().semanticPreparationAdvances;
    prepare(50u);
    check(editor.DebugGetState().semanticPreparationAdvances == settledBatch, "the settled batch has no repeated fallback preparation");
}
} // namespace SemanticDiagramTests
