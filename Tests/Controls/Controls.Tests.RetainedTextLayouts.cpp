#include "Controls.Tests.RetainedTextLayouts.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Support/FramePacing.Tests.Hooks.h"
#include "Support/RetainedCaches.Tests.Hooks.h"
#include "Support/WorkCounters.h"

#include "GraphicsFixture.h"
#include "Support.Tests.PresentedWindowCapture.h"

#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <iostream>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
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
    uint64_t runs      = 0u; // strings the retained frames drew from captured glyph runs (W6.5)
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
        totals.runs += retained.text.textGlyphRunDraws;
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
            const Detail::WorkCounterScope scope;
            Require(host.DebugCaptureBitmap(bitmap), "the equivalence window renders and captures a frame");
            totals.runs += scope.Delta().text.textGlyphRunDraws;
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
        std::cerr << std::format("    [W2.1] embedded {} DPI: {} cases in {} frames identical to DrawText ({} layouts created, {} retained draws, {} of them "
                                 "from glyph runs, {} bypassed, {} frames after a format trim)\n",
                                 dpi,
                                 totals.cases,
                                 totals.frames,
                                 totals.created,
                                 totals.hits,
                                 totals.runs,
                                 totals.bypass,
                                 totals.formatTrims);
        Require(totals.created > 0u && totals.hits > 0u && totals.bypass > 0u && totals.formatTrims < totals.frames &&
                    (totals.runs > 0u || ! Detail::TextGlyphRunsEnabled()),
                "the matrix exercises created, retained (from layouts and from glyph runs) and bypassed strings");
    }
    MatrixTotals window;
    RunMatrixOnWindow(cases, window);
    std::cerr << std::format(
        "    [W2.1] native window: {} cases in {} frames identical to DrawText ({} draws from glyph runs)\n", window.cases, window.frames, window.runs);
    Require(window.runs > 0u || ! Detail::TextGlyphRunsEnabled(), "the native window draws retained strings from glyph runs too (ClearType)");
}

// ---- W6.5: retained strings held as glyph runs -------------------------------------------------------------------------
namespace
{
// How a glyph-run case is drawn: DrawCenteredText (kTextDrawOptions), the host text with D2D1_DRAW_TEXT_OPTIONS_CLIP alone or
// with no option (no clip), under a rotation or a horizontal mirror (transforms the runs do not reproduce), or in a format
// that trims with an ellipsis sign (an inline object).
enum class RunMode : uint8_t
{
    Centered,
    ClipOnly,
    NoClip,
    Rotated,
    Mirrored,
    TrimmingSign,
};

// What the table must hold a case's string as: its captured runs, its layout because the capture refused it, or its layout
// because the string was first drawn where the runs cannot reproduce the draw (no capture tried).
enum class RunHolding : uint8_t
{
    GlyphRuns,
    Refused,
    NotCaptured,
};

struct RunScript
{
    std::string_view name;
    std::wstring_view text;
    FlowDirection flow;
};

// Latin, right-to-left (Arabic and Hebrew with digits), CJK (through font fallback from Segoe UI), combining marks, and
// fallback fonts for Devanagari and Thai: the gate's scripts, as W9.4 drew them in Grid cells. Then the classes that must keep
// their layout: a colour emoji (a colour font), a hard line break (two lines).
constexpr std::array kRunScripts{
    RunScript{"latin", L"Record 0050000 report.dat", FlowDirection::LeftToRight},
    RunScript{"rtl", L"\x0645\x0631\x062D\x0628\x0627 \x05E9\x05DC\x05D5\x05DD 2026", FlowDirection::RightToLeft},
    RunScript{"cjk", L"\x65E5\x672C\x8A9E\x306E\x30C6\x30AD\x30B9\x30C8 \x4E2D\x6587 \xD55C\xAD6D\xC5B4", FlowDirection::LeftToRight},
    RunScript{"combining", L"e\x0301 a\x0308 o\x0302\x0323 n\x0303 Z\x030C\x0327", FlowDirection::LeftToRight},
    RunScript{"fallback", L"\x0939\x093F\x0928\x094D\x0926\x0940 \x0E20\x0E32\x0E29\x0E32\x0E44\x0E17\x0E22", FlowDirection::LeftToRight},
};
constexpr RunScript kEmojiScript{"emoji", L"Mood \U0001F600 \U0001F44D\U0001F3FD", FlowDirection::LeftToRight};
constexpr RunScript kTwoLineScript{"two-lines", L"First line\nSecond line", FlowDirection::LeftToRight};

struct RunCase
{
    RunScript script;
    RunMode mode                    = RunMode::Centered;
    DWRITE_TEXT_ALIGNMENT alignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    D2D1_RECT_F box                 = {}; // relative to the cell origin; every case's width differs, so every case is its own key
    RunHolding holding              = RunHolding::GlyphRuns;
};

std::vector<RunCase> BuildRunCases()
{
    std::vector<RunCase> cases;
    float unique   = 0.0f;
    const auto add = [&](const RunScript& script, RunMode mode, DWRITE_TEXT_ALIGNMENT alignment, float boxWidth, RunHolding holding)
    {
        // Fractional origins, each width its own.
        const float left  = 3.0f + 0.37f * unique - std::floor(0.37f * unique);
        const float top   = 6.0f + 0.61f * unique - std::floor(0.61f * unique);
        const float width = boxWidth + 0.125f * unique;
        unique += 1.0f;
        cases.push_back(RunCase{script, mode, alignment, D2D1::RectF(left, top, left + width, top + 22.0f), holding});
    };
    // A box the text fits (as far as a 104 DIP box can) and one it overflows.
    for (const RunScript& script : kRunScripts)
        for (const RunMode mode : {RunMode::Centered, RunMode::ClipOnly, RunMode::NoClip})
            for (const DWRITE_TEXT_ALIGNMENT alignment : kAlignments)
                for (const float boxWidth : {98.0f, 46.0f})
                    add(script, mode, alignment, boxWidth, RunHolding::GlyphRuns);
    for (const RunScript& script : kRunScripts)
    {
        add(script, RunMode::Rotated, DWRITE_TEXT_ALIGNMENT_CENTER, 98.0f, RunHolding::NotCaptured);
        add(script, RunMode::Mirrored, DWRITE_TEXT_ALIGNMENT_LEADING, 98.0f, RunHolding::NotCaptured);
        // Trimmed in a 26 DIP box: the ellipsis sign is an inline object.
        add(script, RunMode::TrimmingSign, DWRITE_TEXT_ALIGNMENT_LEADING, 26.0f, RunHolding::Refused);
    }
    // A trimming format whose text fits draws no sign: captured.
    add(RunScript{"latin", L"Ok", FlowDirection::LeftToRight}, RunMode::TrimmingSign, DWRITE_TEXT_ALIGNMENT_LEADING, 98.0f, RunHolding::GlyphRuns);
    for (const DWRITE_TEXT_ALIGNMENT alignment : kAlignments)
    {
        add(kEmojiScript, RunMode::Centered, alignment, 98.0f, RunHolding::Refused);
        add(kTwoLineScript, RunMode::Centered, alignment, 98.0f, RunHolding::Refused);
    }
    return cases;
}

// Paints one glyph-run case per cell, as RetainedTextLayouts' TextCaseSheet does. `rotateFirst` draws case 0 rotated, under the
// same key it was first drawn with (an entry held as runs that meets a draw the runs cannot make).
class RunCaseSheet final : public Control
{
public:
    RunCaseSheet()                               = default;
    RunCaseSheet(const RunCaseSheet&)            = delete;
    RunCaseSheet& operator=(const RunCaseSheet&) = delete;
    RunCaseSheet(RunCaseSheet&&)                 = delete;
    RunCaseSheet& operator=(RunCaseSheet&&)      = delete;
    ~RunCaseSheet() override                     = default;

    std::span<const RunCase> cases;
    wil::com_ptr<IDWriteTextFormat> trimmingFormat;
    bool rotateFirst = false;

    void Paint(ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const D2D1_COLOR_F ink = host.GetTheme().text;
        auto* const brush      = host.GetSolidBrush(ink);
        for (size_t index = 0u; index < cases.size() && index < kCellsPerFrame; ++index)
        {
            const RunCase& value       = cases[index];
            const float left           = static_cast<float>(index % kColumns) * kCellWidthDip;
            const float top            = static_cast<float>(index / kColumns) * kCellHeightDip;
            const D2D1_RECT_F cell     = D2D1::RectF(left, top, left + kCellWidthDip, top + kCellHeightDip);
            const D2D1_RECT_F rect     = D2D1::RectF(left + value.box.left, top + value.box.top, left + value.box.right, top + value.box.bottom);
            const D2D1_POINT_2F centre = D2D1::Point2F(left + kCellWidthDip * 0.5f, top + kCellHeightDip * 0.5f);
            auto* const format =
                host.GetTextFormat(FontRole::Body, value.alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(value.script.flow));
            dc->PushAxisAlignedClip(cell, D2D1_ANTIALIAS_MODE_ALIASED);
            D2D1_MATRIX_3X2_F previous{};
            dc->GetTransform(&previous);
            if (value.mode == RunMode::Rotated || (index == 0u && rotateFirst))
                dc->SetTransform(D2D1::Matrix3x2F::Rotation(30.0f, centre) * previous);
            else if (value.mode == RunMode::Mirrored)
                dc->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, centre) * previous);
            if (format && brush)
                switch (value.mode)
                {
                    case RunMode::Centered:
                    case RunMode::Rotated:
                    case RunMode::Mirrored: DrawHostText(host, dc, value.script.text, format, rect, brush, kTextDrawOptions); break;
                    case RunMode::ClipOnly: DrawHostText(host, dc, value.script.text, format, rect, brush, D2D1_DRAW_TEXT_OPTIONS_CLIP); break;
                    case RunMode::NoClip: DrawHostText(host, dc, value.script.text, format, rect, brush, D2D1_DRAW_TEXT_OPTIONS_NONE); break;
                    case RunMode::TrimmingSign:
                        if (trimmingFormat)
                            DrawHostText(host, dc, value.script.text, trimmingFormat.get(), rect, brush, kTextDrawOptions);
                        break;
                }
            dc->SetTransform(previous);
            dc->PopAxisAlignedClip();
        }
    }
};

// Differing pixels inside case `index`'s cell.
size_t CaseDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, UINT width, float scale, size_t index)
{
    const auto x0 = static_cast<size_t>(std::floor(static_cast<float>(index % kColumns) * kCellWidthDip * scale));
    const auto y0 = static_cast<size_t>(std::floor(static_cast<float>(index / kColumns) * kCellHeightDip * scale));
    const auto x1 = (std::min)(static_cast<size_t>(std::ceil(static_cast<float>(index % kColumns + 1u) * kCellWidthDip * scale)), static_cast<size_t>(width));
    const auto y1 = static_cast<size_t>(std::ceil(static_cast<float>(index / kColumns + 1u) * kCellHeightDip * scale));
    size_t count  = 0u;
    for (size_t y = y0; y < y1; ++y)
        for (size_t x = x0; x < x1; ++x)
        {
            const size_t offset = (y * width + x) * 4u;
            if (offset + 4u <= a.size() && offset + 4u <= b.size() && std::memcmp(a.data() + offset, b.data() + offset, 4u) != 0)
                ++count;
        }
    return count;
}
} // namespace

