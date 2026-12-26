#pragma once
#include "Support/CountedCreation.h"
#include <DxUi/RichTextLayout.h>
#include <algorithm>
#include <array>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <string_view>
#include <vector>
#include <wil/result.h>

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
    PaperFlow(const PaperFlow&)            = delete;
    PaperFlow& operator=(const PaperFlow&) = delete;
    HRESULT PrepareHeader(IDWriteFactory& factory, const PaperHeading* heading, const wchar_t* bodyFamily, float bodySize, const PaperFlow* previous)
    {
        const auto title = heading ? std::wstring_view(heading->runningTitle) : std::wstring_view{};
        if (title.empty() && ! _paper.pageNumbers)
            return S_OK;
        const auto fontSize = (std::min)(12.f, bodySize * .78f);
        const auto reserved = fontSize * 1.7f;
        if (_paper.heightDip - _paper.bottomDip > reserved + 1.f)
            _paper.topDip = (std::max)(_paper.topDip, reserved);
        const auto height = _paper.topDip * .62f;
        if (height <= 0.f)
            return S_OK;
        const auto family = heading && ! heading->runningFontFamily.empty() ? heading->runningFontFamily.c_str() : bodyFamily;
        const auto width  = _paper.WidthFor(true);
        const auto size   = (std::min)(fontSize, height);
        const auto top    = _paper.topDip * .24f;
        if (previous && previous->_header && previous->_paper.pageNumbers == _paper.pageNumbers)
        {
            const auto& prior = *previous->_header;
            if (prior.factory.get() == &factory && prior.caption == title && prior.family == family && prior.width == width && prior.height == height &&
                prior.size == size && prior.top == top)
            {
                _header = previous->_header;
                return S_OK;
            }
        }
        wil::com_ptr<IDWriteTextFormat> format;
        RETURN_IF_FAILED(CountedCreateTextFormat(
            &factory, family, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", format.put()));
        RETURN_IF_FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
        auto header     = std::make_shared<Header>();
        header->factory = &factory;
        header->caption = title;
        header->family  = family;
        header->width   = width;
        header->size    = size;
        header->top     = top;
        header->height  = height;
        float numberRoom{};
        if (_paper.pageNumbers)
        {
            for (std::size_t i = 0u; i < header->digits.size(); ++i)
            {
                const wchar_t digit = static_cast<wchar_t>(L'0' + i);
                RETURN_IF_FAILED(CountedCreateTextLayout(&factory, &digit, 1u, format.get(), width, height, header->digits[i].put()));
                DWRITE_TEXT_METRICS metrics{};
                RETURN_IF_FAILED(header->digits[i]->GetMetrics(&metrics));
                header->advances[i] = metrics.widthIncludingTrailingWhitespace;
                numberRoom          = (std::max)(numberRoom, header->advances[i]);
            }
        }
        header->titleWidth = (std::max)(1.f, width - numberRoom * 7.f);
        if (! title.empty())
            RETURN_IF_FAILED(CountedCreateTextLayout(
                &factory, title.data(), static_cast<UINT32>(title.size()), format.get(), header->titleWidth, height, header->title.put()));
        _header = std::move(header);
        return S_OK;
    }

    void DrawHeaders(ID2D1RenderTarget& target, ID2D1Brush* text, D2D1_POINT_2F origin, float top, float bottom, const D2D1_MATRIX_3X2_F& saved) const noexcept
    {
        if (! _header)
            return;
        const auto last = PageAt(bottom);
        for (auto page = PageAt(top); page <= last; ++page)
        {
            const auto y = PageTop(page) + _header->top * _scale;
            if (y + _header->height * _scale < top || y >= bottom)
                continue;
            target.SetTransform(D2D1::Matrix3x2F::Scale(_scale, _scale) * D2D1::Matrix3x2F::Translation(origin.x, origin.y + y) * saved);
            if (_header->title)
            {
                target.PushAxisAlignedClip({_paper.leftDip, 0.f, _paper.leftDip + _header->titleWidth, _header->height}, D2D1_ANTIALIAS_MODE_ALIASED);
                target.DrawTextLayout({_paper.leftDip, 0.f}, _header->title.get(), text);
                target.PopAxisAlignedClip();
            }
            if (_paper.pageNumbers)
            {
                auto number = page + 1u;
                auto x      = _paper.widthDip - _paper.rightDip;
                do
                {
                    const auto digit = number % 10u;
                    x -= _header->advances[digit];
                    target.DrawTextLayout({x, 0.f}, _header->digits[digit].get(), text);
                    number /= 10u;
                } while (number);
            }
        }
        target.SetTransform(saved);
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
                // The new region starts below every column of the page, at its first column.
                float lowest{};
                for (const auto& span : SpansAt(_pages.size() - 1u))
                    lowest = (std::max)(lowest, span.bounds.bottom);
                columnStart = lowest - pageTop + (std::max)(6.f, band.top - _spans.back().bottom);
                column      = 0u;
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
    struct Header
    {
        wil::com_ptr<IDWriteFactory> factory;
        std::wstring caption = std::wstring(0u, L' ');
        std::wstring family  = std::wstring(0u, L' ');
        wil::com_ptr<IDWriteTextLayout> title;
        std::array<wil::com_ptr<IDWriteTextLayout>, 10u> digits;
        std::array<float, 10u> advances{};
        float top{}, height{}, width{}, size{}, titleWidth{};
    };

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
    std::shared_ptr<const Header> _header;
};
} // namespace DxUi::RichText::Detail
