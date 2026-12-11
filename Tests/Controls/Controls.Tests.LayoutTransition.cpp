#include "Controls.Tests.LayoutTransition.h"

#include "Controls.Tests.DxUiTestHelpers.h"
#include "Controls/DxUi.LayoutTransition.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>

namespace
{
using DxUi::MotionPolicy;
using DxUi::Detail::LayoutBandChange;
using DxUi::Detail::LayoutBandKind;
using DxUi::Detail::LayoutBandSample;
using DxUi::Detail::LayoutRect;
using DxUi::Detail::LayoutTransitionOptions;
using DxUi::Detail::LayoutTransitionRecorder;

constexpr MotionPolicy kAnimate{false};
constexpr MotionPolicy kReduced{true};
constexpr uint64_t kStartUs = 5'000'000u;

[[nodiscard]] constexpr uint64_t Ms(uint64_t milliseconds) noexcept
{
    return milliseconds * 1'000u;
}

[[nodiscard]] LayoutRect Row(float top) noexcept
{
    return LayoutRect{0.0f, top, 200.0f, top + 28.0f};
}

// Three rows 0, 1, 2 at 0, 28, 56; row 1 moves to 112 (two rows were inserted before it).
void MoveRow(LayoutTransitionRecorder& recorder, uint64_t nowUs, float fromTop, float toTop, const MotionPolicy& policy = kAnimate)
{
    recorder.BeginChange(nowUs);
    recorder.RecordBefore(1u, Row(fromTop));
    recorder.RecordAfter(1u, Row(toTop));
    recorder.CommitChange(policy);
}
} // namespace

void TestLayoutTransitionMovedItemGlidesToItsLayout()
{
    LayoutTransitionRecorder recorder;
    MoveRow(recorder, kStartUs, 28.0f, 112.0f);
    Require(! recorder.IsAtRest() && recorder.MovingItemCount() == 1u, "a moved item glides");
    const auto start = recorder.ItemVisual(1u, kStartUs);
    Require(std::fabs(start.dy + 84.0f) <= 1.0e-4f && start.dx == 0.0f, "a moved item starts at its place before the change");
    const auto middle = recorder.ItemVisual(1u, kStartUs + Ms(120));
    Require(middle.dy > -84.0f && middle.dy < 0.0f && middle.velocityY > 0.0f, "a moved item travels toward its layout");
    Require(recorder.SettleUs() > kStartUs && recorder.NextWake(kStartUs).kind == DxUi::Detail::MotionWake::Kind::Frame, "a glide asks for frames");
    Require(recorder.Advance(kStartUs + Ms(120), kAnimate), "the glide moves before it settles");
    Require(! recorder.Advance(recorder.SettleUs(), kAnimate) && recorder.IsAtRest(), "the glide lands at its settle instant");
    Require(recorder.NextWake(recorder.SettleUs() + 1u).kind == DxUi::Detail::MotionWake::Kind::None, "no tick after settle");
    Require(recorder.ItemVisual(1u, kStartUs + Ms(5000)).dy == 0.0f, "a landed item is at its layout");
}

void TestLayoutTransitionInsertedItemFadesAndScalesIn()
{
    LayoutTransitionRecorder recorder;
    recorder.BeginChange(kStartUs);
    recorder.RecordBefore(1u, Row(0.0f));
    recorder.RecordAfter(1u, Row(0.0f));
    recorder.RecordAfter(7u, Row(28.0f));
    recorder.CommitChange(kAnimate);
    Require(recorder.MovingItemCount() == 1u, "an item that did not move has no motion");
    const auto start = recorder.ItemVisual(7u, kStartUs);
    Require(start.opacity == 0.0f && std::fabs(start.scale - 0.92f) <= 1.0e-5f && start.dy == 0.0f, "an inserted item starts transparent and small");
    const auto middle = recorder.ItemVisual(7u, kStartUs + Ms(70));
    Require(middle.opacity > 0.0f && middle.opacity < 1.0f && middle.scale > 0.92f && middle.scale < 1.0f, "an inserted item fades and grows in");
    const auto end = recorder.ItemVisual(7u, kStartUs + Ms(200));
    Require(end.opacity == 1.0f && end.scale == 1.0f, "an inserted item ends opaque at full size (curve.fade, 140 ms)");
}

