#include "Controls.Tests.RetainedTextLayouts.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include "GraphicsFixture.h"
#include "Support.Tests.PresentedWindowCapture.h"

#include <array>
#include <cmath>
#include <format>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using namespace DxUi;

namespace
{
// ---- The equivalence matrix ------------------------------------------------------------------------------------------
// Every case draws one string into one box of one cell, as its callers do: DrawCenteredText (kTextDrawOptions, the format
// of a role, alignment, paragraph alignment, wrapping and reading direction), the host text of a control that draws with
// D2D1_DRAW_TEXT_OPTIONS_CLIP alone (ThroughputGraph's labels), and DrawCenteredText under a rotation (a disclosure chevron
// in motion). Each cell clips to itself, so a case that overflows its box cannot reach another cell.
enum class DrawMode : uint8_t
{
    Centered,
    ClipOnly,
    Rotated,
};

struct TextCase
{
    std::wstring_view text;
    FontRole role                        = FontRole::Body;
    DWRITE_TEXT_ALIGNMENT alignment      = DWRITE_TEXT_ALIGNMENT_LEADING;
    DWRITE_PARAGRAPH_ALIGNMENT paragraph = DWRITE_PARAGRAPH_ALIGNMENT_NEAR;
    bool wrap                            = false;
    FlowDirection flow                   = FlowDirection::LeftToRight;
    D2D1_RECT_F box                      = {}; // relative to the cell origin
    DrawMode mode                        = DrawMode::Centered;
};

constexpr float kCellWidthDip   = 112.0f;
constexpr float kCellHeightDip  = 48.0f;
constexpr size_t kColumns       = 10u;
constexpr size_t kRows          = 16u;
constexpr size_t kCellsPerFrame = kColumns * kRows;

// The strings: Latin text, an empty string, a line wider than every box, a paragraph that wraps, tabs, ampersands (DirectWrite
// has no prefix processing: they draw as written), colour emoji with a skin-tone modifier and a variation selector, CJK and
// Hangul, combining marks, Arabic with digits, hard line breaks taller than most boxes, and an icon-font glyph.
constexpr std::array<std::wstring_view, 12u> kTexts{
    L"Hamburgefonstiv",
    L"",
    L"The quick brown fox jumps over the lazy dog and keeps running past the edge",
    L"Wrapped words that need several lines to fit in a narrow box",
    L"Tab\tseparated\tcolumns",
    L"&File &Edit &&View",
    L"\U0001F600 \U0001F44D\U0001F3FD \u2764\uFE0F",
    L"\u6F22\u5B57\u304B\u306A\u30AB\u30CA \uD55C\uAD6D\uC5B4",
    L"e\u0301a\u0300o\u0308 Z\u0335\u0336 n\u0303",
    L"\u0645\u0631\u062D\u0628\u0627 \u0628\u0627\u0644\u0639\u0627\u0644\u0645 123",
    L"First line\r\nSecond line\nThird",
    L"\uE70D",
};

// The boxes, relative to the cell: whole DIPs, a fractional origin, a fractional size, a box narrower and one shorter than
// its text, zero width, zero height and a negative width.
constexpr std::array<D2D1_RECT_F, 8u> kBoxes{
    D2D1_RECT_F{4.0f, 4.0f, 104.0f, 30.0f},
    D2D1_RECT_F{4.3f, 5.7f, 104.3f, 31.7f},
    D2D1_RECT_F{4.0f, 4.0f, 94.45f, 24.6f},
    D2D1_RECT_F{2.5f, 2.25f, 40.75f, 20.125f},
    D2D1_RECT_F{4.0f, 4.0f, 108.0f, 10.5f},
    D2D1_RECT_F{4.0f, 4.0f, 4.0f, 30.0f},
    D2D1_RECT_F{4.0f, 4.0f, 100.0f, 4.0f},
    D2D1_RECT_F{60.0f, 4.0f, 20.0f, 30.0f},
};

constexpr std::array kAlignments{DWRITE_TEXT_ALIGNMENT_LEADING, DWRITE_TEXT_ALIGNMENT_CENTER, DWRITE_TEXT_ALIGNMENT_TRAILING};
constexpr std::array kParagraphs{DWRITE_PARAGRAPH_ALIGNMENT_NEAR, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, DWRITE_PARAGRAPH_ALIGNMENT_FAR};

// Boxes that share their width or their height with kBoxes[0], drawn first, in one frame, with the same text and format:
// a key that ignored the height or the width would draw one box's layout in another, which wraps or places the text
// differently, and the oracle would see it.
constexpr std::array<D2D1_RECT_F, 3u> kKeyPairBoxes{
    D2D1_RECT_F{4.0f, 4.0f, 104.0f, 30.0f}, // as kBoxes[0]
    D2D1_RECT_F{4.0f, 4.0f, 104.0f, 20.0f}, // same width, another height
    D2D1_RECT_F{4.0f, 4.0f, 64.0f, 30.0f},  // same height, another width
};
constexpr size_t kKeyPairCases = 2u * 3u * 3u * kKeyPairBoxes.size();

std::vector<TextCase> BuildCases()
{
    std::vector<TextCase> cases;
    for (const bool wrap : {true, false})
        for (const DWRITE_TEXT_ALIGNMENT alignment : kAlignments)
            for (const DWRITE_PARAGRAPH_ALIGNMENT paragraph : kParagraphs)
                for (const D2D1_RECT_F& box : kKeyPairBoxes)
                {
                    TextCase value;
                    value.text      = wrap ? kTexts[3] : kTexts[2]; // a paragraph that wraps; a line wider than every box
                    value.alignment = alignment;
                    value.paragraph = paragraph;
                    value.wrap      = wrap;
                    value.box       = box;
                    cases.push_back(value);
                }
    size_t index = 0u;
    for (size_t text = 0u; text < kTexts.size(); ++text)
        for (size_t box = 0u; box < kBoxes.size(); ++box)
            for (size_t layout = 0u; layout < 4u; ++layout)
            {
                // Half of the wrapping and reading-direction pairs per string and box, alternating, so each pair meets every
                // string and every box.
                if ((text + box + layout) % 2u != 0u)
                    continue;
                for (const DWRITE_TEXT_ALIGNMENT alignment : kAlignments)
                    for (const DWRITE_PARAGRAPH_ALIGNMENT paragraph : kParagraphs)
                    {
                        TextCase value;
                        value.text      = kTexts[text];
                        value.role      = text == kTexts.size() - 1u ? FontRole::Icon : (text % 3u == 1u ? FontRole::Small : FontRole::Body);
                        value.alignment = alignment;
                        value.paragraph = paragraph;
                        value.wrap      = (layout & 1u) != 0u;
                        value.flow      = (layout & 2u) != 0u ? FlowDirection::RightToLeft : FlowDirection::LeftToRight;
                        value.box       = kBoxes[box];
                        value.mode      = index % 7u == 3u ? DrawMode::ClipOnly : (index % 11u == 5u ? DrawMode::Rotated : DrawMode::Centered);
                        cases.push_back(value);
                        ++index;
                    }
            }
    return cases;
}

// Paints cases [first, first + kCellsPerFrame) of the matrix, one per cell.
class TextCaseSheet final : public Control
{
public:
    TextCaseSheet()                                = default;
    TextCaseSheet(const TextCaseSheet&)            = delete;
    TextCaseSheet& operator=(const TextCaseSheet&) = delete;
    TextCaseSheet(TextCaseSheet&&)                 = delete;
    TextCaseSheet& operator=(TextCaseSheet&&)      = delete;
    ~TextCaseSheet() override                      = default;

    std::span<const TextCase> cases;

