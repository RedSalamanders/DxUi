#pragma once
#include <DxUi/RichTextLayout.h>
#include <algorithm>
#include <iterator>
#include <limits>
#include <span>
#include <vector>

namespace DxUi::RichText::Detail
{
// A measured line or an object/row that needs one intact placement. Coordinates
// are in the same logical flow as the native layouts, before they are paginated.
struct PaperBand
{
    float top{}, bottom{};
    bool wide{}, keepWithNext{};
};
struct PaperSpan
{
    float top{}, bottom{}, scale = 1.f;
    D2D1_RECT_F bounds{};

    [[nodiscard]] D2D1_POINT_2F Place(float x, float y) const noexcept
    {
        return {bounds.left + x * scale, bounds.top + (y - top) * scale};
    }
};

class PaperFlow
{
public:
    explicit PaperFlow(PaperLayout paper) : _paper(paper), _pages(0u), _spans(0u)
    {
    }
    // The caller supplies measured non-overlapping bands in source order. The
    // result retains one span per uninterrupted column or full-width region.
    void Prepare(std::span<const PaperBand> bands)
    {
        AddPage();
        const float bottom = _paper.heightDip - _paper.bottomDip;
        float columnStart  = _paper.topDip;
        unsigned column{};
        bool spanOpen{}, wasWide{};
        for (std::size_t index = 0u; index < bands.size(); ++index)
        {
            const auto band    = bands[index];
            const auto pageTop = PageTop(_pages.size() - 1u);
            if (spanOpen && wasWide != band.wide)
            {
                columnStart = _spans.back().bounds.bottom - pageTop;
                spanOpen    = false;
            }
            wasWide              = band.wide;
            const bool together  = band.keepWithNext && index + 1u < bands.size() && bands[index + 1u].wide == band.wide &&
                                   bands[index + 1u].bottom - band.top <= bottom - _paper.topDip;
            const float required = together ? bands[index + 1u].bottom : band.bottom;
            if (spanOpen)
            {
                auto& span = _spans.back();
                if (span.scale == 1.f && span.bounds.top - pageTop + required - span.top <= bottom)
                {
                    span.bottom        = band.bottom;
                    span.bounds.bottom = span.bounds.top + band.bottom - span.top;
                    continue;
                }
                if (band.wide || column + 1u == _paper.columns)
                {
                    AddPage();
                    column      = 0u;
                    columnStart = _paper.topDip;
                }
                else
                    ++column;
            }
            if (required - band.top > bottom - columnStart && columnStart > _paper.topDip)
            {
                AddPage();
                column      = 0u;
                columnStart = _paper.topDip;
            }
            const auto width = _paper.WidthFor(band.wide);
            const auto left  = _paper.leftDip + static_cast<float>(column) * (width + _paper.columnGapDip);
            const auto top   = PageTop(_pages.size() - 1u) + columnStart;
            const auto scale = (std::min)(1.f, (bottom - columnStart) / (band.bottom - band.top));
            _spans.push_back({band.top, band.bottom, scale, {left, top, left + width, top + (band.bottom - band.top) * scale}});
            ++_pages.back().count;
            spanOpen = true;
        }
        _scale = _paper.viewScale;
        if (_scale != 1.f)
            for (auto& span : _spans)
            {
                span.scale *= _scale;
                span.bounds = {span.bounds.left * _scale, span.bounds.top * _scale, span.bounds.right * _scale, span.bounds.bottom * _scale};
            }
    }

    [[nodiscard]] std::size_t PageCount() const noexcept
    {
        return _pages.size();
    }
    [[nodiscard]] float Width() const noexcept
    {
        return _paper.widthDip * _scale;
    }
    [[nodiscard]] float Height() const noexcept
    {
        return _pages.empty() ? 0.f : PageTop(_pages.size() - 1u) + PageHeight();
    }
    [[nodiscard]] float PageTop(std::size_t index) const noexcept
    {
        return static_cast<float>(index) * Stride();
    }
    [[nodiscard]] float PageHeight() const noexcept
    {
        return _paper.heightDip * _scale;
    }
    [[nodiscard]] float Stride() const noexcept
    {
        return (_paper.heightDip + _paper.pageGapDip) * _scale;
    }
    [[nodiscard]] std::size_t PageAt(float y) const noexcept
    {
        return static_cast<std::size_t>(std::clamp(y / Stride(), 0.f, static_cast<float>(_pages.size() - 1u)));
    }
    [[nodiscard]] std::span<const PaperSpan> SpansAt(std::size_t page) const noexcept
    {
        return std::span(_spans).subspan(_pages[page].first, _pages[page].count);
    }
    template <class Visitor> void VisitVisible(float top, float bottom, Visitor&& visit) const
    {
        const auto last = PageAt(bottom);
        for (auto page = PageAt(top); page <= last; ++page)
            for (const auto& span : SpansAt(page))
            {
                const auto first = (std::max)(top, span.bounds.top), end = (std::min)(bottom, span.bounds.bottom);
                if (end > first)
                    visit(span, span.top + (first - span.bounds.top) / span.scale, span.top + (end - span.bounds.top) / span.scale);
            }
    }

