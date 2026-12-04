#pragma once
// W9.4: a single-line Grid cell drawn from the glyph runs captured from its layout (src/Controls/DxUi.GridGlyphRuns.h)
// against the same layout drawn with DrawTextLayout, as the Grid drew it before: per script, per scale and per text
// antialiasing mode, on WARP. The capture never sees a device context (its renderer reports no snapping, the identity
// transform and one pixel per DIP), so one capture replays at every scale; the comparison draws the layout at that scale.
// Reported per case: pixels that differ, the largest level difference and whether the replay is displaced by a whole pixel
// (the image shifted by one pixel matches the reference better than unshifted).
// Included after Embedded.Tests.PerformanceFixtures.h, whose FX9 definition and runner it uses.
#include "Controls/DxUi.GridGlyphRuns.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite_3.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <wil/com.h>
#include <wil/result.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "d3d11.lib")

namespace GridGlyphRunTests
{
struct Script
{
    std::string_view name;
    std::wstring_view text;
    DWRITE_TEXT_ALIGNMENT alignment;
    DWRITE_READING_DIRECTION direction;
};
// Latin, right-to-left (Arabic and Hebrew with digits), CJK (font fallback from Segoe UI), combining marks, and fallback
// fonts for Devanagari and Thai. Each also overflows a narrow box, which the clip must cut where DrawTextLayout's CLIP did.
inline constexpr std::array kScripts{
    Script{"latin", L"Record 0050000 report.dat", DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
    Script{"latin-trailing", L"123456 KB", DWRITE_TEXT_ALIGNMENT_TRAILING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
    Script{"rtl", L"\x0645\x0631\x062D\x0628\x0627 \x05E9\x05DC\x05D5\x05DD 2026", DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_RIGHT_TO_LEFT},
    Script{"cjk", L"\x65E5\x672C\x8A9E\x306E\x30C6\x30AD\x30B9\x30C8 \x4E2D\x6587", DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
    Script{"combining", L"e\x0301 a\x0308 o\x0302\x0323 n\x0303 Z\x030C\x0327", DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
    Script{"fallback",
           L"\x0939\x093F\x0928\x094D\x0926\x0940 \x0E20\x0E32\x0E29\x0E32\x0E44\x0E17\x0E22",
           DWRITE_TEXT_ALIGNMENT_LEADING,
           DWRITE_READING_DIRECTION_LEFT_TO_RIGHT},
};
inline constexpr std::array kDpis{96.0f, 144.0f, 192.0f};

struct Comparison
{
    uint64_t pixels       = 0u; // pixels compared
    uint64_t differing    = 0u;
    uint32_t largestLevel = 0u;
    bool displaced        = false;
};

struct Device
{
    wil::com_ptr<ID3D11Device> d3d;
    wil::com_ptr<ID2D1Factory1> factory;
    wil::com_ptr<ID2D1Device> device;
    wil::com_ptr<ID2D1DeviceContext> context;
    wil::com_ptr<IDWriteFactory> write;
};

inline void CheckHr(HRESULT hr, const char* what)
{
    if (FAILED(hr))
    {
        std::cerr << "FAILED " << what << " hr=0x" << std::hex << static_cast<uint32_t>(hr) << std::dec << '\n';
        std::exit(1);
    }
}
inline void Require(bool condition, const char* what)
{
    if (! condition)
    {
        std::cerr << "FAILED " << what << '\n';
        std::exit(1);
    }
}

inline Device CreateWarpDevice()
{
    Device device;
    CheckHr(D3D11CreateDevice(
                nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0u, D3D11_SDK_VERSION, device.d3d.put(), nullptr, nullptr),
            "create WARP device");
    CheckHr(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, device.factory.put()), "create Direct2D factory");
    const auto dxgi = device.d3d.query<IDXGIDevice>();
    CheckHr(device.factory->CreateDevice(dxgi.get(), device.device.put()), "create Direct2D device");
    CheckHr(device.device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, device.context.put()), "create device context");
    CheckHr(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), device.write.put_unknown()), "create DirectWrite factory");
    return device;
}

// One draw of every case into a target of the case's scale: `drawCell` draws one cell box at a fractional origin.
template <typename Draw> std::vector<uint8_t> Render(Device& device, float dpi, D2D1_TEXT_ANTIALIAS_MODE mode, UINT width, UINT height, const Draw& drawCells)
{
    auto* const dc     = device.context.get();
    const auto format  = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const auto target  = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, dpi, dpi);
    const auto readout = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, dpi, dpi);
    wil::com_ptr<ID2D1Bitmap1> surface, readback;
    CheckHr(dc->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0u, &target, surface.put()), "create target");
    CheckHr(dc->CreateBitmap(D2D1::SizeU(width, height), nullptr, 0u, &readout, readback.put()), "create readback");
    dc->SetTarget(surface.get());
    dc->SetDpi(dpi, dpi);
    dc->SetTextAntialiasMode(mode);
    dc->BeginDraw();
    // ClearType draws on an opaque target (a window host); grayscale on a transparent premultiplied one (embedded).
    dc->Clear(mode == D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE ? D2D1::ColorF(0.98f, 0.98f, 0.97f, 1.0f) : D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    drawCells(*dc);
    CheckHr(dc->EndDraw(), "draw cells");
    dc->SetTarget(nullptr);
    CheckHr(readback->CopyFromBitmap(nullptr, surface.get(), nullptr), "copy pixels");
    D2D1_MAPPED_RECT mapped{};
    CheckHr(readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "map pixels");
    std::vector<uint8_t> pixels(size_t(width) * height * 4u);
    for (UINT y = 0u; y < height; ++y)
        std::memcpy(pixels.data() + size_t(y) * width * 4u, mapped.bits + size_t(y) * mapped.pitch, size_t(width) * 4u);
    readback->Unmap();
    return pixels;
}