    void Paint(ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const D2D1_COLOR_F ink = host.GetTheme().text;
        for (size_t index = 0u; index < cases.size() && index < kCellsPerFrame; ++index)
        {
            const TextCase& value  = cases[index];
            const float left       = static_cast<float>(index % kColumns) * kCellWidthDip;
            const float top        = static_cast<float>(index / kColumns) * kCellHeightDip;
            const D2D1_RECT_F cell = D2D1::RectF(left, top, left + kCellWidthDip, top + kCellHeightDip);
            const D2D1_RECT_F rect = D2D1::RectF(left + value.box.left, top + value.box.top, left + value.box.right, top + value.box.bottom);
            dc->PushAxisAlignedClip(cell, D2D1_ANTIALIAS_MODE_ALIASED);
            switch (value.mode)
            {
                case DrawMode::Centered:
                    DrawCenteredText(host, value.text, rect, value.role, ink, value.alignment, value.paragraph, value.wrap, value.flow);
                    break;
                case DrawMode::ClipOnly:
                    if (auto* format = host.GetTextFormat(value.role, value.alignment, value.paragraph, value.wrap, ResolveReadingDirection(value.flow)))
                        if (auto* brush = host.GetSolidBrush(ink))
                            DrawHostText(host, dc, value.text, format, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    break;
                case DrawMode::Rotated:
                {
                    D2D1_MATRIX_3X2_F previous{};
                    dc->GetTransform(&previous);
                    dc->SetTransform(D2D1::Matrix3x2F::Rotation(30.0f, D2D1::Point2F(left + kCellWidthDip * 0.5f, top + kCellHeightDip * 0.5f)) * previous);
                    DrawCenteredText(host, value.text, rect, value.role, ink, value.alignment, value.paragraph, value.wrap, value.flow);
                    dc->SetTransform(previous);
                    break;
                }
            }
            dc->PopAxisAlignedClip();
        }
    }
};

std::string DescribeCase(const TextCase& value)
{
    std::string text;
    for (const wchar_t unit : value.text)
        text += unit >= 0x20 && unit < 0x7F ? static_cast<char>(unit) : '?';
    return std::format("text \"{}\" role {} alignment {} paragraph {} wrap {} rtl {} box ({},{},{},{}) mode {}",
                       text,
                       static_cast<int>(value.role),
                       static_cast<int>(value.alignment),
                       static_cast<int>(value.paragraph),
                       value.wrap,
                       value.flow == FlowDirection::RightToLeft,
                       value.box.left,
                       value.box.top,
                       value.box.right,
                       value.box.bottom,
                       static_cast<int>(value.mode));
}

// The first case whose cell differs between two frames of the same cases, or none.
std::optional<size_t> FirstDifferingCase(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT width, float scale, size_t cases)
{
    for (size_t index = 0u; index < cases; ++index)
    {
        const auto x0 = static_cast<size_t>(std::floor(static_cast<float>(index % kColumns) * kCellWidthDip * scale));
        const auto y0 = static_cast<size_t>(std::floor(static_cast<float>(index / kColumns) * kCellHeightDip * scale));
        const auto x1 = static_cast<size_t>(std::ceil(static_cast<float>(index % kColumns + 1u) * kCellWidthDip * scale));
        const auto y1 = static_cast<size_t>(std::ceil(static_cast<float>(index / kColumns + 1u) * kCellHeightDip * scale));
        for (size_t y = y0; y < y1; ++y)
            for (size_t x = x0; x < (std::min)(x1, static_cast<size_t>(width)); ++x)
            {
                const size_t offset = (y * width + x) * 4u;
                if (offset + 4u <= a.size() && std::memcmp(a.data() + offset, b.data() + offset, 4u) != 0)
                    return index;
            }
    }
    return std::nullopt;
}

size_t CountDifferingPixels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) noexcept
{
    size_t count = 0u;
    for (size_t offset = 0u; offset + 4u <= a.size() && offset + 4u <= b.size(); offset += 4u)
        if (std::memcmp(a.data() + offset, b.data() + offset, 4u) != 0)
            ++count;
    return count;
}

struct MatrixTotals
{
    size_t cases       = 0u;
    size_t frames      = 0u;
    uint64_t created   = 0u; // layouts the table created
    uint64_t hits      = 0u;
    uint64_t bypass    = 0u;
    size_t formatTrims = 0u; // retained frames that began by trimming the host's format cache
};

// Draws `cases` on an embedded view at `dpi` three times per frame of cells: through DrawText (the seam), through the table
// on a frame whose strings are all new to it (every layout created), and again (every layout retained); all three must be
// byte-identical.
void RunMatrixOnEmbedded(std::span<const TextCase> cases, float dpi, MatrixTotals& totals)
{
    const float scale = dpi / 96.0f;
    const auto width  = static_cast<UINT>(std::ceil(kCellWidthDip * static_cast<float>(kColumns) * scale));
    const auto height = static_cast<UINT>(std::ceil(kCellHeightDip * static_cast<float>(kRows) * scale));
    GraphicsFixture gpu;
    gpu.width  = width;
    gpu.height = height;
    RequireSucceeded(gpu.Create(), "equivalence matrix WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "equivalence matrix graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "equivalence matrix view attaches");
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
    auto sheetOwner      = std::make_unique<TextCaseSheet>();
    TextCaseSheet& sheet = *sheetOwner;
    view.Controls().SetRoot(std::move(sheetOwner));
    ControlHost& host = view.Controls();
    const auto frame  = [&](bool retained, Detail::WorkCounters& work)
    {
        host.DebugSetTextLayoutCacheEnabledForTest(retained);
        view.MarkDirty();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(width, height, dpi), "equivalence matrix preparation");
        work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "equivalence matrix composition");
        std::vector<uint8_t> pixels;
        RequireSucceeded(gpu.Read(pixels), "equivalence matrix readback");
        return pixels;
    };
    for (size_t first = 0u; first < cases.size(); first += kCellsPerFrame)
    {
        const size_t count = (std::min)(kCellsPerFrame, cases.size() - first);
        sheet.cases        = cases.subspan(first, count);
        Detail::WorkCounters drawText{}, created{}, retained{};
        const std::vector<uint8_t> oracle = frame(false, drawText);
        Require(drawText.text.textLayoutCacheHits == 0u && drawText.text.textLayoutCacheMisses == 0u && drawText.resources.textLayout.created == 0u,
                "with the seam off every string is drawn through DrawText");
        const std::vector<uint8_t> fresh = frame(true, created);
        const std::vector<uint8_t> again = frame(true, retained);
        for (const auto& [name, candidate] : {std::pair{"created", &fresh}, std::pair{"retained", &again}})
        {
            if (*candidate == oracle)
                continue;
            const std::optional<size_t> differing = FirstDifferingCase(oracle, *candidate, width, scale, count);
            std::cerr << std::format("    [W2.1] {} DPI, {} layouts: {} pixels differ; first differing case {}: {}\n",
                                     dpi,
                                     name,
                                     CountDifferingPixels(oracle, *candidate),
                                     differing ? first + *differing : 0u,
                                     differing ? DescribeCase(cases[first + *differing]) : std::string("(outside every cell)"));
            Require(false, "a layout sized to the box and drawn at its origin draws exactly what DrawText draws");
        }
        Require(retained.resources.implicitTextLayout.created == retained.text.textLayoutCacheBypasses + retained.text.textLayoutCacheOverflows,
                "only bypassed strings still lay out inside DrawText");
        Require(retained.text.textLayoutCacheHits + retained.text.textLayoutCacheMisses ==
                    created.text.textLayoutCacheHits + created.text.textLayoutCacheMisses,
                "the table serves the same strings on both frames");
        // The matrix uses 108 format keys, more than the host's format cache keeps (96): a frame that starts by trimming it
        // gets new format objects, and a key holds its format, so those strings are laid out again (W2.8 bounds that cache).
        if (retained.text.formatCacheTrims == 0u && retained.text.textLayoutCacheMisses != 0u)
            std::cerr << std::format("    [W2.1] {} DPI frame {}: retained misses {} hits {}; created misses {} hits {} trims {}; entries {} capacity {}\n",
                                     dpi,
                                     first / kCellsPerFrame,
                                     retained.text.textLayoutCacheMisses,
                                     retained.text.textLayoutCacheHits,
                                     created.text.textLayoutCacheMisses,
                                     created.text.textLayoutCacheHits,
                                     created.text.formatCacheTrims,
                                     host.DebugGetTextLayoutCacheEntries(),
                                     host.DebugGetTextLayoutCacheCapacity());
        if (retained.text.formatCacheTrims == 0u)
            Require(retained.resources.textLayout.created == 0u && retained.text.textLayoutCacheMisses == 0u,
                    "a frame of the same strings and formats creates no layout");
        else
            ++totals.formatTrims;
        totals.created += created.text.textLayoutCacheMisses;
        totals.hits += retained.text.textLayoutCacheHits;
        totals.bypass += retained.text.textLayoutCacheBypasses;
        totals.cases += count;
        ++totals.frames;
    }
}

// The same matrix on a native window at the system DPI: the opaque chain draws ClearType text where the embedded surface
// draws grayscale.
void RunMatrixOnWindow(std::span<const TextCase> cases, MatrixTotals& totals)
{
    std::jthread fixture([&]
    {
        const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        WindowHost& host    = window.Host();
        auto theme          = MakeDefaultThemePalette(false);
        theme.reducedMotion = true;
        host.SetTheme(theme);
        auto sheetOwner      = std::make_unique<TextCaseSheet>();
        TextCaseSheet& sheet = *sheetOwner;
        host.SetRoot(std::move(sheetOwner));
        const float scale = static_cast<float>(GetDpiForWindow(window.Hwnd())) / 96.0f;
        RECT rect{0,
                  0,
                  static_cast<LONG>(std::ceil(kCellWidthDip * static_cast<float>(kColumns) * scale)),
                  static_cast<LONG>(std::ceil(kCellHeightDip * static_cast<float>(kRows) * scale))};
        const DWORD style   = static_cast<DWORD>(GetWindowLongPtrW(window.Hwnd(), GWL_STYLE));
        const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(window.Hwnd(), GWL_EXSTYLE));
        Require(AdjustWindowRectEx(&rect, style, FALSE, exStyle) != FALSE, "equivalence window rect adjusts");
        const SIZE outer{rect.right - rect.left, rect.bottom - rect.top};
        window.AllowOuterSizeBeyondDesktop(outer);
        Require(SetWindowPos(window.Hwnd(), nullptr, -32000, -32000, outer.cx, outer.cy, SWP_NOZORDER | SWP_NOACTIVATE) != FALSE, "equivalence window resizes");
        ShowWindow(window.Hwnd(), SW_SHOWNOACTIVATE);
        window.PumpMessages();
        const auto capture = [&](bool retained)
        {
            host.DebugSetTextLayoutCacheEnabledForTest(retained);
            WindowHostBitmapCapture bitmap;
            Require(host.DebugCaptureBitmap(bitmap), "the equivalence window renders and captures a frame");
            return bitmap;
        };
        for (size_t first = 0u; first < cases.size(); first += kCellsPerFrame)
        {
            const size_t count                    = (std::min)(kCellsPerFrame, cases.size() - first);
            sheet.cases                           = cases.subspan(first, count);
            const WindowHostBitmapCapture oracle  = capture(false);
            const WindowHostBitmapCapture created = capture(true);
            const WindowHostBitmapCapture again   = capture(true);
            for (const WindowHostBitmapCapture* candidate : {&created, &again})
            {
                if (candidate->bgraPixels == oracle.bgraPixels)
                    continue;
                const std::optional<size_t> differing = FirstDifferingCase(oracle.bgraPixels, candidate->bgraPixels, oracle.widthPx, scale, count);
                std::cerr << std::format("    [W2.1] window ({} DPI): {} pixels differ; first differing case {}: {}\n",
                                         96.0f * scale,
                                         CountDifferingPixels(oracle.bgraPixels, candidate->bgraPixels),
                                         differing ? first + *differing : 0u,
                                         differing ? DescribeCase(cases[first + *differing]) : std::string("(outside every cell)"));
                Require(false, "on a native window too, a retained layout draws exactly what DrawText draws");
            }
            totals.cases += count;
            ++totals.frames;
        }
    });
}
} // namespace

void TestRetainedTextLayoutsDrawWhatDrawTextDraws()
{
    const std::vector<TextCase> cases = BuildCases();
    size_t clipOnly = 0u, rotated = 0u;
    for (const TextCase& value : cases)
    {
        clipOnly += value.mode == DrawMode::ClipOnly ? 1u : 0u;
        rotated += value.mode == DrawMode::Rotated ? 1u : 0u;
    }
    Require(cases.size() == kKeyPairCases + kTexts.size() * kBoxes.size() * 2u * 9u && kKeyPairCases <= kCellsPerFrame && clipOnly > 0u && rotated > 0u,
            "the matrix covers every string and box with half of the wrapping and direction pairs, every alignment pair and each draw mode");
    // 100%, 125%, 150%, 175% and 200%.
    for (const float dpi : {96.0f, 120.0f, 144.0f, 168.0f, 192.0f})
    {
        MatrixTotals totals;
        RunMatrixOnEmbedded(cases, dpi, totals);
        std::cerr << std::format("    [W2.1] embedded {} DPI: {} cases in {} frames identical to DrawText ({} layouts created, {} retained draws, {} bypassed, "
                                 "{} frames after a format trim)\n",
                                 dpi,
                                 totals.cases,
                                 totals.frames,
                                 totals.created,
                                 totals.hits,
                                 totals.bypass,
                                 totals.formatTrims);
        Require(totals.created > 0u && totals.hits > 0u && totals.bypass > 0u && totals.formatTrims < totals.frames,
                "the matrix exercises created, retained and bypassed strings");
    }
    MatrixTotals window;
    RunMatrixOnWindow(cases, window);
    std::cerr << std::format("    [W2.1] native window: {} cases in {} frames identical to DrawText\n", window.cases, window.frames);
}