    template <class Reader> HRESULT VisibleRange(float top, float bottom, Reader&& read, std::pair<std::size_t, std::size_t>& output) const
    {
        std::optional<std::pair<std::size_t, std::size_t>> range;
        HRESULT result = S_OK;
        VisitVisible(top,
                     bottom,
                     [&](const PaperSpan&, float first, float last)
        {
            if (FAILED(result))
                return;
            std::pair<std::size_t, std::size_t> current{};
            result = read(first, last, current);
            if (! range)
                range = current;
            else
            {
                range->first  = (std::min)(range->first, current.first);
                range->second = (std::max)(range->second, current.second);
            }
        });
        if (SUCCEEDED(result))
        {
            if (range)
                output = *range;
            else
            {
                const auto position = Hit(0.f, top).y;
                result              = read(position, position, output);
            }
        }
        return result;
    }
    [[nodiscard]] const PaperSpan* ForFlow(float y) const noexcept
    {
        if (_spans.empty())
            return nullptr;
        const auto found = std::upper_bound(_spans.begin(), _spans.end(), y, [](float at, const PaperSpan& span) { return at < span.top; });
        return found == _spans.begin() ? &_spans.front() : &*std::prev(found);
    }

    [[nodiscard]] D2D1_POINT_2F Hit(float x, float y) const noexcept
    {
        const PaperSpan* chosen{};
        float distance  = std::numeric_limits<float>::max();
        const auto page = PageAt(y);
        for (const auto& span : SpansAt(page))
        {
            const auto& bounds   = span.bounds;
            const auto dx        = x - std::clamp(x, bounds.left, bounds.right);
            const auto dy        = y - std::clamp(y, bounds.top, bounds.bottom);
            const auto candidate = dx * dx + dy * dy;
            if (! chosen || candidate < distance)
            {
                chosen   = &span;
                distance = candidate;
            }
        }
        if (! chosen)
            return {x, y};
        return {(x - chosen->bounds.left) / chosen->scale,
                std::clamp(chosen->top + (y - chosen->bounds.top) / chosen->scale, chosen->top, std::nextafter(chosen->bottom, chosen->top))};
    }
    [[nodiscard]] CaretGeometry Place(CaretGeometry caret) const noexcept
    {
        if (const auto* span = ForFlow(caret.y + caret.height * .5f))
        {
            const auto position = span->Place(caret.x, caret.y);
            return {position.x, position.y, caret.height * span->scale};
        }
        return caret;
    }
    void Place(std::vector<D2D1_RECT_F>& rectangles) const
    {
        // A DirectWrite selection rectangle is confined to one measured line.
        // Object and element extents use the per-span clipping route instead.
        for (auto& rectangle : rectangles)
            if (const auto* span = ForFlow((rectangle.top + rectangle.bottom) * .5f))
            {
                const auto first = span->Place(rectangle.left, rectangle.top);
                const auto last  = span->Place(rectangle.right, rectangle.bottom);
                rectangle        = {first.x, first.y, last.x, last.y};
            }
    }

    [[nodiscard]] D2D1_RECT_F Extent(D2D1_RECT_F rectangle) const noexcept
    {
        if (_spans.empty())
            return rectangle;
        std::optional<D2D1_RECT_F> bounds;
        for (auto span = ForFlow(rectangle.top); span != _spans.data() + _spans.size() && span->top <= rectangle.bottom; ++span)
        {
            if (span->bottom < rectangle.top)
                continue;
            const auto first = span->Place(rectangle.left, (std::max)(rectangle.top, span->top));
            const auto last  = span->Place(rectangle.right, (std::min)(rectangle.bottom, span->bottom));
            if (! bounds)
                bounds = D2D1_RECT_F{first.x, first.y, last.x, last.y};
            else
            {
                bounds->left   = (std::min)(bounds->left, first.x);
                bounds->top    = (std::min)(bounds->top, first.y);
                bounds->right  = (std::max)(bounds->right, last.x);
                bounds->bottom = (std::max)(bounds->bottom, last.y);
            }
        }
        return bounds.value_or(rectangle);
    }

private:
    struct Page
    {
        std::size_t first{}, count{};
    };
    void AddPage()
    {
        _pages.push_back({_spans.size(), 0u});
    }

    PaperLayout _paper;
    float _scale = 1.f;
    std::vector<Page> _pages;
    std::vector<PaperSpan> _spans;
};
} // namespace DxUi::RichText::Detail