inline uint64_t ShiftedError(const std::vector<uint8_t>& reference, const std::vector<uint8_t>& candidate, UINT width, UINT height, int dx, int dy)
{
    uint64_t error = 0u;
    for (UINT y = 1u; y + 1u < height; ++y)
        for (UINT x = 1u; x + 1u < width; ++x)
        {
            const size_t a = (size_t(y) * width + x) * 4u;
            const size_t b = (size_t(int(y) + dy) * width + size_t(int(x) + dx)) * 4u;
            for (size_t c = 0u; c < 4u; ++c)
                error += static_cast<uint64_t>(std::abs(int(reference[a + c]) - int(candidate[b + c])));
        }
    return error;
}

inline Comparison Compare(const std::vector<uint8_t>& reference, const std::vector<uint8_t>& candidate, UINT width, UINT height)
{
    Comparison result;
    result.pixels = uint64_t(width) * height;
    for (size_t index = 0u; index < reference.size(); index += 4u)
    {
        uint32_t level = 0u;
        for (size_t c = 0u; c < 4u; ++c)
            level = (std::max)(level, static_cast<uint32_t>(std::abs(int(reference[index + c]) - int(candidate[index + c]))));
        if (level != 0u)
            ++result.differing;
        result.largestLevel = (std::max)(result.largestLevel, level);
    }
    if (result.differing != 0u)
    {
        const uint64_t unshifted = ShiftedError(reference, candidate, width, height, 0, 0);
        for (const auto& [dx, dy] : std::array<std::pair<int, int>, 4>{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}})
            result.displaced = result.displaced || ShiftedError(reference, candidate, width, height, dx, dy) < unshifted;
    }
    return result;
}

// Cell boxes at fractional origins, as scrolled Grid rows meet them: eight rows a case, each 22 DIP tall, in a wide box the
// text fits and a narrow one it overflows.
struct CellBox
{
    float x;
    float y;
    float width;
};
inline std::vector<CellBox> Boxes()
{
    std::vector<CellBox> boxes;
    for (int row = 0; row < 8; ++row)
    {
        const float fraction = static_cast<float>(row) * 0.137f;
        boxes.push_back({4.0f + fraction * 0.7f, 4.0f + static_cast<float>(row) * 22.0f + fraction, 230.0f});
        boxes.push_back({250.0f + fraction, 4.0f + static_cast<float>(row) * 22.0f + fraction * 1.9f, 70.0f});
    }
    return boxes;
}
inline constexpr float kBoxHeight = 18.0f;

struct CaseResult
{
    std::string name;
    Comparison comparison;
};