void TestRetainedTextGlyphRunsDrawWhatDrawTextLayoutDraws()
{
    const std::vector<RunCase> cases = BuildRunCases();
    Require(cases.size() <= kCellsPerFrame, "every glyph-run case fits one frame");
    size_t runCases = 0u, refusedCases = 0u, uncapturedCases = 0u;
    for (const RunCase& value : cases)
    {
        runCases += value.holding == RunHolding::GlyphRuns ? 1u : 0u;
        refusedCases += value.holding == RunHolding::Refused ? 1u : 0u;
        uncapturedCases += value.holding == RunHolding::NotCaptured ? 1u : 0u;
    }
    const bool switchBefore = Detail::TextGlyphRunsEnabled();
    const auto restore      = wil::scope_exit([switchBefore] { Detail::SetTextGlyphRunsEnabledForTest(switchBefore); });
    for (const float dpi : {96.0f, 144.0f, 192.0f})
    {
        const float scale = dpi / 96.0f;
        const auto width  = static_cast<UINT>(std::ceil(kCellWidthDip * static_cast<float>(kColumns) * scale));
        const auto height = static_cast<UINT>(std::ceil(kCellHeightDip * static_cast<float>(kRows) * scale));
        GraphicsFixture gpu;
        gpu.width  = width;
        gpu.height = height;
        RequireSucceeded(gpu.Create(), "glyph-run WARP device");
        std::shared_ptr<GraphicsDevice> graphics;
        RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "glyph-run graphics device");
        EmbeddedHost view;
        RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "glyph-run view attaches");
        auto theme          = MakeDefaultThemePalette(true);
        theme.reducedMotion = true;
        view.Controls().SetTheme(theme);
        auto sheetOwner     = std::make_unique<RunCaseSheet>();
        RunCaseSheet& sheet = *sheetOwner;
        sheet.cases         = cases;
        view.Controls().SetRoot(std::move(sheetOwner));
        ControlHost& host = view.Controls();
        // The trimming format: the Body format's font with character trimming and an ellipsis sign, as a typography override
        // that trims would give.
        {
            IDWriteFactory* const factory = host.GetWriteFactory();
            IDWriteTextFormat* const body = host.GetTextFormat(FontRole::Body);
            Require(factory && body, "the host has a DirectWrite factory and a Body format");
            std::array<wchar_t, 128> family{};
            Require(SUCCEEDED(body->GetFontFamilyName(family.data(), static_cast<UINT32>(family.size()))), "the Body family name");
            RequireSucceeded(factory->CreateTextFormat(family.data(),
                                                       nullptr,
                                                       body->GetFontWeight(),
                                                       body->GetFontStyle(),
                                                       body->GetFontStretch(),
                                                       body->GetFontSize(),
                                                       L"en-us",
                                                       sheet.trimmingFormat.put()),
                             "trimming format");
            RequireSucceeded(sheet.trimmingFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP), "trimming format wrapping");
            RequireSucceeded(sheet.trimmingFormat->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER), "trimming format paragraph");
            wil::com_ptr<IDWriteInlineObject> sign;
            RequireSucceeded(factory->CreateEllipsisTrimmingSign(sheet.trimmingFormat.get(), sign.put()), "ellipsis sign");
            const DWRITE_TRIMMING trimming{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0u, 0u};
            RequireSucceeded(sheet.trimmingFormat->SetTrimming(&trimming, sign.get()), "trimming format trimming");
        }
        const auto frame = [&](Detail::WorkCounters& work)
        {
            view.MarkDirty();
            const Detail::WorkCounterScope scope;
            RequireSucceeded(view.Prepare(width, height, dpi), "glyph-run preparation");
            work = scope.Delta();
            gpu.Bind();
            RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "glyph-run composition");
            std::vector<uint8_t> pixels;
            RequireSucceeded(gpu.Read(pixels), "glyph-run readback");
            return pixels;
        };
        // A frame through DrawText empties the table: the next frame through it creates every entry again.
        const auto oracle = [&]()
        {
            Detail::WorkCounters work{};
            host.DebugSetTextLayoutCacheEnabledForTest(false);
            std::vector<uint8_t> pixels = frame(work);
            host.DebugSetTextLayoutCacheEnabledForTest(true);
            Require(host.DebugGetTextLayoutCacheEntries() == 0u, "a frame through DrawText leaves the table empty");
            return pixels;
        };
        const auto requireEqual = [&](const std::vector<uint8_t>& reference, const std::vector<uint8_t>& candidate, std::string_view what)
        {
            std::map<std::string_view, size_t> perScript;
            size_t total = 0u;
            for (size_t index = 0u; index < cases.size(); ++index)
            {
                const size_t differing = CaseDifference(reference, candidate, width, scale, index);
                perScript[cases[index].script.name] += differing;
                total += differing;
                if (differing != 0u)
                    std::cerr << std::format("    [W6.5] {} DPI, {}: case {} ({}, mode {}, alignment {}) differs in {} pixels\n",
                                             dpi,
                                             what,
                                             index,
                                             cases[index].script.name,
                                             static_cast<int>(cases[index].mode),
                                             static_cast<int>(cases[index].alignment),
                                             differing);
            }
            std::string line;
            for (const auto& [name, differing] : perScript)
                line += std::format(" {} {}", name, differing);
            std::cerr << std::format("    [W6.5] {} DPI, {}: differing pixels per script against DrawTextLayout:{}\n", dpi, what, line);
            Require(total == 0u && reference == candidate, "glyph runs draw exactly what DrawTextLayout draws");
        };

        // The reference: every string through DrawText, then the table with every string held as its layout (as before W6.5).
        const std::vector<uint8_t> drawText = oracle();
        Detail::SetTextGlyphRunsEnabledForTest(false);
        Detail::WorkCounters work{};
        const std::vector<uint8_t> layouts = frame(work);
        Require(work.text.textGlyphRunCaptures == 0u && work.text.textGlyphRunDraws == 0u && TextLayoutCacheAccess::GlyphRunEntries(host) == 0u,
                "with the switch off every retained string keeps its layout");
        Require(layouts == drawText, "the table's layouts draw what DrawText draws");
        Detail::SetTextGlyphRunsEnabledForTest(true);
        static_cast<void>(oracle());

        // The tier: the frame that creates every entry and captures it, then the frame that draws every entry retained.
        const std::vector<uint8_t> created = frame(work);
        Require(work.text.textLayoutCacheMisses == cases.size() && work.text.textGlyphRunCaptures == cases.size() - uncapturedCases &&
                    work.text.textGlyphRunRefusals == refusedCases && work.text.textGlyphRunDraws == runCases,
                "every string first drawn where runs reproduce the draw is captured; the refused ones keep their layout");
        Require(TextLayoutCacheAccess::GlyphRunEntries(host) == runCases && host.DebugGetTextLayoutCacheEntries() == cases.size(),
                "the table holds the qualifying strings as runs and the others as layouts");
        Require(host.DebugCountGlyphRunEligibleTextLayouts() == uncapturedCases, "no qualifying string keeps its layout but those never captured");
        requireEqual(drawText, created, "created");
        const std::vector<uint8_t> retained = frame(work);
        Require(work.text.textLayoutCacheHits == cases.size() && work.resources.textLayout.created == 0u && work.text.textGlyphRunDraws == runCases &&
                    work.text.textGlyphRunRebuilds == 0u && work.text.textGlyphRunCaptures == 0u,
                "a retained frame draws the runs and lays nothing out");
        requireEqual(drawText, retained, "retained");

        // An entry held as runs drawn under a rotation gets its layout back once, rebuilt, and keeps it.
        sheet.rotateFirst                 = true;
        const std::vector<uint8_t> turned = oracle();
        static_cast<void>(frame(work)); // creates the entries again, case 0 under rotation: not captured
        sheet.rotateFirst = false;
        static_cast<void>(oracle());
        static_cast<void>(frame(work)); // case 0 captured unrotated
        Require(work.text.textGlyphRunDraws == runCases, "case 0 is held as runs");
        sheet.rotateFirst                      = true;
        const std::vector<uint8_t> rebuiltOnce = frame(work);
        Require(work.text.textGlyphRunRebuilds == 1u && work.resources.textLayout.created == 1u && work.text.textGlyphRunDraws == runCases - 1u,
                "a draw the runs cannot make rebuilds the entry's layout once");
        requireEqual(turned, rebuiltOnce, "rebuilt for a rotation");
        static_cast<void>(frame(work));
        Require(work.text.textGlyphRunRebuilds == 0u && work.resources.textLayout.created == 0u, "the rebuilt layout is kept");
        sheet.rotateFirst = false;
        view.Detach();
        std::cerr << std::format("    [W6.5] embedded {} DPI: {} cases identical to DrawTextLayout; {} held as glyph runs, {} refused (colour font, "
                                 "two lines, trimming sign), {} not captured (rotated, mirrored)\n",
                                 dpi,
                                 cases.size(),
                                 runCases,
                                 refusedCases,
                                 uncapturedCases);
    }
}

// ---- W6.5: one entry held as runs, drawn again under another draw state ----------------------------------------------------
namespace
{
// A draw state of the state sheet: a transform in each cell's own coordinates (about the cell's origin), a scroll (the box moved
// down by `scrollY` DIPs and the transform moving it back up, as a scrolled list draws), the brush's colour and opacity, and the
// draw options.
struct InkState
{
    std::string_view name;
    D2D1_MATRIX_3X2_F cellTransform = D2D1::Matrix3x2F::Identity();
    float scrollY                   = 0.0f;
    D2D1_COLOR_F colour             = D2D1::ColorF(0.05f, 0.07f, 0.11f, 1.0f);
    float opacity                   = 1.0f;
    D2D1_DRAW_TEXT_OPTIONS options  = kTextDrawOptions;
};

constexpr float kStateCellWidthDip  = 260.0f;
constexpr float kStateCellHeightDip = 72.0f;
constexpr size_t kStateColumns      = 2u;
constexpr size_t kStateRows         = 5u;
// The largest view (192 DPI): every DPI draws into the same pixels, so one host keeps its table across a DPI change.
constexpr UINT kStateWidthPx  = static_cast<UINT>(kStateCellWidthDip * kStateColumns * 2.0f);
constexpr UINT kStateHeightPx = static_cast<UINT>(kStateCellHeightDip * kStateRows * 2.0f);

// Each script of the gate twice: in a box it fits and in one it overflows, each its own key (every width differs).
struct StateCase
{
    RunScript script;
    DWRITE_TEXT_ALIGNMENT alignment;
    D2D1_RECT_F box; // relative to the cell origin
};

std::vector<StateCase> BuildStateCases()
{
    std::vector<StateCase> cases;
    float unique = 0.0f;
    for (const RunScript& script : kRunScripts)
        for (const float boxWidth : {110.0f, 46.0f})
        {
            const float left     = 7.0f + 0.37f * unique - std::floor(0.37f * unique);
            const float top      = 9.0f + 0.61f * unique - std::floor(0.61f * unique);
            const float width    = boxWidth + 0.125f * unique;
            const auto alignment = kAlignments[static_cast<size_t>(unique) % kAlignments.size()];
            unique += 1.0f;
            cases.push_back(StateCase{script, alignment, D2D1::RectF(left, top, left + width, top + 22.0f)});
        }
    return cases;
}

class StateSheet final : public Control
{
public:
    StateSheet()                             = default;
    StateSheet(const StateSheet&)            = delete;
    StateSheet& operator=(const StateSheet&) = delete;
    StateSheet(StateSheet&&)                 = delete;
    StateSheet& operator=(StateSheet&&)      = delete;
    ~StateSheet() override                   = default;

    std::span<const StateCase> cases;
    InkState state;

    void Paint(ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        wil::com_ptr<ID2D1SolidColorBrush> brush;
        if (FAILED(dc->CreateSolidColorBrush(state.colour, D2D1::BrushProperties(state.opacity), brush.put())))
            return;
        for (size_t index = 0u; index < cases.size() && index < kStateColumns * kStateRows; ++index)
        {
            const StateCase& value = cases[index];
            const float left       = static_cast<float>(index % kStateColumns) * kStateCellWidthDip;
            const float top        = static_cast<float>(index / kStateColumns) * kStateCellHeightDip;
            const D2D1_RECT_F cell = D2D1::RectF(left, top, left + kStateCellWidthDip, top + kStateCellHeightDip);
            // By origin and size: the box keeps its size (the entry's key) however far it is scrolled.
            const D2D1_POINT_2F origin = D2D1::Point2F(left + value.box.left, top + state.scrollY + value.box.top);
            const D2D1_SIZE_F size     = D2D1::SizeF(value.box.right - value.box.left, value.box.bottom - value.box.top);
            auto* const format =
                host.GetTextFormat(FontRole::Body, value.alignment, DWRITE_PARAGRAPH_ALIGNMENT_CENTER, false, ResolveReadingDirection(value.script.flow));
            dc->PushAxisAlignedClip(cell, D2D1_ANTIALIAS_MODE_ALIASED);
            D2D1_MATRIX_3X2_F previous{};
            dc->GetTransform(&previous);
            dc->SetTransform(D2D1::Matrix3x2F::Translation(0.0f, -state.scrollY) * D2D1::Matrix3x2F::Translation(-left, -top) * state.cellTransform *
                             D2D1::Matrix3x2F::Translation(left, top) * previous);
            if (format)
                DrawHostText(host, dc, value.script.text, format, origin, size, brush.get(), state.options);
            dc->SetTransform(previous);
            dc->PopAxisAlignedClip();
        }
    }
};

// One embedded host on WARP whose view keeps its pixels at every DPI, with the state sheet as its root.
struct StateScene
{
    GraphicsFixture gpu;
    EmbeddedHost view;
    StateSheet* sheet = nullptr;
    std::vector<StateCase> cases;