namespace
{
// Draws a list of strings, one per row, each at the same box size.
class StringRows final : public Control
{
public:
    StringRows()                             = default;
    StringRows(const StringRows&)            = delete;
    StringRows& operator=(const StringRows&) = delete;
    StringRows(StringRows&&)                 = delete;
    StringRows& operator=(StringRows&&)      = delete;
    ~StringRows() override                   = default;

    std::vector<std::wstring> strings;
    // Draw the strings as a single-line field does when its own layout could not be created (a null layout): that
    // fallback may show a revealed password, so it must retain nothing in the host's table.
    bool singleLineFallback = false;

    void Paint(ControlHost& host) const override
    {
        if (singleLineFallback)
        {
            for (size_t index = 0u; index < strings.size(); ++index)
            {
                const float top = 2.0f + static_cast<float>(index) * 20.0f;
                DrawSingleLineTextClippedWithLayout(host,
                                                    strings[index],
                                                    D2D1::RectF(2.0f, top, 200.0f, top + 18.0f),
                                                    FontRole::Body,
                                                    host.GetTheme().text,
                                                    0.0f,
                                                    DWRITE_READING_DIRECTION_LEFT_TO_RIGHT,
                                                    nullptr);
            }
            return;
        }
        for (size_t index = 0u; index < strings.size(); ++index)
        {
            const float top  = 2.0f + static_cast<float>(index % 40u) * 14.0f;
            const float left = 2.0f + static_cast<float>(index / 40u) * 150.0f;
            DrawCenteredText(
                host, strings[index], D2D1::RectF(left, top, left + 140.0f, top + 14.0f), FontRole::Small, host.GetTheme().text, DWRITE_TEXT_ALIGNMENT_LEADING);
        }
    }
};

struct LifetimeScene
{
    static constexpr UINT kWidth  = 640u;
    static constexpr UINT kHeight = 600u;
    GraphicsFixture gpu;
    EmbeddedHost view;
    StringRows* rows = nullptr;

    LifetimeScene()
    {
        gpu.width  = kWidth;
        gpu.height = kHeight;
        RequireSucceeded(gpu.Create(), "lifetime WARP device");
        std::shared_ptr<GraphicsDevice> graphics;
        RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "lifetime graphics device");
        RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "lifetime view attaches");
        auto theme          = MakeDefaultThemePalette(true);
        theme.reducedMotion = true;
        view.Controls().SetTheme(theme);
        auto owner = std::make_unique<StringRows>();
        rows       = owner.get();
        view.Controls().SetRoot(std::move(owner));
    }
    LifetimeScene(const LifetimeScene&)            = delete;
    LifetimeScene& operator=(const LifetimeScene&) = delete;
    LifetimeScene(LifetimeScene&&)                 = delete;
    LifetimeScene& operator=(LifetimeScene&&)      = delete;
    ~LifetimeScene()                               = default;

    // One frame of `strings` at `dpi`; its work and pixels.
    std::vector<uint8_t> Frame(std::vector<std::wstring> strings, Detail::WorkCounters& work, float dpi = 96.0f)
    {
        rows->strings = std::move(strings);
        view.MarkDirty();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(kWidth, kHeight, dpi), "lifetime preparation");
        work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "lifetime composition");
        std::vector<uint8_t> pixels;
        RequireSucceeded(gpu.Read(pixels), "lifetime readback");
        return pixels;
    }
    // The same frame through DrawText. That paint draws nothing from the table, which then holds nothing; the frame after
    // it draws the strings again through the table, so the table holds them as before.
    std::vector<uint8_t> Oracle(const std::vector<std::wstring>& strings, float dpi = 96.0f)
    {
        Detail::WorkCounters work{};
        view.Controls().DebugSetTextLayoutCacheEnabledForTest(false);
        std::vector<uint8_t> pixels = Frame(strings, work, dpi);
        Require(view.Controls().DebugGetTextLayoutCacheEntries() == 0u, "a paint through DrawText alone leaves the table empty");
        view.Controls().DebugSetTextLayoutCacheEnabledForTest(true);
        static_cast<void>(Frame(strings, work, dpi));
        return pixels;
    }
    [[nodiscard]] size_t Entries() const noexcept
    {
        return const_cast<EmbeddedHost&>(view).Controls().DebugGetTextLayoutCacheEntries();
    }
    [[nodiscard]] size_t Capacity() const noexcept
    {
        return const_cast<EmbeddedHost&>(view).Controls().DebugGetTextLayoutCacheCapacity();
    }
};

// Pumps this thread's messages for `durationMs` of real time, blocking between them.
void PumpFor(uint64_t durationMs)
{
    const uint64_t end = GetTickCount64() + durationMs;
    for (uint64_t now = GetTickCount64(); now < end; now = GetTickCount64())
    {
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0u, 0u, PM_REMOVE))
            static_cast<void>(DispatchQueuedMessageForTest(message));
        static_cast<void>(MsgWaitForMultipleObjectsEx(0u, nullptr, static_cast<DWORD>(end - now), QS_ALLINPUT, MWMO_INPUTAVAILABLE));
    }
}

std::vector<std::wstring> Numbered(std::wstring_view prefix, size_t count, size_t first = 0u)
{
    std::vector<std::wstring> strings;
    for (size_t index = 0u; index < count; ++index)
        strings.push_back(std::format(L"{}{}", prefix, first + index));
    return strings;
}
} // namespace

