#pragma once
// Render effects (plan item W5.3; Specs/UI/UI_ControlsAndLayout.md, "Render effects"): the "render-effects" script of the
// incremental-versus-fresh oracle, shared by the embedded suite (Tests/Embedded/Embedded.Tests.RenderEffects.h) and the
// native suite (Tests/Controls/Controls.Tests.IncrementalParity.cpp). Include after Support.Tests.IncrementalParity.h.
//
// A transform (rotation, scale, a non-invertible one), an opacity (a subtree faded, at 0, back) and a clip (rectangular,
// rounded, inside a ScrollPanel that scrolls) change between frames, at once and animated, with motion on: the incremental
// scene repaints only its paint region (the embedded view) or culls against the window (the window host), the fresh scene
// paints whole. They agree only if every effect's old and new pixels join the region and its subtree's extent follows it.
#include <DxUi/DxUi.h>

#include <array>
#include <cmath>
#include <format>
#include <memory>

namespace RenderEffectsScript
{
using namespace IncrementalParity;

enum EffectsSlot : size_t
{
    kEffectsRoot,
    kTurned,   // a Button whose transform changes
    kFaded,    // a CardPanel (a Label and a Button inside) whose opacity changes
    kScaled,   // a Label scaled about its centre
    kScroll,   // a ScrollPanel
    kClipped,  // a Button inside it, clipped
    kRounded,  // a CardPanel with a rounded clip and a rotation
    kNeighbor, // a Button beside the turned one, never changed
    kEffectsSlotCount,
};
static_assert(kEffectsSlotCount <= kParitySlots);

[[nodiscard]] inline D2D1_MATRIX_3X2_F Rotation(float degrees) noexcept
{
    return D2D1::Matrix3x2F::Rotation(degrees);
}

template <typename Scene> void BuildRenderEffectsScene(Scene& scene)
{
    // Motion is on: the window host ticks only while its window is shown (without activation, off screen).
    if constexpr (requires { scene.ShowWithoutActivation(); })
        scene.ShowWithoutActivation();
    DxUi::ThemePalette theme = ParityTheme(false);
    theme.reducedMotion      = false;
    scene.Host().SetTheme(theme);
    auto root           = std::make_unique<DxUi::Panel>();
    auto& slots         = scene.slots;
    slots[kEffectsRoot] = root.get();

    auto* turned = root->AddChild<DxUi::Button>(L"Turned");
    turned->SetBounds(D2D1::RectF(40, 40, 200, 80));
    slots[kTurned] = turned;
    auto* neighbor = root->AddChild<DxUi::Button>(L"Neighbor");
    neighbor->SetBounds(D2D1::RectF(220, 40, 360, 80));
    slots[kNeighbor] = neighbor;

    auto* faded = root->AddChild<DxUi::CardPanel>();
    faded->SetBounds(D2D1::RectF(40, 120, 300, 220));
    faded->AddChild<DxUi::Label>(L"Faded card")->SetBounds(D2D1::RectF(52, 128, 290, 152));
    faded->AddChild<DxUi::Button>(L"Inside")->SetBounds(D2D1::RectF(52, 160, 200, 200));
    slots[kFaded] = faded;

    auto* scaled = root->AddChild<DxUi::Label>(L"Scaled label");
    scaled->SetBounds(D2D1::RectF(360, 130, 520, 160));
    slots[kScaled] = scaled;

    auto* scroll = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(40, 260, 300, 440));
    auto* clipped = scroll->AddChild<DxUi::Button>(L"Clipped button");
    clipped->SetBounds(D2D1::RectF(60, 300, 260, 360));
    scroll->SetContentHeight(600.0f);
    slots[kScroll]  = scroll;
    slots[kClipped] = clipped;

