#pragma once
// High Contrast shows no color between two system colors (Detail::ColorsNeverMix): a state wash lands at once under full
// motion too, a travel paints its colors at their end from its first frame, and whole pictures still fade. Checked in pixels
// over the control motion catalog's rows.
#include "Embedded.Tests.ControlMotionCatalog.h"

namespace HighContrastColorTests
{
using namespace ControlMotionCatalog;

// The colors `picture` shows on 3 x 3 pixels of one color (a flat area, never an antialiased edge) that `end` shows nowhere.
[[nodiscard]] inline size_t FlatColorsNotIn(const std::vector<uint8_t>& picture, const std::vector<uint8_t>& end, size_t width)
{
    const size_t height = end.size() / (width * 4u);
    const auto at       = [width](const std::vector<uint8_t>& pixels, size_t x, size_t y)
    {
        uint32_t color = 0u;
        std::memcpy(&color, pixels.data() + (y * width + x) * 4u, sizeof(color));
        return color;
    };
    std::set<uint32_t> known;
    for (size_t y = 0u; y < height; ++y)
        for (size_t x = 0u; x < width; ++x)
            known.insert(at(end, x, y));
    std::set<uint32_t> found;
    for (size_t y = 1u; y + 1u < height; ++y)
        for (size_t x = 1u; x + 1u < width; ++x)
        {
            const uint32_t color = at(picture, x, y);
            if (known.contains(color))
                continue;
            bool flat = true;
            for (size_t cell = 0u; cell < 9u && flat; ++cell)
                flat = at(picture, x + cell % 3u - 1u, y + cell / 3u - 1u) == color;
            if (flat)
                found.insert(color);
        }
    return found.size();
}

inline void Step(Scene& scene, uint64_t ms)
{
    scene.clockMs += ms;
    Frame(scene, "High Contrast color frame");
}

// Every wash of the catalog under full motion: the first frame, one in the middle and the last hold the same pixels.
inline bool TestWashesLand(GraphicsFixture& gpu)
{
    size_t rows   = 0u;
    size_t failed = 0u;
    for (const Row& row : kRows)
    {
        Row themed = row;
        if (row.token != MotionToken::SpringMicro || row.landsInHighContrast || row.apply == &SortColumn ||
            ! RowInTheme(row, CatalogTheme::HighContrast, themed))
            continue;
        ++rows;
        Scene scene;
        Build(scene, themed, gpu);
        const auto before = Capture(scene, gpu);
        for (const bool on : {true, false})
        {
            if (! on && row.releaseStarts != 0u)
                break;
            const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
            themed.apply(scene, on);
            const auto atOnce = Capture(scene, gpu);
            Step(scene, 16u);
            Step(scene, 64u);
            const auto middle     = Capture(scene, gpu);
            const uint64_t ticked = DxUi::Detail::Work().frame.tickCalls - ticks;
            Settle(scene, 1'000u);
            const auto end  = Capture(scene, gpu);
            const bool held = atOnce == end && middle == end && ticked == 0u && (! on || end != before);
            if (! held)
            {
                std::cout << "  wash \"" << row.name << (on ? "\" on" : "\" off") << ": first frame at its end " << (atOnce == end) << ", middle frame "
                          << (middle == end) << ", ticks " << ticked << ", changed " << (end != before) << '\n';
                ++failed;
            }
        }
    }
    std::cout << "High Contrast washes: " << rows << " rows, " << failed << " changes failed\n";
    return failed == 0u && rows >= 30u;
}

// The rows whose travel carries colors: the travel is part way in the middle frame, no color is.
inline bool TestTravelsCarryEndColors(GraphicsFixture& gpu)
{
    size_t rows   = 0u;
    size_t failed = 0u;
    for (const Row& row : kRows)
    {
        const bool indicator = std::string_view(row.name) == "PageIndicator selected dot";
        if (! row.checkedColorsFade && ! indicator)
            continue;
        ++rows;
        Row themed   = row;
        themed.theme = CatalogTheme::HighContrast;
        Scene scene;
        Build(scene, themed, gpu);
        for (const bool on : {true, false})
        {
            const auto before = Capture(scene, gpu);
            themed.apply(scene, on);
            const auto first = Capture(scene, gpu);
            Step(scene, 16u);
            Step(scene, 48u);
            const auto middle = Capture(scene, gpu);
            Settle(scene, 1'000u);
            const auto end         = Capture(scene, gpu);
            const size_t firstOdd  = FlatColorsNotIn(first, end, gpu.width);
            const size_t middleOdd = FlatColorsNotIn(middle, end, gpu.width);
            if (firstOdd != 0u || middleOdd != 0u || middle == end || middle == before)
            {
                std::cout << "  travel \"" << row.name << (on ? "\" on" : "\" off") << ": colors not of its end: first frame " << firstOdd << ", middle frame "
                          << middleOdd << ", moving " << (middle != end && middle != before) << '\n';
                ++failed;
            }
        }
    }
    std::cout << "High Contrast travels: " << rows << " rows, " << failed << " changes failed\n";
    return failed == 0u && rows == 5u;
}

// High Contrast arriving while colors are in flight: the paint before the next tick shows their end, no size goes back, and
// that tick lands them.
inline bool TestThemeTurn(GraphicsFixture& gpu, bool checked, bool reduce)
{
    size_t failed = 0u;
    size_t rows   = 0u;
    for (const Row& row : kRows)
    {
        if (row.theme != CatalogTheme::Light || row.loops || row.landsInHighContrast || row.apply == &SortColumn || row.checkedColorsFade != checked ||
            (! checked && (row.token != MotionToken::SpringMicro || row.firstFrameShowsPopup)))
            continue;
        ++rows;
        Scene scene;
        Build(scene, row, gpu);
        if (reduce)
        {
            SetReducedMotion(scene, true, DxUi::MotionMode::Reduce);
            Settle(scene, 1'000u);
        }
        row.apply(scene, true);
        Step(scene, 16u);
        Step(scene, 32u);
        scene.theme = CatalogTheme::HighContrast;
        SetReducedMotion(scene, reduce, DxUi::MotionMode::Reduce);
        const auto turned = Capture(scene, gpu);
        Step(scene, 16u);
        Step(scene, 16u);
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        Step(scene, 16u);
        const uint64_t ticked = DxUi::Detail::Work().frame.tickCalls - ticks;
        Settle(scene, 1'000u);
        const auto end     = Capture(scene, gpu);
        const bool travels = checked && ! reduce;
        const bool held    = travels ? FlatColorsNotIn(turned, end, gpu.width) == 0u : turned == end && ticked == 0u;
        if (! held)
        {
            std::cout << "  theme turn \"" << row.name << "\": the frame before the tick at its end " << (turned == end) << ", colors not of its end "
                      << FlatColorsNotIn(turned, end, gpu.width) << ", ticks after the landing " << ticked << '\n';
            ++failed;
        }
    }
    std::cout << "High Contrast arriving in flight (" << (checked ? "checked" : "washes") << (reduce ? ", Reduce" : "") << "): " << rows << " rows, " << failed
              << " failed\n";
    return failed == 0u && rows >= (checked ? 4u : 15u);
}

// A whole picture still fades: a control's opacity is part way in the middle frame.
inline bool TestPicturesFade(GraphicsFixture& gpu)
{
    Scene scene;
    Build(scene, Row{"Button opacity", MotionToken::CurveFade, Make<DxUi::Button>, None, nullptr, 1u, CatalogTheme::HighContrast}, gpu);
    const auto before = Capture(scene, gpu);
    scene.control->SetOpacity(0.25f, DxUi::PropertyMotion::CurveFade);
    Step(scene, 16u);
    Step(scene, 48u);
    const auto middle = Capture(scene, gpu);
    Settle(scene, 1'000u);
    const auto end = Capture(scene, gpu);
    return middle != before && middle != end && before != end;
}

// The tooltip's fade and a page change's cross-fade are whole pictures too: each is part way in the middle frame, in full motion.
inline bool TestTooltipAndPageFade(GraphicsFixture& gpu)
{
    const auto partWay = [&gpu](Scene& scene, auto&& change, const char* what)
    {
        const auto before = Capture(scene, gpu);
        change();
        Step(scene, 16u);
        Step(scene, 48u);
        const auto middle = Capture(scene, gpu);
        Settle(scene, 1'000u);
        const auto end       = Capture(scene, gpu);
        const size_t between = FlatColorsNotIn(middle, end, gpu.width);
        const bool held      = middle != before && middle != end && before != end && between != 0u;
        if (! held)
            std::cout << "  picture \"" << what << "\": middle differs from its start " << (middle != before) << ", from its end " << (middle != end)
                      << ", colors in between " << between << '\n';
        return held;
    };
    Scene tip;
    Build(tip, Row{"Tooltip", MotionToken::CurveFade, Make<DxUi::Button>, None, nullptr, 1u, CatalogTheme::HighContrast}, gpu);
    bool held = partWay(tip, [&] { Check(tip.port->Controls().SetTooltip(L"Fading help", D2D1::Point2F(20.0f, 4.0f)), "High Contrast tooltip"); }, "tooltip");
    const auto page = [](const wchar_t* text, bool primary)
    {
        auto root          = std::make_unique<DxUi::Panel>();
        auto* const button = root->AddChild<DxUi::Button>(text);
        button->SetBounds(D2D1::RectF(10.0f, 10.0f, 170.0f, 46.0f));
        button->SetPrimary(primary);
        return root;
    };
    Scene pages;
    Build(pages,
          Row{"Page",
              MotionToken::CurvePage,
              [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::PageHost>(); },
              None,
              nullptr,
              1u,
              CatalogTheme::HighContrast},
          gpu);
    As<DxUi::PageHost>(pages).SetPage(page(L"One", false));
    Settle(pages, 1'000u);
    held = partWay(pages, [&] { As<DxUi::PageHost>(pages).SetPage(page(L"Two", true)); }, "page change") && held;
    return held;
}

inline void RunAll(GraphicsFixture& gpu)
{
    const bool washes  = TestWashesLand(gpu);
    const bool turned  = TestThemeTurn(gpu, false, false);
    const bool travels = TestTravelsCarryEndColors(gpu);
    const bool checked = TestThemeTurn(gpu, true, false);
    const bool reduced = TestThemeTurn(gpu, true, true);
    Check(TestPicturesFade(gpu), "High Contrast: a whole picture still fades");
    Check(TestTooltipAndPageFade(gpu), "High Contrast: a tooltip and a page change still fade");
    Check(washes, "High Contrast: every state wash lands at once under full motion");
    Check(turned, "High Contrast arriving in flight: a wash is painted at its end and lands at the next tick");
    Check(travels, "High Contrast: a travel paints its colors at their end from its first frame");
    Check(checked && reduced, "High Contrast arriving in flight: the checked colors are painted at their end");
    std::cout << "PASS High Contrast shows no color between two system colors\n";
}
} // namespace HighContrastColorTests
