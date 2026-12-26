#include "Controls.Tests.Direct2DAlone.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support.Tests.DxgiAdapter.h"

#include <d2d1_1.h>
#include <d3d11.h>
#include <dwrite.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <wil/com.h>

// Direct2D alone, no library object. The selected tab's border of a TabControl (the geometry the library hands Direct2D, written
// out below with the library's own snapping arithmetic: tab 364, 132 - 436, 160 DIP, a hairline of max(1, round(scale)) device
// pixels, corner radius 5 DIP less half the hairline, the open path left edge, arc, top edge, arc, right edge) and one glyph run
// are drawn at the same translations by both ways. A position that is whole device pixels only up to float rounding (k / 1.5
// DIP is not exact) is rounded differently by Direct2D once its absolute value passes a power of two (the top edge reaches
// device row 256 at 144 DPI after a move of 58 device pixels): that is the stated cause of the named differences.
namespace
{
constexpr UINT kTargetWidth  = 800u;
constexpr UINT kTargetHeight = 440u;
constexpr int kSweepRows     = 130; // whole-pixel moves down 0..130: the tab's top edge (row 198 at 150%) passes device row 256 at 58

constexpr std::array<float, 3> kScales{1.25f, 1.5f, 1.75f};

enum class Content
{
    Stroke,   // the selected tab's border stroke alone
    Fill,     // the selected tab's fill alone
    Chrome,   // the tab's fill and its stroke (the fill first), as the library paints the selected tab
    Checkbox, // the Checkbox indicator's border stroke (DrawRoundedRectangle)
    Glyphs,   // one IDWriteTextLayout, grayscale antialiasing
};

[[nodiscard]] const char* ContentName(Content content) noexcept
{
    switch (content)
    {
        case Content::Stroke: return "tab border stroke";
        case Content::Fill: return "tab fill alone";
        case Content::Chrome: return "tab fill and stroke";
        case Content::Checkbox: return "checkbox indicator";
        case Content::Glyphs: return "glyph run";
    }
    return "";
}

struct Stack
{
    wil::com_ptr<ID3D11Device> d3d;
    wil::com_ptr<ID2D1Factory1> factory;
    wil::com_ptr<ID2D1Device> device;
    wil::com_ptr<ID2D1DeviceContext> context;
    wil::com_ptr<IDWriteFactory> write;
    wil::com_ptr<IDWriteTextLayout> layout;
    wil::com_ptr<ID2D1Bitmap1> target;
    wil::com_ptr<ID2D1Bitmap1> readback;
    wil::com_ptr<ID2D1SolidColorBrush> strokeBrush;
    wil::com_ptr<ID2D1SolidColorBrush> fillBrush;
    wil::com_ptr<ID2D1SolidColorBrush> textBrush;
    std::string adapter;
};

// The tab's geometry at one scale, the library's arithmetic (DxUi.Controls.cpp: SnapDipAt, ResolveBorderAt,
// PrepareTopRoundedAttachedRect) on floats.
struct TabGeometry
{
    wil::com_ptr<ID2D1PathGeometry> fill;
    wil::com_ptr<ID2D1PathGeometry> stroke;
    float widthDip = 0.0f;
    D2D1_RECT_F centreLine{};
    float lineRadius = 0.0f;
    D2D1_ROUNDED_RECT checkbox{}; // the indicator's centre line (ResolveBorderAt on 368, 10.4, 384, 26.4 DIP, radius 4)
    float checkboxWidthDip = 0.0f;
};

[[nodiscard]] float SnapDip(float scale, float dip) noexcept
{
    return std::round(dip * scale) / scale;
}

[[nodiscard]] bool CreateStack(Stack& stack, bool hardware)
{
    const HRESULT created = D3D11CreateDevice(nullptr,
                                              hardware ? D3D_DRIVER_TYPE_HARDWARE : D3D_DRIVER_TYPE_WARP,
                                              nullptr,
                                              D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                              nullptr,
                                              0u,
                                              D3D11_SDK_VERSION,
                                              stack.d3d.put(),
                                              nullptr,
                                              nullptr);
    if (FAILED(created))
        return false;
    wil::com_ptr<IDXGIDevice> dxgi;
    wil::com_ptr<IDXGIAdapter> adapter;
    wil::com_ptr<IDXGIAdapter1> adapter1;
    DXGI_ADAPTER_DESC1 description{};
    if (FAILED(stack.d3d->QueryInterface(IID_PPV_ARGS(dxgi.put()))) || FAILED(dxgi->GetAdapter(adapter.put())) ||
        FAILED(adapter->QueryInterface(IID_PPV_ARGS(adapter1.put()))) || FAILED(adapter1->GetDesc1(&description)) ||
        DxUi::TestSupport::IsSoftwareAdapter(description) == hardware)
        return false;
    {
        std::string name;
        for (const wchar_t character : description.Description)
        {
            if (character == L'\0')
                break;
            name.push_back(character < 0x80 ? static_cast<char>(character) : '?');
        }
        stack.adapter = std::format("{} (vendor 0x{:04X}, device 0x{:04X})", name, description.VendorId, description.DeviceId);
    }
    RequireSucceeded(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, stack.factory.put()), "Direct2D alone: create the factory");
    RequireSucceeded(stack.factory->CreateDevice(dxgi.get(), stack.device.put()), "Direct2D alone: create the Direct2D device");
    RequireSucceeded(stack.device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, stack.context.put()), "Direct2D alone: create the context");
    RequireSucceeded(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), stack.write.put_unknown()), "Direct2D alone: DirectWrite");

    const auto format  = D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED);
    const auto target  = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET, format, 96.0f, 96.0f);
    const auto readout = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_CPU_READ | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, format, 96.0f, 96.0f);
    RequireSucceeded(stack.context->CreateBitmap(D2D1::SizeU(kTargetWidth, kTargetHeight), nullptr, 0u, &target, stack.target.put()),
                     "Direct2D alone: create the target");
    RequireSucceeded(stack.context->CreateBitmap(D2D1::SizeU(kTargetWidth, kTargetHeight), nullptr, 0u, &readout, stack.readback.put()),
                     "Direct2D alone: create the readback");
    RequireSucceeded(stack.context->CreateSolidColorBrush(D2D1::ColorF(0.16f, 0.35f, 0.80f, 1.0f), stack.strokeBrush.put()), "Direct2D alone: stroke brush");
    RequireSucceeded(stack.context->CreateSolidColorBrush(D2D1::ColorF(0.92f, 0.93f, 0.97f, 1.0f), stack.fillBrush.put()), "Direct2D alone: fill brush");
    RequireSucceeded(stack.context->CreateSolidColorBrush(D2D1::ColorF(0.10f, 0.10f, 0.12f, 1.0f), stack.textBrush.put()), "Direct2D alone: text brush");

    wil::com_ptr<IDWriteTextFormat> textFormat;
    RequireSucceeded(
        stack.write->CreateTextFormat(
            L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", textFormat.put()),
        "Direct2D alone: text format");
    constexpr std::wstring_view kText = L"Direct2D alone: Hamburgefonstiv 0123456789 fjgy";
    RequireSucceeded(stack.write->CreateTextLayout(kText.data(), static_cast<UINT32>(kText.size()), textFormat.get(), 420.0f, 24.0f, stack.layout.put()),
                     "Direct2D alone: text layout");
    return true;
}

