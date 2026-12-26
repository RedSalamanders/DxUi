#pragma once
#include "DxUi.NativeFlowchartLayout.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

namespace DxUi::RichText::Detail
{
// A real vertex occupies one even layer. An edge occupies the odd layers
// between its endpoints and a virtual vertex on every intervening rank.
// Tie those virtual vertices together so a long link has one straight spine.
// The shared order constrains only items whose layer intervals overlap.
struct FlowchartLayers
{
    static constexpr std::size_t Limit = 128u;
    // A diagram wider than a reading column is scaled down to fit. Within
    // the same crossing count, trade slack for width only above this extent.
    static constexpr double PageWidth = 960.0;
    static constexpr double FrameGap  = 16.0;
    struct Item
    {
        std::size_t first{}, last{};
        double left{}, right{}, x{};
        // A node is widest on its own layer, a link where its caption sits.
        std::size_t caption{};
        std::uint16_t mask{};
        bool Overlaps(const Item& other) const noexcept
        {
            return first <= other.last && other.first <= last;
        }
    };
    struct Frame
    {
        std::size_t first{std::numeric_limits<std::size_t>::max()}, last{}, members{};
    };
    struct Link
    {
        std::size_t top{}, bottom{}, track{};
        double topPort{}, bottomPort{};
        double topBend{}, bottomBend{};
    };
    using Order = std::array<std::size_t, Limit>;
    using Score = std::pair<std::size_t, std::size_t>;
    std::array<Item, Limit> items{};
    std::array<Link, Limit> links{};
    Order order{}, position{}, best{};
    std::array<Frame, 16u> frames{};
    std::size_t nodes{}, count{}, edgeCount{}, sweep{}, frameCount{};
    bool staggered{};
    // The distance each pair needs by who stands on the left, or a negative
    // value for items that never share a layer. Used while narrowing.
    std::array<std::array<float, Limit>, Limit> spacing{};
    Score bestScore{Limit * Limit, 0u};

    // Count inversions where two tracks first coexist and where they part.
    // Through tracks keep their position on both faces. Links on a shared
    // face receive ports in track order, so no inversion is charged there.
    // For an insertion from slot zero to the end, each comparison changes
    // at most twice. Accumulate its signed change at the slots where the
    // moving item passes either member. This scores every candidate in one
    // pair scan rather than repeating that scan at every slot.
    using Deltas = std::array<int, Limit>;
    int previousCrossings{-1};
    void CrossingDeltas(std::size_t moving, std::size_t initial, Deltas& changes) const noexcept
    {
        const auto affected = [&](const Link& link) { return link.top == moving || link.bottom == moving || link.track == moving; };
        const auto flip     = [&](std::size_t a, std::size_t b) { return a == moving ? position[b] : b == moving ? position[a] : Limit; };
        for (std::size_t i = 0u; i < edgeCount; ++i)
        {
            const auto& a = links[i];
            if (! a.track)
                continue;
            if (previousCrossings >= 0 && ! affected(a))
                continue;
            const auto& x = items[a.track];
            for (std::size_t j = 0u; j < edgeCount; ++j)
            {
                const auto& b = links[j];
                if (! b.track || (j >= i && (previousCrossings < 0 || affected(b))) || ! x.Overlaps(items[b.track]))
                    continue;
                const auto& y  = items[b.track];
                const auto add = [&](std::size_t left, std::size_t right)
                {
                    if (left == right)
                        return;
                    const bool crosses = (position[left] < position[right]) != (position[a.track] < position[b.track]);
                    changes[0] += crosses;
                    const auto first = flip(left, right), second = flip(a.track, b.track);
                    if (first != second)
                    {
                        changes[std::min(first, second)] += crosses ? -1 : 1;
                        if (std::max(first, second) != Limit)
                            changes[std::max(first, second)] += crosses ? 1 : -1;
                    }
                };
                add(x.first < y.first ? a.track : a.top, y.first < x.first ? b.track : b.top);
                add(x.last > y.last ? a.track : a.bottom, y.last > x.last ? b.track : b.bottom);
            }
        }
        // Only pairs incident to this item can change after the first
        // insertion in a seed. Anchor their deltas at the previous score.
        if (previousCrossings >= 0)
        {
            changes[0] = previousCrossings;
            for (std::size_t i = 1u; i <= initial; ++i)
                changes[0] -= changes[i];
        }
    }

