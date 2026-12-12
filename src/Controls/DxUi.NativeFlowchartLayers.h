#pragma once
#include "DxUi.NativeFlowchartLayout.h"
#include <algorithm>
#include <cmath>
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
    static constexpr std::size_t Limit = 64u;
    struct Item
    {
        std::size_t first{}, last{};
        double left{}, right{}, x{};
        bool Overlaps(const Item& other) const noexcept
        {
            return first <= other.last && other.first <= last;
        }
    };
    struct Link
    {
        std::size_t top{}, bottom{}, track{};
        double topPort{}, bottomPort{};
        std::size_t topLevel{}, bottomLevel{};
    };
    using Order = std::array<std::size_t, Limit>;
    using Score = std::pair<std::size_t, std::size_t>;
    std::array<Item, Limit> items{};
    std::array<Link, Limit> links{};
    Order order{}, position{}, best{};
    std::size_t nodes{}, count{}, edgeCount{}, sweep{};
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
        std::ranges::sort(std::span(order).first(count), [&](auto a, auto b) { return key[a] == key[b] ? (pass == 1u ? a > b : a < b) : key[a] < key[b]; });
        for (std::size_t i = 0u; i < count; ++i)
            position[order[i]] = i;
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
            if (candidate < score || (candidate == score && i == initial))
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
        if (step + 1u != count || ++sweep < 12u)
            return false;
        order = best;
        for (std::size_t i = 0u; i < count; ++i)
            position[order[i]] = i;
        return true;
    }

    double Separation(std::size_t a, std::size_t b) const noexcept
    {
        const auto textGap = std::clamp((items[a].right + items[b].left) * .2, 14.0, 28.0);
        return items[a].right + items[b].left + (a < nodes && b < nodes ? 24.0 : textGap);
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
                if (items[a].Overlaps(items[l]))
                    items[a].x = std::max(items[a].x, items[l].x + Separation(l, a));
                if (items[b].Overlaps(items[r]))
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
            if (i != id && current.Overlaps(items[i]))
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
