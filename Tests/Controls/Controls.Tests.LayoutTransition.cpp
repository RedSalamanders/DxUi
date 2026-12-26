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
constexpr MotionPolicy kReduce{true, DxUi::MotionMode::Reduce};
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

void TestLayoutTransitionReduceKeepsOnlyTheFadeOfAnItemThatAppears()
{
    // Item 1 moves, item 2 leaves, item 3 appears.
    const auto change = [](LayoutTransitionRecorder& recorder, uint64_t nowUs, const MotionPolicy& policy)
    {
        recorder.BeginChange(nowUs);
        recorder.RecordBefore(1u, Row(0.0f));
        recorder.RecordBefore(2u, Row(28.0f));
        recorder.RecordAfter(1u, Row(56.0f));
        recorder.RecordAfter(3u, Row(0.0f));
        recorder.CommitChange(policy);
    };
    const uint64_t fadeEndUs = kStartUs + DxUi::Detail::GetMotionSpec(DxUi::Detail::MotionToken::CurveFade).durationUs;
    {
        LayoutTransitionRecorder recorder;
        change(recorder, kStartUs, kReduce);
        Require(recorder.MovingItemCount() == 1u && recorder.ItemVisual(1u, kStartUs).dy == 0.0f, "Reduce: a moved item is at its layout at once");
        Require(recorder.Ghosts().empty(), "Reduce: an item that leaves is gone at once");
        const auto start  = recorder.ItemVisual(3u, kStartUs);
        const auto middle = recorder.ItemVisual(3u, kStartUs + Ms(70));
        Require(start.opacity == 0.0f && middle.opacity > 0.0f && middle.opacity < 1.0f, "Reduce: an item that appears fades in");
        Require(start.scale == 1.0f && middle.scale == 1.0f && middle.dx == 0.0f && middle.dy == 0.0f, "Reduce: it is at its place and size at once");
        Require(recorder.SettleUs() == fadeEndUs, "Reduce: the change lasts as long as its fade");
        Require(recorder.NextWake(kStartUs + Ms(70)).kind == DxUi::Detail::MotionWake::Kind::Frame, "Reduce: the fade asks for frames");
        Require(recorder.Advance(fadeEndUs - 1u, kReduce) && ! recorder.Advance(fadeEndUs, kReduce) && recorder.IsAtRest(),
                "Reduce: it lands at the fade's end");
        Require(recorder.NextWake(fadeEndUs).kind == DxUi::Detail::MotionWake::Kind::None, "Reduce: nothing is asked after it");
        MoveRow(recorder, kStartUs, 28.0f, 112.0f, kReduce);
        Require(recorder.IsAtRest(), "Reduce: a change that only moves items asks for no frame");
    }
    {
        // The stagger is a delay: it holds a fade back under Reduce too, and an item that landed keeps its step.
        LayoutTransitionRecorder recorder;
        LayoutTransitionOptions options{};
        options.staggerUs = 30'000u;
        recorder.BeginChange(kStartUs);
        recorder.RecordBefore(1u, Row(0.0f));
        recorder.RecordAfter(1u, Row(56.0f));
        recorder.RecordAfter(3u, Row(0.0f));
        recorder.CommitChange(kReduce, options);
        Require(recorder.ItemVisual(1u, kStartUs).dy == 0.0f && recorder.ItemVisual(3u, kStartUs + Ms(30)).opacity == 0.0f &&
                    recorder.ItemVisual(3u, kStartUs + Ms(60)).opacity > 0.0f && recorder.SettleUs() == fadeEndUs + Ms(30),
                "Reduce: the stagger delays a fade by the items before it");
    }
    {
        // Full to Reduce in mid-motion, a band beside the items.
        LayoutTransitionRecorder recorder;
        change(recorder, kStartUs, kAnimate);
        static_cast<void>(recorder.ChangeBands(LayoutBandChange{3u, 2u, 0u, 56.0f, false}, kStartUs, kAnimate));
        const uint64_t at = kStartUs + Ms(48);
        const auto before = recorder.ItemVisual(3u, at);
        Require(before.scale < 1.0f && recorder.ItemVisual(1u, at).dy != 0.0f && recorder.Ghosts().size() == 1u, "full motion is in flight at the turn");
        Require(recorder.Advance(at, kReduce), "the turn to Reduce keeps a fade in flight");
        const auto after = recorder.ItemVisual(3u, at);
        Require(after.opacity == before.opacity && after.scale == 1.0f, "the fade goes on from its opacity, at the item's size");
        Require(recorder.ItemVisual(1u, at).dy == 0.0f && recorder.Ghosts().empty() && recorder.BandCount() == 0u, "the turn lands what moves");
        Require(recorder.SettleUs() == fadeEndUs, "the turn leaves the fade's end as the settle instant");
        // Reduce to Full: the fade goes on; a change under Full neither resizes it nor restarts it, and the next one after it grows.
        Require(recorder.Advance(at, kAnimate) && recorder.ItemVisual(3u, at).scale == 1.0f, "the turn to full motion changes no fade in flight");
        recorder.BeginChange(at);
        recorder.RecordBefore(3u, Row(0.0f));
        recorder.RecordAfter(3u, Row(28.0f));
        recorder.CommitChange(kAnimate);
        const auto retargeted = recorder.ItemVisual(3u, at);
        Require(retargeted.scale == 1.0f && retargeted.opacity == before.opacity && retargeted.dy == -28.0f,
                "a change under full motion keeps the size it has");
        recorder.Land();
        change(recorder, kStartUs + Ms(1000), kAnimate);
        Require(recorder.ItemVisual(3u, kStartUs + Ms(1000)).scale < 1.0f, "once the fade landed an item grows in again");
    }
    {
        // Full to Reduce with no Advance before the next change: an item that moves at a velocity is at its new layout.
        LayoutTransitionRecorder recorder;
        change(recorder, kStartUs, kAnimate);
        const uint64_t at = kStartUs + Ms(48);
        const auto before = recorder.ItemVisual(3u, at);
        Require(recorder.ItemVisual(1u, at).velocityY != 0.0f, "an item moves when the theme turns");
        recorder.BeginChange(at);
        recorder.RecordBefore(1u, Row(56.0f));
        recorder.RecordBefore(3u, Row(0.0f));
        recorder.RecordAfter(1u, Row(84.0f));
        recorder.RecordAfter(3u, Row(0.0f));
        recorder.CommitChange(kReduce);
        const auto moved = recorder.ItemVisual(1u, at);
        const auto after = recorder.ItemVisual(3u, at);
        Require(moved.dy == 0.0f && moved.velocityY == 0.0f && recorder.Ghosts().empty(), "a change under Reduce lands what moved at a velocity");
        Require(after.opacity == before.opacity && after.scale == 1.0f && recorder.SettleUs() == fadeEndUs, "that change leaves the fade its end");
    }
    {
        LayoutTransitionRecorder recorder;
        change(recorder, kStartUs, kReduce);
        Require(! recorder.Advance(kStartUs + Ms(16), kReduced) && recorder.IsAtRest(), "the turn from Reduce to Remove lands the fade");
        change(recorder, kStartUs, kAnimate);
        Require(! recorder.Advance(kStartUs + Ms(200), kReduce) && recorder.IsAtRest(), "the turn to Reduce lands a glide with no fade left");
    }
}

