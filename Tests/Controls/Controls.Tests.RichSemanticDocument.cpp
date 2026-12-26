#include "Controls.Tests.RichSemanticDocument.h"
#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls.Tests.MarkdownCorpus.h"
#include "Controls.Tests.RichSemanticSeams.h"
#include "Controls/DxUi.Internal.h"
#include "Controls/DxUi.NativeFlowchart.h"
#include "Controls/DxUi.PreparedMath.h"
#include "Controls/DxUi.RichEditorLayout.h"
#include "Controls/DxUi.TextElements.h"
#include "Support.Tests.FatalChildren.h"
#include "Support.Tests.Footnotes.h"
#include "Support.Tests.MathCorpus.h"
#include "Support.Tests.RichSemanticDocument.h"
#include "Support.Tests.RichTextExport.h"
#include "Support.Tests.SemanticDiagrams.h"
#include "Support.Tests.SemanticProjection.h"
#include "Support.Tests.SemanticSourceBlock.h"
#include <DxUi/RichMath.h>
#include <functional>
#include <iterator>
#include <set>
#include <tuple>
#include <type_traits>
#include <wil/resource.h>

namespace
{
void TestSemanticDisplayRangesMatchPublicSpans()
{
    using namespace DxUi::RichText;
    std::wstring source = L"\n\n**Lead** &amp; body [^note].\n\n[^note]: Footnote word.\n\n";
    for (unsigned paragraph = 0u; paragraph < 300u; ++paragraph)
        source += L"Plain *emphasis* and `inline code`.\n\n";
    source += L"Last &lt;entry&gt;.\n";
    const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    const auto& map     = document->Map();
    const auto footnote = source.find(L"Footnote");
    const auto footer   = map.DisplayRanges({footnote, footnote + 8u});
    std::wstring displayBuffer;
    Require(footer.size() == 1u && map.DisplayText(footer.front(), displayBuffer) == L"Footnote", "a relocated footnote still maps to its painted text");

    const auto reference = [&](MarkdownRange requested)
    {
        std::vector<MarkdownRange> result;
        for (const auto& span : map.Spans())
        {
            const auto start = std::max(requested.first, span.source.first), end = std::min(requested.last, span.source.last);
            if (span.kind == DisplaySpanKind::Generated || end <= start)
                continue;
            const MarkdownRange visible = span.kind == DisplaySpanKind::Source
                                              ? MarkdownRange{span.display.first + start - span.source.first, span.display.first + end - span.source.first}
                                              : span.display;
            if (! result.empty() && visible.first == result.back().last)
                result.back().last = visible.last;
            else
                result.push_back(visible);
        }
        return result;
    };
    const auto middle = source.size() / 2u, lastEntity = source.find(L"&lt;");
    for (const auto range : {MarkdownRange{0u, 3u},
                             MarkdownRange{4u, 19u},
                             MarkdownRange{footnote - 4u, footnote + 12u},
                             MarkdownRange{middle - 19u, middle + 23u},
                             MarkdownRange{lastEntity + 1u, lastEntity + 2u},
                             MarkdownRange{0u, source.size()},
                             MarkdownRange{source.size(), source.size()}})
        Require(map.DisplayRanges(range) == reference(range), "indexed range mapping matches the public span scan for partial and cross-block ranges");
}

std::wstring MathLeafText(const DxUi::RichText::MathNode& root)
{
    std::wstring text;
    const auto append = [&](auto&& self, const DxUi::RichText::MathNode& node) -> void
    {
        if (node.kind == DxUi::RichText::MathKind::Text)
            text += node.text;
        for (const auto& child : node.children)
            self(self, child);
    };
    append(append, root);
    return text;
}
void TestRichTextInertExportAndClipboard()
{
    RichTextExportTests::Core(Require);
}
void TestRichMathTextWhitespaceAndPreparation()
{
    using namespace DxUi::RichText;
    const auto expression = std::make_shared<const MathExpression>(ParseMath(L"\\text{speed\r\n in\t {m/s}}"));
    Require(static_cast<bool>(*expression), "text-mode whitespace remains accepted mathematical source");
    Require(expression->root.children.size() == 1u && MathLeafText(expression->root) == L"speed in m/s",
            "TeX text groups collapse source whitespace and omit grouping braces before shaping");
    Detail::PreparedMath paint(PreparedFlowchartTests::WriteFactory().get(), expression, 24.f);
    unsigned turns{};
    while (! paint.Advance())
        Require(++turns < 16u, "multiline text-mode source prepares bounded single-line glyphs");
    Require(paint.Size().width > 1.f && paint.Size().height > 1.f, "text-mode whitespace cannot discard surrounding semantic geometry");
    Require(! ParseMath(std::wstring{L'x', wchar_t(1), L'y'}), "unsupported control characters reject before native shaping");
}
void TestRichMathRejectedObjectOwnsItsDiagnostic()
{
    using namespace DxUi::RichText;
    const auto document =
        RichSemanticDocumentTests::Build(L"[before $\\unknown{x}$ after](https://example.test \"original title\")", MarkdownProfile::RichMarkdown);
    RichSemanticDocumentTests::CheckGraph(*document);
    const auto link = std::ranges::find(document->Elements(), SemanticRole::Link, &SemanticElement::role);
    const auto math = std::ranges::find(document->Elements(), SemanticRole::Math, &SemanticElement::role);
    Require(link != document->Elements().end() && link->title == L"original title", "a rejected equation never overwrites its enclosing link metadata");
    Require(math != document->Elements().end() && document->Diagnostics().size() == 1u &&
                document->Diagnostics()[0u].element == static_cast<std::size_t>(math - document->Elements().begin()) &&
                document->Diagnostics()[0u].source == math->source && math->parent == static_cast<std::size_t>(link - document->Elements().begin()),
            "literal math retains its own accessible source owner and exact diagnostic range");
    Require(document->Map().Display() == L"before $\\unknown{x}$ after\n", "rejection affects only the equation and leaves surrounding semantics intact");
}
void TestRichMathLimitModifiersAndSymbolIdentity()
{
    using namespace DxUi::RichText;
    for (const auto source : {L"\\sum\\limits_{i=1}^{n}", L"\\int\\nolimits_0^1"})
    {
        const auto expression = ParseMath(source);
        Require(expression && expression.root.children.size() == 1u && expression.root.children[0u].kind == MathKind::Scripts &&
                    expression.root.children[0u].children[0u].kind == MathKind::Text && ! expression.root.children[0u].children[0u].text.empty(),
                "limits modifiers attach scripts to the operator rather than a synthetic space");
    }
    for (const auto source : {L"\\limits x", L"x\\nolimits_2", L"\\sum\\limits\\nolimits_2"})
        Require(! ParseMath(source), "limit modifiers without one eligible operator reject instead of changing another atom");
    const auto symbols = ParseMath(L"\\epsilon\\varepsilon\\phi\\varphi\\cdot");
    Require(symbols && MathLeafText(symbols.root) == L"\u03f5\u03b5\u03d5\u03c6\u22c5",
            "TeX variant Greek letters and centered dot preserve their distinct identities");
}
void TestRichMathExplicitDelimiterRecognition()
{
    using namespace DxUi::RichText;
    for (const auto source : {L"a \\( x \\)2 b", L"a \\(x \\) b", L"a \\( x\\) b"})
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        Require(std::ranges::count(document->Elements(), SemanticRole::Math, &SemanticElement::role) == 1u,
                "explicit slash delimiters permit edge whitespace and a following digit without dollar currency heuristics");
    }
    for (const auto source : {L"$ x$", L"$x $", L"$x$2", L"`\\(x\\)`", L"<span title='\\(x\\)'>literal</span>"})
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        Require(std::ranges::count(document->Elements(), SemanticRole::Math, &SemanticElement::role) == 0u,
                "dollar whitespace/currency rules and code/HTML token boundaries retain literal source");
    }
}
void TestRichMathAlignedCasesAndMatrixGeometry()
{
    using namespace DxUi::RichText;
    const auto factory = PreparedFlowchartTests::WriteFactory();
    for (const std::wstring environment : {L"aligned", L"cases", L"matrix"})
    {
        const auto source     = L"\\begin{" + environment + L"}x&=1\\\\xxxx&=1234\\end{" + environment + L"}";
        const auto expression = std::make_shared<const MathExpression>(ParseMath(source));
        Require(static_cast<bool>(*expression), "alignment fixture parses");
        Detail::PreparedMath paint(factory.get(), expression, 24.f);
        unsigned turns{};
        while (! paint.Advance())
            Require(++turns <= 16, "one bounded preparation event per text leaf");
        const auto& glyphs = paint.GlyphLayouts();
        const auto first   = [&](std::wstring_view text) { return std::ranges::find_if(glyphs, [&](const auto& glyph) { return glyph.node->text == text; }); };
        const auto x = first(L"x"), longX = first(L"xxxx");
        const auto equalities = std::ranges::subrange(std::ranges::find_if(glyphs, [](const auto& glyph) { return glyph.node->text == L"="; }), glyphs.end());
        const auto firstEquality = std::ranges::find_if(equalities.begin(), equalities.end(), [](const auto& glyph) { return glyph.node->text == L"="; });
        const auto secondEquality =
            firstEquality == equalities.end()
                ? glyphs.end()
                : std::ranges::find_if(std::next(firstEquality), glyphs.end(), [](const auto& glyph) { return glyph.node->text == L"="; });
        Require(glyphs.size() >= 6u && x != glyphs.end() && longX != glyphs.end() && firstEquality != glyphs.end() && secondEquality != glyphs.end() &&
                    x->origin.y < longX->origin.y && firstEquality->origin.y < secondEquality->origin.y,
                "two measured rows retain independently shaped operands, operators and numbers");
        if (environment == L"aligned")
        {
            Require(std::abs(firstEquality->origin.x - secondEquality->origin.x) < .01f, "aligned equality columns share the same left edge");
            Require(std::abs(x->origin.x + x->extent.width - longX->origin.x - longX->extent.width) < .01f, "aligned left operands share their right edge");
        }
        else if (environment == L"cases")
            Require(std::abs(x->origin.x - longX->origin.x) < .01f && std::abs(firstEquality->origin.x - secondEquality->origin.x) < .01f,
                    "cases align both expression and condition columns to the left");
        else
            Require(std::abs(x->origin.x + x->extent.width / 2 - longX->origin.x - longX->extent.width / 2) < .01f,
                    "ordinary matrices retain centered columns");
    }
    Require(! ParseMath(L"\\begin{gathered}a&b\\end{gathered}"), "gathered rows reject multiple columns");
    const auto rejectArray = [](std::wstring_view source, MathIssue expected)
    {
        const auto rejected = ParseMath(source);
        Require(! rejected && rejected.issue == expected && rejected.root.children.empty() && ! rejected.diagnostic.empty(),
                "a malformed array following valid atoms reports its precise failure without exposing a partial row");
    };
    rejectArray(LR"(x+\begin{array}{|l||r|}1&2\\3&4\end{array})", MathIssue::UnsupportedCommand);
    rejectArray(LR"(x+\begin{darray}{c}1\\2&3\end{darray})", MathIssue::Capacity);
    rejectArray(LR"(x+\begin{array}{c}1\\2\end{matrix})", MathIssue::MismatchedEnvironment);
    rejectArray(LR"(x+\begin{array}{c}1\\[-1pt]2\end{array})", MathIssue::UnsupportedCommand);
}
void TestRichMathPreparedStyleSpacingScriptsAndLimits()
{
    using namespace DxUi::RichText;
    const auto factory = PreparedFlowchartTests::WriteFactory();
    const auto prepare = [&](std::wstring_view source, bool display = false)
    {
        auto expression = std::make_shared<const MathExpression>(ParseMath(source));
        Require(static_cast<bool>(*expression), "math geometry fixture parses before preparation");
        auto paint = std::make_unique<Detail::PreparedMath>(factory.get(), std::move(expression), 24.f, display);
        unsigned turns{};
        while (! paint->Advance())
            Require(++turns <= 512u, "math geometry preparation advances one bounded text leaf at a time");
        const auto size     = paint->Size();
        const auto baseline = paint->Baseline();
        Require(paint->Advance() && paint->Size().width == size.width && paint->Size().height == size.height && paint->Baseline() == baseline,
                "completed preparation is idempotent");
        return paint;
    };
    for (const bool display : {false, true})
    {
        const auto grid   = prepare(display ? LR"(\begin{darray}{|l|r|}1&2\\[2pt]3&4\end{darray})" : LR"(\begin{array}{|l|r|}1&2\\3&4\end{array})", display);
        const auto& cells = grid->GlyphLayouts();
        const auto& rules = grid->StrokeLayouts();
        Require(cells.size() == 4u && rules.size() == 3u, "ruled grid retains four digits and all three vertical rules");
        for (std::size_t cell = 0u; cell < cells.size(); ++cell)
        {
            const auto& digit = cells[cell];
            const auto col    = cell % 2u;
            const auto before = digit.origin.x - rules[col].first.x;
            const auto after  = rules[col + 1u].first.x - digit.origin.x - digit.extent.width;
            Require(before >= 7.79f && after >= 7.79f, "each digit clears both adjoining rules by half the 0.65 em gap at 24 DIPs");
        }
        const auto mixedGrid = prepare(LR"(\frac{1}{2}+\begin{array}{|c|}3\\4\end{array})", display);
        const auto& strokes  = mixedGrid->StrokeLayouts();
        Require(strokes.size() == 3u && strokes[0u].first.y == strokes[0u].last.y &&
                    std::abs(strokes[0u].first.y - (strokes[1u].first.y + strokes[1u].last.y) * .5f) < .02f,
                "the fraction bar bisects the neighboring array at the same font axis in both math styles");
    }
    const auto unruled = prepare(LR"(\begin{array}{c}7\end{array})");
    for (const bool leftRule : {true, false})
    {
        const auto ruled   = prepare(leftRule ? LR"(\begin{array}{:c}7\end{array})" : LR"(\begin{array}{c:}7\end{array})");
        const auto& dashes = ruled->StrokeLayouts();
        Require(dashes.size() > 1u && ruled->GlyphLayouts().size() == 1u, "one dashed edge leaves the single cell intact");
        const auto& digit = ruled->GlyphLayouts().front();
        const auto gap    = leftRule ? digit.origin.x - dashes.front().first.x : dashes.front().first.x - digit.origin.x - digit.extent.width;
        Require(gap >= 7.79f && std::abs(ruled->Size().width - unruled->Size().width - dashes.front().thickness * .5f - 7.8f) < .02f,
                "a single dashed edge reserves half a column gap plus the half stroke and leaves the opposite edge open");
    }
    const auto styles       = prepare(L"x+12+\\sin(x)");
    const auto& styleGlyphs = styles->GlyphLayouts();
    const auto findText     = [](const auto& glyphs, std::wstring_view text)
    { return std::ranges::find_if(glyphs, [&](const auto& glyph) { return glyph.node->text == text; }); };
    const auto variable = findText(styleGlyphs, L"x"), digits = findText(styleGlyphs, L"12"), function = findText(styleGlyphs, L"sin");
    Require(variable != styleGlyphs.end() && variable->italic && digits != styleGlyphs.end() && ! digits->italic && function != styleGlyphs.end() &&
                ! function->italic,
            "variables use math italics while numeric runs and named operators stay upright");
    const auto upright = prepare(L"\\mathrm{x}");
    Require(upright->GlyphLayouts().size() == 1u && ! upright->GlyphLayouts()[0u].italic, "upright style overrides the ordinary-variable italic metadata");
    const auto boldText   = prepare(L"\\textbf{bold text}");
    const auto italicText = prepare(L"\\textit{italic text}");
    Require(boldText->GlyphLayouts().size() == 1u && boldText->GlyphLayouts()[0u].node->text == L"bold text" && boldText->GlyphLayouts()[0u].bold &&
                ! boldText->GlyphLayouts()[0u].italic && italicText->GlyphLayouts().size() == 1u &&
                italicText->GlyphLayouts()[0u].node->text == L"italic text" && ! italicText->GlyphLayouts()[0u].bold && italicText->GlyphLayouts()[0u].italic,
            "text style commands retain their text and select the requested native font style");
    Require(! ParseMath(L"\\textbf{unclosed"), "malformed styled text rejects the entire formula");
    for (const auto& [source, left, right] : {std::tuple{L"\\left\\uparrow x\\right\\downarrow", L'↑', L'↓'},
                                              std::tuple{L"\\left\\updownarrow x\\right\\Updownarrow", L'↕', L'⇕'},
                                              std::tuple{L"\\left\\Uparrow x\\right\\Downarrow", L'⇑', L'⇓'}})
    {
        const auto expression = ParseMath(source);
        Require(expression && expression.root.children.size() == 1u && expression.root.children[0u].kind == MathKind::Delimited &&
                    expression.root.children[0u].text == std::wstring{left, right},
                "vertical arrow delimiters retain exact independent symbols");
        const auto arrows = prepare(source);
        Require(arrows->Size().width > 0.f && arrows->Size().height > 0.f, "vertical arrow fences have measured native geometry");
    }
    const auto sizedArrow = prepare(L"\\Big\\updownarrow");
    Require(sizedArrow->Size().height > 0.f, "explicitly sized vertical arrow delimiters prepare");
#if DXUI_ENABLE_DIAGNOSTICS
    {
        const auto previousTable = Detail::testRichMathTableOverride;
        const auto restoreTable  = wil::scope_exit([previousTable]() noexcept { Detail::testRichMathTableOverride = previousTable; });
        const std::array<std::uint8_t, 1u> missingTable{0u};
        Detail::testRichMathTableOverride = missingTable;
        for (const auto& [source, shafts, up, down] : {std::tuple{L"\\Big\\uparrow", 1u, true, false},
                                                       std::tuple{L"\\Big\\downarrow", 1u, false, true},
                                                       std::tuple{L"\\Big\\updownarrow", 1u, true, true},
                                                       std::tuple{L"\\Big\\Uparrow", 2u, true, false},
                                                       std::tuple{L"\\Big\\Downarrow", 2u, false, true},
                                                       std::tuple{L"\\Big\\Updownarrow", 2u, true, true}})
        {
            const auto fallback = prepare(source);
            const auto& lines   = fallback->StrokeLayouts();
            Require(fallback->VariantLayouts().empty() && lines.size() == shafts + (up ? 2u : 0u) + (down ? 2u : 0u),
                    "missing MATH table draws the correct number of arrow shafts and heads");
            for (std::size_t index = 0u; index < shafts; ++index)
                Require(lines[index].first.x == lines[index].last.x && lines[index].first.y < lines[index].last.y, "arrow fallback has vertical shafts");
            if (up)
                Require(lines[shafts].first.y > lines[shafts].last.y && lines[shafts + 1u].first.y < lines[shafts + 1u].last.y &&
                            lines[shafts].last.x == lines[shafts + 1u].first.x && lines[shafts].last.y == lines[shafts + 1u].first.y,
                        "upper arrow head joins at its upper tip");
            if (down)
            {
                const auto first = shafts + (up ? 2u : 0u);
                Require(lines[first].first.y < lines[first].last.y && lines[first + 1u].first.y > lines[first + 1u].last.y &&
                            lines[first].last.x == lines[first + 1u].first.x && lines[first].last.y == lines[first + 1u].first.y,
                        "lower arrow head joins at its lower tip");
            }
        }
    }
#endif

    for (const auto& [source, annotation, above] :
         {std::tuple{L"\\overset{a}{=}", L"a", true}, std::tuple{L"\\underset{b}{=}", L"b", false}, std::tuple{L"\\stackrel{c}{=}", L"c", true}})
    {
        const auto arranged = prepare(source);
        const auto& glyphs  = arranged->GlyphLayouts();
        const auto label = findText(glyphs, annotation), base = findText(glyphs, L"=");
        Require(label != glyphs.end() && base != glyphs.end(), "stacked notation shapes its base and annotation");
        const auto labelBaseline = label->origin.y + label->extent.above;
        const auto baseBaseline  = base->origin.y + base->extent.above;
        Require(above ? labelBaseline < baseBaseline : labelBaseline > baseBaseline,
                "over and under annotations are placed on the requested side of their base");
    }
    const auto binary = prepare(L"x+y"), ordinaryPlus = prepare(L"x\\mathord{+}y"), unary = prepare(L"+x");
    const auto& binaryGlyphs   = binary->GlyphLayouts();
    const auto& ordinaryGlyphs = ordinaryPlus->GlyphLayouts();
    const auto& unaryGlyphs    = unary->GlyphLayouts();
    const auto binaryPlus = findText(binaryGlyphs, L"+"), ordinaryPlusGlyph = findText(ordinaryGlyphs, L"+");
    const auto binaryFollowing = findText(binaryGlyphs, L"y"), ordinaryFollowing = findText(ordinaryGlyphs, L"y");
    Require(binaryPlus != binaryGlyphs.end() && ordinaryPlusGlyph != ordinaryGlyphs.end() && binaryFollowing != binaryGlyphs.end() &&
                ordinaryFollowing != ordinaryGlyphs.end() && unaryGlyphs.size() == 2u &&
                binaryFollowing->origin.x - (binaryPlus->origin.x + binaryPlus->extent.width) >
                    ordinaryFollowing->origin.x - (ordinaryPlusGlyph->origin.x + ordinaryPlusGlyph->extent.width) + 1.f,
            "the same plus glyph receives binary spacing in x+y and ordinary spacing in x\\mathord{+}y");
    Require(unaryGlyphs[1u].origin.x - (unaryGlyphs[0u].origin.x + unaryGlyphs[0u].extent.width) < 1.f,
            "a leading binary atom normalizes to ordinary and does not retain binary spacing");
    const auto negativeKern = prepare(L"\\!x"), plainVariable = prepare(L"x"), negativeBetween = prepare(L"x\\!y");
    const auto& kernGlyphs    = negativeKern->GlyphLayouts();
    const auto& betweenGlyphs = negativeBetween->GlyphLayouts();
    Require(kernGlyphs.size() == 1u && kernGlyphs[0u].origin.x >= 0.f &&
                kernGlyphs[0u].origin.x + kernGlyphs[0u].extent.width <= negativeKern->Size().width + .01f &&
                negativeKern->Size().width >= plainVariable->Size().width && betweenGlyphs.size() == 2u && betweenGlyphs[0u].origin.x >= 0.f &&
                betweenGlyphs[1u].origin.x >= betweenGlyphs[0u].origin.x + betweenGlyphs[0u].extent.width - 8.f &&
                betweenGlyphs[1u].origin.x + betweenGlyphs[1u].extent.width <= negativeBetween->Size().width + .01f,
            "negative thin space preserves tightening while leading ink and the final glyph remain within reserved formula geometry");

    const auto scripts = prepare(L"x_i^2"), obliqueScripts = prepare(L"f_i^2");
    const auto& scriptGlyphs = scripts->GlyphLayouts();
    Require(scriptGlyphs.size() == 3u, "script fixture shapes the base, subscript and superscript independently");
    DWRITE_TEXT_METRICS baseMetrics{};
    Require(SUCCEEDED(scriptGlyphs[0u].layout->GetMetrics(&baseMetrics)), "italic base layout exposes its shaped advance");
    Require(scriptGlyphs[1u].font < scriptGlyphs[0u].font && scriptGlyphs[2u].font < scriptGlyphs[0u].font,
            "subscripts and superscripts use reduced math styles");
    Require(scriptGlyphs[1u].origin.y + scriptGlyphs[1u].extent.above > scriptGlyphs[0u].origin.y + scriptGlyphs[0u].extent.above &&
                scriptGlyphs[2u].origin.y + scriptGlyphs[2u].extent.above < scriptGlyphs[0u].origin.y + scriptGlyphs[0u].extent.above,
            "script baselines clear the base baseline vertically");
    Require(std::abs(scriptGlyphs[2u].origin.x - scriptGlyphs[2u].leftOverhang - scriptGlyphs[0u].origin.x - baseMetrics.widthIncludingTrailingWhitespace -
                     scriptGlyphs[0u].italicCorrection) < .05f,
            "superscript advance includes the shaped base italic correction");
    Require(std::abs(scriptGlyphs[1u].origin.x - scriptGlyphs[1u].leftOverhang - (scriptGlyphs[0u].origin.x + baseMetrics.widthIncludingTrailingWhitespace)) <
                .05f,
            "subscript advance excludes the superscript italic correction");
    const auto mixedBase   = prepare(L"{\\mathit{x}\\mathrm{+}}^2");
    const auto mixedPlus   = findText(mixedBase->GlyphLayouts(), L"+");
    const auto mixedScript = findText(mixedBase->GlyphLayouts(), L"2");
    Require(mixedPlus != mixedBase->GlyphLayouts().end() && mixedScript != mixedBase->GlyphLayouts().end() &&
                mixedScript->origin.x >= mixedPlus->origin.x + mixedPlus->extent.width - .01f &&
                std::abs(mixedScript->origin.x - mixedPlus->origin.x - mixedPlus->extent.width - mixedPlus->italicCorrection) < .05f,
            "a grouped script anchor uses the final drawable operator instead of an earlier italic variable");
    const auto scalableFence = prepare(L"\\left(\\frac{1}{\\frac{x}{y}}\\right)");
    const auto fenceSize     = scalableFence->Size();
    for (const auto& variant : scalableFence->VariantLayouts())
        Require(variant.left >= -.01f && variant.top >= -.01f && variant.left + variant.width <= fenceSize.width + .01f &&
                    variant.top + variant.height <= fenceSize.height + .01f && variant.glyph != 0u,
                "font-selected scalable delimiter ink remains inside prepared bounds");
    Require(scalableFence->VariantLayouts().size() * 3u + scalableFence->StrokeLayouts().size() >= 8u,
            "scalable parentheses use font variants when available or deterministic vector fallback");
    const auto isolatedFence = prepare(L"\\Big(");
#if DXUI_ENABLE_DIAGNOSTICS
    if (! isolatedFence->VariantLayouts().empty())
    {
        std::array<std::uint8_t, 232u> fixture{};
        const auto setValue = [&](std::size_t offset, std::uint16_t value)
        {
            fixture[offset]      = static_cast<std::uint8_t>(value >> 8u);
            fixture[offset + 1u] = static_cast<std::uint8_t>(value & 0xffu);
        };
        setValue(0u, 1u);
        setValue(4u, 10u); // version and MathConstants parent
        setValue(22u, 512u);
        setValue(24u, 190u); // axis height shares the two known Device corrections
        setValue(46u, 3200u);
        setValue(48u, 190u); // superscript shift and relative Device table
        setValue(200u, 24u);
        setValue(202u, 48u);
        setValue(204u, 3u); // 8-bit deltas over ppem 24..48
        setValue(206u, 0x0100u);
        setValue(230u, 0xff00u); // +1 pixel at 24, -1 pixel at 48
        const auto priorTable   = DxUi::RichText::Detail::testRichMathTableOverride;
        const auto restoreTable = wil::scope_exit([priorTable]() noexcept { DxUi::RichText::Detail::testRichMathTableOverride = priorTable; });
        DxUi::RichText::Detail::testRichMathTableOverride = fixture;
        const auto value                                  = std::make_shared<const MathExpression>(ParseMath(L"\\mathrm{x}^2"));
        const auto beforeReads                            = DxUi::RichText::Detail::testRichMathConstantReads;
        DxUi::RichText::Detail::PreparedMath lowDpi(factory.get(), value, 24.f, false, nullptr, 96.f);
        while (! lowDpi.Advance())
        {
        }
        DxUi::RichText::Detail::PreparedMath highDpi(factory.get(), value, 24.f, false, &lowDpi, 192.f);
        while (! highDpi.Advance())
        {
        }
        const auto& lowGlyphs  = lowDpi.GlyphLayouts();
        const auto& highGlyphs = highDpi.GlyphLayouts();
        Require(lowGlyphs.size() == 2u && highGlyphs.size() == 2u, "device-corrected script fixture retains both source glyphs");
        const auto lowShift  = lowGlyphs[1u].origin.y - lowGlyphs[0u].origin.y;
        const auto highShift = highGlyphs[1u].origin.y - highGlyphs[0u].origin.y;
        Require(std::abs(highShift - lowShift - 1.5f) < .02f, "actual script placement converts independent ppem device deltas at 96 and 192 DPI");
        const auto nestedExpression = std::make_shared<const MathExpression>(ParseMath(L"\\mathrm{x}^{\\mathrm{y}^2}"));
        DxUi::RichText::Detail::PreparedMath nestedLow(factory.get(), nestedExpression, 24.f, false, &lowDpi, 96.f);
        DxUi::RichText::Detail::PreparedMath nestedHigh(factory.get(), nestedExpression, 24.f, false, &lowDpi, 192.f);
        while (! nestedLow.Advance())
        {
        }
        while (! nestedHigh.Advance())
        {
        }
        const auto& nestedLowGlyphs  = nestedLow.GlyphLayouts();
        const auto& nestedHighGlyphs = nestedHigh.GlyphLayouts();
        Require(nestedLowGlyphs.size() == 3u && nestedHighGlyphs.size() == 3u, "nested device fixture retains all three glyphs");
        const auto nestedDelta =
            (nestedHighGlyphs[2u].origin.y - nestedHighGlyphs[1u].origin.y) - (nestedLowGlyphs[2u].origin.y - nestedLowGlyphs[1u].origin.y);
        Require(std::abs(nestedDelta) < .02f, "nested scripts use their own ppem instead of scaling the root's unrelated device delta");
        Require(DxUi::RichText::Detail::testRichMathConstantReads == beforeReads + 1u, "DPI-specific math values reuse one owned font-table snapshot");
        const auto axisExpression = std::make_shared<const MathExpression>(ParseMath(LR"(\begin{array}{|c|}1\\2\end{array})"));
        const auto gridAxis       = [&](float dpi)
        {
            Detail::PreparedMath grid(factory.get(), axisExpression, 24.f, false, &lowDpi, dpi);
            unsigned turns{};
            while (! grid.Advance())
                Require(++turns <= 2u, "inline grid settles after both digits");
            const auto& rules = grid.StrokeLayouts();
            Require(rules.size() == 2u, "inline grid exposes both side rules");
            return grid.Baseline() - (rules[0u].first.y + rules[0u].last.y) * .5f;
        };
        Require(std::abs(gridAxis(96.f) - gridAxis(192.f) - 1.5f) < .02f,
                "inline grid center tracks the font axis by +1 DIP at 96 DPI and -0.5 DIP at 192 DPI");
    }
#endif
    if (! isolatedFence->VariantLayouts().empty())
    {
#if DXUI_ENABLE_DIAGNOSTICS
        const auto previousGlyphFailure = DxUi::RichText::Detail::testRichMathGlyphMetricsFailure;
        const auto restoreGlyphFailure =
            wil::scope_exit([previousGlyphFailure]() noexcept { DxUi::RichText::Detail::testRichMathGlyphMetricsFailure = previousGlyphFailure; });
        auto expression = std::make_shared<const MathExpression>(ParseMath(L"\\Big("));
        DxUi::RichText::Detail::PreparedMath failedMetrics(factory.get(), expression, 24.f);
        DxUi::RichText::Detail::testRichMathGlyphMetricsFailure = E_OUTOFMEMORY;
        auto metricsResult                                      = failedMetrics.TryAdvance();
        while (metricsResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Pending)
            metricsResult = failedMetrics.TryAdvance();
        Require(metricsResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Failed && failedMetrics.Result() == E_OUTOFMEMORY &&
                    DxUi::RichText::Detail::testRichMathGlyphMetricsFailure == S_OK,
                "font glyph metrics preserve transient allocation HRESULT instead of publishing fallback geometry");
        DxUi::RichText::Detail::PreparedMath recoveredMetrics(factory.get(), expression, 24.f);
        while (! recoveredMetrics.Advance())
        {
        }
        Require(! recoveredMetrics.VariantLayouts().empty(), "fresh formula preparation retries the same font glyph after a transient failure");
        DxUi::RichText::Detail::PreparedMath unsupportedMetrics(factory.get(), expression, 24.f);
        DxUi::RichText::Detail::testRichMathGlyphMetricsFailure = DWRITE_E_UNSUPPORTEDOPERATION;
        while (! unsupportedMetrics.Advance())
        {
        }
        Require(unsupportedMetrics.VariantLayouts().empty() && ! unsupportedMetrics.StrokeLayouts().empty(),
                "the explicitly unsupported font operation retains the bounded vector fallback");
        const auto previousIndexFailure = DxUi::RichText::Detail::testRichMathGlyphIndexFailure;
        const auto restoreIndexFailure =
            wil::scope_exit([previousIndexFailure]() noexcept { DxUi::RichText::Detail::testRichMathGlyphIndexFailure = previousIndexFailure; });
        for (const auto source : {L"x", L"\\Big("})
        {
            auto indexExpression = std::make_shared<const MathExpression>(ParseMath(source));
            DxUi::RichText::Detail::PreparedMath failedIndex(factory.get(), indexExpression, 24.f);
            DxUi::RichText::Detail::testRichMathGlyphIndexFailure = E_OUTOFMEMORY;
            auto indexResult                                      = failedIndex.TryAdvance();
            while (indexResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Pending)
                indexResult = failedIndex.TryAdvance();
            Require(indexResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Failed && failedIndex.Result() == E_OUTOFMEMORY &&
                        DxUi::RichText::Detail::testRichMathGlyphIndexFailure == S_OK,
                    "italic correction and delimiter glyph-index failures preserve the transient HRESULT");
        }
#endif
        Require(isolatedFence->StrokeLayouts().empty(), "the isolated font delimiter has no vector fallback strokes");
        const auto imaging = CreateWicFactoryForTest();
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(128u, 128u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        const auto drawing = PreparedFlowchartTests::DrawingFactory();
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties =
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), brush.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        isolatedFence->Draw(target.get(), brush.get(), D2D1::Point2F(8.f, 8.f), 1.f);
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(128u * 128u * 4u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 128u * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
        bool visible{};
        for (std::size_t offset = 3u; offset < pixels.size(); offset += 4u)
            visible = visible || pixels[offset] != 0u;
        Require(visible, "a selected OpenType delimiter variant paints visible pixels to an offscreen target");
    }
    else
        Require(! isolatedFence->StrokeLayouts().empty(), "a font without an adequate variant retains the vector fallback");
    const auto horizontalAccent = prepare(L"\\vec{abcdefghijk}");
#if DXUI_ENABLE_DIAGNOSTICS
    const auto uprightAccent = prepare(L"\\vec{\\mathrm{abcdefghijk}}");
    if (! uprightAccent->VariantLayouts().empty())
    {
        const auto oldMetricFailure      = DxUi::RichText::Detail::testRichMathGlyphMetricsFailure;
        const auto oldIndexFailure       = DxUi::RichText::Detail::testRichMathGlyphIndexFailure;
        const auto restoreAccentFailures = wil::scope_exit([oldMetricFailure, oldIndexFailure]() noexcept
        {
            DxUi::RichText::Detail::testRichMathGlyphMetricsFailure = oldMetricFailure;
            DxUi::RichText::Detail::testRichMathGlyphIndexFailure   = oldIndexFailure;
        });
        const auto accentExpression      = std::make_shared<const MathExpression>(ParseMath(L"\\vec{\\mathrm{abcdefghijk}}"));
        for (const bool failMetric : {false, true})
        {
            DxUi::RichText::Detail::PreparedMath interrupted(factory.get(), accentExpression, 24.f);
            if (failMetric)
                DxUi::RichText::Detail::testRichMathGlyphMetricsFailure = E_OUTOFMEMORY;
            else
                DxUi::RichText::Detail::testRichMathGlyphIndexFailure = E_OUTOFMEMORY;
            auto interruptedResult = interrupted.TryAdvance();
            while (interruptedResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Pending)
                interruptedResult = interrupted.TryAdvance();
            Require(interruptedResult == DxUi::RichText::Detail::PreparedMath::AdvanceResult::Failed && interrupted.Result() == E_OUTOFMEMORY,
                    "horizontal font lookup preserves transient glyph failure for owner retry");
            DxUi::RichText::Detail::PreparedMath retry(factory.get(), accentExpression, 24.f);
            while (! retry.Advance())
            {
            }
            Require(! retry.VariantLayouts().empty(), "horizontal accent retries successfully after transient failure");
        }
    }
#endif
    const auto accentSize = horizontalAccent->Size();
    float accentLeft = accentSize.width, accentRight{}, accentTop = accentSize.height, accentBottom{};
    for (const auto& part : horizontalAccent->VariantLayouts())
    {
        Require(part.left >= -.01f && part.top >= -.01f && part.left + part.width <= accentSize.width + .01f &&
                    part.top + part.height <= accentSize.height + .01f,
                "horizontal font accent ink remains within prepared formula bounds");
        accentLeft   = std::min(accentLeft, part.left);
        accentRight  = std::max(accentRight, part.left + part.width);
        accentTop    = std::min(accentTop, part.top);
        accentBottom = std::max(accentBottom, part.top + part.height);
    }
    if (horizontalAccent->VariantLayouts().size() > 2u && accentSize.width < 240.f && accentSize.height < 100.f)
    {
        wil::com_ptr<IWICImagingFactory> imaging;
        THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(256u, 128u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        const auto drawing = PreparedFlowchartTests::DrawingFactory();
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties =
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), brush.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        horizontalAccent->Draw(target.get(), brush.get(), D2D1::Point2F(8.f, 8.f), 1.f);
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(256u * 128u * 4u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 256u * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
        unsigned columns{}, gap{}, maximumGap{};
        for (auto column = static_cast<unsigned>(8.f + std::ceil(accentLeft)) + 2u; column + 2u < static_cast<unsigned>(8.f + std::floor(accentRight));
             ++column)
        {
            bool hit{};
            for (auto row = static_cast<unsigned>(8.f + std::floor(accentTop)); row <= static_cast<unsigned>(8.f + std::ceil(accentBottom)); ++row)
                hit = hit || pixels[(static_cast<std::size_t>(row) * 256u + column) * 4u + 3u] != 0u;
            if (hit)
            {
                ++columns;
                gap = 0u;
            }
            else
                maximumGap = std::max(maximumGap, ++gap);
        }
        Require(columns > 20u && maximumGap <= 4u, "horizontal font assembly connectors paint without visible internal gaps");
    }
    else
        Require(! horizontalAccent->VariantLayouts().empty() || ! horizontalAccent->StrokeLayouts().empty(),
                "fonts without a compatible horizontal assembly retain the bounded vector fallback");
    std::wstring tallFenceSource = L"\\left(\\begin{gathered}";
    for (unsigned row = 0u; row < 16u; ++row)
    {
        if (row)
            tallFenceSource += L"\\\\";
        tallFenceSource += L'x';
    }
    tallFenceSource += L"\\end{gathered}\\right)";
    const auto tallFence = prepare(tallFenceSource.c_str());
    const auto tallSize  = tallFence->Size();
    for (const auto& part : tallFence->VariantLayouts())
        Require(part.left >= -.01f && part.top >= -.01f && part.left + part.width <= tallSize.width + .01f && part.top + part.height <= tallSize.height + .01f,
                "every font assembly part stays inside the complete formula bounds");
    if (tallFence->VariantLayouts().size() > 2u && tallSize.width < 200.f && tallSize.height < 780.f)
    {
        wil::com_ptr<IWICImagingFactory> imaging;
        THROW_IF_FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(imaging.put())));
        wil::com_ptr<IWICBitmap> bitmap;
        THROW_IF_FAILED(imaging->CreateBitmap(256u, 800u, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, bitmap.put()));
        const auto drawing = PreparedFlowchartTests::DrawingFactory();
        wil::com_ptr<ID2D1RenderTarget> target;
        const auto properties =
            D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        THROW_IF_FAILED(drawing->CreateWicBitmapRenderTarget(bitmap.get(), properties, target.put()));
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        THROW_IF_FAILED(target->CreateSolidColorBrush(D2D1::ColorF(1.f, 1.f, 1.f, 1.f), brush.put()));
        target->BeginDraw();
        target->Clear(D2D1::ColorF(0.f, 0.f, 0.f, 0.f));
        tallFence->Draw(target.get(), brush.get(), D2D1::Point2F(8.f, 8.f), 1.f);
        THROW_IF_FAILED(target->EndDraw());
        std::vector<BYTE> pixels(256u * 800u * 4u);
        THROW_IF_FAILED(bitmap->CopyPixels(nullptr, 256u * 4u, static_cast<UINT>(pixels.size()), pixels.data()));
        unsigned inkRows{}, gap{}, maxGap{};
        const auto right = static_cast<unsigned>(8.f + tallSize.width * .35f);
        for (unsigned y = 25u; y < static_cast<unsigned>(tallSize.height) - 10u; ++y)
        {
            bool hit{};
            for (unsigned x = 8u; x < right; ++x)
                hit = hit || pixels[(static_cast<std::size_t>(y) * 256u + x) * 4u + 3u] != 0u;
            if (hit)
            {
                ++inkRows;
                gap = 0u;
            }
            else
                maxGap = std::max(maxGap, ++gap);
        }
        Require(inkRows > 200u && maxGap <= 4u, "assembled delimiter extenders join without visible gaps in offscreen raster output");
    }
    std::wstring manyFences(0u, L' ');
    for (unsigned index = 0u; index < 14u; ++index)
        manyFences += tallFenceSource;
    const auto boundedFences = prepare(manyFences);
    Require(boundedFences->VariantLayouts().size() <= 512u,
            "many oversized delimiters obey the per-formula assembly-part budget and use vector fallback when exhausted");
    const auto displayFraction = prepare(L"\\dfrac{x}{y}"), textFraction = prepare(L"\\tfrac{x}{y}");
    Require(displayFraction->GlyphLayouts().size() == 2u && textFraction->GlyphLayouts().size() == 2u &&
                displayFraction->GlyphLayouts()[0u].font > textFraction->GlyphLayouts()[0u].font &&
                displayFraction->Size().height > textFraction->Size().height,
            "dfrac and tfrac propagate distinct numerator and denominator styles and extents");
    const auto scriptStyle = prepare(L"\\scriptstyle x"), ordinaryStyle = prepare(L"x");
    Require(scriptStyle->GlyphLayouts().size() == 1u && ordinaryStyle->GlyphLayouts().size() == 1u &&
                scriptStyle->GlyphLayouts()[0u].font < ordinaryStyle->GlyphLayouts()[0u].font,
            "explicit scriptstyle changes the scoped formula font scale");
    const auto boldSymbols = prepare(L"\\boldsymbol{x+1}"), normalSymbols = prepare(L"\\mathbf{\\mathnormal{x+1}}");
    Require(boldSymbols->GlyphLayouts().size() == 3u && boldSymbols->GlyphLayouts()[0u].bold && boldSymbols->GlyphLayouts()[0u].italic &&
                boldSymbols->GlyphLayouts()[1u].bold && ! boldSymbols->GlyphLayouts()[1u].italic && boldSymbols->GlyphLayouts()[2u].bold &&
                ! boldSymbols->GlyphLayouts()[2u].italic && normalSymbols->GlyphLayouts().size() == 3u && ! normalSymbols->GlyphLayouts()[0u].bold &&
                normalSymbols->GlyphLayouts()[0u].italic && ! normalSymbols->GlyphLayouts()[1u].italic,
            "bold symbols preserve ordinary math italics while mathnormal restores scoped default weight and slant");
    const auto radical = prepare(L"\\sqrt{x}"), accented = prepare(L"\\hat{x}"), plain = prepare(L"x"), fenced = prepare(L"\\left(x\\right)"),
               sizedFence = prepare(L"\\Big(");
    // A close accent or ordinary delimiter can fit the existing font strut.
    // Requiring a larger line box here pinned the excessive gaps this fixes.
    Require(radical->Size().width > plain->Size().width && radical->Size().height > plain->Size().height &&
                (! accented->StrokeLayouts().empty() || ! accented->VariantLayouts().empty()) && fenced->Size().width > plain->Size().width &&
                (! fenced->StrokeLayouts().empty() || ! fenced->VariantLayouts().empty()) && sizedFence->Size().height > plain->Size().height,
            "radicals and explicit large delimiters reserve size while close accents and ordinary fences retain real measured decoration");

    const auto inlineSum = prepare(L"\\sum_{i}^{n}"), displaySum = prepare(L"\\sum_{i}^{n}", true), forcedLimits = prepare(L"\\sum\\limits_{i}^{n}");
    const auto& inlineGlyphs  = inlineSum->GlyphLayouts();
    const auto& displayGlyphs = displaySum->GlyphLayouts();
    const auto& forcedGlyphs  = forcedLimits->GlyphLayouts();
    const auto glyphBaseline  = [](const auto& glyph) noexcept { return glyph.origin.y + glyph.extent.above; };
    Require(inlineGlyphs.size() == 3u && displayGlyphs.size() == 3u && forcedGlyphs.size() == 3u &&
                inlineGlyphs[1u].origin.x >= inlineGlyphs[0u].origin.x + inlineGlyphs[0u].extent.width - 1.f &&
                displayGlyphs[0u].font > inlineGlyphs[0u].font &&
                std::abs(displayGlyphs[1u].origin.x + displayGlyphs[1u].extent.width / 2.f -
                         (displayGlyphs[0u].origin.x + displayGlyphs[0u].extent.width / 2.f)) < 3.f &&
                std::abs(forcedGlyphs[2u].origin.x + forcedGlyphs[2u].extent.width / 2.f - (forcedGlyphs[0u].origin.x + forcedGlyphs[0u].extent.width / 2.f)) <
                    3.f &&
                std::abs(forcedGlyphs[1u].origin.x + forcedGlyphs[1u].extent.width / 2.f - (forcedGlyphs[0u].origin.x + forcedGlyphs[0u].extent.width / 2.f)) <
                    3.f &&
                glyphBaseline(displayGlyphs[1u]) - glyphBaseline(displayGlyphs[0u]) > glyphBaseline(inlineGlyphs[1u]) - glyphBaseline(inlineGlyphs[0u]) &&
                glyphBaseline(displayGlyphs[0u]) - glyphBaseline(displayGlyphs[2u]) > glyphBaseline(inlineGlyphs[0u]) - glyphBaseline(inlineGlyphs[2u]) &&
                glyphBaseline(forcedGlyphs[1u]) > glyphBaseline(forcedGlyphs[0u]) && glyphBaseline(forcedGlyphs[2u]) < glyphBaseline(forcedGlyphs[0u]),
            "automatic limits stack only in display style while explicit limits always stack around the operator");

    const auto inlineIntegral = prepare(L"\\int", false), displayIntegral = prepare(L"\\int", true);
    Require(inlineIntegral->GlyphLayouts().size() == 1u && displayIntegral->GlyphLayouts().size() == 1u &&
                displayIntegral->GlyphLayouts()[0u].font > inlineIntegral->GlyphLayouts()[0u].font,
            "display integrals use a larger operator glyph even when their limits stay beside the operator");
    const auto normalMatrix    = prepare(L"\\begin{matrix}\\sum&x\\end{matrix}", true);
    const auto smallMatrix     = prepare(L"\\begin{smallmatrix}\\sum&x\\end{smallmatrix}", true);
    const auto displayOperator = prepare(L"\\sum", true);
    const auto matrixSum       = findText(normalMatrix->GlyphLayouts(), L"∑");
    const auto smallMatrixSum  = findText(smallMatrix->GlyphLayouts(), L"∑");
    Require(matrixSum != normalMatrix->GlyphLayouts().end() && smallMatrixSum != smallMatrix->GlyphLayouts().end() &&
                matrixSum->font < displayOperator->GlyphLayouts()[0u].font && smallMatrixSum->font < matrixSum->font,
            "matrix cells use text-style operators and smallmatrix applies a smaller cell style");
    const auto raggedMatrix = prepare(L"\\begin{matrix}a&b\\\\c\\end{matrix}");
    Require(raggedMatrix->GlyphLayouts().size() == 3u && raggedMatrix->Size().width > 0.f && raggedMatrix->Size().height > 0.f,
            "a ragged matrix prepares visible cells and an implicit empty cell");
    const auto substack      = prepare(L"\\substack{i=0\\\\j=1}");
    const auto substackFirst = findText(substack->GlyphLayouts(), L"i"), substackSecond = findText(substack->GlyphLayouts(), L"j");
    Require(substackFirst != substack->GlyphLayouts().end() && substackSecond != substack->GlyphLayouts().end() &&
                std::abs(substackFirst->font - scriptStyle->GlyphLayouts()[0u].font) < .001f && std::abs(substackSecond->font - substackFirst->font) < .001f &&
                substackSecond->origin.y - substackFirst->origin.y >= substackFirst->font * .8f,
            "substack publishes distinct centered rows with the independently requested script style");
    const auto slashFences = prepare(L"\\left/\\frac{x}{y}\\right\\backslash");
    Require(slashFences->Size().width > 0.f && slashFences->Size().height > 0.f &&
                slashFences->VariantLayouts().size() + slashFences->StrokeLayouts().size() >= 2u,
            "slash and backslash fences have retained native geometry");

    const auto big = prepare(L"\\big("), Big = prepare(L"\\Big("), bigg = prepare(L"\\bigg("), Bigg = prepare(L"\\Bigg(");
    Require(big->Size().height < Big->Size().height && Big->Size().height < bigg->Size().height && bigg->Size().height < Bigg->Size().height,
            "sized delimiters increase their measured height in each size step");
    const auto invisible = prepare(L"\\left.x\\right."), plainWithDot = prepare(L"x"), emptyText = prepare(L"\\text{}");
    Require(invisible->GlyphLayouts().size() == 1u && plainWithDot->GlyphLayouts().size() == 1u &&
                std::abs(invisible->Size().width - plainWithDot->Size().width) < .01f &&
                std::abs(invisible->Size().height - plainWithDot->Size().height) < .01f && emptyText->GlyphLayouts().empty(),
            "invisible delimiters reserve no width or height and empty text prepares without a glyph layout");

    const auto tilde = prepare(L"\\widetilde{x}"), doubleDot = prepare(L"\\ddot{x}");
    const auto hasNonHorizontalStroke = [](const auto& strokes)
    { return std::ranges::any_of(strokes, [](const auto& line) { return std::abs(line.first.y - line.last.y) > .01f; }); };
    const bool nativeAccent = std::ranges::any_of(tilde->VariantLayouts(), [](const auto& glyph) { return glyph.width > 0.f && glyph.height > 0.f; });
    Require((nativeAccent || hasNonHorizontalStroke(tilde->StrokeLayouts())) && doubleDot->StrokeLayouts().size() == 2u &&
                std::abs((doubleDot->StrokeLayouts()[0u].first.x + doubleDot->StrokeLayouts()[0u].last.x) / 2.f +
                         (doubleDot->StrokeLayouts()[1u].first.x + doubleDot->StrokeLayouts()[1u].last.x) / 2.f -
                         (doubleDot->GlyphLayouts()[0u].origin.x * 2.f + doubleDot->GlyphLayouts()[0u].extent.width +
                          doubleDot->GlyphLayouts()[0u].rightOverhang - doubleDot->GlyphLayouts()[0u].leftOverhang)) < .05f,
            "tilde uses a native variant or wave and double-dot accents remain symmetric around their base ink bounds");
#if DXUI_ENABLE_DIAGNOSTICS
    {
        const auto oldTable = Detail::testRichMathTableOverride;
        const auto restore  = wil::scope_exit([oldTable]() noexcept { Detail::testRichMathTableOverride = oldTable; });
        const std::array<std::uint8_t, 1u> noMathTable{0u};
        Detail::testRichMathTableOverride = noMathTable;
        const auto fallbackTilde          = prepare(L"\\widetilde{x}");
        Require(fallbackTilde->VariantLayouts().empty() && hasNonHorizontalStroke(fallbackTilde->StrokeLayouts()),
                "a font without MATH data paints the tilde with a shaped wave fallback");
    }
#endif

    const auto escapedOpen = ParseMath(L"\\text{\\{}"), escapedClose = ParseMath(L"\\text{\\}}");
    Require(escapedOpen && escapedClose && escapedOpen.root.children[0u].text == L"{" && escapedClose.root.children[0u].text == L"}",
            "escaped braces stay text characters instead of changing group depth");

    const auto emptyTextScript = prepare(L"\\text{}^2"), emptyOperatorScript = prepare(L"\\operatorname{}^x");
    Require(emptyTextScript->GlyphLayouts().size() == 1u && emptyOperatorScript->GlyphLayouts().size() == 1u &&
                emptyTextScript->GlyphLayouts()[0u].node->text == L"2" && emptyOperatorScript->GlyphLayouts()[0u].node->text == L"x",
            "empty text and operator bases remain safe when their script anchor has no glyph leaf");

    const auto contained = [](const auto& paint)
    {
        const auto size = paint->Size();
        for (const auto& glyph : paint->GlyphLayouts())
            if (glyph.origin.x - glyph.leftOverhang < -.01f || glyph.origin.y - glyph.topOverhang < -.01f ||
                glyph.origin.x + glyph.extent.width + glyph.rightOverhang > size.width + .01f ||
                glyph.origin.y + glyph.extent.above + glyph.extent.below + glyph.bottomOverhang > size.height + .01f)
                return false;
        for (const auto& line : paint->StrokeLayouts())
        {
            const float half = line.thickness / 2.f;
            if (std::min(line.first.x, line.last.x) - half < -.01f || std::min(line.first.y, line.last.y) - half < -.01f ||
                std::max(line.first.x, line.last.x) + half > size.width + .01f || std::max(line.first.y, line.last.y) + half > size.height + .01f)
                return false;
        }
        return true;
    };
    Require(contained(scripts) && contained(obliqueScripts) && contained(radical) && contained(accented) && contained(fenced) && contained(tilde) &&
                contained(doubleDot),
            "prepared formula extents contain glyph overhang, accent ink and fence stroke widths");

    std::wstring oversizedFormula;
    for (unsigned term = 0u; term < 32u; ++term)
        oversizedFormula.append(L"\\sum+");
    const auto oversizedExpression = std::make_shared<const MathExpression>(ParseMath(oversizedFormula));
    Detail::PreparedMath retry(factory.get(), oversizedExpression, 4096.f);
    for (std::size_t leaf = 0u; leaf < retry.GlyphLayouts().size(); ++leaf)
        Require(! retry.Advance(), "oversized geometry fixture shapes each bounded glyph leaf before finalization");
    const bool firstFailure  = retry.TryAdvance() == Detail::PreparedMath::AdvanceResult::Capacity;
    const float firstExtent  = retry.Size().width;
    const bool secondFailure = retry.TryAdvance() == Detail::PreparedMath::AdvanceResult::Capacity;
    Require(firstFailure && secondFailure && firstExtent > 65536.f && retry.Size().width == firstExtent,
            "geometry capacity remains refused without accumulating row extents or strokes");
}
void TestRichMathBoundedCompatibilityCorpus()
{
    NativeMathCorpusTests::Run(PreparedFlowchartTests::WriteFactory().get(), Require);
}
void TestRichMathRootIndexSharesParserBudget()
{
    using namespace DxUi::RichText;
    for (const auto source : {L"\\sqrt[\\sqrt[3]{x}]{y}", L"\\sqrt[{[a,b]}]{x}", L"\\sqrt[\\scriptstyle n+1]{x}"})
    {
        const auto expression = ParseMath(source);
        Require(expression && expression.root.children.size() == 1u && expression.root.children[0u].kind == MathKind::Root &&
                    expression.root.children[0u].children.size() == 2u,
                "an optional root degree consumes its own nested grammar instead of the first raw closing bracket");
        Detail::PreparedMath paint(PreparedFlowchartTests::WriteFactory().get(), std::make_shared<const MathExpression>(expression), 24.f);
        unsigned turns{};
        while (! paint.Advance())
            Require(++turns <= 512u, "nested root degrees prepare within the shared formula budget");
    }
    std::wstring degree = L"3";
    for (unsigned level = 0u; level <= MathMaximumGroupDepth; ++level)
        degree = L"\\sqrt[" + degree + L"]{x}";
    Require(! ParseMath(degree), "optional root degrees do not restart the global nesting allowance");
    std::wstring wideDegree = L"\\sqrt[";
    for (std::size_t atom = 0u; atom <= MathMaximumNodes / 2u; ++atom)
        wideDegree += L"x+";
    wideDegree += L"y]{x}";
    Require(! ParseMath(wideDegree), "optional root degrees do not restart the global syntax-node allowance");
}
void TestRichSemanticNativeMathematicsAndBroaderMermaid()
{
    using namespace DxUi::RichText;
    static_assert(! std::is_nothrow_default_constructible_v<MathNode> && ! std::is_nothrow_default_constructible_v<MathExpression>);
    const std::wstring source = L"Before $a_i^2+\\frac{1}{2}$ after.\r\n\r\n"
                                L"$$\r\n\\begin{bmatrix}a&b\\\\c&d\\end{bmatrix}\r\n$$\r\n\r\n"
                                L"\\(\\sqrt[3]{x}+\\alpha\\)\r\n\r\n`$literal$` and \\$escaped and $5 and $10.\r\n\r\n"
                                L"```tex\n$x$\n```\n";
    const auto document       = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    RichSemanticDocumentTests::CheckGraph(*document);
    Require(std::ranges::count(document->Elements(), SemanticRole::Math, &SemanticElement::role) == 3,
            "inline, display and slash math become objects; code, escapes and currency remain literal");
    for (const auto& element : document->Elements())
        if (element.role == SemanticRole::Math)
        {
            Require(element.display.last == element.display.first + 1u && document->Map().Display()[element.display.first] == L'\ufffc',
                    "native math owns one atomic display position");
            Require(! element.name.empty() && element.source.first < element.source.last, "math exposes exact source and accessible notation");
        }
    const auto common = RichSemanticDocumentTests::Build(source, MarkdownProfile::CommonMark0312);
    Require(std::ranges::count(common->Elements(), SemanticRole::Math, &SemanticElement::role) == 0, "CommonMark does not acquire math syntax");
    for (const auto formula : {L"\\frac12",
                               L"x_1^2",
                               L"\\sqrt[3]{x}",
                               L"\\overline{AB}+\\vec{v}",
                               L"\\begin{aligned}a&=b\\\\c&=d\\end{aligned}",
                               L"\\begin{matrix}a&b\\\\c\\end{matrix}",
                               L"\\text{speed in m/s}",
                               L"\\int_0^1 x dx",
                               L"\\left( a \\rightarrow b \\right)",
                               L"\\mathbb{R}+\\mathcal{F}+\\mathfrak{ABCxyz}"})
        Require(static_cast<bool>(ParseMath(formula)), "documented mathematical notation parses");
    const auto fraktur = ParseMath(L"\\mathfrak{CHIRZaz09}");
    Require(static_cast<bool>(fraktur), "Fraktur alphabet parses");
    std::wstring frakturText;
    const auto collect = [&frakturText](const auto& self, const MathNode& node) -> void
    {
        if (node.kind == MathKind::Text)
            frakturText += node.text;
        for (const auto& child : node.children)
            self(self, child);
    };
    collect(collect, fraktur.root);
    Require(frakturText == L"ℭℌℑℜℨ𝔞𝔷09", "Fraktur maps Unicode legacy capitals and supplementary lowercase without changing digits");
    const auto writeFactory = PreparedFlowchartTests::WriteFactory();
    Detail::PreparedMath frakturPaint(writeFactory.get(), std::make_shared<const MathExpression>(fraktur), 24.f);
    unsigned frakturTurns{};
    while (! frakturPaint.Advance())
        Require(++frakturTurns <= 32u, "Fraktur glyphs prepare within the bounded leaf budget");
    Require(! frakturPaint.GlyphLayouts().empty() && frakturPaint.Size().width > 0.f && frakturPaint.Size().height > 0.f,
            "Fraktur participates in native measured layout");
    for (const auto& [formula, expected] : {std::pair{L"\\mathsf{Az09}", L"𝖠𝗓𝟢𝟫"}, std::pair{L"\\mathtt{Az09}", L"𝙰𝚣𝟶𝟿"}})
    {
        const auto alphabet = ParseMath(formula);
        Require(static_cast<bool>(alphabet), "sans and monospace mathematical alphabets parse");
        frakturText.clear();
        collect(collect, alphabet.root);
        Require(frakturText == expected, "sans and monospace map letters and digits to their independent Unicode alphabet");
        Detail::PreparedMath alphabetPaint(writeFactory.get(), std::make_shared<const MathExpression>(alphabet), 24.f);
        unsigned turns{};
        while (! alphabetPaint.Advance())
            Require(++turns <= 32u, "mathematical alphabet prepares within its bounded leaf budget");
        Require(! alphabetPaint.GlyphLayouts().empty() && alphabetPaint.Size().width > 0.f, "mathematical alphabet participates in native layout");
    }
    for (const auto formula : {L"\\input{file}", L"\\frac{a}", L"x^2^3", L"\\begin{matrix}x\\end{cases}"})
        Require(! ParseMath(formula), "malformed, unsafe or unsupported equations reject the complete formula");
    const auto fallback = RichSemanticDocumentTests::Build(L"$\\input{private}$", MarkdownProfile::RichMarkdown);
    Require(fallback->Map().Display().find(L"$\\input{private}$") != std::wstring::npos && ! fallback->Diagnostics().empty(),
            "rejected math retains exact editable notation and diagnostic");
    const auto oversizedSource = L"$" + std::wstring(MathMaximumSourceUnits + 1u, L'x') + L"_y_$ **literal tail**";
    const auto oversized       = RichSemanticDocumentTests::Build(oversizedSource, MarkdownProfile::RichMarkdown);
    Require(! oversized->Diagnostics().empty() && TextCopy(oversized->Map().Display()).starts_with(oversizedSource) &&
                oversized->Syntax()->Source() == oversizedSource,
            "over-capacity notation retains the entire literal line without interpreting nested Markdown");
    using namespace DxUi::RichText::Detail;
    for (const auto body : {L"stateDiagram-v2\n[*] --> Ready\nReady --> Active : Begin\nActive --> [*]\n",
                            L"classDiagram\nCreature <|-- Duck\nDuck : +move()\nDuck --> Pond : visits\n"})
    {
        NativeFlowchartParser parser;
        parser.Begin(body, 7);
        while (parser.HasPendingPreparation())
            parser.Advance(37);
        const auto graph = parser.Published();
        Require(graph && graph->outcome == FlowchartOutcome::Prepared && graph->nodes.size() >= 3 && graph->edges.size() >= 2,
                "state and class diagrams publish complete source-owned models");
        const auto semantic = RichSemanticDocumentTests::Build(L"```mermaid\n" + std::wstring(body) + L"```\n", MarkdownProfile::RichMarkdown);
        RichSemanticDocumentTests::CheckGraph(*semantic);
        Require(std::ranges::count(semantic->Elements(), SemanticRole::Diagram, &SemanticElement::role) == 1, "broader models become native diagram objects");
    }
    for (const auto& [body, expected] : {std::pair{L"classDiagram\nnote \"Standalone note\"\n", L"Note: Standalone note"},
                                         std::pair{L"classDiagram\nclass A\nnote for A \"Attached note\"\n", L"A note: Attached note"}})
    {
        const auto sourceWithNote = L"```mermaid\n" + std::wstring(body) + L"```\n";
        const auto semantic       = RichSemanticDocumentTests::Build(sourceWithNote, MarkdownProfile::RichMarkdown);
        const auto diagram        = std::ranges::find(semantic->Elements(), SemanticRole::Diagram, &SemanticElement::role);
        Require(semantic->Syntax()->Source() == sourceWithNote && diagram != semantic->Elements().end() && diagram->name.find(expected) != std::wstring::npos,
                "class notes preserve exact source and expose their content in the diagram alternative");
    }
    const std::wstring namespaceSource = L"```mermaid\nclassDiagram\nnamespace Domain {\nclass A\nclass B\nA --> B\n}\n```\n";
    const auto namespaceDocument       = RichSemanticDocumentTests::Build(namespaceSource, MarkdownProfile::RichMarkdown);
    const auto namespaceDiagram        = std::ranges::find(namespaceDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(namespaceDocument->Syntax()->Source() == namespaceSource && namespaceDiagram != namespaceDocument->Elements().end() &&
                namespaceDiagram->name.find(L"Domain") != std::wstring::npos && namespaceDiagram->name.find(L"A") != std::wstring::npos &&
                namespaceDiagram->name.find(L"B") != std::wstring::npos,
            "class namespace semantic alternative exposes the namespace and members while retaining exact source");
    const std::wstring genericSource = L"```mermaid\nclassDiagram\nclass Box {\n+List~int~ values\n}\n```\n";
    const auto genericDocument       = RichSemanticDocumentTests::Build(genericSource, MarkdownProfile::RichMarkdown);
    const auto genericDiagram        = std::ranges::find(genericDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(genericDocument->Syntax()->Source() == genericSource && genericDiagram != genericDocument->Elements().end() &&
                genericDiagram->name.find(L"List<int>") != std::wstring::npos,
            "class generic semantic alternative exposes the displayed type and preserves exact source");
    const std::wstring sequenceSource = L"**Before**\r\n\r\n```mermaid\r\nsequenceDiagram\r\nactor A as Alpha\r\nparticipant B as Beta\r\nautonumber\r\n"
                                        L"Note left of A: first note\r\nA->B: hello\r\nNote over B,A: shared note\r\nB-->A: reply\r\n"
                                        L"Note right of B: final note\r\n```\r\n\r\n*After*\r\n";
    const auto sequenceDocument       = RichSemanticDocumentTests::Build(sequenceSource, MarkdownProfile::RichMarkdown);
    const auto sequenceDiagram        = std::ranges::find(sequenceDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(sequenceDocument->Syntax()->Source() == sequenceSource && sequenceDiagram != sequenceDocument->Elements().end() &&
                sequenceDiagram->name.starts_with(L"Sequence diagram") && sequenceDiagram->name.find(L"Alpha") != std::wstring::npos &&
                sequenceDiagram->name.find(L"Beta") != std::wstring::npos && sequenceDiagram->name.find(L"hello") != std::wstring::npos &&
                sequenceDiagram->name.find(L"1. hello") != std::wstring::npos && sequenceDiagram->name.find(L"2. reply") != std::wstring::npos &&
                sequenceDiagram->name.find(L"first note") < sequenceDiagram->name.find(L"1. hello") &&
                sequenceDiagram->name.find(L"1. hello") < sequenceDiagram->name.find(L"shared note") &&
                sequenceDiagram->name.find(L"shared note") < sequenceDiagram->name.find(L"2. reply") &&
                sequenceDiagram->name.find(L"2. reply") < sequenceDiagram->name.find(L"final note") &&
                std::ranges::count(sequenceDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role) == 1 &&
                sequenceDocument->Map().Display().find(L"Before") != std::wstring::npos &&
                sequenceDocument->Map().Display().find(L"After") != std::wstring::npos && sequenceDocument->Diagnostics().empty(),
            "extended sequence alternative retains aliases, notes and numbered message order with exact source and rich neighbors");
    const std::wstring pieSource = L"```mermaid\npie showData title Inventory\n\"One\": 25\n\"Three\": 75\n```\n";
    const auto pieDocument       = RichSemanticDocumentTests::Build(pieSource, MarkdownProfile::RichMarkdown);
    const auto pieDiagram        = std::ranges::find(pieDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(pieDocument->Syntax()->Source() == pieSource && pieDiagram != pieDocument->Elements().end() &&
                pieDiagram->name.starts_with(L"Pie chart: Inventory") && pieDiagram->name.find(L"One: 25") != std::wstring::npos &&
                pieDiagram->name.find(L"Three: 75") != std::wstring::npos,
            "pie semantic alternative preserves title, slice values, order and exact source");
    const std::wstring erSource = L"```mermaid\nerDiagram\nCUSTOMER ||--o{ ORDER : places\n```\n";
    const auto erDocument       = RichSemanticDocumentTests::Build(erSource, MarkdownProfile::RichMarkdown);
    const auto erDiagram        = std::ranges::find(erDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(erDocument->Syntax()->Source() == erSource && erDiagram != erDocument->Elements().end() &&
                erDiagram->name.starts_with(L"Entity relationship diagram") && erDiagram->name.find(L"CUSTOMER [1]") != std::wstring::npos &&
                erDiagram->name.find(L"ORDER [0..*]") != std::wstring::npos,
            "ER semantic alternative exposes both multiplicities with exact source");
    const std::wstring ganttSource = L"```mermaid\ngantt\ntitle Release\nsection Build\nCompile : 2024-02-27, 3d\n```\n";
    const auto ganttDocument       = RichSemanticDocumentTests::Build(ganttSource, MarkdownProfile::RichMarkdown);
    const auto ganttDiagram        = std::ranges::find(ganttDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(ganttDocument->Syntax()->Source() == ganttSource && ganttDiagram != ganttDocument->Elements().end() &&
                ganttDiagram->name.starts_with(L"Gantt chart: Release") && ganttDiagram->name.find(L"Build / Compile: 2024-02-27, 3d") != std::wstring::npos,
            "Gantt semantic alternative preserves title, section, dates and exact source");
    const std::wstring timelineSource = L"```mermaid\r\ntimeline\r\naccTitle: Field log\r\ntitle Survey\r\nsection North\r\n"
                                        L"2027 : Check : Collect\r\n : Record\r\n2027 : Return\r\n```\r\n";
    const auto timelineDocument       = RichSemanticDocumentTests::Build(timelineSource, MarkdownProfile::RichMarkdown);
    const auto timelineDiagram        = std::ranges::find(timelineDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(timelineDocument->Syntax()->Source() == timelineSource && timelineDiagram != timelineDocument->Elements().end() &&
                timelineDiagram->name == L"Field log" &&
                timelineDiagram->title.find(L"Survey. North / 2027: Check, Collect, Record; 2027: Return;") != std::wstring::npos &&
                timelineDocument->Diagnostics().empty() && timelineDocument->Map().Display().find(L'\ufffc') != std::wstring::npos,
            "Timeline exposes the accessible title and ordered period and event summary with exact CRLF source");
    const std::wstring rejectedTimeline = L"```mermaid\ntimeline\nDay : Valid\nsection Next\n : orphan\n```\n";
    const auto adjacent                 = rejectedTimeline + L"\n" + timelineSource;
    const auto recovery                 = RichSemanticDocumentTests::Build(adjacent, MarkdownProfile::RichMarkdown);
    Require(recovery->Syntax()->Source() == adjacent && recovery->Diagnostics().size() == 1u &&
                recovery->Diagnostics().front().kind == SemanticDiagnosticKind::MalformedDiagram &&
                std::ranges::count(recovery->Elements(), SemanticRole::Diagram, &SemanticElement::role) == 1,
            "only the orphaned Timeline continuation is malformed and its neighbor still prepares");
    const auto issue    = recovery->Diagnostics().front();
    const auto rejected = recovery->Elements()[issue.element];
    std::wstring body;
    Require(rejected.role == SemanticRole::Code && recovery->Syntax()->SliceInBlock(rejected.source) == rejectedTimeline &&
                recovery->Syntax()->SliceInBlock(issue.source) == L": orphan" &&
                recovery->Map().DisplayText(rejected.display, body) == L"timeline\nDay : Valid\nsection Next\n : orphan\n",
            "the code block owns the entire fence, displays its exact body and identifies the orphaned event");
    const std::wstring mindSource = L"```mermaid\nmindmap\n  root((Central))\n    First\n      Leaf\n    Second\n```\n";
    const auto mindDocument       = RichSemanticDocumentTests::Build(mindSource, MarkdownProfile::RichMarkdown);
    const auto mindDiagram        = std::ranges::find(mindDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(mindDocument->Syntax()->Source() == mindSource && mindDiagram != mindDocument->Elements().end() &&
                mindDiagram->name.starts_with(L"Mind map. Nodes: ") && mindDiagram->name.find(L"Central") != std::wstring::npos &&
                mindDiagram->name.find(L"First") != std::wstring::npos && mindDiagram->name.find(L"Leaf") != std::wstring::npos &&
                mindDiagram->name.find(L"Second") != std::wstring::npos,
            "Mind map semantic alternative preserves hierarchy labels and exact source");
    for (const auto* info : {L"math", L"latex"})
    {
        const auto fenceSource   = std::wstring(L"```") + info + L"\n\\frac{1}{2}\n```\n";
        const auto fenceDocument = RichSemanticDocumentTests::Build(fenceSource, MarkdownProfile::RichMarkdown);
        const auto formula       = std::ranges::find(fenceDocument->Elements(), SemanticRole::Math, &SemanticElement::role);
        Require(fenceDocument->Syntax()->Source() == fenceSource && formula != fenceDocument->Elements().end() &&
                    fenceDocument->Map().Display().find(L'\ufffc') != std::wstring::npos && fenceDocument->Diagnostics().empty(),
                "closed display math fence prepares a native object and preserves exact source");
        Require(std::ranges::any_of(fenceDocument->Runs(),
                                    [&](const auto& run)
        { return run.start <= formula->display.first && run.start + run.length > formula->display.first && ! (run.flags & Code); }),
                "prepared math uses body typography rather than code-block style");
        const auto index = static_cast<std::size_t>(formula - fenceDocument->Elements().begin());
        Require(fenceDocument->SourceEditingNode(index).has_value() && fenceDocument->SourceEditingRange(index).has_value(),
                "math fence source edit is owned by its complete block");
    }
    const std::wstring unclosedMath = L"```math\nx + 1\n";
    const auto unclosedDocument     = RichSemanticDocumentTests::Build(unclosedMath, MarkdownProfile::RichMarkdown);
    Require(unclosedDocument->Syntax()->Source() == unclosedMath && unclosedDocument->Map().Display().find(unclosedMath) != std::wstring::npos &&
                std::ranges::any_of(unclosedDocument->Diagnostics(),
                                    [](const auto& diagnostic) { return diagnostic.kind == SemanticDiagnosticKind::UnsupportedMath; }),
            "unclosed math fence retains its exact source and diagnostic");
    const std::wstring rejectedMath = L"```latex\n\\input{secret}\n```\n";
    const auto rejectedDocument     = RichSemanticDocumentTests::Build(rejectedMath, MarkdownProfile::RichMarkdown);
    Require(rejectedDocument->Syntax()->Source() == rejectedMath && rejectedDocument->Map().Display().find(rejectedMath) != std::wstring::npos &&
                std::ranges::any_of(rejectedDocument->Diagnostics(),
                                    [](const auto& diagnostic) { return diagnostic.kind == SemanticDiagnosticKind::UnsupportedMath; }),
            "unsupported fenced math retains its exact source and diagnostic");
    for (const auto* displaySource : {L"$$\nx + 1\n$$\n", L"\\[\nx + 1\n\\]\n", L"$$x + 1$$"})
    {
        const auto displayDocument = RichSemanticDocumentTests::Build(displaySource, MarkdownProfile::RichMarkdown);
        Require(displayDocument->Syntax()->Source() == displaySource && displayDocument->Diagnostics().empty() &&
                    std::ranges::count(displayDocument->Elements(), SemanticRole::Math, &SemanticElement::role) == 1 &&
                    displayDocument->Map().Display().find(L'\ufffc') != std::wstring::npos,
                "paired display delimiters create one source-backed native object");
    }
    const std::wstring mixedMath = L"$$\\UnknownDxUiFixture{x}$$\n\n$$y$$\n";
    const auto mixedDocument     = RichSemanticDocumentTests::Build(mixedMath, MarkdownProfile::RichMarkdown);
    const auto mixedDisplay      = mixedDocument->Map().Display();
    const auto nativeObject      = mixedDisplay.find(L'\ufffc');
    Require(mixedDocument->Syntax()->Source() == mixedMath && mixedDisplay.find(L"$$\\UnknownDxUiFixture{x}$$") != std::wstring::npos &&
                nativeObject != TextSequence::npos && mixedDisplay.find(L'\ufffc', nativeObject + 1u) == TextSequence::npos &&
                mixedDocument->Diagnostics().size() == 1u && mixedDocument->Diagnostics().front().kind == SemanticDiagnosticKind::UnsupportedMath,
            "an unsupported same-line display falls back locally while its neighbor renders natively");
    const auto inlineDisplay = RichSemanticDocumentTests::Build(L"Energy $$x$$ here\n", MarkdownProfile::RichMarkdown);
    Require(std::ranges::count(inlineDisplay->Elements(), SemanticRole::Math, &SemanticElement::role) == 0 &&
                inlineDisplay->Map().Display().find(L"$$x$$") != std::wstring::npos,
            "display delimiters embedded in a sentence remain literal");
    const std::wstring missingDisplay = L"$$\nx\n\ny\n";
    const auto missingDocument        = RichSemanticDocumentTests::Build(missingDisplay, MarkdownProfile::RichMarkdown);
    Require(missingDocument->Syntax()->Source() == missingDisplay && missingDocument->Map().Display().find(missingDisplay) != std::wstring::npos &&
                ! missingDocument->Diagnostics().empty(),
            "unclosed display owns all remaining lines and reports a diagnostic");
    const std::wstring scopedDisplay = L"> $$\n> x\n\nafter\n";
    const auto scopedDocument        = RichSemanticDocumentTests::Build(scopedDisplay, MarkdownProfile::RichMarkdown);
    Require(scopedDocument->Syntax()->Source() == scopedDisplay && ! scopedDocument->Diagnostics().empty() &&
                std::ranges::any_of(scopedDocument->Elements(),
                                    [](const auto& element) { return element.role == SemanticRole::Math && element.source == MarkdownRange{0u, 9u}; }) &&
                std::ranges::any_of(scopedDocument->Elements(),
                                    [](const auto& element) { return element.role == SemanticRole::Paragraph && element.source == MarkdownRange{10u, 16u}; }),
            "unclosed nested display stops at its quote boundary and leaves the following paragraph independent");
    const std::wstring listDisplay = L"- $$\n  x\n\nafter\n";
    const auto listDocument        = RichSemanticDocumentTests::Build(listDisplay, MarkdownProfile::RichMarkdown);
    Require(listDocument->Syntax()->Source() == listDisplay && ! listDocument->Diagnostics().empty() &&
                std::ranges::any_of(listDocument->Elements(),
                                    [](const auto& element) { return element.role == SemanticRole::Math && element.source == MarkdownRange{0u, 10u}; }) &&
                std::ranges::any_of(listDocument->Elements(),
                                    [](const auto& element) { return element.role == SemanticRole::Paragraph && element.source == MarkdownRange{10u, 16u}; }),
            "unclosed nested display stops at its list boundary and leaves the following paragraph independent");
    const std::wstring styledSource = L"```mermaid\nflowchart TD\nA[\"<b>Bold</b> <i>It</i>\"]-->|<u>go</u>|B\n```\n";
    const auto styledDocument       = RichSemanticDocumentTests::Build(styledSource, MarkdownProfile::RichMarkdown);
    const auto styledDiagram        = std::ranges::find(styledDocument->Elements(), SemanticRole::Diagram, &SemanticElement::role);
    Require(styledDocument->Syntax()->Source() == styledSource && styledDiagram != styledDocument->Elements().end() &&
                styledDiagram->name.find(L"Bold It") != std::wstring::npos && styledDiagram->name.find(L"go") != std::wstring::npos &&
                styledDiagram->name.find(L"<b>") == std::wstring::npos,
            "styled diagram accessibility exposes label text and retains exact marked-up source");
}
void TestRichSemanticDocumentStructuralStyleValues()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::StructuralStyleValues);
}
void TestRichSemanticUnorderedTasksUseOneVisibleMarker()
{
    using namespace DxUi::RichText;
    const std::wstring source = L"- [x] done\n- [ ] todo\n- plain\n\n1. [x] numbered\n";
    const auto document       = RichSemanticDocumentTests::Build(source);
    const auto display        = TextCopy(document->Map().Display());
    Require(document->Syntax()->Source() == source && display.starts_with(L"\u2611 done\n\u2610 todo\n\u2022 plain\n") &&
                display.find(L"1. \u2611 numbered") != std::wstring_view::npos,
            "unordered tasks use their checkbox alone while ordinary bullets and ordered task numbering remain visible");
    for (const auto& element : document->Elements())
        if (element.role == SemanticRole::Task)
            Require(document->Syntax()->SliceInBlock(element.taskMarker) == (element.task == MarkdownTask::Checked ? L"[x]" : L"[ ]"),
                    "task accessibility and interactions retain the exact original checkbox source token");
}
void TestRichSemanticDocumentSourceFormatOwnership()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::SourceFormatOwnership);
}
void TestRichSemanticDocumentDirectedValues()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::DirectedValues);
}
void TestRichSemanticDocumentSchedulingAndAdmission()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::SchedulingAndAdmission);
}
void TestRichSemanticDocumentNativeHtmlAndLinkPresentation()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::AuthoredImagePresentation);
    RichSemanticTests::Run(RichSemanticDocumentTests::NativeHtmlAndLinkPresentation);
    RichSemanticTests::Run(RichSemanticDocumentTests::HeadingOutlineAndFragments);
    RichSemanticTests::Run(RichSemanticDocumentTests::OptionalDefinitionsAndAbbreviations);
    RichSemanticTests::Run(RichSemanticDocumentTests::FootnoteHtmlActionAdmission);
}
void TestRichSemanticDocumentFrontMatterLiteralFallback()
{
    using namespace DxUi::RichText;
    const auto document =
        RichSemanticDocumentTests::Build(L"\ufeff---\r\n# literal **&amp;**\r\ninvalid: [\r\n---\r\n# After\r\n", MarkdownProfile::RichMarkdown);
    RichSemanticDocumentTests::CheckGraph(*document);
    Require(document->Map().Display() == L"\ufeff---\n# literal **&amp;**\ninvalid: [\n---\nAfter\n",
            "invalid metadata stays fully source-visible with no Markdown/entity decoding or fence loss");
    const auto elements = document->Elements();
    const auto metadata = std::find_if(elements.begin(), elements.end(), [](const auto& item) { return item.role == SemanticRole::Metadata; });
    Require(metadata != elements.end() && metadata->source.first == 0u && ! metadata->name.empty(),
            "literal metadata fallback retains a named source-bearing semantic element");
    for (const auto* source : {L"---", L"---\r\nx: [\r\n", L"+++\nkey = [\n"})
    {
        const auto incomplete = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        RichSemanticDocumentTests::CheckGraph(*incomplete);
        Require(! incomplete->Map().Display().empty() && incomplete->Syntax()->Nodes()[1u].block.source.last == std::wstring_view(source).size(),
                "incomplete metadata remains a visible exact source owner through EOF");
        Require(incomplete->Syntax()->Diagnostics().size() == 1u && ! incomplete->Elements()[1u].title.empty(),
                "incomplete metadata retains a structured source diagnostic and accessible explanation");
    }
}
void TestRichSemanticDocumentFootnoteDefinitionLiteralFallback()
{
    using namespace DxUi::RichText;
    const auto source   = L"[^n]: **first &amp;**\r\n\r\n    second\r\n\r\nAfter\r\n";
    const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
    RichSemanticDocumentTests::CheckGraph(*document);
    Require(document->Map().Display() == L"[^n]: **first &amp;**\n\n    second\n\nAfter\n",
            "initial footnote fallback retains literal marker, entity spelling, indentation and blank body lines");
    const auto element = std::find_if(document->Elements().begin(), document->Elements().end(), [&](const auto& value) {
        return value.syntaxNode != MarkdownNoNode && document->Syntax()->Nodes()[value.syntaxNode].block.kind == MarkdownBlockKind::FootnoteDefinition;
    });
    Require(element != document->Elements().end() && element->role == SemanticRole::Code && element->firstChild == MarkdownNoNode &&
                element->name.starts_with(L"[^n]: **first &amp;**"),
            "literal note fallback has one named source owner without rendering its parsed child subtree a second time");
}
void TestRichSemanticDocumentFootnoteFooterAndSourceOwnership()
{
    for (const auto& scenario : FootnoteResolutionTests::scenarios)
    {
        const auto document = RichSemanticDocumentTests::Build(scenario.source, DxUi::RichText::MarkdownProfile::RichMarkdown);
        RichSemanticDocumentTests::CheckGraph(*document);
        FootnoteResolutionTests::CheckSyntax(*document->Syntax(), scenario, Require);
        FootnoteResolutionTests::CheckSemantic(*document, Require);
    }
    const auto ordered =
        RichSemanticDocumentTests::Build(L"[^z]: **Z**\n[^a]: A\n\nmain[^a] and[^z] again[^a].\n", DxUi::RichText::MarkdownProfile::RichMarkdown);
    Require(ordered->Map().Display() == L"main\u00b9 and\u00b2 again\u00b9.\n1. A\n\u21a91 \u21a92\n2. Z\n\u21a91\n",
            "independent footer oracle renders body styles and first-reference order without raw labels or duplicate definitions");
    for (const auto source : {L"- [^n]: note\n\nmain[^n]\n", L"> [^n]: note\n\nmain[^n]\n", L"> - [^n]: note\n\nmain[^n]\n"})
        Require(RichSemanticDocumentTests::Build(source, DxUi::RichText::MarkdownProfile::RichMarkdown)->Map().Display() == L"main\u00b9\n1. note\n\u21a91\n",
                "a moved note cannot inherit a bullet from its original list/quote declaration container");
}
void TestRichSemanticDocumentPinnedSourceCases()
{
    using namespace DxUi::RichText;
    std::size_t admitted = 0u, rejectedSource = 0u, failures = 0u;
    for (const auto profile : {MarkdownProfile::CommonMark0312, MarkdownProfile::Gfm029})
    {
        const auto cases = profile == MarkdownProfile::CommonMark0312 ? std::span<const std::wstring_view>(MarkdownCorpus::kCommonMark)
                                                                      : std::span<const std::wstring_view>(MarkdownCorpus::kGfm);
        for (std::size_t index = 0u; index < cases.size(); ++index)
        {
            if (! IsValidSourceUtf16(cases[index]))
            {
                MarkdownParser parser;
                Require(parser.TryBegin(cases[index], 1u, profile) == MarkdownResult::InvalidSource, "unpaired source UTF-16 remains outside parser admission");
                ++rejectedSource;
                continue;
            }
            const auto syntax = RichSemanticDocumentTests::Parse(cases[index], profile);
            SemanticBuilder builder;
            try
            {
                builder.Begin(syntax);
                const auto document = RichSemanticDocumentTests::Complete(builder, *syntax);
                RichSemanticDocumentTests::CheckGraph(*document);
                Require(document->Syntax()->Source() == cases[index], "pinned semantic source preserves every counted code unit including NUL");
                ++admitted;
            }
            catch (const std::exception& error)
            {
                ++failures;
                std::cerr << "SEMANTIC MAP profile=" << static_cast<unsigned>(profile) << " exampleIndex=" << index << " error=" << error.what() << '\n';
            }
        }
    }
    std::cout << "semantic pinned source cases admitted=" << admitted << " rejectedDocumentSource=" << rejectedSource << " failures=" << failures << '\n';
    Require(admitted + rejectedSource + failures == 1324u && failures == 0u,
            "all pinned source cases construct legal semantic maps or receive explicit existing Document admission rejection");
    // This checks semantic-value reconstruction and coordinates. Native HTML
    // pixels, browser equivalence and physical assistive technology are separate.
}
} // namespace
void TestRichSemanticDiagramSourceProvenanceAndAdmission()
{
    SemanticDiagramTests::Core(Require);
}
void TestRichSemanticDiagramSdkGeometryAndSourceCarets()
{
    SemanticDiagramTests::Geometry(Require);
}
void TestRichSemanticDiagramPositionedRaster()
{
    SemanticDiagramTests::PositionedRaster(Require);
}
void TestRichSemanticScopedBlockSourcePresentation()
{
    SemanticSourceBlockTests::Core(Require);
}
void TestRichSemanticScopedBlockSourceGeometry()
{
    SemanticSourceBlockTests::Geometry(Require);
}
void TestRichSemanticOpaqueSourceRegionGrammarAndCaret()
{
    SemanticSourceBlockTests::SourceRegions(Require);
}
void TestRichSemanticLocalizedAccessibilityLabels()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::LocalizedAccessibilityLabels);
}
void TestRichSemanticSupplementaryWordStarts()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::SupplementaryWordStarts);
}
void TestRichSemanticSupplementaryWordNavigation()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::SupplementaryWordNavigation);
}
void TestRichSemanticContainerPrefixOwnership()
{
    RichSemanticTests::Run(RichSemanticDocumentTests::ContainerPrefixOwnership);
}
// W7.1: seeded edit fuzz, incremental publication equal to a fresh build after every edit. DXUI_SEMANTIC_FUZZ_EDITS and
// DXUI_SEMANTIC_FUZZ_SEED (decimal or 0x hex) run a longer or single-seed replay.
// The projection fuzz, one test per seed and profile so that each stays well under the per-test deadline in Debug and ASan
// (where it compares every edit's held publication too), with the step count of every configuration. Release adds more
// seeds (DXUI_SEMANTIC_FUZZ_SEED replaces them, DXUI_SEMANTIC_FUZZ_EDITS sets the step count everywhere).
namespace
{
struct SemanticFuzzProfile
{
    const char* name;
    DxUi::RichText::MarkdownProfile profile;
    std::optional<DxUi::RichText::MarkdownExtensions> extensions;
    bool documentWide = true;
    double minimumIncremental{}; // Share of publications that must reuse blocks.
};
// The local profile never inserts a construct with document-wide effect, so nearly every edit must be incremental; the others
// insert footnotes and the like, which correctly turn later edits into counted full builds.
const SemanticFuzzProfile kSemanticFuzzProfiles[] = {
    {"rich", DxUi::RichText::MarkdownProfile::RichMarkdown, std::nullopt},
    {"rich+definitions+abbreviations", DxUi::RichText::MarkdownProfile::RichMarkdown, DxUi::RichText::MarkdownExtensions::RichOptionalMask},
    {"gfm", DxUi::RichText::MarkdownProfile::Gfm029, std::nullopt},
    {"rich local", DxUi::RichText::MarkdownProfile::RichMarkdown, DxUi::RichText::MarkdownExtensions::RichOptionalMask, false, 0.9}};
constexpr std::uint64_t kSemanticFuzzSeeds[] = {0x7E1A0001u, 0x7E1A0002u, 0x7E1A0003u, 0x7E1A0004u};
// 0xA11C0000 found the Release-only stale block identity (gfm, edit 45) that Debug's pairing check used to hide.
constexpr std::uint64_t kSemanticFuzzReleaseSeeds[] = {0xA11C0000u, 0xA11C0001u, 0xA11C0002u, 0xA11C0003u, 0x5EED7101u};
std::size_t SemanticFuzzEdits()
{
    std::size_t edits = 160u;
    char* value       = nullptr;
    size_t length     = 0u;
    if (_dupenv_s(&value, &length, "DXUI_SEMANTIC_FUZZ_EDITS") == 0 && value)
    {
        edits = static_cast<std::size_t>(std::strtoull(value, nullptr, 0));
        std::free(value);
    }
    return edits;
}
void RunSemanticFuzzCase(std::uint64_t seed, const SemanticFuzzProfile& profile)
{
    const auto edits  = SemanticFuzzEdits();
    const auto start  = std::chrono::steady_clock::now();
    const auto result = SemanticProjectionTests::RunEditFuzz(seed, edits, profile.profile, profile.extensions, profile.documentWide);
    const auto ms     = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    Require(result.edits == edits + 1u, "every fuzz edit publishes and is compared");
    Require(result.incremental > 0u && static_cast<double>(result.incremental) >= profile.minimumIncremental * static_cast<double>(result.edits),
            "fuzz edits reuse blocks instead of rebuilding, at the profile's required share");
    std::cout << std::format("  semantic fuzz seed 0x{:08X} {}: {} publications equal to fresh ({} incremental, {} full) in {} ms\n",
                             seed,
                             profile.name,
                             result.edits,
                             result.incremental,
                             result.full,
                             ms);
}
} // namespace
#define DXUI_SEMANTIC_FUZZ_CASE(Seed, Profile, Name)                                                                                                           \
    void TestSemanticProjectionEditFuzz##Name()                                                                                                                \
    {                                                                                                                                                          \
        RunSemanticFuzzCase(kSemanticFuzzSeeds[Seed], kSemanticFuzzProfiles[Profile]);                                                                         \
    }