[[nodiscard]] TabGeometry CreateTabGeometry(Stack& stack, float scale)
{
    constexpr D2D1_RECT_F kTab{364.0f, 132.0f, 436.0f, 160.0f};
    constexpr float kRadiusDip        = 5.0f;
    constexpr float kFillExtensionDip = 1.0f;
    constexpr float kStrokeInsetDip   = 1.0f;

    TabGeometry geometry;
    const D2D1_RECT_F fillRect =
        D2D1::RectF(SnapDip(scale, kTab.left), SnapDip(scale, kTab.top), SnapDip(scale, kTab.right), SnapDip(scale, kTab.bottom + kFillExtensionDip));
    const D2D1_RECT_F strokeRect = D2D1::RectF(SnapDip(scale, kTab.left), SnapDip(scale, kTab.top), SnapDip(scale, kTab.right), SnapDip(scale, kTab.bottom));
    const float width            = std::max(0.0f, fillRect.right - fillRect.left);
    const float height           = std::max(0.0f, fillRect.bottom - fillRect.top);
    const float radius           = std::clamp(kRadiusDip, 0.0f, std::min(width * 0.5f, height));

    // The hairline: max(1, round(1 * scale)) device pixels, its centre line half its width inside the snapped edges.
    geometry.widthDip        = std::max(1.0f, std::round(scale)) / scale;
    const float half         = geometry.widthDip * 0.5f;
    geometry.centreLine      = D2D1::RectF(strokeRect.left + half, strokeRect.top + half, strokeRect.right - half, strokeRect.bottom - half);
    geometry.lineRadius      = std::max(0.0f, radius - half);
    const D2D1_RECT_F line   = geometry.centreLine;
    const float lineRadius   = geometry.lineRadius;
    const float strokeBottom = std::clamp(SnapDip(scale, kTab.bottom - kStrokeInsetDip), strokeRect.top + radius, fillRect.bottom);

    wil::com_ptr<ID2D1GeometrySink> sink;
    RequireSucceeded(stack.factory->CreatePathGeometry(geometry.fill.put()), "Direct2D alone: fill geometry");
    RequireSucceeded(geometry.fill->Open(sink.put()), "Direct2D alone: open the fill geometry");
    sink->BeginFigure(D2D1::Point2F(fillRect.left, fillRect.bottom), D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine(D2D1::Point2F(fillRect.left, fillRect.top + radius));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(fillRect.left + radius, fillRect.top), D2D1::SizeF(radius, radius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(fillRect.right - radius, fillRect.top));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(fillRect.right, fillRect.top + radius), D2D1::SizeF(radius, radius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(fillRect.right, fillRect.bottom));
    sink->AddLine(D2D1::Point2F(fillRect.left, fillRect.bottom));
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    RequireSucceeded(sink->Close(), "Direct2D alone: close the fill geometry");

    sink.reset();
    RequireSucceeded(stack.factory->CreatePathGeometry(geometry.stroke.put()), "Direct2D alone: stroke geometry");
    RequireSucceeded(geometry.stroke->Open(sink.put()), "Direct2D alone: open the stroke geometry");
    sink->BeginFigure(D2D1::Point2F(line.left, strokeBottom), D2D1_FIGURE_BEGIN_HOLLOW);
    sink->AddLine(D2D1::Point2F(line.left, line.top + lineRadius));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(line.left + lineRadius, line.top), D2D1::SizeF(lineRadius, lineRadius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(line.right - lineRadius, line.top));
    sink->AddArc(D2D1::ArcSegment(
        D2D1::Point2F(line.right, line.top + lineRadius), D2D1::SizeF(lineRadius, lineRadius), 0.0f, D2D1_SWEEP_DIRECTION_CLOCKWISE, D2D1_ARC_SIZE_SMALL));
    sink->AddLine(D2D1::Point2F(line.right, strokeBottom));
    sink->EndFigure(D2D1_FIGURE_END_OPEN);
    RequireSucceeded(sink->Close(), "Direct2D alone: close the stroke geometry");
    {
        // The Checkbox indicator: a 16 DIP square, radius 4, hairline border (DrawRoundedRect, then ResolveHairlineBorder).
        const D2D1_RECT_F outer    = D2D1::RectF(SnapDip(scale, 368.0f), SnapDip(scale, 10.4f), SnapDip(scale, 384.0f), SnapDip(scale, 26.4f));
        const float checkboxRadius = std::max(0.0f, 4.0f - half);
        geometry.checkboxWidthDip  = geometry.widthDip;
        geometry.checkbox =
            D2D1::RoundedRect(D2D1::RectF(outer.left + half, outer.top + half, outer.right - half, outer.bottom - half), checkboxRadius, checkboxRadius);
    }
    return geometry;
}

enum class Way
{
    DeviceDpi,  // the context at scale * 96 DPI, the content under the translation (device pixels / scale, in DIPs)
    WorldScale, // the context at 96 DPI, the content under [scale 0 0 scale 0 py]: the pixel scale in the world, whole pixel moves
};

// One draw of the content, the move (0, moveY) device pixels down, returned as the target's premultiplied BGRA bytes.
void Render(Stack& stack, const TabGeometry& geometry, Content content, Way way, float scale, int moveY, std::vector<uint8_t>& pixels)
{
    auto* const dc = stack.context.get();
    dc->SetTarget(stack.target.get());
    dc->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    if (way == Way::DeviceDpi)
    {
        dc->SetDpi(scale * 96.0f, scale * 96.0f);
        dc->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, static_cast<float>(double(moveY) / static_cast<double>(scale))));
    }
    else
    {
        dc->SetDpi(96.0f, 96.0f);
        dc->SetTransform(D2D1::Matrix3x2F(scale, 0.0f, 0.0f, scale, 0.0f, static_cast<float>(moveY)));
    }
    dc->BeginDraw();
    dc->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    switch (content)
    {
        case Content::Glyphs: dc->DrawTextLayout(D2D1::Point2F(40.0f, 40.0f), stack.layout.get(), stack.textBrush.get(), D2D1_DRAW_TEXT_OPTIONS_NONE); break;
        case Content::Checkbox: dc->DrawRoundedRectangle(&geometry.checkbox, stack.strokeBrush.get(), geometry.checkboxWidthDip); break;
        case Content::Fill: dc->FillGeometry(geometry.fill.get(), stack.fillBrush.get()); break;
        case Content::Stroke: dc->DrawGeometry(geometry.stroke.get(), stack.strokeBrush.get(), geometry.widthDip); break;
        case Content::Chrome:
            dc->FillGeometry(geometry.fill.get(), stack.fillBrush.get());
            dc->DrawGeometry(geometry.stroke.get(), stack.strokeBrush.get(), geometry.widthDip);
            break;
    }
    RequireSucceeded(dc->EndDraw(), "Direct2D alone: draw");
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    dc->SetDpi(96.0f, 96.0f);
    dc->SetTarget(nullptr);
    RequireSucceeded(stack.readback->CopyFromBitmap(nullptr, stack.target.get(), nullptr), "Direct2D alone: copy the pixels");
    D2D1_MAPPED_RECT mapped{};
    RequireSucceeded(stack.readback->Map(D2D1_MAP_OPTIONS_READ, &mapped), "Direct2D alone: map the pixels");
    pixels.resize(size_t(kTargetWidth) * kTargetHeight * 4u);
    for (UINT y = 0u; y < kTargetHeight; ++y)
        std::memcpy(pixels.data() + size_t(y) * kTargetWidth * 4u, mapped.bits + size_t(y) * mapped.pitch, size_t(kTargetWidth) * 4u);
    stack.readback->Unmap();
}