// Runs every script at every scale in both antialiasing modes and returns the comparisons, for the chosen draw options.
inline std::vector<CaseResult> CompareAll(Device& device, DxUi::Detail::CellGlyphRunDrawOptions options, bool print)
{
    std::vector<CaseResult> results;
    const std::vector<CellBox> boxes = Boxes();
    for (const Script& script : kScripts)
    {
        wil::com_ptr<IDWriteTextFormat> format;
        CheckHr(device.write->CreateTextFormat(
                    L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", format.put()),
                "create format");
        CheckHr(format->SetTextAlignment(script.alignment), "alignment");
        CheckHr(format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "paragraph alignment");
        CheckHr(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "no wrap");
        CheckHr(format->SetReadingDirection(script.direction), "reading direction");
        // One layout per box size, built once as the Grid builds a cell's layout (natural mode, no DPI argument); the
        // runs are captured from it once and replayed at every scale.
        std::vector<wil::com_ptr<IDWriteTextLayout>> layouts;
        std::vector<DxUi::Detail::CellGlyphRuns> captured(boxes.size());
        for (size_t index = 0u; index < boxes.size(); ++index)
        {
            wil::com_ptr<IDWriteTextLayout> layout;
            CheckHr(device.write->CreateTextLayout(
                        script.text.data(), static_cast<UINT32>(script.text.size()), format.get(), boxes[index].width, kBoxHeight, layout.put()),
                    "create layout");
            Require(DxUi::Detail::CaptureCellGlyphRuns(*layout, captured[index]), "a plain single-line cell is captured");
            layouts.push_back(std::move(layout));
        }
        for (const float dpi : kDpis)
        {
            for (const D2D1_TEXT_ANTIALIAS_MODE mode : {D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE, D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE})
            {
                const UINT width  = static_cast<UINT>(330.0f * dpi / 96.0f);
                const UINT height = static_cast<UINT>(186.0f * dpi / 96.0f);
                wil::com_ptr<ID2D1SolidColorBrush> brush;
                CheckHr(device.context->CreateSolidColorBrush(D2D1::ColorF(0.11f, 0.12f, 0.14f, 1.0f), brush.put()), "brush");
                const auto reference = Render(device,
                                              dpi,
                                              mode,
                                              width,
                                              height,
                                              [&](ID2D1DeviceContext& dc)
                {
                    for (size_t index = 0u; index < boxes.size(); ++index)
                        dc.DrawTextLayout(D2D1::Point2F(boxes[index].x, boxes[index].y),
                                          layouts[index].get(),
                                          brush.get(),
                                          static_cast<D2D1_DRAW_TEXT_OPTIONS>(D2D1_DRAW_TEXT_OPTIONS_CLIP | D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT));
                });
                const auto replay    = Render(device,
                                              dpi,
                                              mode,
                                              width,
                                              height,
                                              [&](ID2D1DeviceContext& dc)
                {
                    for (size_t index = 0u; index < boxes.size(); ++index)
                        Require(DxUi::Detail::DrawCellGlyphRuns(dc, captured[index], D2D1::Point2F(boxes[index].x, boxes[index].y), brush.get(), options),
                                "an axis-aligned transform replays");
                });
                CaseResult result{std::string(script.name) + "@" + std::to_string(static_cast<int>(dpi)) +
                                      (mode == D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE ? "/cleartype" : "/grayscale"),
                                  Compare(reference, replay, width, height)};
                if (print)
                    std::cout << "W9.4 glyph runs " << result.name << ": " << result.comparison.differing << " of " << result.comparison.pixels
                              << " pixels differ, largest " << result.comparison.largestLevel << " levels, displaced "
                              << (result.comparison.displaced ? "yes" : "no") << '\n';
                results.push_back(std::move(result));
            }
        }
    }
    return results;
}

// The pixel gate of W9.4 and the record of its numbers: the chosen draw (the baseline's y snapped, a per-primitive clip of
// the box) differs from DrawTextLayout by no more than 8 levels and never by a whole-pixel displacement (measured: no pixel
// differs); the other snapping and clipping forms are measured beside it so the receipt shows why it was chosen.
__declspec(noinline) inline void TestGridGlyphRunsMatchDrawTextLayout()
{
    Device device = CreateWarpDevice();
    using DxUi::Detail::CellGlyphRunClip;
    using DxUi::Detail::CellGlyphRunSnap;
    struct Variant
    {
        const char* name;
        DxUi::Detail::CellGlyphRunDrawOptions options;
    };
    const std::array variants{
        Variant{"snap-y clip-per-primitive (chosen)", {CellGlyphRunSnap::Vertical, CellGlyphRunClip::PerPrimitive}},
        Variant{"snap-y clip-aliased", {CellGlyphRunSnap::Vertical, CellGlyphRunClip::Aliased}},
        Variant{"snap-y no clip", {CellGlyphRunSnap::Vertical, CellGlyphRunClip::Never}},
        Variant{"snap-xy clip-per-primitive", {CellGlyphRunSnap::Both, CellGlyphRunClip::PerPrimitive}},
        Variant{"snap-none clip-per-primitive", {CellGlyphRunSnap::None, CellGlyphRunClip::PerPrimitive}},
    };
    for (const Variant& variant : variants)
    {
        uint64_t differing = 0u;
        uint32_t largest   = 0u;
        size_t displaced   = 0u;
        for (const CaseResult& result : CompareAll(device, variant.options, false))
        {
            differing += result.comparison.differing;
            largest = (std::max)(largest, result.comparison.largestLevel);
            displaced += result.comparison.displaced ? 1u : 0u;
        }
        std::cout << "W9.4 glyph-run form " << variant.name << ": " << differing << " differing pixels over all cases, largest " << largest << " levels, "
                  << displaced << " displaced cases\n";
    }
    const DxUi::Detail::CellGlyphRunDrawOptions chosen{};
    for (const CaseResult& result : CompareAll(device, chosen, true))
    {
        Require(result.comparison.largestLevel <= 8u, "a glyph-run cell differs from DrawTextLayout by at most 8 levels");
        Require(! result.comparison.displaced, "no glyph-run cell is displaced by a whole pixel");
    }

    // Cells that are not plain glyph runs are refused and keep their layout: a colour font, an underline, an inline object.
    wil::com_ptr<IDWriteTextFormat> format;
    CheckHr(device.write->CreateTextFormat(
                L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", format.put()),
            "create format");
    CheckHr(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "no wrap");
    const auto layoutOf = [&](std::wstring_view text)
    {
        wil::com_ptr<IDWriteTextLayout> layout;
        CheckHr(device.write->CreateTextLayout(text.data(), static_cast<UINT32>(text.size()), format.get(), 200.0f, kBoxHeight, layout.put()), "layout");
        return layout;
    };
    DxUi::Detail::CellGlyphRuns runs;
    const auto emoji = layoutOf(L"Party \xD83C\xDF89 time");
    Require(! DxUi::Detail::CaptureCellGlyphRuns(*emoji, runs) && runs.runCount == 0u, "a colour-font cell is refused");
    const auto underlined = layoutOf(L"Underlined");
    CheckHr(underlined->SetUnderline(TRUE, DWRITE_TEXT_RANGE{0u, 4u}), "underline");
    Require(! DxUi::Detail::CaptureCellGlyphRuns(*underlined, runs), "an underlined cell is refused");
    const auto trimmed = layoutOf(L"A value much longer than its two hundred DIP box can show in one line, trimmed");
    wil::com_ptr<IDWriteInlineObject> ellipsis;
    CheckHr(device.write->CreateEllipsisTrimmingSign(format.get(), ellipsis.put()), "ellipsis");
    const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0u, 0u};
    CheckHr(trimmed->SetTrimming(&trimming, ellipsis.get()), "trimming");
    Require(! DxUi::Detail::CaptureCellGlyphRuns(*trimmed, runs), "a trimmed cell (an inline ellipsis) is refused");
    const auto plain = layoutOf(L"Record 0050000 report.dat");
    Require(DxUi::Detail::CaptureCellGlyphRuns(*plain, runs) && runs.runCount == 1u && runs.GlyphCount() == 25u,
            "a plain cell is captured as one run of 25 glyphs");
    DWRITE_TEXT_METRICS metrics{};
    CheckHr(plain->GetMetrics(&metrics), "metrics");
    Require(runs.width == metrics.widthIncludingTrailingWhitespace, "the captured width is the layout's own");
    std::cout << "W9.4 glyph runs: a 25-character Latin cell keeps " << runs.runCount << " run(s), " << runs.GlyphCount() << " glyphs, " << runs.ResidentBytes()
              << " B of run storage\n";
}

// A Grid of single-line cells in every script above, a narrow column the values overflow, an emoji cell (refused: it keeps
// its layout) and a long value over the retained bound (a temporary layout), with explicit tooltips off.
class ScriptGridModel final : public DxUi::IGridModel
{
public:
    static constexpr std::size_t LongCaptionUnits = 384u;

    explicit ScriptGridModel(bool longCaption = false) noexcept : _longCaption(longCaption)
    {
    }

    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return _longCaption ? 1u : 24u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return _longCaption ? 1u : 3u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id       = std::to_wstring(column);
        desc.title    = column == 0u ? L"Value" : column == 1u ? L"Narrow" : L"Size";
        desc.widthDip = _longCaption ? 64.0f : column == 0u ? 230.0f : column == 1u ? 64.0f : 90.0f;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        if (_longCaption)
        {
            cell.text.assign(LongCaptionUnits, L'w');
            cell.textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
            return;
        }
        const Script& script = kScripts[row % kScripts.size()];
        if (column == 2u)
        {
            cell.text          = std::to_wstring(row * 37u) + L" KB";
            cell.textAlignment = DWRITE_TEXT_ALIGNMENT_TRAILING;
            return;
        }
        if (row == 4u && column == 0u)
        {
            cell.text = L"Party \xD83C\xDF89 time";
            return;
        }
        if (row == 9u && column == 0u)
        {
            cell.text.assign(5000u, L'w');
            return;
        }
        cell.text          = std::wstring(script.text);
        cell.textAlignment = column == 0u ? script.alignment : DWRITE_TEXT_ALIGNMENT_LEADING;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id < 24u ? std::optional<size_t>(static_cast<size_t>(id)) : std::nullopt;
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return row;
    }

private:
    bool _longCaption;
};