DXUI_SEMANTIC_FUZZ_CASE(0, 0, Seed1Rich)
DXUI_SEMANTIC_FUZZ_CASE(0, 1, Seed1RichOptional)
DXUI_SEMANTIC_FUZZ_CASE(0, 2, Seed1Gfm)
DXUI_SEMANTIC_FUZZ_CASE(0, 3, Seed1RichLocal)
DXUI_SEMANTIC_FUZZ_CASE(1, 0, Seed2Rich)
DXUI_SEMANTIC_FUZZ_CASE(1, 1, Seed2RichOptional)
DXUI_SEMANTIC_FUZZ_CASE(1, 2, Seed2Gfm)
DXUI_SEMANTIC_FUZZ_CASE(1, 3, Seed2RichLocal)
DXUI_SEMANTIC_FUZZ_CASE(2, 0, Seed3Rich)
DXUI_SEMANTIC_FUZZ_CASE(2, 1, Seed3RichOptional)
DXUI_SEMANTIC_FUZZ_CASE(2, 2, Seed3Gfm)
DXUI_SEMANTIC_FUZZ_CASE(2, 3, Seed3RichLocal)
DXUI_SEMANTIC_FUZZ_CASE(3, 0, Seed4Rich)
DXUI_SEMANTIC_FUZZ_CASE(3, 1, Seed4RichOptional)
DXUI_SEMANTIC_FUZZ_CASE(3, 2, Seed4Gfm)
DXUI_SEMANTIC_FUZZ_CASE(3, 3, Seed4RichLocal)
#undef DXUI_SEMANTIC_FUZZ_CASE
// Release only: more seeds at the full step count, every profile (DXUI_SEMANTIC_FUZZ_SEED runs that one seed instead, in any
// configuration).
void TestSemanticProjectionEditFuzzMoreSeeds()
{
    std::vector<std::uint64_t> seeds(std::begin(kSemanticFuzzReleaseSeeds), std::end(kSemanticFuzzReleaseSeeds));
    char* value   = nullptr;
    size_t length = 0u;
    if (_dupenv_s(&value, &length, "DXUI_SEMANTIC_FUZZ_SEED") == 0 && value)
    {
        seeds = {std::strtoull(value, nullptr, 0)};
        std::free(value);
    }
#ifdef _DEBUG
    else
    {
        std::cout << "  more semantic fuzz seeds: Release only (Debug and ASan run the four seeds, one test per seed and profile)\n";
        return;
    }
#endif
    for (const auto seed : seeds)
        for (const auto& profile : kSemanticFuzzProfiles)
            RunSemanticFuzzCase(seed, profile);
} // W7.1 gate on a 64 Ki-unit document: per one-character insert, elements built and display units written are at most
// those of the edited block, no identity map is built, and the map holds no more than its display text and spans.
void TestSemanticProjectionPerInsertWorkAtCapacity()
{
    using namespace DxUi::RichText;
    std::wstring text = L"# Capacity\n\nInline $a+b$ math and ![chart](chart.png) image.\n\n$$\nx^2\n$$\n\n```mermaid\nflowchart TD\nA-->B\n```\n\n"
                        L"| A | B |\n| --- | --- |\n";
    for (int row = 0; row < 40; ++row)
        text += std::format(L"| r{} | v{} |\n", row, row);
    text += L"\n";
    std::size_t paragraphs = 0u;
    for (; text.size() < 33000u; ++paragraphs)
        text += std::format(L"Paragraph {} with *emphasis*, a [link](https://example.test/{}) and plain words to type into.\n\n", paragraphs, paragraphs);
    const auto editAt = text.size() - 20u; // Inside "words to type into" of the last paragraph.
    text += L"```text\n";
    for (int line = 0; text.size() < 63000u; ++line)
        text += std::format(L"line {}\n", line);
    text += L"```\n";
    Require(text.size() <= Document::MaximumUnits, "the fixture stays within the document capacity");
    MarkdownParser parser;
    SemanticBuilder builder, fresh;
    std::uint64_t revision = 1u;
    const auto parse       = [&]
    {
        parser.Begin(text, revision++, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(1u << 20u);
        return parser.Published();
    };
    auto document = SemanticProjectionTests::CompleteBuild(builder, parse(), 1u << 20u);
    Require(document != nullptr, "the capacity document publishes");
    std::uint64_t builtTotal = 0u, writtenTotal = 0u, freshBuilt = 0u, freshWritten = 0u, blockElements = 0u, blockUnits = 0u, mapNodes = 0u,
                  parseMapNodes = 0u;
    for (int insert = 0; insert < 100; ++insert)
    {
        text.insert(editAt + static_cast<std::size_t>(insert), 1u, L'q');
        DxUi::Detail::WorkCounterScope parseScope;
        const auto syntax = parse();
        parseMapNodes += parseScope.Delta().rich.identityMapNodes;
        Require(parseScope.Delta().rich.identityMapNodes == 0u, "the parser pairs old and new nodes by block range, with no identity map (W7.1)");
        DxUi::Detail::WorkCounterScope scope;
        document         = SemanticProjectionTests::CompleteBuild(builder, syntax, 1u << 20u);
        const auto delta = scope.Delta().rich;
        Require(document != nullptr && delta.semanticIncrementalBuilds == 1u, "every insert reuses the unchanged blocks");
        // The edited block: the cut that contains the insert.
        const auto* index = DxUi::RichText::Detail::SemanticExtensionAccess::ProjectionIndex(*document);
        Require(index && index->Blocks().size() >= 2u, "the publication records its block cuts");
        const auto blocks = index->Blocks();
        std::size_t block = 0u;
        while (block + 1u < blocks.size() && blocks[block + 1u].source.first <= editAt)
            ++block;
        const auto cut  = blocks[block];
        const auto next = blocks[block + 1u];
        Require(cut.reusedFrom == MarkdownNoNode, "the edited block is the one rebuilt");
        if (delta.elementsBuilt > next.element - cut.element + 1u || delta.displayUnitsWritten > next.display - cut.display)
            std::cout << std::format("  insert {}: built {} written {} reused blocks {} of {}; edited block {} [{}, {}) elements {} units {}\n",
                                     insert,
                                     delta.elementsBuilt,
                                     delta.displayUnitsWritten,
                                     delta.semanticBlocksReused,
                                     blocks.size() - 1u,
                                     block,
                                     cut.source.first,
                                     cut.source.last,
                                     next.element - cut.element,
                                     next.display - cut.display);
        Require(delta.elementsBuilt <= next.element - cut.element + 1u, "elements built per insert are the edited block's plus the document root");
        Require(delta.displayUnitsWritten <= next.display - cut.display, "display units written per insert are at most those of the edited block");
        Require(delta.semanticBlocksReused + 1u == blocks.size() - 1u, "every other top-level block is reused");
        Require(delta.identityMapNodes == 0u, "no identity map of old nodes is built");
        builtTotal += delta.elementsBuilt;
        writtenTotal += delta.displayUnitsWritten;
        blockElements += next.element - cut.element;
        blockUnits += next.display - cut.display;
        mapNodes += delta.identityMapNodes;
        if (insert % 25 == 0)
        {
            DxUi::Detail::WorkCounterScope freshScope;
            const auto reference = SemanticProjectionTests::CompleteBuild(fresh, syntax, 1u << 20u);
            fresh.Clear();
            freshBuilt += freshScope.Delta().rich.elementsBuilt;
            freshWritten += freshScope.Delta().rich.displayUnitsWritten;
            SemanticProjectionTests::CompareDocuments(*document, *reference, std::format("capacity insert {}", insert));
        }
    }
    const auto& map         = document->Map();
    const auto bytes        = DxUi::RichText::Detail::SemanticDisplayMapAccess::Bytes(map);
    const auto reserved     = DxUi::RichText::Detail::SemanticDisplayMapAccess::ReservedBytes(map);
    const auto displaySpans = map.DisplayLength() * sizeof(wchar_t) + map.Spans().size() * sizeof(DisplaySpan);
    const auto formerBytes  = displaySpans + map.SourceLength() * sizeof(wchar_t) + 2u * (map.SourceLength() + 1u) * sizeof(std::size_t);
    Require(bytes <= displaySpans, "map bytes at the cap are at most its display text plus spans");
    std::cout << std::format("  semantic capacity: source {} units, display {} units, {} spans, {} elements, {} top-level blocks\n",
                             map.SourceLength(),
                             map.DisplayLength(),
                             map.Spans().size(),
                             document->Elements().size(),
                             DxUi::RichText::Detail::SemanticExtensionAccess::ProjectionIndex(*document)->BlockCount());
    std::cout << std::format("  per insert (100): elements built {:.1f} (edited block {:.1f}; fresh build {:.1f}), display units written {:.1f} "
                             "(edited block {:.1f}; fresh build {:.1f}), identity map nodes {} (parse: {:.1f})\n",
                             static_cast<double>(builtTotal) / 100.0,
                             static_cast<double>(blockElements) / 100.0,
                             static_cast<double>(freshBuilt) / 4.0,
                             static_cast<double>(writtenTotal) / 100.0,
                             static_cast<double>(blockUnits) / 100.0,
                             static_cast<double>(freshWritten) / 4.0,
                             mapNodes,
                             static_cast<double>(parseMapNodes) / 100.0);
    std::cout << std::format("  map bytes {} (reserved {}), display text plus spans {}, former dense map {}\n", bytes, reserved, displaySpans, formerBytes);
    // What the map really holds beyond its display text and spans (plan item W7.1): every body's reserved display, span and
    // primary-order storage, the index (root, leaves, entries, top-level node list) and the body objects themselves. Shared
    // bodies are counted once.
    {
        const auto* index = DxUi::RichText::Detail::SemanticExtensionAccess::ProjectionIndex(*document);
        std::size_t bodies{}, bodyObjects{}, entries{}, leaves{};
        std::set<const void*> seen;
        const auto body = [&](const DxUi::RichText::Detail::SemanticBlockEntry& entry)
        {
            if (! seen.insert(entry.body.get()).second)
                return;
            bodies += entry.body->display.capacity() * sizeof(wchar_t) + entry.body->spans.capacity() * sizeof(DisplaySpan) +
                      entry.body->primaryOrder.capacity() * sizeof(std::uint32_t);
            bodyObjects += sizeof(DxUi::RichText::Detail::SemanticBlockBody);
        };
        for (const auto& item : index->root)
        {
            leaves += sizeof(DxUi::RichText::Detail::SemanticLeaf);
            entries += item.leaf->entries.capacity() * sizeof(DxUi::RichText::Detail::SemanticBlockEntry);
            for (const auto& entry : item.leaf->entries)
                body(entry);
        }
        body(index->tail);
        const auto indexBytes = index->root.capacity() * sizeof(DxUi::RichText::Detail::SemanticRootEntry) + leaves + entries +
                                index->topNodes.capacity() * sizeof(std::uint32_t) + sizeof(*index);
        const auto mapBytes   = bodies + indexBytes;
        std::cout << std::format("  map footprint: body display, spans and primary order (reserved) {} B, index {} B (root {} B, leaves {} B, entries {} B, "
                                 "top-level nodes {} B), map total {} B against display text plus spans {} B: {:+.1f} %; body objects (they also hold "
                                 "the publication's records) {} B\n",
                                 bodies,
                                 indexBytes,
                                 index->root.capacity() * sizeof(DxUi::RichText::Detail::SemanticRootEntry),
                                 leaves,
                                 entries,
                                 index->topNodes.capacity() * sizeof(std::uint32_t),
                                 mapBytes,
                                 displaySpans,
                                 100.0 * (static_cast<double>(mapBytes) - static_cast<double>(displaySpans)) / static_cast<double>(displaySpans),
                                 bodyObjects);
    }
}
// W7.1: each cause of a full rebuild is counted, and the rebuilt publication still equals a fresh build.
void TestSemanticProjectionFullRebuildCauses()
{
    using namespace DxUi::RichText;
    struct Case
    {
        const char* name;
        std::wstring before, after;
        std::uint64_t (*counter)(const DxUi::Detail::RichWork&);
        std::optional<MarkdownExtensions> extensions;
    };
    const Case cases[] = {
        {"footnotes",
         L"Text[^a] here.\n\nMore.\n\n[^a]: Note.\n",
         L"Text[^a] here.\n\nMoreX.\n\n[^a]: Note.\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildFootnotes; }},
        {"references",
         L"See [r].\n\nMore.\n\n[r]: https://a.test\n",
         L"See [r].\n\nMore.\n\n[r]: https://b.test\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildReferences; }},
        {"reference created",
         L"See [r].\n\nMore.\n\nr\n",
         L"See [r].\n\nMore.\n\n[r]: https://b.test\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildReferences; }},
        {"front matter",
         L"---\ntitle: a\n---\n\nBody.\n\nMore.\n",
         L"---\ntitle: b\n---\n\nBody.\n\nMore.\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildFrontMatter; }},
        {"abbreviations",
         L"HTML here.\n\nMore.\n\n*[HTML]: Hyper Text\n",
         L"HTML here.\n\nMoreX.\n\n*[HTML]: Hyper Text\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildAbbreviations; },
         MarkdownExtensions::RichOptionalMask},
        {"abbreviation created",
         L"HTML here.\n\nMore.\n",
         L"HTML here.\n\n*[HTML]: Hyper Text\n",
         [](const DxUi::Detail::RichWork& work) { return work.semanticFullBuildAbbreviations; },
         MarkdownExtensions::RichOptionalMask},
    };
    for (const auto& item : cases)
    {
        std::cout << "  cause case " << item.name << '\n' << std::flush;
        MarkdownParser parser;
        SemanticBuilder builder;
        parser.Begin(item.before, 1u, MarkdownProfile::RichMarkdown, item.extensions);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        DxUi::Detail::WorkCounterScope first;
        Require(SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 7u) != nullptr, "the first revision publishes");
        Require(first.Delta().rich.semanticFullBuildNoPrevious == 1u, "a first build without a previous publication is counted");
        parser.Begin(item.after, 2u, MarkdownProfile::RichMarkdown, item.extensions);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        DxUi::Detail::WorkCounterScope scope;
        const auto document = SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 7u);
        const auto delta    = scope.Delta().rich;
        Require(document && item.counter(delta) == 1u && delta.semanticIncrementalBuilds == 0u && delta.semanticBlocksReused == 0u,
                std::format("the {} edit rebuilds fully and counts its cause", item.name).c_str());
        SemanticBuilder fresh;
        SemanticProjectionTests::CompareDocuments(*document, *SemanticProjectionTests::CompleteBuild(fresh, parser.Published(), 4096u), item.name);
    }
    // Capacity: a refused object admission in the previous publication.
    std::cout << "  cause case: Capacity: a refused obje\n" << std::flush;
    {
        std::wstring text;
        for (int image = 0; image < 130; ++image)
            text += std::format(L"![i{}](p{}.png)\n\n", image, image);
        MarkdownParser parser;
        SemanticBuilder builder;
        parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        Require(SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 4096u) != nullptr, "the over-admitted document publishes");
        text.insert(0u, L"x");
        parser.Begin(text, 2u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        DxUi::Detail::WorkCounterScope scope;
        const auto document = SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 4096u);
        Require(document && scope.Delta().rich.semanticFullBuildCapacity == 1u, "a refused admission rebuilds fully and counts capacity");
        SemanticBuilder fresh;
        SemanticProjectionTests::CompareDocuments(*document, *SemanticProjectionTests::CompleteBuild(fresh, parser.Published(), 4096u), "capacity");
    }
    // Capacity at the seam: the rebuilt blocks add the object that would refuse one in the reused suffix.
    std::cout << "  cause case: Capacity at the seam: th\n" << std::flush;
    {
        std::wstring text = L"start\n\n";
        for (int image = 0; image < 128; ++image)
            text += std::format(L"![i{}](p{}.png)\n\n", image, image);
        MarkdownParser parser;
        SemanticBuilder builder;
        parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        Require(SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 4096u) != nullptr, "the admitted document publishes");
        text.replace(0u, 5u, L"![new](n.png)");
        parser.Begin(text, 2u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        DxUi::Detail::WorkCounterScope scope;
        const auto document = SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 4096u);
        Require(document && scope.Delta().rich.semanticFullBuildCapacity == 1u, "an edit that changes a later admission rebuilds fully");
        SemanticBuilder fresh;
        SemanticProjectionTests::CompareDocuments(*document, *SemanticProjectionTests::CompleteBuild(fresh, parser.Published(), 4096u), "seam capacity");
    }
    // Presentation: a scoped source block, and a changed disclosure override.
    std::cout << "  cause case: Presentation: a scoped s\n" << std::flush;
    {
        const std::wstring text = L"Para.\n\n```cpp\nint a;\n```\n\nMore.\n";
        MarkdownParser parser;
        SemanticBuilder builder;
        parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        const auto syntax = parser.Published();
        Require(SemanticProjectionTests::CompleteBuild(builder, syntax, 4096u) != nullptr, "the first revision publishes");
        std::size_t code = 0u;
        while (syntax->Nodes()[code].block.kind != MarkdownBlockKind::FencedCode)
            ++code;
        DxUi::Detail::WorkCounterScope scope;
        builder.Begin(syntax, code);
        while (builder.HasPendingPreparation())
            builder.Advance(4096u);
        Require(builder.Published() && scope.Delta().rich.semanticFullBuildPresentation == 1u, "a scoped source block rebuilds fully");
    }
    // Another parser numbered the new revision: its stored blocks are other objects, so no block is shared (a block is
    // shared only when its node lies at the same place of the same stored parse block) and every block is built again,
    // with the new identities; that is no full build of its own cause.
    std::cout << "  cause case: another parser shares no block\n" << std::flush;
    {
        MarkdownParser first, second;
        SemanticBuilder builder;
        first.Begin(L"warm up\n", 1u, MarkdownProfile::RichMarkdown);
        while (first.HasPendingPreparation())
            first.Advance(4096u);
        first.Begin(L"# A\n\nB\n\nC\n", 2u, MarkdownProfile::RichMarkdown);
        while (first.HasPendingPreparation())
            first.Advance(4096u);
        Require(SemanticProjectionTests::CompleteBuild(builder, first.Published(), 4096u) != nullptr, "the first revision publishes");
        second.Begin(L"# A\n\nB\n\nCx\n", 1u, MarkdownProfile::RichMarkdown);
        while (second.HasPendingPreparation())
            second.Advance(4096u);
        DxUi::Detail::WorkCounterScope scope;
        const auto document = SemanticProjectionTests::CompleteBuild(builder, second.Published(), 4096u);
        Require(document && scope.Delta().rich.semanticBlocksReused == 0u && scope.Delta().rich.semanticFullBuildStructure == 0u,
                "a parse from another parser shares no block of the previous publication");
        SemanticBuilder fresh;
        SemanticProjectionTests::CompareDocuments(*document, *SemanticProjectionTests::CompleteBuild(fresh, second.Published(), 4096u), "structure");
    }
}
// W7.1 review: capacity edges. Object admission (128 objects) one below, at and one above the limit, and the
// definition-list paragraph margin near 4,096, with edits before, inside and after the copied ranges: every incremental
// publication equals a fresh build.
void TestSemanticProjectionCapacityEdges()
{
    using namespace DxUi::RichText;
    const auto sequence = [](const std::vector<std::wstring>& texts, std::optional<MarkdownExtensions> extensions, const char* name)
    {
        MarkdownParser parser;
        SemanticBuilder builder;
        std::uint64_t revision = 1u;
        for (const auto& text : texts)
        {
            parser.Begin(text, revision++, MarkdownProfile::RichMarkdown, extensions);
            while (parser.HasPendingPreparation())
                parser.Advance(1u << 20u);
            const auto document = SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 4096u);
            SemanticBuilder fresh;
            const auto reference = SemanticProjectionTests::CompleteBuild(fresh, parser.Published(), 4096u);
            Require(static_cast<bool>(document) == static_cast<bool>(reference), "capacity edge: both builds publish or both fail");
            if (document)
                SemanticProjectionTests::CompareDocuments(*document, *reference, std::format("{} revision {}", name, revision - 1u));
        }
    };
    for (const std::size_t count : {127u, 128u, 129u})
    {
        std::wstring base;
        for (std::size_t index = 0u; index < count; ++index)
            base += std::format(L"![i{}](p{}.png)\n\n", index, index);
        const std::wstring image = L"![new](n.png)\n\n";
        const auto middle        = base.find(std::format(L"![i{}]", count / 2u));
        std::wstring removed     = base;
        removed.erase(middle, base.find(L"\n\n", middle) + 2u - middle);
        sequence({base, image + base, base, base.substr(0u, middle) + image + base.substr(middle), base, base + image, base, removed, base, L"x" + base},
                 std::nullopt,
                 "objects");
    }
    for (const std::size_t count : {1980u, 2000u, 2015u, 2030u})
    {
        std::wstring base = L"Term\n: Definition\n\n";
        for (std::size_t index = 0u; index < count; ++index)
            base += std::format(L"p{}\n\n", index);
        base += L"Other\n: Described\n\n";
        const auto middle = base.find(std::format(L"p{}\n", count / 2u));
        sequence({base, L"q\n\n" + base, base, base.substr(0u, middle) + L"q\n\n" + base.substr(middle), base, base + L"q\n\nT\n: d\n"},
                 MarkdownExtensions::RichOptionalMask,
                 "definition lists");
    }
}
// W7.1: the sparse map answers exactly as the former dense anchors, in source order and with reordered primary spans.
void TestSemanticProjectionSparseMapMatchesDenseAnchors()
{
    using namespace DxUi::RichText;
    for (const auto& source : {SemanticProjectionTests::RichBase(), std::wstring(L"Text[^a] and [^b].\n\n[^b]: B.\n[^a]: A *note*.\n")})
    {
        const auto document = RichSemanticDocumentTests::Build(source, MarkdownProfile::RichMarkdown);
        SemanticProjectionTests::CheckSparseMapAgainstDense(*document, "semantic publication");
    }
    // Reordered primaries, repetitions, generated and atomic spans in a public map.
    const std::wstring source  = L"ab\U0001F600cd&amp;ef";
    const std::wstring display = L"efX&\U0001F600cdab";
    const DisplaySpan spans[]  = {{{11u, 13u}, {0u, 2u}, DisplaySpanKind::Source},
                                  {{6u, 6u}, {2u, 3u}, DisplaySpanKind::Generated, false},
                                  {{6u, 11u}, {3u, 4u}, DisplaySpanKind::Transformed},
                                  {{2u, 6u}, {4u, 8u}, DisplaySpanKind::Source},
                                  {{0u, 2u}, {8u, 10u}, DisplaySpanKind::Source}};
    const auto map             = SourceDisplayMap::Build(source, display, spans);
    SemanticProjectionTests::CheckSparseMapAgainstDense(*map, "reordered public map");
    Require(DxUi::RichText::Detail::SourceDisplayMapAccess::Bytes(*map) ==
                (source.size() + display.size()) * sizeof(wchar_t) + std::size(spans) * sizeof(DisplaySpan) + 4u * sizeof(std::uint32_t),
            "a public map owns its source copy, and only a reordered map adds the order of its primary spans");
}
// A callout whose header line is followed by inline HTML that fails native validation: the literal fallback of the body
// starts after the header the callout already projected (found by the W7.1 edit fuzz; it used to emit the header's
// source twice and fail map construction). Relatives that already worked are checked beside it, in every profile.
void TestRichSemanticCalloutBodyLiteralHtml()
{
    using namespace DxUi::RichText;
    const auto display = [](std::wstring_view source, MarkdownProfile profile)
    {
        const auto document = RichSemanticDocumentTests::Build(source, profile);
        RichSemanticDocumentTests::CheckGraph(*document);
        SemanticProjectionTests::CheckSparseMapAgainstDense(*document, "callout literal");
        static_cast<void>(CountWords(*document));
        return document;
    };
    struct Pair
    {
        std::wstring_view literal, reference; // Same structure; the reference body is ordinary text "QQQ".
    };
    const Pair pairs[] = {{L">[!tip]\n<s>", L">[!tip]\nQQQ"},
                          {L">[!tip]\n<s>\n", L">[!tip]\nQQQ\n"},
                          {L">[!tip]\r\n<s>\r\n", L">[!tip]\r\nQQQ\r\n"},
                          {L"> [!note] Title\n> <s>\n", L"> [!note] Title\n> QQQ\n"},
                          {L">[!tip]+\n<s>", L">[!tip]+\nQQQ"},
                          {L">[!tip]-\n<s>", L">[!tip]-\nQQQ"},
                          {L">[!tip]\n<b>", L">[!tip]\nQQQ"},
                          {L"- >[!tip]\n  <s>", L"- >[!tip]\n  QQQ"}};
    for (const auto profile : {MarkdownProfile::RichMarkdown, MarkdownProfile::Gfm029, MarkdownProfile::CommonMark0312})
        for (const auto& pair : pairs)
        {
            const auto literal    = display(pair.literal, profile);
            const auto reference  = display(pair.reference, profile);
            std::wstring expected = TextCopy(reference->Map().Display());
            const auto at         = expected.find(L"QQQ");
            if (at == std::wstring::npos)
            {
                // A collapsed callout shows neither body.
                Require(literal->Map().Display() == expected, "a collapsed callout hides a literal HTML body as it hides text");
                continue;
            }
            const auto body = pair.literal.substr(pair.reference.find(L"QQQ"), 3u);
            expected.replace(at, 3u, body);
            // Without callouts (GFM, CommonMark) the whole paragraph is one unsupported HTML leaf, shown literally as before.
            Require(profile != MarkdownProfile::RichMarkdown || literal->Map().Display() == expected,
                    "a literal HTML callout body displays after the header exactly where ordinary text does");
            // The header is projected once: its label owns one display occurrence in both documents.
            const auto count = [](const SemanticDocument& document, SemanticRole role)
            { return std::ranges::count(document.Elements(), role, &SemanticElement::role); };
            Require(count(*literal, SemanticRole::Callout) == count(*reference, SemanticRole::Callout) &&
                        count(*literal, SemanticRole::Disclosure) == count(*reference, SemanticRole::Disclosure),
                    "the literal body keeps the callout structure");
            for (std::size_t index = 0u; index < literal->Elements().size(); ++index)
                if (literal->Elements()[index].role == SemanticRole::Callout || literal->Elements()[index].role == SemanticRole::Disclosure)
                    Require(literal->Elements()[index].name == reference->Elements()[index].name, "callout accessible names are unchanged");
            // The literal body is styled as code, like any unsupported inline HTML leaf.
            const auto offset = literal->Map().Display().find(body);
            const auto runs   = literal->Runs();
            const auto run    = std::ranges::find_if(runs, [&](const auto& item) { return item.start <= offset && offset < item.start + item.length; });
            Require(run != runs.end() && (run->flags & Code) != 0u, "the literal HTML body keeps its code style");
            // Both map directions resolve the body to its own source.
            const auto source = pair.literal.find(body);
            Require(literal->Map().ToDisplay(source) == offset && literal->Map().ToSource(offset) == source &&
                        literal->Map().ToSource(offset + body.size(), MappingAffinity::Trailing) == source + body.size(),
                    "the literal body maps to its own source in both directions");
        }
    // Valid native HTML in a callout body, and HTML in the header, keep their existing projections.
    Require(display(L">[!tip]\n<s>x</s>", MarkdownProfile::RichMarkdown)->Map().Display() ==
                TextCopy(display(L">[!tip]\nx", MarkdownProfile::RichMarkdown)->Map().Display()),
            "valid native HTML in a callout body projects its text");
    static_cast<void>(display(L"> <s>", MarkdownProfile::RichMarkdown));
    static_cast<void>(display(L">[!tip] <s>\n<s>", MarkdownProfile::RichMarkdown));
}
namespace
{
// W7.1 review: a malformed semantic map must fail the contract in every configuration, on the incremental copy path too.
// The seam drops the last display span of the second (incremental) publication, leaving the display partition short.
__declspec(noinline) void SemanticMapDefectOrigin()
{
    using namespace DxUi::RichText;
    MarkdownParser parser;
    SemanticBuilder builder;
    const auto build = [&](std::wstring_view text, std::uint64_t revision)
    {
        parser.Begin(text, revision, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        builder.Begin(parser.Published());
        while (builder.HasPendingPreparation())
            builder.Advance(4096u);
    };
    build(L"# Head\n\nSome *text* here.\n\nLast paragraph.\n", 1u);
    Detail::testSemanticMapDefect = 1u;
    build(L"# Head\n\nSome *text* hereX.\n\nLast paragraph.\n", 2u);
    std::exit(9); // A defect that publishes must fail the child oracle.
}
[[maybe_unused]] const bool registeredSemanticMapDefect = DxUiFailureTests::RegisterFatalChildCase({L"semantic-map-defect",
                                                                                                    "SemanticMapDefectOrigin",
                                                                                                    SemanticMapDefectOrigin,
                                                                                                    DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                    true,
                                                                                                    static_cast<std::uint32_t>(E_UNEXPECTED)});
} // namespace
void TestSemanticProjectionMalformedMapIsFatal()
{
    Require(DxUiFailureTests::ExpectFatalChild(L"semantic-map-defect"),
            "a malformed incremental semantic map is a fatal contract failure in every configuration");
}
namespace
{
// W7.1 (API revision 6): reading a parse's records or source out of range, and slicing across top-level blocks with
// SliceInBlock, are contract failures (E_BOUNDS) in every configuration.
std::shared_ptr<const DxUi::RichText::MarkdownSyntax> ParseForRecordBounds(std::wstring_view text)
{
    using namespace DxUi::RichText;
    MarkdownParser parser;
    parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    return parser.Published();
}
__declspec(noinline) void RecordSequencePastEndOrigin()
{
    const auto syntax = ParseForRecordBounds(L"a\n\nb\n");
    const auto nodes  = syntax->Nodes();
    static_cast<void>(nodes[nodes.size()].block.kind);
    std::exit(9);
}
__declspec(noinline) void TextSequencePastEndOrigin()
{
    const auto syntax = ParseForRecordBounds(L"a\n\nb\n");
    const auto source = syntax->Source();
    static_cast<void>(source[source.size()]);
    std::exit(9);
}
__declspec(noinline) void SliceInBlockAcrossBlocksOrigin()
{
    const auto syntax = ParseForRecordBounds(L"a\n\nb\n");
    static_cast<void>(syntax->SliceInBlock({0u, syntax->Source().size()}));
    std::exit(9);
}
[[maybe_unused]] const bool registeredRecordSequencePastEnd    = DxUiFailureTests::RegisterFatalChildCase({L"record-sequence-past-end",
                                                                                                           "RecordSequencePastEndOrigin",
                                                                                                           RecordSequencePastEndOrigin,
                                                                                                           DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                           true,
                                                                                                           static_cast<std::uint32_t>(E_BOUNDS)});
[[maybe_unused]] const bool registeredTextSequencePastEnd      = DxUiFailureTests::RegisterFatalChildCase({L"text-sequence-past-end",
                                                                                                           "TextSequencePastEndOrigin",
                                                                                                           TextSequencePastEndOrigin,
                                                                                                           DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                           true,
                                                                                                           static_cast<std::uint32_t>(E_BOUNDS)});
[[maybe_unused]] const bool registeredSliceInBlockAcrossBlocks = DxUiFailureTests::RegisterFatalChildCase({L"slice-in-block-across-blocks",
                                                                                                           "SliceInBlockAcrossBlocksOrigin",
                                                                                                           SliceInBlockAcrossBlocksOrigin,
                                                                                                           DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                           true,
                                                                                                           static_cast<std::uint32_t>(E_BOUNDS)});
} // namespace
void TestMarkdownRecordReadsOutOfRangeAreFatal()
{
    Require(DxUiFailureTests::ExpectFatalChild(L"record-sequence-past-end"), "a record read at size() is a fatal contract failure");
    Require(DxUiFailureTests::ExpectFatalChild(L"text-sequence-past-end"), "a source unit read at size() is a fatal contract failure");
    Require(DxUiFailureTests::ExpectFatalChild(L"slice-in-block-across-blocks"), "SliceInBlock across top-level blocks is a fatal contract failure");
}
// W7.1: a sequence returns each record as a plain T by value. Taking the address of an element read by index does not
// compile (it is a prvalue), and the element type is exactly T: this compiler (MSVC 14.52) does not extend the lifetime of a
// temporary when a reference binds to a member that lives in a base class subobject, so a derived element type (a wrapper
// refusing operator&, tried and rejected in W7.1) makes `const auto& block = nodes[i].block;` dangle.
namespace RecordValueChecks
{
using namespace DxUi::RichText;
template <class Sequence>
concept ElementAddressTakeable = requires(const Sequence& records) { &records[0u]; } || requires(const Sequence& records) { &records.front(); };
template <class T> constexpr bool Checked()
{
    using Sequence = RecordSequence<T>;
    // Exactly T from operator[], front, back, the iterator's operator* and operator[], and so for a range-for element.
    static_assert(std::is_same_v<decltype(std::declval<const Sequence&>()[0u]), T> && std::is_same_v<decltype(std::declval<const Sequence&>().front()), T> &&
                  std::is_same_v<decltype(std::declval<const Sequence&>().back()), T>);
    static_assert(std::is_same_v<decltype(*std::declval<typename Sequence::iterator>()), T> &&
                  std::is_same_v<decltype(std::declval<typename Sequence::iterator>()[0]), T>);
    static_assert(std::is_same_v<std::ranges::range_reference_t<Sequence>, T> && std::is_same_v<std::ranges::range_value_t<Sequence>, T>);
    // The address of an element read by index does not compile. This compiler (MSVC 14.52) accepts &*iterator on a
    // prvalue as a nonstandard extension, so that form is not asserted: like a range-for element's address, it dangles.
    static_assert(! ElementAddressTakeable<Sequence>);
    return true;
}
static_assert(Checked<MarkdownBlock>() && Checked<MarkdownDiagnostic>() && Checked<MarkdownInline>() && Checked<MarkdownFootnoteReference>() &&
              Checked<MarkdownFootnote>() && Checked<MarkdownContentLine>() && Checked<MarkdownEmptyLine>() && Checked<MarkdownNode>() &&
              Checked<MarkdownLexeme>() && Checked<std::size_t>());
// The semantic publication's sequences (commit 4): the same checks, and each accessor returns the checked sequence.
static_assert(Checked<SemanticElement>() && Checked<SemanticParagraph>() && Checked<SemanticHeading>() && Checked<SemanticNavigation>() &&
              Checked<SemanticDiagnostic>() && Checked<StyleRun>() && Checked<DisplaySpan>());
static_assert(std::is_same_v<decltype(std::declval<const SemanticDocument&>().Elements()), RecordSequence<SemanticElement>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().Paragraphs()), RecordSequence<SemanticParagraph>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().Headings()), RecordSequence<SemanticHeading>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().Navigation()), RecordSequence<SemanticNavigation>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().Diagnostics()), RecordSequence<SemanticDiagnostic>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().Runs()), RecordSequence<StyleRun>> &&
              std::is_same_v<decltype(std::declval<const SemanticDocument&>().SourceRuns()), RecordSequence<StyleRun>> &&
              std::is_same_v<decltype(std::declval<const SemanticDisplayMap&>().Spans()), RecordSequence<DisplaySpan>>);
} // namespace RecordValueChecks
// W7.1: the ways a consumer binds references to members of returned records keep working, read after the full expression
// that produced the record has ended. Under ASan a change of the element type that ends the temporary early fails here
// (stack-use-after-scope); without ASan the values are still compared with copies.
void TestMarkdownRecordMemberReferencesOutliveTheExpression()
{
    using namespace DxUi::RichText;
    const auto syntax = ParseForRecordBounds(L"# Title\n\n- one\n- two\n\n```\ncode\nmore\n```\n\nsome *text*\n");
    const auto nodes  = syntax->Nodes();
    std::size_t fence = MarkdownNoNode;
    for (std::size_t index = 0u; index < nodes.size(); ++index)
        if (nodes[index].block.kind == MarkdownBlockKind::FencedCode)
            fence = index;
    Require(fence != MarkdownNoNode, "the document has a fence");
    const MarkdownNode copy = nodes[fence];
    // A reference to a member, and to a nested member, of an indexed element.
    const auto& block   = nodes[fence].block;
    const auto& content = nodes[fence].block.content;
    const auto& lines   = nodes[fence].lines;
    // Through an iterator: a member of the dereferenced element.
    const auto at       = nodes.begin() + static_cast<std::ptrdiff_t>(fence);
    const auto& through = (*at).block.source;
    Require(block.kind == copy.block.kind && block.source == copy.block.source && content == copy.block.content && through == copy.block.source &&
                lines.size() == copy.lines.size(),
            "references to members of returned records read the record after its full expression");
    // A range-for over a member sequence of a temporary element.
    std::size_t count{}, units{};
    for (const auto& line : nodes[fence].lines)
    {
        Require(line.source == copy.lines[count].source, "a range-for over a temporary element's line sequence reads its lines");
        units += line.source.last - line.source.first;
        ++count;
    }
    Require(count == copy.lines.size() && count == 2u && units > 0u, "the loop visits every line of the fence");
    // The same for an inline's view: it borrows from the parse, not from the record.
    const auto inlines = syntax->Inlines();
    for (std::size_t index = 0u; index < inlines.size(); ++index)
        if (inlines[index].kind == MarkdownInlineKind::Text)
        {
            const auto& value = inlines[index].value;
            Require(value == std::wstring(inlines[index].value), "an inline's value view outlives its record");
        }
}
namespace
{
// W7.1 (commit 4): a semantic publication's records, display units, display ranges and spans read out of range are
// contract failures (E_BOUNDS) in every configuration.
std::shared_ptr<const DxUi::RichText::SemanticDocument> BuildForRecordBounds(std::wstring_view text)
{
    DxUi::RichText::SemanticBuilder builder;
    return SemanticProjectionTests::CompleteBuild(builder, ParseForRecordBounds(text), 4096u);
}
__declspec(noinline) void SemanticElementPastEndOrigin()
{
    const auto document = BuildForRecordBounds(L"# a\n\nb [c](/d)\n");
    const auto elements = document->Elements();
    static_cast<void>(elements[elements.size()].role);
    std::exit(9);
}
__declspec(noinline) void DisplayUnitPastEndOrigin()
{
    const auto document = BuildForRecordBounds(L"# a\n\nb\n");
    static_cast<void>(document->Map().DisplayUnitAt(document->Map().DisplayLength()));
    std::exit(9);
}
__declspec(noinline) void DisplayTextPastEndOrigin()
{
    const auto document = BuildForRecordBounds(L"# a\n\nb\n");
    std::wstring buffer(0u, L' ');
    static_cast<void>(document->Map().DisplayText({0u, document->Map().DisplayLength() + 1u}, buffer));
    std::exit(9);
}
__declspec(noinline) void DisplaySpanPastEndOrigin()
{
    const auto document = BuildForRecordBounds(L"# a\n\nb\n");
    const auto spans    = document->Map().Spans();
    static_cast<void>(spans[spans.size()].kind);
    std::exit(9);
}
[[maybe_unused]] const bool registeredSemanticElementPastEnd = DxUiFailureTests::RegisterFatalChildCase({L"semantic-element-past-end",
                                                                                                         "SemanticElementPastEndOrigin",
                                                                                                         SemanticElementPastEndOrigin,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_BOUNDS)});