void TestRetainedTextLayoutsKeyBoundAndLifetime()
{
    LifetimeScene scene;
    Detail::WorkCounters work{};

    // Key: text, format and box. Three strings, then the same three again: created once, then retained.
    const std::vector<std::wstring> abc{L"Alpha", L"Beta", L"Gamma"};
    static_cast<void>(scene.Frame(abc, work));
    Require(work.text.textLayoutCacheMisses == 3u && work.resources.textLayout.created == 3u && work.resources.implicitTextLayout.created == 0u &&
                scene.Entries() == 3u,
            "three new strings create three retained layouts and lay out nothing inside DrawText");
    const std::vector<uint8_t> retained = scene.Frame(abc, work);
    Require(work.text.textLayoutCacheHits == 3u && work.resources.textLayout.created == 0u && scene.Entries() == 3u, "the same strings again create nothing");
    Require(retained == scene.Oracle(abc), "the retained frame equals the DrawText frame");

    // Resident entries are the strings the last paint drew: a paint that drops two strings releases their layouts.
    static_cast<void>(scene.Frame({L"Alpha", L"Delta"}, work));
    Require(work.text.textLayoutCacheMisses == 1u && work.text.textLayoutCacheHits == 1u && scene.Entries() == 2u,
            "after a paint of two strings, one of them new, the table holds those two");

    // Strings that differ in one unit, a string and its prefix, and the same string drawn twice never share an entry, and a
    // repeated string at the same box is one entry.
    const std::vector<std::wstring> similar{L"Item 1", L"Item 2", L"Item", L"Item 1", L"Item 10"};
    static_cast<void>(scene.Frame(similar, work));
    Require(scene.Entries() == 4u && work.text.textLayoutCacheMisses == 4u && work.text.textLayoutCacheHits == 1u,
            "distinct strings get distinct entries; a repeated string is one entry, hit by its second draw");
    Require(scene.Frame(similar, work) == scene.Oracle(similar), "similar strings draw their own text");

    // A string longer than the retained bound is laid out by DrawText, as before, and counted.
    const std::vector<std::wstring> longText{std::wstring(5000u, L'x'), std::wstring(65536u, L'y'), L"Short"};
    static_cast<void>(scene.Frame(longText, work));
    Require(work.text.textLayoutCacheBypasses == 2u && work.resources.implicitTextLayout.created == 2u && scene.Entries() == 1u,
            "strings over 4,096 units are drawn through DrawText and counted, never retained");
    Require(scene.Frame(longText, work) == scene.Oracle(longText), "long strings draw what DrawText draws");

    // The bound: a table lowered to one set of 32 ways keeps the first 32 strings of a 40-string paint and draws the other 8
    // through DrawText; the next paint creates nothing and evicts nothing the paint uses (no thrash within a frame).
    scene.view.Controls().DebugSetTextLayoutCacheLimitForTest(32u);
    static_cast<void>(scene.Frame({}, work));
    Require(scene.Entries() == 0u, "an empty paint releases every layout");
    const std::vector<std::wstring> forty = Numbered(L"Row ", 40u);
    static_cast<void>(scene.Frame(forty, work));
    Require(scene.Capacity() == 32u && scene.Entries() == 32u && work.text.textLayoutCacheMisses == 32u && work.text.textLayoutCacheOverflows == 8u,
            "at the bound a full set keeps its ways and the overflow is drawn without retention");
    const std::vector<uint8_t> bounded = scene.Frame(forty, work);
    Require(work.resources.textLayout.created == 0u && work.text.textLayoutCacheHits == 32u && work.text.textLayoutCacheOverflows == 8u &&
                scene.Entries() == 32u,
            "the next paint of the same strings creates no layout and evicts none");
    Require(bounded == scene.Oracle(forty), "strings beyond the bound still draw exactly");
    scene.view.Controls().DebugSetTextLayoutCacheLimitForTest(0u);

    // Growth: 300 distinct strings grow the table past one set and are all retained.
    const std::vector<std::wstring> many = Numbered(L"Cell ", 300u);
    static_cast<void>(scene.Frame(many, work));
    Require(scene.Entries() == 300u && work.text.textLayoutCacheOverflows == 0u && scene.Capacity() >= 512u, "the table grows to hold a paint's strings");
    static_cast<void>(scene.Frame(many, work));
    Require(work.resources.textLayout.created == 0u && work.text.textLayoutCacheHits == 300u, "a grown table serves the whole next paint");
    static_cast<void>(scene.Frame(abc, work));
    Require(scene.Entries() == 3u, "a paint of fewer strings releases the rest");

    // A DPI change keeps the table: layouts are in DIPs, so the same strings at the same DIP boxes are retained, and they
    // draw what DrawText draws at the new DPI.
    static_cast<void>(scene.Frame(abc, work, 144.0f));
    Require(work.resources.textLayout.created == 0u && work.text.textLayoutCacheHits == 3u, "a DPI change keeps every retained layout");
    Require(scene.Frame(abc, work, 144.0f) == scene.Oracle(abc, 144.0f), "retained layouts draw exactly at the new DPI");
    static_cast<void>(scene.Frame(abc, work));

    // Hidden: the view keeps nothing, not even the table's storage; shown again, it creates the strings once more.
    scene.view.SetVisible(false);
    Require(scene.Entries() == 0u && scene.Capacity() == 0u, "a hidden view keeps no retained layout and no table");
    scene.view.SetVisible(true);
    static_cast<void>(scene.Frame(abc, work));
    Require(work.text.textLayoutCacheMisses == 3u && scene.Entries() == 3u, "a shown view creates its strings again");

    // A zero-sized preparation releases the surface and the table with it.
    RequireSucceeded(scene.view.Prepare(0u, 0u), "zero-sized preparation");
    Require(scene.Entries() == 0u && scene.Capacity() == 0u, "a zero-sized view keeps no retained layout");
    static_cast<void>(scene.Frame(abc, work));

    // Device replacement (a new device and DirectWrite factory, a new typography revision) releases the table; the next
    // paint creates the strings with the new factory.
    std::shared_ptr<GraphicsDevice> replacement;
    RequireSucceeded(GraphicsDevice::Create(scene.gpu.device.get(), replacement), "replacement graphics device");
    RequireSucceeded(scene.view.ReplaceDevice(std::move(replacement)), "device replacement");
    Require(scene.Entries() == 0u, "a device replacement releases every retained layout");
    const std::vector<uint8_t> replaced = scene.Frame(abc, work);
    Require(work.text.textLayoutCacheMisses == 3u && replaced == scene.Oracle(abc), "after a replacement the strings are created again and draw exactly");

    // A single-line field's fallback (its own layout failed) may draw a revealed password: it draws through DrawText and
    // the host's table, whose released entries keep their strings, never sees the text.
    scene.rows->singleLineFallback = true;
    static_cast<void>(scene.Frame({L"correct horse battery staple", L"hunter2"}, work));
    Require(scene.Entries() == 0u && work.text.textLayoutCacheMisses == 0u && work.text.textLayoutCacheHits == 0u &&
                work.resources.implicitTextLayout.created == 2u,
            "the single-line fallback retains nothing in the host's table");
    scene.rows->singleLineFallback = false;
    static_cast<void>(scene.Frame(abc, work));

    // Composition only composites: a preparation of all-new strings creates their layouts, the composition none.
    scene.rows->strings = Numbered(L"Fresh ", 20u);
    scene.view.MarkDirty();
    Detail::WorkCounterScope prepare;
    RequireSucceeded(scene.view.Prepare(LifetimeScene::kWidth, LifetimeScene::kHeight), "all-new preparation");
    const Detail::WorkCounters prepared = prepare.Delta();
    scene.gpu.Bind();
    const Detail::WorkCounterScope compose;
    RequireSucceeded(scene.view.Composite(scene.gpu.context.get(), scene.gpu.Viewport()), "all-new composition");
    const Detail::WorkCounters composed = compose.Delta();
    Require(prepared.text.textLayoutCacheMisses == 20u && prepared.resources.textLayout.created == 20u, "the preparation creates the new strings' layouts");
    Require(Detail::TotalCreated(composed) == 0u && composed.text.textLayoutCacheMisses == 0u && composed.text.textLayoutCacheHits == 0u,
            "the composition creates nothing and looks nothing up");

    // Detached: nothing is kept.
    scene.view.Detach();
    Require(scene.Entries() == 0u && scene.Capacity() == 0u, "a detached view keeps no retained layout");
    std::cerr << "    [W2.1] key, bound, DPI, hide, zero size, device replacement, composition and detach behave as specified\n";
}