class SkewedGridPanel final : public DxUi::Panel
{
public:
    SkewedGridPanel()                                  = default;
    SkewedGridPanel(const SkewedGridPanel&)            = delete;
    SkewedGridPanel& operator=(const SkewedGridPanel&) = delete;
    SkewedGridPanel(SkewedGridPanel&&)                 = delete;
    SkewedGridPanel& operator=(SkewedGridPanel&&)      = delete;
    ~SkewedGridPanel() override                        = default;

    void Paint(DxUi::ControlHost& host) const override
    {
        auto* const context = host.GetDeviceContext();
        D2D1_MATRIX_3X2_F original{};
        context->GetTransform(&original);
        const auto restore = wil::scope_exit([&]() noexcept { context->SetTransform(original); });
        auto skewed        = original;
        skewed._12 += 0.125f;
        context->SetTransform(skewed);
        Panel::Paint(host);
    }
};

struct GridScene
{
    DxUi::EmbeddedHost view;
    ScriptGridModel model;
    DxUi::Grid* grid = nullptr;
    UINT dpi         = 96u;

    GridScene(ID3D11Device* device, UINT sceneDpi, bool transformed = false) : model(transformed), dpi(sceneDpi)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        CheckHr(DxUi::GraphicsDevice::Create(device, graphics), "grid scene graphics");
        CheckHr(view.Attach(std::move(graphics), StoppedTestClock()), "grid scene attachment");
        std::unique_ptr<DxUi::Panel> root;
        if (transformed)
            root = std::make_unique<SkewedGridPanel>();
        else
            root = std::make_unique<DxUi::Panel>();
        grid = root->AddChild<DxUi::Grid>();
        // A fractional top edge: rows land between device pixels at 144 DPI.
        grid->SetBounds(D2D1::RectF(4.0f, 3.33f, 404.0f, 480.0f));
        grid->SetModel(&model);
        view.Controls().SetRoot(std::move(root));
    }
    ~GridScene()
    {
        view.Controls().SetRoot(nullptr);
        view.Detach();
    }
    GridScene(const GridScene&)            = delete;
    GridScene& operator=(const GridScene&) = delete;
    [[nodiscard]] UINT Px(float dip) const noexcept
    {
        return static_cast<UINT>(std::lround(dip * static_cast<float>(dpi) / 96.0f));
    }
    std::vector<uint8_t> Frame()
    {
        for (int turn = 0; turn < 64; ++turn)
        {
            const HRESULT prepared = view.Prepare(Px(420.0f), Px(500.0f), static_cast<float>(dpi));
            Require(SUCCEEDED(prepared) || prepared == E_ABORT, "grid scene preparation");
            if (! view.NeedsPreparation())
                break;
        }
        DxUi::WindowHostBitmapCapture surface;
        CheckHr(view.DebugReadSurfaceForTest(surface), "grid scene surface read");
        return std::move(surface.bgraPixels);
    }
    void Wheel(float delta)
    {
        DxUi::PointerEvent event{DxUi::PointerAction::Wheel, static_cast<float>(Px(200.0f)), static_cast<float>(Px(200.0f))};
        event.wheelDelta = delta;
        static_cast<void>(view.DispatchPointer(event));
    }
};