    StateScene()
    {
        cases      = BuildStateCases();
        gpu.width  = kStateWidthPx;
        gpu.height = kStateHeightPx;
        RequireSucceeded(gpu.Create(), "state sheet WARP device");
        std::shared_ptr<GraphicsDevice> graphics;
        RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "state sheet graphics device");
        RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "state sheet view attaches");
        auto theme          = MakeDefaultThemePalette(true);
        theme.reducedMotion = true;
        view.Controls().SetTheme(theme);
        auto owner   = std::make_unique<StateSheet>();
        sheet        = owner.get();
        sheet->cases = cases;
        view.Controls().SetRoot(std::move(owner));
    }
    StateScene(const StateScene&)            = delete;
    StateScene& operator=(const StateScene&) = delete;
    StateScene(StateScene&&)                 = delete;
    StateScene& operator=(StateScene&&)      = delete;
    ~StateScene()
    {
        view.Detach();
    }

    std::vector<uint8_t> Frame(const InkState& state, float dpi, Detail::WorkCounters& work)
    {
        sheet->state = state;
        view.MarkDirty();
        {
            const Detail::WorkCounterScope scope;
            RequireSucceeded(view.Prepare(kStateWidthPx, kStateHeightPx, dpi), "state sheet preparation");
            work = scope.Delta();
        }
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "state sheet composition");
        std::vector<uint8_t> pixels;
        RequireSucceeded(gpu.Read(pixels), "state sheet readback");
        return pixels;
    }
    // A frame through DrawText: it leaves the table empty.
    void Empty(float dpi)
    {
        Detail::WorkCounters work{};
        view.Controls().DebugSetTextLayoutCacheEnabledForTest(false);
        static_cast<void>(Frame(InkState{}, dpi, work));
        view.Controls().DebugSetTextLayoutCacheEnabledForTest(true);
        Require(view.Controls().DebugGetTextLayoutCacheEntries() == 0u, "a frame through DrawText leaves the table empty");
    }
    // What DrawTextLayout draws in `state`: every string laid out fresh and held as its layout.
    std::vector<uint8_t> Reference(const InkState& state, float dpi)
    {
        Empty(dpi);
        Detail::SetTextGlyphRunsEnabledForTest(false);
        Detail::WorkCounters work{};
        std::vector<uint8_t> pixels = Frame(state, dpi, work);
        Detail::SetTextGlyphRunsEnabledForTest(true);
        Require(work.text.textLayoutCacheMisses == cases.size() && work.text.textGlyphRunDraws == 0u && work.text.textGlyphRunCaptures == 0u,
                "the reference draws every string with its layout");
        Empty(dpi);
        return pixels;
    }
};

size_t DifferingPixels(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) noexcept
{
    size_t count = 0u;
    for (size_t offset = 0u; offset + 4u <= a.size() && offset + 4u <= b.size(); offset += 4u)
        if (std::memcmp(a.data() + offset, b.data() + offset, 4u) != 0)
            ++count;
    return count + (a.size() != b.size() ? 1u : 0u);
}

// How the frame of a step must have drawn its strings.
enum class StepPath : uint8_t
{
    Captured,  // every string missed, was laid out once, captured and drawn from runs
    Runs,      // every string hit and drew from its runs
    Rebuilt,   // every string hit, had its layout rebuilt once and drew it
    KeptLayout // every string hit and drew the layout rebuilt before
};

[[nodiscard]] const char* NameOf(StepPath path) noexcept
{
    switch (path)
    {
        case StepPath::Captured: return "captured";
        case StepPath::Runs: return "runs";
        case StepPath::Rebuilt: return "rebuilt";
        case StepPath::KeptLayout: return "kept layout";
    }
    return "?";
}

struct StateStep
{
    InkState state;
    float dpi;
    StepPath path;
};

struct StateTotals
{
    size_t comparisons = 0u;
    size_t differing   = 0u;
};

// Draws `steps` in order on one host, starting from an empty table, and compares each frame with DrawTextLayout's drawing of the
// same state at the same DPI; the counters prove which path drew.
void RunStateSequence(StateScene& scene, std::string_view sequence, std::span<const StateStep> steps, StateTotals& totals)
{
    std::vector<std::vector<uint8_t>> references;
    for (const StateStep& step : steps)
        references.push_back(scene.Reference(step.state, step.dpi));
    scene.Empty(steps.front().dpi);
    const size_t count = scene.cases.size();
    for (size_t index = 0u; index < steps.size(); ++index)
    {
        const StateStep& step = steps[index];
        Detail::WorkCounters work{};
        const std::vector<uint8_t> pixels = scene.Frame(step.state, step.dpi, work);
        const auto& text                  = work.text;
        const uint64_t created            = work.resources.textLayout.created;
        bool pathHeld                     = false;
        switch (step.path)
        {
            case StepPath::Captured:
                pathHeld = text.textLayoutCacheMisses == count && text.textGlyphRunCaptures == count && text.textGlyphRunRefusals == 0u &&
                           text.textGlyphRunDraws == count && text.textGlyphRunRebuilds == 0u && created == count;
                break;
            case StepPath::Runs:
                pathHeld = text.textLayoutCacheHits == count && text.textGlyphRunDraws == count && text.textGlyphRunCaptures == 0u &&
                           text.textGlyphRunRebuilds == 0u && created == 0u;
                break;
            case StepPath::Rebuilt:
                pathHeld = text.textLayoutCacheHits == count && text.textGlyphRunDraws == 0u && text.textGlyphRunCaptures == 0u &&
                           text.textGlyphRunRebuilds == count && created == count;
                break;
            case StepPath::KeptLayout:
                pathHeld = text.textLayoutCacheHits == count && text.textGlyphRunDraws == 0u && text.textGlyphRunCaptures == 0u &&
                           text.textGlyphRunRebuilds == 0u && created == 0u;
                break;
        }
        const size_t differing = DifferingPixels(references[index], pixels);
        std::cerr << std::format("    [W6.5] {}: step {} ({}, {} DPI, {}): {} differing pixels against DrawTextLayout; hits {}, misses {}, captures {}, "
                                 "run draws {}, rebuilds {}, layouts created {}\n",
                                 sequence,
                                 index,
                                 step.state.name,
                                 step.dpi,
                                 NameOf(step.path),
                                 differing,
                                 text.textLayoutCacheHits,
                                 text.textLayoutCacheMisses,
                                 text.textGlyphRunCaptures,
                                 text.textGlyphRunDraws,
                                 text.textGlyphRunRebuilds,
                                 created);
        Require(pathHeld, "each step draws its strings through the path it names");
        ++totals.comparisons;
        totals.differing += differing;
    }
}

const InkState kIdentityState{"identity"};
} // namespace

void TestRetainedTextGlyphRunsKeepDrawingAcrossDrawStates()
{
    const bool switchBefore = Detail::TextGlyphRunsEnabled();
    const auto restore      = wil::scope_exit([switchBefore] { Detail::SetTextGlyphRunsEnabledForTest(switchBefore); });
    Detail::SetTextGlyphRunsEnabledForTest(true);
    StateScene scene;
    const InkState scale125{"scale 1.25", D2D1::Matrix3x2F::Scale(1.25f, 1.25f)};
    const InkState scale2{"scale 2", D2D1::Matrix3x2F::Scale(2.0f, 2.0f)};
    const InkState fractional{"translation 0.37, 0.61 by the transform", D2D1::Matrix3x2F::Translation(0.37f, 0.61f)};
    const InkState fractionalScaled{"scale 1.25 and translation 0.3, 0.45", D2D1::Matrix3x2F::Scale(1.25f, 1.25f) * D2D1::Matrix3x2F::Translation(0.3f, 0.45f)};
    InkState otherColour{"another colour"};
    otherColour.colour = D2D1::ColorF(0.75f, 0.12f, 0.31f, 1.0f);
    InkState otherOpacity{"opacity 0.45"};
    otherOpacity.opacity = 0.45f;
    InkState noSnap{"NO_SNAP"};
    noSnap.options = static_cast<D2D1_DRAW_TEXT_OPTIONS>(kTextDrawOptions | D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
    const InkState mirrored{"mirrored", D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(kStateCellWidthDip * 0.5f, 0.0f))};

    StateTotals totals;
    for (const float dpi : {96.0f, 144.0f, 192.0f})
    {
        // a. Captured at the identity, drawn under scales and a fractional translation the transform carries; and the reverse.
        const std::array identityThenScaled{StateStep{kIdentityState, dpi, StepPath::Captured},
                                            StateStep{scale125, dpi, StepPath::Runs},
                                            StateStep{scale2, dpi, StepPath::Runs},
                                            StateStep{fractional, dpi, StepPath::Runs},
                                            StateStep{fractionalScaled, dpi, StepPath::Runs},
                                            StateStep{kIdentityState, dpi, StepPath::Runs}};
        RunStateSequence(scene, std::format("a. identity, then scaled and translated ({} DPI)", dpi), identityThenScaled, totals);
        const std::array scaledThenIdentity{StateStep{scale125, dpi, StepPath::Captured}, StateStep{kIdentityState, dpi, StepPath::Runs}};
        RunStateSequence(scene, std::format("a. scale 1.25, then identity ({} DPI)", dpi), scaledThenIdentity, totals);
        const std::array scale2ThenFractional{StateStep{scale2, dpi, StepPath::Captured}, StateStep{fractional, dpi, StepPath::Runs}};
        RunStateSequence(scene, std::format("a. scale 2, then translated ({} DPI)", dpi), scale2ThenFractional, totals);
        // c. Another brush colour, another opacity.
        const std::array brushes{
            StateStep{kIdentityState, dpi, StepPath::Captured}, StateStep{otherColour, dpi, StepPath::Runs}, StateStep{otherOpacity, dpi, StepPath::Runs}};
        RunStateSequence(scene, std::format("c. other brushes ({} DPI)", dpi), brushes, totals);
        // d. NO_SNAP rebuilds the layout once, which the entry keeps when snapping comes back.
        const std::array snapping{StateStep{kIdentityState, dpi, StepPath::Captured},
                                  StateStep{noSnap, dpi, StepPath::Rebuilt},
                                  StateStep{kIdentityState, dpi, StepPath::KeptLayout},
                                  StateStep{noSnap, dpi, StepPath::KeptLayout}};
        RunStateSequence(scene, std::format("d. NO_SNAP, then snapped ({} DPI)", dpi), snapping, totals);
        // e. A mirror rebuilds the layout once, which the entry keeps at the identity.
        const std::array mirror{StateStep{kIdentityState, dpi, StepPath::Captured},
                                StateStep{mirrored, dpi, StepPath::Rebuilt},
                                StateStep{kIdentityState, dpi, StepPath::KeptLayout}};
        RunStateSequence(scene, std::format("e. mirrored, then identity ({} DPI)", dpi), mirror, totals);
    }
    // b. Captured at 96 DPI, drawn at 144 and 192 DPI on the same host (the table is kept across the DPI change), and back.
    const std::array dpis{StateStep{kIdentityState, 96.0f, StepPath::Captured},
                          StateStep{kIdentityState, 144.0f, StepPath::Runs},
                          StateStep{kIdentityState, 192.0f, StepPath::Runs},
                          StateStep{scale125, 144.0f, StepPath::Runs},
                          StateStep{kIdentityState, 96.0f, StepPath::Runs}};
    RunStateSequence(scene, "b. 96 DPI, then 144 and 192 DPI", dpis, totals);
    std::cerr << std::format("    [W6.5] draw states: {} frames of {} strings compared with DrawTextLayout, {} differing pixels\n",
                             totals.comparisons,
                             scene.cases.size(),
                             totals.differing);
    Require(totals.differing == 0u, "an entry held as runs draws what DrawTextLayout draws under every later draw state");
}