void TestLayoutTransitionRemovedItemBecomesAGhost()
{
    LayoutTransitionRecorder recorder;
    recorder.BeginChange(kStartUs);
    recorder.RecordBefore(1u, Row(0.0f));
    recorder.RecordBefore(2u, Row(28.0f));
    recorder.RecordAfter(1u, Row(0.0f));
    recorder.CommitChange(kAnimate);
    Require(recorder.Ghosts().size() == 1u && recorder.Ghosts()[0].id == 2u, "a removed item is reported as a ghost");
    Require(recorder.Ghosts()[0].rect.top == 28.0f, "a ghost keeps the place it was drawn at");
    const auto& ghost = recorder.Ghosts()[0];
    Require(recorder.GhostVisual(ghost, kStartUs).opacity == 1.0f, "a ghost starts opaque");
    const float middle = recorder.GhostVisual(ghost, kStartUs + Ms(70)).opacity;
    Require(middle > 0.0f && middle < 1.0f, "a ghost fades out");
    Require(recorder.GhostVisual(ghost, kStartUs + Ms(200)).opacity == 0.0f, "a ghost is gone after curve.fade");
    Require(! recorder.Advance(recorder.SettleUs(), kAnimate) && recorder.Ghosts().empty(), "the ghost is released at settle");
}

void TestLayoutTransitionRetargetKeepsPlaceAndVelocity()
{
    LayoutTransitionRecorder recorder;
    MoveRow(recorder, kStartUs, 28.0f, 112.0f);
    // About half way, the rows go back: the item's layout returns to 28.
    const uint64_t retargetUs = kStartUs + Ms(160);
    const auto before         = recorder.ItemVisual(1u, retargetUs);
    const float placeBefore   = 112.0f + before.dy;
    MoveRow(recorder, retargetUs, 112.0f, 28.0f);
    const auto after       = recorder.ItemVisual(1u, retargetUs);
    const float placeAfter = 28.0f + after.dy;
    Require(std::fabs(placeAfter - placeBefore) <= 0.5f, "a retarget mid-glide keeps the item's place within half a pixel");
    Require(std::fabs(after.velocityY - before.velocityY) <= 1.0e-3f * (std::max)(1.0f, std::fabs(before.velocityY)), "a retarget keeps the velocity");
    Require(before.velocityY > 1.0f, "the item was moving at the retarget");
    // Velocity continuity on the frame grid around the retarget too (the recorder's own sampling, 1 ms apart).
    const float slope = (28.0f + recorder.ItemVisual(1u, retargetUs + Ms(1)).dy - placeAfter) / 0.001f;
    Require(std::fabs(slope - before.velocityY) <= 0.05f * std::fabs(before.velocityY) + 5.0f, "the place moves on at the velocity it had");
}

void TestLayoutTransitionStaggerDelaysLaterItems()
{
    LayoutTransitionRecorder recorder;
    LayoutTransitionOptions options{};
    options.staggerUs = 30'000u;
    recorder.BeginChange(kStartUs);
    for (uint64_t id = 1u; id <= 3u; ++id)
    {
        recorder.RecordBefore(id, Row(static_cast<float>(id) * 28.0f));
        recorder.RecordAfter(id, Row(static_cast<float>(id + 2u) * 28.0f));
    }
    recorder.CommitChange(kAnimate, options);
    const uint64_t at = kStartUs + Ms(45);
    Require(recorder.ItemVisual(1u, at).dy > -56.0f, "the first item starts at once");
    Require(recorder.ItemVisual(2u, at).dy > -56.0f, "the second item starts after one stagger step (30 ms)");
    Require(recorder.ItemVisual(3u, at).dy == -56.0f, "the third item holds its place until two steps (60 ms)");
    Require(recorder.ItemVisual(3u, kStartUs + Ms(90)).dy > -56.0f, "the third item moves after its delay");
}

void TestLayoutTransitionReducedMotionLandsAtOnce()
{
    LayoutTransitionRecorder recorder;
    MoveRow(recorder, kStartUs, 28.0f, 112.0f, kReduced);
    Require(recorder.IsAtRest() && recorder.ItemVisual(1u, kStartUs).dy == 0.0f, "reduced motion (remove) lands a moved item at once");
    recorder.BeginChange(kStartUs);
    recorder.RecordBefore(2u, Row(0.0f));
    recorder.CommitChange(kReduced);
    Require(recorder.Ghosts().empty() && recorder.IsAtRest(), "reduced motion keeps no ghost");
    Require(! recorder.ChangeBands(LayoutBandChange{3u, 2u, 0u, 56.0f, false}, kStartUs, kReduced) && recorder.BandOffsetAt(9u, kStartUs) == 0.0f,
            "reduced motion lands a band at once");
    Require(recorder.NextWake(kStartUs).kind == DxUi::Detail::MotionWake::Kind::None, "reduced motion asks for no frame");
    // A glide in flight when reduced motion turns on lands at the next advance.
    MoveRow(recorder, kStartUs, 28.0f, 112.0f);
    Require(! recorder.Advance(kStartUs + Ms(16), kReduced) && recorder.IsAtRest(), "a glide in flight lands under reduced motion");
}