// W2.1 review F1: a native host in a child window receives no message when its top-level is minimized or its parent is
// hidden with SWP_HIDEWINDOW (ShowWindow does send the child WM_SHOWWINDOW); it finds out at its next schedule wake (a focused caret keeps one armed here) and
// releases its table there. A host resized to 0 px releases it in WM_SIZE. A parent's redraw block sends WM_SHOWWINDOW
// FALSE, which releases it too. Each time the next paint lays the strings out again and draws what DrawText draws.
void TestRetainedTextLayoutsReleasedWhenAChildHostCannotPaint()
{
    enum class Hide
    {
        ParentHidden,
        ParentHiddenWithoutMessage,
        ParentRedrawBlock,
        ZeroWidth,
    };
    for (const Hide hide : {Hide::ParentHidden, Hide::ParentHiddenWithoutMessage, Hide::ParentRedrawBlock, Hide::ZeroWidth})
    {
        wil::unique_hwnd parent(CreateWindowExW(WS_EX_NOACTIVATE,
                                                L"STATIC",
                                                L"retained text layout parent",
                                                WS_OVERLAPPED,
                                                -32000,
                                                -32000,
                                                360,
                                                240,
                                                nullptr,
                                                nullptr,
                                                GetModuleHandleW(nullptr),
                                                nullptr));
        Require(parent != nullptr, "the parent window is created");
        AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
        SetWindowLongPtrW(window.Hwnd(), GWL_STYLE, WS_CHILD | WS_VISIBLE);
        Require(SetParent(window.Hwnd(), parent.get()) != nullptr || GetLastError() == ERROR_SUCCESS, "the host window becomes a child");
        SetWindowPos(window.Hwnd(), nullptr, 0, 0, 320, 200, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        WindowHost& host = window.Host();
        host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{100u, 0u});
        auto root    = std::make_unique<Panel>();
        auto* first  = root->AddChild<Label>(L"Retained alpha");
        auto* second = root->AddChild<Label>(L"Retained beta");
        auto* field  = root->AddChild<TextField>(L"caret");
        first->SetBounds(D2D1::RectF(8.0f, 8.0f, 208.0f, 32.0f));
        second->SetBounds(D2D1::RectF(8.0f, 40.0f, 208.0f, 64.0f));
        field->SetBounds(D2D1::RectF(8.0f, 72.0f, 208.0f, 104.0f));
        host.SetRoot(std::move(root));
        ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
        PumpFor(200u);
        host.SetFocusControl(field, false);
        PumpFor(150u);
        WindowHostBitmapCapture painted;
        Require(host.DebugCaptureBitmap(painted) && host.DebugGetTextLayoutCacheEntries() >= 2u, "the child host retains its labels' layouts");
        if (hide == Hide::ParentHidden)
            ShowWindow(parent.get(), SW_HIDE);
        else if (hide == Hide::ParentHiddenWithoutMessage) // SWP_HIDEWINDOW: no WM_SHOWWINDOW to the parent or the child
            SetWindowPos(parent.get(), nullptr, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        else if (hide == Hide::ParentRedrawBlock)
            SendMessageW(parent.get(), WM_SETREDRAW, FALSE, 0);
        else
            SetWindowPos(window.Hwnd(), nullptr, 0, 0, 0, 200, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        PumpFor(1'500u); // the hidden host's probe wake comes within a second
        Require(host.DebugGetTextLayoutCacheEntries() == 0u && host.DebugGetTextLayoutCacheCapacity() == 0u,
                "a child host that cannot paint (parent hidden, parent redraw block, 0 px wide) keeps no retained layout");
        if (hide == Hide::ParentHidden || hide == Hide::ParentHiddenWithoutMessage)
            ShowWindow(parent.get(), SW_SHOWNOACTIVATE);
        else if (hide == Hide::ParentRedrawBlock)
            SendMessageW(parent.get(), WM_SETREDRAW, TRUE, 0);
        else
            SetWindowPos(window.Hwnd(), nullptr, 0, 0, 320, 200, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOMOVE);
        PumpFor(1'500u);
        WindowHostBitmapCapture refilled;
        Require(host.DebugCaptureBitmap(refilled), "the shown child host paints");
        const uint64_t entries = host.DebugGetTextLayoutCacheEntries();
        host.DebugSetTextLayoutCacheEnabledForTest(false);
        WindowHostBitmapCapture oracle;
        Require(host.DebugCaptureBitmap(oracle), "the shown child host paints through DrawText");
        host.DebugSetTextLayoutCacheEnabledForTest(true);
        Require(entries >= 2u && refilled.bgraPixels == oracle.bgraPixels, "the next paint refills the table and draws what DrawText draws");
        std::cerr << "    [W2.1] child host " << static_cast<int>(hide) << ": released while it could not paint, refilled with " << entries << " layouts\n";
        host.SetFocusControl(nullptr, false);
        SetParent(window.Hwnd(), nullptr);
    }
}

// ---- W9.5: a region paint ends a generation for the strings inside its region --------------------------------------------
namespace
{
// Draws its strings one per 14-DIP row from its top-left; declared, so an invalidation of it repaints only its bounds.
class RegionStrip final : public Control
{
public:
    RegionStrip()
    {
        DeclarePaintOverhang();
    }
    RegionStrip(const RegionStrip&)            = delete;
    RegionStrip& operator=(const RegionStrip&) = delete;
    RegionStrip(RegionStrip&&)                 = delete;
    RegionStrip& operator=(RegionStrip&&)      = delete;
    ~RegionStrip() override                    = default;

    std::vector<std::wstring> strings;
    float firstTop  = 2.0f;
    float boxHeight = 14.0f;
    float boxWidth  = 140.0f;

    // Its own invalidation: its bounds join the host's paint region.
    void Repaint() const noexcept
    {
        RequestInvalidate();
    }

    void Paint(ControlHost& host) const override
    {
        const D2D1_RECT_F bounds = GetBounds();
        for (size_t index = 0u; index < strings.size(); ++index)
        {
            const float top = bounds.top + firstTop + static_cast<float>(index) * boxHeight;
            DrawCenteredText(host,
                             strings[index],
                             D2D1::RectF(bounds.left + 2.0f, top, bounds.left + 2.0f + boxWidth, top + boxHeight),
                             FontRole::Small,
                             host.GetTheme().text,
                             DWRITE_TEXT_ALIGNMENT_LEADING);
        }
    }
};

// What one step of a region scenario saw, and the resident entries after it.
struct RegionStep
{
    uint64_t misses                                              = 0u;
    uint64_t hits                                                = 0u;
    uint64_t releases                                            = 0u;
    uint64_t remisses                                            = 0u;
    uint64_t regionRects                                         = 0u; // region rectangles painted (embedded) or partial presents (window)
    uint64_t wholeFrames                                         = 0u; // whole preparations (embedded) or whole presents (window)
    size_t entries                                               = 0u;
    friend bool operator==(const RegionStep&, const RegionStep&) = default;
};

std::vector<std::wstring> Strings(std::wstring_view prefix, size_t first, size_t count)
{
    std::vector<std::wstring> strings;
    for (size_t index = first; index < first + count; ++index)
        strings.push_back(std::format(L"{}{}", prefix, index));
    return strings;
}

// The scene on both hosts: strips A and B side by side, ten strings each and the same string "Shared" in the same box size (one
// entry drawn at two places), and an empty strip E below A.
struct RegionScene
{
    RegionStrip* a = nullptr;
    RegionStrip* b = nullptr;
    RegionStrip* e = nullptr;
    void Build(ControlHost& host)
    {
        auto root = std::make_unique<Panel>();
        a         = root->AddChild<RegionStrip>();
        b         = root->AddChild<RegionStrip>();
        e         = root->AddChild<RegionStrip>();
        a->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 170.0f));
        b->SetBounds(D2D1::RectF(160.0f, 0.0f, 310.0f, 170.0f));
        e->SetBounds(D2D1::RectF(0.0f, 180.0f, 150.0f, 230.0f));
        a->strings = Strings(L"Alpha ", 0u, 10u);
        a->strings.push_back(L"Shared");
        b->strings = Strings(L"Beta ", 0u, 10u);
        b->strings.push_back(L"Shared");
        host.SetRoot(std::move(root));
    }
};

[[nodiscard]] RegionStep StepOf(const Detail::WorkCounters& work, size_t entries) noexcept
{
    return RegionStep{work.text.textLayoutCacheMisses,
                      work.text.textLayoutCacheHits,
                      work.text.textLayoutCacheRegionReleases,
                      work.text.textLayoutCacheRegionRemisses,
                      work.frame.paintRegionRects + work.frame.presentsPartial,
                      work.frame.paintRegionFull + (work.frame.presents - work.frame.presentsPartial),
                      entries};
}

// The scenario through `frame` (a whole frame for nullptr, otherwise a region frame of that strip): every step's figures.
template <typename Frame> std::vector<RegionStep> RunRegionScenario(RegionScene& scene, const Frame& frame)
{
    const auto alpha = [&](size_t first) { scene.a->strings = Strings(L"Alpha ", first, 10u); };
    std::vector<RegionStep> steps;
    steps.push_back(frame(nullptr)); // 0: whole, 21 strings
    // 1: A scrolls by one and stops drawing "Shared": "Alpha 0" is absent once and stays; "Shared" (two places, one of them
    // outside A) stays; B's strings are not drawn and stay.
    alpha(1u);
    steps.push_back(frame(scene.a));
    // 2-21: twenty more region paints of A, each a scroll by one: each releases the string absent from two in a row.
    for (size_t scroll = 2u; scroll <= 21u; ++scroll)
    {
        alpha(scroll);
        steps.push_back(frame(scene.a));
    }
    // 22: a region paint of the empty strip draws nothing; it does not paint over A, so it neither counts nor resets A's.
    steps.push_back(frame(scene.e));
    // 23: A scrolls back by two: "Alpha 20" was absent once and is drawn again from its layout; "Alpha 19", released at 21,
    // is laid out again at the very place it was released from (counted).
    alpha(19u);
    steps.push_back(frame(scene.a));
    // 24: a whole frame: B's strings and "Shared" are hits, as are A's resident ones.
    steps.push_back(frame(nullptr));
    // 25-31: "Blink" at the end of A, present and absent: absent once and back (kept, no layout), absent once again with a
    // region paint that does not cover it in between (no reset), and absent a second time (released).
    const auto blink = [&](bool shown)
    {
        alpha(19u);
        if (shown)
            scene.a->strings.push_back(L"Blink");
    };
    blink(true); // 25
    steps.push_back(frame(scene.a));
    blink(false); // 26
    steps.push_back(frame(scene.a));
    blink(true); // 27
    steps.push_back(frame(scene.a));
    blink(false); // 28
    steps.push_back(frame(scene.a));
    steps.push_back(frame(scene.e)); // 29
    steps.push_back(frame(scene.a)); // 30
    blink(true);                     // 31
    steps.push_back(frame(scene.a));
    return steps;
}

void CheckRegionScenario(const std::vector<RegionStep>& steps, bool regionRelease, const char* hostName)
{
    Require(steps.size() == 32u, "the region scenario ran every step");
    for (size_t step = 0u; step < steps.size(); ++step)
        if (step < 3u || step >= 21u)
            std::cerr << std::format(
                "    [W9.5] {} step {}: misses {}, hits {}, region releases {}, re-misses {}, region rectangles {}, whole frames {}, entries {}\n",
                hostName,
                step,
                steps[step].misses,
                steps[step].hits,
                steps[step].releases,
                steps[step].remisses,
                steps[step].regionRects,
                steps[step].wholeFrames,
                steps[step].entries);
    // A window host laid its strings out for its show already: its first whole frame here hits them.
    // 22 draws of 21 strings ("Shared" twice).
    Require(steps[0].misses + steps[0].hits == 22u && steps[0].entries == 21u && steps[0].wholeFrames == 1u, "the first whole frame retains its 21 strings");
    for (size_t step = 1u; step < steps.size(); ++step)
        Require(step == 24u || (steps[step].regionRects != 0u && steps[step].wholeFrames == 0u), "each scenario step but 0 and 24 is a region frame");
    Require(steps[24].wholeFrames == 1u, "step 24 is a whole frame");
    uint64_t releases = 0u;
    for (const RegionStep& step : steps)
        releases += step.releases;
    if (regionRelease)
    {
        Require(steps[1].misses == 1u && steps[1].releases == 0u && steps[1].entries == 22u,
                "a string absent from one region paint keeps its layout; the string at two places stays");
        for (size_t step = 2u; step <= 21u; ++step)
            Require(steps[step].misses == 1u && steps[step].releases == 1u && steps[step].entries == 22u,
                    "a string absent from two region paints in a row is released; the strings outside the region stay");
        Require(steps[22].misses == 0u && steps[22].hits == 0u && steps[22].releases == 0u && steps[22].entries == 22u,
                "a region paint that draws nothing releases nothing");
        Require(steps[23].misses == 1u && steps[23].remisses == 1u && steps[23].releases == 0u && steps[23].entries == 23u,
                "a string absent once is drawn from its layout again; one laid out again where a region released it is counted");
        Require(steps[24].misses == 0u && steps[24].hits == 21u && steps[24].entries == 21u,
                "after any number of region paints the strings outside them are still retained: the whole frame creates nothing");
        Require(steps[25].misses == 1u && steps[25].entries == 22u, "a new string is laid out once");
        Require(steps[26].releases == 0u && steps[26].entries == 22u, "absent once: kept");
        Require(steps[27].misses == 0u && steps[27].hits == 11u, "back after one absence: drawn from its layout, nothing created");
        Require(steps[28].releases == 0u && steps[29].releases == 0u && steps[29].hits == 0u,
                "absent once again; a paint that does not cover it changes nothing");
        Require(steps[30].releases == 1u && steps[30].entries == 21u, "the second covering absence in a row releases it");
        Require(steps[31].misses == 1u && steps[31].remisses == 1u, "laid out again at the place it was released from, counted");
    }
    else
    {
        // As before W9.5: a region paint releases nothing, so the strings that left the region stay until a whole paint.
        Require(releases == 0u && steps[21].entries == 42u, "without the region release every scrolled-out string stays resident");
        Require(steps[24].entries == 21u, "the next whole frame releases what it did not draw");
    }
    std::cerr << std::format("    [W9.5] {} ({}): {} region releases over 30 region frames, {} re-misses, {} entries resident after the scroll\n",
                             hostName,
                             regionRelease ? "region release" : "as before W9.5",
                             releases,
                             steps[23].remisses + steps[31].remisses,
                             steps[21].entries);
}

// Sets the frame verifier and the region release for a scope.
class RegionSwitches final
{
public:
    RegionSwitches(bool verify, bool regionRelease) noexcept
        : _verify(Detail::GetPaintRegionVerificationForTest()),
          _release(Detail::TextLayoutRegionReleaseEnabled())
    {
        Detail::SetPaintRegionVerificationForTest(verify);
        Detail::SetTextLayoutRegionReleaseForTest(regionRelease);
    }
    ~RegionSwitches()
    {
        Detail::SetPaintRegionVerificationForTest(_verify);
        Detail::SetTextLayoutRegionReleaseForTest(_release);
    }
    RegionSwitches(const RegionSwitches&)            = delete;
    RegionSwitches& operator=(const RegionSwitches&) = delete;
    RegionSwitches(RegionSwitches&&)                 = delete;
    RegionSwitches& operator=(RegionSwitches&&)      = delete;

private:
    bool _verify  = false;
    bool _release = true;
};

std::vector<RegionStep> RunEmbeddedRegionScenario(bool verify, bool regionRelease, size_t limit = 0u)
{
    GraphicsFixture gpu;
    gpu.width  = 400u;
    gpu.height = 300u;
    RequireSucceeded(gpu.Create(), "region scenario WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "region scenario graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "region scenario view attaches");
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
    view.Controls().DebugSetTextLayoutCacheLimitForTest(limit);
    RegionScene scene;
    scene.Build(view.Controls());
    const RegionSwitches switches(verify, regionRelease);
    uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
    Detail::GetPaintRegionVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
    const auto frame = [&](RegionStrip* region)
    {
        if (region)
            region->Repaint();
        else
            view.MarkDirty();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "region scenario preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "region scenario composition");
        return StepOf(work, view.Controls().DebugGetTextLayoutCacheEntries());
    };
    std::vector<RegionStep> steps = RunRegionScenario(scene, frame);
    uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
    Detail::GetPaintRegionVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
    Require(mismatchesAfter == mismatchesBefore, "every verified region frame of the scenario equals its whole repaint");
    Require(! verify || verifiedAfter >= verifiedBefore + 23u, "the frame verifier checked every region frame of the scenario");
    if (limit != 0u)
        Require(view.Controls().DebugGetTextLayoutCacheCapacity() <= limit, "region paints keep the table within its ceiling");
    view.Detach();
    return steps;
}

std::vector<RegionStep> RunWindowRegionScenario(bool verify, bool regionRelease)
{
    std::vector<RegionStep> steps;
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the window region scenario cannot activate or focus desktop windows");
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            AttachedHostWindow window(WindowHost::PresentationMode::HwndSwapChain, true);
            WindowHost& host    = window.Host();
            auto theme          = host.GetTheme();
            theme.reducedMotion = true;
            host.SetTheme(theme);
            RegionScene scene;
            scene.Build(host);
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{400, 300}), "the region window shows off-screen without activation");
            PumpFor(200u);
            const RegionSwitches switches(verify, regionRelease);
            uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
            Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
            const float scale = static_cast<float>(host.GetDpi()) / 96.0f;
            const auto frame  = [&](RegionStrip* region)
            {
                RECT dirty{};
                if (region)
                {
                    const D2D1_RECT_F bounds = region->GetBounds();
                    dirty                    = RECT{static_cast<LONG>(std::floor(bounds.left * scale)),
                                                    static_cast<LONG>(std::floor(bounds.top * scale)),
                                                    static_cast<LONG>(std::ceil(bounds.right * scale)),
                                                    static_cast<LONG>(std::ceil(bounds.bottom * scale))};
                }
                else
                {
                    host.Invalidate();
                    static_cast<void>(GetClientRect(window.Hwnd(), &dirty));
                }
                const Detail::WorkCounterScope scope;
                host.DebugRenderDirtyRectForTest(dirty);
                return StepOf(scope.Delta(), host.DebugGetTextLayoutCacheEntries());
            };
            steps                  = RunRegionScenario(scene, frame);
            uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
            Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
            Require(mismatchesAfter == mismatchesBefore, "every verified region frame of the window scenario equals its whole repaint");
            Require(! verify || verifiedAfter >= verifiedBefore + 23u, "the window frame verifier checked every region frame of the scenario");
            Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u, "the window region scenario never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
    return steps;
}
} // namespace