// An item fades in under Reduce, at its size; the theme turns to full motion and, while that fade is in flight, another item leaves:
// its ghost fades at its size too. A change after the first fade's end and before the ghost's leaves the ghost at the size it has.
void TestLayoutTransitionGhostKeepsItsSizeAfterReduce()
{
    LayoutTransitionRecorder recorder;
    recorder.BeginChange(kStartUs);
    recorder.RecordBefore(1u, Row(0.0f));
    recorder.RecordBefore(2u, Row(28.0f));
    recorder.RecordAfter(1u, Row(0.0f));
    recorder.RecordAfter(2u, Row(28.0f));
    recorder.RecordAfter(3u, Row(56.0f));
    recorder.CommitChange(kReduce);
    const uint64_t leavesUs = kStartUs + Ms(70);
    recorder.BeginChange(leavesUs);
    recorder.RecordBefore(1u, Row(0.0f));
    recorder.RecordBefore(2u, Row(28.0f));
    recorder.RecordBefore(3u, Row(56.0f));
    recorder.RecordAfter(1u, Row(0.0f));
    recorder.RecordAfter(3u, Row(56.0f));
    recorder.CommitChange(kAnimate);
    Require(recorder.Ghosts().size() == 1u && recorder.GhostVisual(recorder.Ghosts()[0], leavesUs).scale == 1.0f,
            "an item that leaves during a fade at the items' size keeps its size");
    const uint64_t thirdUs = kStartUs + Ms(150);
    Require(recorder.Advance(thirdUs, kAnimate), "the ghost outlasts the first fade");
    const auto before = recorder.GhostVisual(recorder.Ghosts()[0], thirdUs);
    Require(recorder.ItemVisual(3u, thirdUs).opacity == 1.0f && before.opacity > 0.0f && before.opacity < 1.0f, "only the ghost is in flight");
    const auto appear = [&recorder](uint64_t nowUs, uint64_t id)
    {
        recorder.BeginChange(nowUs);
        recorder.RecordBefore(1u, Row(0.0f));
        recorder.RecordBefore(3u, Row(56.0f));
        recorder.RecordAfter(1u, Row(0.0f));
        recorder.RecordAfter(3u, Row(56.0f));
        recorder.RecordAfter(id, Row(84.0f));
        recorder.CommitChange(kAnimate);
    };
    appear(thirdUs, 4u);
    Require(recorder.Ghosts().size() == 1u, "the ghost goes on through the third change");
    const auto after = recorder.GhostVisual(recorder.Ghosts()[0], thirdUs);
    Require(after.opacity == before.opacity && after.scale == before.scale, "a ghost in flight does not change its size at a later change");
    Require(recorder.ItemVisual(4u, thirdUs).scale == 1.0f, "an item added while it fades is at its size too");
    // Once nothing that fades at its size is in flight, items grow again.
    const uint64_t laterUs = kStartUs + Ms(1000);
    Require(! recorder.Advance(laterUs, kAnimate), "every fade landed");
    appear(laterUs, 5u);
    Require(recorder.ItemVisual(5u, laterUs).scale < 1.0f, "once the last of these fades landed an item grows in again");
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

namespace
{
// Round 5: an item as the bands place it at nowUs: the sum of the offsets and velocities of the bands from at or before it, and
// the product of the fractions of the Reveal bands whose revealed range [from, key) holds it.
struct BandItem
{
    float offset   = 0.0f;
    float velocity = 0.0f;
    float opacity  = 1.0f;
};
[[nodiscard]] BandItem BandItemAt(const LayoutTransitionRecorder& recorder, uint64_t index, uint64_t nowUs) noexcept
{
    std::array<LayoutBandSample, LayoutTransitionRecorder::kMaxBands> samples{};
    const size_t count = recorder.SampleBands(nowUs, samples);
    BandItem item;
    for (size_t band = 0u; band < count && samples[band].from <= index; ++band)
    {
        item.offset += samples[band].offset;
        item.velocity += samples[band].velocity;
        if (samples[band].kind == LayoutBandKind::Reveal && index < samples[band].key)
            item.opacity *= samples[band].fraction;
    }
    return item;
}

// Round 5: applies `change` at nowUs and requires every item [0, count) shown before it and kept by it to be drawn at the same
// place, with the same velocity and the same opacity just after (its layout moved by the change's extent past it).
void RequireNothingJumps(LayoutTransitionRecorder& recorder, const LayoutBandChange& change, uint64_t nowUs, uint64_t count, const char* what)
{
    std::array<BandItem, 64> before{};
    Require(count <= before.size(), "the continuity check covers at most 64 items");
    for (uint64_t index = 0u; index < count; ++index)
        before[index] = BandItemAt(recorder, index, nowUs);
    static_cast<void>(recorder.ChangeBands(change, nowUs, kAnimate));
    bool same = true;
    for (uint64_t index = 0u; index < count; ++index)
    {
        if (change.removed != 0u && index >= change.at && index < change.at + change.removed)
            continue; // a removed item: the adopter's picture holds it
        const bool moved     = change.removed != 0u ? index >= change.at + change.removed : index >= change.at;
        const uint64_t next  = ! moved ? index : (change.removed != 0u ? index - change.removed : index + change.inserted);
        const float layout   = ! moved ? 0.0f : (change.removed != 0u ? -change.extent : change.extent);
        const BandItem after = BandItemAt(recorder, next, nowUs);
        const bool place     = std::fabs((after.offset + layout) - before[index].offset) <= 1.0e-3f;
        const bool velocity  = std::fabs(after.velocity - before[index].velocity) <= 1.0e-3f * (std::max)(1.0f, std::fabs(before[index].velocity));
        const bool opacity   = std::fabs(after.opacity - before[index].opacity) <= 1.0e-4f;
        if (place && velocity && opacity)
            continue;
        std::cout << "  " << what << ": item " << index << " (then " << next << ") drawn at " << before[index].offset << " -> " << (after.offset + layout)
                  << " DIP from its old layout, velocity " << before[index].velocity << " -> " << after.velocity << ", opacity " << before[index].opacity
                  << " -> " << after.opacity << "\n";
        same = false;
    }
    Require(same, what);
}
} // namespace

// Round 5, finding 1: two bands of one key whose `from` differs are not merged: the items between the two `from`s moved by the
// earlier band only, and keep moving by it. (a) A panel: a child of 28 inserted at index 5, and 100 ms later one of 40 at
// index 6 (two appends in a row: the earlier key 6 moves to 7, the new key). (b) The Tree: folder H (10 rows of 28 at row 1) is
// expanded, and 120 ms later C, its last child (row 10), expands with 3 rows (the new key equals H's moved key).
void TestLayoutTransitionBandsInsertAtTheEndOfARevealedRange()
{
    {
        LayoutTransitionRecorder recorder;
        Require(recorder.ChangeBands(LayoutBandChange{.at = 5u, .inserted = 1u, .extent = 28.0f}, kStartUs, kAnimate), "(a) the first append glides");
        RequireNothingJumps(recorder,
                            LayoutBandChange{.at = 6u, .inserted = 1u, .extent = 40.0f},
                            kStartUs + Ms(100),
                            12u,
                            "W5.5 r5 finding 1 (a): a second append in mid-glide moves no shown item and keeps the first child's fade");
        Require(BandItemAt(recorder, 6u, kStartUs + Ms(100)).opacity == 0.0f, "(a) the second child starts hidden");
    }
    {
        LayoutTransitionRecorder recorder;
        Require(recorder.ChangeBands(LayoutBandChange{.at = 1u, .inserted = 10u, .extent = 280.0f}, kStartUs, kAnimate), "(b) H expands");
        RequireNothingJumps(recorder,
                            LayoutBandChange{.at = 11u, .inserted = 3u, .extent = 84.0f},
                            kStartUs + Ms(120),
                            20u,
                            "W5.5 r5 finding 1 (b): expanding the last child of a folder still revealing moves none of its rows and keeps their fade");
        Require(BandItemAt(recorder, 11u, kStartUs + Ms(120)).opacity == 0.0f, "(b) C's rows start hidden");
    }
}

// Round 5, finding 1: a removal whose run ends at an enclosing band's key. H's 12 rows (its last child C open with 2) are
// revealed from row 1; 50 ms later, H still more than 56 DIP from its place, C collapses (2 rows at row 11, drawn from a
// picture). H's rows keep their place and fade, the rows below keep theirs, and the picture starts at the fade it holds.
void TestLayoutTransitionBandsRemoveARunThatEndsAtAnEnclosingKey()
{
    LayoutTransitionRecorder recorder;
    Require(recorder.ChangeBands(LayoutBandChange{.at = 1u, .inserted = 12u, .extent = 336.0f}, kStartUs, kAnimate), "H expands");
    const uint64_t collapseUs = kStartUs + Ms(50);
    Require(BandItemAt(recorder, 13u, collapseUs).offset < -56.0f, "H is still more than C's rows from its place");
    RequireNothingJumps(recorder,
                        LayoutBandChange{.at = 11u, .removed = 2u, .extent = 56.0f, .ghost = true},
                        collapseUs,
                        24u,
                        "W5.5 r5 finding 1 (collapse): collapsing the last child of a folder still revealing moves none of the shown rows");
    std::array<LayoutBandSample, LayoutTransitionRecorder::kMaxBands> samples{};
    const size_t count = recorder.SampleBands(collapseUs, samples);
    bool picture       = false;
    for (size_t band = 0u; band < count; ++band)
        picture = picture || (samples[band].kind == LayoutBandKind::Ghost && samples[band].fraction == 1.0f && samples[band].offset > 0.0f);
    Require(picture, "W5.5 r5 finding 1 (collapse): the picture of C's rows starts at the opacity it holds, below its place");
}

// Round 5, finding 1: the merges the rule keeps. A reversal (expand then collapse, collapse then expand) and a collapse whose
// run holds inner bands still merge into one band, and nothing shown jumps.
void TestLayoutTransitionBandsReversalsAndInnerBandsStillMerge()
{
    {
        LayoutTransitionRecorder recorder;
        static_cast<void>(recorder.ChangeBands(LayoutBandChange{.at = 5u, .inserted = 3u, .extent = 84.0f}, kStartUs, kAnimate));
        RequireNothingJumps(
            recorder, LayoutBandChange{.at = 5u, .removed = 3u, .extent = 84.0f, .ghost = true}, kStartUs + Ms(160), 16u, "expand then collapse");
        Require(recorder.BandCount() == 1u, "a collapse that reverses an expansion merges with it");
    }
    {
        LayoutTransitionRecorder recorder;
        static_cast<void>(recorder.ChangeBands(LayoutBandChange{.at = 5u, .removed = 3u, .extent = 84.0f, .ghost = true}, kStartUs, kAnimate));
        std::array<LayoutBandSample, LayoutTransitionRecorder::kMaxBands> samples{};
        static_cast<void>(recorder.SampleBands(kStartUs + Ms(100), samples));
        const float picture = samples[0].fraction;
        RequireNothingJumps(recorder, LayoutBandChange{.at = 5u, .inserted = 3u, .extent = 84.0f}, kStartUs + Ms(100), 16u, "collapse then expand");
        Require(recorder.BandCount() == 1u, "an expansion that reverses a collapse merges with it");
        Require(std::fabs(BandItemAt(recorder, 5u, kStartUs + Ms(100)).opacity - picture) <= 1.0e-4f, "the rows come back at the picture's fade");
    }
    {
        LayoutTransitionRecorder recorder;
        static_cast<void>(recorder.ChangeBands(LayoutBandChange{.at = 1u, .inserted = 5u, .extent = 140.0f}, kStartUs, kAnimate));
        static_cast<void>(recorder.ChangeBands(LayoutBandChange{.at = 3u, .inserted = 5u, .extent = 140.0f}, kStartUs + Ms(100), kAnimate));
        RequireNothingJumps(
            recorder, LayoutBandChange{.at = 1u, .removed = 10u, .extent = 280.0f, .ghost = true}, kStartUs + Ms(150), 20u, "a collapse over an inner band");
        Require(recorder.BandCount() == 1u, "the bands inside a collapsed run merge into the collapse's");
    }
}

// Round 5, finding 3: a reveal that starts below its place. A lazily loading delegate: F's 10 rows (280 DIP) collapse at t = 0
// and its picture fades; at 100 ms F expands again and the reload gives 2 rows. The merged band starts above 0 (the rows below
// are still below their place): its rows appear in the picture's place at the picture's fade, not at full opacity at once.
void TestLayoutTransitionBandsRevealFromBelowItsPlace()
{
    LayoutTransitionRecorder recorder;
    Require(recorder.ChangeBands(LayoutBandChange{.at = 1u, .removed = 10u, .extent = 280.0f, .ghost = true}, kStartUs, kAnimate), "F collapses");
    const uint64_t reloadUs = kStartUs + Ms(100);
    std::array<LayoutBandSample, LayoutTransitionRecorder::kMaxBands> samples{};
    Require(recorder.SampleBands(reloadUs, samples) == 1u && samples[0].offset > 56.0f, "the picture is still more than the reload's rows from rest");
    const LayoutBandSample picture = samples[0];
    RequireNothingJumps(recorder, LayoutBandChange{.at = 1u, .inserted = 2u, .extent = 56.0f}, reloadUs, 16u, "W5.5 r5 finding 3: the reload moves no row");
    Require(recorder.SampleBands(reloadUs, samples) == 1u && samples[0].kind == LayoutBandKind::Reveal, "one Reveal band");
    std::cout << "W5.5 r5 finding 3: the picture at offset " << picture.offset << " and fade " << picture.fraction << "; the reload's band at offset "
              << samples[0].offset << " and fade " << samples[0].fraction << "\n";
    Require(std::fabs(samples[0].fraction - picture.fraction) <= 1.0e-4f, "W5.5 r5 finding 3: the reloaded rows start at the fade the picture had");
    // The adopter draws a band on the side of its start: this one from below its place, where the rows below are drawn.
    Require(samples[0].start == samples[0].offset && samples[0].start > 0.0f && picture.start == 280.0f, "W5.5 r5 finding 3: each band reports its start");
    float previous = samples[0].fraction;
    for (uint64_t laterUs = reloadUs + Ms(16); laterUs < recorder.SettleUs(); laterUs += Ms(16))
    {
        // Up to the band's first arrival: past it the spring's overshoot and return are not drawn (the adopter lands it there).
        if (recorder.SampleBands(laterUs, samples) == 0u || samples[0].offset <= 0.0f)
            break;
        if (samples[0].fraction + 1.0e-5f < previous)
            std::cout << "  at " << (laterUs - reloadUs) / 1'000u << " ms: offset " << samples[0].offset << ", fade " << previous << " -> "
                      << samples[0].fraction << "\n";
        Require(samples[0].fraction + 1.0e-5f >= previous, "W5.5 r5 finding 3: the reloaded rows' fade only rises");
        previous = samples[0].fraction;
    }
}
