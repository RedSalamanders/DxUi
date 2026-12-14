#pragma once
// Glyph runs captured from a single-line Grid cell's text layout (plan item W9.4; Specs/Core/Core_PerformanceAndResources.md,
// "Grid cell glyph runs"). A cell whose layout draws nothing but plain outline glyph runs keeps those runs, about 6 bytes
// a glyph, instead of its IDWriteTextLayout (about 20 KB of DirectWrite storage), and draws them with DrawGlyphRun and its
// solid brush. The layout is laid out in natural measuring mode with no pixels-per-DIP argument, so its runs are DIPs that
// no DPI, device or rendering parameter changes: the capture takes them unsnapped, relative to the layout's origin, and
// every draw snaps them as DirectWrite's own draw of the layout would at that transform and DPI.
// The same capture and draw serve the host's retained text table (plan item W6.5, ControlHost::RetainedTextLayout and
// TextLayoutCacheAccess in DxUi.WindowHost.cpp; Specs/Core/Core_PerformanceAndResources.md, "Retained text glyph runs"),
// whose strings are drawn into any render target, a command list's included.
#include <DxUi/Failure.h>
#include <d2d1_1.h>
#include <d2d1helper.h>
#include <dwrite_3.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <new>
#include <span>
#include <vector>
#include <wil/com.h>

namespace DxUi::Detail
{
inline constexpr uint32_t kNoGlyphOffsets = UINT32_MAX;

struct CellGlyphRun
{
    wil::com_ptr<IDWriteFontFace> fontFace;
    float emSize           = 0.0f;
    float x                = 0.0f; // Baseline origin relative to the layout's origin, in DIPs, unsnapped.
    float y                = 0.0f;
    uint32_t glyphCount    = 0u;
    uint32_t indicesAt     = 0u; // Byte offsets of its glyph indices, advances and offsets in CellGlyphRuns::glyphs;
    uint32_t advancesAt    = 0u; // offsetsAt is kNoGlyphOffsets when every offset is zero.
    uint32_t offsetsAt     = kNoGlyphOffsets;
    uint32_t bidiLevel     = 0u;
    uint32_t measuringMode = DWRITE_MEASURING_MODE_NATURAL;
};

// The runs of one cell: the first inline (most cells have one), any others in `more`, and every run's glyph data in one
// byte vector, so a cell holds at most two heap blocks besides this object. Clear releases the font faces and keeps the
// storage, so a released entry's next value captures without allocating; the Grid and the host's text table keep the
// storage of released entries as bounded spares for their next captures.
struct CellGlyphRuns
{
    CellGlyphRun first;
    std::vector<CellGlyphRun> more;
    std::vector<std::byte> glyphs;
    uint32_t runCount = 0u;
    float width       = 0.0f; // The layout's widthIncludingTrailingWhitespace: what the overflow check reads.
    // The layout's box: every draw clips to it, as D2D1_DRAW_TEXT_OPTIONS_CLIP clipped the layout.
    float boxWidth  = 0.0f;
    float boxHeight = 0.0f;