void TestRetainedTextLayoutsRegionPaintReleasesWhatLeftItsRegion()
{
    // The frame verifier's reference paint works on a table of its own: the same counts with it on and off.
    const std::vector<RegionStep> verified   = RunEmbeddedRegionScenario(true, true);
    const std::vector<RegionStep> unverified = RunEmbeddedRegionScenario(false, true);
    Require(verified == unverified, "the embedded region scenario counts the same with the frame verifier on and off");
    CheckRegionScenario(verified, true, "embedded");
    // Negative control: the behaviour before W9.5, through the seam, keeps every string that left the region.
    CheckRegionScenario(RunEmbeddedRegionScenario(false, false), false, "embedded");
    // The ceiling still holds: at 32 entries region paints never grow the table past it.
    for (const RegionStep& step : RunEmbeddedRegionScenario(false, true, 32u))
        Require(step.entries <= 32u, "region paints never hold more entries than the ceiling");
}

void TestRetainedTextLayoutsWindowRegionPaintReleasesWhatLeftItsRegion()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the window region scenario needs an interactive desktop compositor");
        return;
    }
    const std::vector<RegionStep> verified   = RunWindowRegionScenario(true, true);
    const std::vector<RegionStep> unverified = RunWindowRegionScenario(false, true);
    Require(verified == unverified, "the window region scenario counts the same with the frame verifier on and off");
    CheckRegionScenario(verified, true, "window host");
    CheckRegionScenario(RunWindowRegionScenario(false, false), false, "window host");
}

namespace
{
struct SlideTotals
{
    uint64_t created = 0u, hits = 0u, misses = 0u, implicit = 0u, firstCreated = 0u;
    std::vector<std::vector<uint8_t>> frames;
};

// One Tree of a folder and two items, moved down by a fractional amount each frame (60 positions over 22.2 DIP), every
// frame a whole paint on an embedded view; the work of every frame after the first, and every frame's pixels.
SlideTotals SlideTreeRows(bool nominalBox)
{
    Detail::SetTreeNominalTextBoxForTest(nominalBox);
    constexpr UINT kWidth = 320u, kHeight = 240u;
    GraphicsFixture gpu;
    gpu.width  = kWidth;
    gpu.height = kHeight;
    RequireSucceeded(gpu.Create(), "slide WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "slide graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "slide view attaches");
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
    MutableTreeModel model;
    model.SetVisibleItems({TreeItemData{.id = 1, .text = L"Folder", .hasChildren = true, .expanded = true},
                           TreeItemData{.id = 2, .parentId = 1, .text = L"First item", .depth = 1},
                           TreeItemData{.id = 3, .parentId = 1, .text = L"Second item", .depth = 1}});
    auto root  = std::make_unique<Panel>();
    auto* tree = root->AddChild<Tree>();
    tree->SetModel(&model);
    view.Controls().SetRoot(std::move(root));
    SlideTotals totals;
    for (size_t frame = 0u; frame < 60u; ++frame)
    {
        const float top = 4.0f + static_cast<float>(frame) * 0.3713f;
        tree->SetBounds(D2D1::RectF(8.0f, top, 248.0f, top + 120.0f));
        view.MarkDirty();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(kWidth, kHeight), "slide preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "slide composition");
        std::vector<uint8_t> pixels;
        RequireSucceeded(gpu.Read(pixels), "slide readback");
        totals.frames.push_back(std::move(pixels));
        if (frame == 0u)
        {
            totals.firstCreated = work.resources.textLayout.created;
            continue;
        }
        totals.created += work.resources.textLayout.created;
        totals.hits += work.text.textLayoutCacheHits;
        totals.misses += work.text.textLayoutCacheMisses;
        totals.implicit += work.resources.implicitTextLayout.created;
    }
    view.Detach();
    Detail::SetTreeNominalTextBoxForTest(true);
    return totals;
}
} // namespace

void TestRetainedTextLayoutsSlidingTreeRowCreatesOneLayoutPerString()
{
    const SlideTotals nominal = SlideTreeRows(true);
    const SlideTotals derived = SlideTreeRows(false);
    std::cerr << std::format("    [W6.3] a Tree sliding over 60 fractional positions: first frame {} layouts; then created {}, hits {}, misses {} "
                             "(old rectangle: created {}, hits {}, misses {})\n",
                             nominal.firstCreated,
                             nominal.created,
                             nominal.hits,
                             nominal.misses,
                             derived.created,
                             derived.hits,
                             derived.misses);
    // Three labels and the folder's expander glyph.
    Require(nominal.firstCreated == 4u, "the first frame lays out each of the Tree's strings once");
    Require(nominal.created == 0u && nominal.misses == 0u && nominal.implicit == 0u && nominal.hits == 59u * 4u,
            "a sliding Tree row hits its one layout in every later frame");
    Require(derived.created > 0u, "negative control: with the old rectangle the sliding rows lay their strings out again");
    size_t differing = 0u;
    for (size_t frame = 0u; frame < nominal.frames.size(); ++frame)
        differing += nominal.frames[frame] != derived.frames[frame] ? 1u : 0u;
    Require(differing == 0u, "the nominal box draws the same pixels as the old rectangle at every position");
}

namespace
{
// ---- Text cut by a clipping control, beside a neighbour that repaints its own bounds -----------------------------------
// A string drawn by a control that clips it (a Tree label longer than the Tree is wide, a Grid cell cut at the Grid's edge, a
// label crossing a ScrollPanel's viewport edge) has ink beyond that control. A region paint of a neighbour meets that ink but
// does not paint the clipping control, which is culled: the string is still on screen and must keep its layout.

// Draws one short string in its bounds; declared, so its own flip repaints only its bounds (a hover, a blink).
class Flipper final : public Control
{
public:
    Flipper()
    {
        DeclarePaintOverhang();
    }
    Flipper(const Flipper&)            = delete;
    Flipper& operator=(const Flipper&) = delete;
    Flipper(Flipper&&)                 = delete;
    Flipper& operator=(Flipper&&)      = delete;
    ~Flipper() override                = default;

    bool on = true;

    void Flip() noexcept
    {
        on = ! on;
        RequestInvalidate();
    }

    void Paint(ControlHost& host) const override
    {
        if (! on)
            return;
        const D2D1_RECT_F bounds = GetBounds();
        DrawCenteredText(host,
                         L"|",
                         D2D1::RectF(bounds.left + 4.0f, bounds.top + 4.0f, bounds.left + 12.0f, bounds.top + 24.0f),
                         FontRole::Body,
                         host.GetTheme().text,
                         DWRITE_TEXT_ALIGNMENT_LEADING);
    }
};

// One column far wider than the Grid that shows it: every cell's text is cut at the Grid's edge.
class WideCellGridModel final : public IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 5u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 1u;
    }
    [[nodiscard]] GridColumnDesc GetColumn(size_t /*columnIndex*/) const override
    {
        GridColumnDesc column;
        column.id       = L"name";
        column.title    = L"A column title much wider than the grid";
        column.widthDip = 420.0f;
        return column;
    }
    void GetCellData(size_t rowIndex, size_t /*columnIndex*/, GridCellData& outCell) const override
    {
        outCell.kind = GridCellKind::Text;
        outCell.text = std::format(L"Row {} with a cell text much longer than the grid is wide", rowIndex);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 5u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};

enum class ClippedText : uint8_t
{
    TreeLabels,     // a Tree whose labels are longer than it is wide
    GridCells,      // a Grid whose cells are cut at its edge
    ViewportLabels, // strings crossing a ScrollPanel's viewport edge
};

enum class Neighbour : uint8_t
{
    Flipper,    // a declared control that repaints its own bounds
    FieldCaret, // a focused TextField whose caret blinks (its ink alone joins the region)
    // With the ScrollPanel's labels only: the neighbour inside the same ScrollPanel, beside the labels, in the viewport.
    InnerFlipper,
    InnerCaret,
};

[[nodiscard]] bool IsCaret(Neighbour neighbour) noexcept
{
    return neighbour == Neighbour::FieldCaret || neighbour == Neighbour::InnerCaret;
}