    auto* rounded = root->AddChild<DxUi::CardPanel>();
    rounded->SetBounds(D2D1::RectF(360, 260, 600, 420));
    rounded->AddChild<DxUi::Label>(L"Rounded clip")->SetBounds(D2D1::RectF(372, 270, 590, 296));
    rounded->AddChild<DxUi::Button>(L"Corner")->SetBounds(D2D1::RectF(372, 360, 520, 410));
    slots[kRounded] = rounded;
    scene.SetRoot(std::move(root));
}

[[nodiscard]] inline DxUi::PropertyMotion RandomMotion(Rng& rng) noexcept
{
    constexpr std::array<DxUi::PropertyMotion, 4u> motions{
        DxUi::PropertyMotion::Immediate, DxUi::PropertyMotion::SpringControl, DxUi::PropertyMotion::CurveFade, DxUi::PropertyMotion::SpringSpatial};
    return motions[rng.Below(static_cast<uint32_t>(motions.size()))];
}

template <typename Scene> void StepRenderEffects(Scene& scene, Rng& rng, size_t step)
{
    auto& slots   = scene.slots;
    auto* turned  = slots[kTurned];
    auto* faded   = slots[kFaded];
    auto* scaled  = slots[kScaled];
    auto* scroll  = static_cast<DxUi::ScrollPanel*>(slots[kScroll]);
    auto* clipped = slots[kClipped];
    auto* rounded = slots[kRounded];
    using Motion  = DxUi::PropertyMotion;
    // A fixed opening covers each case once; random steps follow.
    switch (step)
    {
        case 1u:
            NoteStep("rotate 15 degrees at once");
            turned->SetRenderTransform(Rotation(15.0f));
            return;
        case 2u:
            NoteStep("fade the card to 0.5, animated");
            faded->SetOpacity(0.5f, Motion::CurveFade);
            scene.Advance(16u);
            return;
        case 3u:
            NoteStep("the fade in flight");
            scene.Advance(40u);
            return;
        case 4u:
            NoteStep("clip the scrolled button to a rectangle");
            clipped->SetClip(D2D1::RectF(10.0f, 5.0f, 150.0f, 45.0f));
            return;
        case 5u:
            NoteStep("round the card's clip and turn it");
            rounded->SetClip(D2D1::RoundedRect(D2D1::RectF(4.0f, 4.0f, 236.0f, 156.0f), 24.0f, 24.0f));
            rounded->SetRenderTransform(Rotation(-8.0f), Motion::SpringControl);
            scene.Advance(16u);
            return;
        case 6u:
            NoteStep("scale the label 1.5, animated");
            scaled->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.5f, 1.5f), Motion::SpringSpatial);
            scene.Advance(30u);
            return;
        case 7u:
            // The offset applies in the panel's own coordinates, under its scale (review H2): the clips, scrolls and steps that
            // follow move content the region maps there.
            NoteStep("scale the ScrollPanel 1.25 and scroll the clipped button");
            scroll->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.25f, 1.25f));
            scroll->SetScrollOffset(40.0f);
            return;
        case 8u:
            NoteStep("the card at opacity 0");
            faded->SetOpacity(0.0f);
            return;
        case 9u:
            NoteStep("a non-invertible transform");
            turned->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.0f, 1.0f));
            return;
        case 10u:
            NoteStep("the clip moves, animated");
            clipped->SetClip(D2D1::RectF(40.0f, 0.0f, 200.0f, 60.0f), Motion::SpringControl);
            scene.Advance(24u);
            return;
        case 11u:
            NoteStep("everything settles");
            scene.Advance(600u);
            return;
        case 12u:
            NoteStep("the card back to opaque and the transform back to identity");
            faded->SetOpacity(1.0f, Motion::CurveFade);
            turned->SetRenderTransform(D2D1::Matrix3x2F::Identity(), Motion::SpringControl);
            scene.Advance(16u);
            return;
        default: break;
    }
    switch (rng.Below(8u))
    {
        case 0u:
            NoteStep("rotate");
            turned->SetRenderTransform(Rotation(static_cast<float>(rng.Below(90u)) - 45.0f), RandomMotion(rng));
            break;
        case 1u:
            NoteStep("fade");
            faded->SetOpacity(static_cast<float>(rng.Below(5u)) * 0.25f, RandomMotion(rng));
            break;
        case 2u:
            NoteStep("scale and translate");
            scaled->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.5f + rng.Unit(), 0.5f + rng.Unit()) *
                                           D2D1::Matrix3x2F::Translation(static_cast<float>(rng.Below(40u)) - 20.0f, 0.0f),
                                       RandomMotion(rng));
            break;
        case 3u:
        {
            NoteStep("clip");
            const float left = static_cast<float>(rng.Below(80u));
            clipped->SetClip(D2D1::RoundedRect(D2D1::RectF(left, 0.0f, left + 60.0f + static_cast<float>(rng.Below(80u)), 60.0f),
                                               static_cast<float>(rng.Below(3u)) * 6.0f,
                                               static_cast<float>(rng.Below(3u)) * 6.0f),
                             RandomMotion(rng));
            break;
        }
        case 4u:
            NoteStep("scroll");
            scroll->SetScrollOffset(static_cast<float>(rng.Below(200u)));
            break;
        case 5u:
            NoteStep("turn the rounded card");
            if (rng.Below(4u) == 0u)
                rounded->ClearClip();
            rounded->SetRenderTransform(Rotation(static_cast<float>(rng.Below(30u)) - 15.0f), RandomMotion(rng));
            break;
        case 6u:
            NoteStep("pointer over an effect");
            scene.Pointer(ParityPointer::Move, CenterOf(*(rng.Below(2u) ? turned : clipped)));
            break;
        default:
            NoteStep("advance");
            scene.Advance(8u + rng.Below(120u));
            break;
    }
}

