#pragma once
// The TagPicker's frame motion (plan item W5.4; Specs/UI/UI_ControlsAndLayout.md, "TagPicker frame") on the embedded host,
// WARP, the clock driven by the test. Included once from Embedded.Tests.Embedded.cpp after the Expander tests; uses Check, Hr,
// StoppedTestClock, AnimationRequested and the frame verifier from there. The Embedded suite runs it, and alone with
// --test-tagpicker-frame <name|all>.
//
// The scene: a TagPicker of 320 x 64 DIP at (8, 8) on a view of 480 x 240 (its list opens below it), options "One", "Two" and
// "Three", with no tag or with the tags "One" and "Two". Its inner box is the application's (editable); a caret blink of a
// minute keeps the focused caret still.
#include "Controls/DxUi.AnimatedAssignment.h"
#include "Controls/DxUi.Internal.h"
#include "Support.Tests.ControlMotionRows.h"
#include "Support.Tests.FrameVerifier.h"
#include "Support/WorkCounters.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace TagPickerFrameTests
{
using ControlMotionCatalog::CatalogTheme;
using ControlMotionCatalog::MakeCatalogTheme;

constexpr D2D1_RECT_F kPickerBounds{8.0f, 8.0f, 328.0f, 72.0f};
constexpr UINT kViewWidth  = 480u;
constexpr UINT kViewHeight = 240u;
// A point on the frame's padding above the inner box (the picker itself is hovered there), and one outside the picker.
constexpr D2D1_POINT_2F kPadding{100.0f, 16.0f};
constexpr D2D1_POINT_2F kOutside{420.0f, 220.0f};
// The frame's paint extent: its bounds and the library's paint reach (3 DIP), a device pixel more on each side for rounding.
constexpr uint64_t kFrameBoundPixels = uint64_t(320u + 8u) * (64u + 8u);

[[nodiscard]] inline const char* ThemeName(CatalogTheme theme) noexcept
{
    return theme == CatalogTheme::Light ? "Light" : (theme == CatalogTheme::Dark ? "Dark" : "High Contrast");
}

struct PickerView
{
    GraphicsFixture& gpu;
    DxUi::EmbeddedHost view;
    DxUi::Panel* root       = nullptr;
    DxUi::TagPicker* picker = nullptr;
    DxUi::ComboBox* box     = nullptr;
    CatalogTheme theme      = CatalogTheme::Light;
    uint64_t clockMs        = 1'000'000u;
    size_t callbacks        = 0u;

    PickerView(GraphicsFixture& device, CatalogTheme kind, bool tags, bool reducedMotion = false, bool paint = true, DxUi::EmbeddedCallbacks requests = {})
        : gpu(device),
          theme(kind)
    {
        std::shared_ptr<DxUi::GraphicsDevice> graphics;
        Hr(DxUi::GraphicsDevice::Create(gpu.device.get(), graphics), "W5.4 TagPicker graphics");
        Hr(view.Attach(std::move(graphics), StoppedTestClock(requests)), "W5.4 TagPicker attach");
        view.Controls().SetTheme(MakeCatalogTheme(theme, reducedMotion));
        view.Controls().DebugSetCaretBlinkSettingsForTest(DxUi::ControlHost::CaretBlinkSettingsForTest{60'000u, 0u});
        auto owned = std::make_unique<DxUi::Panel>();
        root       = owned.get();
        picker     = root->AddChild<DxUi::TagPicker>();
        picker->SetOptions(L"All", {L"One", L"Two", L"Three"});
        if (tags)
            picker->SetSelectedValues({L"One", L"Two"});
        picker->SetOnSelectionChanged([this](std::span<const std::wstring>) { ++callbacks; });
        picker->SetBounds(kPickerBounds);
        box = picker->DebugGetEmbeddedCombo();
        view.Controls().SetRoot(std::move(owned));
        if (! paint)
            return;
        Frame();
        Settle();
    }
    PickerView(const PickerView&)            = delete;
    PickerView& operator=(const PickerView&) = delete;
    PickerView(PickerView&&)                 = delete;
    PickerView& operator=(PickerView&&)      = delete;
    ~PickerView()
    {
        view.Controls().SetRoot({});
    }

    void Frame()
    {
        static_cast<void>(view.AdvanceAnimation(clockMs += 16u));
        Hr(view.Prepare(kViewWidth, kViewHeight, 96.0f), "W5.4 TagPicker frame");
    }
    // Frames at 60 Hz until nothing is scheduled for the picker or its box (at most two seconds).
    void Settle()
    {
        for (int frame = 0; frame < 120 && (Holds(picker) || Holds(box)); ++frame)
            Frame();
        Frame();
    }
    [[nodiscard]] bool Holds(const DxUi::Control* control)
    {
        return view.Controls().DebugScheduleHoldsControlForTest(control);
    }
    [[nodiscard]] bool Continuous() const noexcept
    {
        return view.GetAnimationRequest().kind == DxUi::EmbeddedAnimationRequest::Kind::Continuous;
    }
    void PointAt(D2D1_POINT_2F at)
    {
        static_cast<void>(view.DispatchPointer({DxUi::PointerAction::Move, at.x, at.y}));
    }
    [[nodiscard]] D2D1_POINT_2F Centre(const D2D1_RECT_F& rect) const noexcept
    {
        return D2D1::Point2F((rect.left + rect.right) * 0.5f, (rect.top + rect.bottom) * 0.5f);
    }
    // The inner box focused, shown as keyboard focus (a key sets the view's keyboard modality); or no focus.
    void FocusBox(bool on)
    {
        view.Controls().SetFocusControl(on ? box : nullptr, false);
        if (on)
        {
            static_cast<void>(view.DispatchKey(VK_SHIFT, true));
            static_cast<void>(view.DispatchKey(VK_SHIFT, false));
        }
    }
    // The view's picture, painted whole (the probe installed on this thread, if any, freezes what it paints); `whole` false
    // paints only what the view was asked to.
    [[nodiscard]] std::vector<uint8_t> Capture(bool whole = true)
    {
        if (whole)
            view.MarkDirty();
        Hr(view.Prepare(kViewWidth, kViewHeight, 96.0f), "W5.4 TagPicker capture prepare");
        gpu.Bind();
        Hr(view.Composite(gpu.context.get(), D3D11_VIEWPORT{0.0f, 0.0f, static_cast<float>(kViewWidth), static_cast<float>(kViewHeight), 0.0f, 1.0f}),
           "W5.4 TagPicker composite");
        std::vector<uint8_t> pixels;
        Hr(gpu.Read(pixels), "W5.4 TagPicker read");
        return pixels;
    }
    [[nodiscard]] uint32_t Pixel(const std::vector<uint8_t>& pixels, uint32_t x, uint32_t y) const noexcept
    {
        const size_t at = (size_t(y) * gpu.width + x) * 4u;
        return uint32_t(pixels[at]) | (uint32_t(pixels[at + 1u]) << 8u) | (uint32_t(pixels[at + 2u]) << 16u) | (uint32_t(pixels[at + 3u]) << 24u);
    }
    // FNV-1a over the frame's paint extent (the picker and 3 DIP around it).
    [[nodiscard]] uint64_t Hash(const std::vector<uint8_t>& pixels) const noexcept
    {
        uint64_t hash = 1469598103934665603ull;
        for (uint32_t y = 5u; y < 75u; ++y)
            for (uint32_t x = 5u; x < 331u; ++x)
            {
                hash ^= Pixel(pixels, x, y);
                hash *= 1099511628211ull;
            }
        return hash;
    }
};

// Installs a motion probe for the scope.
struct ProbeScope
{
    DxUi::Detail::MotionProbe probe;
    DxUi::Detail::MotionProbe* previous      = DxUi::Detail::InstallMotionProbe(&probe);
    ProbeScope()                             = default;
    ProbeScope(const ProbeScope&)            = delete;
    ProbeScope& operator=(const ProbeScope&) = delete;
    ProbeScope(ProbeScope&&)                 = delete;
    ProbeScope& operator=(ProbeScope&&)      = delete;
    ~ProbeScope()
    {
        DxUi::Detail::InstallMotionProbe(previous);
    }
};

// Point 1: the frame at rest, in Light, Dark and High Contrast, with and without tags, enabled and disabled, at rest, hovered
// (the pointer on its padding) and with the inner box focused. Each picture's hash is printed: the same lines on the code
// before the frame moved are the comparison (the logs of both are kept with the item).
inline void TestFrameAtRestPixels(GraphicsFixture& gpu)
{
    std::cout << "  [W5.4 size] sizeof(TagPicker) " << sizeof(DxUi::TagPicker) << ", sizeof(ComboBox) " << sizeof(DxUi::ComboBox) << '\n';
    size_t pictures = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::Dark, CatalogTheme::HighContrast})
        for (const bool tags : {false, true})
            for (const bool enabled : {true, false})
                for (const int state : {0, 1, 2})
                {
                    PickerView scene(gpu, theme, tags);
                    if (! enabled)
                        scene.picker->SetEnabled(false);
                    if (state == 1)
                        scene.PointAt(kPadding);
                    if (state == 2)
                        scene.FocusBox(true);
                    scene.Settle();
                    const auto pixels = scene.Capture();
                    std::cout << "  [W5.4 rest] " << ThemeName(theme) << (tags ? " tags" : " no tags") << (enabled ? " enabled " : " disabled ")
                              << (state == 0 ? "rest" : (state == 1 ? "hovered" : "focused")) << ": " << std::hex << scene.Hash(pixels) << std::dec << '\n';
                    Check(! scene.Continuous(), "W5.4: a TagPicker at rest asks for no frame");
                    ++pictures;
                }
    std::cout << "PASS the TagPicker frame at rest: " << pictures << " pictures hashed (compared with the code before the frame moved)\n";
}

// The frame half way at the frozen half (MotionProbe::frozenProgress 0.5 on the frame after the change), for the hover (the
// pointer onto the padding and away) and the inner box's focus, in and out, in Light and Dark: the frame's border, and its fill
// where the change moves it, differ from both resting looks (a snap draws the look after the change).
inline void TestFrameHalfWay(GraphicsFixture& gpu)
{
    size_t failures = 0u;
    for (const CatalogTheme theme : {CatalogTheme::Light, CatalogTheme::Dark})
        for (const bool focus : {false, true})
            for (const bool on : {true, false})
            {
                PickerView scene(gpu, theme, false);
                const auto apply = [&](bool state)
                {
                    if (focus)
                        scene.FocusBox(state);
                    else
                        scene.PointAt(state ? kPadding : kOutside);
                };
                if (! on)
                {
                    apply(true);
                    scene.Settle();
                }
                const auto before = scene.Capture();
                ProbeScope probe;
                apply(on);
                scene.Frame();
                // A hover leaving the picker is the frame's at its next tick: one more frame starts it.
                if (! focus && ! on)
                    scene.Frame();
                probe.probe.frozenProgress = 0.5f;
                const auto half            = scene.Capture();
                probe.probe.frozenProgress = -1.0f;
                scene.Settle();
                const auto after = scene.Capture();
                // The border: the column of the frame's left edge (at mid height) where the two resting looks differ most.
                uint32_t borderX = 0u;
                int widest       = -1;
                for (uint32_t x = 6u; x <= 12u; ++x)
                {
                    const uint32_t a = scene.Pixel(before, x, 40u), b = scene.Pixel(after, x, 40u);
                    int difference = 0;
                    for (uint32_t shift = 0u; shift < 24u; shift += 8u)
                        difference += std::abs(int((a >> shift) & 0xFFu) - int((b >> shift) & 0xFFu));
                    if (difference > widest)
                    {
                        widest  = difference;
                        borderX = x;
                    }
                }
                const uint32_t borderBefore = scene.Pixel(before, borderX, 40u), borderHalf = scene.Pixel(half, borderX, 40u),
                               borderAfter = scene.Pixel(after, borderX, 40u);
                const uint32_t fillBefore = scene.Pixel(before, uint32_t(kPadding.x), 14u), fillHalf = scene.Pixel(half, uint32_t(kPadding.x), 14u),
                               fillAfter   = scene.Pixel(after, uint32_t(kPadding.x), 14u);
                const bool borderMoves     = borderBefore != borderAfter && borderHalf != borderBefore && borderHalf != borderAfter;
                const bool fillMoves       = fillBefore == fillAfter || (fillHalf != fillBefore && fillHalf != fillAfter);
                const DxUi::Control& mover = focus ? static_cast<const DxUi::Control&>(*scene.box) : *scene.picker;
                const size_t starts        = probe.probe.CountFor(mover);
                std::cout << "  [W5.4 half] " << ThemeName(theme) << ' ' << (focus ? "focus" : "hover") << (on ? " in" : " out") << ": border x " << borderX
                          << std::hex << " before " << borderBefore << " half " << borderHalf << " after " << borderAfter << ", fill before " << fillBefore
                          << " half " << fillHalf << " after " << fillAfter << std::dec << ", starts " << starts << " (picker "
                          << probe.probe.CountFor(*scene.picker) << ")\n";
                if (! borderMoves || ! fillMoves || starts != 1u || (focus && probe.probe.CountFor(*scene.picker) != 0u))
                    ++failures;
            }
    Check(failures == 0u,
          "W5.4: the TagPicker's frame is half way between its looks at the frozen half for hover and focus, in and out, in Light and Dark "
          "(one start: the picker's hover, the box's own focus)");
    std::cout << "PASS the TagPicker frame half way for hover and focus in Light and Dark\n";
}

// The pointer from a tag onto the inner box and back (the union stays hovered): no start and no landing of the frame, and no
// frame of the frame's own: the frame of the change repaints what the host repaints for any hover change below the picker (the
// picker's extent), and each later frame at most the box's own hover motion (its bounds and reach), never the picker's.
inline void TestTagToBoxStartsNothing(GraphicsFixture& gpu)
{
    PickerView scene(gpu, CatalogTheme::Light, true);
    const D2D1_POINT_2F tag   = scene.Centre(scene.picker->DebugGetDisplayTagRect(0u));
    const D2D1_RECT_F input   = scene.picker->DebugGetInputRect();
    const D2D1_POINT_2F onBox = scene.Centre(input);
    const uint64_t boxBound   = uint64_t(input.right - input.left + 8.0f) * uint64_t(input.bottom - input.top + 8.0f);
    scene.PointAt(tag);
    scene.Settle();
    Check(scene.picker->IsHovered(), "W5.4: the pointer on a tag hovers the picker");
    ProbeScope probe;
    size_t wider = 0u;
    for (const bool toBox : {true, false})
    {
        scene.PointAt(toBox ? onBox : tag);
        Check(toBox ? scene.box->IsHovered() : scene.picker->IsHovered(), "W5.4: the pointer moved within the picker");
        uint64_t changeFrame = 0u, laterMost = 0u;
        for (int frame = 0; frame < 20; ++frame)
        {
            const DxUi::Detail::WorkCounterScope counted;
            scene.Frame();
            const auto delta = counted.Delta().frame;
            if (frame == 0)
                changeFrame = delta.pixelsPainted;
            else
                laterMost = (std::max)(laterMost, delta.pixelsPainted);
            wider += frame > 0 && (delta.paintRegionFull != 0u || delta.pixelsPainted > boxBound) ? 1u : 0u;
        }
        std::cout << "  [W5.4 tag/box] pointer " << (toBox ? "tag -> box" : "box -> tag") << ": the change's frame " << changeFrame
                  << " pixels (the host's hover repaint), later frames at most " << laterMost << " pixels (the box's own motion bound " << boxBound << ")\n";
    }
    Check(probe.probe.CountFor(*scene.picker) == 0u && probe.probe.CountFor(*scene.picker, true) == 0u,
          "W5.4: the pointer from a tag onto the inner box and back starts and lands nothing of the frame");
    Check(wider == 0u, "W5.4: no later frame of that move repaints more than the inner box's own hover motion");
    std::cout << "PASS the pointer from a tag onto the inner box and back starts nothing of the frame\n";
}

// Each frame of the frame's hover motion repaints the picker's extent in one rectangle, never the view; with the inner box's
// list open the hover lands at once (a frame of its motion would repaint the whole view) and nothing is repainted after; every
// region frame equals a whole paint of the same instant (the frame verifier); once it lands, 0 ticks and the block released. Then the pointer from outside
// straight onto the inner box: the frames each repaints, and the frame at which the frame's own motion starts (its inner box's hover reaches it at the paint
// the host gives the change).
inline void TestFrameMotionRepaints(GraphicsFixture& gpu)
{
    const FrameVerifier::Totals verifiedBefore = FrameVerifier::Read();
    for (const bool open : {false, true})
    {
        PickerView scene(gpu, CatalogTheme::Light, false);
        scene.PointAt(kOutside);
        if (open)
        {
            scene.FocusBox(true);
            static_cast<void>(scene.view.DispatchKey(VK_F4, true));
            static_cast<void>(scene.view.DispatchKey(VK_F4, false));
            Check(scene.box->IsPopupOpen(), "W5.4: F4 opens the inner box's list");
        }
        scene.Settle();
        {
            const DxUi::Detail::WorkCounterScope quiet;
            scene.Frame();
            const auto delta = quiet.Delta().frame;
            std::cout << "  [W5.4 frames] list " << (open ? "open" : "closed") << ", a frame at rest: " << delta.pixelsPainted << " pixels, whole "
                      << delta.paintRegionFull << ", ticks " << delta.tickCalls << '\n';
        }
        ProbeScope probe;
        scene.PointAt(kPadding);
        Check(scene.picker->IsHovered(), "W5.4: the pointer on the padding hovers the picker");
        {
            const DxUi::Detail::WorkCounterScope first;
            scene.Frame();
            const auto delta = first.Delta().frame;
            std::cout << "  [W5.4 frames] hover, list " << (open ? "open" : "closed") << ", the change's frame: " << delta.paintRegionRects << " rectangle(s), "
                      << delta.pixelsPainted << " pixels, whole " << delta.paintRegionFull << '\n';
        }
        if (open)
        {
            // With the list open the frame's region meets the open list, which makes a region frame whole: the hover lands (one
            // landing, no start) and the frames after the change repaint nothing.
            const DxUi::Detail::WorkCounterScope after;
            for (int frame = 0; frame < 8; ++frame)
                scene.Frame();
            const auto delta = after.Delta().frame;
            std::cout << "  [W5.4 frames] hover, list open: starts " << probe.probe.CountFor(*scene.picker) << ", landings "
                      << probe.probe.CountFor(*scene.picker, true) << ", the next 8 frames " << delta.pixelsPainted << " pixels, ticks " << delta.tickCalls
                      << '\n';
            Check(probe.probe.CountFor(*scene.picker) == 0u && probe.probe.CountFor(*scene.picker, true) == 1u && delta.pixelsPainted == 0u &&
                      delta.tickCalls <= 1u && scene.box->IsPopupOpen() && ! scene.Continuous(),
                  "W5.4: with the inner box's list open the frame's hover lands at once and repaints nothing after");
            continue;
        }
        const DxUi::Detail::MotionProbe::Start* const started = probe.probe.FirstFor(*scene.picker);
        Check(started && started->scalar, "W5.4: the hover starts the frame's motion");
        const DxUi::Detail::WorkCounterScope later;
        scene.Frame();
        const auto frame = later.Delta().frame;
        std::cout << "  [W5.4 frames] hover motion, list closed, a later frame: " << frame.paintRegionRects << " rectangle(s), " << frame.pixelsPainted
                  << " pixels (the picker is 320x64, the bound " << kFrameBoundPixels << "), whole " << frame.paintRegionFull << '\n';
        Check(frame.paintRegionFull == 0u && frame.paintRegionRects == 1u && frame.pixelsPainted != 0u && frame.pixelsPainted <= kFrameBoundPixels,
              "W5.4: a frame of the TagPicker's hover motion repaints the picker's extent in one rectangle");
        for (int settle = 0; settle < 60 && started && started->scalar && ! started->scalar->IsAtRest(); ++settle)
            scene.Frame();
        scene.Frame(); // the landing frame, then the block's release
        scene.Frame();
        Check(! started || ! started->scalar, "W5.4: the picker releases its motion block once its hover has landed");
        const DxUi::Detail::WorkCounterScope rest;
        for (int quiet = 0; quiet < 8; ++quiet)
            scene.Frame();
        Check(rest.Delta().frame.tickCalls == 0u, "W5.4: nothing is ticked after the frame's hover has landed");
        Check(! scene.Continuous(), "W5.4: the landed frame asks for no frame");
    }
    {
        // The pointer from outside straight onto the inner box: the picker is not told; the box's hover change repaints the
        // picker (it paints its inner box's hover), whose paint takes the change up at its next tick.
        PickerView scene(gpu, CatalogTheme::Light, false);
        scene.PointAt(kOutside);
        scene.Settle();
        ProbeScope probe;
        scene.PointAt(scene.Centre(scene.picker->DebugGetInputRect()));
        Check(scene.box->IsHovered() && ! scene.picker->IsHovered(), "W5.4: the pointer straight onto the inner box hovers the box alone");
        int startFrame = -1;
        std::cout << "  [W5.4 frames] pointer straight onto the inner box, pixels per frame:";
        for (int frame = 0; frame < 18; ++frame)
        {
            const DxUi::Detail::WorkCounterScope counted;
            scene.Frame();
            const auto delta = counted.Delta().frame;
            if (startFrame < 0 && probe.probe.CountFor(*scene.picker) != 0u)
                startFrame = frame;
            std::cout << ' ' << delta.pixelsPainted << (delta.paintRegionFull != 0u ? "(whole)" : "") << '/' << delta.paintRegionRects;
        }
        std::cout << "\n  [W5.4 frames] the frame's own hover starts at frame " << startFrame
                  << " after the box's hover change (0: the frame of the change itself)\n";
        Check(startFrame == 1, "W5.4: the inner box's own hover change starts the frame's motion one frame late, at the picker's next tick");
    }
    const FrameVerifier::Totals verifiedAfter = FrameVerifier::Read();
    std::cout << "  [W5.4 frames] verifier: " << (verifiedAfter.verified - verifiedBefore.verified) << " frame(s) verified, "
              << (verifiedAfter.mismatches - verifiedBefore.mismatches) << " mismatch(es)\n";
    Check(verifiedAfter.mismatches == verifiedBefore.mismatches, "W5.4: every region frame of the TagPicker equals a whole paint");
    std::cout << "PASS the TagPicker frame's frames repaint the picker alone, then nothing\n";
}

// After an action, frames until two seconds have passed: the picker is ticked at most `ticks` times and asks for no frame.
// A hidden picker's request asked before it was hidden is held by the host and served once it is shown (`held`: the library's
// stated cost, MotionScheduleAccess::RequestOnce).
inline void RequireQuietAfter(PickerView& scene, size_t ticks, const char* what, bool held = false)
{
    const DxUi::Detail::WorkCounterScope counted;
    for (int frame = 0; frame < 120; ++frame)
        scene.Frame();
    const uint64_t ticked = counted.Delta().frame.tickCalls;
    const bool holds      = scene.Holds(scene.picker);
    std::cout << "  [W5.4 landing] " << what << ": " << ticked << " tick(s), continuous " << scene.Continuous() << ", scheduled " << holds << '\n';
    Check(ticked <= ticks && ! scene.Continuous() && (held || ! holds), what);
}

// The landings: reduced motion (also turned on in flight), High Contrast focus, before the first paint, hidden, disabled,
// detached, removed from a StackPanel with its layout transition on, on a TabControl page that leaves, and a reset of the host's
// interaction state with the picker or its box hovered or focused (no callback runs).
inline void TestFrameLandings(GraphicsFixture& gpu)
{
    {
        PickerView scene(gpu, CatalogTheme::Light, false, true);
        ProbeScope probe;
        scene.PointAt(kPadding);
        scene.FocusBox(true);
        Check(probe.probe.CountFor(*scene.picker) == 0u && probe.probe.CountFor(*scene.picker, true) == 1u && probe.probe.CountFor(*scene.box) == 0u,
              "W5.4: under reduced motion the frame's hover lands (one landing) and the box's focus starts nothing");
        RequireQuietAfter(scene, 1u, "reduced motion: hover and focus land");
    }
    {
        PickerView scene(gpu, CatalogTheme::Light, false);
        scene.PointAt(kPadding);
        scene.Frame();
        scene.view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::Light, true));
        RequireQuietAfter(scene, 2u, "reduced motion turned on in flight: the hover lands");
    }
    {
        PickerView scene(gpu, CatalogTheme::HighContrast, false);
        ProbeScope probe;
        scene.FocusBox(true);
        scene.Frame();
        Check(probe.probe.CountFor(*scene.box) == 0u && probe.probe.CountFor(*scene.picker) == 0u && ! scene.Holds(scene.picker),
              "W5.4: in High Contrast the box's focus lands at once and the picker asks for no frame");
        RequireQuietAfter(scene, 0u, "High Contrast focus lands");
    }
    {
        PickerView scene(gpu, CatalogTheme::Light, false, false, false);
        ProbeScope probe;
        scene.PointAt(kPadding);
        scene.FocusBox(true);
        scene.Frame();
        Check(probe.probe.CountFor(*scene.picker) == 0u && probe.probe.CountFor(*scene.box) == 0u, "W5.4: a hover and focus before the first paint land");
        RequireQuietAfter(scene, 2u, "before the first paint");
    }
    for (const int action : {0, 1, 2})
    {
        // A hover check asked (the pointer left the picker: resolved at its next tick), or the hover in flight; then hidden,
        // disabled or taken out before that tick.
        for (const bool inFlight : {false, true})
        {
            PickerView scene(gpu, CatalogTheme::Light, false);
            scene.PointAt(kPadding);
            if (inFlight)
                scene.Frame();
            else
            {
                scene.Settle();
                scene.PointAt(kOutside);
            }
            std::unique_ptr<DxUi::Control> taken;
            const char* what = "";
            switch (action)
            {
                case 0:
                    scene.picker->SetVisible(false);
                    what = inFlight ? "hidden in flight" : "hidden with a hover check asked";
                    break;
                case 1:
                    scene.picker->SetEnabled(false);
                    what = inFlight ? "disabled in flight" : "disabled with a hover check asked";
                    break;
                default:
                    taken = scene.root->TakeChild(0u);
                    what  = inFlight ? "taken out in flight" : "taken out with a hover check asked";
                    break;
            }
            RequireQuietAfter(scene, 1u, what, action == 0);
            if (action == 0)
            {
                scene.picker->SetVisible(true);
                RequireQuietAfter(scene, 1u, "shown again");
            }
            taken.reset();
        }
    }
    {
        // On a TabControl page that leaves while its frame moves and a hover check is asked: the leaving page's picture is
        // painted (TabControl::PreparePageChange), then the picker is hidden; back on the page, its frame shows its rest at once.
        const auto onPage = [](PickerView& scene) -> DxUi::TabControl*
        {
            scene.view.Controls().SetRoot({});
            auto owned  = std::make_unique<DxUi::Panel>();
            auto* tabs  = owned->AddChild<DxUi::TabControl>();
            auto* first = tabs->AddTab<DxUi::Panel>(L"One");
            static_cast<void>(tabs->AddTab<DxUi::Panel>(L"Two"));
            tabs->SetBounds(D2D1::RectF(0.0f, 0.0f, 480.0f, 240.0f));
            scene.view.Controls().SetRoot(std::move(owned));
            scene.Frame();
            const D2D1_RECT_F page = first->GetBounds();
            scene.picker           = first->AddChild<DxUi::TagPicker>();
            scene.picker->SetOptions(L"All", {L"One", L"Two"});
            scene.picker->SetBounds(D2D1::RectF(page.left + 8.0f, page.top + 8.0f, page.left + 328.0f, page.top + 72.0f));
            scene.box = scene.picker->DebugGetEmbeddedCombo();
            scene.Frame();
            scene.Settle();
            return tabs;
        };
        const auto measure = [](PickerView& scene, const char* what)
        {
            const DxUi::Detail::WorkCounterScope counted;
            int holdFirst = -1, holdLast = -1, holdFrames = 0;
            for (int frame = 0; frame < 120; ++frame)
            {
                scene.Frame();
                if (scene.Holds(scene.picker) || scene.Holds(scene.box))
                {
                    holdFirst = holdFirst < 0 ? frame : holdFirst;
                    holdLast  = frame;
                    ++holdFrames;
                }
            }
            const uint64_t ticked = counted.Delta().frame.tickCalls;
            std::cout << "  [W5.4 measure] " << what << ": " << ticked << " tick(s); picker or box held in " << holdFrames << " frame(s) [" << holdFirst << ".."
                      << holdLast << "]; picker held " << scene.Holds(scene.picker) << ", box held " << scene.Holds(scene.box) << '\n';
            return ticked;
        };
        // (a) The scene's own cost: the TabControl ticks its page cross-fade and selection indicator, nothing is asked of the picker.
        uint64_t baseLeave = 0u, baseShow = 0u;
        {
            PickerView scene(gpu, CatalogTheme::Light, false);
            DxUi::TabControl* const tabs = onPage(scene);
            tabs->SetSelectedIndex(1u);
            baseLeave = measure(scene, "(a) no pointer move, page leaves");
            tabs->SetSelectedIndex(0u);
            baseShow     = measure(scene, "(a) no pointer move, page shown again");
            scene.picker = nullptr;
            scene.box    = nullptr;
        }
        // (b) As the user moves: onto the picker's padding, then onto its box (a hover check asked), and the page leaves.
        PickerView scene(gpu, CatalogTheme::Light, false);
        DxUi::TabControl* const tabs = onPage(scene);
        const D2D1_RECT_F page       = tabs->GetSelectedPage()->GetBounds();
        scene.PointAt(D2D1::Point2F(page.left + 100.0f, page.top + 16.0f));
        scene.Frame();
        scene.PointAt(scene.Centre(scene.picker->DebugGetInputRect()));
        std::cout << "  [W5.4 measure] (c) before the page leaves: picker held " << scene.Holds(scene.picker) << ", box held " << scene.Holds(scene.box)
                  << ", picker hovered " << scene.picker->IsHovered() << ", box hovered " << scene.box->IsHovered() << '\n';
        {
            ProbeScope probe;
            tabs->SetSelectedIndex(1u);
            const uint64_t leave = measure(scene, "(b) pointer moves, page leaves");
            std::cout << "  [W5.4 measure] picker starts " << probe.probe.CountFor(*scene.picker) << " (landings " << probe.probe.CountFor(*scene.picker, true)
                      << "), box starts " << probe.probe.CountFor(*scene.box) << '\n';
            // The picker's request asked before its page left is held by the host until it is shown (the library's stated cost).
            Check(leave <= baseLeave && probe.probe.CountFor(*scene.picker) == 0u && ! scene.Continuous(),
                  "W5.4: on a TabControl page that leaves: no tick and no start of the picker's own beyond the page change's");
        }
        {
            ProbeScope probe;
            tabs->SetSelectedIndex(0u);
            const uint64_t shown = measure(scene, "(b) pointer moves, page shown again");
            std::cout << "  [W5.4 measure] picker starts " << probe.probe.CountFor(*scene.picker) << " (landings " << probe.probe.CountFor(*scene.picker, true)
                      << "), box starts " << probe.probe.CountFor(*scene.box) << "; picker hovered " << scene.picker->IsHovered() << ", box hovered "
                      << scene.box->IsHovered() << '\n';
            // Its first painted frame shows its states at rest: the hover it had when its page left is gone, no frame moves.
            Check(! scene.picker->IsHovered() && ! scene.box->IsHovered() && probe.probe.CountFor(*scene.picker) == 0u &&
                      probe.probe.CountFor(*scene.box) == 0u,
                  "W5.4: its page shown again: the frame shows its rest at once, no stale hover moves away");
            Check(shown <= baseShow + 2u && ! scene.Continuous() && ! scene.Holds(scene.picker) && ! scene.Holds(scene.box),
                  "W5.4: its page shown again: at most the two held requests beyond the page change's ticks");
        }
        scene.picker = nullptr;
        scene.box    = nullptr;
    }
    // A reset of the host's interaction state: the picker hovered, its box hovered, its box focused; then its box focused
    // and the pointer just gone from it, so that the reset takes the focus alone while the frame's own hover is in flight (3)
    // or still waits for the tick that takes it up (4).
    for (const int hovered : {0, 1, 2, 3, 4})
    {
        PickerView scene(gpu, CatalogTheme::Light, true);
        if (hovered == 0)
            scene.PointAt(kPadding);
        else if (hovered == 1)
            scene.PointAt(scene.Centre(scene.picker->DebugGetInputRect()));
        else
            scene.FocusBox(true);
        if (hovered >= 3)
            scene.PointAt(scene.Centre(scene.picker->DebugGetInputRect()));
        scene.Settle();
        if (hovered >= 3)
        {
            scene.PointAt(kOutside);
            if (hovered == 3)
            {
                scene.Frame(); // its paint asks the tick
                scene.Frame(); // its tick starts the frame's hover
                Check(scene.Holds(scene.picker) && scene.Holds(scene.box), "W5.4: the frame's and the box's hover are in flight before the reset");
            }
        }
        ProbeScope probe;
        const size_t callbacks = scene.callbacks;
        scene.view.Controls().ResetInteractionState();
        const size_t atReset = probe.probe.CountFor(*scene.picker);
        for (int frame = 0; frame < 3; ++frame)
            scene.Frame();
        static constexpr const char* kNames[]{"the picker hovered: its frame's hover lands",
                                              "its box hovered: the box's own hover lands and the frame with it",
                                              "its box focused: the box's own focus lands and the frame with it",
                                              "its box focused, the pointer just gone, the frame's hover in flight: all land",
                                              "its box focused, the pointer just gone, the frame's hover not taken up: all land"};
        const char* const name = kNames[hovered];
        std::cout << "  [W5.4 reset] " << name << ": picker starts at the reset " << atReset << ", after three frames " << probe.probe.CountFor(*scene.picker)
                  << " (landings " << probe.probe.CountFor(*scene.picker, true) << "); box starts " << probe.probe.CountFor(*scene.box) << "; callbacks "
                  << scene.callbacks - callbacks << '\n';
        Check(scene.callbacks == callbacks, "W5.4: a reset calls no TagPicker callback");
        Check(atReset == 0u, "W5.4: nothing of the picker's own starts during the host's reset call");
        if (hovered == 0)
        {
            Check(probe.probe.CountFor(*scene.picker) == 0u, "W5.4: the picker hovered at a reset: its frame's hover lands");
            RequireQuietAfter(scene, 2u, name);
            continue;
        }
        // The ComboBox lands its own field at a reset (the look the reset takes away starts nothing); the frame lands with it.
        Check(probe.probe.CountFor(*scene.box) == 0u && probe.probe.CountFor(*scene.box, true) >= 1u && probe.probe.CountFor(*scene.picker) == 0u,
              "W5.4: the box hovered or focused at a reset: its look lands and nothing of the box or the picker starts");
        RequireQuietAfter(scene, 2u, name);
        Check(! scene.Holds(scene.box), "W5.4: the box is not scheduled after a reset");
    }
    {
        // Removed from a StackPanel whose layout transition is on: the panel paints the removed child's picture outside the
        // picker's host (PaintExtentAccess::CaptureRemovedChild). The panel ticks its own glide (the swatch moving up, the
        // removed child's picture fading): the picker's own cost is measured beyond the same removal with no pointer move.
        const auto removal = [](PickerView& scene, bool pointer, const char* what, uint64_t& ticked, size_t& starts, int& heldFrames)
        {
            scene.view.Controls().SetRoot({});
            auto stack   = std::make_unique<DxUi::StackPanel>();
            auto* panel  = stack.get();
            scene.picker = panel->AddChild<DxUi::TagPicker>();
            scene.picker->SetOptions(L"All", {L"One", L"Two"});
            scene.box = scene.picker->DebugGetEmbeddedCombo();
            static_cast<void>(panel->AddChild<DxUi::ColorSwatch>(0xFF30C040u));
            panel->SetBounds(D2D1::RectF(8.0f, 8.0f, 328.0f, 232.0f));
            panel->SetChildExtent(scene.picker, 64.0f);
            panel->SetLayoutTransitionEnabled(true);
            scene.view.Controls().SetRoot(std::move(stack));
            panel->ApplyLayout();
            scene.Frame();
            scene.Settle();
            if (pointer)
            {
                scene.PointAt(scene.Centre(scene.picker->DebugGetInputRect())); // the box alone: the picker takes it up at its paint
                scene.Frame();
                scene.PointAt(kPadding);
            }
            ProbeScope probe;
            std::unique_ptr<DxUi::Control> taken = panel->TakeChild(0u);
            panel->ApplyLayout();
            auto* removed = static_cast<DxUi::TagPicker*>(taken.get());
            scene.picker  = removed;
            const DxUi::Detail::WorkCounterScope counted;
            heldFrames = 0;
            for (int frame = 0; frame < 120; ++frame)
            {
                scene.Frame();
                heldFrames += (scene.Holds(removed) || scene.Holds(scene.box)) ? 1 : 0;
            }
            ticked = counted.Delta().frame.tickCalls;
            starts = probe.probe.CountFor(*removed) + probe.probe.CountFor(*scene.box);
            std::cout << "  [W5.4 measure] " << what << ": " << ticked << " tick(s); removed picker or box held in " << heldFrames
                      << " frame(s); starts of the picker and box " << starts << "; picker held " << scene.Holds(removed) << ", box held "
                      << scene.Holds(scene.box) << ", continuous " << scene.Continuous() << '\n';
            Check(! scene.Holds(removed), "W5.4: the removed picker is not scheduled");
            Check(! scene.Holds(scene.box) && ! scene.Continuous(), "W5.4: the removed picker's box is not scheduled and nothing is continuous");
            taken.reset();
            scene.picker = nullptr;
            scene.box    = nullptr;
        };
        uint64_t baseTicks = 0u, ticks = 0u;
        size_t baseStarts = 0u, starts = 0u;
        int baseHeld = 0, held = 0;
        {
            PickerView scene(gpu, CatalogTheme::Light, false);
            removal(scene, false, "(a) removed with no pointer move", baseTicks, baseStarts, baseHeld);
        }
        PickerView scene(gpu, CatalogTheme::Light, false);
        removal(scene, true, "(b) removed with a hover pending", ticks, starts, held);
        // The picture painted off its host asks nothing of the picker: no tick, no start and no hold beyond the panel's glide.
        Check(ticks <= baseTicks && starts == 0u && held == 0, "removed from a StackPanel with its layout transition on");
    }
    std::cout << "PASS the TagPicker frame's landings\n";
}