    void Clear() noexcept
    {
        first = {};
        more.clear();
        glyphs.clear();
        runCount  = 0u;
        width     = 0.0f;
        boxWidth  = 0.0f;
        boxHeight = 0.0f;
    }
    [[nodiscard]] const CellGlyphRun& Run(uint32_t index) const noexcept
    {
        return index == 0u ? first : more[index - 1u];
    }
    [[nodiscard]] uint64_t GlyphCount() const noexcept
    {
        uint64_t count = 0u;
        for (uint32_t index = 0u; index < runCount; ++index)
            count += Run(index).glyphCount;
        return count;
    }
    // Heap storage held, by capacity, this object included (the registry's resident bytes).
    [[nodiscard]] uint64_t ResidentBytes() const noexcept
    {
        return sizeof(CellGlyphRuns) + uint64_t(more.capacity()) * sizeof(CellGlyphRun) + uint64_t(glyphs.capacity());
    }
};
// RetainedTextInk (DxUi.h) tags a pointer to runs in its lowest bit.
static_assert(alignof(CellGlyphRuns) >= 2u);

// Whether a font face draws only outline glyphs: a colour font, or one with bitmap or SVG glyph images, keeps its layout.
[[nodiscard]] inline bool IsPlainOutlineFace(IDWriteFontFace* face) noexcept
{
    if (! face)
        return false;
    if (const auto face2 = wil::try_com_query<IDWriteFontFace2>(face); face2 && face2->IsColorFont())
        return false;
    if (const auto face4 = wil::try_com_query<IDWriteFontFace4>(face))
    {
        constexpr auto kImages = DWRITE_GLYPH_IMAGE_FORMATS_PNG | DWRITE_GLYPH_IMAGE_FORMATS_JPEG | DWRITE_GLYPH_IMAGE_FORMATS_TIFF |
                                 DWRITE_GLYPH_IMAGE_FORMATS_PREMULTIPLIED_B8G8R8A8 | DWRITE_GLYPH_IMAGE_FORMATS_SVG | DWRITE_GLYPH_IMAGE_FORMATS_COLR;
        if ((face4->GetGlyphImageFormats() & kImages) != 0)
            return false;
    }
    return true;
}

// The private renderer of the capture: borrowed on the stack for one IDWriteTextLayout::Draw. Snapping is disabled and the
// transform is the identity, so each run's baseline is the layout's own unsnapped position. Anything other than plain
// glyph runs refuses the capture.
class CellGlyphRunCapture final : public IDWriteTextRenderer
{
public:
    explicit CellGlyphRunCapture(CellGlyphRuns& out) noexcept : _out(out)
    {
    }
    CellGlyphRunCapture(const CellGlyphRunCapture&)            = delete;
    CellGlyphRunCapture& operator=(const CellGlyphRunCapture&) = delete;
    CellGlyphRunCapture(CellGlyphRunCapture&&)                 = delete;
    CellGlyphRunCapture& operator=(CellGlyphRunCapture&&)      = delete;
    ~CellGlyphRunCapture()                                     = default;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) noexcept override
    {
        if (! object)
            return E_POINTER;
        *object = nullptr;
        if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteTextRenderer) || iid == __uuidof(IDWritePixelSnapping))
        {
            *object = static_cast<IDWriteTextRenderer*>(this);
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    // Stack storage: references are not counted and Release never deletes.
    ULONG STDMETHODCALLTYPE AddRef() noexcept override
    {
        return 2u;
    }
    ULONG STDMETHODCALLTYPE Release() noexcept override
    {
        return 1u;
    }
    HRESULT STDMETHODCALLTYPE IsPixelSnappingDisabled(void*, BOOL* disabled) noexcept override
    {
        if (! disabled)
            return E_POINTER;
        *disabled = TRUE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetCurrentTransform(void*, DWRITE_MATRIX* transform) noexcept override
    {
        if (! transform)
            return E_POINTER;
        *transform = DWRITE_MATRIX{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f};
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPixelsPerDip(void*, FLOAT* pixelsPerDip) noexcept override
    {
        if (! pixelsPerDip)
            return E_POINTER;
        *pixelsPerDip = 1.0f;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE DrawGlyphRun(void*,
                                           FLOAT x,
                                           FLOAT y,
                                           DWRITE_MEASURING_MODE measuringMode,
                                           const DWRITE_GLYPH_RUN* run,
                                           const DWRITE_GLYPH_RUN_DESCRIPTION*,
                                           IUnknown* effect) noexcept override
    {
        if (! run || effect || run->isSideways || ! IsPlainOutlineFace(run->fontFace))
            return Refuse();
        if (run->glyphCount == 0u)
            return S_OK;
        // No exception crosses this COM callback: an allocation failure is fatal under the failure policy.
        try
        {
            Append(x, y, measuringMode, *run);
        }
        catch (const std::bad_alloc&)
        {
            Failure::FailAllocation();
        }
        catch (const std::exception&)
        {
            Failure::FailUnexpected();
        }
        return S_OK;
    }
    void Append(FLOAT x, FLOAT y, DWRITE_MEASURING_MODE measuringMode, const DWRITE_GLYPH_RUN& glyphs)
    {
        const DWRITE_GLYPH_RUN* const run = &glyphs;
        const size_t count                = run->glyphCount;
        // Appends `bytes` at the next four-byte boundary of the glyph data (zero-filled when `data` is null).
        const auto put = [this](const void* data, size_t bytes) -> uint32_t
        {
            const size_t at = (_out.glyphs.size() + 3u) & ~size_t{3u};
            if (at + bytes > UINT32_MAX)
                Failure::FailAllocation(at + bytes);
            _out.glyphs.resize(at + bytes);
            if (data)
                std::memcpy(_out.glyphs.data() + at, data, bytes);
            return static_cast<uint32_t>(at);
        };
        CellGlyphRun captured;
        captured.fontFace      = run->fontFace;
        captured.emSize        = run->fontEmSize;
        captured.x             = x;
        captured.y             = y;
        captured.glyphCount    = run->glyphCount;
        captured.bidiLevel     = run->bidiLevel;
        captured.measuringMode = static_cast<uint32_t>(measuringMode);
        captured.indicesAt     = put(run->glyphIndices, count * sizeof(uint16_t));
        captured.advancesAt    = put(run->glyphAdvances, count * sizeof(float));
        if (run->glyphOffsets)
        {
            const std::span<const DWRITE_GLYPH_OFFSET> offsets(run->glyphOffsets, count);
            if (std::ranges::any_of(offsets, [](const DWRITE_GLYPH_OFFSET& offset) { return offset.advanceOffset != 0.0f || offset.ascenderOffset != 0.0f; }))
                captured.offsetsAt = put(run->glyphOffsets, count * sizeof(DWRITE_GLYPH_OFFSET));
        }
        if (_out.runCount == 0u)
            _out.first = std::move(captured);
        else
            _out.more.push_back(std::move(captured));
        ++_out.runCount;
    }
    HRESULT STDMETHODCALLTYPE DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) noexcept override
    {
        return Refuse();
    }
    HRESULT STDMETHODCALLTYPE DrawStrikethrough(void*, FLOAT, FLOAT, const DWRITE_STRIKETHROUGH*, IUnknown*) noexcept override
    {
        return Refuse();
    }
    HRESULT STDMETHODCALLTYPE DrawInlineObject(void*, FLOAT, FLOAT, IDWriteInlineObject*, BOOL, BOOL, IUnknown*) noexcept override
    {
        return Refuse();
    }
    [[nodiscard]] bool Refused() const noexcept
    {
        return _refused;
    }

private:
    HRESULT Refuse() noexcept
    {
        _refused = true;
        return E_ABORT; // Stops the layout's draw: nothing after a refusal is needed.
    }
    CellGlyphRuns& _out;
    bool _refused = false;
};

// Captures the runs of a single-line layout into `out` (cleared first). false: the layout is not plain glyph runs, and
// `out` is left cleared; the cell keeps its layout.
[[nodiscard]] inline bool CaptureCellGlyphRuns(IDWriteTextLayout& layout, CellGlyphRuns& out, size_t expectedGlyphs = 0u)
{
    out.Clear();
    // The glyph data grows to a power of two of what the text needs at about one glyph a unit (an index and an advance, 6
    // bytes), so an entry settles after one allocation and the similar values that later reuse it capture in place.
    if (const size_t expectedBytes = expectedGlyphs * (sizeof(uint16_t) + sizeof(float)) + 4u; expectedGlyphs != 0u && out.glyphs.capacity() < expectedBytes)
        out.glyphs.reserve(std::bit_ceil((std::max)(expectedBytes, size_t{64u})));
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(layout.GetMetrics(&metrics)) || metrics.lineCount > 1u)
        return false;
    CellGlyphRunCapture capture(out);
    if (FAILED(layout.Draw(nullptr, &capture, 0.0f, 0.0f)) || capture.Refused())
    {
        out.Clear();
        return false;
    }
    out.width     = metrics.widthIncludingTrailingWhitespace;
    out.boxWidth  = layout.GetMaxWidth();
    out.boxHeight = layout.GetMaxHeight();
    return true;
}

// How the draw snaps a run's baseline and clips to the layout's box. The defaults reproduce DrawTextLayout with
// D2D1_DRAW_TEXT_OPTIONS_CLIP exactly (W9.4 receipt): DirectWrite's draw of a layout rounds the baseline's y through the
// transform and the DPI (SnapCellGlyphRunAxis), leaving x unsnapped, and the CLIP option is a per-primitive
// (antialiased) axis-aligned clip of the box. The other forms are kept for the pixel comparison tests only.
enum class CellGlyphRunSnap : uint8_t
{
    Vertical, // The baseline's y (DirectWrite's layout draw).
    Both,     // x and y.
    None,
};
enum class CellGlyphRunClip : uint8_t
{
    PerPrimitive, // The box, antialiased (D2D1_DRAW_TEXT_OPTIONS_CLIP).
    Aliased,      // The box, aliased.
    Never,
};
struct CellGlyphRunDrawOptions
{
    CellGlyphRunSnap snap = CellGlyphRunSnap::Vertical;
    CellGlyphRunClip clip = CellGlyphRunClip::PerPrimitive;
};

// Rounds a DIP coordinate along one axis of an axis-aligned transform as DirectWrite's draw of a layout into Direct2D does.
// Direct2D reports the world transform and the DPI as pixels per DIP, and DirectWrite scales the coordinate by both but adds
// the transform's translation unscaled: it rounds dip * scale * pixelsPerDip + translation. Where the translation is not a
// whole number of DIPs at a DPI above 96, that differs from rounding the device position (dip * scale + translation) *
// pixelsPerDip, and so does the baseline (W6.5 fix round; measured with a snapping renderer and by the host's pixel tests).
// The arithmetic is float, as DirectWrite's, but DirectWrite's order of operations is not known: about a million DIPs from the
// origin under a scale, where one float step is a tenth of a pixel, the baseline can differ from DirectWrite's in its last
// bits and the glyphs then rasterize a subpixel apart (Core_PerformanceAndResources.md, "Retained text glyph runs").
[[nodiscard]] inline float SnapCellGlyphRunAxis(float dip, float scale, float translation, float pixelsPerDip) noexcept
{
    const float toPixels = scale * pixelsPerDip;
    return (std::floor(dip * toPixels + translation + 0.5f) - translation) / toPixels;
}

// Draws the runs with their layout's origin at `origin`. false (nothing drawn): the transform is not axis-aligned, which
// no snapping here reproduces; the caller draws a layout instead.
[[nodiscard]] inline bool DrawCellGlyphRuns(
    ID2D1RenderTarget& dc, const CellGlyphRuns& runs, D2D1_POINT_2F origin, ID2D1Brush* brush, CellGlyphRunDrawOptions options = {}) noexcept
{
    D2D1_MATRIX_3X2_F transform{};
    dc.GetTransform(&transform);
    if (transform._12 != 0.0f || transform._21 != 0.0f || transform._11 == 0.0f || transform._22 == 0.0f)
        return false;
    float dpiX = 96.0f, dpiY = 96.0f;
    dc.GetDpi(&dpiX, &dpiY);
    const float ppdX = dpiX > 0.0f ? dpiX / 96.0f : 1.0f;
    const float ppdY = dpiY > 0.0f ? dpiY / 96.0f : 1.0f;
    const bool clip  = options.clip != CellGlyphRunClip::Never;
    if (clip)
        dc.PushAxisAlignedClip(D2D1::RectF(origin.x, origin.y, origin.x + runs.boxWidth, origin.y + runs.boxHeight),
                               options.clip == CellGlyphRunClip::PerPrimitive ? D2D1_ANTIALIAS_MODE_PER_PRIMITIVE : D2D1_ANTIALIAS_MODE_ALIASED);
    for (uint32_t index = 0u; index < runs.runCount; ++index)
    {
        const CellGlyphRun& run = runs.Run(index);
        float x                 = origin.x + run.x;
        float y                 = origin.y + run.y;
        if (options.snap != CellGlyphRunSnap::None)
            y = SnapCellGlyphRunAxis(y, transform._22, transform._32, ppdY);
        if (options.snap == CellGlyphRunSnap::Both)
            x = SnapCellGlyphRunAxis(x, transform._11, transform._31, ppdX);
        DWRITE_GLYPH_RUN glyphRun{};
        glyphRun.fontFace   = run.fontFace.get();
        glyphRun.fontEmSize = run.emSize;
        glyphRun.glyphCount = run.glyphCount;
        // The glyph data was copied in as these arrays, at four-byte boundaries of storage new aligns to 16 bytes.
        const std::byte* const data = runs.glyphs.data();
        glyphRun.glyphIndices       = reinterpret_cast<const UINT16*>(data + run.indicesAt);
        glyphRun.glyphAdvances      = reinterpret_cast<const FLOAT*>(data + run.advancesAt);
        glyphRun.glyphOffsets       = run.offsetsAt != kNoGlyphOffsets ? reinterpret_cast<const DWRITE_GLYPH_OFFSET*>(data + run.offsetsAt) : nullptr;
        glyphRun.isSideways         = FALSE;
        glyphRun.bidiLevel          = run.bidiLevel;
        dc.DrawGlyphRun(D2D1::Point2F(x, y), &glyphRun, brush, static_cast<DWRITE_MEASURING_MODE>(run.measuringMode));
    }
    if (clip)
        dc.PopAxisAlignedClip();
    return true;
}
} // namespace DxUi::Detail