inline constexpr std::array<uint64_t, 2u> kRenderEffectsSeeds{0x5EED0530A1u, 0x5EED0530B2u};
template <typename Scene> [[nodiscard]] ParityScript<Scene> Script()
{
    return {"render-effects", kRenderEffectsSeeds, 40u, &BuildRenderEffectsScene<Scene>, &StepRenderEffects<Scene>};
}

// ---- Focused scripts (the W5.3 review's cases): fixed steps, one seed, each its own test in both suites ----------------------

enum FocusedSlot : size_t
{
    kFocusedRoot,
    kFirst,  // the script's main control
    kSecond, // a second control (a child, a neighbour, the content)
    kThird,
    kFocusedSlotCount,
};
static_assert(kFocusedSlotCount <= kParitySlots);

template <typename Scene> [[nodiscard]] std::unique_ptr<DxUi::Panel> BeginFocusedScene(Scene& scene)
{
    if constexpr (requires { scene.ShowWithoutActivation(); })
        scene.ShowWithoutActivation();
    DxUi::ThemePalette theme = ParityTheme(false);
    theme.reducedMotion      = false;
    scene.Host().SetTheme(theme);
    auto root                 = std::make_unique<DxUi::Panel>();
    scene.slots[kFocusedRoot] = root.get();
    return root;
}

inline constexpr std::array<uint64_t, 1u> kFocusedSeeds{0x5EED0530C3u};