[[nodiscard]] const char* NameOf(Neighbour neighbour) noexcept
{
    switch (neighbour)
    {
        case Neighbour::Flipper: return "a repainting neighbour";
        case Neighbour::FieldCaret: return "a blinking caret";
        case Neighbour::InnerFlipper: return "a repainting neighbour in the same viewport";
        case Neighbour::InnerCaret: return "a blinking caret in the same viewport";
    }
    return "?";
}

[[nodiscard]] const char* NameOf(ClippedText text) noexcept
{
    switch (text)
    {
        case ClippedText::TreeLabels: return "Tree labels";
        case ClippedText::GridCells: return "Grid cells";
        case ClippedText::ViewportLabels: return "ScrollPanel viewport labels";
    }
    return "?";
}

// The clipped text and its neighbour; `Change` is a region paint of the clipping control itself (a selection, a repaint),
// which draws its strings again.
struct ClippedScene
{
    MutableTreeModel treeModel;
    WideCellGridModel gridModel;
    Tree* tree         = nullptr;
    Grid* grid         = nullptr;
    RegionStrip* strip = nullptr;
    Flipper* flipper   = nullptr;
    TextField* field   = nullptr;
    ClippedText text   = ClippedText::TreeLabels;
    uint64_t selected  = 1u;
    void Build(ControlHost& host, ClippedText clipped, Neighbour neighbour, bool rightToLeft)
    {
        text      = clipped;
        auto root = std::make_unique<Panel>();
        if (rightToLeft)
            root->SetFlowDirection(FlowDirection::RightToLeft);
        // The clipping control on the left, its neighbour beside it, where the cut text reaches. Right to left, the text overflows
        // its box to the left: the scene is mirrored (the controls' bounds are not), the clipping control on the right.
        const auto place = [rightToLeft](const D2D1_RECT_F& rect)
        { return rightToLeft ? D2D1::RectF(400.0f - rect.right, rect.top, 400.0f - rect.left, rect.bottom) : rect; };
        D2D1_RECT_F neighbourBounds = D2D1::RectF(170.0f, 0.0f, 390.0f, 180.0f);
        const bool inner            = neighbour == Neighbour::InnerFlipper || neighbour == Neighbour::InnerCaret;
        Require(! inner || clipped == ClippedText::ViewportLabels, "a neighbour in the same viewport goes with the ScrollPanel's labels");
        ScrollPanel* scroll = nullptr;
        switch (clipped)
        {
            case ClippedText::TreeLabels:
            {
                std::vector<TreeItemData> items;
                for (uint64_t id = 1u; id <= 5u; ++id)
                    items.push_back(TreeItemData{.id = id, .text = std::format(L"Row {} with a label much longer than the tree is wide", id)});
                treeModel.SetVisibleItems(std::move(items));
                tree = root->AddChild<Tree>();
                tree->SetModel(&treeModel);
                tree->SetBounds(place(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f)));
                break;
            }
            case ClippedText::GridCells:
                grid = root->AddChild<Grid>();
                grid->SetModel(&gridModel);
                grid->SetBounds(place(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f)));
                break;
            case ClippedText::ViewportLabels:
            {
                // Strings in 20-DIP boxes every 20 DIP from 14: the box at 94-114 crosses the viewport's bottom at 100, its ink
                // reaching past 104. The neighbour lies below the viewport and beyond the ScrollPanel's reach (3 DIP), where that
                // string's ink reaches: a region of the neighbour culls the ScrollPanel. The strings in the boxes from 114 lie
                // wholly below the viewport: the strip draws them, and they show nowhere.
                // A neighbour in the same viewport sits beside a narrower strip, in the viewport: its region paints the
                // ScrollPanel and culls the strip.
                scroll = root->AddChild<ScrollPanel>();
                scroll->SetBounds(place(D2D1::RectF(0.0f, 0.0f, 150.0f, 100.0f)));
                scroll->SetInternalScrollbarEnabled(false);
                strip = scroll->AddChild<RegionStrip>();
                strip->SetBounds(place(D2D1::RectF(0.0f, 0.0f, inner ? 70.0f : 150.0f, 200.0f)));
                strip->boxHeight = 20.0f;
                strip->firstTop  = 14.0f;
                strip->boxWidth  = inner ? 66.0f : 140.0f;
                strip->strings   = Strings(inner ? L"Row " : L"Viewport row ", 0u, 9u);
                scroll->SetContentHeight(200.0f);
                neighbourBounds = inner ? D2D1::RectF(80.0f, 8.0f, 148.0f, 60.0f) : D2D1::RectF(0.0f, 104.0f, 150.0f, 180.0f);
                break;
            }
        }
        Panel& neighbourParent = inner ? static_cast<Panel&>(*scroll) : static_cast<Panel&>(*root);
        if (! IsCaret(neighbour))
        {
            flipper = neighbourParent.AddChild<Flipper>();
            flipper->SetBounds(place(neighbourBounds));
        }
        else
        {
            field = neighbourParent.AddChild<TextField>(L"");
            field->SetBounds(place(D2D1::RectF(neighbourBounds.left, 8.0f, neighbourBounds.right, 40.0f)));
        }
        host.SetRoot(std::move(root));
    }
    void Change()
    {
        switch (text)
        {
            case ClippedText::TreeLabels:
                selected = 1u + selected % 5u;
                tree->SetSelectedItemId(selected);
                break;
            case ClippedText::GridCells:
            {
                selected               = 1u + selected % 5u;
                const uint64_t rows[1] = {selected - 1u};
                grid->SetSelectedRowIds(rows);
                break;
            }
            case ClippedText::ViewportLabels: strip->Repaint(); break;
        }
    }
};

struct ClippedTotals
{
    uint64_t releases = 0u, remisses = 0u, misses = 0u, hits = 0u, created = 0u, regionFrames = 0u, wholeFrames = 0u;
    std::vector<std::vector<uint8_t>> frames;
    void Add(const Detail::WorkCounters& work)
    {
        releases += work.text.textLayoutCacheRegionReleases;
        remisses += work.text.textLayoutCacheRegionRemisses;
        misses += work.text.textLayoutCacheMisses;
        hits += work.text.textLayoutCacheHits;
        created += work.resources.textLayout.created;
        regionFrames += work.frame.paintRegionRects + work.frame.presentsPartial != 0u && work.frame.paintRegionFull == 0u ? 1u : 0u;
        wholeFrames += work.frame.paintRegionFull + (work.frame.presents - work.frame.presentsPartial);
    }
};

struct ClippedRun
{
    ClippedText text    = ClippedText::TreeLabels;
    Neighbour neighbour = Neighbour::Flipper;
    float dpi           = 96.0f;
    bool rightToLeft    = false;
    bool regionRelease  = true;
    bool readPixels     = false;
    size_t cycles       = 100u;
};

// Embedded host, WARP. Each cycle: the neighbour flips twice (two region paints of its own pixels), then the clipping control
// changes (a region paint of it). The totals are those of the cycles, after a first whole frame.
ClippedTotals RunEmbeddedClippedScene(const ClippedRun& run)
{
    const RegionSwitches switches(false, run.regionRelease);
    const float scale = run.dpi / 96.0f;
    GraphicsFixture gpu;
    gpu.width  = static_cast<UINT>(std::lround(400.0f * scale));
    gpu.height = static_cast<UINT>(std::lround(200.0f * scale));
    RequireSucceeded(gpu.Create(), "clipped scene WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "clipped scene graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "clipped scene view attaches");
    ControlHost& host   = view.Controls();
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = ! IsCaret(run.neighbour); // a caret blinks only with motion on
    host.SetTheme(theme);
    if (IsCaret(run.neighbour))
        host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    ClippedScene scene;
    scene.Build(host, run.text, run.neighbour, run.rightToLeft);
    uint64_t now = 10'000u;
    ClippedTotals totals;
    const auto frame = [&](bool count)
    {
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(gpu.width, gpu.height, run.dpi), "clipped scene preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "clipped scene composition");
        if (! count)
            return;
        totals.Add(work);
        if (run.readPixels)
        {
            std::vector<uint8_t> pixels;
            RequireSucceeded(gpu.Read(pixels), "clipped scene readback");
            totals.frames.push_back(std::move(pixels));
        }
    };
    view.MarkDirty();
    frame(false);
    static_cast<void>(view.AdvanceAnimation(now)); // the root's discovery tick
    // Motion (a focus ring, a selection) settles before the cycles, 16 ms a frame.
    const auto settle = [&]
    {
        for (size_t step = 0u; step < 200u && AnimationRequested(view.GetAnimationRequest()); ++step)
        {
            if (view.GetAnimationRequest().kind != EmbeddedAnimationRequest::Kind::Continuous)
                break; // only the caret's deadline is left
            now += 16u;
            static_cast<void>(view.AdvanceAnimation(now));
            frame(false);
        }
    };
    if (scene.field)
        host.SetFocusControl(scene.field, false);
    settle();
    frame(false);
    const auto flip = [&]
    {
        if (scene.flipper)
            scene.flipper->Flip();
        else
        {
            // The next caret phase, on the fixture's clock: the view's own deadline.
            const EmbeddedAnimationRequest request = view.GetAnimationRequest();
            Require(request.kind == EmbeddedAnimationRequest::Kind::Deadline, "the focused caret holds a deadline");
            now = (std::max)(now + 1u, request.dueTickMs);
            static_cast<void>(view.AdvanceAnimation(now));
        }
        frame(true);
    };
    for (size_t cycle = 0u; cycle < run.cycles; ++cycle)
    {
        flip();
        flip();
        scene.Change();
        frame(true);
        if (IsCaret(run.neighbour))
            settle(); // a selection's transition, if any, ends before the next blink
    }
    view.Detach();
    return totals;
}
} // namespace

