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
            NoteStep("scroll the clipped button");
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
} // namespace RenderEffectsScript