// The Grid as it paints: every single-line plain cell draws from its runs and holds no layout, the emoji cell keeps its
// layout, and the pixels of the whole grid (grayscale, the embedded host's mode) stay within the pixel gate of the
// glyph-run draw against the same grid drawn the old way. Hover tooltips and the focused cell's clipped state give the same
// answers either way, and a hover over a cell drawn from runs builds no layout.
__declspec(noinline) inline void TestGridSceneGlyphRunCells(GraphicsFixture& gpu)
{
    for (const UINT dpi : {96u, 144u, 192u})
    {
        const auto render =
            [&](bool glyphRuns, std::vector<std::wstring>& tooltips, std::vector<uint8_t>& clipped, DxUi::Grid::GridDebugTextLayoutStatistics& held)
        {
            DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns);
            const auto restore = wil::scope_exit([] { DxUi::Grid::DebugSetGlyphRunCellsEnabled(true); });
            GridScene scene(gpu.device.get(), dpi);
            static_cast<void>(scene.Frame());
            scene.Wheel(-120.0f); // a scrolled frame: rows at other fractional offsets, entering rows captured
            std::vector<uint8_t> pixels = scene.Frame();
            held                        = scene.grid->DebugGetTextLayoutStatistics();
            auto& host                  = scene.view.Controls();
            for (size_t row = 0u; row < scene.model.GetRowCount(); ++row)
                for (size_t column = 0u; column < 3u; ++column)
                {
                    // The value over the retained bound lays out a temporary layout per use, as before; it is left out.
                    const auto rect = scene.grid->GetVisibleCellRect(row, column);
                    if (! rect || (row == 9u && column == 0u))
                        continue;
                    host.ClearTooltip();
                    static_cast<void>(scene.grid->OnMouseMove(host, D2D1::Point2F((rect->left + rect->right) * 0.5f, (rect->top + rect->bottom) * 0.5f), 0u));
                    tooltips.emplace_back(host.HasTooltip() ? std::wstring(host.DebugGetPendingTooltipText()) + L"|" + std::wstring(host.GetTooltipText())
                                                            : std::wstring());
                    Require(scene.grid->RequestFocusCell(row, column), "a cell can be focused");
                    clipped.push_back(scene.grid->IsFocusedCellClipped() ? 1u : 0u);
                }
            const auto hovered = scene.grid->DebugGetTextLayoutStatistics();
            if (glyphRuns)
                Require(hovered.retainedLayouts == held.retainedLayouts && hovered.layoutCreations == held.layoutCreations,
                        "hovering and focusing cells drawn from glyph runs builds and keeps no layout");
            return pixels;
        };
        std::vector<std::wstring> tooltipsBefore, tooltipsAfter;
        std::vector<uint8_t> clippedBefore, clippedAfter;
        DxUi::Grid::GridDebugTextLayoutStatistics before{}, after{};
        const auto oldPixels = render(false, tooltipsBefore, clippedBefore, before);
        const auto newPixels = render(true, tooltipsAfter, clippedAfter, after);
        Require(tooltipsBefore == tooltipsAfter && clippedBefore == clippedAfter && ! tooltipsBefore.empty(),
                "overflow tooltips and the focused cell's clipped state are the same with glyph-run cells");
        Require(std::ranges::count(clippedAfter, uint8_t{1u}) > 0 && std::ranges::count(clippedAfter, uint8_t{0u}) > 0,
                "the scene has clipped and unclipped cells");
        Require(before.glyphRunCells == 0u && after.glyphRunCells > 0u && after.glyphRunRefusals == 1u && after.retainedLayouts == 1u &&
                    after.glyphRunCells + after.retainedLayouts == before.retainedLayouts,
                "every plain single-line cell drops its layout for its runs; the refused emoji cell keeps its layout");
        Require(after.layoutCreations == before.layoutCreations, "glyph-run cells lay out exactly what layout cells laid out");
        const UINT width  = static_cast<UINT>(std::lround(420.0f * static_cast<float>(dpi) / 96.0f));
        const UINT height = static_cast<UINT>(std::lround(500.0f * static_cast<float>(dpi) / 96.0f));
        Require(oldPixels.size() == newPixels.size() && oldPixels.size() == size_t(width) * height * 4u, "both grids read the same surface size");
        const Comparison comparison = Compare(oldPixels, newPixels, width, height);
        std::cout << "W9.4 Grid scene @" << dpi << " DPI (embedded, grayscale): " << comparison.differing << " of " << comparison.pixels
                  << " pixels differ, largest " << comparison.largestLevel << " levels, displaced " << (comparison.displaced ? "yes" : "no") << "; "
                  << after.glyphRunCells << " cells from glyph runs (" << after.glyphRunBytes << " B of runs), " << after.retainedLayouts
                  << " layout kept, against " << before.retainedLayouts << " layouts\n";
        Require(comparison.largestLevel <= 8u && ! comparison.displaced, "the glyph-run Grid stays within the pixel gate of the layout Grid");
    }

    const bool glyphRuns = DxUi::Grid::DebugGlyphRunCellsEnabled();
    const auto restore   = wil::scope_exit([glyphRuns] { DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns); });
    DxUi::Grid::DebugSetGlyphRunCellsEnabled(false);
    const auto expected = [&]
    {
        GridScene scene(gpu.device.get(), 96u, true);
        return scene.Frame();
    }();
    DxUi::Grid::DebugSetGlyphRunCellsEnabled(true);
    GridScene scene(gpu.device.get(), 96u, true);
    Require(scene.Frame() == expected, "a transformed grid draws the same caption with and without retained glyph runs");
    const auto first = scene.grid->DebugGetTextLayoutStatistics();
    Require(first.glyphRunCells == 1u, "the transformed scene's clipped caption captured its glyph runs");
    scene.view.Controls().Invalidate();
    Require(scene.Frame() == expected, "a retained transformed caption also draws exactly on repaint");
    const auto rebuilt = scene.grid->DebugGetTextLayoutStatistics().shapedUnits - first.shapedUnits;
    Require(rebuilt > 0u && rebuilt < ScriptGridModel::LongCaptionUnits, "the transformed draw rebuilds the shaped prefix on repaint");
}