// The application acts inside a landing's request: an embedded host calls its requestPreparation at once from a direct call, and it
// may destroy the picker there. The pointer has left the picker (at rest hovered, or its hover in flight) and the view is prepared
// with no tick yet, so the hover check is still asked; then the picker is disabled, or hidden under a plain Panel. What the first
// pass proves is seen under the sanitizer: no use after free. In the second the application keeps the picker: the landing asks no
// repaint, so a disable must repaint the whole picker itself, with the frame at rest.
struct PickerDropper
{
    PickerView* scene = nullptr;
    bool armed        = false;
    bool dropped      = false;
    static void Request(void* context) noexcept
    {
        auto& self = *static_cast<PickerDropper*>(context);
        if (! self.armed || ! self.scene || ! self.scene->picker)
            return;
        self.armed                           = false;
        self.scene->picker                   = nullptr;
        self.scene->box                      = nullptr;
        std::unique_ptr<DxUi::Control> taken = self.scene->root->TakeChild(0u);
        self.dropped                         = taken != nullptr;
    }
};
inline void TestLandingsLetTheApplicationRetireThePicker(GraphicsFixture& gpu)
{
    size_t failures = 0u;
    for (const bool retire : {true, false})
        for (const bool inFlight : {false, true})
            for (const bool hide : {false, true})
            {
                std::cout << "  [W5.4 retire] " << (hide ? "hidden" : "disabled") << (inFlight ? ", the hover in flight" : ", at rest hovered") << ": "
                          << std::flush;
                PickerDropper dropper;
                DxUi::EmbeddedCallbacks requests{};
                requests.requestPreparation = &PickerDropper::Request;
                requests.context            = &dropper;
                PickerView scene(gpu, CatalogTheme::Light, false, false, true, requests);
                dropper.scene = &scene;
                scene.PointAt(kPadding);
                if (inFlight)
                {
                    scene.Frame();
                    scene.Frame();
                }
                else
                    scene.Settle();
                scene.PointAt(kOutside);
                Hr(scene.view.Prepare(kViewWidth, kViewHeight, 96.0f), "W5.4 TagPicker prepare without a tick");
                const bool asked = scene.Holds(scene.picker) && ! scene.picker->IsHovered();
                ProbeScope probe;
                dropper.armed = retire;
                if (hide)
                    scene.picker->SetVisible(false);
                else
                    scene.picker->SetEnabled(false);
                dropper.armed = false;
                if (retire)
                {
                    for (int frame = 0; frame < 8; ++frame)
                        scene.Frame();
                    std::cout << "hover check asked " << asked << ", retired " << dropper.dropped << ", continuous after " << scene.Continuous() << '\n';
                    failures += ! asked || ! dropper.dropped || scene.Continuous() ? 1u : 0u;
                    continue;
                }
                const size_t starts   = probe.probe.CountFor(*scene.picker);
                const size_t landings = probe.probe.CountFor(*scene.picker, true);
                const DxUi::Detail::WorkCounterScope counted;
                Hr(scene.view.Prepare(kViewWidth, kViewHeight, 96.0f), "W5.4 TagPicker prepare after the landing");
                const auto delta = counted.Delta().frame;
                const bool whole = delta.paintRegionFull != 0u || delta.pixelsPainted >= uint64_t(320u) * 64u;
                std::cout << "kept, hover check asked " << asked << ", starts " << starts << ", landings " << landings << ", the next frame paints "
                          << delta.pixelsPainted << " pixels, whole view " << delta.paintRegionFull << '\n';
                failures += ! asked || starts != 0u || landings == 0u || ! whole ? 1u : 0u;
            }
    Check(failures == 0u, "W5.4: the application retires the TagPicker inside the request of a landing, and one it keeps is repainted whole");
    std::cout << "PASS the application acts inside the TagPicker frame's landings\n";
}