// Review H2: a ScrollPanel scaled (its own effect) and scrolled: its content is drawn where the region, hit testing and UI
// Automation map it, the offset applied in the panel's own coordinates.
template <typename Scene> void BuildScaledScroll(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* scroll                      = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(120.0f, 100.0f, 420.0f, 380.0f));
    auto* button = scroll->AddChild<DxUi::Button>(L"Scrolled content");
    button->SetBounds(D2D1::RectF(140.0f, 220.0f, 360.0f, 260.0f));
    auto* label = scroll->AddChild<DxUi::Label>(L"Below");
    label->SetBounds(D2D1::RectF(140.0f, 300.0f, 360.0f, 324.0f));
    scroll->SetContentHeight(900.0f);
    scene.slots[kFirst]  = scroll;
    scene.slots[kSecond] = button;
    scene.slots[kThird]  = label;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepScaledScroll(Scene& scene, Rng&, size_t step)
{
    auto* scroll = static_cast<DxUi::ScrollPanel*>(scene.slots[kFirst]);
    auto* button = static_cast<DxUi::Button*>(scene.slots[kSecond]);
    auto* label  = static_cast<DxUi::Label*>(scene.slots[kThird]);
    switch (step)
    {
        case 1u:
            NoteStep("scale the ScrollPanel 1.5 about its centre");
            scroll->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.5f, 1.5f));
            return;
        case 2u:
            NoteStep("scroll it by 60");
            scroll->SetScrollOffset(60.0f);
            return;
        case 3u:
            NoteStep("the scrolled content changes (its region is mapped through the offset and the scale)");
            button->SetText(L"Changed while scrolled");
            label->SetText(L"Below, changed");
            return;
        case 4u:
            NoteStep("scroll it by 130");
            scroll->SetScrollOffset(130.0f);
            return;
        case 5u:
            NoteStep("the content changes again");
            button->SetText(L"Again");
            return;
        default:
            NoteStep("scale 0.75");
            scroll->SetRenderTransform(D2D1::Matrix3x2F::Scale(0.75f, 0.75f));
            label->SetText(L"Scaled down");
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> ScaledScrollScript()
{
    return {"render-effects-scaled-scroll", kFocusedSeeds, 6u, &BuildScaledScroll<Scene>, &StepScaledScroll<Scene>};
}