// What one series of comparisons shows: the number of moves, those that differ, the first and last, the most pixels in one
// move, the largest channel difference, and the pixels (in the unmoved picture's frame) that differ in any move.
struct Series
{
    size_t moves          = 0u;
    size_t differingMoves = 0u;
    int firstMove         = -1;
    int lastMove          = -1;
    uint32_t mostPixels   = 0u;
    uint32_t largestLevel = 0u;
    std::set<std::pair<UINT, UINT>> pixels;
};

// Compares `moved` rows [shift, height) with `reference` rows [0, height - shift): the rows both pictures hold. With shift 0
// the whole pictures. Differing pixels are noted in the reference's frame.
void Compare(const std::vector<uint8_t>& moved, const std::vector<uint8_t>& reference, int shift, int move, Series& series)
{
    ++series.moves;
    uint32_t count = 0u, level = 0u;
    for (UINT y = static_cast<UINT>(shift); y < kTargetHeight; ++y)
    {
        const uint8_t* const a = moved.data() + size_t(y) * kTargetWidth * 4u;
        const uint8_t* const b = reference.data() + size_t(y - static_cast<UINT>(shift)) * kTargetWidth * 4u;
        if (std::memcmp(a, b, size_t(kTargetWidth) * 4u) == 0)
            continue;
        for (UINT x = 0u; x < kTargetWidth; ++x)
        {
            uint32_t pixel = 0u;
            for (size_t channel = 0u; channel < 4u; ++channel)
                pixel = std::max(pixel, static_cast<uint32_t>(std::abs(int(a[x * 4u + channel]) - int(b[x * 4u + channel]))));
            if (pixel == 0u)
                continue;
            ++count;
            level = std::max(level, pixel);
            if (series.pixels.size() < 64u)
                series.pixels.insert({x, y - static_cast<UINT>(shift)});
        }
    }
    if (count == 0u)
        return;
    if (series.differingMoves++ == 0u)
        series.firstMove = move;
    series.lastMove     = move;
    series.mostPixels   = std::max(series.mostPixels, count);
    series.largestLevel = std::max(series.largestLevel, level);
}