void TestRetainedTextGlyphRunsDrawFarFromTheOrigin()
{
    const bool switchBefore = Detail::TextGlyphRunsEnabled();
    const auto restore      = wil::scope_exit([switchBefore] { Detail::SetTextGlyphRunsEnabledForTest(switchBefore); });
    Detail::SetTextGlyphRunsEnabledForTest(true);
    StateScene scene;
    // The baseline's float arithmetic matches DirectWrite's pixel but not always its last bits (SnapCellGlyphRunAxis): a
    // million DIPs out under a scale, one float step is a tenth of a pixel and glyphs can rasterize a subpixel apart. Those
    // frames are counted apart and reported; every other frame must be exact.
    StateTotals totals, millionScaled;
    for (const float dpi : {96.0f, 144.0f, 192.0f})
        for (const float offset : {10'000.0f, 100'000.0f, 1'000'000.0f})
            for (const bool scaled : {false, true})
            {
                StateTotals& sum = offset >= 1'000'000.0f && scaled ? millionScaled : totals;
                InkState distant{scaled ? "scrolled under scale 1.25" : "scrolled"};
                distant.scrollY = offset;
                if (scaled)
                    distant.cellTransform = D2D1::Matrix3x2F::Scale(1.25f, 1.25f);
                InkState home{scaled ? "scale 1.25" : "identity"};
                home.cellTransform = distant.cellTransform;
                // Created far from the origin, then retained there; and captured at the origin, then scrolled far.
                const std::array created{StateStep{distant, dpi, StepPath::Captured}, StateStep{distant, dpi, StepPath::Runs}};
                const std::array scrolled{StateStep{home, dpi, StepPath::Captured}, StateStep{distant, dpi, StepPath::Runs}};
                // The key holds the box's size, not its place: the boxes at the origin and far from it are the same entries.
                RunStateSequence(scene, std::format("far {} DIP, {} ({} DPI), created there", offset, distant.name, dpi), created, sum);
                RunStateSequence(scene, std::format("far {} DIP, {} ({} DPI), scrolled there", offset, distant.name, dpi), scrolled, sum);
            }
    std::cerr << std::format("    [W6.5] far from the origin: {} frames of {} strings compared with DrawTextLayout, {} differing pixels; a million DIPs out "
                             "under scale 1.25 (the known float limit, not required): {} frames, {} differing pixels\n",
                             totals.comparisons,
                             scene.cases.size(),
                             totals.differing,
                             millionScaled.comparisons,
                             millionScaled.differing);
    Require(totals.differing == 0u, "glyph runs drawn far from the origin draw what DrawTextLayout draws");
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
    MutableTreeModel model;
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "slide view attaches");
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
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
    TreeLabels,      // a Tree whose labels are longer than it is wide
    GridCells,       // a Grid whose cells are cut at its edge
    ViewportLabels,  // strings crossing a ScrollPanel's viewport edge
    GridColumn,      // a Grid of two columns whose first cuts its cells at the second
    ScrolledField,   // a TextField whose text is longer than it is wide, scrolled sideways to its end
    ComboField,      // a ComboBox whose selected item is longer than its field
    RichViewport,    // a RichTextEditor whose lines run past its viewport's right edge
    TabHeaders,      // a TabControl whose header strip cuts its last titles
    NestedViewports, // labels in a ScrollPanel inside a ScrollPanel, cut by both viewports
    Scaled,          // a Tree in an application panel that paints its children under a scale
    Translated,      // a Tree in an application panel that paints its children under a fractional translation
    AppClipping,     // an application control that clips its own long strings in its Paint
};

// An application panel that paints its children under a transform of its own (not a library class: undeclared).
class TransformedPanel final : public Panel
{
public:
    explicit TransformedPanel(const D2D1_MATRIX_3X2_F& transform) noexcept : _transform(transform)
    {
    }
    TransformedPanel(const TransformedPanel&)            = delete;
    TransformedPanel& operator=(const TransformedPanel&) = delete;
    TransformedPanel(TransformedPanel&&)                 = delete;
    TransformedPanel& operator=(TransformedPanel&&)      = delete;
    ~TransformedPanel() override                         = default;

    void Paint(ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        D2D1_MATRIX_3X2_F outer{};
        dc->GetTransform(&outer);
        dc->SetTransform(_transform * outer);
        Panel::Paint(host);
        dc->SetTransform(outer);
    }

private:
    D2D1_MATRIX_3X2_F _transform{};
};

// An application control that draws strings longer than its bounds and clips them to its bounds itself.
class ClippingStrings final : public Control
{
public:
    ClippingStrings()                                  = default;
    ClippingStrings(const ClippingStrings&)            = delete;
    ClippingStrings& operator=(const ClippingStrings&) = delete;
    ClippingStrings(ClippingStrings&&)                 = delete;
    ClippingStrings& operator=(ClippingStrings&&)      = delete;
    ~ClippingStrings() override                        = default;

    uint32_t marked = 0u;

    void Mark(uint32_t row) noexcept
    {
        marked = row;
        RequestInvalidate();
    }

    void Paint(ControlHost& host) const override
    {
        ID2D1DeviceContext* const dc = host.GetDeviceContext();
        if (! dc)
            return;
        const D2D1_RECT_F bounds = GetBounds();
        dc->PushAxisAlignedClip(bounds, D2D1_ANTIALIAS_MODE_ALIASED);
        for (uint32_t row = 0u; row < 5u; ++row)
        {
            const float top = bounds.top + 4.0f + 24.0f * static_cast<float>(row);
            // The marked row: a small change of colour behind its string, the strings themselves unchanged.
            if (row == marked)
                if (ID2D1SolidColorBrush* const mark = host.GetSolidBrush(host.GetTheme().accent))
                    dc->FillRectangle(D2D1::RectF(bounds.left, top, bounds.left + 4.0f, top + 20.0f), mark);
            DrawCenteredText(host,
                             std::format(L"Application row {} with a string much longer than its control", row),
                             D2D1::RectF(bounds.left + 2.0f, top, bounds.left + 400.0f, top + 20.0f),
                             FontRole::Body,
                             host.GetTheme().text,
                             DWRITE_TEXT_ALIGNMENT_LEADING);
        }
        dc->PopAxisAlignedClip();
    }
};

// A Grid model of two columns, the first narrower than its cells' text.
class TwoColumnGridModel final : public IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 5u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        GridColumnDesc column;
        column.id       = columnIndex == 0u ? L"name" : L"size";
        column.title    = columnIndex == 0u ? L"Name" : L"Size";
        column.widthDip = columnIndex == 0u ? 70.0f : 70.0f;
        return column;
    }
    void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
    {
        outCell.kind = GridCellKind::Text;
        outCell.text = columnIndex == 0u ? std::format(L"Row {} name much longer than its column", rowIndex) : std::format(L"{} KB", rowIndex);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 5u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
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
        case ClippedText::GridColumn: return "Grid cells cut by their column";
        case ClippedText::ScrolledField: return "a TextField scrolled sideways";
        case ClippedText::ComboField: return "a ComboBox field";
        case ClippedText::RichViewport: return "a RichTextEditor viewport";
        case ClippedText::TabHeaders: return "a TabControl header strip";
        case ClippedText::NestedViewports: return "nested ScrollPanel viewports";
        case ClippedText::Scaled: return "Tree labels under a scale";
        case ClippedText::Translated: return "Tree labels under a translation";
        case ClippedText::AppClipping: return "an application control clipping its strings";
    }
    return "?";
}

// The clipped text and its neighbour; `Change` is a region paint of the clipping control itself (a selection, a repaint),
// which draws its strings again.
struct ClippedScene
{
    MutableTreeModel treeModel;
    WideCellGridModel gridModel;
    TwoColumnGridModel twoColumnModel;
    Tree* tree         = nullptr;
    Grid* grid         = nullptr;
    RegionStrip* strip = nullptr;
    Flipper* flipper   = nullptr;
    TextField* field   = nullptr;
    ClippedText text   = ClippedText::TreeLabels;
    uint64_t selected  = 1u;
    // The scenes after ViewportLabels: the control whose cut text is on screen, what its change repaints (DIPs of the view) and
    // whether that change repaints a region (a control below an application panel repaints the whole view).
    Control* clipping        = nullptr;
    ClippingStrings* strings = nullptr;
    D2D1_RECT_F changeDip{};
    bool changeIsRegion = true;
    void BuildMore(Panel& root, ClippedText clipped)
    {
        const auto longTree = [this](Panel& parent, const D2D1_RECT_F& bounds)
        {
            std::vector<TreeItemData> items;
            for (uint64_t id = 1u; id <= 5u; ++id)
                items.push_back(TreeItemData{.id = id, .text = std::format(L"Row {} with a label much longer than the tree is wide", id)});
            treeModel.SetVisibleItems(std::move(items));
            tree = parent.AddChild<Tree>();
            tree->SetModel(&treeModel);
            tree->SetBounds(bounds);
            return tree;
        };
        changeDip = D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f);
        switch (clipped)
        {
            case ClippedText::GridColumn:
                grid = root.AddChild<Grid>();
                grid->SetModel(&twoColumnModel);
                grid->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f));
                clipping = grid;
                break;
            case ClippedText::ScrolledField:
            {
                // The field on the right, scrolled to its end: the start of its text is cut at its left edge, over the neighbour.
                std::wstring value = L"A field value much longer than the field is wide, scrolled sideways to its end";
                field              = root.AddChild<TextField>(value);
                field->SetBounds(D2D1::RectF(240.0f, 8.0f, 390.0f, 40.0f));
                field->SetSelectionRange(value.size(), value.size());
                // Its clear button shows only while it has focus, which the first change (disabling it) takes away for good:
                // that glyph really leaves the screen, and its release is right. The scene keeps to the cut text.
                field->SetClearButtonEnabled(false);
                clipping  = field;
                changeDip = field->GetBounds();
                break;
            }
            case ClippedText::ComboField:
            {
                auto* combo = root.AddChild<ComboBox>();
                combo->SetItems({ComboBox::Item{L"a", L"A selected item much longer than the combo box field"},
                                 ComboBox::Item{L"b", L"Another selected item much longer than the field"}});
                combo->SetSelectedIndex(0u);
                combo->SetBounds(D2D1::RectF(0.0f, 8.0f, 150.0f, 40.0f));
                clipping  = combo;
                changeDip = combo->GetBounds();
                break;
            }
            case ClippedText::RichViewport:
            {
                std::wstring value;
                for (int line = 0; line < 6; ++line)
                    value += std::format(L"Rich line {} is much longer than the editor is wide and runs past it\n", line);
                auto* rich = root.AddChild<RichTextEditor>(std::move(value));
                rich->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f));
                clipping = rich;
                break;
            }
            case ClippedText::TabHeaders:
            {
                auto* tabs = root.AddChild<TabControl>();
                for (int tab = 0; tab < 5; ++tab)
                    static_cast<void>(tabs->AddTab<Panel>(std::format(L"Tab title {}", tab)));
                tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f));
                clipping = tabs;
                break;
            }
            case ClippedText::NestedViewports:
            {
                // Labels 20 DIP high from 4 DIP every 20 DIP in an inner viewport of 100 DIP scrolled by 7 DIP, inside an outer
                // viewport of 90 DIP scrolled by 3 DIP: the outer one cuts the labels at its bottom, the inner one at its top.
                auto* outer = root.AddChild<ScrollPanel>();
                outer->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 90.0f));
                outer->SetInternalScrollbarEnabled(false);
                auto* inner = outer->AddChild<ScrollPanel>();
                inner->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 100.0f));
                inner->SetInternalScrollbarEnabled(false);
                strip = inner->AddChild<RegionStrip>();
                strip->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 200.0f));
                strip->boxHeight = 20.0f;
                strip->firstTop  = 4.0f;
                strip->strings   = Strings(L"Nested row ", 0u, 9u);
                inner->SetContentHeight(200.0f);
                inner->SetScrollOffset(7.0f);
                outer->SetContentHeight(100.0f);
                outer->SetScrollOffset(3.0f);
                clipping  = strip;
                changeDip = D2D1::RectF(0.0f, 0.0f, 150.0f, 90.0f);
                break;
            }
            case ClippedText::Scaled:
            case ClippedText::Translated:
            {
                const D2D1_MATRIX_3X2_F transform =
                    clipped == ClippedText::Scaled ? D2D1::Matrix3x2F::Scale(1.25f, 1.25f) : D2D1::Matrix3x2F::Translation(7.5f, 3.25f);
                auto* panel = root.AddChild<TransformedPanel>(transform);
                panel->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 180.0f));
                clipping       = longTree(*panel, D2D1::RectF(0.0f, 0.0f, 110.0f, 130.0f));
                changeIsRegion = false;
                break;
            }
            case ClippedText::AppClipping:
                strings = root.AddChild<ClippingStrings>();
                strings->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 130.0f));
                clipping       = strings;
                changeIsRegion = false;
                break;
            case ClippedText::TreeLabels:
            case ClippedText::GridCells:
            case ClippedText::ViewportLabels: break;
        }
    }
    void Build(ControlHost& host, ClippedText clipped, Neighbour neighbour, bool rightToLeft)
    {
        text      = clipped;
        auto root = std::make_unique<Panel>();
        if (clipped > ClippedText::ViewportLabels)
        {
            BuildMore(*root, clipped);
            // The neighbour where the cut text reaches: beside the clipping control, on the left of the scrolled field, below the
            // rich editor (its lines wrap: the last one it shows is cut at its bottom).
            flipper = root->AddChild<Flipper>();
            flipper->SetBounds(clipped == ClippedText::ScrolledField  ? D2D1::RectF(0.0f, 0.0f, 220.0f, 180.0f)
                               : clipped == ClippedText::RichViewport ? D2D1::RectF(0.0f, 172.0f, 150.0f, 200.0f)
                                                                      : D2D1::RectF(170.0f, 0.0f, 390.0f, 180.0f));
            host.SetRoot(std::move(root));
            return;
        }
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
            case ClippedText::GridColumn:
            case ClippedText::ScrolledField:
            case ClippedText::ComboField:
            case ClippedText::RichViewport:
            case ClippedText::TabHeaders:
            case ClippedText::NestedViewports:
            case ClippedText::Scaled:
            case ClippedText::Translated:
            case ClippedText::AppClipping: break; // BuildMore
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
            case ClippedText::GridColumn:
            {
                selected               = 1u + selected % 5u;
                const uint64_t rows[1] = {selected - 1u};
                grid->SetSelectedRowIds(rows);
                break;
            }
            case ClippedText::NestedViewports: strip->Repaint(); break;
            case ClippedText::Scaled:
            case ClippedText::Translated:
                selected = 1u + selected % 5u;
                tree->SetSelectedItemId(selected);
                break;
            case ClippedText::AppClipping: strings->Mark(static_cast<uint32_t>(selected++ % 5u)); break;
            case ClippedText::ScrolledField:
            case ClippedText::ComboField:
            case ClippedText::RichViewport:
            case ClippedText::TabHeaders: clipping->SetEnabled(! clipping->IsEnabled()); break; // a small change of the control: its colours
        }
    }
};

