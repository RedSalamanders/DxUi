#include "DxUi.LayoutTransition.h"

#include "DxUi.AnimatedAssignment.h"

#include <DxUi/Failure.h>

#include <algorithm>
#include <cmath>
#include <new>

namespace DxUi::Detail
{
namespace
{
#if DXUI_ENABLE_DIAGNOSTICS
thread_local float t_layoutGlideFrozen = -1.0f;
#endif
} // namespace

float LayoutGlideFrozenProgress() noexcept
{
#if DXUI_ENABLE_DIAGNOSTICS
    return t_layoutGlideFrozen;
#else
    return -1.0f;
#endif
}

#if DXUI_ENABLE_DIAGNOSTICS
void SetLayoutGlideFrozenForTest(std::optional<float> progress) noexcept
{
    t_layoutGlideFrozen = progress ? std::clamp(*progress, 0.0f, 1.0f) : -1.0f;
}
#endif

namespace
{
// A motion at nowUs with no settle solve: its target once the recorder's settle instant passed, its start value during a
// stagger delay, the probe's or the layout glide seam's frozen progress for a harness capture (MotionProbe,
// SetLayoutGlideFrozenForTest), else its closed form.
[[nodiscard]] MotionSample SampleLayoutMotion(const MotionValue& motion, uint64_t settleUs, uint64_t nowUs) noexcept
{
    if (motion.IsAtRest() || nowUs >= settleUs)
        return MotionSample{motion.Target(), 0.0f};
    if (const float frozen = (std::max)(FrozenMotionProgress(), LayoutGlideFrozenProgress()); frozen >= 0.0f)
    {
        const float start = motion.SampleUnlanded(motion.StartUs()).value;
        return MotionSample{start + frozen * (motion.Target() - start), 0.0f};
    }
    if (nowUs < motion.StartUs())
        return MotionSample{motion.SampleUnlanded(motion.StartUs()).value, 0.0f};
    if (GetMotionSpec(motion.Token()).IsSpring())
        return motion.SampleUnlanded(nowUs);
    return motion.SampleAt(nowUs);
}

[[nodiscard]] float ClampUnit(float value) noexcept
{
    return value <= 0.0f ? 0.0f : (value >= 1.0f ? 1.0f : value);
}

// Storage grows at a change only (allocation failure is fatal, Core_FailureHandling.md).
template <typename T, typename Value> void Append(std::vector<T>& values, Value&& value) noexcept
{
    try
    {
        values.push_back(std::forward<Value>(value));
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }
}
} // namespace

void LayoutTransitionRecorder::BeginChange(uint64_t nowUs) noexcept
{
    _before.clear();
    _after.clear();
    _changeUs = nowUs;
}

void LayoutTransitionRecorder::RecordBefore(uint64_t id, const LayoutRect& layout) noexcept
{
    Before before{};
    before.id     = id;
    before.visual = layout;
    if (const Moving* const moving = FindMoving(id))
    {
        const MotionSample x = SampleLayoutMotion(moving->x, _settleUs, _changeUs);
        const MotionSample y = SampleLayoutMotion(moving->y, _settleUs, _changeUs);
        before.visual.left += x.value;
        before.visual.right += x.value;
        before.visual.top += y.value;
        before.visual.bottom += y.value;
        before.velocityX = x.velocity;
        before.velocityY = y.velocity;
        before.appear    = moving->appear;
    }
    Append(_before, before);
}

void LayoutTransitionRecorder::RecordAfter(uint64_t id, const LayoutRect& layout) noexcept
{
    Append(_after, After{id, layout});
}

void LayoutTransitionRecorder::NoteSettle(const MotionValue& motion) noexcept
{
    if (! motion.IsAtRest())
        _itemSettleUs = (std::max)(_itemSettleUs, motion.SettleUs());
}

void LayoutTransitionRecorder::CommitChange(const MotionPolicy& policy, const LayoutTransitionOptions& options) noexcept
{
    const bool moves = policy.Allows(MotionClass::Spatial);
    // W5.14: a size lands where places do. A fade that began or went on at the item's size keeps it, a ghost's as an item's: a
    // change under full motion grows its items only once no such fade is in flight, so no size jumps.
    const auto inFlight = [this](const MotionValue& fade) noexcept { return ! fade.IsAtRest() && _changeUs < fade.SettleUs(); };
    const bool fadesAtSize =
        _appearScaleFrom == 1.0f && (std::any_of(_moving.begin(), _moving.end(), [&](const Moving& moving) noexcept { return inFlight(moving.appear); }) ||
                                     std::any_of(_ghosts.begin(), _ghosts.end(), [&](const LayoutGhost& ghost) noexcept { return inFlight(ghost.fade); }));
    _appearScaleFrom = moves && ! fadesAtSize ? options.appearScaleFrom : 1.0f;
    if (! policy.Allows(MotionClass::Fade))
    {
        _moving.clear();
        _ghosts.clear();
        _itemSettleUs = 0u;
        _settleUs     = _bandSettleUs;
        return;
    }
    const uint64_t nowUs = _changeUs;
    const auto byId      = [](const auto& left, const auto& right) noexcept { return left.id < right.id; };
    std::sort(_before.begin(), _before.end(), byId);
    _nextMoving.clear();
    _nextGhosts.clear();
    _itemSettleUs = 0u;
    try
    {
        // W5.5 slice B1 (a panel's second change after its glide landed allocated): the two moving buffers trade places at
        // every change, so both are sized at once; otherwise the second change of the same size grew the other one.
        _nextMoving.reserve(_after.size());
        _moving.reserve(_after.size());
    }
    catch (const std::bad_alloc&)
    {
        Failure::FailAllocation();
    }

    uint64_t order = 0u;
    for (const After& after : _after)
    {
        Moving next{};
        next.id              = after.id;
        const uint64_t delay = static_cast<uint64_t>(options.staggerUs) * order;
        bool animated        = false;
        const auto found =
            std::lower_bound(_before.begin(), _before.end(), after.id, [](const Before& before, uint64_t id) noexcept { return before.id < id; });
        if (found != _before.end() && found->id == after.id)
        {
            found->matched = true;
            // A moved item: from its visual place before to its layout now, a moving one with its velocity (never delayed).
            const auto glide = [&](MotionValue& axis, float from, float velocity) noexcept
            {
                if (from == 0.0f && velocity == 0.0f)
                    return;
                if (velocity == 0.0f && delay != 0u)
                    axis.Start(from, 0.0f, nowUs, delay, policy);
                else
                    axis.Launch(from, velocity, 0.0f, nowUs, policy, MotionToken::SpringSpatial);
                animated = true;
            };
            glide(next.x, found->visual.left - after.layout.left, found->velocityX);
            glide(next.y, found->visual.top - after.layout.top, found->velocityY);
            next.appear = found->appear; // an item still appearing keeps appearing
        }
        else
        {
            // An inserted item fades and scales in; one that was a ghost a moment ago comes back from its ghost's opacity.
            float from = 0.0f;
            if (const LayoutGhost* const ghost = FindGhost(after.id))
                from = ClampUnit(SampleLayoutMotion(ghost->fade, _settleUs, nowUs).value);
            next.appear = MotionValue{from, MotionToken::CurveFade};
            next.appear.Start(from, 1.0f, nowUs, delay, policy);
            animated = true;
        }
        if (! next.x.IsAtRest() || ! next.y.IsAtRest() || ! next.appear.IsAtRest())
        {
            NoteSettle(next.x);
            NoteSettle(next.y);
            NoteSettle(next.appear);
            Append(_nextMoving, next);
        }
        if (animated)
            ++order;
    }

    // Ghosts: the earlier ones that still fade and did not come back, then every item shown before and not after. None where
    // places land: the items that take their place are there already, over the picture an adopter draws of them.
    if (! moves)
    {
        _ghosts.clear();
        _before.clear();
    }
    std::sort(_after.begin(), _after.end(), byId);
    const auto shownAfter = [this](uint64_t id) noexcept
    {
        return std::binary_search(
            _after.begin(), _after.end(), After{id, {}}, [](const After& left, const After& right) noexcept { return left.id < right.id; });
    };
    for (const LayoutGhost& ghost : _ghosts)
    {
        if (ghost.fade.IsAtRest() || shownAfter(ghost.id))
            continue;
        NoteSettle(ghost.fade);
        Append(_nextGhosts, ghost);
    }
    for (const Before& before : _before)
    {
        if (before.matched)
            continue;
        LayoutGhost ghost{};
        ghost.id            = before.id;
        ghost.rect          = before.visual;
        const float opacity = ClampUnit(SampleLayoutMotion(before.appear, _settleUs, nowUs).value);
        ghost.fade          = MotionValue{opacity, MotionToken::CurveFade};
        ghost.fade.Start(opacity, 0.0f, nowUs, 0u, policy);
        if (ghost.fade.IsAtRest())
            continue;
        NoteSettle(ghost.fade);
        Append(_nextGhosts, ghost);
    }
    std::sort(_nextMoving.begin(), _nextMoving.end(), byId);
    std::sort(_nextGhosts.begin(), _nextGhosts.end(), byId);
    _moving.swap(_nextMoving);
    _ghosts.swap(_nextGhosts);
    _nextMoving.clear();
    _nextGhosts.clear();
    _settleUs = (std::max)(_itemSettleUs, _bandSettleUs);
}

const LayoutTransitionRecorder::Moving* LayoutTransitionRecorder::FindMoving(uint64_t id) const noexcept
{
    const auto found = std::lower_bound(_moving.begin(), _moving.end(), id, [](const Moving& moving, uint64_t value) noexcept { return moving.id < value; });
    return found != _moving.end() && found->id == id ? &*found : nullptr;
}

const LayoutGhost* LayoutTransitionRecorder::FindGhost(uint64_t id) const noexcept
{
    const auto found = std::lower_bound(_ghosts.begin(), _ghosts.end(), id, [](const LayoutGhost& ghost, uint64_t value) noexcept { return ghost.id < value; });
    return found != _ghosts.end() && found->id == id ? &*found : nullptr;
}

LayoutItemVisual LayoutTransitionRecorder::ItemVisual(uint64_t id, uint64_t nowUs) const noexcept
{
    LayoutItemVisual visual{};
    const Moving* const moving = FindMoving(id);
    if (! moving)
        return visual;
    const MotionSample x = SampleLayoutMotion(moving->x, _settleUs, nowUs);
    const MotionSample y = SampleLayoutMotion(moving->y, _settleUs, nowUs);
    const float appear   = ClampUnit(SampleLayoutMotion(moving->appear, _settleUs, nowUs).value);
    visual.dx            = x.value;
    visual.dy            = y.value;
    visual.velocityX     = x.velocity;
    visual.velocityY     = y.velocity;
    visual.opacity       = appear;
    visual.scale         = _appearScaleFrom + ((1.0f - _appearScaleFrom) * appear);
    return visual;
}

LayoutItemVisual LayoutTransitionRecorder::GhostVisual(const LayoutGhost& ghost, uint64_t nowUs) const noexcept
{
    LayoutItemVisual visual{};
    const float fade = ClampUnit(SampleLayoutMotion(ghost.fade, _settleUs, nowUs).value);
    visual.opacity   = fade;
    visual.scale     = _appearScaleFrom + ((1.0f - _appearScaleFrom) * fade);
    return visual;
}

void LayoutTransitionRecorder::RemoveBand(size_t index) noexcept
{
    for (size_t next = index + 1u; next < _bandCount; ++next)
        _bands[next - 1u] = _bands[next];
    --_bandCount;
}

void LayoutTransitionRecorder::LandArrivedBands(uint64_t nowUs, bool whileOthersMove) noexcept
{
    const auto arrived = [&](const Band& band) noexcept
    {
        if (band.offset.IsAtRest() || nowUs >= band.settleUs)
            return true;
        const float start = band.offset.SampleUnlanded(band.offset.StartUs()).value;
        const float now   = SampleLayoutMotion(band.offset, band.settleUs, nowUs).value;
        return start != 0.0f && now * start <= 0.0f;
    };
    if (whileOthersMove)
    {
        // Only beside a band that still moves: a band alone keeps its spring to its settle instant.
        bool moving = false;
        for (size_t index = 0u; index < _bandCount; ++index)
            moving = moving || ! arrived(_bands[index]);
        if (! moving)
            return;
    }
    for (size_t index = 0u; index < _bandCount;)
    {
        if (arrived(_bands[index]))
            RemoveBand(index);
        else
            ++index;
    }
    NoteBandSettle();
}

void LayoutTransitionRecorder::NoteBandSettle() noexcept
{
    _bandSettleUs = 0u;
    for (size_t index = 0u; index < _bandCount; ++index)
        _bandSettleUs = (std::max)(_bandSettleUs, _bands[index].settleUs);
    _settleUs = (std::max)(_itemSettleUs, _bandSettleUs);
}

bool LayoutTransitionRecorder::ChangeBands(const LayoutBandChange& change, uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (! policy.Allows(MotionClass::Spatial) || ! std::isfinite(change.extent) || ! std::isfinite(change.shift))
    {
        _bandCount    = 0u;
        _bandSettleUs = 0u;
        _settleUs     = _itemSettleUs;
        return false;
    }
    // M3: a band past its first arrival lands before the change, so a merge never sums an overshoot the adopter did not draw.
    LandArrivedBands(nowUs, false);
    const uint64_t at = change.at;
    // An index through the change: past a removal it moves back (one inside it becomes `at`), past an insertion forward.
    const auto through = [&](uint64_t index) noexcept -> uint64_t
    {
        if (change.removed != 0u)
        {
            if (index >= at + change.removed)
                return index - change.removed;
            return index > at ? at : index;
        }
        return index >= at ? index + change.inserted : index;
    };
    const bool items      = change.inserted != 0u || change.removed != 0u;
    const uint64_t key    = at + change.inserted;
    float value           = change.inserted != 0u ? -change.extent : change.extent;
    float velocity        = 0.0f;
    float pictureFraction = 0.0f; // no picture merged: the items a band started below its place reveals start hidden
    // Round 4 (third review, finding 1): the shift is the one shift band, from item 0. A change of items and the shift it
    // made are one call, so the room the change's band needs is never made by landing the other.
    const float shift   = items ? change.shift : change.extent;
    float shiftValue    = shift;
    float shiftVelocity = 0.0f;
    const bool shifts   = shift != 0.0f;
    for (size_t index = 0u; index < _bandCount;)
    {
        Band& band = _bands[index];
        if (band.shift)
        {
            if (! shifts)
            {
                ++index;
                continue;
            }
            const MotionSample sample = SampleLayoutMotion(band.offset, band.settleUs, nowUs);
            shiftValue += sample.value;
            shiftVelocity += sample.velocity;
            RemoveBand(index);
            continue;
        }
        band.from             = through(band.from);
        band.key              = through(band.key);
        const bool hadPicture = band.kind == LayoutBandKind::Ghost;
        if (band.kind == LayoutBandKind::Ghost && items)
            band.kind = LayoutBandKind::Plain; // one picture at a time: the adopter released it (a shift keeps it)
        // Round 5 (fourth review, finding 1): two bands merge only when they move the same shown items: the same key, and the
        // earlier band from at or past the change (an insertion: the items [at, band.from) are the inserted ones, never drawn;
        // a removal: band.from is `at`). An earlier band from before `at` moved the items [band.from, at) alone, and goes on
        // moving them alone: it stays a band (its key moved through the change, so places and fades compose).
        if (! items || band.key != key || band.from < at)
        {
            ++index;
            continue;
        }
        // The same items from the same key: one band from `at` whose motion is the sum of both.
        const MotionSample sample = SampleLayoutMotion(band.offset, band.settleUs, nowUs);
        value += sample.value;
        velocity += sample.velocity;
        // Round 5 (fourth review, finding 3): the fade of the picture an insertion replaces (its items are drawn there now).
        if (hadPicture && band.startValue > 0.0f)
            pictureFraction = ClampUnit(sample.value / band.startValue);
        RemoveBand(index);
    }
    size_t itemBands = 0u;
    for (size_t index = 0u; index < _bandCount; ++index)
        itemBands += _bands[index].shift ? 0u : 1u;
    if (items && itemBands == kMaxItemBands)
    {
        // Full: the earlier band of items nearest its rest lands (its items take their layout at once).
        size_t nearest = _bandCount;
        float distance = 0.0f;
        for (size_t index = 0u; index < _bandCount; ++index)
        {
            if (_bands[index].shift)
                continue;
            const float other = std::fabs(SampleLayoutMotion(_bands[index].offset, _bands[index].settleUs, nowUs).value);
            if (nearest == _bandCount || other < distance)
            {
                distance = other;
                nearest  = index;
            }
        }
        RemoveBand(nearest);
    }
    MotionSpec settle = GetMotionSpec(MotionToken::SpringSpatial);
    if (change.settleDistance > 0.0f && std::isfinite(change.settleDistance))
        settle.settleEpsilon = change.settleDistance;
    const auto start = [&](Band band, float startValue, float startVelocity) noexcept
    {
        band.startValue = startValue;
        band.offset.Launch(startValue, startVelocity, 0.0f, nowUs, policy, MotionToken::SpringSpatial);
        band.settleUs = band.offset.IsAtRest() ? 0u : band.offset.SettleUs(settle);
        if (band.settleUs <= nowUs)
            band.offset.Snap(0.0f); // already within the distance: it lands at once and asks for no frame
        if (band.offset.IsAtRest())
            return;
        size_t position = _bandCount;
        while (position > 0u && _bands[position - 1u].from > band.from)
        {
            _bands[position] = _bands[position - 1u];
            --position;
        }
        _bands[position] = band;
        ++_bandCount;
    };
    if (items)
    {
        Band band{};
        band.from          = at;
        band.key           = key;
        band.extent        = change.extent;
        band.kind          = change.inserted != 0u ? LayoutBandKind::Reveal : (change.ghost ? LayoutBandKind::Ghost : LayoutBandKind::Plain);
        band.startFraction = pictureFraction;
        start(band, value, velocity);
    }
    if (shifts)
    {
        // Round 4 (third review, finding 2): the shift band's extent is its start, merged: an adopter that draws a band from
        // its extent's side only (no overshoot) then draws it from where it is, whatever the newest shift's sign.
        Band band{};
        band.extent = shiftValue;
        band.shift  = true;
        start(band, shiftValue, shiftVelocity);
    }
    NoteBandSettle();
    return _bandCount != 0u;
}

size_t LayoutTransitionRecorder::SampleBands(uint64_t nowUs, std::span<LayoutBandSample, kMaxBands> out) const noexcept
{
    for (size_t index = 0u; index < _bandCount; ++index)
    {
        const Band& band          = _bands[index];
        const MotionSample sample = SampleLayoutMotion(band.offset, band.settleUs, nowUs);
        LayoutBandSample& result  = out[index];
        result.from               = band.from;
        result.key                = band.key;
        result.offset             = sample.value;
        result.velocity           = sample.velocity;
        result.extent             = band.extent;
        result.start              = band.startValue;
        result.kind               = band.kind;
        result.fraction           = 1.0f;
        if (band.kind == LayoutBandKind::Reveal && band.startValue > 0.0f)
        {
            // Round 5 (fourth review, finding 3): started below its place (a reveal that reverses a collapse of more items):
            // from the fade of the picture it replaces to 1 at rest. The same curve as below for a band started above its
            // place, whose start fade is 1 + startValue / extent: 1 - (1 - startFade) * offset / startValue.
            result.fraction = ClampUnit(1.0f - ((1.0f - band.startFraction) * (sample.value / band.startValue)));
        }
        else if (band.extent > 0.0f && band.kind == LayoutBandKind::Reveal)
            result.fraction = ClampUnit(1.0f + (sample.value / band.extent));
        else if (band.kind == LayoutBandKind::Ghost)
        {
            // Round 4 (third review, finding 3): relative to where it started, not to the extent. A band merged from a reversed
            // reveal or from inner reveals starts at the fades its picture already holds, so its first frame draws them as
            // they were; for a simple reversal this is the round-3 curve (pF * value / (pF * extent)).
            result.fraction = band.startValue > 0.0f ? ClampUnit(sample.value / band.startValue) : 0.0f;
        }
    }
    return _bandCount;
}

float LayoutTransitionRecorder::BandOffsetAt(uint64_t index, uint64_t nowUs) const noexcept
{
    float offset = 0.0f;
    for (size_t band = 0u; band < _bandCount && _bands[band].from <= index; ++band)
        offset += SampleLayoutMotion(_bands[band].offset, _bands[band].settleUs, nowUs).value;
    return offset;
}

bool LayoutTransitionRecorder::HasGhostBand() const noexcept
{
    for (size_t index = 0u; index < _bandCount; ++index)
        if (_bands[index].kind == LayoutBandKind::Ghost)
            return true;
    return false;
}

MotionWake LayoutTransitionRecorder::NextWake(uint64_t nowUs) const noexcept
{
    if (IsAtRest())
        return MotionWake{};
    if (nowUs >= _settleUs)
        return MotionWake{MotionWake::Kind::Deadline, nowUs}; // due now: it lands
    return MotionWake{MotionWake::Kind::Frame, 0u};
}

void LayoutTransitionRecorder::LandMovements() noexcept
{
    _appearScaleFrom = 1.0f;
    _ghosts.clear();
    _bandCount    = 0u;
    _bandSettleUs = 0u;
    _itemSettleUs = 0u;
    for (Moving& moving : _moving)
    {
        moving.x.Snap(0.0f);
        moving.y.Snap(0.0f);
        NoteSettle(moving.appear);
    }
    std::erase_if(_moving, [](const Moving& moving) noexcept { return moving.appear.IsAtRest(); });
    _settleUs = _itemSettleUs;
}

bool LayoutTransitionRecorder::Advance(uint64_t nowUs, const MotionPolicy& policy) noexcept
{
    if (IsAtRest())
        return false;
    if (! policy.Allows(MotionClass::Spatial))
        LandMovements();
    if (! policy.Allows(MotionClass::Fade) || nowUs >= _settleUs)
    {
        Land();
        return false;
    }
    // M3: a band that reached its rest while others move lands there.
    if (_bandCount != 0u)
    {
        LandArrivedBands(nowUs, true);
        if (IsAtRest())
        {
            Land();
            return false;
        }
    }
    return true;
}

void LayoutTransitionRecorder::Land() noexcept
{
    _before.clear();
    _after.clear();
    _moving.clear();
    _ghosts.clear();
    _bandCount    = 0u;
    _itemSettleUs = 0u;
    _bandSettleUs = 0u;
    _settleUs     = 0u;
}

void LayoutTransitionRecorder::Release() noexcept
{
    Land();
    std::vector<Before>().swap(_before);
    std::vector<After>().swap(_after);
    std::vector<Moving>().swap(_moving);
    std::vector<Moving>().swap(_nextMoving);
    std::vector<LayoutGhost>().swap(_ghosts);
    std::vector<LayoutGhost>().swap(_nextGhosts);
}

size_t LayoutTransitionRecorder::HeapBytes() const noexcept
{
    return (_before.capacity() * sizeof(Before)) + (_after.capacity() * sizeof(After)) + ((_moving.capacity() + _nextMoving.capacity()) * sizeof(Moving)) +
           ((_ghosts.capacity() + _nextGhosts.capacity()) * sizeof(LayoutGhost));
}
} // namespace DxUi::Detail