struct Findings
{
    Series rigidDeviceDpi;  // way 1: the moved picture against the unmoved one shifted
    Series rigidWorldScale; // way 2: the same
    Series wayAgainstWay;   // way 1 against way 2 at the same move
};

[[nodiscard]] Findings Measure(Stack& stack, const TabGeometry& geometry, Content content, float scale)
{
    Findings findings;
    std::vector<uint8_t> reference1, reference2, moved1, moved2;
    for (int move = 0; move <= kSweepRows; ++move)
    {
        Render(stack, geometry, content, Way::DeviceDpi, scale, move, moved1);
        Render(stack, geometry, content, Way::WorldScale, scale, move, moved2);
        if (move == 0)
        {
            reference1 = moved1;
            reference2 = moved2;
        }
        Compare(moved1, reference1, move, move, findings.rigidDeviceDpi);
        Compare(moved2, reference2, move, move, findings.rigidWorldScale);
        Compare(moved1, moved2, 0, move, findings.wayAgainstWay);
    }
    return findings;
}

[[nodiscard]] std::string Row(float scale, Content content, const Series& series)
{
    return std::format("  {:4.2f}  {:<20}  {:3}/{:3}  {:>4}/{:<4}  {:4}  {:3}\n",
                       scale,
                       ContentName(content),
                       series.differingMoves,
                       series.moves,
                       series.firstMove,
                       series.lastMove,
                       series.mostPixels,
                       series.largestLevel);
}