[[maybe_unused]] const bool registeredDisplayUnitPastEnd     = DxUiFailureTests::RegisterFatalChildCase({L"display-unit-past-end",
                                                                                                         "DisplayUnitPastEndOrigin",
                                                                                                         DisplayUnitPastEndOrigin,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_BOUNDS)});
[[maybe_unused]] const bool registeredDisplayTextPastEnd     = DxUiFailureTests::RegisterFatalChildCase({L"display-text-past-end",
                                                                                                         "DisplayTextPastEndOrigin",
                                                                                                         DisplayTextPastEndOrigin,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_BOUNDS)});
[[maybe_unused]] const bool registeredDisplaySpanPastEnd     = DxUiFailureTests::RegisterFatalChildCase({L"display-span-past-end",
                                                                                                         "DisplaySpanPastEndOrigin",
                                                                                                         DisplaySpanPastEndOrigin,
                                                                                                         DxUiFailureTests::FatalFaultClass::ContractViolation,
                                                                                                         true,
                                                                                                         static_cast<std::uint32_t>(E_BOUNDS)});
} // namespace
void TestSemanticRecordReadsOutOfRangeAreFatal()
{
    Require(DxUiFailureTests::ExpectFatalChild(L"semantic-element-past-end"), "an element read at size() is a fatal contract failure");
    Require(DxUiFailureTests::ExpectFatalChild(L"display-unit-past-end"), "a display unit read at DisplayLength() is a fatal contract failure");
    Require(DxUiFailureTests::ExpectFatalChild(L"display-text-past-end"), "a display range past DisplayLength() is a fatal contract failure");
    Require(DxUiFailureTests::ExpectFatalChild(L"display-span-past-end"), "a span read at size() is a fatal contract failure");
}
// W7.1 (commit 4): references bound to members of a semantic publication's records, and the views they carry, are read
// after the full expression that produced the record; under ASan an element type that ends the temporary early fails here.
// A semantic record has no member sequence, so there is no range-for over one.
void TestSemanticRecordMemberReferencesOutliveTheExpression()
{
    using namespace DxUi::RichText;
    const auto document = BuildForRecordBounds(L"# Title\n\nsome [link](/target \"hint\") text\n\n## Second\n");
    Require(document != nullptr, "the document builds");
    const auto elements = document->Elements();
    std::size_t link    = MarkdownNoNode;
    for (std::size_t index = 0u; index < elements.size(); ++index)
        if (elements[index].role == SemanticRole::Link)
            link = index;
    Require(link != MarkdownNoNode, "the document has a link");
    const SemanticElement copy = elements[link];
    const auto& display        = elements[link].display;
    const auto& destination    = elements[link].destination;
    const auto& title          = elements[link].title;
    const auto at              = elements.begin() + static_cast<std::ptrdiff_t>(link);
    const auto& through        = (*at).source;
    Require(display == copy.display && destination == copy.destination && destination == L"/target" && title == L"hint" && through == copy.source,
            "references to members of returned elements read the element after its full expression");
    const auto headings = document->Headings();
    Require(headings.size() == 2u, "the document has two headings");
    const auto& slug = headings[1u].slug;
    const auto& name = headings[1u].name;
    Require(slug == std::wstring(headings[1u].slug) && name == L"Second", "a heading's views outlive its record");
    const auto spans  = document->Map().Spans();
    const auto& first = spans[0u].display;
    Require(first == spans.front().display && first.first == 0u, "a reference to a span member outlives the span");
    const auto runs = document->Runs();
    const auto& run = runs[0u].length;
    Require(run == runs.front().length && run > 0u, "a reference to a run member outlives the run");
    std::wstring buffer(0u, L' ');
    const auto text = document->Map().DisplayText(copy.display, buffer);
    Require(text == L"link" && document->Map().DisplayUnitAt(copy.display.first) == L'l', "a copied element's display range reads its text");
}
// W7.1: every range a parse publishes as a node's (other than the document's), an inline's, a content line's or a lexeme's
// own lies inside one top-level block, so SliceInBlock reads it, and gives what Slice(range, buffer) gives; an empty range is
// accepted at every offset. The documents cover the constructs whose ranges are widest: loose lists with blank lines, quotes
// with lazy continuation, fences with blank lines, tables, footnote and reference definitions, front matter, HTML blocks, and
// a source-region parse whose region node spans what would otherwise be several blocks.
void TestMarkdownSliceInBlockCoversEveryOwnRange()
{
    using namespace DxUi::RichText;
    const auto check = [](const MarkdownSyntax& syntax)
    {
        const auto source = syntax.Source();
        std::wstring buffer(0u, L' ');
        for (std::size_t at = 0u; at <= source.size(); ++at)
            Require(syntax.SliceInBlock({at, at}).empty(), "an empty range is accepted at every offset");
        const auto same  = [&](MarkdownRange range) { return syntax.SliceInBlock(range) == syntax.Slice(range, buffer); };
        const auto nodes = syntax.Nodes();
        for (std::size_t index = 1u; index < nodes.size(); ++index)
        {
            const auto& node = nodes[index];
            Require(same(node.block.source) && same(node.block.content) && same(node.block.info) && same(node.label) && same(node.destination) &&
                        same(node.title),
                    "a node's own ranges lie in one top-level block");
            for (const auto& line : node.lines)
                Require(same(line.source), "a content line lies in one top-level block");
        }
        for (const auto& item : syntax.Inlines())
            Require(same(item.source), "an inline lies in one top-level block");
        for (const auto& lexeme : syntax.Lexemes())
            Require(same(lexeme.source), "a lexeme lies in one top-level block");
        // The root partition covers every unit once, in order.
        std::size_t covered{};
        for (const auto& block : syntax.Blocks())
        {
            Require(block.source.first == covered && block.source.last >= block.source.first, "root blocks partition the source");
            covered = block.source.last;
        }
        Require(covered == source.size(), "root blocks cover the source");
    };
    constexpr std::wstring_view documents[] = {
        L"- a\n\n- b\n\n  c\n\n  - d\n\n    e\n\nafter\n",
        L"> quote\nlazy continuation\n> more\n\n> second\n",
        L"```\ncode\n\n\nmore code\n```\n\ntext\n",
        L"| a | b |\n|---|---|\n| 1 | 2 |\n| 3 | 4 |\n\ntext\n",
        L"Text[^n] and [link][r].\n\n[^n]: note\n\n    continued note\n\n[r]: /url \"title\"\n",
        L"---\ntitle: x\n---\n\n# Heading\n\n<div>\nhtml\n\n</div>\n\nend\n",
        L"1. one\n2. two\n\n   para\n\n3. three\n",
    };
    for (const auto text : documents)
    {
        const auto syntax = ParseForRecordBounds(text);
        Require(syntax != nullptr, "the document parses");
        check(*syntax);
    }
    // A source region spanning what would otherwise be several top-level blocks is one root block.
    const std::wstring text = L"before\n\n> quote\n\n- item\n\n  more\n\nafter\n";
    Document model{text};
    MarkdownParser parser;
    const auto regionFirst = text.find(L"> quote"), regionLast = text.find(L"after");
    parser.BeginSourceRegion(model.Snapshot(), model.Revision(), MarkdownSourceRegion{{regionFirst, regionLast}, 7u}, MarkdownProfile::RichMarkdown);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    const auto region = parser.Published();
    Require(region != nullptr && region->SourceRegionNode() != MarkdownNoNode, "the source region parses");
    const auto regionNode = region->Nodes()[region->SourceRegionNode()];
    Require(regionNode.block.kind == MarkdownBlockKind::SourceEditor &&
                regionNode.block.source.last - regionNode.block.source.first >= regionLast - regionFirst,
            "the region node holds the whole region");
    check(*region);
}
// W7.1: the revision-5 shapes the equality oracles compare read every value a parse and a semantic publication publish.
// Field by field, each flattened twin holds the revision-5 form of its public field: the same type, an owned string for a
// string view, a vector for a record sequence. A public record that is an aggregate also has exactly as many fields as its
// twin, so a field added without a twin fails to compile here; the values are compared one by one besides.
namespace Revision5FieldChecks
{
using namespace DxUi::RichText;
template <class Shape, class Record> inline constexpr bool Twin                  = std::is_same_v<Shape, Record>;
template <class T> inline constexpr bool Twin<std::vector<T>, RecordSequence<T>> = true;
template <> inline constexpr bool Twin<std::wstring, std::wstring_view>          = true;
// Converts to any field type, for counting an aggregate's fields by brace initialization.
struct AnyField
{
    template <class T> operator T() const;
};
template <class T, class... Fields> consteval std::size_t FieldCount()
{
    if constexpr (requires { T{Fields{}..., AnyField{}}; })
        return FieldCount<T, Fields..., AnyField>();
    else
        return sizeof...(Fields);
}
using N = Revision5Shapes::Node;
using I = Revision5Shapes::Inline;
using F = Revision5Shapes::Footnote;
using E = Revision5Shapes::Element;
using H = Revision5Shapes::Heading;
static_assert(Twin<decltype(N::block), decltype(MarkdownNode::block)> && Twin<decltype(N::identity), decltype(MarkdownNode::identity)> &&
                  Twin<decltype(N::parent), decltype(MarkdownNode::parent)> && Twin<decltype(N::firstChild), decltype(MarkdownNode::firstChild)> &&
                  Twin<decltype(N::nextSibling), decltype(MarkdownNode::nextSibling)> && Twin<decltype(N::lines), decltype(MarkdownNode::lines)> &&
                  Twin<decltype(N::label), decltype(MarkdownNode::label)> && Twin<decltype(N::destination), decltype(MarkdownNode::destination)> &&
                  Twin<decltype(N::title), decltype(MarkdownNode::title)> && Twin<decltype(N::listStart), decltype(MarkdownNode::listStart)> &&
                  Twin<decltype(N::contentIndent), decltype(MarkdownNode::contentIndent)> && Twin<decltype(N::htmlType), decltype(MarkdownNode::htmlType)> &&
                  Twin<decltype(N::listMarker), decltype(MarkdownNode::listMarker)> && Twin<decltype(N::tight), decltype(MarkdownNode::tight)> &&
                  Twin<decltype(N::firstInline), decltype(MarkdownNode::firstInline)> && Twin<decltype(N::alignment), decltype(MarkdownNode::alignment)> &&
                  Twin<decltype(N::task), decltype(MarkdownNode::task)> && Twin<decltype(N::tableHeader), decltype(MarkdownNode::tableHeader)> &&
                  Twin<decltype(N::frontMatterKind), decltype(MarkdownNode::frontMatterKind)>,
              "every MarkdownNode field has its revision-5 twin");
static_assert(FieldCount<MarkdownNode>() == 19u && FieldCount<N>() == 19u, "MarkdownNode has no field without a twin");
static_assert(Twin<decltype(I::kind), decltype(MarkdownInline::kind)> && Twin<decltype(I::source), decltype(MarkdownInline::source)> &&
                  Twin<decltype(I::firstChild), decltype(MarkdownInline::firstChild)> &&
                  Twin<decltype(I::nextSibling), decltype(MarkdownInline::nextSibling)> && Twin<decltype(I::value), decltype(MarkdownInline::value)> &&
                  Twin<decltype(I::destination), decltype(MarkdownInline::destination)> && Twin<decltype(I::title), decltype(MarkdownInline::title)> &&
                  Twin<decltype(I::filteredHtmlOpeners), decltype(MarkdownInline::filteredHtmlOpeners)> &&
                  Twin<decltype(I::wiki), decltype(MarkdownInline::wiki)>,
              "every MarkdownInline field has its revision-5 twin");
static_assert(FieldCount<MarkdownInline>() == 9u && FieldCount<I>() == 9u, "MarkdownInline has no field without a twin");
static_assert(Twin<decltype(F::label), decltype(MarkdownFootnote::label)> && Twin<decltype(F::definition), decltype(MarkdownFootnote::definition)> &&
                  Twin<decltype(F::ordinal), decltype(MarkdownFootnote::ordinal)> && Twin<decltype(F::references), decltype(MarkdownFootnote::references)>,
              "every MarkdownFootnote field has its revision-5 twin");
static_assert(FieldCount<MarkdownFootnote>() == 4u && FieldCount<F>() == 4u, "MarkdownFootnote has no field without a twin");
static_assert(Twin<decltype(E::role), decltype(SemanticElement::role)> && Twin<decltype(E::source), decltype(SemanticElement::source)> &&
                  Twin<decltype(E::display), decltype(SemanticElement::display)> && Twin<decltype(E::taskMarker), decltype(SemanticElement::taskMarker)> &&
                  Twin<decltype(E::parent), decltype(SemanticElement::parent)> && Twin<decltype(E::firstChild), decltype(SemanticElement::firstChild)> &&
                  Twin<decltype(E::nextSibling), decltype(SemanticElement::nextSibling)> &&
                  Twin<decltype(E::blockIdentity), decltype(SemanticElement::blockIdentity)> &&
                  Twin<decltype(E::syntaxNode), decltype(SemanticElement::syntaxNode)> && Twin<decltype(E::heading), decltype(SemanticElement::heading)> &&
                  Twin<decltype(E::task), decltype(SemanticElement::task)> && Twin<decltype(E::alignment), decltype(SemanticElement::alignment)> &&
                  Twin<decltype(E::tableHeader), decltype(SemanticElement::tableHeader)> &&
                  Twin<decltype(E::nativeHtml), decltype(SemanticElement::nativeHtml)> && Twin<decltype(E::wiki), decltype(SemanticElement::wiki)> &&
                  Twin<decltype(E::disclosureExpanded), decltype(SemanticElement::disclosureExpanded)> &&
                  Twin<decltype(E::calloutTone), decltype(SemanticElement::calloutTone)> && Twin<decltype(E::rows), decltype(SemanticElement::rows)> &&
                  Twin<decltype(E::columns), decltype(SemanticElement::columns)> && Twin<decltype(E::imageWidth), decltype(SemanticElement::imageWidth)> &&
                  Twin<decltype(E::imageHeight), decltype(SemanticElement::imageHeight)> && Twin<decltype(E::name), decltype(SemanticElement::name)> &&
                  Twin<decltype(E::destination), decltype(SemanticElement::destination)> && Twin<decltype(E::title), decltype(SemanticElement::title)>,
              "every SemanticElement field has its revision-5 twin");
static_assert(Twin<decltype(H::element), decltype(SemanticHeading::element)> && Twin<decltype(H::level), decltype(SemanticHeading::level)> &&
                  Twin<decltype(H::source), decltype(SemanticHeading::source)> && Twin<decltype(H::target), decltype(SemanticHeading::target)> &&
                  Twin<decltype(H::name), decltype(SemanticHeading::name)> && Twin<decltype(H::slug), decltype(SemanticHeading::slug)>,
              "every SemanticHeading field has its revision-5 twin");
static_assert(FieldCount<SemanticElement>() == 24u && FieldCount<E>() == 24u, "SemanticElement has no field without a twin");
static_assert(FieldCount<SemanticHeading>() == 6u && FieldCount<H>() == 6u, "SemanticHeading has no field without a twin");
} // namespace Revision5FieldChecks
void TestRevision5ShapesReadEveryPublishedValue()
{
    using namespace DxUi::RichText;
    MarkdownParser parser;
    parser.Begin(SemanticProjectionTests::RichBase() + L"\n[^n]: note with [^n] reference\n\nText[^n] and <b>html</b>.\n", 1u, MarkdownProfile::RichMarkdown);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    const auto syntax = parser.Published();
    Require(syntax != nullptr, "the shape document parses");
    const auto flat = Revision5Shapes::Flatten(*syntax);
    Require(syntax->Source().Equals(flat.source) && flat.nodes.size() == syntax->Nodes().size() && flat.inlines.size() == syntax->Inlines().size() &&
                flat.lexemes.size() == syntax->Lexemes().size() && flat.blocks.size() == syntax->Blocks().size() &&
                flat.emptyLines.size() == syntax->EmptyLines().size() && flat.diagnostics.size() == syntax->Diagnostics().size() &&
                flat.footnotes.size() == syntax->Footnotes().size() && flat.footnoteReferences.size() == syntax->FootnoteReferences().size(),
            "the flattened syntax holds every record");
    Require(! syntax->Footnotes().empty(), "the shape document has footnotes");
    for (std::size_t index = 0u; index < flat.nodes.size(); ++index)
    {
        const auto& a = flat.nodes[index];
        const auto& b = syntax->Nodes()[index];
        Require(a.block.source == b.block.source && a.block.kind == b.block.kind && a.identity == b.identity && a.parent == b.parent &&
                    a.firstChild == b.firstChild && a.nextSibling == b.nextSibling && a.lines.size() == b.lines.size() && a.firstInline == b.firstInline &&
                    a.label == b.label && a.destination == b.destination && a.title == b.title,
                "a flattened node reads its node");
    }
    for (std::size_t index = 0u; index < flat.inlines.size(); ++index)
    {
        const auto& a = flat.inlines[index];
        const auto& b = syntax->Inlines()[index];
        Require(a.kind == b.kind && a.source == b.source && a.value == b.value && a.destination == b.destination && a.title == b.title &&
                    std::ranges::equal(a.filteredHtmlOpeners, b.filteredHtmlOpeners) && a.firstChild == b.firstChild && a.nextSibling == b.nextSibling &&
                    a.wiki == b.wiki,
                "a flattened inline reads its inline");
    }
    for (std::size_t index = 0u; index < flat.lexemes.size(); ++index)
        Require(flat.lexemeValues[index] == syntax->LexemeValue(index), "a flattened lexeme carries its value");
    SemanticBuilder builder;
    const auto document = SemanticProjectionTests::CompleteBuild(builder, syntax, 4096u);
    Require(document != nullptr, "the shape document builds");
    const auto shape = Revision5Shapes::Flatten(*document);
    Require(shape.display == document->Map().Display() && shape.spans.size() == document->Map().Spans().size() &&
                shape.runs.size() == document->Runs().size() && shape.sourceRuns.size() == document->SourceRuns().size() &&
                shape.elements.size() == document->Elements().size() && shape.paragraphs.size() == document->Paragraphs().size() &&
                shape.headings.size() == document->Headings().size() && shape.navigation.size() == document->Navigation().size() &&
                shape.diagnostics.size() == document->Diagnostics().size(),
            "the flattened publication holds every record");
    for (std::size_t index = 0u; index < shape.elements.size(); ++index)
    {
        const auto& a = shape.elements[index];
        const auto& b = document->Elements()[index];
        Require(a.role == b.role && a.source == b.source && a.display == b.display && a.parent == b.parent && a.firstChild == b.firstChild &&
                    a.nextSibling == b.nextSibling && a.syntaxNode == b.syntaxNode && a.blockIdentity == b.blockIdentity && a.name == b.name &&
                    a.destination == b.destination && a.title == b.title && a.rows == b.rows && a.columns == b.columns && a.calloutTone == b.calloutTone,
                "a flattened element reads its element");
    }
    // The digest sees a change of one unit of one string.
    auto changed = shape;
    Require(! changed.elements.empty(), "the shape document has elements");
    changed.elements.back().name += L'x';
    Require(Revision5Shapes::Hash(changed) != Revision5Shapes::Hash(shape) && Revision5Shapes::Hash(*document) == Revision5Shapes::Hash(shape),
            "the digest covers element names and reproduces itself");
}
void TestRichPaperCitationFigureAndSectionNote()
{
    using namespace DxUi::RichText;
    constexpr std::wstring_view source = L"## Findings\n\nSee \\ref:{fig:trace} for @maier_2025 and [@maier_2025].[^1]\n\n"
                                         L"![Vector trace \\label{fig:trace}](<trace.svg>)\n\n"
                                         L"> [!NOTE]\n> Repeat it.\n\n> [!INFO]\n> Record it.\n\n"
                                         L"> [!WARNING]\n> Watch it.\n\n> [!STOP]\n> End the trial.\n\n"
                                         L"## Discussion\n\n`@maier_2025` is literal, as is \\@maier_2025.\n\n[^1]: The note belongs to Findings.\n";
    const auto syntax                  = RichSemanticDocumentTests::Parse(source, MarkdownProfile::RichMarkdown);
    auto heading                       = std::make_shared<PaperHeading>();
    heading->citationStyle             = PaperCitationStyle::Apa;
    heading->appendReferences          = true;
    heading->references                = std::make_shared<const std::vector<PaperReference>>(
        std::initializer_list<PaperReference>{{L"maier_2025", L"Maier", L"2025", L"Maier, K. (2025). Vector traces."}});
    SemanticBuilder builder;
    builder.SetPaperHeading(heading);
    builder.Begin(syntax);
    const auto result  = RichSemanticDocumentTests::Complete(builder, *syntax);
    const auto display = result->Map().Display();
    Require(display.find(L"See Figure 1 for Maier (2025) and (Maier, 2025).") != display.npos && display.find(L"Figure 1. Vector trace") != display.npos &&
                display.find(L"Maier, K. (2025). Vector traces.") != display.npos,
            "manuscript projections render either citation form, a numbered figure and one bibliography entry");
    Require(display.find(L"The note belongs to Findings.") < display.find(L"Discussion") &&
                display.find(L"@maier_2025 is literal, as is @maier_2025.") != display.npos,
            "section footnotes and escaped or code citation literals retain their semantic ownership");
    const auto elements = result->Elements();
    const auto link     = std::ranges::find(elements, std::wstring_view(L"Figure 1"), &SemanticElement::name);
    const auto image    = std::ranges::find(elements, SemanticRole::Image, &SemanticElement::role);
    Require(link != elements.end() && image != elements.end() && image->name == L"Vector trace" &&
                result->NavigationTarget(static_cast<std::size_t>(link - elements.begin())) == image->source,
            "the cross-reference navigates to the exact authored figure span");
    std::vector<CalloutTone> tones;
    for (const auto& element : elements)
        if (element.role == SemanticRole::Callout)
            tones.push_back(element.calloutTone);
    Require(tones == std::vector{CalloutTone::Note, CalloutTone::Information, CalloutTone::Warning, CalloutTone::Stop} &&
                display.find(L"\u24d8 Information") != display.npos,
            "retained callout elements carry the four statuses in source order");
    RichSemanticDocumentTests::CheckGraph(*result);

    // An abbreviation in the text node of a citation or a figure reference, or in a text sibling joined to it, is an
    // element like any other; the key of a reference is never one. The surrogate pair beside a citation is a guard.
    constexpr std::wstring_view mixed =
        L"## Findings\n\nThe HTML format [@maier_2025] in \\ref:{fig:trace} is HTML too, \U0001F600@maier_2025 agrees.\n\n"
        L"Cited [@HTML] with [@absent], HTML again \\& then HTML last.\n\n![Vector trace \\label{fig:trace}](<trace.svg>)\n\n*[HTML]: Hyper Text\n";
    heading             = std::make_shared<PaperHeading>(*heading);
    heading->references = std::make_shared<const std::vector<PaperReference>>(
        std::initializer_list<PaperReference>{{L"HTML", L"Standard", L"2024", L"Standard (2024)."}, {L"maier_2025", L"Maier", L"2025", L"Maier (2025)."}});
    MarkdownParser parser;
    parser.Begin(mixed, 2u, MarkdownProfile::RichMarkdown, MarkdownExtensions::RichAll | MarkdownExtensions::Abbreviations);
    while (parser.HasPendingPreparation())
        parser.Advance(4096u);
    const auto mixedSyntax = parser.Published();
    builder.SetPaperHeading(heading);
    builder.Begin(mixedSyntax);
    const auto mixedResult  = RichSemanticDocumentTests::Complete(builder, *mixedSyntax);
    const auto mixedDisplay = mixedResult->Map().Display();
    Require(mixedDisplay.find(L"The HTML format (Maier, 2025) in Figure 1 is HTML too, \U0001F600Maier (2025) agrees.") != mixedDisplay.npos &&
                mixedDisplay.find(L"Cited (Standard, 2024) with [@absent], HTML again & then HTML last.") != mixedDisplay.npos,
            "text with an abbreviation keeps its citations, its figure reference and a whole surrogate pair");
    std::vector<std::size_t> abbreviated(0u);
    for (const auto& element : mixedResult->Elements())
        if (element.role == SemanticRole::Abbreviation)
        {
            Require(element.name == L"HTML" && element.title == L"Hyper Text", "an abbreviation beside a citation has its authored expansion");
            abbreviated.push_back(element.source.first);
        }
    RichSemanticDocumentTests::CheckGraph(*mixedResult);

    // A long manuscript paragraph yields like other matched text, whether or not abbreviations are enabled.
    std::wstring lengthy(0u, L' ');
    while (lengthy.size() < 32768u)
        lengthy.append(L"open [bracket and @maier_2025 cited, ");
    lengthy.append(L"end.\n");
    const auto lengthySyntax = RichSemanticDocumentTests::Parse(lengthy, MarkdownProfile::RichMarkdown);
    builder.Begin(lengthySyntax);
    std::size_t turns{}, mostWritten{};
    while (builder.HasPendingPreparation())
    {
        const auto written = DxUi::Detail::Work().rich.displayUnitsWritten;
        builder.Advance(1u);
        mostWritten = (std::max)(mostWritten, static_cast<std::size_t>(DxUi::Detail::Work().rich.displayUnitsWritten - written));
        ++turns;
    }
    for (const auto first : abbreviated)
        std::cout << std::format("  paper text: abbreviation at source unit {} of {}\n", first, mixed.size());
    std::cout << std::format("  paper text: {} abbreviations; {} source units in {} steps, at most {} units written by one\n",
                             abbreviated.size(),
                             lengthy.size(),
                             turns,
                             mostWritten);
    Require(abbreviated == std::vector{mixed.find(L"HTML format"), mixed.find(L"HTML too"), mixed.find(L"HTML again"), mixed.find(L"HTML last")},
            "every standalone abbreviation in text with a citation or a figure reference is an element, and a reference key is not");
    Require(turns > lengthy.size() / 256u && mostWritten <= 512u, "matching the citations of a long paragraph yields cooperatively");
    Require(TextCopy(builder.Published()->Map().Display()).find(L"open [bracket and Maier (2025) cited, end.") != std::wstring::npos,
            "the yielded paragraph is complete");
}
namespace
{
// One editor-like pair: a persistent parser and a persistent builder, so each publication reuses the previous one.
struct BlockSharingProbe
{
    BlockSharingProbe()                                    = default;
    BlockSharingProbe(const BlockSharingProbe&)            = delete;
    BlockSharingProbe& operator=(const BlockSharingProbe&) = delete;
    BlockSharingProbe(BlockSharingProbe&&)                 = delete;
    BlockSharingProbe& operator=(BlockSharingProbe&&)      = delete;
    DxUi::RichText::MarkdownParser parser;
    DxUi::RichText::SemanticBuilder builder;
    std::uint64_t revision = 1u;
    std::shared_ptr<const DxUi::RichText::SemanticDocument> Build(const std::wstring& text)
    {
        using namespace DxUi::RichText;
        parser.Begin(text, revision++, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(1u << 20u);
        return SemanticProjectionTests::CompleteBuild(builder, parser.Published(), 1u << 20u);
    }
};
struct BlockSharing
{
    std::size_t blocks{}, shared{}, rebuilt{}, newSlugs{}, leaves{}, sharedLeaves{};
};
// Identity, not equality: every block the new publication took from the old one IS the old one's body (and slug table
// unless a renumbering replaced it); every other block is a body the old publication does not hold.
BlockSharing CountBlockSharing(const DxUi::RichText::SemanticDocument& before, const DxUi::RichText::SemanticDocument& after)
{
    using namespace DxUi::RichText;
    const auto* a = Detail::SemanticExtensionAccess::ProjectionIndex(before);
    const auto* b = Detail::SemanticExtensionAccess::ProjectionIndex(after);
    Require(a && b && b->previousIdentity == before.Identity(), "the publication names the one it took blocks from");
    std::set<const Detail::SemanticBlockBody*> old;
    for (std::size_t block = 0u; block <= a->BlockCount(); ++block)
        old.insert(a->Body(block));
    BlockSharing result;
    result.blocks     = b->BlockCount();
    const auto blocks = b->Blocks();
    for (std::size_t block = 0u; block < b->BlockCount(); ++block)
    {
        const auto from = blocks[block].reusedFrom;
        if (from != MarkdownNoNode)
        {
            Require(b->Body(block) == a->Body(from), "a block reused from the previous publication is that publication's body");
            ++result.shared;
            if (b->Slugs(block) != a->Slugs(from))
                ++result.newSlugs;
        }
        else
        {
            Require(! old.contains(b->Body(block)), "a rebuilt block is a new body");
            ++result.rebuilt;
        }
    }
    Require(b->Body(b->BlockCount()) != a->Body(a->BlockCount()), "the tail is rebuilt");
    std::set<const Detail::SemanticLeaf*> oldLeaves;
    for (std::size_t leaf = 0u; leaf < a->LeafCount(); ++leaf)
        oldLeaves.insert(a->Leaf(leaf));
    result.leaves = b->LeafCount();
    for (std::size_t leaf = 0u; leaf < b->LeafCount(); ++leaf)
        result.sharedLeaves += oldLeaves.contains(b->Leaf(leaf)) ? 1u : 0u;
    return result;
}
} // namespace
// W7.1 commit 6: after an edit, the unedited blocks of the new publication ARE the previous publication's blocks, for an
// edit in the first, a middle and the last block, a split, a merge, a deletion of whole blocks and a heading whose slug
// renumbers later headings; a held old publication still reads its old values; every publication equals a fresh build.
void TestSemanticBlocksAreSharedAcrossEdits()
{
    using namespace DxUi::RichText;
    std::wstring text;
    for (int block = 0; block < 300; ++block)
    {
        if (block == 5)
            text += L"## Intro\n\n";
        else if (block == 100 || block == 200)
            text += L"## Setup\n\n";
        else if (block % 10 == 0)
            text += std::format(L"# Part {}\n\n", block);
        else
            text += std::format(L"Paragraph {} with *some* text.\n\n", block);
    }
    BlockSharingProbe probe;
    auto previous = probe.Build(text);
    Require(previous != nullptr, "the first publication builds");
    struct Edit
    {
        const char* name;
        std::size_t maximumRebuilt, slugTables;
        std::function<void(std::wstring&)> apply;
    };
    const auto at = [](const std::wstring& value, std::wstring_view needle)
    {
        const auto found = value.find(needle);
        Require(found != std::wstring::npos, "the edit site exists");
        return found;
    };
    const Edit edits[] = {
        {"first block", 1u, 0u, [&](std::wstring& value) { value.insert(at(value, L"Part 0") + 4u, L"x"); }},
        {"middle block", 1u, 0u, [&](std::wstring& value) { value.insert(at(value, L"Paragraph 151 ") + 9u, L"y"); }},
        {"last block", 1u, 0u, [&](std::wstring& value) { value.insert(at(value, L"Paragraph 299 ") + 9u, L"z"); }},
        {"split a block", 2u, 0u, [&](std::wstring& value) { value.insert(at(value, L"Paragraph 152 with") + 13u, L"\n\nSplit "); }},
        {"merge two blocks", 1u, 0u, [&](std::wstring& value) { value.erase(at(value, L"text.\n\nParagraph 154 ") + 5u, 2u); }},
        {"delete whole blocks",
         1u,
         0u,
         [&](std::wstring& value)
    {
        const auto first = at(value, L"Paragraph 161 ");
        value.erase(first, at(value, L"Paragraph 164 ") - first);
    }},
        // Intro becomes a second "setup": the later two headings renumber (setup-1, setup-2). Only the edited block is
        // rebuilt; the two blocks whose slugs change keep their bodies and take new slug tables.
        {"slug renumbering", 1u, 2u, [&](std::wstring& value) { value.replace(at(value, L"## Intro"), 8u, L"## Setup"); }},
    };
    for (const auto& edit : edits)
    {
        edit.apply(text);
        const auto digest = Revision5Shapes::Hash(*previous);
        const auto held   = previous;
        const auto next   = probe.Build(text);
        Require(next != nullptr, "the edited publication builds");
        RichSemanticDocumentTests::CheckGraph(*next);
        const auto sharing = CountBlockSharing(*held, *next);
        std::cout << std::format("  sharing after {}: {} blocks, {} shared, {} rebuilt, {} new slug tables, {} of {} leaves shared\n",
                                 edit.name,
                                 sharing.blocks,
                                 sharing.shared,
                                 sharing.rebuilt,
                                 sharing.newSlugs,
                                 sharing.sharedLeaves,
                                 sharing.leaves);
        Require(sharing.shared + sharing.rebuilt == sharing.blocks && sharing.rebuilt <= edit.maximumRebuilt, "every unedited block is shared");
        Require(sharing.newSlugs == edit.slugTables, "only the blocks whose slugs change take new slug tables");
        // A leaf holding a block whose slug table was replaced is copied too (its entries point to the new table).
        Require(sharing.leaves - sharing.sharedLeaves <= 2u + sharing.newSlugs,
                "at most the edited leaf and one more are rebuilt, plus leaves of renumbered slugs");
        Require(Revision5Shapes::Hash(*held) == digest, "the held old publication still reads its old values");
        SemanticBuilder fresh;
        SemanticProjectionTests::CompareDocuments(*next, *SemanticProjectionTests::CompleteBuild(fresh, next->Syntax(), 1u << 20u), edit.name);
        previous = next;
    }
    // The old publications released, the last one stands alone.
    const auto last = previous;
    previous.reset();
    probe.builder.Clear();
    Require(Revision5Shapes::Hash(*last) == Revision5Shapes::Hash(*last), "a publication outlives the builder and the publications before it");
}
// W7.1 commit 6: the index stays two-level and bounded through a long session of block insertions and deletions. Every
// leaf holds at least 16 blocks unless it is the only one, so leaves <= max(1, blocks / 16) and the root rewritten per
// publication is bounded by that many entries.
void TestSemanticIndexLeavesStayBounded()
{
    using namespace DxUi::RichText;
    std::vector<std::wstring> blocks;
    for (int block = 0; block < 400; ++block)
        blocks.push_back(std::format(L"Block {} text.\n\n", block));
    SemanticProjectionTests::Random random{0x1EAF0001u};
    BlockSharingProbe probe;
    const auto join = [&]
    {
        std::wstring text;
        for (const auto& block : blocks)
            text += block;
        return text;
    };
    std::size_t maximumLeaves = 0u, maximumRoot = 0u, next = 400u;
    for (std::size_t edit = 0u; edit < 600u; ++edit)
    {
        // Phase one deletes most blocks of every leaf, phase two grows the document again, phase three mixes.
        const bool remove = edit < 200u ? random.Below(10u) < 9u : edit < 400u ? random.Below(10u) == 0u : random.Below(2u) == 0u;
        if (remove && blocks.size() > 1u)
            blocks.erase(blocks.begin() + static_cast<std::ptrdiff_t>(random.Below(blocks.size())));
        else
            blocks.insert(blocks.begin() + static_cast<std::ptrdiff_t>(random.Below(blocks.size() + 1u)), std::format(L"Inserted {} text.\n\n", next++));
        const auto document = probe.Build(join());
        Require(document != nullptr, "every session edit publishes");
        const auto* index = Detail::SemanticExtensionAccess::ProjectionIndex(*document);
        const auto count  = index->BlockCount();
        Require(index->LeafCount() <= std::max<std::size_t>(1u, count / 16u), "leaves are at most max(1, blocks / 16)");
        for (std::size_t leaf = 0u; leaf < index->LeafCount(); ++leaf)
            Require((index->LeafCount() == 1u || index->Leaf(leaf)->entries.size() >= 16u) && index->Leaf(leaf)->entries.size() <= 64u,
                    "every leaf holds 16 to 64 blocks unless it is the only one");
        const auto rootBytes = index->LeafCount() * sizeof(Detail::SemanticRootEntry);
        Require(rootBytes <= std::max<std::size_t>(1u, count / 16u) * sizeof(Detail::SemanticRootEntry), "the root is bounded by the leaf bound");
        maximumLeaves = std::max(maximumLeaves, index->LeafCount());
        maximumRoot   = std::max(maximumRoot, rootBytes);
        if (edit % 50u == 0u || edit == 599u)
        {
            SemanticBuilder fresh;
            SemanticProjectionTests::CompareDocuments(
                *document, *SemanticProjectionTests::CompleteBuild(fresh, document->Syntax(), 1u << 20u), std::format("leaf session edit {}", edit));
        }
    }
    std::cout << std::format("  leaf session: 600 edits, at most {} leaves, root at most {} bytes ({} bytes per root entry), {} blocks at the end\n",
                             maximumLeaves,
                             maximumRoot,
                             sizeof(Detail::SemanticRootEntry),
                             blocks.size());
}
// W7.1 commit 6: the rendered view's collapsed erase reads a window of the display text, never the whole document; its
// word and text-element results equal the same rules over the whole display text at every probed caret: both edges of
// every block, an empty block, surrogate pairs, long words and clusters past the window, and the document's ends.
void TestSemanticEraseBoundedEqualsWholeText()
{
    using namespace DxUi::RichText;
    std::wstring longWord(300u, L'w');
    std::wstring cjk;
    for (int unit = 0; unit < 300; ++unit)
        cjk += static_cast<wchar_t>(0x4E00 + unit);
    std::wstring flags;
    for (int pair = 0; pair < 80; ++pair)
        flags += L"\U0001F1EB\U0001F1F7";
    const std::wstring documents[] = {
        L"First \U0001F600 block.\n\n- \n\n\U0001F600\U0001F600 second\n\n# Heading \U0001F468\u200D\U0001F469\u200D\U0001F467\n\nlast",
        L"alpha beta\n\n" + longWord + L"\n\n" + cjk + L"\n\nend " + flags + L"\n\n" + longWord + L"x",
        L"> quote one\n> two\n\n| a | b |\n| --- | --- |\n| \U0001F600 | e\u0301 |\n\n```\ncode line\n```\n\nTail."};
    std::size_t probes = 0u;
    for (const auto& source : documents)
    {
        BlockSharingProbe probe;
        const auto document = probe.Build(source);
        Require(document != nullptr, "the erase document publishes");
        const auto display = document->Map().Display();
        const auto whole   = TextCopy(display);
        std::wstring_view piece;
        Require(! Detail::TextWindow::Piece(display, 0u, display.size(), piece), "the display text is stored in several pieces");
        std::set<std::size_t> carets{0u, display.size()};
        for (const auto& cut : Detail::SemanticExtensionAccess::ProjectionIndex(*document)->Blocks())
            for (const auto offset : {cut.display, cut.display + 1u, cut.display ? cut.display - 1u : 0u})
                carets.insert(std::min(offset, display.size()));
        for (std::size_t offset = 0u; offset <= display.size(); offset += 7u)
            carets.insert(offset);
        for (std::size_t offset = 0u; offset < display.size(); ++offset)
            if (DxUi::IsUtf16LeadSurrogate(whole[offset]) || DxUi::IsUtf16TrailSurrogate(whole[offset]))
                carets.insert(offset);
        for (const auto caret : carets)
            for (const bool byWord : {false, true})
                for (const bool backwards : {false, true})
                {
                    std::pair<std::size_t, std::size_t> expected;
                    if (byWord)
                        expected = backwards ? std::pair{DxUi::FindPreviousWordBoundary(whole, caret), caret}
                                             : std::pair{caret, DxUi::FindNextWordBoundary(whole, caret)};
                    else
                    {
                        const auto element = DxUi::GetTextElementDeletionRange(whole, caret, backwards);
                        expected           = {element.first, element.last};
                    }
                    const auto bounded = Detail::SemanticEraseRange(display, caret, byWord, backwards);
                    if (bounded != expected)
                        std::cout << std::format("  erase differs at {} (word {}, backwards {}): [{}, {}) vs [{}, {})\n",
                                                 caret,
                                                 byWord,
                                                 backwards,
                                                 bounded.first,
                                                 bounded.second,
                                                 expected.first,
                                                 expected.second);
                    Require(bounded == expected, "the bounded erase equals the whole-text rule");
                    ++probes;
                }
    }
    std::cout << std::format("  bounded erase: {} probes equal to the whole-text rules\n", probes);
}
// W7.1, negative control: a shared block paired with the wrong top-level node. Debug's pairing check counts it (and would
// fail the test under way through the test program's observer) but decides nothing, so both configurations publish the same
// wrong values, which the incremental-against-fresh comparison sees.
void TestSemanticSharedBlockPairingNegativeControl()
{
    using namespace DxUi::RichText;
    const std::wstring before = L"# A\n\n- item one\n- item two\n\nB para\n\nC para\n";
    const std::wstring after  = L"# A\n\n- item one\n- item two\n\nB para\n\nC parax\n";
    const auto differs        = [](const SemanticDocument& a, const SemanticDocument& b)
    {
        const auto x = Revision5Shapes::Flatten(a), y = Revision5Shapes::Flatten(b);
        return ! SemanticProjectionTests::SameRange<Revision5Shapes::Element>(x.elements, y.elements, SemanticProjectionTests::SameElement) ||
               ! SemanticProjectionTests::SameRange<SemanticParagraph>(x.paragraphs, y.paragraphs, SemanticProjectionTests::SameParagraph);
    };
    {
        BlockSharingProbe probe;
        Require(probe.Build(before) != nullptr, "the first publication builds");
        // The pairing check reports to nobody here: this failure is made on purpose and taken back below.
        const auto observer                    = Detail::SetSemanticPairingObserverForTest(nullptr);
        Detail::testSemanticMisPairSharedBlock = 1u;
        const auto restore                     = wil::scope_exit([observer]() noexcept
        {
            Detail::testSemanticMisPairSharedBlock = 0u;
            static_cast<void>(Detail::SetSemanticPairingObserverForTest(observer));
        });
        const auto totals                      = Detail::ReadSemanticPairingTotals();
        const auto document                    = probe.Build(after);
        const auto checked                     = Detail::ReadSemanticPairingTotals();
        Require(document != nullptr, "the wrongly paired publication builds");
#ifdef _DEBUG
        // Debug decides nothing: it counts the failure and publishes what Release publishes.
        Require(checked.checked == totals.checked + 1u && checked.failed == totals.failed + 1u, "Debug's pairing check counts the wrong pairing");
        Detail::ForgetSemanticPairingFailuresForTest(1u);
#else
        Require(checked.checked == totals.checked && checked.failed == totals.failed, "Release checks no pairing");
#endif
        SemanticBuilder fresh;
        Require(differs(*document, *SemanticProjectionTests::CompleteBuild(fresh, document->Syntax(), 4096u)),
                "the incremental-against-fresh comparison sees the wrong pairing, in every configuration");
    }
}
// W7.1: an exact-source leaf (presented as its raw source) whose last line ends with a lone CR. The block-close separator
// used to add a generated LF after that CR, forming one CRLF across two spans; no map admits a span edge inside CRLF, so
// the builder failed its contract (E_UNEXPECTED) and the process ended. Each case is built in its three line-ending forms
// (LF, CR LF, lone CR): every form publishes, with the same structure: the same display text once line ends are counted
// as one break, the same spans, and the block's end in source mapping to the display offset just after its line break.
void TestSemanticExactSourceLeafEndingInLoneCr()
{
    using namespace DxUi::RichText;
    struct Case
    {
        const char* name;
        std::wstring_view text; // \n marks every line end; the forms replace it.
        enum class Mode
        {
            Rendered,
            SourceBlock,
            NativeFallback
        } mode                       = Mode::Rendered;
        MarkdownBlockKind sourceKind = MarkdownBlockKind::FencedCode;
        bool raw                     = true; // Presented as exact source (normalized leaves turn CR LF into one transformed unit).
        bool checkLinkName           = false;
    };
    const Case cases[] = {
        {"unclosed math fence at the end", L"Before\n\n$$\nx = \\frac{1\n"},
        {"unsupported math fence, closed", L"Before\n\n$$\n\\unsupportedcommand{x}\n$$\n\nAfter\n"},
        {"unsupported math fence at the end", L"Before\n\n$$\n\\unsupportedcommand{x}\n$$\n"},
        {"unclosed math fence, no final line end", L"Before\n\n$$\nx"},
        {"link ending in a normalized carriage return",
         L"Before\n\n[label&#13;](https://example.invalid)",
         Case::Mode::Rendered,
         MarkdownBlockKind::FencedCode,
         false,
         true},
        {"source-editing fenced code", L"Before\n\n```\ncode\n```\n\nAfter\n", Case::Mode::SourceBlock, MarkdownBlockKind::FencedCode},
        {"source-editing fenced code at the end", L"Before\n\n```\ncode\n```\n", Case::Mode::SourceBlock, MarkdownBlockKind::FencedCode},
        {"source-editing indented code", L"Before\n\n    code\n    more\n\nAfter\n", Case::Mode::SourceBlock, MarkdownBlockKind::IndentedCode},
        {"source-editing HTML block", L"Before\n\n<div>\nhtml\n</div>\n\nAfter\n", Case::Mode::SourceBlock, MarkdownBlockKind::HtmlBlock},
        {"source-editing front matter", L"---\ntitle: x\n---\n\nAfter\n", Case::Mode::SourceBlock, MarkdownBlockKind::FrontMatter},
        {"native diagram fallback", L"Before\n\n```mermaid\nflowchart TD\nA-->B\n```\n\nAfter\n", Case::Mode::NativeFallback, MarkdownBlockKind::FencedCode},
        {"native diagram fallback at the end", L"Before\n\n```mermaid\nflowchart TD\nA-->B\n```\n", Case::Mode::NativeFallback, MarkdownBlockKind::FencedCode},
        {"rendered fenced code (normalized, never raw)", L"Before\n\n```\ncode\n```\n\nAfter\n", Case::Mode::Rendered, MarkdownBlockKind::FencedCode, false},
        {"rendered HTML block (normalized)", L"Before\n\n<div>\nhtml\n</div>\n\nAfter\n", Case::Mode::Rendered, MarkdownBlockKind::FencedCode, false},
        {"rendered front matter (normalized)", L"---\ntitle: x\n---\n\nAfter\n", Case::Mode::Rendered, MarkdownBlockKind::FencedCode, false},
    };
    constexpr std::wstring_view endings[] = {L"\n", L"\r\n", L"\r"};
    constexpr const char* endingNames[]   = {"LF", "CRLF", "CR"};
    // The display text with each line end (CRLF, CR or LF) written as one LF.
    const auto breaks = [](const std::wstring& text)
    {
        std::wstring result;
        for (std::size_t at = 0u; at < text.size(); ++at)
        {
            if (text[at] == L'\r')
            {
                result.push_back(L'\n');
                if (at + 1u < text.size() && text[at + 1u] == L'\n')
                    ++at;
            }
            else
                result.push_back(text[at]);
        }
        return result;
    };
    const auto lineBreak = [](wchar_t unit) noexcept { return unit == L'\n' || unit == L'\r'; };
    for (const auto& item : cases)
    {
        std::wstring reference;
        std::size_t referenceSpans = 0u;
        for (std::size_t form = 0u; form < std::size(endings); ++form)
        {
            std::wstring text;
            for (const auto unit : item.text)
                if (unit == L'\n')
                    text += endings[form];
                else
                    text.push_back(unit);
            MarkdownParser parser;
            parser.Begin(text, 1u, MarkdownProfile::RichMarkdown);
            while (parser.HasPendingPreparation())
                parser.Advance(4096u);
            const auto syntax = parser.Published();
            Require(syntax != nullptr, "the lone-CR case parses");
            std::size_t leaf = MarkdownNoNode;
            for (std::size_t node = 0u; node < syntax->Nodes().size(); ++node)
            {
                const auto kind = syntax->Nodes()[node].block.kind;
                if (item.mode == Case::Mode::Rendered ? kind == MarkdownBlockKind::FencedCode : kind == item.sourceKind)
                {
                    leaf = node;
                    break;
                }
            }
            SemanticBuilder builder;
            if (item.mode == Case::Mode::SourceBlock)
            {
                Require(leaf != MarkdownNoNode, "the source-editing leaf exists");
                builder.Begin(syntax, leaf);
            }
            else if (item.mode == Case::Mode::NativeFallback)
            {
                Require(leaf != MarkdownNoNode, "the diagram leaf exists");
                const MarkdownRange fallback[] = {syntax->Nodes()[leaf].block.source};
                Detail::SemanticExtensionAccess::BeginWithNativeFallbacks(builder, syntax, fallback);
            }
            else
                builder.Begin(syntax);
            while (builder.HasPendingPreparation())
                builder.Advance(4096u);
            const auto document = builder.Published();
            Require(document != nullptr, "every line-ending form publishes");
            const auto display = TextCopy(document->Map().Display());
            const auto spans   = document->Map().Spans();
            if (item.checkLinkName)
            {
                const auto elements = document->Elements();
                const auto link     = std::find_if(elements.begin(), elements.end(), [](const auto& element) { return element.role == SemanticRole::Link; });
                Require(link != elements.end(), "the link fixture publishes a semantic link");
                Require(link->name == L"label\n" &&
                            std::wstring_view(display).substr(link->display.first, link->display.last - link->display.first) == L"label\n",
                        "the display-derived link name and its published range both contain the normalized line ending");
            }
            // The block's end: its leaf when it is one, else the document's last line break.
            std::size_t end = text.size();
            if (leaf != MarkdownNoNode && item.mode != Case::Mode::Rendered)
                end = syntax->Nodes()[leaf].block.source.last;
            const auto mapped = document->Map().ToDisplay(end, MappingAffinity::Leading);
            std::string around;
            for (auto at = mapped > 6u ? mapped - 6u : 0u; at < std::min(display.size(), mapped + 3u); ++at)
                around += display[at] == L'\r'   ? std::string("\\r")
                          : display[at] == L'\n' ? std::string("\\n")
                                                 : std::string(1u, display[at] < 0x80 ? static_cast<char>(display[at]) : '?');
            std::cout << std::format("  lone CR {} [{}]: display {} units, {} spans; block end {} -> display {} ({})\n",
                                     item.name,
                                     endingNames[form],
                                     display.size(),
                                     spans.size(),
                                     end,
                                     mapped,
                                     around);
            if (end < text.size() && end && lineBreak(text[end - 1u]))
                Require(mapped && lineBreak(display[mapped - 1u]), "the block's end maps just after its line break");
            if (! form)
            {
                reference      = breaks(display);
                referenceSpans = spans.size();
            }
            else if (form == 1u)
                Require(breaks(display) == reference && (! item.raw || spans.size() == referenceSpans),
                        "every line-ending form has the same display structure (line breaks, text and spans)");
            else
            {
                // A run of lone CRs that ends a block, or that meets an LF of another span, is shown as transformed LFs (W7.1): the
                // same lines and no final CR; those line ends are spans of their own, so the span count is not the LF form's.
                Require(breaks(display) == reference && display.back() != L'\r', "the lone-CR form has the same lines and no final CR");
            }
        }
    }
}
void RunRichSemanticDocumentTests()
{
    DXUI_RUN_TEST(TestSemanticDisplayRangesMatchPublicSpans);
    DXUI_RUN_TEST(TestSemanticExactSourceLeafEndingInLoneCr);
    DXUI_RUN_TEST(TestSemanticBlocksAreSharedAcrossEdits);
    DXUI_RUN_TEST(TestSemanticIndexLeavesStayBounded);
    DXUI_RUN_TEST(TestSemanticEraseBoundedEqualsWholeText);
    DXUI_RUN_TEST(TestSemanticSharedBlockPairingNegativeControl);
    DXUI_RUN_TEST(TestSemanticProjectionMalformedMapIsFatal);
    DXUI_RUN_TEST(TestMarkdownRecordReadsOutOfRangeAreFatal);
    DXUI_RUN_TEST(TestMarkdownRecordMemberReferencesOutliveTheExpression);
    DXUI_RUN_TEST(TestSemanticRecordReadsOutOfRangeAreFatal);
    DXUI_RUN_TEST(TestSemanticRecordMemberReferencesOutliveTheExpression);
    DXUI_RUN_TEST(TestMarkdownSliceInBlockCoversEveryOwnRange);
    DXUI_RUN_TEST(TestRevision5ShapesReadEveryPublishedValue);
    DXUI_RUN_TEST(TestRichPaperCitationFigureAndSectionNote);
    DXUI_RUN_TEST(TestRichSemanticCalloutBodyLiteralHtml);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed1Rich);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed1RichOptional);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed1Gfm);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed1RichLocal);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed2Rich);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed2RichOptional);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed2Gfm);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed2RichLocal);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed3Rich);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed3RichOptional);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed3Gfm);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed3RichLocal);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed4Rich);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed4RichOptional);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed4Gfm);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzSeed4RichLocal);
    DXUI_RUN_TEST(TestSemanticProjectionEditFuzzMoreSeeds);
    DXUI_RUN_TEST(TestSemanticProjectionPerInsertWorkAtCapacity);
    DXUI_RUN_TEST(TestSemanticProjectionFullRebuildCauses);
    DXUI_RUN_TEST(TestSemanticProjectionCapacityEdges);
    DXUI_RUN_TEST(TestSemanticProjectionSparseMapMatchesDenseAnchors);
    DXUI_RUN_TEST(TestSemanticSeamFuzzEqualsFreshBuild);
    DXUI_RUN_TEST(TestSemanticSeamReplayFromFile);
    DXUI_RUN_TEST(TestSemanticSeamEmptyTaskItemHoldingATable);
    DXUI_RUN_TEST(TestSemanticSeamTableThenBlankLineEdit);
    DXUI_RUN_TEST(TestSemanticSeamPublishedMapPassesPublicAdmission);
    DXUI_RUN_TEST(TestSemanticSeamFuzzTiming);
    DXUI_RUN_TEST(TestSemanticSeamBuilderAcrossParsers);
    DXUI_RUN_TEST(TestSemanticSeamIndexAtTheCap);
    DXUI_RUN_TEST(TestSemanticSeamWindowedEraseEqualsWholeText);
    DXUI_RUN_TEST(TestSemanticSeamConcurrentReadsWhileEditing);
    DXUI_RUN_TEST(TestRichSemanticSupplementaryWordStarts);
    DXUI_RUN_TEST(TestRichSemanticSupplementaryWordNavigation);
    DXUI_RUN_TEST(TestRichSemanticContainerPrefixOwnership);
    DXUI_RUN_TEST(TestRichTextInertExportAndClipboard);
    DXUI_RUN_TEST(TestRichSemanticLocalizedAccessibilityLabels);
    DXUI_RUN_TEST(TestRichMathTextWhitespaceAndPreparation);
    DXUI_RUN_TEST(TestRichMathRejectedObjectOwnsItsDiagnostic);
    DXUI_RUN_TEST(TestRichMathLimitModifiersAndSymbolIdentity);
    DXUI_RUN_TEST(TestRichMathExplicitDelimiterRecognition);
    DXUI_RUN_TEST(TestRichMathAlignedCasesAndMatrixGeometry);
    DXUI_RUN_TEST(TestRichMathPreparedStyleSpacingScriptsAndLimits);
    DXUI_RUN_TEST(TestRichMathBoundedCompatibilityCorpus);
    DXUI_RUN_TEST(TestRichMathRootIndexSharesParserBudget);
    DXUI_RUN_TEST(TestRichSemanticNativeMathematicsAndBroaderMermaid);
    DXUI_RUN_TEST(TestRichSemanticOpaqueSourceRegionGrammarAndCaret);
    DXUI_RUN_TEST(TestRichSemanticScopedBlockSourcePresentation);
    DXUI_RUN_TEST(TestRichSemanticScopedBlockSourceGeometry);
    DXUI_RUN_TEST(TestRichSemanticDiagramSourceProvenanceAndAdmission);
    DXUI_RUN_TEST(TestRichSemanticDiagramSdkGeometryAndSourceCarets);
    DXUI_RUN_TEST(TestRichSemanticDiagramPositionedRaster);
    DXUI_RUN_TEST(TestRichSemanticDocumentStructuralStyleValues);
    DXUI_RUN_TEST(TestRichSemanticUnorderedTasksUseOneVisibleMarker);
    DXUI_RUN_TEST(TestRichSemanticDocumentSourceFormatOwnership);
    DXUI_RUN_TEST(TestRichSemanticDocumentDirectedValues);
    DXUI_RUN_TEST(TestRichSemanticDocumentNativeHtmlAndLinkPresentation);
    DXUI_RUN_TEST(TestRichSemanticDocumentSchedulingAndAdmission);
    DXUI_RUN_TEST(TestRichSemanticDocumentPinnedSourceCases);
    DXUI_RUN_TEST(TestRichSemanticDocumentFootnoteDefinitionLiteralFallback);
    DXUI_RUN_TEST(TestRichSemanticDocumentFootnoteFooterAndSourceOwnership);
    DXUI_RUN_TEST(TestRichSemanticDocumentFrontMatterLiteralFallback);
}