void TestLayoutTransitionBuffersAreReused()
{
    LayoutTransitionRecorder recorder;
    const auto run = [&recorder](uint64_t nowUs, float shift) noexcept
    {
        recorder.BeginChange(nowUs);
        for (uint64_t id = 0u; id < 40u; ++id)
        {
            recorder.RecordBefore(id, Row(static_cast<float>(id) * 28.0f));
            recorder.RecordAfter(id, Row((static_cast<float>(id) * 28.0f) + shift));
        }
        recorder.CommitChange(kAnimate);
    };
    run(kStartUs, 56.0f);
    recorder.Land();
    run(kStartUs + Ms(2000), -56.0f);
    const size_t bytes = recorder.HeapBytes();
    Require(bytes > 0u, "the item buffers hold the shown items");
    recorder.Land();
    run(kStartUs + Ms(4000), 56.0f);
    Require(recorder.HeapBytes() == bytes, "a second run of the same size does not grow the buffers");
    // A retarget of the same size mid-glide reuses them too.
    run(kStartUs + Ms(4100), -28.0f);
    Require(recorder.HeapBytes() == bytes, "a retarget of the same size does not grow the buffers");
    recorder.Release();
    Require(recorder.HeapBytes() == 0u, "Release frees the buffers");
    // The bands hold no heap at all.
    LayoutTransitionRecorder bands;
    static_cast<void>(bands.ChangeBands(LayoutBandChange{3u, 5000u, 0u, 140000.0f, false}, kStartUs, kAnimate));
    Require(bands.HeapBytes() == 0u && bands.BandCount() == 1u, "a band rule costs no heap, whatever the number of rows it moves");
}