[[nodiscard]] std::string Pixels(const Series& series)
{
    std::string text;
    for (const auto& [x, y] : series.pixels)
        text += std::format(" ({},{})", x, y);
    return text;
}

// What is asserted, on WARP only, is one-sided: what must be rigid is rigid, and a stroke that differs stays within what this
// machine's WARP showed (not before the named move, not in more pixels, not by more levels). That a stroke differs at all, that
// a glyph run moved in DIPs is not rigid, and that the two ways agree are printed, not asserted: another version of the software
// rasterizer may draw them otherwise, and the receipt keeps what this one drew.
// What WARP showed (Debug and Release, 18 December 2026): a tab fill is rigid under every move; the tab's border stroke
// is rigid at 125% and 175% and at 150% differs from the unmoved one shifted from the move of 58 pixels down (the top edge reaches
// device row 256) in exactly the four pixels 646 to 649 of row 198, with its fill in the same four; the Checkbox indicator's
// stroke differs in a few pixels from a move of 4, 10 and 20 pixels; a glyph run in grayscale is rigid at every move with the pixel
// scale in the world and is not with the move in DIPs. The two ways agree on the tab's stroke at every move; on the Checkbox
// indicator's they differ at 175% in 3 of the 131 moves (57 to 121, 11 pixels). The levels are those of this test's
// colors on a transparent target (the library's own test blends a translucent theme border onto its background and names at most
// 2 levels); a later change of Direct2D that moves a bound is meant to be seen here. The hardware adapter is printed, not asserted:
// on the Radeon of 18 December 2026 every stroke is rigid.
using Results = std::map<std::pair<int, int>, Findings>;

void AssertStrokeBounds(const Series& series, int firstMove, uint32_t mostPixels, uint32_t largestLevel, const char* what)
{
    if (series.differingMoves == 0u)
        return; // rigid here: nothing to bound
    Require(series.firstMove >= firstMove, what);
    Require(series.mostPixels <= mostPixels, what);
    Require(series.largestLevel <= largestLevel, what);
}