// 24 rows of single-line cells, each a different value, so a Grid whose layout table is held to a few entries must re-key the
// entries it already drew.
class DistinctValueGridModel final : public DxUi::IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 24u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 3u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t column) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id       = std::to_wstring(column);
        desc.title    = L"C" + std::to_wstring(column);
        desc.widthDip = column == 0u ? 230.0f : column == 1u ? 64.0f : 90.0f;
        return desc;
    }
    void GetCellData(size_t row, size_t column, DxUi::GridCellData& cell) const override
    {
        cell.textAlignment = column == 2u ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
        cell.text          = column == 0u   ? L"Alpha value " + std::to_wstring(row * 7919u)
                             : column == 1u ? L"B" + std::to_wstring(row * 31u)
                                            : std::to_wstring(row * 1009u) + L" KB";
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id < 24u ? std::optional<size_t>(static_cast<size_t>(id)) : std::nullopt;
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return row;
    }
};

// The Grid's layout table held at its entry ceiling (32 entries) while the view shows more distinct values than the table has
// ways: a paint re-keys entries it already drew, and an entry re-keyed to another value must drop the runs captured for the
// old one. Glyph-run cells and layout cells, same history, draw the same pixels; a re-keyed entry that kept its old runs draws
// the old value's text.
__declspec(noinline) inline void TestGridGlyphRunCellsAtTheTextLayoutEntryLimit(GraphicsFixture& gpu)
{
    std::vector<uint8_t> pixels[2];
    DxUi::Grid::GridDebugTextLayoutStatistics held{};
    for (const bool glyphRuns : {true, false})
    {
        DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns);
        const auto restore = wil::scope_exit([] { DxUi::Grid::DebugSetGlyphRunCellsEnabled(true); });
        DxUi::EmbeddedHost view;
        DistinctValueGridModel model;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        CheckHr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "entry limit scene graphics");
        CheckHr(view.Attach(std::move(graphics), StoppedTestClock()), "entry limit scene attachment");
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(4.0f, 3.33f, 404.0f, 480.0f));
        grid->SetModel(&model);
        grid->DebugSetTextLayoutEntryLimit(32u);
        view.Controls().SetRoot(std::move(root));
        const auto frame = [&]
        {
            for (int turn = 0; turn < 64; ++turn)
            {
                const HRESULT prepared = view.Prepare(420u, 500u, 96.0f);
                Require(SUCCEEDED(prepared) || prepared == E_ABORT, "entry limit scene preparation");
                if (! view.NeedsPreparation())
                    break;
            }
            DxUi::WindowHostBitmapCapture surface;
            CheckHr(view.DebugReadSurfaceForTest(surface), "entry limit scene surface read");
            return std::move(surface.bgraPixels);
        };
        static_cast<void>(frame());
        DxUi::PointerEvent wheel{DxUi::PointerAction::Wheel, 200.0f, 200.0f};
        wheel.wheelDelta = -120.0f;
        static_cast<void>(view.DispatchPointer(wheel));
        pixels[glyphRuns ? 0 : 1] = frame();
        if (glyphRuns)
            held = grid->DebugGetTextLayoutStatistics();
        view.Controls().SetRoot(nullptr);
        view.Detach();
    }
    Require(pixels[0].size() == pixels[1].size() && pixels[0].size() == size_t(420u) * 500u * 4u, "both grids read the same surface size");
    const Comparison comparison = Compare(pixels[1], pixels[0], 420u, 500u);
    std::cout << "W9.4 Grid at the layout table's entry limit: " << comparison.differing << " of " << comparison.pixels << " pixels differ, largest "
              << comparison.largestLevel << " levels, displaced " << (comparison.displaced ? "yes" : "no") << "; table of " << held.capacity << " entries, "
              << held.glyphRunCells << " cells from glyph runs\n";
    Require(held.glyphRunCells > 0u, "the Grid at its entry limit draws cells from glyph runs");
    Require(comparison.largestLevel <= 8u && ! comparison.displaced, "glyph-run cells in a table at its entry limit draw the same pixels as layout cells");
}