    // Inserting the moving item between two other ends stretches their
    // span by one. For an incident span the distance instead decreases,
    // stays at one during the swap, then increases. Accumulate both kinds
    // of change without rescanning every link at every candidate slot.
    void TravelDeltas(Deltas& changes) const noexcept
    {
        Deltas slopes{};
        for (const auto& link : std::span(links).first(edgeCount))
            if (link.track)
                for (auto node : {link.top, link.bottom})
                {
                    const auto a = std::min(position[node], position[link.track]);
                    const auto b = std::max(position[node], position[link.track]);
                    changes[0] += static_cast<int>(b - a);
                    if (a)
                    {
                        ++changes[a];
                        --changes[b];
                    }
                    else
                    {
                        --slopes[1];
                        ++slopes[b];
                        if (b + 1u < count)
                            ++slopes[b + 1u];
                    }
                }
        int slope{};
        for (std::size_t i = 1u; i < count; ++i)
        {
            slope += slopes[i];
            changes[i] += slope;
        }
    }

    // Seed with normalized barycenters, then sweep in both directions. Each
    // insertion tests the adjacent transpositions through the entire layer,
    // permitting a move past a locally worse intermediate order.
    void Seed(std::size_t pass) noexcept
    {
        previousCrossings = -1;
        std::array<double, Limit> key{};
        for (std::size_t n = 0u; n < nodes; ++n)
        {
            std::size_t before{}, total{};
            for (std::size_t other = 0u; other < nodes; ++other)
                if (items[n].first == items[other].first)
                {
                    before += other < n;
                    ++total;
                }
            key[n] = (static_cast<double>(before) + .5) / static_cast<double>(total);
        }
        for (const auto& link : std::span(links).first(edgeCount))
            if (link.track)
                key[link.track] = pass == 0u ? (key[link.top] + key[link.bottom]) * .5 : key[pass == 1u ? link.top : link.bottom];
        for (std::size_t i = 0u; i < count; ++i)
            order[i] = i;
        // Members of a subgraph form one run in the order, so its frame can
        // never enclose a stranger. Compare whole subgraphs by their mean.
        std::array<double, 16u> frameKey{};
        for (std::size_t g = 0u; g < frameCount; ++g)
            for (std::size_t i = 0u; i < count; ++i)
                if (items[i].mask & (1u << g))
                    frameKey[g] += key[i] / static_cast<double>(frames[g].members);
        const auto unit = [&](std::size_t item, std::size_t other)
        {
            const auto outer = static_cast<std::uint16_t>(items[item].mask & ~items[other].mask);
            if (! outer)
                return std::pair{key[item], item};
            const auto g = static_cast<std::size_t>(std::countr_zero(outer));
            return std::pair{frameKey[g], Limit + g};
        };
        std::ranges::sort(std::span(order).first(count),
                          [&](auto a, auto b)
        {
            const auto first = unit(a, b), second = unit(b, a);
            return first.first == second.first ? (pass == 1u ? first.second > second.second : first.second < second.second) : first.first < second.first;
        });
        for (std::size_t i = 0u; i < count; ++i)
            position[order[i]] = i;
    }
    // The moving item stands at slot zero while its neighbors are examined.
    bool Admits(std::size_t item, std::size_t slot) const noexcept
    {
        if (! frameCount)
            return true;
        const auto left  = slot ? items[order[slot]].mask : std::uint16_t{};
        const auto right = slot + 1u < count ? items[order[slot + 1u]].mask : std::uint16_t{};
        std::uint16_t shared{};
        for (std::size_t g = 0u; g < frameCount; ++g)
            if (frames[g].members > 1u)
                shared = static_cast<std::uint16_t>(shared | (1u << g));
        const auto own = items[item].mask;
        return ! (left & right & ~own) && ! (own & shared & ~(left | right));
    }
    // Item insertion cannot carry a whole subgraph past its neighbor.
    // Try every admissible position of one frame as a unit.
    void MoveFrame(std::size_t g) noexcept
    {
        const auto bit = 1u << g;
        Order block{}, rest{}, candidate{};
        std::size_t inside{}, outside{};
        std::uint16_t parents{}, peers{};
        for (std::size_t i = 0u; i < count; ++i)
        {
            const auto item = order[i];
            if (items[item].mask & bit)
            {
                parents         = static_cast<std::uint16_t>(items[item].mask & (bit - 1u));
                block[inside++] = item;
            }
            else
            {
                peers           = static_cast<std::uint16_t>(peers | items[item].mask);
                rest[outside++] = item;
            }
        }
        if (! inside || ! outside)
            return;
        auto chosen = order;
        auto score  = Measure();
        for (std::size_t slot = 0u; slot <= outside; ++slot)
        {
            const auto left  = slot ? items[rest[slot - 1u]].mask : std::uint16_t{};
            const auto right = slot < outside ? items[rest[slot]].mask : std::uint16_t{};
            if ((left & right & ~parents) || (parents & peers & ~(left | right)))
                continue;
            std::copy_n(rest.begin(), slot, candidate.begin());
            std::copy_n(block.begin(), inside, candidate.begin() + static_cast<std::ptrdiff_t>(slot));
            std::copy(rest.begin() + static_cast<std::ptrdiff_t>(slot),
                      rest.begin() + static_cast<std::ptrdiff_t>(outside),
                      candidate.begin() + static_cast<std::ptrdiff_t>(slot + inside));
            Place(candidate);
            if (const auto current = Measure(); current < score)
            {
                score  = current;
                chosen = candidate;
            }
        }
        Place(chosen);
        previousCrossings = static_cast<int>(score.first);
        if (score < bestScore)
        {
            bestScore = score;
            best      = order;
        }
    }
    void Place(const Order& value) noexcept
    {
        order = value;
        for (std::size_t i = 0u; i < count; ++i)
            position[order[i]] = i;
    }
    Score Measure() const noexcept
    {
        Score result{};
        for (std::size_t i = 0u; i < edgeCount; ++i)
        {
            const auto& a = links[i];
            if (! a.track)
                continue;
            const auto& x = items[a.track];
            for (const auto node : {a.top, a.bottom})
                result.second += position[node] < position[a.track] ? position[a.track] - position[node] : position[node] - position[a.track];
            for (std::size_t j = 0u; j < i; ++j)
            {
                const auto& b = links[j];
                if (! b.track || ! x.Overlaps(items[b.track]))
                    continue;
                const auto& y   = items[b.track];
                const auto test = [&](std::size_t left, std::size_t right)
                { return left != right && (position[left] < position[right]) != (position[a.track] < position[b.track]); };
                result.first += test(x.first < y.first ? a.track : a.top, y.first < x.first ? b.track : b.top);
                result.first += test(x.last > y.last ? a.track : a.bottom, y.last > x.last ? b.track : b.bottom);
            }
        }
        return result;
    }
    void Insert(std::size_t item) noexcept
    {
        auto slot = position[item];
        Score score{Limit * Limit, 0u};
        const auto initial = slot;
        const auto move    = [&](std::size_t target)
        {
            auto& at = position[item];
            while (at != target)
            {
                const auto next       = at < target ? at + 1u : at - 1u;
                position[order[next]] = at;
                std::swap(order[at], order[next]);
                at = next;
            }
        };
        move(0u);
        Deltas changes{}, travelChanges{};
        CrossingDeltas(item, initial, changes);
        TravelDeltas(travelChanges);
        int crossings{}, travel{};
        for (std::size_t i = 0u; i < count; ++i)
        {
            crossings += changes[i];
            travel += travelChanges[i];
            const Score candidate{static_cast<std::size_t>(crossings), static_cast<std::size_t>(travel)};
            if ((candidate < score || (candidate == score && i == initial)) && Admits(item, i))
            {
                score = candidate;
                slot  = i;
            }
        }
        move(slot);
        previousCrossings = static_cast<int>(score.first);
        if (score < bestScore)
        {
            bestScore = score;
            best      = order;
        }
    }
    bool AdvanceOrder(std::size_t step) noexcept
    {
        if (step == 0u && sweep % 4u == 0u)
            Seed(sweep / 4u);
        Insert(sweep % 2u ? count - 1u - step : step);
        if (step + 1u != count)
            return false;
        if (frameCount)
            MoveFrame(sweep % frameCount);
        if (++sweep < 12u)
            return false;
        Place(best);
        previousCrossings = static_cast<int>(bestScore.first);
        return true;
    }

