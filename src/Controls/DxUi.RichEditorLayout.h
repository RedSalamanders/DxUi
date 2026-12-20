#pragma once
#include "DxUi.RichLayoutOptions.h"
#include "DxUi.RichSemanticGeometry.h"
#include "DxUi.RichSourceWindow.h"
#include "DxUi.TextElements.h"
#include "DxUi.TextWindow.h"
#include "Support/WorkCounters.h"
#include <optional>
#include <string_view>
#include <utility>

namespace DxUi::RichText::Detail
{
#if DXUI_ENABLE_DIAGNOSTICS
inline thread_local std::size_t testRichLayoutDrawCalls{};
#endif
// The collapsed visual erase of the rendered view (Backspace, Delete, Ctrl+Backspace, Ctrl+Delete) at a display position:
// the word rule or the text-element rule over a window of the display text around the position (the stored pieces there,
// read by unit), never the whole document (plan item W7.1). Each window starts and ends at a proven ASCII break (or the
// text's edge) and is doubled while the answer reaches a window edge that is not the text's, so the result equals the
// same rule over the whole text.
inline std::pair<std::size_t, std::size_t> SemanticEraseRange(const TextSequence& display, std::size_t position, bool byWord, bool backwards)
{
    const auto length = display.size();
    const auto unitAt = [&display](std::size_t index) { return display[index]; };
    position          = (std::min)(position, length);
    if (byWord)
        return backwards ? std::pair{WindowedPreviousWordBoundary(length, position, unitAt), position}
                         : std::pair{position, WindowedNextWordBoundary(length, position, unitAt)};
    const auto stableLeft = [&](std::size_t at)
    {
        while (at && at < length && ! StableSourceBreak(unitAt(at - 1u), unitAt(at)))
            --at;
        return at;
    };
    const auto stableRight = [&](std::size_t at)
    {
        while (at && at < length && ! StableSourceBreak(unitAt(at - 1u), unitAt(at)))
            ++at;
        return at;
    };
    for (std::size_t span = kWordWindowUnits;; span *= 2u)
    {
        const auto first = stableLeft(position > span ? position - span : 0u);
        const auto last  = stableRight(position + (std::min)(span, length - position));
        std::wstring text(last - first, L'\0');
        for (auto index = first; index < last; ++index)
            text[index - first] = unitAt(index);
        ::DxUi::Detail::Work().rich.documentBytesCopied += text.size() * sizeof(wchar_t);
        const auto element = GetTextElementDeletionRange(text, position - first, backwards);
        if ((element.first || ! first) && (element.last < text.size() || last == length))
            return {first + element.first, first + element.last};
    }
}
// The retained control keeps its v0 behavior until semantic rendering is
// explicitly enabled. Each target stages its complete graph before switching;
// a new source request cannot mix one map with the other engine's geometry.
// Existing identity/RAII/reference traits intentionally delete these implicit operations.
// Preserve aggregate and overload behavior. Owner: DxUi maintainers; review: 2027-01-31.
#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class RichEditorLayout
{
public:
    LayoutPreparationStatus BeginPreparation(IDWriteFactory* factory,
                                             SourceSnapshot source,
                                             std::uint64_t revision,
                                             ViewMode mode,
                                             const LayoutOptions& options,
                                             std::shared_ptr<const SemanticDocument> document   = {},
                                             ID2D1Factory* drawing                              = nullptr,
                                             FlowchartResourceEpoch epochs                      = {},
                                             std::shared_ptr<const RichImageResourceSet> images = {},
                                             ID2D1RenderTarget* raster                          = nullptr)
    {
        const bool wasPartial = Partial();
        const bool semantic   = mode == ViewMode::Rich && static_cast<bool>(document);
        const auto result     = semantic ? _semantic.Begin(factory, std::move(document), options, drawing, epochs, std::move(images), raster)
                                         : _v0.BeginPreparation(factory, std::move(source), revision, mode, options);
        if (result == LayoutPreparationStatus::Failed)
        {
            _beginResult = semantic ? _semantic.Result() : _v0.Result();
            return result;
        }
        _beginResult       = S_OK;
        _requestedSemantic = semantic;
        if (semantic)
            _v0.CancelPreparation();
        else
            _semantic.Cancel();
        if (result == LayoutPreparationStatus::Complete)
            Publish(wasPartial);
        else
            RetireViewportPublication(wasPartial);
        return result;
    }
    HRESULT Result() const noexcept
    {
        return _beginResult;
    }
    // The viewport (document DIPs, read again on every advance) orders v0 chunk preparation: chunks meeting it are laid
    // first and published as a partial publication before any other chunk (W7.3).
    LayoutAdvance AdvancePreparation(LayoutWorkBudget budget = {}, const DocumentViewport& viewport = {})
    {
        const bool wasPartial = Partial();
        const auto before     = _v0.Generation();
        LayoutAdvance result;
        if (_requestedSemantic)
            result = _semantic.Advance(budget);
        else
            result = PreparedDocumentLayoutAccess::Advance(_v0, budget, viewport);
        if (result.status == LayoutPreparationStatus::Complete)
            Publish(wasPartial);
        else if (result.status == LayoutPreparationStatus::Pending && ! _requestedSemantic && PreparedDocumentLayoutAccess::Partial(_v0) &&
                 _v0.Generation() != before)
        {
            // Only the viewport paint reads the partial graph. The old complete engine and its cache remain available
            // if this switch is cancelled or fails before it publishes a complete graph.
            ++_generation;
            _activeSemantic      = false;
            _viewportPublication = true;
        }
        else
            RetireViewportPublication(wasPartial);
        return result;
    }
    // True once after an advance published the viewport's chunks while the rest of the preparation continues.
    bool TakeViewportPublication() noexcept
    {
        return std::exchange(_viewportPublication, false);
    }
    // The published v0 geometry is a partial publication: not Ready(), drawable in its laid chunks only.
    bool Partial() const noexcept
    {
        return ! _requestedSemantic && PreparedDocumentLayoutAccess::Partial(_v0);
    }
    [[nodiscard]] HRESULT DrawPartial(ID2D1RenderTarget* target, ID2D1Brush* brush, D2D1_POINT_2F origin, float top, float bottom) const
    {
#if DXUI_ENABLE_DIAGNOSTICS
        if (Partial())
            ++testRichLayoutDrawCalls;
#endif
        return Partial() ? PreparedDocumentLayoutAccess::DrawPartial(_v0, target, brush, origin, top, bottom) : E_UNEXPECTED;
    }
    [[nodiscard]] HRESULT PartialSourceTop(std::size_t source, float& y, float* height = nullptr) const
    {
        return Partial() ? PreparedDocumentLayoutAccess::PartialSourceTop(_v0, source, y, height) : E_UNEXPECTED;
    }
    std::span<const NativeObjectRejection> RejectedNativeObjects() const noexcept
    {
        return _requestedSemantic ? _semantic.RejectedNativeObjects() : std::span<const NativeObjectRejection>{};
    }
    void CancelPreparation() noexcept
    {
        const bool wasPartial = Partial();
        _v0.CancelPreparation();
        _semantic.Cancel();
        _requestedSemantic = _lastCompleteSemantic;
        RetireViewportPublication(wasPartial);
    }
    void Invalidate() noexcept
    {
        const bool wasPartial = Partial();
        _v0.Invalidate();
        _semantic.Invalidate();
        _requestedSemantic = _lastCompleteSemantic;
        RetireViewportPublication(wasPartial);
        _viewportPublication = false;
    }
    void Clear() noexcept
    {
        _v0.Clear();
        _semantic.Clear();
        _activeSemantic = _lastCompleteSemantic = _requestedSemantic = false;
        _hasPublication = _viewportPublication = false;
        ++_generation;
    }
    bool Ready() const noexcept
    {
        return _activeSemantic ? _semantic.Ready() : _v0.Ready();
    }
    bool HasPendingPreparation() const noexcept
    {
        return _requestedSemantic ? _semantic.Pending() : _v0.HasPendingPreparation();
    }
    std::uint64_t Revision() const noexcept
    {
        return _activeSemantic ? _semantic.Revision() : _v0.Revision();
    }
    std::uint64_t Generation() const noexcept
    {
        return _generation;
    }
    float Height() const noexcept
    {
        return _activeSemantic ? _semantic.Height() : _v0.Height();
    }
    float Width() const noexcept
    {
        return _activeSemantic ? _semantic.Width() : _v0.Width();
    }
    std::size_t SourceLength() const
    {
        return _activeSemantic ? _semantic.Document().Map().SourceLength() : _v0.SourceLength();
    }
    std::size_t DisplayLength() const
    {
        return _activeSemantic ? _semantic.Document().Map().DisplayLength() : _v0.DisplayLength();
    }
    wchar_t DisplayUnit(std::size_t index) const
    {
        return _activeSemantic ? _semantic.Document().Map().DisplayUnitAt(index) : _v0.DisplayUnit(index);
    }
    bool SourceMatches(std::wstring_view source) const
    {
        return _activeSemantic ? _semantic.Document().Syntax()->Source() == source : _v0.SourceMatches(source);
    }
    std::size_t ToDisplay(std::size_t source) const
    {
        return _activeSemantic ? _semantic.Document().Map().ToDisplay(source) : _v0.ToDisplay(source);
    }
    [[nodiscard]] HRESULT TryToDisplay(std::size_t source, std::size_t& output) const
    {
        if (! _activeSemantic)
            return _v0.TryToDisplay(source, output);
        return _semantic.Document().Map().TryToDisplay(source, MappingAffinity::Leading, output) == SourceResult::Success ? S_OK : E_INVALIDARG;
    }
    std::size_t ToSource(std::size_t display, bool trailing = false) const
    {
        return _activeSemantic ? _semantic.Document().Map().ToSource(display, trailing ? MappingAffinity::Trailing : MappingAffinity::Leading)
                               : _v0.ToSource(display, trailing);
    }
    std::size_t SourceBoundary(std::size_t display) const
    {
        return _activeSemantic ? _semantic.Document().Map().ToSource(display) : _v0.SourceBoundary(display);
    }
    std::wstring DisplayText() const
    {
        if (! _activeSemantic)
            return _v0.DisplayText();
        const auto display = _semantic.Document().Map().Display();
        auto& work         = ::DxUi::Detail::Work().rich;
        work.documentBytesCopied += display.size() * sizeof(wchar_t);
        if (! display.empty())
            ++work.documentFlattens;
        std::wstring text(0u, L' ');
        display.CopyTo(text);
        return text;
    }
    // The prepared display text without a copy when the semantic map holds it in one stored piece (valid while this layout
    // is unchanged); empty otherwise, and for the block-based v0 projection: callers then read through DisplayUnit.
    std::optional<std::wstring_view> ContiguousDisplayText() const
    {
        if (! _activeSemantic)
            return std::nullopt;
        const auto display = _semantic.Document().Map().Display();
        std::wstring_view view;
        return RichText::Detail::TextWindow::Piece(display, 0u, display.size(), view) ? std::optional(view) : std::nullopt;
    }
    std::size_t ChunkCount() const noexcept
    {
        return _activeSemantic ? _semantic.BoxCount() : _v0.ChunkCount();
    }
    LayoutPreparation LastPreparation() const noexcept
    {
        return _activeSemantic && _semantic.Ready()
                   ? LayoutPreparation{_semantic.BoxCount() - _semantic.ReusedBoxCount(), _semantic.ReusedBoxCount(), SourceLength(), 0u, 0u, 0u}
                   : _v0.LastPreparation();
    }
    bool UsesWholeGeometry() const noexcept
    {
        return ! _activeSemantic && _v0.UsesWholeGeometry();
    }
    bool UsesWholeRaster() const noexcept
    {
        return ! _activeSemantic && _v0.UsesWholeRaster();
    }
    Hit HitTest(float x, float y) const
    {
        return _activeSemantic ? _semantic.HitTest(x, y) : _v0.HitTest(x, y);
    }
    [[nodiscard]] HRESULT TryHitTest(float x, float y, Hit& output) const
    {
        return _activeSemantic ? _semantic.TryHitTest(x, y, output) : _v0.TryHitTest(x, y, output);
    }
    CaretGeometry Caret(std::size_t display) const
    {
        return _activeSemantic ? _semantic.Caret(display) : _v0.Caret(display);
    }
    [[nodiscard]] HRESULT TryCaret(std::size_t display, CaretGeometry& output) const
    {
        return _activeSemantic ? _semantic.TryCaret(display, output) : _v0.TryCaret(display, output);
    }
    CaretGeometry SourceCaret(std::size_t source, std::size_t site = MarkdownNoNode) const
    {
        return _activeSemantic ? _semantic.SourceCaret(source, site) : _v0.Caret(_v0.ToDisplay(source));
    }
    [[nodiscard]] HRESULT TrySourceCaret(std::size_t source, std::size_t site, CaretGeometry& output) const
    {
        return TrySourceCaret(source, site, CaretAffinity::Downstream, output);
    }
    CaretGeometry Caret(std::size_t display, CaretAffinity affinity) const
    {
        return _activeSemantic ? _semantic.Caret(display) : _v0.Caret(display, affinity);
    }
    CaretGeometry SourceCaret(std::size_t source, std::size_t site, CaretAffinity affinity) const
    {
        return _activeSemantic ? _semantic.SourceCaret(source, site, affinity) : _v0.Caret(_v0.ToDisplay(source), affinity);
    }
    [[nodiscard]] HRESULT TrySourceCaret(std::size_t source, std::size_t site, CaretAffinity affinity, CaretGeometry& output) const
    {
        if (_activeSemantic)
            return _semantic.TrySourceCaret(source, site, output, affinity);
        std::size_t display{};
        if (const auto status = _v0.TryToDisplay(source, display); FAILED(status))
            return status;
        return _v0.TryCaret(display, affinity, output);
    }
    SourceCaretHit HitTestSource(float x, float y) const
    {
        CaretAffinity affinity{};
        return HitTestSource(x, y, affinity);
    }
    // A hit on a cluster's trailing edge keeps a caret at the end of a wrapped line.
    SourceCaretHit HitTestSource(float x, float y, CaretAffinity& affinity) const
    {
        if (_activeSemantic)
        {
            const auto hit = _semantic.HitTestSource(x, y);
            affinity       = hit.affinity;
            return hit;
        }
        const auto hit = _v0.HitTest(x, y);
        affinity       = hit.trailing ? CaretAffinity::Upstream : CaretAffinity::Downstream;
        return {_v0.ToSource(hit.position, hit.trailing), MarkdownNoNode, affinity};
    }
    [[nodiscard]] HRESULT TryHitTestSource(float x, float y, SourceCaretHit& output) const
    {
        if (_activeSemantic)
            return _semantic.TryHitTestSource(x, y, output);
        Hit hit{};
        if (const auto status = _v0.TryHitTest(x, y, hit); FAILED(status))
            return status;
        std::size_t source{};
        if (const auto status = _v0.TryToSource(hit.position, hit.trailing, source); FAILED(status))
            return status;
        output = {source, MarkdownNoNode, hit.trailing ? CaretAffinity::Upstream : CaretAffinity::Downstream};
        return S_OK;
    }
    std::pair<std::size_t, std::size_t> VisibleSourceRange(float top, float bottom) const
    {
        if (_activeSemantic)
            return _semantic.VisibleSourceRange(top, bottom);
        const auto range = _v0.VisibleRange(top, bottom);
        return {_v0.ToSource(range.first), _v0.ToSource(range.second, true)};
    }
    [[nodiscard]] HRESULT TryVisibleSourceRange(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
    {
        if (_activeSemantic)
            return _semantic.TryVisibleSourceRange(top, bottom, output);
        std::pair<std::size_t, std::size_t> range{}, result{};
        if (const auto status = _v0.TryVisibleRange(top, bottom, range); FAILED(status))
            return status;
        if (const auto status = _v0.TryToSource(range.first, false, result.first); FAILED(status))
            return status;
        if (const auto status = _v0.TryToSource(range.second, true, result.second); FAILED(status))
            return status;
        output = result;
        return S_OK;
    }
    std::vector<D2D1_RECT_F> Range(std::size_t first, std::size_t last) const
    {
        return _activeSemantic ? _semantic.Range(first, last) : _v0.Range(first, last);
    }
    [[nodiscard]] HRESULT TryRange(std::size_t first, std::size_t last, std::vector<D2D1_RECT_F>& output) const
    {
        return _activeSemantic ? _semantic.TryRange(first, last, output) : _v0.TryRange(first, last, output);
    }
    std::vector<D2D1_RECT_F> SourceRange(std::size_t first, std::size_t last) const
    {
        return _activeSemantic ? _semantic.SourceRange({first, last}) : _v0.Range(_v0.ToDisplay(first), _v0.ToDisplay(last));
    }
    [[nodiscard]] HRESULT TrySourceRange(std::size_t first, std::size_t last, std::vector<D2D1_RECT_F>& output) const
    {
        if (_activeSemantic)
            return _semantic.TrySourceRange({first, last}, output);
        if (first > last)
            return E_INVALIDARG;
        std::size_t displayFirst{}, displayLast{};
        if (const auto status = _v0.TryToDisplay(first, displayFirst); FAILED(status))
            return status;
        if (const auto status = _v0.TryToDisplay(last, displayLast); FAILED(status))
            return status;
        return _v0.TryRange(displayFirst, displayLast, output);
    }
    std::size_t PreviousCluster(std::size_t display) const
    {
        return _activeSemantic ? _semantic.PreviousCluster(display) : _v0.PreviousCluster(display);
    }
    [[nodiscard]] HRESULT TryPreviousCluster(std::size_t display, std::size_t& output) const
    {
        return _activeSemantic ? _semantic.TryPreviousCluster(display, output) : _v0.TryPreviousCluster(display, output);
    }
    std::size_t NextCluster(std::size_t display) const
    {
        return _activeSemantic ? _semantic.NextCluster(display) : _v0.NextCluster(display);
    }
    [[nodiscard]] HRESULT TryNextCluster(std::size_t display, std::size_t& output) const
    {
        return _activeSemantic ? _semantic.TryNextCluster(display, output) : _v0.TryNextCluster(display, output);
    }
    std::pair<std::size_t, std::size_t> DeletionRange(std::size_t display, bool backwards) const
    {
        return _activeSemantic ? _semantic.DeletionRange(display, backwards) : _v0.DeletionRange(display, backwards);
    }
    [[nodiscard]] HRESULT TryDeletionRange(std::size_t display, bool backwards, std::pair<std::size_t, std::size_t>& output) const
    {
        return _activeSemantic ? _semantic.TryDeletionRange(display, backwards, output) : _v0.TryDeletionRange(display, backwards, output);
    }
    std::size_t LineBoundary(std::size_t display, bool end) const
    {
        return _activeSemantic ? _semantic.LineBoundary(display, end) : _v0.LineBoundary(display, end);
    }
    [[nodiscard]] HRESULT TryLineBoundary(std::size_t display, bool end, std::size_t& output) const
    {
        return _activeSemantic ? _semantic.TryLineBoundary(display, end, output) : _v0.TryLineBoundary(display, end, output);
    }
    std::pair<std::size_t, std::size_t> VisibleRange(float top, float bottom) const
    {
        return _activeSemantic ? _semantic.VisibleRange(top, bottom) : _v0.VisibleRange(top, bottom);
    }
    [[nodiscard]] HRESULT TryVisibleRange(float top, float bottom, std::pair<std::size_t, std::size_t>& output) const
    {
        return _activeSemantic ? _semantic.TryVisibleRange(top, bottom, output) : _v0.TryVisibleRange(top, bottom, output);
    }
    void Draw(ID2D1RenderTarget* target,
              ID2D1Brush* brush,
              ID2D1Brush* decoration,
              D2D1_POINT_2F origin,
              float top,
              float bottom,
              ID2D1Brush* fill                         = nullptr,
              float imageOpacity                       = 1.0f,
              const LinkDrawing* links                 = nullptr,
              ID2D1Brush* quoteFill                    = nullptr,
              const DiagramColorContext* diagramColors = nullptr,
              ID2D1Brush* calloutAccent                = nullptr,
              ID2D1Brush* propertiesInk                = nullptr,
              bool diagramContentInk                   = false,
              ID2D1Brush* diagramLabelFill             = nullptr,
              const CalloutPalette* callouts           = nullptr) const
    {
#if DXUI_ENABLE_DIAGNOSTICS
        ++testRichLayoutDrawCalls;
#endif
        if (_activeSemantic)
            _semantic.Draw(target,
                           brush,
                           decoration,
                           origin,
                           top,
                           bottom,
                           fill,
                           imageOpacity,
                           links,
                           quoteFill,
                           diagramColors,
                           calloutAccent,
                           propertiesInk,
                           diagramContentInk,
                           diagramLabelFill,
                           callouts);
        else
            _v0.Draw(target, brush, origin, top, bottom, links);
    }
    [[nodiscard]] HRESULT TryDraw(ID2D1RenderTarget* target,
                                  ID2D1Brush* brush,
                                  ID2D1Brush* decoration,
                                  D2D1_POINT_2F origin,
                                  float top,
                                  float bottom,
                                  ID2D1Brush* fill                         = nullptr,
                                  float imageOpacity                       = 1.0f,
                                  const LinkDrawing* links                 = nullptr,
                                  ID2D1Brush* quoteFill                    = nullptr,
                                  const DiagramColorContext* diagramColors = nullptr,
                                  ID2D1Brush* calloutAccent                = nullptr,
                                  ID2D1Brush* propertiesInk                = nullptr,
                                  bool diagramContentInk                   = false,
                                  ID2D1Brush* diagramLabelFill             = nullptr,
                                  const CalloutPalette* callouts           = nullptr) const
    {
#if DXUI_ENABLE_DIAGNOSTICS
        ++testRichLayoutDrawCalls;
#endif
        return _activeSemantic ? _semantic.TryDraw(target,
                                                   brush,
                                                   decoration,
                                                   origin,
                                                   top,
                                                   bottom,
                                                   fill,
                                                   imageOpacity,
                                                   links,
                                                   quoteFill,
                                                   diagramColors,
                                                   calloutAccent,
                                                   propertiesInk,
                                                   diagramContentInk,
                                                   diagramLabelFill,
                                                   callouts)
                               : _v0.TryDraw(target, brush, origin, top, bottom, links);
    }
    bool Semantic() const noexcept
    {
        return _activeSemantic;
    }
    const PreparedSemanticGeometry* SemanticGeometry() const noexcept
    {
        return _activeSemantic && _semantic.Ready() ? &_semantic : nullptr;
    }
    // The semantic geometry's cache of line number and badge layouts (W7.6): what it holds, and its release.
    std::size_t CodeLayoutCacheEntries() const noexcept
    {
        return _semantic.CodeLayoutCacheEntries();
    }
    std::uint64_t CodeLayoutCacheBytes() const noexcept
    {
        return _semantic.CodeLayoutCacheBytes();
    }
    void ReleaseCodeLayoutCache() noexcept
    {
        _semantic.ReleaseCodeLayoutCache();
    }

private:
    HRESULT _beginResult = S_OK;
    void RetireViewportPublication(bool wasPartial) noexcept
    {
        if (wasPartial && ! Partial())
        {
            ++_generation;
            _activeSemantic      = _lastCompleteSemantic;
            _viewportPublication = false;
        }
    }
    void Publish(bool wasPartial) noexcept
    {
        const auto targetGeneration = _requestedSemantic ? _semantic.Generation() : _v0.Generation();
        if (wasPartial || ! _hasPublication || _lastCompleteSemantic != _requestedSemantic || targetGeneration != _targetGeneration)
            ++_generation;
        _hasPublication      = true;
        _viewportPublication = false;
        _activeSemantic = _lastCompleteSemantic = _requestedSemantic;
        _targetGeneration                       = targetGeneration;
        if (_activeSemantic)
            _v0.Clear();
        else
            _semantic.Clear();
    }
    PreparedDocumentLayout _v0;
    PreparedSemanticGeometry _semantic;
    std::uint64_t _generation{}, _targetGeneration{};
    // While v0 has a partial publication, queries use its pending path and the last complete engine stays retained.
    bool _activeSemantic{}, _lastCompleteSemantic{}, _requestedSemantic{}, _hasPublication{}, _viewportPublication{};
};
#pragma warning(pop)
} // namespace DxUi::RichText::Detail