// FX9 (the 100,000-row Grid) with glyph-run cells and, through the test seam, without: the work of every scroll frame and
// what the grid holds after the run. Run on WARP; memory in bytes is a hardware receipt (W9.1), here only the counts.
__declspec(noinline) inline void TestFx9GlyphRunCells()
{
    using namespace PerformanceFixtures;
    struct Outcome
    {
        RunRecord run;
        DxUi::Grid::GridDebugTextLayoutStatistics grid{};
        DxUi::EmbeddedStatistics live{};
    };
    const auto runFx9 = [](bool glyphRuns)
    {
        DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns);
        const auto restore = wil::scope_exit([] { DxUi::Grid::DebugSetGlyphRunCellsEnabled(true); });
        Outcome outcome;
        RunOptions options;
        options.countDrawCalls = true;
        options.afterPhases    = [&](EmbeddedInstance& instance, GraphicsFixture&)
        {
            outcome.live      = instance.View().GetStatistics();
            const auto gather = [&](const auto& self, const DxUi::Control* control) -> void
            {
                if (! control)
                    return;
                if (const auto* grid = dynamic_cast<const DxUi::Grid*>(control))
                    outcome.grid = grid->DebugGetTextLayoutStatistics();
                for (size_t index = 0u; index < control->GetLogicalChildCount(); ++index)
                    self(self, control->GetLogicalChild(index));
            };
            gather(gather, instance.View().Controls().GetRoot());
        };
        outcome.run = RunEmbedded(Fx9::kDefinition, Fx9::kVariants[0], options);
        return outcome;
    };
    const Outcome layouts = runFx9(false);
    const Outcome runs    = runFx9(true);
    const auto total      = [](const RunRecord& run, std::string_view counter)
    {
        uint64_t sum = 0u;
        for (const StepRecord& step : run.Phase("grid").steps)
            sum += CounterValue(step, counter).value_or(0u);
        return sum;
    };
    const size_t frames = layouts.run.Phase("grid").steps.size();
    for (const std::string_view counter : {std::string_view("resources.textLayout.created"),
                                           std::string_view("cppAllocations"),
                                           std::string_view("frame.drawCalls"),
                                           std::string_view("text.gridCellGlyphRunCaptures"),
                                           std::string_view("text.gridCellGlyphRunDraws"),
                                           std::string_view("text.gridCellLayoutDraws")})
        std::cout << "W9.4 FX9 grid phase " << counter << ": layouts " << total(layouts.run, counter) << ", glyph runs " << total(runs.run, counter) << " over "
                  << frames << " frames\n";
    std::cout << "W9.4 FX9 after the run: layouts " << layouts.grid.retainedLayouts << " kept; glyph runs " << runs.grid.retainedLayouts << " layouts kept, "
              << runs.grid.glyphRunCells << " cells from runs, " << runs.grid.glyphRunBytes << " B of runs\n";
    // C++ allocations: a capture with no spare allocates a run object and its glyph storage (two blocks), and a released
    // entry returns them to the Grid's spares (at most 64), from which later captures take them. So the scroll allocates at
    // most two blocks per spare more than layout cells while the spares fill (54 on FX9), and none per frame after that.
    const auto& layoutSteps = layouts.run.Phase("grid").steps;
    const auto& runSteps    = runs.run.Phase("grid").steps;
    int64_t extra = 0, lastQuarter = 0;
    for (size_t step = 0u; step < layoutSteps.size() && step < runSteps.size(); ++step)
    {
        const int64_t delta = static_cast<int64_t>(runSteps[step].cppAllocations) - static_cast<int64_t>(layoutSteps[step].cppAllocations);
        extra += delta;
        if (step >= layoutSteps.size() * 3u / 4u)
            lastQuarter += delta;
    }
    std::cout << "W9.4 FX9 C++ allocations, glyph runs minus layouts: " << extra << " over the scroll (" << lastQuarter << " in its last quarter), table of "
              << runs.grid.capacity << " entries\n";
    // Same layout work: a newly shown row lays its cells out once either way, an unchanged one never.
    Require(total(runs.run, "resources.textLayout.created") == total(layouts.run, "resources.textLayout.created"),
            "glyph-run cells create exactly the layouts layout cells create");
    Require(total(runs.run, "text.gridCellLayoutDraws") == 0u && total(runs.run, "text.gridCellGlyphRunDraws") > 0u,
            "no FX9 cell is drawn with DrawTextLayout");
    Require(total(runs.run, "frame.drawCalls") == total(layouts.run, "frame.drawCalls"), "one DrawGlyphRun replaces each DrawTextLayout");
    Require(extra <= static_cast<int64_t>(2u * 64u), "glyph-run cells allocate at most two blocks per spare beyond layout cells over the scroll");
    Require(lastQuarter <= 0, "once the spares are filled, a scroll frame allocates no more than with layout cells");
    // A table that grows while its entries hold captured runs moves them; the entries moved from must not stay live, or
    // the table fills with empty ways and doubles (it did: 512 entries against 256).
    Require(runs.grid.capacity == layouts.grid.capacity, "glyph-run cells keep the table at the size layout cells need");
    Require(runs.grid.glyphRunSpares <= 64u, "a Grid keeps at most 64 spare run objects");
    // What the grid holds: no layout, one run set per cell the last paint drew, independent of the model's 100,000 rows.
    Require(runs.grid.retainedLayouts == 0u && runs.grid.glyphRunCells == layouts.grid.retainedLayouts &&
                runs.live.retainedGlyphRunCells == runs.grid.glyphRunCells && runs.live.retainedTextLayouts == 0u,
            "FX9 keeps no cell layout: each cell its last paint drew holds its runs");
}

enum class GridTransformKind
{
    AxisAligned,
    Rotated,
    Skewed,
};

#pragma warning(push)
#pragma warning(disable : 4625 4626 5026 5027)
class TransformGridPanel final : public DxUi::Panel
{
public:
    explicit TransformGridPanel(GridTransformKind kind) noexcept : _kind(kind)
    {
    }
    void Paint(DxUi::ControlHost& host) const override
    {
        auto* const context = host.GetDeviceContext();
        D2D1_MATRIX_3X2_F original{};
        context->GetTransform(&original);
        const auto restore        = wil::scope_exit([&]() noexcept { context->SetTransform(original); });
        D2D1_MATRIX_3X2_F applied = original;
        switch (_kind)
        {
            case GridTransformKind::AxisAligned: applied = D2D1::Matrix3x2F::Scale(1.25f, 1.25f) * D2D1::Matrix3x2F::Translation(2.5f, 1.5f) * original; break;
            case GridTransformKind::Rotated: applied = D2D1::Matrix3x2F::Rotation(12.0f, D2D1::Point2F(60.0f, 30.0f)) * original; break;
            case GridTransformKind::Skewed: applied._12 += 0.125f; break;
        }
        context->SetTransform(applied);
        Panel::Paint(host);
    }

private:
    GridTransformKind _kind;
};

class PrefixSafetyGridModel final : public DxUi::IGridModel
{
public:
    explicit PrefixSafetyGridModel(std::wstring cellText) : _text(std::move(cellText))
    {
    }
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] DxUi::GridColumnDesc GetColumn(size_t) const override
    {
        DxUi::GridColumnDesc desc;
        desc.id       = L"0";
        desc.title    = L"Value";
        desc.widthDip = 64.0f;
        return desc;
    }
    void GetCellData(size_t, size_t, DxUi::GridCellData& cell) const override
    {
        cell.text          = _text;
        cell.textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t id) const noexcept override
    {
        return id == 0u ? std::optional<size_t>(0u) : std::nullopt;
    }
    [[nodiscard]] uint64_t GetStableRowId(size_t row) const noexcept override
    {
        return row;
    }

private:
    std::wstring _text;
};
#pragma warning(pop)