struct ClippedTotals
{
    uint64_t releases = 0u, remisses = 0u, misses = 0u, hits = 0u, created = 0u, regionFrames = 0u, wholeFrames = 0u;
    bool changeIsRegion = true; // the clipping control's change repaints a region (not below an application panel)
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
    totals.changeIsRegion = scene.changeIsRegion;
    const auto frame      = [&](bool count)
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
        // One scene per other control that clips text, and text cut under a transform or by an application control: 100 cycles.
        {ClippedText::GridColumn, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::ScrolledField, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::ComboField, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::RichViewport, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::TabHeaders, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::NestedViewports, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::NestedViewports, Neighbour::Flipper, 144.0f, false, 100u, false},
        {ClippedText::Scaled, Neighbour::Flipper, 96.0f, false, 100u, true},
        {ClippedText::Translated, Neighbour::Flipper, 120.0f, false, 100u, true},
        {ClippedText::AppClipping, Neighbour::Flipper, 96.0f, false, 100u, true},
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
        // A change below an application panel repaints the whole view; the neighbour's flips are region paints in every scene.
        Require((released.wholeFrames == 0u || ! released.changeIsRegion) && released.regionFrames >= 2u * test.cycles, "the cycles paint regions only");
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
            // The scene is 400 by 200 DIPs: the window's client holds all of it at the monitor's DPI.
            const float scale = static_cast<float>(host.GetDpi()) / 96.0f;
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(window.Hwnd(), SIZE{std::lround(400.0f * scale), std::lround(200.0f * scale)}),
                    "the clipped window shows off-screen without activation");
            PumpFor(200u);
            const RegionSwitches switches(true, regionRelease);
            uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
            Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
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
            const Control* clipping = scene.clipping ? static_cast<const Control*>(scene.clipping)
                                      : scene.tree   ? static_cast<const Control*>(scene.tree)
                                      : scene.grid   ? static_cast<const Control*>(scene.grid)
                                                     : static_cast<const Control*>(scene.strip);
            totals.changeIsRegion   = scene.changeIsRegion;
            for (size_t cycle = 0u; cycle < cycles; ++cycle)
            {
                scene.flipper->Flip();
                frame(pixelsOf(scene.flipper->GetBounds()));
                scene.flipper->Flip();
                frame(pixelsOf(scene.flipper->GetBounds()));
                scene.Change();
                if (! scene.changeIsRegion)
                {
                    RECT client{};
                    static_cast<void>(GetClientRect(window.Hwnd(), &client));
                    frame(client);
                }
                else
                    frame(pixelsOf(text == ClippedText::ViewportLabels ? D2D1::RectF(0.0f, 0.0f, 150.0f, 100.0f)
                                   : scene.clipping                    ? scene.changeDip
                                                                       : clipping->GetBounds()));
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

namespace
{
// The window scenes of ClippedTextStaysWhileANeighbourRepaints, in one presentation mode. Each presented frame waits for its
// present credit, so the scenes are split over several tests (each well inside the runner's deadline in every configuration).
void CheckWindowClippedTextStays(WindowHost::PresentationMode mode, std::span<const std::pair<ClippedText, Neighbour>> scenes)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the clipped window scene needs an interactive desktop compositor");
        return;
    }
    for (const auto& [text, neighbour] : scenes)
    {
        const size_t cycles        = text > ClippedText::ViewportLabels ? 100u : 30u;
        const ClippedTotals totals = RunWindowClippedScene(text, neighbour, mode, true, cycles);
        const ClippedTotals kept   = RunWindowClippedScene(text, neighbour, mode, false, cycles);
        std::cerr << std::format("    [W9.5] window host ({}), {} beside {}, {} cycles: region releases {}, re-misses {}, misses {}, "
                                 "hits {}, text layouts created {}, region frames {}, whole frames {}\n",
                                 mode == WindowHost::PresentationMode::HwndSwapChain ? "hwnd" : "composition",
                                 NameOf(text),
                                 NameOf(neighbour),
                                 cycles,
                                 totals.releases,
                                 totals.remisses,
                                 totals.misses,
                                 totals.hits,
                                 totals.created,
                                 totals.regionFrames,
                                 totals.wholeFrames)
                  << std::format("      (region release off: created {})\n", kept.created);
        // The neighbour's flips present regions; the clipping control's change may present whole (the window host repaints
        // whole a frame whose ink escaped or whose rectangle cut a clip-dependent drawing).
        Require(totals.regionFrames >= 2u * cycles, "the neighbour's repaints present regions only");
        static_cast<void>(CheckDxUiTestResult(totals.releases == 0u && totals.remisses == 0u && totals.misses == 0u && totals.created == kept.created,
                                              "no string still on screen is released by a region paint beside it"));
    }
}

// Text cut by a Tree, by a Grid at its edge and by its column, and by a ScrollPanel's viewport (a neighbour outside it and one
// inside it repainting, and nested viewports).
constexpr std::array kClippedByTreeGridAndViewports = {
    std::pair{ClippedText::TreeLabels, Neighbour::Flipper},
    std::pair{ClippedText::GridCells, Neighbour::Flipper},
    std::pair{ClippedText::ViewportLabels, Neighbour::Flipper},
    std::pair{ClippedText::ViewportLabels, Neighbour::InnerFlipper},
    std::pair{ClippedText::GridColumn, Neighbour::Flipper},
    std::pair{ClippedText::NestedViewports, Neighbour::Flipper},
};
// Text cut by the controls that edit or switch text: a TextField scrolled sideways, a ComboBox, a RichTextEditor, a TabControl.
constexpr std::array kClippedByTextControls = {
    std::pair{ClippedText::ScrolledField, Neighbour::Flipper},
    std::pair{ClippedText::ComboField, Neighbour::Flipper},
    std::pair{ClippedText::RichViewport, Neighbour::Flipper},
    std::pair{ClippedText::TabHeaders, Neighbour::Flipper},
};
// Text cut under a scale, under a translation, and by an application control that clips.
constexpr std::array kClippedUnderTransformsAndAppClipping = {
    std::pair{ClippedText::Scaled, Neighbour::Flipper},
    std::pair{ClippedText::Translated, Neighbour::Flipper},
    std::pair{ClippedText::AppClipping, Neighbour::Flipper},
};
} // namespace

void TestRetainedTextLayoutsWindowTextCutByTreeGridAndViewportsStaysOnHwndSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::HwndSwapChain, kClippedByTreeGridAndViewports);
}

void TestRetainedTextLayoutsWindowTextCutByTreeGridAndViewportsStaysOnCompositionSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::CompositionSwapChain, kClippedByTreeGridAndViewports);
}

void TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnHwndSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::HwndSwapChain, kClippedByTextControls);
}

void TestRetainedTextLayoutsWindowTextCutByTextControlsStaysOnCompositionSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::CompositionSwapChain, kClippedByTextControls);
}

void TestRetainedTextLayoutsWindowTextCutUnderTransformsAndAppClippingStaysOnHwndSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::HwndSwapChain, kClippedUnderTransformsAndAppClipping);
}