// A measurement, not a gate (run it in Release by name): the C++ allocations of one later frame of the frame's hover motion, the
// inner box editable (the application's picker) and selection-only (the catalog rows' picker), with the call stacks of the
// editable box's (the Tree data path tests' hook). The pointer is moved onto the padding from outside; the frame measured is
// the third after the change.
inline void MeasureRepaintAllocations(GraphicsFixture& gpu)
{
    for (const bool editable : {true, false})
    {
        PickerView scene(gpu, CatalogTheme::Light, false);
        scene.box->SetEditable(editable);
        scene.PointAt(kOutside);
        scene.Settle();
        const auto measure = [&](bool whole, const char* what)
        {
            TreeDataPathTests::AllocationStacks stacks;
            const bool counting                   = std::exchange(countAllocations, true);
            const bool wasLive                    = std::exchange(countLiveBytes, true);
            const auto wasObserver                = std::exchange(liveBlockObserver, &TreeDataPathTests::CaptureAllocationStack);
            TreeDataPathTests::g_allocationStacks = &stacks;
            const size_t before                   = allocations;
            const DxUi::Detail::WorkCounterScope counted;
            if (whole)
                scene.view.MarkDirty();
            scene.Frame();
            const size_t made                     = allocations - before;
            TreeDataPathTests::g_allocationStacks = nullptr;
            liveBlockObserver                     = wasObserver;
            countLiveBytes                        = wasLive;
            countAllocations                      = counting;
            std::cout << "  [W5.4 allocations] inner box " << (editable ? "editable" : "selection-only") << ", " << what << ": " << made
                      << " C++ allocation(s) (" << counted.Delta().frame.pixelsPainted << " pixels)\n";
            if (editable && made != 0u)
                static_cast<void>(TreeDataPathTests::PrintAllocationStacks(stacks));
        };
        measure(true, "a whole repaint at rest");
        scene.PointAt(kPadding);
        scene.Frame();
        scene.Frame();
        measure(false, "the third frame after the hover change");
    }
}

