#include "DxUi.PreparedLayoutAccess.h"
#include "DxUi.RichTextScriptRenderer.h"
#include "DxUi.RichTextSourceInkRenderer.h"
#include "DxUi.TextElements.h"
#include "Support/CountedCreation.h"
#include "Support/WorkCounters.h"
#include <DxUi/Failure.h>
#include <DxUi/RichTextLayout.h>
#include <algorithm>
#include <cmath>
#include <dwrite_1.h>
#include <dwrite_3.h>
#include <new>
#include <optional>
#include <stdexcept>
#include <wil/resource.h>
#include <wil/result.h>
namespace DxUi::RichText
{
#if DXUI_ENABLE_DIAGNOSTICS
namespace Detail
{
thread_local bool testRichForceVisibleRangeSearch{};
} // namespace Detail
#endif
namespace
{
void Check(HRESULT result, const char*)
{
    if (FAILED(result))
        Failure::FailContract(result);
}
// DirectWrite may catch an internal C++ exception while lazily formatting a
// layout and still return an HRESULT. Keep only that opaque COM call inside
// the native allowance; following SDK allocations retain ordinary observation.
HRESULT NativeTextMetrics(IDWriteTextLayout* layout, DWRITE_TEXT_METRICS* metrics)
{
    return layout->GetMetrics(metrics);
}
HRESULT NativeOverhangMetrics(IDWriteTextLayout* layout, DWRITE_OVERHANG_METRICS* metrics)
{
    return layout->GetOverhangMetrics(metrics);
}
// Layouts of more lines than this keep the sums of their line heights as the hint of where TryVisibleRange starts (W7.6).
inline constexpr std::size_t kVisibleRangeHintLines = 16u;
} // namespace
struct PreparedLayout::State
{
    State()
        : retirement{std::wstring(0u, L'\0'), std::wstring(0u, L'\0'), std::vector<std::size_t>(0u), std::vector<SourceUnit>(0u), std::vector<StyleRun>(0u)},
          clusters(0u),
          lines(0u),
          lineMetrics(0u),
          lineTops(0u)
    {
    }
    Projection retirement;
    Detail::ScriptMetadata scripts;
    bool hasScripts{};
    wil::com_ptr<IDWriteTextLayout> layout;
    wil::com_ptr<IDWriteInlineObject> positioning;
    std::vector<std::size_t> clusters, lines;
    std::vector<DWRITE_LINE_METRICS> lineMetrics;
    float height{};
    float drawingTop{}, drawingBottom{};
    // The tops of the lines as the sums of their heights, with the end of the last line: a hint, never an answer, for
    // where TryVisibleRange starts looking (DirectWrite's caret tops differ from these sums, W7.6). Empty for a layout
    // of few lines, which searches without it.
    std::vector<float> lineTops;
    // Whether the lines' caret boxes are known to be stacked, so that TryVisibleRange may search (see there).
    bool stackedCaretBoxes{};
    float textLeft{}, textWidth{};
    // Every layout starts at its own origin 0 (W7.3): the SDK buffer equals the projection, so this offset of the
    // renderers' SDK positions stays 0 and no private positioning object exists.
    UINT32 textOffset{};
};
PreparedLayout::PreparedLayout()
    : _projection{std::wstring(0u, L'\0'), std::wstring(0u, L'\0'), std::vector<std::size_t>(0u), std::vector<SourceUnit>(0u), std::vector<StyleRun>(0u)}
{
    // Size constructors propagate Debug STL proxy failures. Retirement never
    // default-constructs containers inside a noexcept callback.
}
PreparedLayout::~PreparedLayout() noexcept = default;
PreparedLayout::PreparedLayout(const PreparedLayout& other) : PreparedLayout()
{
    *this = other;
}
PreparedLayout& PreparedLayout::operator=(const PreparedLayout& other)
{
    if (this != &other)
    {
        auto next = other._state ? std::make_unique<State>(*other._state) : nullptr;
        Projection projection(other._projection);
        _projection = std::move(projection);
        _state      = std::move(next);
        _generation = other._generation;
    }
    return *this;
}
PreparedLayout::PreparedLayout(PreparedLayout&& other) : PreparedLayout()
{
    *this = std::move(other);
}
PreparedLayout& PreparedLayout::operator=(PreparedLayout&& other) noexcept
{
    if (this != &other)
    {
        Clear();
        _projection.source.swap(other._projection.source);
        _projection.text.swap(other._projection.text);
        _projection.sourceToDisplay.swap(other._projection.sourceToDisplay);
        _projection.units.swap(other._projection.units);
        _projection.runs.swap(other._projection.runs);
        std::swap(_projection.revision, other._projection.revision);
        std::swap(_projection.mode, other._projection.mode);
        _state      = std::move(other._state);
        _generation = other._generation;
    }
    return *this;
}

float PreparedLayout::Height() const noexcept
{
    return _state ? _state->height : 0.0f;
}
void PreparedLayout::Prepare(IDWriteFactory* factory, Projection projection, float width, float fontSize)
{
    LayoutOptions options;
    options.widthDip    = width;
    options.fontSizeDip = fontSize;
    if (const auto status = PrepareOwned(factory, projection, options); FAILED(status))
        Failure::FailContract(status);
}
void PreparedLayout::Prepare(IDWriteFactory* factory, Projection projection, const LayoutOptions& options)
{
    if (const auto status = PrepareOwned(factory, projection, options); FAILED(status))
        Failure::FailContract(status);
}
HRESULT PreparedLayout::TryPrepare(IDWriteFactory* factory, Projection projection, const LayoutOptions& options)
{
    return PrepareOwned(factory, projection, options);
}
HRESULT PreparedLayout::PrepareOwned(IDWriteFactory* factory, Projection& projection, const LayoutOptions& options, float verticalOrigin)
{
    // Every layout is laid out at its own origin (W7.3); a document places its chunks.
    if (verticalOrigin != 0.0f)
        return E_INVALIDARG;
    return Detail::PreparedLayoutAccess::Prepare(*this, factory, projection, options);
}
void Detail::PreparedLayoutAccess::AccumulateLineSpacing(DocumentLineSpacing& spacing, std::span<const StyleRun> runs, const LayoutOptions& options) noexcept
{
    for (const auto& run : runs)
    {
        auto runSize = (run.flags & Code) && options.codeFontSizeDip > 0.0f ? options.codeFontSizeDip : options.fontSizeDip;
        if (run.heading)
            runSize = options.headingFontSizeDip[run.heading - 1u] > 0.0f ? options.headingFontSizeDip[run.heading - 1u]
                                                                          : runSize * (1.0f + options.headingScaleStep * static_cast<float>(7u - run.heading));
        spacing.size    = std::max(spacing.size, runSize);
        spacing.scripts = spacing.scripts || (run.flags & (Superscript | Subscript)) != 0u;
    }
}
HRESULT Detail::PreparedLayoutAccess::PrepareSemantic(PreparedLayout& owner,
                                                      IDWriteFactory* factory,
                                                      SemanticInput& input,
                                                      const LayoutOptions& options,
                                                      bool marker,
                                                      IDWriteInlineObject* object,
                                                      UINT32 objectOffset,
                                                      std::span<const InlineObject> objects)
{
    Projection projection{std::wstring(0u, L' '), std::wstring(0u, L' '), std::vector<std::size_t>(0u), std::vector<SourceUnit>(0u), std::vector<StyleRun>(0u)};
    projection.text.swap(input.text);
    projection.runs.swap(input.runs);
    projection.revision = input.revision;
    return Prepare(owner, factory, projection, options, true, marker, object, objectOffset, objects, input.padInlineCode);
}
HRESULT Detail::PreparedLayoutAccess::Prepare(PreparedLayout& owner,
                                              IDWriteFactory* factory,
                                              Projection& projection,
                                              const LayoutOptions& options,
                                              bool semanticDisplay,
                                              bool marker,
                                              IDWriteInlineObject* object,
                                              UINT32 objectOffset,
                                              std::span<const InlineObject> objects,
                                              bool padInlineCode,
                                              const DocumentLineSpacing* documentSpacing)
{
    const Failure::Scope failureScope;
    const auto width = options.widthDip, fontSize = options.fontSizeDip;
    const auto validName          = [](const std::wstring& name) { return ! name.empty() && name.size() <= 255 && IsValidUtf16(name); };
    const auto validHeadingSize   = [](float value) noexcept { return std::isfinite(value) && (value == 0.0f || (value >= 1.0f && value <= 512.0f)); };
    const auto validHeadingHeight = [](float value) noexcept { return std::isfinite(value) && (value == 0.0f || (value >= 1.0f && value <= 4.0f)); };
    const auto validSpacing       = [](const std::optional<float>& value, float maximum) noexcept
    { return ! value || (std::isfinite(value.value()) && value.value() >= 0.0f && value.value() <= maximum); };
    if (! factory || ! std::isfinite(width) || width <= 0 || ! std::isfinite(fontSize) || fontSize <= 0 || ! std::isfinite(options.dpi) ||
        options.dpi <= 0.0f || options.dpi > 4096.0f || ! std::isfinite(options.codeFontSizeDip) || options.codeFontSizeDip < 0.0f ||
        options.codeFontSizeDip > 512.0f || ! std::isfinite(options.lineHeightMultiplier) || ! std::isfinite(options.tabStopDip) || options.tabStopDip < 0.0f ||
        options.tabStopDip > 4096.0f || (options.tabStopDip > 0.0f && options.tabStopDip < 1.0f) ||
        (options.lineHeightMultiplier != 0.0f && (options.lineHeightMultiplier < 1.0f || options.lineHeightMultiplier > 4.0f)) ||
        ! std::isfinite(options.headingScaleStep) || options.headingScaleStep < 0.0f || options.headingScaleStep > 1.0f || ! validName(options.fontFamily) ||
        ! validName(options.codeFontFamily) || (! options.headingFontFamily.empty() && ! validName(options.headingFontFamily)) ||
        (semanticDisplay && (! validName(options.mathFontFamily) || ! std::isfinite(options.mathAbsoluteUnitScale) || options.mathAbsoluteUnitScale <= 0.f ||
                             options.mathAbsoluteUnitScale > 16.f)) ||
        options.locale.size() > 255 || ! IsValidUtf16(options.locale) ||
        (options.readingDirection != DWRITE_READING_DIRECTION_LEFT_TO_RIGHT && options.readingDirection != DWRITE_READING_DIRECTION_RIGHT_TO_LEFT) ||
        (options.textAlignment != DWRITE_TEXT_ALIGNMENT_LEADING && options.textAlignment != DWRITE_TEXT_ALIGNMENT_TRAILING &&
         options.textAlignment != DWRITE_TEXT_ALIGNMENT_CENTER &&
         ! (semanticDisplay && options.paper && options.textAlignment == DWRITE_TEXT_ALIGNMENT_JUSTIFIED)) ||
        (documentSpacing && (! std::isfinite(documentSpacing->size) || documentSpacing->size < fontSize)) ||
        ! std::ranges::all_of(options.headingFontSizeDip, validHeadingSize) || ! std::ranges::all_of(options.headingLineHeightMultiplier, validHeadingHeight) ||
        ! validSpacing(options.paragraphSpacingAfterLines, 4.0f) || ! validSpacing(options.listItemSpacingDip, 256.0f) ||
        (options.semanticSpacing && ! options.semanticSpacing->IsValid()) ||
        (options.markdownPresentation != MarkdownPresentationStyle::Default && options.markdownPresentation != MarkdownPresentationStyle::Subtle))
        return E_INVALIDARG;
    const auto maximum = semanticDisplay ? Document::MaximumUnits * 2u : Document::MaximumUnits;
    if (projection.text.size() > maximum || ! IsValidSourceUtf16(projection.text) ||
        (! semanticDisplay &&
         (projection.source.size() > maximum || ! IsValidSourceUtf16(projection.source) || projection.units.size() != projection.text.size() ||
          projection.sourceToDisplay.size() != projection.source.size() + 1 || (projection.mode != ViewMode::Source && projection.mode != ViewMode::Rich))))
        return E_INVALIDARG;
    if (object && (! semanticDisplay || objectOffset >= projection.text.size() || projection.text[objectOffset] != L'\ufffc'))
        return E_INVALIDARG;
    std::size_t objectEnd{};
    for (const auto& inlineObject : objects)
    {
        if (! semanticDisplay || ! inlineObject.object || ! inlineObject.length || inlineObject.first < objectEnd ||
            inlineObject.first >= projection.text.size() || inlineObject.length > projection.text.size() - inlineObject.first ||
            ! IsEditBoundary(projection.text, inlineObject.first) ||
            ! IsEditBoundary(projection.text, static_cast<std::size_t>(inlineObject.first) + inlineObject.length) ||
            (object && objectOffset >= inlineObject.first && objectOffset < static_cast<std::size_t>(inlineObject.first) + inlineObject.length))
            return E_INVALIDARG;
        objectEnd = static_cast<std::size_t>(inlineObject.first) + inlineObject.length;
    }
    if (! semanticDisplay)
    {
        std::size_t previousDisplay = 0, previousSource = 0;
        for (const auto offset : projection.sourceToDisplay)
        {
            if (offset < previousDisplay || offset > projection.text.size())
                return E_INVALIDARG;
            previousDisplay = offset;
        }
        for (const auto& unit : projection.units)
        {
            if (unit.start < previousSource || unit.start >= unit.end || unit.end > projection.source.size())
                return E_INVALIDARG;
            previousSource = unit.end;
        }
    }
    for (const auto& run : projection.runs)
    {
        if (run.start > projection.text.size() || run.length > projection.text.size() - run.start || run.heading > 6 ||
            (run.flags & ~(Bold | Italic | Code | Strike | Underline | Link | Marked | Superscript | Subscript)) ||
            (run.flags & (Superscript | Subscript)) == (Superscript | Subscript) || ! IsEditBoundary(projection.text, run.start) ||
            ! IsEditBoundary(projection.text, run.start + run.length))
            return E_INVALIDARG;
    }
    // Create the retained text format through the supplied DirectWrite factory.
    wil::com_ptr<IDWriteTextFormat> format;
    RETURN_IF_FAILED(CountedCreateTextFormat(factory,
                                             options.fontFamily.c_str(),
                                             nullptr,
                                             DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL,
                                             fontSize,
                                             options.locale.c_str(),
                                             format.put()));
    RETURN_IF_FAILED(format->SetWordWrapping(marker || object || ! options.wrap ? DWRITE_WORD_WRAPPING_NO_WRAP : DWRITE_WORD_WRAPPING_WRAP));
    RETURN_IF_FAILED(format->SetReadingDirection(options.readingDirection));
    RETURN_IF_FAILED(format->SetTextAlignment(options.textAlignment));
    if (options.tabStopDip > 0.0f)
        RETURN_IF_FAILED(format->SetIncrementalTabStop(options.tabStopDip));
    wil::com_ptr<IDWriteTextLayout> layout;
    std::wstring objectText(0u, L'\0');
    // Every layout is laid out at its own origin 0; a document places it (W7.3).
    constexpr UINT32 textOffset = 0u;
    if (! objects.empty())
    {
        objectText.assign(projection.text);
        // The public display/source map retains the Unicode alternative. Only
        // the private SDK buffer uses neutral object code units of equal
        // length: otherwise script/font fallback can split a Han/emoji alt
        // into several inline-object runs and repeat the image metrics.
        for (const auto& inlineObject : objects)
            std::fill_n(objectText.begin() + inlineObject.first, inlineObject.length, L'\ufffc');
    }
    const auto text = ! objects.empty() ? std::wstring_view(objectText) : std::wstring_view(projection.text);
    RETURN_IF_FAILED(CountedCreateTextLayout(factory, text.data(), static_cast<UINT32>(text.size()), format.get(), width, 1000000.0f, layout.put()));
    float scriptTopOutset{}, scriptBottomOutset{};
    for (const auto& run : projection.runs)
    {
        DWRITE_TEXT_RANGE range{static_cast<UINT32>(run.start) + textOffset, static_cast<UINT32>(run.length)};
        if (run.flags & Bold)
            RETURN_IF_FAILED(layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, range));
        if (run.flags & Italic)
            RETURN_IF_FAILED(layout->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, range));
        if (run.flags & Strike)
            RETURN_IF_FAILED(layout->SetStrikethrough(TRUE, range));
        if (run.flags & (Underline | Link))
            RETURN_IF_FAILED(layout->SetUnderline(TRUE, range));
        if (run.heading && ! options.headingFontFamily.empty() && (run.flags & Code) == 0u)
            RETURN_IF_FAILED(layout->SetFontFamilyName(options.headingFontFamily.c_str(), range));
        if (run.flags & Code)
        {
            RETURN_IF_FAILED(layout->SetFontFamilyName(options.codeFontFamily.c_str(), range));
            if (options.codeFontSizeDip > 0.0f)
                RETURN_IF_FAILED(layout->SetFontSize(options.codeFontSizeDip, range));
            if (padInlineCode && run.length)
            {
                // Character spacing contributes to native metrics, wrapping,
                // hit testing and carets. Painting a wider chip alone would
                // cover neighboring text. Only the two scalar endpoints get
                // an inset; fenced-code contents retain their original metrics.
                wil::com_ptr<IDWriteTextLayout1> text1;
                RETURN_IF_FAILED(wil::com_query_to_nothrow(layout.get(), text1.put()));
                const auto firstEnd    = StepToNextCodePoint(projection.text, run.start);
                const auto lastStart   = StepToPreviousCodePoint(projection.text, run.start + run.length);
                const auto firstLength = static_cast<UINT32>(firstEnd - run.start);
                RETURN_IF_FAILED(text1->SetCharacterSpacing(3.0f, firstEnd == run.start + run.length ? 3.0f : 0.0f, 0.0f, {range.startPosition, firstLength}));
                if (firstEnd != run.start + run.length)
                    RETURN_IF_FAILED(text1->SetCharacterSpacing(
                        0.0f, 3.0f, 0.0f, {static_cast<UINT32>(lastStart) + textOffset, static_cast<UINT32>(run.start + run.length - lastStart)}));
            }
        }
        if (run.heading)
        {
            const auto size         = (run.flags & Code) && options.codeFontSizeDip > 0.0f ? options.codeFontSizeDip : fontSize;
            const auto overrideSize = options.headingFontSizeDip[run.heading - 1u];
            RETURN_IF_FAILED(layout->SetFontSize(
                overrideSize > 0.0f ? overrideSize : size * (1.0f + options.headingScaleStep * static_cast<float>(7 - run.heading)), range));
            RETURN_IF_FAILED(layout->SetFontWeight(semanticDisplay && (run.flags & Bold) ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_SEMI_BOLD, range));
        }
        if (run.flags & (Superscript | Subscript))
        {
            auto size = (run.flags & Code) && options.codeFontSizeDip > 0.0f ? options.codeFontSizeDip : fontSize;
            if (run.heading)
                size = options.headingFontSizeDip[run.heading - 1u] > 0.0f ? options.headingFontSizeDip[run.heading - 1u]
                                                                           : size * (1.0f + options.headingScaleStep * static_cast<float>(7u - run.heading));
            RETURN_IF_FAILED(layout->SetFontSize(size * .75f, range));
            if (run.flags & Superscript)
                scriptTopOutset = std::max(scriptTopOutset, size * .30f);
            if (run.flags & Subscript)
                scriptBottomOutset = std::max(scriptBottomOutset, size * .20f);
        }
    }
    if (marker)
    {
        // Only semantic marker layouts contain these owned task objects.
        // Segoe UI's checked box falls back to a wider color emoji; using the
        // same monochrome symbol face for both states keeps the bullet, task
        // hit box and body text fixed when a checkbox is toggled. Body text
        // and generated list ordinals retain the caller's requested font.
        for (std::size_t i = 0u; i < projection.text.size(); ++i)
            if (projection.text[i] == L'\u2610' || projection.text[i] == L'\u2611')
                RETURN_IF_FAILED(layout->SetFontFamilyName(L"Segoe UI Symbol", {static_cast<UINT32>(i) + textOffset, 1u}));
    }
    auto lineHeight       = options.lineHeightMultiplier;
    const auto headingRun = std::ranges::find_if(projection.runs, [](const auto& run) { return run.heading != 0u; });
    if (semanticDisplay && headingRun != projection.runs.end() && options.headingLineHeightMultiplier[headingRun->heading - 1u] > 0.0f)
        lineHeight = options.headingLineHeightMultiplier[headingRun->heading - 1u];
    const bool scripts = std::ranges::any_of(projection.runs, [](const auto& run) { return (run.flags & (Superscript | Subscript)) != 0u; });
    // A document chunk spaces its lines with the whole document's inputs, as one whole layout would.
    DocumentLineSpacing spacing{fontSize, false};
    if (documentSpacing)
        spacing = *documentSpacing;
    else
        AccumulateLineSpacing(spacing, projection.runs, options);
    if (semanticDisplay && options.paper)
    {
        // A tall formula or figure must affect only its own line.
        wil::com_ptr<IDWriteTextLayout3> proportional;
        RETURN_IF_FAILED(layout->QueryInterface(IID_PPV_ARGS(proportional.put())));
        const auto scale = lineHeight > 0.f ? lineHeight : 1.f;
        const DWRITE_LINE_SPACING leading{DWRITE_LINE_SPACING_METHOD_PROPORTIONAL, scale, scale, .5f, DWRITE_FONT_LINE_GAP_USAGE_DISABLED};
        RETURN_IF_FAILED(proportional->SetLineSpacing(&leading));
    }
    else if (lineHeight > 0.0f || spacing.scripts)
    {
        const auto size = spacing.size;
        // Font-relative line height matches a document's 16/1.65 typography.
        // Inline images/math must still reserve their complete ascent/descent.
        auto ascent = size * (spacing.scripts ? 1.05f : .8f), descent = size * (spacing.scripts ? .4f : .2f);
        const auto accommodate = [&](IDWriteInlineObject* value) -> HRESULT
        {
            DWRITE_INLINE_OBJECT_METRICS extent{};
            RETURN_IF_FAILED(value->GetMetrics(&extent));
            ascent  = std::max(ascent, extent.baseline);
            descent = std::max(descent, extent.height - extent.baseline);
            return S_OK;
        };
        if (object)
            RETURN_IF_FAILED(accommodate(object));
        for (const auto& inlineObject : objects)
            RETURN_IF_FAILED(accommodate(inlineObject.object));
        const auto height = std::max(size * lineHeight, ascent + descent);
        RETURN_IF_FAILED(layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, height, ascent + (height - ascent - descent) * 0.5f));
    }
    DWRITE_TEXT_METRICS metrics{};
    // The layout retains this COM property. Its no-op Draw reserves metrics;
    // native graphics paint explicitly on the owner's known target later.
    if (object)
        RETURN_IF_FAILED(layout->SetInlineObject(object, {objectOffset + textOffset, 1u}));
    for (const auto& inlineObject : objects)
        RETURN_IF_FAILED(layout->SetInlineObject(inlineObject.object, {inlineObject.first + textOffset, inlineObject.length}));
    RETURN_IF_FAILED(Failure::InvokeNative(&NativeTextMetrics, layout.get(), &metrics));
    DWRITE_OVERHANG_METRICS overhang{};
    RETURN_IF_FAILED(Failure::InvokeNative(&NativeOverhangMetrics, layout.get(), &overhang));
    const auto drawingTop    = std::min(0.0f, -overhang.top) - scriptTopOutset;
    const auto drawingBottom = std::max(metrics.height, metrics.layoutHeight + overhang.bottom) + scriptBottomOutset;
    if (! std::isfinite(metrics.height) || ! std::isfinite(drawingTop) || ! std::isfinite(drawingBottom))
        return E_UNEXPECTED;
    std::vector<std::size_t> clusters{0};
    while (clusters.back() < projection.text.size())
        clusters.push_back(::DxUi::FindNextTextElementBoundary(projection.text, clusters.back()));
    UINT32 count                 = 0;
    const auto lineMetricsResult = layout->GetLineMetrics(nullptr, 0, &count);
    if (lineMetricsResult != E_NOT_SUFFICIENT_BUFFER)
        RETURN_IF_FAILED(lineMetricsResult);
    std::vector<DWRITE_LINE_METRICS> lineMetrics(count);
    if (count)
        RETURN_IF_FAILED(layout->GetLineMetrics(lineMetrics.data(), count, &count));
    std::vector<std::size_t> lines{0};
    for (const auto& line : lineMetrics)
        lines.push_back(lines.back() + line.length);
    auto next                  = std::make_unique<PreparedLayout::State>();
    next->hasScripts           = scripts;
    const float documentHeight = metrics.height;
    if (scripts)
    {
        Detail::ScriptTextRenderer collector(nullptr, nullptr, layout.get(), projection, textOffset, {}, next->scripts, true);
        RETURN_IF_FAILED(layout->Draw(nullptr, &collector, 0.f, 0.f));
        if (collector.Result() == E_OUTOFMEMORY)
            return E_OUTOFMEMORY;
        if (collector.Result() == DWRITE_E_UNSUPPORTEDOPERATION)
            next->scripts.unsupported = true;
        else
            RETURN_IF_FAILED(collector.Result());
        std::sort(next->scripts.decorations.begin(), next->scripts.decorations.end(), [](const auto& a, const auto& b) {
            return a.baseline < b.baseline || (a.baseline == b.baseline && a.left < b.left);
        });
    }
    // Caret boxes stacked (W7.6, the argument at PreparedLayout::TryVisibleRange): one style throughout, no inline object
    // and no script run; in uniform spacing also printable ASCII only, so that one font places every line's first glyph.
    next->stackedCaretBoxes = ! object && objects.empty() && ! scripts;
    if (next->stackedCaretBoxes && ! projection.runs.empty())
    {
        std::size_t covered = 0u;
        for (const auto& run : projection.runs)
        {
            next->stackedCaretBoxes =
                next->stackedCaretBoxes && run.start == covered && run.flags == projection.runs.front().flags && run.heading == projection.runs.front().heading;
            covered += run.length;
        }
        next->stackedCaretBoxes = next->stackedCaretBoxes && covered == projection.text.size();
    }
    if (next->stackedCaretBoxes && (lineHeight > 0.0f || spacing.scripts))
        next->stackedCaretBoxes = std::ranges::all_of(
            projection.text, [](wchar_t unit) { return (unit >= L' ' && unit <= L'~') || unit == L'\n' || unit == L'\r' || unit == L'\t'; });
    if (lineMetrics.size() > kVisibleRangeHintLines)
    {
        next->lineTops.reserve(lineMetrics.size() + 1u);
        double top = 0.0;
        for (const auto& line : lineMetrics)
        {
            next->lineTops.push_back(static_cast<float>(top));
            top += line.height;
        }
        next->lineTops.push_back(static_cast<float>(top));
    }
    owner._projection   = std::move(projection);
    next->layout        = std::move(layout);
    next->clusters      = std::move(clusters);
    next->lines         = std::move(lines);
    next->lineMetrics   = std::move(lineMetrics);
    next->height        = documentHeight;
    next->drawingTop    = drawingTop;
    next->drawingBottom = std::max(drawingBottom, documentHeight + std::max(0.0f, overhang.bottom) + scriptBottomOutset);
    next->textLeft      = metrics.left;
    next->textWidth     = metrics.widthIncludingTrailingWhitespace;
    next->textOffset    = textOffset;
    owner._state.swap(next);
    ++owner._generation;
    return S_OK;
}
void PreparedLayout::Clear() noexcept
{
    if (_state)
    {
        // Prepare constructs the empty retirement containers fallibly. Swapping
        // individual buffers here neither allocates nor moves a Debug proxy
        // through a noexcept default/move constructor. Destroy the old graph.
        _projection.source.swap(_state->retirement.source);
        _projection.text.swap(_state->retirement.text);
        _projection.sourceToDisplay.swap(_state->retirement.sourceToDisplay);
        _projection.units.swap(_state->retirement.units);
        _projection.runs.swap(_state->retirement.runs);
    }
    _projection.revision = 0u;
    _projection.mode     = ViewMode::Source;
    _state.reset();
    ++_generation;
}
std::pair<float, float> PreparedLayout::DrawingVerticalBounds() const
{
    if (! _state)
        Failure::FailContract(E_INVALIDARG);
    return {_state->drawingTop, _state->drawingBottom};
}
std::span<const DWRITE_LINE_METRICS> PreparedLayout::LineMetrics() const
{
    if (! _state)
        Failure::FailContract(E_INVALIDARG);
    return _state->lineMetrics;
}
std::pair<float, float> PreparedLayout::HorizontalTextBounds() const
{
    if (! _state)
        Failure::FailContract(E_INVALIDARG);
    return {_state->textLeft, _state->textWidth};
}
float Detail::PreparedLayoutAccess::MinimumTextWidth(const PreparedLayout& owner)
{
    if (! owner._state)
        Failure::FailContract(E_INVALIDARG);
    float minimum{};
    Check(owner._state->layout->DetermineMinWidth(&minimum), "DetermineMinWidth");
    if (! std::isfinite(minimum) || minimum < 0.0f)
        Failure::FailContract(E_INVALIDARG);
    return minimum;
}
HRESULT PreparedLayout::TryHitTest(float x, float y, Hit& output) const
{
    if (! _state || ! std::isfinite(x) || ! std::isfinite(y))
        return E_INVALIDARG;
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS metrics{};
    const auto hr = _state->layout->HitTestPoint(x, y, &trailing, &inside, &metrics);
    if (FAILED(hr))
        return hr;
    const auto actual = static_cast<std::size_t>(metrics.textPosition) + (trailing ? metrics.length : 0u);
    auto position     = std::min<std::size_t>(actual > _state->textOffset ? actual - _state->textOffset : 0u, Content().text.size());
    const auto stop   = std::lower_bound(_state->clusters.begin(), _state->clusters.end(), position);
    if (stop != _state->clusters.end() && *stop != position)
        position = trailing ? *stop : (stop == _state->clusters.begin() ? 0u : *std::prev(stop));
    output = {position, trailing != FALSE, inside != FALSE};
    return S_OK;
}
Hit PreparedLayout::HitTest(float x, float y) const
{
    Hit output{};
    const auto hr = TryHitTest(x, y, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedLayout::TryCaret(std::size_t position, CaretGeometry& output) const
{
    return TryCaret(position, CaretAffinity::Downstream, output);
}
HRESULT PreparedLayout::TryCaret(std::size_t position, CaretAffinity affinity, CaretGeometry& output) const
{
    if (! _state || position > Content().text.size() || (affinity != CaretAffinity::Downstream && affinity != CaretAffinity::Upstream))
        return E_INVALIDARG;
    // Upstream differs only at a soft wrap: an interior visual line start whose
    // preceding unit is no hard break. It is drawn at the trailing edge of the
    // cluster that ends the upper line.
    const auto& text     = Content().text;
    const auto hardBreak = [](wchar_t unit) noexcept
    { return unit == L'\n' || unit == L'\r' || unit == L'\v' || unit == L'\f' || unit == L'\u0085' || unit == L'\u2028' || unit == L'\u2029'; };
    const bool upstream = affinity == CaretAffinity::Upstream && position > 0u && position < text.size() && ! hardBreak(text[position - 1u]) &&
                          std::binary_search(_state->lines.begin(), _state->lines.end(), position);
    const auto anchor   = upstream ? position - 1u : position;
    float x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS metrics{};
    ++::DxUi::Detail::Work().rich.caretHitTests;
    const auto hr = _state->layout->HitTestTextPosition(static_cast<UINT32>(anchor) + _state->textOffset, upstream ? TRUE : FALSE, &x, &y, &metrics);
    if (FAILED(hr))
        return hr;
    output = {x, y, metrics.height};
    return S_OK;
}
CaretGeometry PreparedLayout::Caret(std::size_t position) const
{
    CaretGeometry output{};
    const auto hr = TryCaret(position, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
CaretGeometry PreparedLayout::Caret(std::size_t position, CaretAffinity affinity) const
{
    CaretGeometry output{};
    const auto hr = TryCaret(position, affinity, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedLayout::TryRange(std::size_t first, std::size_t last, std::vector<D2D1_RECT_F>& output) const
{
    Failure::Scope failureScope;
    if (! _state || first > last || last > Content().text.size())
        return E_INVALIDARG;
    std::vector<D2D1_RECT_F> rectangles(0u);
    if (first != last)
    {
        constexpr float origin = 0.0f;
        UINT32 count           = 0;
        const auto query =
            _state->layout->HitTestTextRange(static_cast<UINT32>(first) + _state->textOffset, static_cast<UINT32>(last - first), 0, origin, nullptr, 0, &count);
        if (FAILED(query) && query != HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER))
            return query;
        std::vector<DWRITE_HIT_TEST_METRICS> metrics(count);
        if (count)
        {
            const auto hr = _state->layout->HitTestTextRange(
                static_cast<UINT32>(first) + _state->textOffset, static_cast<UINT32>(last - first), 0, origin, metrics.data(), count, &count);
            if (FAILED(hr))
                return hr;
            if (count > metrics.size())
                return E_UNEXPECTED;
        }
        rectangles.reserve(count);
        for (UINT32 index = 0u; index < count; ++index)
        {
            const auto& item = metrics[index];
            rectangles.push_back({item.left, item.top, item.left + item.width, item.top + item.height});
        }
    }
    output.swap(rectangles);
    return S_OK;
}
std::vector<D2D1_RECT_F> PreparedLayout::Range(std::size_t first, std::size_t last) const
{
    Failure::Scope failureScope;
    std::vector<D2D1_RECT_F> output(0u);
    const auto hr = TryRange(first, last, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return std::vector<D2D1_RECT_F>(output);
}
HRESULT PreparedLayout::TryPreviousCluster(std::size_t position, std::size_t& output) const
{
    if (! _state || position > Content().text.size())
        return E_INVALIDARG;
    const auto found = std::lower_bound(_state->clusters.begin(), _state->clusters.end(), position);
    output           = found == _state->clusters.begin() ? 0u : *std::prev(found);
    return S_OK;
}
HRESULT PreparedLayout::TryNextCluster(std::size_t position, std::size_t& output) const
{
    if (! _state || position > Content().text.size())
        return E_INVALIDARG;
    const auto found = std::upper_bound(_state->clusters.begin(), _state->clusters.end(), position);
    output           = found == _state->clusters.end() ? Content().text.size() : *found;
    return S_OK;
}
std::size_t PreparedLayout::PreviousCluster(std::size_t position) const
{
    std::size_t output{};
    const auto hr = TryPreviousCluster(position, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
std::size_t PreparedLayout::NextCluster(std::size_t position) const
{
    std::size_t output{};
    const auto hr = TryNextCluster(position, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedLayout::TryDeletionRange(std::size_t position, bool backwards, std::pair<std::size_t, std::size_t>& output) const
{
    if (! _state || position > Content().text.size())
        return E_INVALIDARG;
    const auto range = ::DxUi::GetTextElementDeletionRange(Content().text, position, backwards, _state->clusters);
    output           = {range.first, range.last};
    return S_OK;
}
std::pair<std::size_t, std::size_t> PreparedLayout::DeletionRange(std::size_t position, bool backwards) const
{
    std::pair<std::size_t, std::size_t> output{};
    const auto hr = TryDeletionRange(position, backwards, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedLayout::TryLineBoundary(std::size_t position, bool end, std::size_t& output) const
{
    if (! _state || position > Content().text.size())
        return E_INVALIDARG;
    const auto found = std::upper_bound(_state->lines.begin(), _state->lines.end(), position);
    if (! end)
        output = found == _state->lines.begin() ? 0u : *std::prev(found);
    else
    {
        auto result = found == _state->lines.end() ? Content().text.size() : *found;
        if (result > position && Content().text[result - 1u] == L'\n')
            --result;
        output = result;
    }
    return S_OK;
}
std::size_t PreparedLayout::LineBoundary(std::size_t position, bool end) const
{
    std::size_t output{};
    const auto hr = TryLineBoundary(position, end, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
HRESULT PreparedLayout::TryVisibleRange(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
{
    if (! _state || ! std::isfinite(top) || ! std::isfinite(bottom) || bottom < top)
        return E_INVALIDARG;
    const auto& lines = _state->lines;
    const auto count  = lines.size();
    HRESULT failure   = S_OK;
    const auto box    = [&](std::size_t index) -> CaretGeometry
    {
        CaretGeometry caret{};
        if (const auto hr = TryCaret(lines[index], caret); FAILED(hr))
            failure = hr;
        return caret;
    };
    bool search = _state->stackedCaretBoxes;
#if DXUI_ENABLE_DIAGNOSTICS
    search = search || Detail::testRichForceVisibleRangeSearch;
#endif
    if (! search)
    {
        // Stepping from the first line, which reads a caret box per line up to the window: the layouts whose caret
        // boxes are not known to be stacked (below) take it.
        std::optional<std::size_t> first;
        std::size_t last = 0u;
        for (std::size_t index = 0; index < count; ++index)
        {
            const auto caret = box(index);
            if (FAILED(failure))
                return failure;
            if (caret.y >= bottom)
                break;
            if (caret.y + caret.height > top)
            {
                if (! first)
                    first = lines[index];
                last = index + 1u < count ? lines[index + 1u] : Content().text.size();
            }
        }
        output = {first.value_or(0u), last};
        return S_OK;
    }
    // W7.6. The lines whose caret box (TryCaret at the line's first offset: DirectWrite's hit-test box) meets [top, bottom)
    // are one run of line indexes if the caret boxes are stacked, that is, a box's top and its bottom never decrease
    // from one line to the next. Preparation decides that (State::stackedCaretBoxes, set where the layout is built):
    // every line's caret box comes from the same face, size and spacing, so its offset inside its line and its height
    // are the same on every line; line tops strictly increase, and so do the boxes' tops and bottoms. That holds for text
    // of one style (every style run alike, covering the text), with no inline object and no script run, in natural
    // spacing (the box is then the line's own: the tests find its height equal to the line metrics' on every line) and in
    // uniform spacing for printable ASCII (one font on every line; a fallback font on a line's first glyph moves its box
    // inside the line, which a line-height multiplier below the font's height lets leave it). Other layouts step.
    // The run then starts at the first line whose box bottom lies below the window's top and ends before the first line
    // whose box top reaches the window's bottom: both are found by a search over the real caret boxes, which starts at the
    // line the sums of the line heights name (a hint: DirectWrite's caret tops are not those sums) and widens from it by
    // doubling steps, so the caret reads do not grow with the line number. The answer is the stepping scan's, which the
    // tests keep as the reference.
    const auto meetsTop = [&](std::size_t index)
    {
        const auto caret = box(index);
        return caret.y + caret.height > top;
    };
    const auto reachesBottom = [&](std::size_t index) { return box(index).y >= bottom; };
    const auto firstHint     = Detail::PreparedLayoutAccess::LineHint(*this, top);
    const auto firstVisible  = Detail::PreparedLayoutAccess::FirstLineWhere(count, firstHint, meetsTop, failure);
    if (FAILED(failure))
        return failure;
    if (firstVisible == count)
    {
        output = {0u, 0u};
        return S_OK;
    }
    // `reachesBottom` holds from some line on, and that line is not before the first visible one.
    // Measure the estimated viewport span from the actual first line so the second search
    // avoids repeating accumulated drift between the line sums and DirectWrite's caret positions.
    const auto bottomHint = Detail::PreparedLayoutAccess::LineHint(*this, bottom);
    const auto stopHint   = _state->lineTops.empty() ? bottomHint : firstVisible + (bottomHint - firstHint);
    const auto stop       = std::max(firstVisible, Detail::PreparedLayoutAccess::FirstLineWhere(count, stopHint, reachesBottom, failure));
    if (FAILED(failure))
        return failure;
    if (firstVisible >= stop)
    {
        output = {0u, 0u};
        return S_OK;
    }
    output = {lines[firstVisible], stop < count ? lines[stop] : Content().text.size()};
    return S_OK;
}
bool Detail::PreparedLayoutAccess::CaretBoxesStacked(const PreparedLayout& owner) noexcept
{
    return owner._state && owner._state->stackedCaretBoxes;
}
std::span<const std::size_t> Detail::PreparedLayoutAccess::LineStarts(const PreparedLayout& owner)
{
    if (! owner._state)
        Failure::FailContract(E_INVALIDARG);
    return owner._state->lines;
}
std::size_t Detail::PreparedLayoutAccess::LineHint(const PreparedLayout& owner, float y) noexcept
{
    if (! owner._state)
        return 0u;
    const auto& tops = owner._state->lineTops;
    if (tops.empty())
        return owner._state->lines.size() / 2u;
    // The line whose summed top is the last at or above y.
    const auto found = std::upper_bound(tops.begin(), tops.end(), y);
    return found == tops.begin() ? 0u : static_cast<std::size_t>(std::distance(tops.begin(), found)) - 1u;
}
std::pair<std::size_t, std::size_t> PreparedLayout::VisibleRange(float top, float bottom) const
{
    std::pair<std::size_t, std::size_t> output{};
    const auto hr = TryVisibleRange(top, bottom, output);
    if (FAILED(hr))
        Failure::FailContract(hr);
    return output;
}
bool Detail::PreparedLayoutAccess::ScriptTargetSupported(const PreparedLayout& owner, bool colorTargetAvailable) noexcept
{
    if (! owner._state)
        return false;
    if (! owner._state->hasScripts)
        return true;
    if (owner._state->scripts.unsupported)
        return false;
    if (! owner._state->scripts.requiresColor)
        return true;
    return colorTargetAvailable;
}
void PreparedLayout::Draw(ID2D1RenderTarget* target, ID2D1Brush* brush, D2D1_POINT_2F origin, const LinkDrawing* links) const
{
    const auto hr = TryDraw(target, brush, origin, links);
    if (FAILED(hr))
        Failure::FailContract(hr);
}
HRESULT PreparedLayout::TryDraw(ID2D1RenderTarget* target, ID2D1Brush* brush, D2D1_POINT_2F origin, const LinkDrawing* links) const
{
    Failure::Scope failureScope;
    if (! target || ! brush || ! _state)
        return E_INVALIDARG;
    const bool scripts = _state->hasScripts;
    if (scripts && _state->scripts.unsupported)
        return DWRITE_E_UNSUPPORTEDOPERATION;
    if (scripts && _state->scripts.requiresColor)
    {
        wil::com_ptr<ID2D1DeviceContext7> color;
        const auto hr = target->QueryInterface(IID_PPV_ARGS(color.put()));
        if (hr == E_NOINTERFACE)
            return DWRITE_E_UNSUPPORTEDOPERATION;
        if (FAILED(hr))
            return hr;
    }
    if (! links && ! scripts)
    {
        target->DrawTextLayout(origin, _state->layout.get(), brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
        return S_OK;
    }
    const LinkDrawing defaultDrawing{};
    if (! links)
        links = &defaultDrawing;
    if (! scripts && links->directSourceInkPreview)
    {
        HRESULT paintResult = S_OK;
        const auto drawn    = Detail::DrawSourceInkIfSupported(target,
                                                               brush,
                                                               _state->layout.get(),
                                                               _state->positioning.get(),
                                                               _state->textOffset,
                                                               _projection,
                                                               *links,
                                                               origin,
                                                               Detail::SourceInkColorContextLookup::QueryTarget,
                                                               &paintResult);
        if (FAILED(paintResult))
            return paintResult;
        if (drawn == Detail::SourceInkDrawResult::Drawn)
            return S_OK;
    }
    // SDK drawing attributes are borrowed for this synchronous owner-thread
    // raster call. Copies may share the layout; restore its canonical style
    // even when setting a later range fails. No brush survives a returning call.
    // Arm rollback before each fallible effect setter, including a failed one.
    bool drawingEffectAttempted = false;
    const auto restore          = wil::scope_exit([&]() noexcept
    {
        if (drawingEffectAttempted)
        {
            const auto hr = _state->layout->SetDrawingEffect(nullptr, {_state->textOffset, static_cast<UINT32>(_projection.text.size())});
            if (FAILED(hr))
                Failure::FailContract(hr); // Shared retained layout cannot safely keep a borrowed raster effect.
        }
        for (const auto& run : _projection.runs)
            if (run.flags & Link)
            {
                const DWRITE_TEXT_RANGE range{static_cast<UINT32>(run.start) + _state->textOffset, static_cast<UINT32>(run.length)};
                const auto hr = _state->layout->SetUnderline(TRUE, range);
                if (FAILED(hr))
                    Failure::FailContract(hr); // Every sharing owner requires the canonical underline state.
            }
    });
    const auto intersects       = [](const std::optional<MarkdownRange>& active, std::size_t first, std::size_t last) noexcept
    { return active && active->first < last && first < active->last; };
    if (links->emphasis && links->emphasisBrush)
    {
        const auto first = std::max(links->emphasis->first, links->displayOrigin);
        const auto last  = std::min(links->emphasis->last, links->displayOrigin + _projection.text.size());
        if (first < last)
        {
            drawingEffectAttempted = true;
            const auto hr          = _state->layout->SetDrawingEffect(
                links->emphasisBrush, {static_cast<UINT32>(first - links->displayOrigin) + _state->textOffset, static_cast<UINT32>(last - first)});
            if (FAILED(hr))
                return hr;
        }
    }
    for (auto ink = std::lower_bound(links->inkRanges.begin(),
                                     links->inkRanges.end(),
                                     links->displayOrigin,
                                     [](const TextInkRange& range, size_t first) { return range.display.last <= first; });
         ink != links->inkRanges.end() && ink->display.first < links->displayOrigin + _projection.text.size();
         ++ink)
    {
        const auto role = static_cast<size_t>(ink->role);
        if (role >= links->inkBrushes.size() || ! links->inkBrushes[role])
            continue;
        const auto first = std::max(ink->display.first, links->displayOrigin);
        const auto last  = std::min(ink->display.last, links->displayOrigin + _projection.text.size());
        const auto apply = [&](size_t begin, size_t end) -> HRESULT
        {
            if (begin < end)
            {
                drawingEffectAttempted = true;
                return _state->layout->SetDrawingEffect(
                    links->inkBrushes[role], {static_cast<UINT32>(begin - links->displayOrigin) + _state->textOffset, static_cast<UINT32>(end - begin)});
            }
            return S_OK;
        };
        if (links->inkExclusion && links->inkExclusion->first < last && first < links->inkExclusion->last)
        {
            auto hr = apply(first, std::min(last, links->inkExclusion->first));
            if (FAILED(hr))
                return hr;
            hr = apply(std::max(first, links->inkExclusion->last), last);
            if (FAILED(hr))
                return hr;
        }
        else
        {
            const auto hr = apply(first, last);
            if (FAILED(hr))
                return hr;
        }
    }
    for (const auto& run : _projection.runs)
        if (run.flags & Link)
        {
            const DWRITE_TEXT_RANGE range{static_cast<UINT32>(run.start) + _state->textOffset, static_cast<UINT32>(run.length)};
            const auto first = links->displayOrigin + run.start, last = first + run.length;
            const bool underline =
                (run.flags & Underline) || links->underline || intersects(links->hover, first, last) || intersects(links->caret, first, last);
            const auto underlineResult = _state->layout->SetUnderline(underline ? TRUE : FALSE, range);
            if (FAILED(underlineResult))
                return underlineResult;
            auto* linkBrush =
                links->emphasis && ! intersects(links->emphasis, first, last) && links->inactiveLinkBrush ? links->inactiveLinkBrush : links->brush;
            if (linkBrush)
            {
                drawingEffectAttempted = true;
                const auto hr          = _state->layout->SetDrawingEffect(linkBrush, range);
                if (FAILED(hr))
                    return hr;
            }
        }
    if (scripts)
    {
        Detail::ScriptTextRenderer renderer(target, brush, _state->layout.get(), _projection, _state->textOffset, origin, _state->scripts, false);
        const auto hr = _state->layout->Draw(nullptr, &renderer, origin.x, origin.y);
        if (FAILED(hr))
            return hr;
        if (FAILED(renderer.Result()))
            return renderer.Result();
    }
    else
        target->DrawTextLayout(origin, _state->layout.get(), brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
    return S_OK;
}
} // namespace DxUi::RichText