void TestRetainedTextLayoutsWindowTextCutUnderTransformsAndAppClippingStaysOnCompositionSwapChain()
{
    CheckWindowClippedTextStays(WindowHost::PresentationMode::CompositionSwapChain, kClippedUnderTransformsAndAppClipping);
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

// ---- Long sessions of region paints ------------------------------------------------------------------------------------
namespace
{
// A session's figures: the entries after each step and the totals of its frames.
struct SessionSeries
{
    std::vector<size_t> entries; // after each step
    uint64_t releases = 0u, created = 0u, regionFrames = 0u, wholeFrames = 0u;
    uint64_t kept = 0u, byControl = 0u, nowhere = 0u; // draws that showed no ink, by what became of the entry's place
    // A window host's whole frames by reason (W4.9 counters): ink escaping, a cut clip-dependent drawing, a full region.
    uint64_t wholeInkEscape = 0u, wholeClipDependent = 0u, wholeRegion = 0u;
    void Add(const Detail::WorkCounters& work, size_t now, bool window)
    {
        releases += work.text.textLayoutCacheRegionReleases;
        created += work.resources.textLayout.created;
        kept += work.text.textLayoutCachePlaceKept;
        byControl += work.text.textLayoutCachePlacedByControl;
        nowhere += work.text.textLayoutCachePlacedNowhere;
        if (window)
        {
            wholeFrames += work.frame.presents - work.frame.presentsPartial;
            regionFrames += work.frame.presentsPartial;
            wholeInkEscape += work.frame.wholeFramesInkEscape;
            wholeClipDependent += work.frame.wholeFramesClipDependent;
            wholeRegion += work.frame.wholeFramesRegion;
        }
        else
        {
            wholeFrames += work.frame.paintRegionFull;
            regionFrames += work.frame.paintRegionRects != 0u && work.frame.paintRegionFull == 0u ? 1u : 0u;
        }
        entries.push_back(now);
    }
    [[nodiscard]] size_t Most(size_t from) const noexcept
    {
        size_t most = 0u;
        for (size_t index = from; index < entries.size(); ++index)
            most = (std::max)(most, entries[index]);
        return most;
    }
};

void PrintSession(std::string_view what, const SessionSeries& series)
{
    std::cerr << std::format("    [W9.5] {}: entries after step 100 {}, after step {} {}, most from step 100 {}; region releases {}, layouts created {}, "
                             "region frames {}, whole frames {} (ink escape {}, clip-dependent {}, full region {}); draws with no ink on screen: place "
                             "kept {}, placed by its control {}, nowhere {}\n",
                             what,
                             series.entries.size() > 99u ? series.entries[99] : 0u,
                             series.entries.size(),
                             series.entries.empty() ? 0u : series.entries.back(),
                             series.Most(99u),
                             series.releases,
                             series.created,
                             series.regionFrames,
                             series.wholeFrames,
                             series.wholeInkEscape,
                             series.wholeClipDependent,
                             series.wholeRegion,
                             series.kept,
                             series.byControl,
                             series.nowhere);
}

// What a session scrolls or changes at each step.
enum class Session : uint8_t
{
    Labels,          // a ScrollPanel of 4,000 Labels scrolled by SetScrollOffset
    LabelsReversing, // the same, reversing direction every 37 steps
    TreeWheel,       // a Tree of 4,000 rows scrolled by the wheel
    GridScroll,      // a Grid of 4,000 rows scrolled by the wheel
    RichScroll,      // a RichTextEditor of 400 lines scrolled by fractional offsets
    OverscanHover,   // rows drawn in overscans, a neighbour in the viewport repainting, the content scrolled every 5th step
    OverscanCaret,   // the same with a focused TextField's caret in the viewport
    TreeHoverSelect, // a Tree: the pointer moves over its rows, one row selected after another, a wheel notch every 10th step
};

[[nodiscard]] const char* NameOf(Session session) noexcept
{
    switch (session)
    {
        case Session::Labels: return "a ScrollPanel of Labels";
        case Session::LabelsReversing: return "a ScrollPanel of Labels reversing every 37 steps";
        case Session::TreeWheel: return "a Tree scrolled by the wheel";
        case Session::GridScroll: return "a Grid scrolled by the wheel";
        case Session::RichScroll: return "a RichTextEditor scrolled by fractional offsets";
        case Session::OverscanHover: return "overscan rows beside a repainting neighbour, scrolled every 5th step";
        case Session::OverscanCaret: return "overscan rows beside a blinking caret, scrolled every 5th step";
        case Session::TreeHoverSelect: return "a Tree under pointer moves and single-row selection, a notch every 10th step";
    }
    return "?";
}

class LongGridModel final : public IGridModel
{
public:
    [[nodiscard]] size_t GetRowCount() const noexcept override
    {
        return 4000u;
    }
    [[nodiscard]] size_t GetColumnCount() const noexcept override
    {
        return 2u;
    }
    [[nodiscard]] GridColumnDesc GetColumn(size_t columnIndex) const override
    {
        GridColumnDesc column;
        column.id       = columnIndex == 0u ? L"name" : L"size";
        column.title    = columnIndex == 0u ? L"Name" : L"Size";
        column.widthDip = columnIndex == 0u ? 110.0f : 60.0f;
        return column;
    }
    void GetCellData(size_t rowIndex, size_t columnIndex, GridCellData& outCell) const override
    {
        outCell.kind = GridCellKind::Text;
        outCell.text = columnIndex == 0u ? std::format(L"Grid row {}", rowIndex) : std::format(L"{} KB", rowIndex * 7u % 997u);
    }
    [[nodiscard]] std::optional<size_t> FindRowByStableId(uint64_t rowId) const noexcept override
    {
        return rowId < 4000u ? std::optional<size_t>(static_cast<size_t>(rowId)) : std::nullopt;
    }
};

// The scene of a session: in a 600 by 600 DIP view, the scrolled control at (10, 10, 160, 210).
struct SessionScene
{
    Session session = Session::Labels;
    float step      = 7.3f;
    MutableTreeModel treeModel;
    LongGridModel gridModel;
    ScrollPanel* scroll  = nullptr;
    RegionStrip* strip   = nullptr;
    Flipper* flipper     = nullptr;
    TextField* field     = nullptr;
    Tree* tree           = nullptr;
    Grid* grid           = nullptr;
    RichTextEditor* rich = nullptr;
    float offset         = 0.0f;
    size_t labels        = 4000u; // the Labels sessions' count
    void Build(ControlHost& host)
    {
        auto root                = std::make_unique<Panel>();
        const D2D1_RECT_F bounds = D2D1::RectF(10.0f, 10.0f, 160.0f, 210.0f);
        switch (session)
        {
            case Session::Labels:
            case Session::LabelsReversing:
                scroll = root->AddChild<ScrollPanel>();
                scroll->SetBounds(bounds);
                scroll->SetInternalScrollbarEnabled(false);
                for (size_t index = 0u; index < labels; ++index)
                {
                    auto* label = scroll->AddChild<Label>(std::format(L"Scrolled label {}", index));
                    label->SetBounds(D2D1::RectF(0.0f, 20.0f * static_cast<float>(index), 150.0f, 20.0f * static_cast<float>(index) + 20.0f));
                }
                scroll->SetContentHeight(20.0f * static_cast<float>(labels));
                break;
            case Session::TreeWheel:
            case Session::TreeHoverSelect:
            {
                std::vector<TreeItemData> items;
                for (uint64_t id = 1u; id <= 4000u; ++id)
                    items.push_back(TreeItemData{.id = id, .text = std::format(L"Tree row {}", id)});
                treeModel.SetVisibleItems(std::move(items));
                tree = root->AddChild<Tree>();
                tree->SetModel(&treeModel);
                tree->SetBounds(bounds);
                break;
            }
            case Session::GridScroll:
                grid = root->AddChild<Grid>();
                grid->SetModel(&gridModel);
                grid->SetBounds(bounds);
                break;
            case Session::RichScroll:
            {
                std::wstring value;
                for (int line = 0; line < 400; ++line)
                    value += std::format(L"Rich line {}\n", line);
                rich = root->AddChild<RichTextEditor>(std::move(value));
                rich->SetBounds(bounds);
                break;
            }
            case Session::OverscanHover:
            case Session::OverscanCaret:
                // A strip of rows drawn three rows beyond each edge of a 100-DIP viewport (as RowsDrawnOutsideAViewport), and
                // beside it in the viewport the neighbour that repaints.
                scroll = root->AddChild<ScrollPanel>();
                scroll->SetBounds(D2D1::RectF(10.0f, 10.0f, 160.0f, 110.0f));
                scroll->SetInternalScrollbarEnabled(false);
                strip            = scroll->AddChild<RegionStrip>();
                strip->boxWidth  = 76.0f;
                strip->boxHeight = 20.0f;
                scroll->SetContentHeight(4000.0f);
                if (session == Session::OverscanHover)
                {
                    flipper = scroll->AddChild<Flipper>();
                    flipper->SetBounds(D2D1::RectF(90.0f, 8.0f, 148.0f, 60.0f));
                }
                else
                {
                    field = scroll->AddChild<TextField>(L"");
                    field->SetBounds(D2D1::RectF(90.0f, 8.0f, 148.0f, 40.0f));
                }
                break;
        }
        host.SetRoot(std::move(root));
        if (strip)
            PlaceStrip();
    }
    // The strip's rows: those within three rows of the viewport, at the current offset; the strip spans only them, and the
    // neighbour that repaints keeps its place in the viewport as the content scrolls.
    void PlaceStrip()
    {
        const auto first = static_cast<size_t>((std::max)(0.0f, offset / 20.0f - 3.0f));
        const float top  = 20.0f * static_cast<float>(first);
        strip->SetBounds(D2D1::RectF(0.0f, top, 80.0f, top + 230.0f));
        strip->firstTop = 2.0f;
        strip->strings  = Strings(L"Overscan row ", first, 11u);
        strip->Repaint();
        Control* const neighbour = flipper ? static_cast<Control*>(flipper) : static_cast<Control*>(field);
        if (neighbour)
            neighbour->SetBounds(D2D1::RectF(90.0f, offset + 8.0f, 148.0f, offset + (flipper ? 60.0f : 40.0f)));
    }
    // Step k's change; returns a wheel notch or pointer move to send, if any.
    [[nodiscard]] std::optional<PointerEvent> Apply(size_t k)
    {
        switch (session)
        {
            case Session::Labels:
                offset = step * static_cast<float>(k);
                scroll->SetScrollOffset(offset);
                return std::nullopt;
            case Session::LabelsReversing:
                offset += (k / 37u) % 2u == 0u ? step : -step;
                offset = (std::max)(offset, 0.0f);
                scroll->SetScrollOffset(offset);
                return std::nullopt;
            case Session::GridScroll:
            {
                // A wheel notch (a debug offset alone repaints nothing). The Grid draws its cells from glyph runs of its own (W9.4):
                // only its header strings are in the host table.
                if (k == 0u)
                    return std::nullopt;
                PointerEvent event{PointerAction::Wheel, 85.0f, 110.0f};
                event.wheelDelta = -120.0f;
                return event;
            }
            case Session::RichScroll: static_cast<void>(rich->SetScrollOffsetDip(std::fmod(step * static_cast<float>(k), 6'000.0f))); return std::nullopt;
            case Session::TreeWheel:
            {
                if (k == 0u)
                    return std::nullopt;
                PointerEvent event{PointerAction::Wheel, 85.0f, 110.0f};
                event.wheelDelta = -120.0f;
                return event;
            }
            case Session::OverscanHover:
            case Session::OverscanCaret:
                if (k % 5u == 0u)
                {
                    offset = step * static_cast<float>(k / 5u);
                    scroll->SetScrollOffset(offset);
                    PlaceStrip();
                }
                else if (flipper)
                    flipper->Flip();
                return std::nullopt;
            case Session::TreeHoverSelect:
            {
                if (k % 10u == 9u)
                {
                    PointerEvent event{PointerAction::Wheel, 85.0f, 110.0f};
                    event.wheelDelta = -120.0f;
                    return event;
                }
                if (k % 10u == 4u)
                {
                    tree->SetSelectedItemId(1u + (k * 13u) % 4000u);
                    return std::nullopt;
                }
                return PointerEvent{PointerAction::Move, 60.0f, 20.0f + static_cast<float>((k * 7u) % 180u)};
            }
        }
        return std::nullopt;
    }
};

SessionSeries RunEmbeddedSession(Session session, float step, float dpi, size_t steps)
{
    const RegionSwitches switches(false, true);
    const float scale = dpi / 96.0f;
    GraphicsFixture gpu;
    gpu.width  = static_cast<UINT>(std::lround(600.0f * scale));
    gpu.height = static_cast<UINT>(std::lround(600.0f * scale));
    RequireSucceeded(gpu.Create(), "session WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "session graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "session view attaches");
    ControlHost& host   = view.Controls();
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = session != Session::OverscanCaret; // a caret blinks only with motion on
    host.SetTheme(theme);
    if (session == Session::OverscanCaret)
        host.DebugSetCaretBlinkSettingsForTest(ControlHost::CaretBlinkSettingsForTest{530u, 0u});
    SessionScene scene;
    scene.session = session;
    scene.step    = step;
    scene.Build(host);
    SessionSeries series;
    uint64_t now     = 10'000u;
    const auto frame = [&](bool count)
    {
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(gpu.width, gpu.height, dpi), "session preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "session composition");
        if (count)
            series.Add(work, host.DebugGetTextLayoutCacheEntries(), false);
    };
    view.MarkDirty();
    frame(false);
    static_cast<void>(view.AdvanceAnimation(now));
    frame(false);
    if (scene.field)
        host.SetFocusControl(scene.field, false);
    // Settles first-use motion and cooperative preparation (16 ms a frame) before the steps.
    for (size_t settle = 0u;
         settle < 200u && AnimationRequested(view.GetAnimationRequest()) && view.GetAnimationRequest().kind == EmbeddedAnimationRequest::Kind::Continuous;
         ++settle)
    {
        now += 16u;
        static_cast<void>(view.AdvanceAnimation(now));
        frame(false);
    }
    for (size_t k = 1u; k <= steps; ++k)
    {
        if (const std::optional<PointerEvent> event = scene.Apply(k))
        {
            PointerEvent scaled = *event;
            scaled.xPixels *= scale;
            scaled.yPixels *= scale;
            static_cast<void>(view.DispatchPointer(scaled));
        }
        if (session == Session::OverscanCaret && k % 5u != 0u)
        {
            // The caret's next phase, on the fixture's clock.
            const EmbeddedAnimationRequest request = view.GetAnimationRequest();
            if (request.kind == EmbeddedAnimationRequest::Kind::Deadline)
                now = (std::max)(now + 1u, request.dueTickMs);
        }
        now += 16u;
        static_cast<void>(view.AdvanceAnimation(now));
        frame(true);
    }
    view.Detach();
    return series;
}

// Runs `body(host, hwnd)` on a fresh STA thread with an attached, non-activating window host shown off-screen.
template <typename Body> void OnSessionWindow(WindowHost::PresentationMode mode, const Body& body)
{
    std::exception_ptr failure;
    std::jthread fixture([&]
    {
        try
        {
            const auto apartment = wil::CoInitializeEx(COINIT_APARTMENTTHREADED);
            DxUi::TestSupport::ScopedWindowActivationBlocker blocker;
            Require(blocker.Start(), "the session window cannot activate or focus desktop windows");
            const DxUi::TestSupport::ScopedPerMonitorV2Awareness awareness;
            AttachedHostWindow window(mode, true);
            WindowHost& host    = window.Host();
            auto theme          = host.GetTheme();
            theme.reducedMotion = true;
            host.SetTheme(theme);
            body(host, window.Hwnd());
            Require(blocker.BlockedActivationCount() == 0u && blocker.BlockedFocusCount() == 0u, "the session window never tried to activate or focus");
        }
        catch (const std::exception&)
        {
            failure = std::current_exception(); // Test-only cross-thread result.
        }
    });
    fixture.join();
    if (failure)
        std::rethrow_exception(failure);
}

// The window host: each step's change, then its invalidation painted by UpdateWindow (the window's own update region). The
// Labels sessions hold `labels` Labels, as many as the session can scroll to and more.
SessionSeries RunWindowSession(Session session, float step, WindowHost::PresentationMode mode, size_t steps, size_t labels = 4000u)
{
    if (session == Session::Labels || session == Session::LabelsReversing)
        Require(step * static_cast<float>(steps) + 200.0f <= 20.0f * static_cast<float>(labels), "the session never scrolls past its last label");
    SessionSeries series;
    OnSessionWindow(mode,
                    [&](WindowHost& host, HWND hwnd)
    {
        SessionScene scene;
        scene.session = session;
        scene.step    = step;
        scene.labels  = labels;
        scene.Build(host);
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(hwnd, SIZE{600, 600}), "the session window shows off-screen without activation");
        PumpFor(200u);
        if (scene.field)
        {
            host.SetFocusControl(scene.field, false);
            PumpFor(50u);
        }
        const RegionSwitches switches(true, true);
        uint64_t verifiedBefore = 0u, mismatchesBefore = 0u;
        Detail::GetWindowFrameVerificationTotalsForTest(verifiedBefore, mismatchesBefore);
        const float scale = static_cast<float>(host.GetDpi()) / 96.0f;
        for (size_t k = 1u; k <= steps; ++k)
        {
            // The frame verifier checks the first 200 frames of each session against their whole repaint; the rest run without it
            // (a whole reference paint and a readback per frame cost about 100 ms in the ASan Debug program).
            if (k == 201u)
                Detail::SetPaintRegionVerificationForTest(false);
            Require(AwaitFrameCreditForTest(host), "the session takes a frame credit before the step's input");
            const Detail::WorkCounterScope scope;
            if (const std::optional<PointerEvent> event = scene.Apply(k))
            {
                POINT point{static_cast<LONG>(std::lround(event->xPixels * scale)), static_cast<LONG>(std::lround(event->yPixels * scale))};
                if (event->action == PointerAction::Wheel)
                {
                    static_cast<void>(ClientToScreen(hwnd, &point));
                    SendMessageW(hwnd, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<short>(event->wheelDelta)), MAKELPARAM(point.x, point.y));
                }
                else
                    SendMessageW(hwnd, WM_MOUSEMOVE, 0u, MAKELPARAM(point.x, point.y));
            }
            // The messages the host posted to itself, without the timers (time reaches it only through the steps). WM_PAINT comes
            // when nothing else is queued and stays until the window is painted, so the pump stops there. The step's invalid
            // rectangle is then rendered using the credit already held, so every changed step is one frame.
            MSG message{};
            while (PeekMessageW(&message, hwnd, 0u, 0u, PM_REMOVE) != FALSE && message.message != WM_PAINT)
                if (message.message != WM_TIMER)
                    DispatchMessageW(&message);
            RECT dirty{};
            if (GetUpdateRect(hwnd, &dirty, FALSE) != FALSE)
            {
                host.DebugRenderDirtyRectForTest(dirty);
                static_cast<void>(ValidateRect(hwnd, nullptr));
            }
            series.Add(scope.Delta(), host.DebugGetTextLayoutCacheEntries(), true);
        }
        uint64_t verifiedAfter = 0u, mismatchesAfter = 0u;
        Detail::GetWindowFrameVerificationTotalsForTest(verifiedAfter, mismatchesAfter);
        Require(mismatchesAfter == mismatchesBefore, "every verified region frame of the session equals its whole repaint");
    });
    return series;
}

// At most eleven 20-DIP labels meet a 200-DIP viewport, and the label that left it in the last step keeps its layout for one
// absence: 12, measured at every DPI, step and host (and 11 at times). The bound is one above.
constexpr size_t kScrolledLabelsBound = 13u;
// The window sessions of Labels: 600 steps over 500 Labels (enough for 600 steps of 13 DIP), in every configuration. Under the
// earlier rule, which left a label with less than one pixel visible an empty place that no region paint released, a window
// session held 47 to 50 entries after 600 steps of 2.6 or 7.3 DIP, 42 of 13 DIP and 21 of a third of a DIP (the slowest:
// one label leaves every 60 steps), against the bound of 13; the reversing session held up to 15. Each step is one presented
// frame that waits for its present credit, so the steps, not the Labels, set the time in Release; in the Debug and ASan
// Debug programs the 4,000 Labels of the embedded sessions cost 54 and 170 ms a step more than 400, and about 6 times as
// much in a verified frame, whatever the session reaches.
constexpr size_t kWindowLabelSteps = 600u, kWindowLabels = 500u;
// The other window sessions: 400 steps in every configuration (their bounds hold from step 100 on; none of them is the shape
// of that leak, which leaves them unchanged over 1,500 steps).
constexpr size_t kWindowSessionSteps = 400u;

[[nodiscard]] const char* NameOf(WindowHost::PresentationMode mode) noexcept
{
    return mode == WindowHost::PresentationMode::HwndSwapChain ? "hwnd" : "composition";
}

void CheckEmbeddedScrolledLabels(float dpi)
{
    for (const float step : {2.6f, 7.3f, 13.0f, 48.0f / dpi})
    {
        const SessionSeries series = RunEmbeddedSession(Session::Labels, step, dpi, 1500u);
        PrintSession(std::format("embedded, labels at {} DPI by {:.4} DIP, 1500 steps", dpi, step), series);
        Require(series.wholeFrames == 0u && series.regionFrames == 1500u, "every step of the scroll paints a region");
        static_cast<void>(CheckDxUiTestResult(series.entries[99] <= kScrolledLabelsBound && series.Most(99u) <= kScrolledLabelsBound,
                                              "a region-only scroll of labels keeps the table bounded by the labels it shows"));
    }
}

// A Labels session on a window host in both presentation modes: every step presents a region, and the table stays bounded.
void CheckWindowScrolledLabels(Session session, float step)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the scrolled labels on a window need an interactive desktop compositor");
        return;
    }
    for (const WindowHost::PresentationMode mode : {WindowHost::PresentationMode::HwndSwapChain, WindowHost::PresentationMode::CompositionSwapChain})
    {
        const SessionSeries series = RunWindowSession(session, step, mode, kWindowLabelSteps, kWindowLabels);
        PrintSession(std::format("window ({}), {} by {:.4} DIP, {} steps", NameOf(mode), NameOf(session), step, kWindowLabelSteps), series);
        Require(series.regionFrames == kWindowLabelSteps && series.wholeFrames == 0u, "every step of the scroll presents a region");
        static_cast<void>(CheckDxUiTestResult(series.entries[99] <= kScrolledLabelsBound && series.Most(99u) <= kScrolledLabelsBound,
                                              "a region-only scroll of labels keeps the table bounded by the labels it shows"));
    }
}

// One of the other window sessions in one presentation mode.
void CheckWindowSession(Session session, float step, size_t bound, WindowHost::PresentationMode mode)
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the window sessions need an interactive desktop compositor");
        return;
    }
    const SessionSeries series = RunWindowSession(session, step, mode, kWindowSessionSteps);
    PrintSession(std::format("window ({}), {}, {} steps", NameOf(mode), NameOf(session), kWindowSessionSteps), series);
    // The window host presents the pointer moves over the Tree whole (its paint region full, counted as such) and the overscan
    // scroll steps too: those sessions show the table bounded, not region-only painting.
    const bool scrollsWhole = session == Session::OverscanHover;
    if (session != Session::TreeHoverSelect)
        static_cast<void>(
            CheckDxUiTestResult(scrollsWhole ? series.regionFrames + 2u >= kWindowSessionSteps * 4u / 5u : series.wholeFrames * 10u <= series.regionFrames,
                                "the session presents regions"));
    static_cast<void>(CheckDxUiTestResult(series.Most(99u) <= bound && series.entries.back() <= bound,
                                          "a long session of region paints keeps the table bounded by what it shows"));
}
} // namespace