__declspec(noinline) inline void TestGridTransformedAndRtlPrefixSafety(GraphicsFixture& gpu)
{
    const bool savedGlyphRuns = DxUi::Grid::DebugGlyphRunCellsEnabled();
    const auto restoreFlag    = wil::scope_exit([savedGlyphRuns] { DxUi::Grid::DebugSetGlyphRunCellsEnabled(savedGlyphRuns); });

    const auto renderTransformed = [&](GridTransformKind kind, bool glyphRuns)
    {
        DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns);
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        CheckHr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "transformed grid graphics");
        CheckHr(view.Attach(std::move(graphics), StoppedTestClock()), "transformed grid attach");
        PrefixSafetyGridModel model(std::wstring(ScriptGridModel::LongCaptionUnits, L'w'));
        auto root  = std::make_unique<TransformGridPanel>(kind);
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetBounds(D2D1::RectF(4.0f, 3.5f, 300.0f, 160.0f));
        grid->SetModel(&model);
        view.Controls().SetRoot(std::move(root));
        for (int turn = 0; turn < 32; ++turn)
        {
            CheckHr(view.Prepare(420u, 200u, 96.0f), "transformed grid prepare");
            if (! view.NeedsPreparation())
                break;
        }
        DxUi::WindowHostBitmapCapture surface;
        CheckHr(view.DebugReadSurfaceForTest(surface), "transformed grid readback");
        const auto stats = grid->DebugGetTextLayoutStatistics();
        view.Controls().SetRoot(nullptr);
        view.Detach();
        return std::pair{std::move(surface.bgraPixels), stats};
    };

    for (const GridTransformKind kind : {GridTransformKind::AxisAligned, GridTransformKind::Rotated, GridTransformKind::Skewed})
    {
        const auto [expectedPixels, offStats] = renderTransformed(kind, false);
        const auto [actualPixels, onStats]    = renderTransformed(kind, true);
        Require(onStats.glyphRunCells == 1u && offStats.glyphRunCells == 0u, "DX-13 long caption under transform uses glyph runs when enabled");
        const Comparison cmp = Compare(expectedPixels, actualPixels, 420u, 200u);
        Require(cmp.largestLevel <= 8u && ! cmp.displaced, "DX-13 axis-aligned, rotated, and skewed long prefix-eligible captions match DrawTextLayout");
    }

    // RTL flow and LTR-prefix-with-trailing-RTL witness must disable prefix truncation (shaping the full text).
    const auto renderSafety = [&](const std::wstring& text, DxUi::FlowDirection flow, bool glyphRuns)
    {
        DxUi::Grid::DebugSetGlyphRunCellsEnabled(glyphRuns);
        DxUi::EmbeddedHost view;
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        CheckHr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "RTL prefix-safety graphics");
        CheckHr(view.Attach(std::move(graphics), StoppedTestClock()), "RTL prefix-safety attach");
        PrefixSafetyGridModel model(text);
        auto root  = std::make_unique<DxUi::Panel>();
        auto* grid = root->AddChild<DxUi::Grid>();
        grid->SetFlowDirection(flow);
        grid->SetBounds(D2D1::RectF(4.0f, 4.0f, 300.0f, 160.0f));
        grid->SetModel(&model);
        view.Controls().SetRoot(std::move(root));
        for (int turn = 0; turn < 32; ++turn)
        {
            CheckHr(view.Prepare(420u, 200u, 96.0f), "RTL prefix-safety prepare");
            if (! view.NeedsPreparation())
                break;
        }
        DxUi::WindowHostBitmapCapture surface;
        CheckHr(view.DebugReadSurfaceForTest(surface), "RTL prefix-safety readback");
        const auto stats = grid->DebugGetTextLayoutStatistics();
        view.Controls().SetRoot(nullptr);
        view.Detach();
        return std::pair{std::move(surface.bgraPixels), stats};
    };

    const std::wstring ltrPrefixTrailingRtl = std::wstring(ScriptGridModel::LongCaptionUnits, L'a') + L" \x05E9\x05DC\x05D5\x05DD";
    {
        const auto [expectedPixels, offStats] = renderSafety(ltrPrefixTrailingRtl, DxUi::FlowDirection::LeftToRight, false);
        const auto [actualPixels, onStats]    = renderSafety(ltrPrefixTrailingRtl, DxUi::FlowDirection::LeftToRight, true);
        Require(onStats.shapedUnits >= ltrPrefixTrailingRtl.size(), "DX-13 LTR prefix with trailing RTL disables prefix truncation across full text");
        const Comparison cmp = Compare(expectedPixels, actualPixels, 420u, 200u);
        Require(cmp.largestLevel <= 8u && ! cmp.displaced && offStats.shapedUnits >= ltrPrefixTrailingRtl.size(),
                "DX-13 LTR prefix with trailing RTL matches DrawTextLayout");
    }
    {
        const std::wstring rtlText            = std::wstring(ScriptGridModel::LongCaptionUnits, L'\x0628') + L" 2026";
        const auto [expectedPixels, offStats] = renderSafety(rtlText, DxUi::FlowDirection::RightToLeft, false);
        const auto [actualPixels, onStats]    = renderSafety(rtlText, DxUi::FlowDirection::RightToLeft, true);
        Require(onStats.shapedUnits >= rtlText.size() && offStats.shapedUnits >= rtlText.size(),
                "DX-13 RightToLeft Grid flow direction disables prefix truncation");
        const Comparison cmp = Compare(expectedPixels, actualPixels, 420u, 200u);
        Require(cmp.largestLevel <= 8u && ! cmp.displaced, "DX-13 RightToLeft Grid matches DrawTextLayout");
    }
}
} // namespace GridGlyphRunTests