    // Strangers see the whole outermost subgraph around an item, over all
    // its ranks. Relatives see only the layers the item itself occupies.
    std::pair<std::size_t, std::size_t> Extent(std::size_t item, std::size_t other) const noexcept
    {
        const auto outer = static_cast<std::uint16_t>(items[item].mask & ~items[other].mask);
        if (! outer)
            return {items[item].first, items[item].last};
        const auto& frame = frames[static_cast<std::size_t>(std::countr_zero(outer))];
        return {std::min(frame.first, items[item].first), std::max(frame.last, items[item].last)};
    }
    bool Meets(std::size_t a, std::size_t b) const noexcept
    {
        if (items[a].mask == items[b].mask)
            return items[a].Overlaps(items[b]);
        const auto first = Extent(a, b), second = Extent(b, a);
        return first.first <= second.second && second.first <= first.second;
    }
    double Separation(std::size_t a, std::size_t b) const noexcept
    {
        const auto& x    = items[a];
        const auto& y    = items[b];
        const auto apart = [](double text) { return text + std::clamp(text * .2, 14.0, 28.0); };
        if (x.mask != y.mask)
        {
            const auto borders = std::popcount(static_cast<std::uint16_t>(x.mask ^ y.mask));
            return apart(x.right + y.left) + FrameGap * static_cast<double>(borders);
        }
        if (a < nodes && b < nodes)
            return x.right + y.left + 24.0;
        if (! staggered || x.caption == y.caption)
            return apart(x.right + y.left);
        // Captions on different ranks can overlap across the flow. Only a
        // stroke passes beside each of them.
        return std::max(y.first <= x.caption && x.caption <= y.last ? apart(x.right) : 14.0,
                        x.first <= y.caption && y.caption <= x.last ? apart(y.left) : 14.0);
    }
    void Space(std::size_t item) noexcept
    {
        for (std::size_t other = 0u; other < count; ++other)
        {
            const bool meets     = Meets(item, other);
            spacing[item][other] = meets ? static_cast<float>(Separation(item, other)) : -1.0f;
            spacing[other][item] = meets ? static_cast<float>(Separation(other, item)) : -1.0f;
        }
    }
    bool BeginNarrow() noexcept
    {
        for (std::size_t i = 0u; i < count; ++i)
            Space(i);
        if (Shape().first <= static_cast<float>(PageWidth))
            return false;
        staggered = true;
        for (std::size_t i = nodes; i < count; ++i)
            Space(i);
        return true;
    }
    // The packed width of the current order, floored at one page. The sum of
    // the offsets lets a move that frees one of two tight chains count.
    std::pair<float, float> Shape() const noexcept
    {
        std::array<float, Limit> place{};
        float width{}, sum{};
        for (std::size_t i = 0u; i < count; ++i)
        {
            const auto a    = order[i];
            auto x          = static_cast<float>(items[a].left);
            const auto& row = spacing[a];
            for (std::size_t j = 0u; j < i; ++j)
            {
                const auto b = order[j];
                if (row[b] >= 0.0f)
                    x = std::max(x, place[b] + spacing[b][a]);
            }
            place[a] = x;
            width    = std::max(width, x + static_cast<float>(items[a].right));
            sum += x;
        }
        return {std::max(width, static_cast<float>(PageWidth)), sum};
    }
    // One item per event: first the rank of its caption, then a nearby slot
    // that keeps the crossing count.
    void Narrow(std::size_t item) noexcept
    {
        constexpr std::size_t reach = 6u;
        auto shape                  = Shape();
        if (shape.first <= static_cast<float>(PageWidth))
            return;
        const auto improves = [&](const auto& value)
        { return value.first < shape.first - .5f || (value.first < shape.first + .5f && value.second < shape.second - 1.0f); };
        auto& current = items[item];
        if (item >= nodes && current.right > 0.0 && current.first != current.last)
        {
            auto chosen = current.caption;
            for (auto layer = current.first; layer <= current.last; layer += 2u)
            {
                current.caption = layer;
                Space(item);
                if (const auto value = Shape(); improves(value))
                {
                    shape  = value;
                    chosen = layer;
                }
            }
            current.caption = chosen;
            Space(item);
        }
        const auto initial = position[item];
        // Bring the item to slot zero, as Admits and the deltas expect.
        auto opened = order;
        std::rotate(opened.begin(), opened.begin() + static_cast<std::ptrdiff_t>(initial), opened.begin() + static_cast<std::ptrdiff_t>(initial + 1u));
        Place(opened);
        Deltas changes{};
        CrossingDeltas(item, initial, changes);
        const auto from = initial > reach ? initial - reach : 0u, to = std::min(count - 1u, initial + reach);
        auto chosen = initial;
        int crossings{}, kept = previousCrossings;
        for (std::size_t slot = 0u; slot <= to; ++slot)
        {
            crossings += changes[slot];
            if (slot < from || slot == initial || crossings > previousCrossings || ! Admits(item, slot))
                continue;
            std::rotate(order.begin(), order.begin() + 1, order.begin() + static_cast<std::ptrdiff_t>(slot + 1u));
            const auto value = Shape();
            order            = opened;
            if (improves(value))
            {
                shape  = value;
                chosen = slot;
                kept   = crossings;
            }
        }
        std::rotate(opened.begin(), opened.begin() + 1, opened.begin() + static_cast<std::ptrdiff_t>(chosen + 1u));
        Place(opened);
        previousCrossings = kept;
    }
    // Compact from both boundaries. Their average satisfies every minimum
    // separation and centers ranks with slack instead of left-aligning them.
    void Compact() noexcept
    {
        std::array<double, Limit> reverse{};
        for (std::size_t i = 0u; i < count; ++i)
        {
            const auto a = order[i], b = order[count - 1u - i];
            items[a].x = items[a].left;
            reverse[b] = items[b].right;
            for (std::size_t j = 0u; j < i; ++j)
            {
                const auto l = order[j], r = order[count - 1u - j];
                if (Meets(a, l))
                    items[a].x = std::max(items[a].x, items[l].x + Separation(l, a));
                if (Meets(b, r))
                    reverse[b] = std::max(reverse[b], reverse[r] + Separation(b, r));
            }
        }
        for (std::size_t i = 0u; i < count; ++i)
            items[i].x = (items[i].x - reverse[i]) * .5;
    }
    // Move a node towards its incident ports, or align a spine with the
    // nearer of its ends. Clamping to neighbors preserves the chosen order.
    void Align(std::size_t id, std::size_t pass) noexcept
    {
        auto& current = items[id];
        double low = -std::numeric_limits<double>::max(), high = -low;
        for (std::size_t i = 0u; i < count; ++i)
            if (i != id && Meets(id, i))
            {
                if (position[i] < position[id])
                    low = std::max(low, items[i].x + Separation(i, id));
                else
                    high = std::min(high, items[i].x - Separation(id, i));
            }
        double sum{}, weight{}, nearest{}, distance = std::numeric_limits<double>::max();
        bool leaf      = id < nodes;
        const auto add = [&](double value)
        {
            const auto delta = std::abs(value - current.x);
            if (delta < distance)
            {
                nearest  = value;
                distance = delta;
            }
            sum += value;
            weight += 1.0;
        };
        for (const auto& link : std::span(links).first(edgeCount))
        {
            if (! link.track)
                continue;
            if (id == link.track)
            {
                add(items[link.top].x + link.topPort);
                add(items[link.bottom].x + link.bottomPort);
            }
            else if (id == link.top || id == link.bottom)
            {
                const bool upper      = id == link.top;
                leaf                  = leaf && ! upper;
                const double opposite = items[upper ? link.bottom : link.top].x + (upper ? link.bottomPort : link.topPort);
                const auto adjacent   = items[link.track].first == items[link.track].last;
                add((adjacent && (pass < 4u || pass == 8u) ? opposite : items[link.track].x) - (upper ? link.topPort : link.bottomPort));
            }
        }
        if (weight && low <= high)
            current.x = std::clamp(pass >= 6u && ! (leaf && weight == 2.0) ? nearest : sum / weight, low, high);
    }
};
} // namespace DxUi::RichText::Detail