void TestRetainedTextLayoutsClippedTextStaysWhileANeighbourRepaints()
{
    struct Case
    {
        ClippedText text;
        Neighbour neighbour;
        float dpi;
        bool rightToLeft;
        size_t cycles;
        bool pixels;
    };
    constexpr Case kCases[] = {
        {ClippedText::TreeLabels, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::TreeLabels, Neighbour::Flipper, 144.0f, false, 30u, true},
        {ClippedText::TreeLabels, Neighbour::Flipper, 96.0f, true, 30u, true},
        {ClippedText::GridCells, Neighbour::Flipper, 96.0f, false, 30u, true},
        {ClippedText::GridCells, Neighbour::Flipper, 144.0f, false, 30u, false},
        {ClippedText::ViewportLabels, Neighbour::Flipper, 96.0f, false, 30u, true},
        {ClippedText::ViewportLabels, Neighbour::Flipper, 144.0f, false, 30u, false},
        {ClippedText::TreeLabels, Neighbour::FieldCaret, 96.0f, false, 30u, true},
        {ClippedText::TreeLabels, Neighbour::FieldCaret, 144.0f, false, 30u, false},
        {ClippedText::GridCells, Neighbour::FieldCaret, 96.0f, false, 30u, false},
        {ClippedText::ViewportLabels, Neighbour::InnerCaret, 96.0f, false, 30u, true},
        {ClippedText::ViewportLabels, Neighbour::InnerCaret, 144.0f, false, 30u, false},
        {ClippedText::ViewportLabels, Neighbour::InnerFlipper, 96.0f, false, 30u, false},
    };
    for (const Case& test : kCases)
    {
        ClippedRun run{
            .text = test.text, .neighbour = test.neighbour, .dpi = test.dpi, .rightToLeft = test.rightToLeft, .readPixels = test.pixels, .cycles = test.cycles};
        const ClippedTotals released = RunEmbeddedClippedScene(run);
        run.regionRelease            = false;
        const ClippedTotals kept     = RunEmbeddedClippedScene(run);
        std::cerr << std::format("    [W9.5] embedded, {} beside {} at {} DPI{}, {} cycles: region releases {}, re-misses {}, misses {}, hits {}, "
                                 "text layouts created {}, region frames {}, whole frames {} (region release off: created {}, hits {})\n",
                                 NameOf(test.text),
                                 NameOf(test.neighbour),
                                 test.dpi,
                                 test.rightToLeft ? ", right to left" : "",
                                 test.cycles,
                                 released.releases,
                                 released.remisses,
                                 released.misses,
                                 released.hits,
                                 released.created,
                                 released.regionFrames,
                                 released.wholeFrames,
                                 kept.created,
                                 kept.hits);
        Require(released.wholeFrames == 0u && released.regionFrames >= 2u * test.cycles, "the cycles paint regions only");
        static_cast<void>(CheckDxUiTestResult(released.frames == kept.frames, "the frames are the same pixels with the region release on and off"));
        // The cut text never leaves the screen: no region paint releases it, so nothing is laid out again.
        static_cast<void>(
            CheckDxUiTestResult(released.releases == 0u && released.remisses == 0u, "no string still on screen is released by a region paint beside it"));
        static_cast<void>(
            CheckDxUiTestResult(released.misses == 0u && released.created == kept.created, "the repaints draw every string from its retained layout"));
    }
}

namespace
{
// The same on a window host (hardware-independent: a present of the window's own swap chain), the dirty rectangles given.
ClippedTotals RunWindowClippedScene(ClippedText text, Neighbour neighbour, WindowHost::PresentationMode mode, bool regionRelease, size_t cycles)
{
    ClippedTotals totals;
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the clipped window scene cannot activate or focus desktop windows");
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            AttachedHostWindow window(mode, true);
            WindowHost& host    = window.Host();
            auto theme          = host.GetTheme();
            theme.reducedMotion = true;
            host.SetTheme(theme);
            ClippedScene scene;
            scene.Build(host, text, neighbour, false);
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{400, 200}), "the clipped window shows off-screen without activation");
            PumpFor(200u);
            const RegionSwitches switches(true, regionRelease);
            uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
            Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
            const float scale   = static_cast<float>(host.GetDpi()) / 96.0f;
            const auto pixelsOf = [scale](const D2D1_RECT_F& bounds)
            {
                return RECT{static_cast<LONG>(std::floor(bounds.left * scale)),
                            static_cast<LONG>(std::floor(bounds.top * scale)),
                            static_cast<LONG>(std::ceil(bounds.right * scale)),
                            static_cast<LONG>(std::ceil(bounds.bottom * scale))};
            };
            const auto frame = [&](const RECT& dirty)
            {
                const Detail::WorkCounterScope scope;
                host.DebugRenderDirtyRectForTest(dirty);
                totals.Add(scope.Delta());
            };
            const Control* clipping = scene.tree   ? static_cast<const Control*>(scene.tree)
                                      : scene.grid ? static_cast<const Control*>(scene.grid)
                                                   : static_cast<const Control*>(scene.strip);
            for (size_t cycle = 0u; cycle < cycles; ++cycle)
            {
                scene.flipper->Flip();
                frame(pixelsOf(scene.flipper->GetBounds()));
                scene.flipper->Flip();
                frame(pixelsOf(scene.flipper->GetBounds()));
                scene.Change();
                frame(pixelsOf(text == ClippedText::ViewportLabels ? D2D1::RectF(0.0f, 0.0f, 150.0f, 100.0f) : clipping->GetBounds()));
            }
            uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
            Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
            Require(mismatchesAfter == mismatchesBefore, "every verified region frame of the clipped window scene equals its whole repaint");
            Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u, "the clipped window scene never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
    return totals;
}
} // namespace

void TestRetainedTextLayoutsWindowClippedTextStaysWhileANeighbourRepaints()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the clipped window scene needs an interactive desktop compositor");
        return;
    }
    for (const WindowHost::PresentationMode mode : {WindowHost::PresentationMode::HwndSwapChain, WindowHost::PresentationMode::CompositionSwapChain})
        for (const auto& [text, neighbour] : {std::pair{ClippedText::TreeLabels, Neighbour::Flipper},
                                              std::pair{ClippedText::GridCells, Neighbour::Flipper},
                                              std::pair{ClippedText::ViewportLabels, Neighbour::Flipper},
                                              std::pair{ClippedText::ViewportLabels, Neighbour::InnerFlipper}})
        {
            const ClippedTotals totals = RunWindowClippedScene(text, neighbour, mode, true, 30u);
            std::cerr << std::format("    [W9.5] window host ({}), {} beside {}, 30 cycles: region releases {}, re-misses {}, misses {}, "
                                     "hits {}, text layouts created {}, region frames {}, whole frames {}\n",
                                     mode == WindowHost::PresentationMode::HwndSwapChain ? "hwnd" : "composition",
                                     NameOf(text),
                                     NameOf(neighbour),
                                     totals.releases,
                                     totals.remisses,
                                     totals.misses,
                                     totals.hits,
                                     totals.created,
                                     totals.regionFrames,
                                     totals.wholeFrames);
            Require(totals.regionFrames >= 2u * 30u, "the neighbour's repaints present regions only");
            static_cast<void>(CheckDxUiTestResult(totals.releases == 0u && totals.remisses == 0u && totals.misses == 0u,
                                                  "no string still on screen is released by a region paint beside it"));
        }
}

void TestRetainedTextLayoutsRowsDrawnOutsideAViewportStayBounded()
{
    // A ScrollPanel's 100-DIP viewport scrolled by 65 DIP over a 230-DIP strip that draws eleven 20-DIP rows from 5 DIP: three
    // above the viewport and three below it, wholly outside it, the overscans. Each step moves its rows by one, a region paint of the
    // strip (its visible part, the viewport): one new string enters at the bottom and the top one is no longer drawn.
    constexpr size_t kStripRows = 11u, kSteps = 80u, kSettled = 20u;
    GraphicsFixture gpu;
    // A view large enough that the strip's visible part is less than half of it (a larger region repaints whole).
    gpu.width  = 400u;
    gpu.height = 300u;
    RequireSucceeded(gpu.Create(), "overscan WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "overscan graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "overscan view attaches");
    ControlHost& host   = view.Controls();
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    host.SetTheme(theme);
    auto root    = std::make_unique<Panel>();
    auto* scroll = root->AddChild<ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 100.0f));
    scroll->SetInternalScrollbarEnabled(false);
    auto* strip = scroll->AddChild<RegionStrip>();
    strip->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 230.0f));
    scroll->SetContentHeight(230.0f);
    scroll->SetScrollOffset(65.0f);
    strip->firstTop  = 5.0f;
    strip->boxHeight = 20.0f;
    strip->strings   = Strings(L"Item ", 0u, kStripRows);
    host.SetRoot(std::move(root));
    const RegionSwitches switches(false, true);
    std::vector<RegionStep> steps;
    for (size_t step = 0u; step <= kSteps; ++step)
    {
        if (step == 0u)
            view.MarkDirty();
        else
        {
            strip->strings = Strings(L"Item ", step, kStripRows);
            strip->Repaint();
        }
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(gpu.width, gpu.height, 96.0f), "overscan preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "overscan composition");
        if (step == 0u)
        {
            // The root's discovery tick, and the frame it asks for, before the steps.
            static_cast<void>(view.AdvanceAnimation(10'000u));
            RequireSucceeded(view.Prepare(gpu.width, gpu.height, 96.0f), "overscan preparation");
            gpu.Bind();
            RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "overscan composition");
        }
        steps.push_back(StepOf(work, host.DebugGetTextLayoutCacheEntries()));
    }
    view.Detach();
    uint64_t releases = 0u, wholeFrames = 0u;
    size_t most = 0u;
    for (size_t step = 1u; step < steps.size(); ++step)
    {
        releases += steps[step].releases;
        wholeFrames += steps[step].wholeFrames;
        if (step >= kSettled)
            most = (std::max)(most, steps[step].entries);
    }
    std::cerr << std::format("    [W9.5] a strip drawing rows in overscans outside its viewport, {} region steps: entries after step {} {}, after step {} {}, "
                             "most from step {} {}; region releases {}\n",
                             kSteps,
                             kSettled,
                             steps[kSettled].entries,
                             kSteps,
                             steps[kSteps].entries,
                             kSettled,
                             most,
                             releases);
    Require(wholeFrames == 0u, "every step is a region paint");
    // Eleven rows drawn, and the one no longer drawn since the last step (absent once): the rows that left the top overscan
    // are released at their second region paint without them, however many steps run.
    static_cast<void>(CheckDxUiTestResult(most <= kStripRows + 1u && steps[kSteps].entries == steps[kSettled].entries,
                                          "the entries of rows drawn outside the viewport stay bounded and do not grow with the steps"));
    static_cast<void>(CheckDxUiTestResult(releases + steps[kSteps].entries >= kSteps + kStripRows - 1u, "every row that left the overscan is released"));
}