void TestLayoutTransitionBandsMoveAndMergeContinuously()
{
    LayoutTransitionRecorder recorder;
    // Expand: 3 rows of 28 inserted at row 5. Rows from 8 on start 84 higher; rows 5 to 7 are revealed.
    Require(recorder.ChangeBands(LayoutBandChange{5u, 3u, 0u, 84.0f, false}, kStartUs, kAnimate), "an insertion starts a band");
    Require(recorder.BandOffsetAt(4u, kStartUs) == 0.0f, "rows above the change do not move");
    Require(recorder.BandOffsetAt(8u, kStartUs) == -84.0f && recorder.BandOffsetAt(5u, kStartUs) == -84.0f, "rows from the change on start where they were");
    Require(recorder.BandOffsetAt(9'999u, kStartUs) == -84.0f, "a row far below the viewport glides with its band");
    std::array<LayoutBandSample, LayoutTransitionRecorder::kMaxBands> samples{};
    Require(recorder.SampleBands(kStartUs, samples) == 1u && samples[0].kind == LayoutBandKind::Reveal && samples[0].from == 5u && samples[0].key == 8u &&
                samples[0].fraction == 0.0f,
            "the revealed rows start hidden");

    // About half way the same row collapses again: one band from row 5, whose offset continues from the rows' place.
    const uint64_t retargetUs = kStartUs + Ms(160);
    static_cast<void>(recorder.SampleBands(retargetUs, samples));
    const LayoutBandSample before = samples[0];
    Require(before.offset > -84.0f && before.offset < 0.0f && before.velocity > 0.0f, "the band moves");
    Require(recorder.ChangeBands(LayoutBandChange{5u, 0u, 3u, 84.0f, true}, retargetUs, kAnimate), "a removal mid-glide moves on");
    Require(recorder.SampleBands(retargetUs, samples) == 1u, "the bands of one key merge");
    const LayoutBandSample after = samples[0];
    Require(after.from == 5u && after.key == 5u && after.kind == LayoutBandKind::Ghost, "the merged band starts at the collapsed row");
    // Row 8 before is row 5 after: its place is unchanged (layout moved it up by 84, the offset grew by 84).
    Require(std::fabs((after.offset - 84.0f) - before.offset) <= 0.5f, "the rows below keep their place through the retarget");
    Require(std::fabs(after.velocity - before.velocity) <= 1.0e-3f * (std::max)(1.0f, std::fabs(before.velocity)), "the rows below keep their velocity");
    // Round 4 (third review, finding 3): the adopter's picture holds the leaving rows at the revealed rows' fade, so the Ghost
    // band's fade starts at 1 and follows its offset from where it started: the rows' opacity continues from before.fraction.
    Require(after.fraction == 1.0f, "the picture of the leaving rows starts at the opacity they were drawn with");
    // Later the rows' opacity is their offset over the extent, as before round 4, except that it never rises above the fade
    // they had (the reversal's velocity first carries the offset past where it started; before, the picture brightened then).
    for (const uint64_t laterUs : {retargetUs + Ms(40), retargetUs + Ms(200)})
    {
        static_cast<void>(recorder.SampleBands(laterUs, samples));
        const float expected = (std::clamp)((std::min)(before.fraction, samples[0].offset / 84.0f), 0.0f, 1.0f);
        Require(std::fabs((before.fraction * samples[0].fraction) - expected) <= 1.0e-4f,
                "the leaving rows' opacity continues from the revealed rows' (their offset over the extent, at most their fade)");
    }
    Require(recorder.HasGhostBand(), "a removal drawn from a picture is a Ghost band");

    // A second change elsewhere drops the picture (one at a time) and moves the band's indices through it.
    Require(recorder.ChangeBands(LayoutBandChange{2u, 1u, 0u, 28.0f, false}, retargetUs + Ms(10), kAnimate), "a second change adds a band");
    Require(! recorder.HasGhostBand() && recorder.BandCount() == 2u, "a later change drops the earlier picture");
    Require(recorder.SampleBands(retargetUs + Ms(10), samples) == 2u && samples[0].from == 2u && samples[1].from == 6u, "bands are ordered and moved");
    const uint64_t settle = recorder.SettleUs();
    Require(! recorder.Advance(settle, kAnimate) && recorder.BandOffsetAt(100u, settle) == 0.0f && recorder.BandCount() == 0u, "the bands land at settle");
}

// Point 3b: a band lands once its offset is within the distance a pixel can show (half a device pixel), not the token's 0.001
// DIP: no frame is asked for motion nobody can see. The numbers for a 10-row and a 200-row expand at 100% (28 DIP rows).
void TestLayoutTransitionBandsSettleWithinHalfAPixel()
{
    constexpr float kHalfPixelDip = 0.5f; // at 100%
    constexpr uint64_t kFrameUs   = 16'667u;
    for (const uint64_t rows : {uint64_t{10u}, uint64_t{200u}})
    {
        const float extent = 28.0f * static_cast<float>(rows);
        uint64_t settleUs[2]{};
        size_t ticks[2]{};
        for (size_t form = 0u; form < 2u; ++form)
        {
            LayoutTransitionRecorder recorder;
            const LayoutBandChange change{.at = 1u, .inserted = rows, .extent = extent, .settleDistance = form == 0u ? kHalfPixelDip : 0.0f};
            Require(recorder.ChangeBands(change, kStartUs, kAnimate), "an expand starts a band");
            settleUs[form] = recorder.SettleUs() - kStartUs;
            // Frames at 60 Hz: each asks the next while the band moves.
            for (uint64_t nowUs = kStartUs + kFrameUs; recorder.Advance(nowUs, kAnimate); nowUs += kFrameUs)
                ++ticks[form];
            Require(recorder.IsAtRest() && recorder.NextWake(kStartUs + settleUs[form] + 1u).kind == DxUi::Detail::MotionWake::Kind::None,
                    "a landed band asks for nothing");
        }
        // At the landing the rows are within half a pixel of their layout (drawn rounded to whole pixels: no visible jump).
        LayoutTransitionRecorder recorder;
        static_cast<void>(
            recorder.ChangeBands(LayoutBandChange{.at = 1u, .inserted = rows, .extent = extent, .settleDistance = kHalfPixelDip}, kStartUs, kAnimate));
        const uint64_t settle = recorder.SettleUs();
        Require(std::fabs(recorder.BandOffsetAt(2u, settle - 1u)) <= kHalfPixelDip + 1.0e-3f, "the rows land within half a pixel of their layout");
        Require(settleUs[0] < settleUs[1] && ticks[0] < ticks[1], "landing at half a pixel asks fewer frames than the token's epsilon");
        // The Tree draws a band as a drawer that stops at its place (no overshoot drawn) and lands at the first frame that
        // draws it there: the first 60 Hz frame whose offset is within half a pixel of rest or past it.
        size_t drawerTicks = 0u;
        for (uint64_t nowUs = kStartUs + kFrameUs; recorder.BandOffsetAt(2u, nowUs) < -kHalfPixelDip; nowUs += kFrameUs)
            ++drawerTicks;
        ++drawerTicks; // the frame that lands
        Require(drawerTicks < ticks[0], "a drawer lands before its spring settles");
        std::cout << "W5.5 settle: " << rows << "-row expand (" << extent << " DIP) at 100%: the spring lands after " << settleUs[0] / 1'000u << " ms in "
                  << ticks[0] << " ticks at 60 Hz (the token's 0.001 DIP epsilon: " << settleUs[1] / 1'000u << " ms, " << ticks[1]
                  << " ticks); the Tree's drawer is at its place after " << drawerTicks << " ticks (" << drawerTicks * kFrameUs / 1'000u << " ms)\n";
    }
}