// W5.12 round 2 (window seeds 0x5EED1097 and 0x5EED10AC of render-effects, a "scroll" step): a ScrollPanel scaled 1.25 about
// its centre puts its viewport's top edge at y 237.5, half way through a pixel row. Scrolled by 100, a clipped Button's bottom
// edge lands on that same line: the Button covers none of the viewport, yet Direct2D's antialiased clip and the Button's
// antialiased fill each cover half of row 237, and a whole paint inks the row by one level. The cull must keep the Button
// there (step 2), a change of its clip there must repaint that row (step 3), and its clip's motion there is seen, not held
// (steps 4 and 5, as seed 0x5EED10AC's step 26).
template <typename Scene> void BuildEdgeOfViewport(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* scroll                      = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(40.0f, 260.0f, 300.0f, 440.0f));
    auto* clipped = scroll->AddChild<DxUi::Button>(L"Clipped button");
    clipped->SetBounds(D2D1::RectF(60.0f, 300.0f, 260.0f, 360.0f));
    clipped->SetClip(D2D1::RectF(48.0f, 0.0f, 128.0f, 60.0f));
    scroll->SetContentHeight(600.0f);
    scroll->SetRenderTransform(D2D1::Matrix3x2F::Scale(1.25f, 1.25f));
    scene.slots[kFirst]  = scroll;
    scene.slots[kSecond] = clipped;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepEdgeOfViewport(Scene& scene, Rng&, size_t step)
{
    auto* scroll = static_cast<DxUi::ScrollPanel*>(scene.slots[kFirst]);
    switch (step)
    {
        case 1u:
            NoteStep("scroll by 40 (the Button in view)");
            scroll->SetScrollOffset(40.0f);
            return;
        case 2u:
            NoteStep("scroll by 100 (the Button's bottom edge on the viewport's top edge, half way through a pixel row)");
            scroll->SetScrollOffset(100.0f);
            return;
        case 3u:
            NoteStep("the Button on the edge changes its clip (what it inks on the edge row moves)");
            scene.slots[kSecond]->SetClip(D2D1::RectF(7.0f, 0.0f, 84.0f, 60.0f));
            return;
        case 4u:
            NoteStep("the Button on the edge animates its clip (its motion is seen: it inks the edge row)");
            scene.slots[kSecond]->SetClip(D2D1::RectF(51.0f, 0.0f, 162.0f, 60.0f), DxUi::PropertyMotion::SpringSpatial);
            scene.Advance(16u);
            return;
        case 5u:
            NoteStep("the clip motion in flight");
            scene.Advance(40u);
            return;
        default:
            NoteStep("scroll back to 0");
            scroll->SetScrollOffset(0.0f);
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> EdgeOfViewportScript()
{
    return {"render-effects-edge-of-viewport", kFocusedSeeds, 6u, &BuildEdgeOfViewport<Scene>, &StepEdgeOfViewport<Scene>};
}

// W5.13: a ScrollPanel draws its content under its offset rounded to whole device pixels (ScrollFeelAccess::DrawnScrollOffset).
// A region frame equals a whole frame while it scrolls between device pixels at 100, 125, 150 and 175%: its content, a nested
// ScrollPanel's, and overlay content (a PopupLayer's Button, drawn below the viewport by the overlay pass, repainted where the
// offset moves it: PaintExtentAccess::ScrollMoved). Steps 2 and 3 change the offset without changing the drawn offset.
inline constexpr std::array<UINT, 4u> kScrollDevicePixelDpis{96u, 120u, 144u, 168u};
template <typename Scene> void BuildScrollDevicePixels(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* scroll                      = root->AddChild<DxUi::ScrollPanel>();
    scroll->SetBounds(D2D1::RectF(40.0f, 40.0f, 360.0f, 300.0f));
    auto* button = scroll->AddChild<DxUi::Button>(L"Scrolled button");
    button->SetBounds(D2D1::RectF(60.0f, 80.0f, 220.0f, 112.0f));
    scroll->AddChild<DxUi::Label>(L"Scrolled label gyp")->SetBounds(D2D1::RectF(60.0f, 130.0f, 300.0f, 154.0f));
    auto* inner = scroll->AddChild<DxUi::ScrollPanel>();
    inner->SetBounds(D2D1::RectF(60.0f, 170.0f, 300.0f, 250.0f));
    inner->AddChild<DxUi::Label>(L"Inner label")->SetBounds(D2D1::RectF(70.0f, 190.0f, 280.0f, 214.0f));
    inner->AddChild<DxUi::Button>(L"Inner button")->SetBounds(D2D1::RectF(70.0f, 222.0f, 200.0f, 252.0f));
    inner->SetContentHeight(400.0f);
    auto* layer = scroll->AddChild<DxUi::PopupLayer>();
    layer->SetBounds(D2D1::RectF(200.0f, 280.0f, 340.0f, 330.0f));
    auto* overlay = layer->AddChild<DxUi::Button>(L"Overlay below");
    overlay->SetBounds(D2D1::RectF(200.0f, 280.0f, 340.0f, 330.0f));
    scroll->SetContentHeight(900.0f);
    scene.slots[kFirst]      = scroll;
    scene.slots[kSecond]     = button;
    scene.slots[kThird]      = inner;
    scene.slots[kThird + 1u] = overlay;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepScrollDevicePixels(Scene& scene, Rng&, size_t step)
{
    auto* scroll  = static_cast<DxUi::ScrollPanel*>(scene.slots[kFirst]);
    auto* button  = static_cast<DxUi::Button*>(scene.slots[kSecond]);
    auto* inner   = static_cast<DxUi::ScrollPanel*>(scene.slots[kThird]);
    auto* overlay = static_cast<DxUi::Button*>(scene.slots[kThird + 1u]);
    // Four steps a scale: 1, 5, 9 and 13 set it.
    const UINT dpi    = kScrollDevicePixelDpis[((step - 1u) / 4u) % kScrollDevicePixelDpis.size()];
    const float scale = static_cast<float>(dpi) / 96.0f;
    switch ((step - 1u) % 4u)
    {
        case 0u:
            NoteStep("the scale, then a scroll of 10.6 device pixels");
            scene.SetDpi(dpi);
            scroll->SetScrollOffset(10.6f / scale);
            return;
        case 1u:
            NoteStep("10.8 and 11.4 device pixels: the drawn offset stays 11");
            scroll->SetScrollOffset(10.8f / scale);
            scene.Advance(16u);
            scroll->SetScrollOffset(11.4f / scale);
            return;
        case 2u:
            NoteStep("the inner panel by 5.5 device pixels, the outer by 37.3, the overlay changes");
            inner->SetScrollOffset(5.5f / scale);
            scroll->SetScrollOffset(37.3f / scale);
            overlay->SetText(std::format(L"Overlay {}", step));
            return;
        default:
            NoteStep("the content changes while scrolled, then a scroll of 61.5 device pixels");
            button->SetText(std::format(L"Changed {}", step));
            scroll->SetScrollOffset(61.5f / scale);
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> ScrollDevicePixelsScript()
{
    return {"render-effects-scroll-device-pixels", kFocusedSeeds, 16u, &BuildScrollDevicePixels<Scene>, &StepScrollDevicePixels<Scene>};
}

// Review M3: a stated control (a Button) sliding in from off the view, and one whose clip opens from empty. Held while unseen,
// they would show nothing until they land; the fresh scene, which holds nothing, shows every frame of the motion.
template <typename Scene> void BuildSlideIn(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* slide                       = root->AddChild<DxUi::Button>(L"Slides in");
    auto* reveal                      = root->AddChild<DxUi::Button>(L"Clip opens");
    slide->SetBounds(D2D1::RectF(40.0f, 40.0f, 240.0f, 80.0f));
    reveal->SetBounds(D2D1::RectF(40.0f, 120.0f, 240.0f, 160.0f));
    scene.slots[kFirst]  = slide;
    scene.slots[kSecond] = reveal;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepSlideIn(Scene& scene, Rng&, size_t step)
{
    auto* slide  = scene.slots[kFirst];
    auto* reveal = scene.slots[kSecond];
    switch (step)
    {
        case 1u:
            NoteStep("off the view and clipped empty, at once");
            slide->SetRenderTransform(D2D1::Matrix3x2F::Translation(-700.0f, 0.0f));
            reveal->SetClip(D2D1::RectF(0.0f, 0.0f, 0.0f, 40.0f));
            return;
        case 2u:
            NoteStep("slide in and open the clip, animated");
            slide->SetRenderTransform(D2D1::Matrix3x2F::Identity(), DxUi::PropertyMotion::SpringSpatial);
            reveal->SetClip(D2D1::RectF(0.0f, 0.0f, 200.0f, 40.0f), DxUi::PropertyMotion::SpringControl);
            scene.Advance(16u);
            return;
        case 6u:
            NoteStep("both land");
            scene.Advance(900u);
            return;
        default:
            NoteStep("the motion in flight");
            scene.Advance(24u);
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> SlideInScript()
{
    return {"render-effects-slide-in", kFocusedSeeds, 6u, &BuildSlideIn<Scene>, &StepSlideIn<Scene>};
}

// Review M4: a card turning while its child slides, both moving at once; `childFirst` makes the child's request (its
// assignment) come before the card's, so the child ticks first in every frame, or the reverse.
template <typename Scene> void BuildNested(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* card                        = root->AddChild<DxUi::CardPanel>();
    auto* child                       = card->AddChild<DxUi::Button>(L"Nested child");
    auto* beside                      = root->AddChild<DxUi::Label>(L"Beside");
    card->SetBounds(D2D1::RectF(160.0f, 120.0f, 420.0f, 300.0f));
    child->SetBounds(D2D1::RectF(340.0f, 140.0f, 410.0f, 160.0f));
    beside->SetBounds(D2D1::RectF(40.0f, 400.0f, 200.0f, 424.0f));
    scene.slots[kFirst]  = card;
    scene.slots[kSecond] = child;
    scene.slots[kThird]  = beside;
    scene.SetRoot(std::move(root));
}
template <bool childFirst, typename Scene> void StepNested(Scene& scene, Rng&, size_t step)
{
    auto* card      = scene.slots[kFirst];
    auto* child     = scene.slots[kSecond];
    using Motion    = DxUi::PropertyMotion;
    const auto both = [&](const D2D1_MATRIX_3X2_F& cardTo, const D2D1_MATRIX_3X2_F& childTo)
    {
        if constexpr (childFirst)
        {
            child->SetRenderTransform(childTo, Motion::SpringSpatial);
            card->SetRenderTransform(cardTo, Motion::SpringSpatial);
        }
        else
        {
            card->SetRenderTransform(cardTo, Motion::SpringSpatial);
            child->SetRenderTransform(childTo, Motion::SpringSpatial);
        }
    };
    switch (step)
    {
        case 1u:
            NoteStep("the child stands out to the right of its card, at once");
            child->SetRenderTransform(D2D1::Matrix3x2F::Translation(220.0f, 0.0f));
            return;
        case 2u:
            // The child moves back toward the card while the card moves up: the pixels on screen (the card's old place applied
            // to the child's old place) lie outside both the card's old subtree box (which holds the child's new place) and
            // the child's old box under the card's new place.
            NoteStep(childFirst ? "the child slides back, then the card rises (child ticks first)"
                                : "the card rises, then the child slides back (card ticks first)");
            both(D2D1::Matrix3x2F::Translation(0.0f, -100.0f), D2D1::Matrix3x2F::Identity());
            scene.Advance(16u);
            return;
        case 6u:
            NoteStep("both move again, the card turning, retargeted in flight");
            both(D2D1::Matrix3x2F::Rotation(-15.0f) * D2D1::Matrix3x2F::Translation(0.0f, 100.0f), D2D1::Matrix3x2F::Translation(220.0f, 0.0f));
            scene.Advance(16u);
            return;
        case 9u:
            NoteStep("both land");
            scene.Advance(900u);
            return;
        default:
            NoteStep("nested motion in flight");
            scene.Advance(60u);
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> NestedChildFirstScript()
{
    return {"render-effects-nested-child-first", kFocusedSeeds, 9u, &BuildNested<Scene>, &StepNested<true, Scene>};
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> NestedParentFirstScript()
{
    return {"render-effects-nested-parent-first", kFocusedSeeds, 9u, &BuildNested<Scene>, &StepNested<false, Scene>};
}

// Review M5: a clipped card holding a PopupLayer whose content lies outside the clip. The overlay pass draws that content
// unclipped, at full opacity, under the card's transform: when the transform changes, its old and new pixels repaint, also
// while the card is at opacity 0.
template <typename Scene> void BuildOverlayUnderClip(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* card                        = root->AddChild<DxUi::CardPanel>();
    auto* layer                       = card->AddChild<DxUi::PopupLayer>();
    auto* inner                       = layer->AddChild<DxUi::Button>(L"Overlay outside the clip");
    card->SetBounds(D2D1::RectF(40.0f, 60.0f, 220.0f, 220.0f));
    layer->SetBounds(D2D1::RectF(240.0f, 80.0f, 460.0f, 130.0f));
    inner->SetBounds(D2D1::RectF(240.0f, 80.0f, 460.0f, 130.0f));
    card->SetClip(D2D1::RectF(0.0f, 0.0f, 120.0f, 120.0f));
    scene.slots[kFirst]  = card;
    scene.slots[kSecond] = inner;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepOverlayUnderClip(Scene& scene, Rng&, size_t step)
{
    auto* card = scene.slots[kFirst];
    switch (step)
    {
        case 1u:
            NoteStep("move the clipped card down at once (its overlay content too)");
            card->SetRenderTransform(D2D1::Matrix3x2F::Translation(0.0f, 120.0f));
            return;
        case 2u:
            NoteStep("move it right, animated");
            card->SetRenderTransform(D2D1::Matrix3x2F::Translation(60.0f, 40.0f), DxUi::PropertyMotion::SpringControl);
            scene.Advance(16u);
            return;
        case 3u:
            NoteStep("in flight");
            scene.Advance(30u);
            return;
        case 4u:
            NoteStep("the card at opacity 0 (its overlay content still shows)");
            scene.Advance(900u);
            card->SetOpacity(0.0f);
            return;
        case 5u:
            NoteStep("the transparent card moves");
            card->SetRenderTransform(D2D1::Matrix3x2F::Translation(-20.0f, 200.0f));
            return;
        case 6u:
            NoteStep("the clip narrows to nothing, the card moves back");
            card->SetOpacity(1.0f);
            card->SetClip(D2D1::RectF(0.0f, 0.0f, 0.0f, 0.0f));
            card->SetRenderTransform(D2D1::Matrix3x2F::Identity());
            return;
        default:
            NoteStep("the clip cleared");
            card->ClearClip();
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> OverlayUnderClipScript()
{
    return {"render-effects-overlay-under-clip", kFocusedSeeds, 7u, &BuildOverlayUnderClip<Scene>, &StepOverlayUnderClip<Scene>};
}

// Review question (a): the clock moves between the tick that built the region and the frame that paints (an embedded
// application's clock read by the preparation, a native frame painted outside a wake). The paint draws the effects the
// region was built for, wherever the clock has gone.
template <typename Scene> void BuildClockMoves(Scene& scene)
{
    std::unique_ptr<DxUi::Panel> root = BeginFocusedScene(scene);
    auto* slide                       = root->AddChild<DxUi::Button>(L"Moving");
    auto* neighbor                    = root->AddChild<DxUi::Button>(L"Neighbor");
    slide->SetBounds(D2D1::RectF(40.0f, 200.0f, 200.0f, 240.0f));
    neighbor->SetBounds(D2D1::RectF(240.0f, 320.0f, 400.0f, 360.0f));
    scene.slots[kFirst]  = slide;
    scene.slots[kSecond] = neighbor;
    scene.SetRoot(std::move(root));
}
template <typename Scene> void StepClockMoves(Scene& scene, Rng&, size_t step)
{
    auto* slide    = scene.slots[kFirst];
    auto* neighbor = static_cast<DxUi::Button*>(scene.slots[kSecond]);
    switch (step)
    {
        case 1u:
            NoteStep("slide and fade, animated, one tick");
            slide->SetRenderTransform(D2D1::Matrix3x2F::Translation(400.0f, 60.0f) * D2D1::Matrix3x2F::Rotation(10.0f), DxUi::PropertyMotion::SpringSpatial);
            slide->SetOpacity(0.3f, DxUi::PropertyMotion::CurveFade);
            scene.Advance(16u);
            return;
        case 2u:
        case 4u:
            NoteStep("the clock moves 40 ms; the frame paints with no tick");
            scene.MoveClockWithoutTick(40u);
            return;
        case 5u:
            NoteStep("the clock moves 30 ms; a neighbour repaints, with no tick");
            scene.MoveClockWithoutTick(30u);
            neighbor->SetText(L"Neighbor changed");
            return;
        default:
            NoteStep("one tick");
            scene.Advance(16u);
            return;
    }
}
template <typename Scene> [[nodiscard]] ParityScript<Scene> ClockMovesScript()
{
    return {"render-effects-clock-moves", kFocusedSeeds, 7u, &BuildClockMoves<Scene>, &StepClockMoves<Scene>};
}
} // namespace RenderEffectsScript