void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt96Dpi()
{
    CheckEmbeddedScrolledLabels(96.0f);
}

void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt120Dpi()
{
    CheckEmbeddedScrolledLabels(120.0f);
}

void TestRetainedTextLayoutsScrolledLabelsStayBoundedAt144Dpi()
{
    CheckEmbeddedScrolledLabels(144.0f);
}

void TestRetainedTextLayoutsReversingScrolledLabelsStayBounded()
{
    const SessionSeries reversing = RunEmbeddedSession(Session::LabelsReversing, 7.3f, 120.0f, 1500u);
    PrintSession("embedded, labels at 120 DPI by 7.3 DIP reversing every 37 steps, 1500 steps", reversing);
    Require(reversing.wholeFrames == 0u, "every step of the reversing scroll paints a region");
    static_cast<void>(CheckDxUiTestResult(reversing.Most(99u) <= kScrolledLabelsBound, "a reversing region-only scroll of labels keeps the table bounded"));
}

void TestRetainedTextLayoutsWindowLabelsScrolledBy2Point6DipStayBounded()
{
    CheckWindowScrolledLabels(Session::Labels, 2.6f);
}

void TestRetainedTextLayoutsWindowLabelsScrolledBy7Point3DipStayBounded()
{
    CheckWindowScrolledLabels(Session::Labels, 7.3f);
}

void TestRetainedTextLayoutsWindowLabelsScrolledBy13DipStayBounded()
{
    CheckWindowScrolledLabels(Session::Labels, 13.0f);
}

void TestRetainedTextLayoutsWindowLabelsScrolledByAThirdOfADipStayBounded()
{
    CheckWindowScrolledLabels(Session::Labels, 1.0f / 3.0f);
}

void TestRetainedTextLayoutsWindowLabelsScrolledBackAndForthStayBounded()
{
    CheckWindowScrolledLabels(Session::LabelsReversing, 7.3f);
}