// High Contrast (its colors never mix) under each form of motion: the pointer from outside straight onto the inner box, onto a
// tag, back and away. The first frame shows the frame's look for the pointer whole, as a whole paint does; the change asks no
// tick, and the frames after it paint nothing.
inline void TestInnerHoverLandsInHighContrast(GraphicsFixture& gpu)
{
    size_t failures = 0u;
    for (const DxUi::MotionMode form : {DxUi::MotionMode::Full, DxUi::MotionMode::Reduce, DxUi::MotionMode::Remove})
    {
        PickerView scene(gpu, CatalogTheme::HighContrast, true);
        scene.view.Controls().SetTheme(MakeCatalogTheme(CatalogTheme::HighContrast, form != DxUi::MotionMode::Full, form));
        const D2D1_POINT_2F tag   = scene.Centre(scene.picker->DebugGetDisplayTagRect(0u));
        const D2D1_POINT_2F onBox = scene.Centre(scene.picker->DebugGetInputRect());
        scene.PointAt(kOutside);
        scene.Settle();
        const auto away = scene.Capture();
        scene.PointAt(kPadding);
        scene.Settle();
        const auto hovered = scene.Capture();
        scene.PointAt(kOutside);
        scene.Settle();
        Check(scene.Hash(away) != scene.Hash(hovered), "High Contrast: the TagPicker's frame shows its hover");
        struct Move
        {
            const char* name;
            D2D1_POINT_2F to;
            bool over;
            size_t landings; // of the frame's hover: between a tag and the box it lands off, then on again
        };
        for (const Move& move : {Move{"outside -> box", onBox, true, 1u},
                                 Move{"box -> outside", kOutside, false, 1u},
                                 Move{"outside -> tag", tag, true, 1u},
                                 Move{"tag -> box", onBox, true, 2u},
                                 Move{"box -> tag", tag, true, 2u},
                                 Move{"tag -> outside", kOutside, false, 1u}})
        {
            ProbeScope probe;
            const uint64_t ticks = DxUi::Detail::Work().frame.tickCalls;
            scene.PointAt(move.to);
            const bool asked = scene.Holds(scene.picker);
            // The change's own frame, with no tick before it, read as it was painted.
            const auto first = scene.Capture(false);
            const bool again = scene.Holds(scene.picker);
            const DxUi::Detail::WorkCounterScope counted;
            for (int frame = 0; frame < 4; ++frame)
                scene.Frame();
            const uint64_t painted = counted.Delta().frame.pixelsPainted;
            const uint64_t ticked  = DxUi::Detail::Work().frame.tickCalls - ticks;
            const auto whole       = scene.Capture();
            const uint32_t border  = scene.Pixel(whole, 8u, 40u);
            const bool landed      = first == whole && border == scene.Pixel(move.over ? hovered : away, 8u, 40u);
            const size_t starts    = probe.probe.CountFor(*scene.picker);
            const size_t landings  = probe.probe.CountFor(*scene.picker, true);
            if (asked || again || painted != 0u || ticked != 0u || ! landed || starts != 0u || landings != move.landings)
            {
                std::cout << "  [High Contrast inner hover] motion form " << static_cast<int>(form) << ", " << move.name << ": tick asked at the change "
                          << asked << ", by its paint " << again << ", ticks " << ticked << ", pixels painted after the first frame " << painted
                          << ", first frame landed " << landed << ", starts " << starts << ", landings " << landings << ", not " << move.landings << '\n';
                ++failures;
            }
        }
    }
    Check(failures == 0u, "High Contrast: a hover reaching the TagPicker through its inner box lands in its first frame and asks no tick");
    std::cout << "PASS the TagPicker's inner hover lands in High Contrast without a tick\n";
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestFrameAtRestPixels(gpu);
    TestFrameHalfWay(gpu);
    TestTagToBoxStartsNothing(gpu);
    TestFrameMotionRepaints(gpu);
    TestFrameLandings(gpu);
    TestLandingsLetTheApplicationRetireThePicker(gpu);
    TestInnerHoverLandsInHighContrast(gpu);
}

// One test by name, or "all"; 0 when it ran.
inline int Run(GraphicsFixture& gpu, std::wstring_view name)
{
    if (name == L"all")
        RunAll(gpu);
    else if (name == L"rest")
        TestFrameAtRestPixels(gpu);
    else if (name == L"half")
        TestFrameHalfWay(gpu);
    else if (name == L"tag-to-box")
        TestTagToBoxStartsNothing(gpu);
    else if (name == L"frames")
        TestFrameMotionRepaints(gpu);
    else if (name == L"landings")
        TestFrameLandings(gpu);
    else if (name == L"retire")
        TestLandingsLetTheApplicationRetireThePicker(gpu);
    else if (name == L"high-contrast")
        TestInnerHoverLandsInHighContrast(gpu);
    else if (name == L"allocations")
        MeasureRepaintAllocations(gpu);
    else
        return 1;
    return 0;
}
} // namespace TagPickerFrameTests
