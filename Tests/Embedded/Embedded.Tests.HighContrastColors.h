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

// The motion probe installed for one scope.
struct StartRecorder final
{
    DxUi::Detail::MotionProbe probe{};
    DxUi::Detail::MotionProbe* previous            = DxUi::Detail::InstallMotionProbe(&probe);
    StartRecorder()                                = default;
    StartRecorder(const StartRecorder&)            = delete;
    StartRecorder& operator=(const StartRecorder&) = delete;
    StartRecorder(StartRecorder&&)                 = delete;
    StartRecorder& operator=(StartRecorder&&)      = delete;
    ~StartRecorder()
    {
        static_cast<void>(DxUi::Detail::InstallMotionProbe(previous));
    }

    // Whether `control` started exactly `count` travels, each its own and under `token`.
    [[nodiscard]] bool Travels(const DxUi::Control& control, size_t count, MotionToken token) const
    {
        if (probe.CountFor(control) != count)
            return false;
        for (size_t index = 0u; index < count; ++index)
        {
            const auto* const start = NthStartFor(probe, control, index);
            if (! start || start->token != token)
                return false;
        }
        return true;
    }
};

// The release of a press that checks its row's control: its travels start on spring.control with their colors at their end
// from the first frame, and the press wash lands with them.
[[nodiscard]] inline bool ReleaseStartsItsTravels(Scene& scene, const Row& themed, GraphicsFixture& gpu)
{
    StartRecorder record;
    themed.apply(scene, false);
    const size_t started = record.probe.CountFor(*scene.control);
    const size_t landed  = record.probe.CountFor(*scene.control, true);
    const bool own       = record.Travels(*scene.control, themed.releaseStarts, MotionToken::SpringControl);
    const auto first     = Capture(scene, gpu);
    Step(scene, 16u);
    Step(scene, 48u);
    const auto middle = Capture(scene, gpu);
    Settle(scene, 1'000u);
    const auto end         = Capture(scene, gpu);
    const size_t firstOdd  = FlatColorsNotIn(first, end, gpu.width);
    const size_t middleOdd = FlatColorsNotIn(middle, end, gpu.width);
    const bool held        = own && landed == themed.landings && firstOdd == 0u && middleOdd == 0u && first != end && middle != end;
    if (! held)
        std::cout << "  release \"" << themed.name << "\": " << started << " starts, not " << themed.releaseStarts << " on spring.control (" << own << "); "
                  << landed << " landings, not " << themed.landings << "; colors not of its end: first frame " << firstOdd << ", middle frame " << middleOdd
                  << "; travelling " << (middle != end) << '\n';
    return held;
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
            // A release that checks its control starts the check's travel, which moves here too, while the press wash lands.
            if (! on && row.releaseStarts != 0u)
            {
                if (! ReleaseStartsItsTravels(scene, themed, gpu))
                    ++failed;
                continue;
            }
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
            StartRecorder record;
            themed.apply(scene, on);
            if (! record.Travels(*scene.control, themed.starts, themed.token))
            {
                std::cout << "  travel \"" << row.name << (on ? "\" on" : "\" off") << ": " << record.probe.CountFor(*scene.control) << " starts, not "
                          << themed.starts << " of the control's own under its token\n";
                ++failed;
            }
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

// High Contrast leaving while a travel is in flight: the colors it carries follow its progress again. The frame after the turn
// and every later one hold the pixels of the same travel that ran in Light throughout, so its place is unbroken too.
inline bool TestThemeTurnAway(GraphicsFixture& gpu)
{
    size_t failed = 0u;
    size_t rows   = 0u;
    for (const Row& row : kRows)
    {
        if (! row.travelCarriesColors)
            continue;
        ++rows;
        Row themed   = row;
        themed.theme = CatalogTheme::HighContrast;
        Scene turning;
        Build(turning, themed, gpu);
        Scene light;
        Build(light, row, gpu);
        Scene contrast;
        Build(contrast, themed, gpu);
        themed.apply(contrast, true);
        Settle(contrast, 1'000u);
        const auto contrastEnd = Capture(contrast, gpu);
        themed.apply(turning, true);
        row.apply(light, true);
        for (const uint64_t ms : {16u, 32u})
        {
            Step(turning, ms);
            Step(light, ms);
        }
        const size_t oddBefore = FlatColorsNotIn(Capture(turning, gpu), contrastEnd, gpu.width);
        StartRecorder record;
        turning.theme = CatalogTheme::Light;
        SetReducedMotion(turning, false);
        const auto turned          = Capture(turning, gpu);
        const auto lightMiddle     = Capture(light, gpu);
        const size_t startedAtTurn = record.probe.CountFor(*turning.control);
        bool unbroken              = turned == lightMiddle;
        for (size_t frame = 0u; frame < 2u; ++frame)
        {
            Step(turning, 16u);
            Step(light, 16u);
            unbroken = Capture(turning, gpu) == Capture(light, gpu) && unbroken;
        }
        Settle(turning, 1'000u);
        Settle(light, 1'000u);
        const auto lightEnd  = Capture(light, gpu);
        unbroken             = Capture(turning, gpu) == lightEnd && unbroken;
        const size_t between = FlatColorsNotIn(turned, lightEnd, gpu.width);
        const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
        for (size_t frame = 0u; frame < 10u; ++frame)
            Step(turning, 16u);
        const uint64_t ticked = DxUi::Detail::Work().frame.tickCalls - ticks;
        if (oddBefore != 0u || ! unbroken || between == 0u || startedAtTurn != 0u || ticked != 0u)
        {
            std::cout << "  theme turn away \"" << row.name << "\": colors not of its end before the turn " << oddBefore << ", the travel as in Light "
                      << unbroken << ", colors in between after the turn " << between << ", starts at the turn " << startedAtTurn
                      << ", ticks after the landing " << ticked << '\n';
            ++failed;
        }
    }
    std::cout << "High Contrast leaving in flight: " << rows << " rows, " << failed << " failed\n";
    return failed == 0u && rows == 5u;
}

// A wash that lands at once still declares its repaint, as under full motion in Light: one hover, one press and its release
// over a Toggle each paint on the next frame, which nothing else asks for.
inline bool TestWashesDeclareTheirRepaint(GraphicsFixture& gpu)
{
    size_t unpainted = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::HighContrast})
    {
        Scene scene;
        Build(scene, Row{"Toggle repaint", MotionToken::SpringMicro, Make<DxUi::Toggle>, None, nullptr, 1u, theme}, gpu);
        const auto change = [&](const char* what, auto&& apply)
        {
            const DxUi::Detail::WorkCounterScope counted;
            apply();
            Step(scene, 16u);
            if (counted.Delta().frame.pixelsPainted == 0u)
            {
                std::cout << "  repaint in theme " << static_cast<int>(theme) << ": the " << what << " painted nothing\n";
                ++unpainted;
            }
            Settle(scene, 1'000u);
        };
        change("hover", [&] { Hover(scene, true); });
        change("press", [&] { Press(scene, true); });
        change("release", [&] { Press(scene, false); });
    }
    return unpainted == 0u;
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

// A field's border as painted: the text color whole under the pointer, the focus color with the focus, its own at rest. One
// pixel of the straight part of its top edge and one of its left edge, at 100 and 150%, where the field lies on whole device
// pixels. The palette's three colors have full or empty channels, so the frame holds them exactly.
inline bool TestFieldBordersArePainted(GraphicsFixture& gpu)
{
    enum class Look : uint8_t
    {
        Rest,
        Hovered,
        Focused,
    };
    struct Field
    {
        const char* name;
        DxUi::Control* (*make)(DxUi::Panel&);
    };
    const Field fields[]{
        {"TextField", [](DxUi::Panel& parent) -> DxUi::Control* { return parent.AddChild<DxUi::TextField>(); }},
        {"Window ComboBox",
         [](DxUi::Panel& parent) -> DxUi::Control*
    {
        auto* const box = parent.AddChild<DxUi::ComboBox>();
        box->SetVariant(DxUi::ComboBoxVariant::Window);
        return box;
    }},
    };
    DxUi::ThemePalette theme = MakeCatalogTheme(CatalogTheme::HighContrast, false);
    theme.windowBackground   = D2D1::ColorF(1.0f, 1.0f, 1.0f);
    theme.inputFill          = D2D1::ColorF(0.0f, 0.0f, 0.0f);
    theme.text               = D2D1::ColorF(0.0f, 1.0f, 1.0f);
    theme.inputBorder        = D2D1::ColorF(1.0f, 0.0f, 1.0f);
    theme.focusStroke        = D2D1::ColorF(1.0f, 1.0f, 0.0f);
    const auto channel       = [](float value) { return static_cast<uint32_t>(std::lround(value * 255.0f)); };
    const auto packed        = [&channel](const D2D1_COLOR_F& color) { return channel(color.r) << 16u | channel(color.g) << 8u | channel(color.b); };
    size_t failed            = 0u;
    for (const float dpi : {96.0f, 144.0f})
        for (const Field& field : fields)
            for (const Look look : {Look::Rest, Look::Hovered, Look::Focused})
            {
                const float scale = dpi / 96.0f;
                const UINT width  = static_cast<UINT>(std::lround(240.0f * scale));
                const UINT height = static_cast<UINT>(std::lround(80.0f * scale));
                DxUi::EmbeddedHost view;
                std::shared_ptr<DxUi::GraphicsDevice> graphics;
                Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "field border graphics");
                Hr(view.Attach(std::move(graphics), StoppedTestClock()), "field border attach");
                view.Controls().SetTheme(theme);
                auto root = std::make_unique<DxUi::Panel>();
                root->SetBounds(D2D1::RectF(0.0f, 0.0f, 240.0f, 80.0f));
                DxUi::Control* const control = field.make(*root);
                control->SetBounds(D2D1::RectF(20.0f, 20.0f, 220.0f, 52.0f));
                view.Controls().SetRoot(std::move(root));
                uint64_t clockMs  = 1'000'000u;
                const auto settle = [&]
                {
                    for (int frame = 0; frame < 30; ++frame)
                    {
                        static_cast<void>(view.AdvanceAnimation(clockMs += 16u));
                        Hr(view.Prepare(width, height, dpi), "field border frame");
                    }
                };
                settle();
                if (look == Look::Hovered)
                    static_cast<void>(view.DispatchPointer({DxUi::PointerAction::Move, 100.0f * scale, 36.0f * scale}));
                if (look == Look::Focused)
                    view.Controls().SetFocusControl(control, false);
                settle();
                Check(control->IsHovered() == (look == Look::Hovered) && control->HasFocus() == (look == Look::Focused), "field border: the field's state");
                DxUi::WindowHostBitmapCapture surface;
                Hr(view.DebugReadSurfaceForTest(surface), "field border surface read");
                Check(surface.widthPx == width && surface.heightPx == height, "field border: the surface has the view's size");
                const auto pixel = [&](float xDip, float yDip)
                {
                    const size_t at = (static_cast<size_t>(std::lround(yDip * scale)) * width + static_cast<size_t>(std::lround(xDip * scale))) * 4u;
                    return static_cast<uint32_t>(surface.bgraPixels[at + 2u]) << 16u | static_cast<uint32_t>(surface.bgraPixels[at + 1u]) << 8u |
                           static_cast<uint32_t>(surface.bgraPixels[at]);
                };
                const uint32_t expected = packed(look == Look::Hovered ? theme.text : look == Look::Focused ? theme.focusStroke : theme.inputBorder);
                const uint32_t top      = pixel(100.0f, 20.0f);
                const uint32_t left     = pixel(20.0f, 36.0f);
                const char* const state = look == Look::Hovered ? "hovered" : look == Look::Focused ? "focused" : "at rest";
                std::cout << std::format(
                    "  field border, {} {} at {} DPI: top {:06x}, left {:06x}, expected {:06x}\n", field.name, state, dpi, top, left, expected);
                failed += top == expected && left == expected ? 0u : 1u;
                view.Controls().SetRoot({});
            }
    return failed == 0u;
}

inline void RunAll(GraphicsFixture& gpu)
{
    Check(TestFieldBordersArePainted(gpu),
          "High Contrast: a field's border is painted in the text color hovered, in the focus color focused, in its own at rest");
    const bool washes  = TestWashesLand(gpu);
    const bool turned  = TestThemeTurn(gpu, false, false);
    const bool travels = TestTravelsCarryEndColors(gpu);
    const bool checked = TestThemeTurn(gpu, true, false);
    const bool reduced = TestThemeTurn(gpu, true, true);
    const bool away    = TestThemeTurnAway(gpu);
    const bool declare = TestWashesDeclareTheirRepaint(gpu);
    Check(TestPicturesFade(gpu), "High Contrast: a whole picture still fades");
    Check(TestTooltipAndPageFade(gpu), "High Contrast: a tooltip and a page change still fade");
    Check(washes, "High Contrast: every state wash lands at once under full motion");
    Check(turned, "High Contrast arriving in flight: a wash is painted at its end and lands at the next tick");
    Check(travels, "High Contrast: a travel paints its colors at their end from its first frame");
    Check(checked && reduced, "High Contrast arriving in flight: the checked colors are painted at their end");
    Check(away, "High Contrast leaving in flight: a travel gets its colors back for the rest of it");
    Check(declare, "High Contrast: a wash that lands declares its repaint");
    std::cout << "PASS High Contrast shows no color between two system colors\n";
}
} // namespace HighContrastColorTests