void TestRetainedTextLayoutsLongRegionSessionsStayBounded()
{
    // Each bound is one above what 2,000 steps measured on both hosts, and is made of what can be seen plus the strings absent
    // once: the Tree its 8 or 9 rows and one absent (10); the Grid its 2 column headers in the table (its cells are glyph runs of
    // its own, W9.4); the labels 11 and one absent (12); the rich editor none (its lines are its own layouts); the overscan
    // strip its 11 rows and one absent (12); the Tree under the pointer up to 14 while a selection moves.
    struct Case
    {
        Session session;
        float step;
        size_t bound;
    };
    constexpr Case kCases[] = {
        {Session::TreeWheel, 0.0f, 11u},
        {Session::GridScroll, 7.3f, 3u},
        {Session::Labels, 2.6f, kScrolledLabelsBound},
        {Session::RichScroll, 3.7f, 1u},
        {Session::OverscanHover, 1.3f, 13u},
        {Session::OverscanCaret, 1.3f, 13u},
        {Session::TreeHoverSelect, 0.0f, 15u},
    };
    for (const Case& test : kCases)
    {
        const SessionSeries series = RunEmbeddedSession(test.session, test.step, 96.0f, 2000u);
        PrintSession(std::format("embedded, {}, 2000 steps", NameOf(test.session)), series);
        // The overscan sessions scroll their content every 5th step, which these scenes repaint whole (not attributed here);
        // their other steps are the small region paints.
        const bool scrollsWhole = test.session == Session::OverscanHover || test.session == Session::OverscanCaret;
        static_cast<void>(
            CheckDxUiTestResult(scrollsWhole ? series.regionFrames >= 1'598u : series.wholeFrames * 10u <= series.regionFrames, "the session paints regions"));
        static_cast<void>(CheckDxUiTestResult(series.Most(99u) <= test.bound && series.entries.back() <= test.bound,
                                              "a long session of region paints keeps the table bounded by what it shows"));
    }
}

// The window sessions, with the bounds of the embedded ones. The window Labels session of 2.6 DIP is
// WindowLabelsScrolledBy2Point6DipStayBounded.
void TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnHwndSwapChain()
{
    CheckWindowSession(Session::TreeWheel, 0.0f, 11u, WindowHost::PresentationMode::HwndSwapChain);
}

void TestRetainedTextLayoutsWindowTreeWheelSessionStaysBoundedOnCompositionSwapChain()
{
    CheckWindowSession(Session::TreeWheel, 0.0f, 11u, WindowHost::PresentationMode::CompositionSwapChain);
}

void TestRetainedTextLayoutsWindowGridWheelSessionStaysBoundedOnHwndSwapChain()
{
    CheckWindowSession(Session::GridScroll, 7.3f, 3u, WindowHost::PresentationMode::HwndSwapChain);
}

void TestRetainedTextLayoutsWindowGridWheelSessionStaysBoundedOnCompositionSwapChain()
{
    CheckWindowSession(Session::GridScroll, 7.3f, 3u, WindowHost::PresentationMode::CompositionSwapChain);
}

void TestRetainedTextLayoutsWindowRichTextScrollSessionStaysBoundedOnHwndSwapChain()
{
    CheckWindowSession(Session::RichScroll, 3.7f, 1u, WindowHost::PresentationMode::HwndSwapChain);
}

void TestRetainedTextLayoutsWindowRichTextScrollSessionStaysBoundedOnCompositionSwapChain()
{
    CheckWindowSession(Session::RichScroll, 3.7f, 1u, WindowHost::PresentationMode::CompositionSwapChain);
}

void TestRetainedTextLayoutsWindowOverscanRowsBesideARepaintingNeighbourStayBoundedOnHwndSwapChain()
{
    CheckWindowSession(Session::OverscanHover, 1.3f, 13u, WindowHost::PresentationMode::HwndSwapChain);
}

void TestRetainedTextLayoutsWindowOverscanRowsBesideARepaintingNeighbourStayBoundedOnCompositionSwapChain()
{
    CheckWindowSession(Session::OverscanHover, 1.3f, 13u, WindowHost::PresentationMode::CompositionSwapChain);
}

void TestRetainedTextLayoutsWindowTreeHoverAndSelectionSessionStaysBoundedOnHwndSwapChain()
{
    CheckWindowSession(Session::TreeHoverSelect, 0.0f, 15u, WindowHost::PresentationMode::HwndSwapChain);
}

void TestRetainedTextLayoutsWindowTreeHoverAndSelectionSessionStaysBoundedOnCompositionSwapChain()
{
    CheckWindowSession(Session::TreeHoverSelect, 0.0f, 15u, WindowHost::PresentationMode::CompositionSwapChain);
}

void TestRetainedTextLayoutsWindowRowsDrawnOutsideAViewportStayBounded()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the overscan window scene needs an interactive desktop compositor");
        return;
    }
    // The embedded scene of RowsDrawnOutsideAViewport on a window host: eleven rows, three in each overscan, stepped through new
    // strings by region paints of the viewport.
    for (const WindowHost::PresentationMode mode : {WindowHost::PresentationMode::HwndSwapChain, WindowHost::PresentationMode::CompositionSwapChain})
    {
        SessionSeries series;
        OnSessionWindow(mode,
                        [&](WindowHost& host, HWND hwnd)
        {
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
            strip->strings   = Strings(L"Item ", 0u, 11u);
            host.SetRoot(std::move(root));
            Require(DxUi::TestSupport::PlacePresentedCaptureWindow(hwnd, SIZE{400, 300}), "the overscan window shows off-screen without activation");
            PumpFor(200u);
            const RegionSwitches switches(false, true);
            const float scale = static_cast<float>(host.GetDpi()) / 96.0f;
            const RECT dirty{0, 0, static_cast<LONG>(std::ceil(150.0f * scale)), static_cast<LONG>(std::ceil(100.0f * scale))};
            for (size_t step = 1u; step <= 400u; ++step)
            {
                strip->strings = Strings(L"Item ", step, 11u);
                strip->Repaint();
                const Detail::WorkCounterScope scope;
                host.DebugRenderDirtyRectForTest(dirty);
                series.Add(scope.Delta(), host.DebugGetTextLayoutCacheEntries(), true);
            }
        });
        PrintSession(std::format("window ({}), a strip drawing rows in overscans, 400 region steps",
                                 mode == WindowHost::PresentationMode::HwndSwapChain ? "hwnd" : "composition"),
                     series);
        Require(series.wholeFrames == 0u, "every step presents a region");
        static_cast<void>(
            CheckDxUiTestResult(series.Most(19u) <= 12u && series.entries[99] == series.entries.back(), "the overscan rows stay bounded on the window host"));
    }
}

void TestRetainedTextLayoutsFailedRegionFrameReleasesNothing()
{
    if (! DxUi::TestSupport::HasInteractiveWindowStation())
    {
        SkipDxUiTest("the failed region frame needs an interactive desktop compositor");
        return;
    }
    // The region scenario's scroll of A (each region frame leaves one string absent): a frame whose present reports the device
    // removed (the repository's device-loss seam) counts no absence and releases nothing.
    OnSessionWindow(WindowHost::PresentationMode::HwndSwapChain,
                    [&](WindowHost& host, HWND hwnd)
    {
        RegionScene scene;
        scene.Build(host);
        Require(DxUi::TestSupport::PlacePresentedCaptureWindow(hwnd, SIZE{400, 300}), "the failed frame window shows off-screen without activation");
        PumpFor(200u);
        const RegionSwitches switches(false, true);
        const float scale        = static_cast<float>(host.GetDpi()) / 96.0f;
        const D2D1_RECT_F bounds = scene.a->GetBounds();
        const RECT dirty{static_cast<LONG>(std::floor(bounds.left * scale)),
                         static_cast<LONG>(std::floor(bounds.top * scale)),
                         static_cast<LONG>(std::ceil(bounds.right * scale)),
                         static_cast<LONG>(std::ceil(bounds.bottom * scale))};
        const auto scrollTo = [&](size_t first, bool fail)
        {
            scene.a->strings = Strings(L"Alpha ", first, 10u);
            scene.a->Repaint();
            if (fail)
                Detail::SetNextPresentResultForTest(DXGI_ERROR_DEVICE_REMOVED);
            const Detail::WorkCounterScope scope;
            host.DebugRenderDirtyRectForTest(dirty);
            return scope.Delta();
        };
        static_cast<void>(scrollTo(1u, false)); // "Alpha 0" absent once
        const Detail::WorkCounters failed = scrollTo(2u, true);
        std::cerr << std::format("    [W9.5] a region frame whose present reports the device removed: region releases {}, partial presents {}\n",
                                 failed.text.textLayoutCacheRegionReleases,
                                 failed.frame.presentsPartial);
        static_cast<void>(CheckDxUiTestResult(failed.text.textLayoutCacheRegionReleases == 0u, "a region frame that failed releases nothing"));
        PumpFor(200u);
    });
}

void TestRetainedTextLayoutsStringAtTwoPlacesLeavesByRegionsOfEach()
{
    // One string, "Twin", drawn in the same box by two strips far apart (its one entry at two places), each strip also drawing
    // a string of its own. Region paints of one strip at a time, never a rectangle enclosing both places.
    GraphicsFixture gpu;
    gpu.width  = 400u;
    gpu.height = 300u;
    RequireSucceeded(gpu.Create(), "two-place scene WARP device");
    std::shared_ptr<GraphicsDevice> graphics;
    RequireSucceeded(GraphicsDevice::Create(gpu.device.get(), graphics), "two-place scene graphics device");
    EmbeddedHost view;
    RequireSucceeded(view.Attach(std::move(graphics), StoppedTestClock()), "two-place scene view attaches");
    auto theme          = MakeDefaultThemePalette(true);
    theme.reducedMotion = true;
    view.Controls().SetTheme(theme);
    auto root = std::make_unique<Panel>();
    auto* a   = root->AddChild<RegionStrip>();
    auto* b   = root->AddChild<RegionStrip>();
    a->SetBounds(D2D1::RectF(0.0f, 0.0f, 150.0f, 40.0f));
    b->SetBounds(D2D1::RectF(240.0f, 240.0f, 390.0f, 280.0f));
    a->strings = {L"Twin", L"Only in A"};
    b->strings = {L"Twin", L"Only in B"};
    view.Controls().SetRoot(std::move(root));
    const RegionSwitches switches(true, true);
    const auto frame = [&](RegionStrip* region)
    {
        if (region)
            region->Repaint();
        else
            view.MarkDirty();
        const Detail::WorkCounterScope scope;
        RequireSucceeded(view.Prepare(gpu.width, gpu.height), "two-place scene preparation");
        const Detail::WorkCounters work = scope.Delta();
        gpu.Bind();
        RequireSucceeded(view.Composite(gpu.context.get(), gpu.Viewport()), "two-place scene composition");
        return StepOf(work, view.Controls().DebugGetTextLayoutCacheEntries());
    };
    Require(frame(nullptr).entries == 3u, "the whole frame retains three strings, one of them at two places");
    // A stops drawing "Twin"; B still shows it. Region paints of A, then of B: "Twin" stays (I1), B draws it from its layout.
    a->strings        = {L"Only in A"};
    uint64_t releases = 0u, misses = 0u;
    for (size_t round = 0u; round < 4u; ++round)
        for (RegionStrip* strip : {a, b})
        {
            const RegionStep step = frame(strip);
            releases += step.releases;
            misses += step.misses;
        }
    std::cerr << std::format("    [W9.5] a string at two places, one of them left: region releases {}, misses {}, entries {}\n",
                             releases,
                             misses,
                             view.Controls().DebugGetTextLayoutCacheEntries());
    static_cast<void>(CheckDxUiTestResult(releases == 0u && misses == 0u && view.Controls().DebugGetTextLayoutCacheEntries() == 3u,
                                          "a string still shown at one of its places stays while the other place is repainted"));
    // B stops drawing it too. Region paints of A and of B in turn: "Twin" is released by them, no whole paint needed (I3).
    b->strings = {L"Only in B"};
    b->Repaint();                         // B shows its new strings in the next region frame, beside A
    a->strings = {L"Only in A", L"Twin"}; // drawn back in A, in another box position: one more place
    static_cast<void>(frame(a));
    a->strings          = {L"Only in A"};
    size_t regionFrames = 0u;
    releases            = 0u;
    for (size_t round = 0u; round < 4u && releases == 0u; ++round)
        for (RegionStrip* strip : {a, b})
        {
            releases += frame(strip).releases;
            ++regionFrames;
        }
    std::cerr << std::format("    [W9.5] a string no longer drawn at either of two places: released after {} region frames ({} releases), entries {}\n",
                             regionFrames,
                             releases,
                             view.Controls().DebugGetTextLayoutCacheEntries());
    static_cast<void>(CheckDxUiTestResult(releases == 1u && regionFrames <= 4u && view.Controls().DebugGetTextLayoutCacheEntries() == 2u,
                                          "a string that left both its places is released by region paints of each place"));
    view.Detach();
}