void AssertWarp(Results& all)
{
    const auto at = [&all](size_t scaleIndex, Content content) -> Findings& { return all[{int(scaleIndex), int(content)}]; };
    const std::set<std::pair<UINT, UINT>> cornerPixels{{646u, 198u}, {647u, 198u}, {648u, 198u}, {649u, 198u}};
    for (size_t scaleIndex = 0u; scaleIndex < kScales.size(); ++scaleIndex)
    {
        for (const Series* series : {&at(scaleIndex, Content::Fill).rigidDeviceDpi, &at(scaleIndex, Content::Fill).rigidWorldScale})
            Require(series->differingMoves == 0u, "Direct2D alone: a tab fill is rigid under every move");
        const Findings& glyphs = at(scaleIndex, Content::Glyphs);
        Require(glyphs.rigidWorldScale.differingMoves == 0u,
                "Direct2D alone: a grayscale glyph run is rigid under every move with the pixel scale in the world");
        for (const Content content : {Content::Stroke, Content::Chrome})
        {
            const Findings& findings = at(scaleIndex, content);
            if (scaleIndex == 1u)
                continue;
            Require(findings.rigidDeviceDpi.differingMoves == 0u && findings.rigidWorldScale.differingMoves == 0u,
                    "Direct2D alone: the tab border is rigid at 125% and 175%");
        }
    }
    for (const Content content : {Content::Stroke, Content::Chrome})
    {
        const Findings& findings = at(1u, content);
        const uint32_t levels    = content == Content::Stroke ? 12u : 7u;
        for (const Series* series : {&findings.rigidDeviceDpi, &findings.rigidWorldScale})
        {
            AssertStrokeBounds(*series, 58, 4u, levels, "Direct2D alone: the tab border at 150% differs from move 58 on at the earliest, in at most 4 pixels");
            Require(std::includes(cornerPixels.begin(), cornerPixels.end(), series->pixels.begin(), series->pixels.end()),
                    "Direct2D alone: the tab border differs in pixels 646 to 649 of row 198 only");
        }
    }
    constexpr std::array<int, 3> kCheckboxFirstMove{4, 10, 20};
    constexpr std::array<uint32_t, 3> kCheckboxPixels{3u, 13u, 11u};
    constexpr std::array<uint32_t, 3> kCheckboxLevels{8u, 24u, 20u};
    for (size_t scaleIndex = 0u; scaleIndex < kScales.size(); ++scaleIndex)
    {
        const Findings& findings = at(scaleIndex, Content::Checkbox);
        for (const Series* series : {&findings.rigidDeviceDpi, &findings.rigidWorldScale})
            AssertStrokeBounds(*series,
                               kCheckboxFirstMove[scaleIndex],
                               kCheckboxPixels[scaleIndex],
                               kCheckboxLevels[scaleIndex],
                               "Direct2D alone: the Checkbox indicator's stroke differs from the named move on at the earliest, within the named bounds");
    }
}

constexpr const char* kHeader = "  scale content               differing moves  first/last move  most px  max level\n";

void RunOn(bool hardware)
{
    Stack stack;
    if (! CreateStack(stack, hardware))
    {
        if (hardware)
        {
            std::cout << "  SKIP Direct2D alone: no hardware adapter (a capability skip)\n";
            return;
        }
        Require(false, "Direct2D alone: a WARP device with a Direct2D context");
        return;
    }
    std::cout << std::format("  Direct2D alone on {}: {} ({}x{} target; translation (0, k), k = 0..{} whole device pixels down)\n",
                             hardware ? "the hardware adapter" : "WARP",
                             stack.adapter,
                             kTargetWidth,
                             kTargetHeight,
                             kSweepRows);
    Results all; // (scale index, content)
    for (size_t scaleIndex = 0u; scaleIndex < kScales.size(); ++scaleIndex)
    {
        const TabGeometry geometry = CreateTabGeometry(stack, kScales[scaleIndex]);
        for (const Content content : {Content::Stroke, Content::Fill, Content::Chrome, Content::Checkbox, Content::Glyphs})
            all[{int(scaleIndex), int(content)}] = Measure(stack, geometry, content, kScales[scaleIndex]);
    }
    const auto print = [&](const char* title, Series Findings::* series)
    {
        std::cout << title << '\n' << kHeader;
        for (size_t scaleIndex = 0u; scaleIndex < kScales.size(); ++scaleIndex)
            for (const Content content : {Content::Stroke, Content::Fill, Content::Chrome, Content::Checkbox, Content::Glyphs})
            {
                const Findings& findings = all[{int(scaleIndex), int(content)}];
                std::cout << Row(kScales[scaleIndex], content, findings.*series);
                if ((findings.*series).differingMoves != 0u && content != Content::Glyphs)
                    std::cout << "        differing pixels (unmoved frame, up to 64):" << Pixels(findings.*series) << '\n';
            }
    };
    print("  way 1 (DPI s*96, the move in DIPs): the moved picture against the unmoved one shifted", &Findings::rigidDeviceDpi);
    print("  way 2 (96 DPI, the pixel scale in the world, whole pixel move): the moved picture against the unmoved one shifted", &Findings::rigidWorldScale);
    print("  way 1 against way 2 at the same move", &Findings::wayAgainstWay);
    if (! hardware)
        AssertWarp(all);
}
} // namespace

void TestDirect2DAloneDeviceDpiAgainstWorldScaleOnWarp()
{
    RunOn(false);
}

void TestDirect2DAloneDeviceDpiAgainstWorldScaleOnHardware()
{
    RunOn(true);
}
