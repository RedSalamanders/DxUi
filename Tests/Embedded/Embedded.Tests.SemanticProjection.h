#pragma once
// W7.1 gate on FX8 (plan item W7.1, block-shared Markdown and semantic storage): a one-character insert, or an Enter press,
// in the rich typing fixture builds only the edited top-level block of the semantic document and parses only the edited
// window of blocks of the Markdown; every other block, on both sides, is shared with the previous publication, so a
// keystroke's copies are the index entries and the document-level tables, not the document. The committed bounds, each one
// asserted per insert:
//
//   elements built                at most the edited block's elements + 1 (the document root every build creates)
//   blocks outside the edit       every one the previous publication's own body (compared by pointer; a negative control
//                                 that copies the bodies fails it)
//   display units written         at most the edited block's display units
//   semanticBytesCopied           at most 24 KiB (index entries of shared blocks in re-chunked leaves, the root, the
//                                 document-level math, image and diagram records)
//   markdownBytesCopied           at most 24 KiB beyond the rebuilt window (index leaves, root, storage object, tables)
//   markdownSourceUnitsCopied     at most the enclosing top-level block plus the next
//   identity map nodes            0
//   semantic full builds, whole-text parses (markdownInlineFullReparses)   0: every insert is incremental on both sides
//
// "Map bytes at the cap are at most the display text plus spans" is asserted by TestSemanticProjectionPerInsertWorkAtCapacity
// (EditorControls suite), on a document at the editor's 64 Ki-unit cap.
//
// Two measurements per document shape, FX8 default (7,936 units) and FX8 full (65,280 units):
//   - a replay of the fixture's edits on a Document, one parser and one SemanticBuilder, with 100 inserts at each of the
//     fixture's three sites (prose, fence, next to the table) and the fixture's Enter presses, which takes each bound's
//     "edited block" from the publication itself (the cuts of the block index around the edit);
//   - the fixture run through the editor (RichTextEditor, WARP, embedded host), checked step by step against the same
//     replay. The full variant is run through the editor in Release only: it takes about 70 s in Debug.
// Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.PerformanceFixtures.h and Embedded.Tests.MarkdownParseReuse.h;
// uses its Check.
#include "Controls/DxUi.RichSemanticValues.h"
#include "Controls/DxUi.SemanticExtensions.h"
#include "Embedded.Tests.MarkdownParseReuse.h"
#include "Embedded.Tests.PerformanceFixtureFx8.h"
#include "Embedded.Tests.PerformanceFixtures.h"
#include "Support.Tests.SemanticProjection.h"

#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichSemanticDocument.h>

#include <format>
#include <iostream>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace SemanticProjectionFx8
{
using namespace DxUi::RichText;

// The edited blocks of FX8: the first prose paragraph (one Paragraph element, plus the document root every build creates),
// the numbered code fence (one Code element) and the paragraph after the table. Enter splits a paragraph into two. These two
// constants are the committed element bounds; the test derives the same figures from the fixture's blocks and checks them
// against these.
inline constexpr uint64_t kInsertElements = 2u; // one element of the edited block + the document root
inline constexpr uint64_t kEnterElements  = 3u; // two paragraphs (the block split in two) + the document root
inline constexpr uint64_t kCopiedBytes    = 24u * 1024u;
inline constexpr std::size_t kInserts     = 100u; // per site, in the replay

// What a step's counters are held to, from the publication the step produced.
struct StepBounds
{
    std::uint64_t elements{}, displayUnits{}, sourceUnits{};
};
struct Step
{
    StepBounds bounds;
    DxUi::Detail::WorkCounters work;
    // Blocks of the publication outside the edited block(s), and how many of them are not the previous publication's own
    // body (compared by pointer).
    std::size_t outside{}, notShared{};
};
struct Edit
{
    std::size_t at{};
    std::wstring text;
    bool measured{};
};

// The edited blocks of a publication: from the cut that holds `from` to the cut that holds `to` (both source positions of
// the edited document), their elements and display units. The parser's bound is set by the caller.
inline StepBounds BoundsAround(const SemanticDocument& document, std::size_t from, std::size_t to)
{
    const auto* index = Detail::SemanticExtensionAccess::ProjectionIndex(document);
    Check(index && index->Blocks().size() >= 2u, "the publication records its block cuts");
    const auto blocks = index->Blocks();
    const auto cut    = [&](std::size_t position)
    {
        std::size_t block = 0u;
        while (block + 1u < blocks.size() && blocks[block + 1u].source.first <= position)
            ++block;
        return block;
    };
    const auto first = cut(from);
    const auto last  = (std::min)(cut(to), blocks.size() - 2u);
    StepBounds bounds;
    bounds.elements     = blocks[last + 1u].element - blocks[first].element;
    bounds.displayUnits = blocks[last + 1u].display - blocks[first].display;
    return bounds;
}

// The blocks of `after` outside the edited ones (the cuts holding source [from, to]): each must be the same body object as
// the block of `before` it continues (the same index before the edit, shifted by the change in block count after it).
// Returns {blocks compared, blocks whose body is another object}.
inline std::pair<std::size_t, std::size_t> SharedOutsideEdit(const SemanticDocument& before, const SemanticDocument& after, std::size_t from, std::size_t to)
{
    const auto* oldIndex = Detail::SemanticExtensionAccess::ProjectionIndex(before);
    const auto* index    = Detail::SemanticExtensionAccess::ProjectionIndex(after);
    Check(oldIndex && index, "both publications have a block index");
    const auto blocks = index->Blocks();
    const auto cut    = [&](std::size_t position)
    {
        std::size_t block = 0u;
        while (block + 1u < blocks.size() && blocks[block + 1u].source.first <= position)
            ++block;
        return block;
    };
    const auto first = cut(from), last = (std::min)(cut(to), index->BlockCount() - 1u);
    const auto delta     = static_cast<std::ptrdiff_t>(index->BlockCount()) - static_cast<std::ptrdiff_t>(oldIndex->BlockCount());
    std::size_t compared = 0u, other = 0u;
    for (std::size_t block = 0u; block < index->BlockCount(); ++block)
    {
        if (block >= first && block <= last)
            continue;
        const auto oldBlock = block < first ? static_cast<std::ptrdiff_t>(block) : static_cast<std::ptrdiff_t>(block) - delta;
        ++compared;
        if (oldBlock < 0 || static_cast<std::size_t>(oldBlock) >= oldIndex->BlockCount() ||
            index->Body(block) != oldIndex->Body(static_cast<std::size_t>(oldBlock)))
            ++other;
    }
    return {compared, other};
}

// The fixture's edits on a Document with one parser and one builder, as an editor makes them; the bounds of each measured
// edit are those of the publication it produced.
inline std::vector<Step> Replay(const std::wstring& text, const std::vector<Edit>& edits)
{
    Document document(text);
    MarkdownParser parser;
    SemanticBuilder builder;
    const auto build = [&]
    {
        const auto syntax   = MarkdownParseReuseFx8::Parse(parser, document);
        const auto semantic = SemanticProjectionTests::CompleteBuild(builder, syntax, 4096u);
        Check(semantic != nullptr, "the replay publishes the fixture's document");
        return semantic;
    };
    auto current = build();
    std::vector<Step> steps;
    for (const auto& edit : edits)
    {
        const auto at = edit.at;
        // The parser's bound: the top-level block the edit lands in (a position between blocks belongs to the block after
        // it) plus the next, as the document stood before the edit, and the units the edit adds to them.
        const auto sourceBound = MarkdownParseReuseFx8::EnclosingAndNext(*current->Syntax(), at) + edit.text.size();
        document.Replace(at, at, edit.text, {at + edit.text.size(), at + edit.text.size()});
        const auto previous = current;
        DxUi::Detail::WorkCounterScope scope;
        current         = build();
        const auto work = scope.Delta();
        if (edit.measured)
        {
            auto bounds        = BoundsAround(*current, at, at + edit.text.size());
            bounds.sourceUnits = sourceBound;
            const auto shared  = SharedOutsideEdit(*previous, *current, at, at + edit.text.size());
            steps.push_back({bounds, work, shared.first, shared.second});
        }
    }
    return steps;
}

struct Fx8Sites
{
    std::size_t prose{}, fence{}, table{};
};
inline Fx8Sites SitesOf(const PerformanceFixtures::Fx8::DocumentShape& shape, const std::wstring& text)
{
    const auto fenceLine = L"\nv" + std::to_wstring(shape.fenceLines / 2u) + L";";
    const auto prose     = text.find(L" extend.");
    const auto fence     = text.find(fenceLine);
    const auto table     = text.find(PerformanceFixtures::Fx8::kAfterTableMarker);
    Check(prose != std::wstring::npos && fence != std::wstring::npos && table != std::wstring::npos, "the fixture's three insert sites exist");
    return {prose + 7u, fence + fenceLine.size() - 1u, table};
}

// `count` one-character inserts typed at `position`, one unit after the other.
inline std::vector<Edit> Typing(std::size_t position, std::size_t count, std::size_t unmeasured = 0u)
{
    std::vector<Edit> edits;
    for (std::size_t index = 0u; index < unmeasured + count; ++index)
        edits.push_back({position + index, std::wstring(1u, static_cast<wchar_t>(L'a' + index % 26u)), index >= unmeasured});
    return edits;
}
// The fixture's Enter presses: after `typed` unmeasured inserts at `position`, each press adds a paragraph break at the
// caret, which stays in front of the text that followed it.
inline std::vector<Edit> Enters(std::size_t position, std::size_t typed, std::size_t count)
{
    auto edits = Typing(position, typed);
    for (auto& edit : edits)
        edit.measured = false;
    const auto caret = position + typed;
    for (std::size_t index = 0u; index < count; ++index)
        edits.push_back({caret + 2u * index, L"\n\n", true});
    return edits;
}

// One counter held to a bound at every step: the line printed, and the assertion that names the counter and the bound.
template <typename Value, typename Bound>
inline void Hold(std::string_view where, std::string_view counter, std::string_view bound, std::size_t steps, Value&& value, Bound&& limit)
{
    std::uint64_t maximum = 0u, over = 0u, bounded = 0u;
    for (std::size_t step = 0u; step < steps; ++step)
    {
        const std::uint64_t observed = value(step), allowed = limit(step);
        maximum = (std::max)(maximum, observed);
        bounded = (std::max)(bounded, allowed);
        if (observed > allowed)
            std::cout << std::format("    {} step {}: {} {} against {}\n", where, step, counter, observed, allowed);
        over += observed > allowed;
    }
    std::cout << std::format("    {:<28} max {:>7} against {} (largest {})\n", counter, maximum, bound, bounded);
    Check(over == 0u, std::format("{}: {} at most {} at every one of {} steps (largest observed {})", where, counter, bound, steps, maximum).c_str());
}

// Every committed bound on the steps of one site: `works` are the counters of the steps, `bounds` the edited block's figures
// for each of them.
inline void HoldAll(std::string_view where, std::span<const StepBounds> bounds, std::span<const DxUi::Detail::WorkCounters> works)
{
    Check(bounds.size() == works.size() && ! works.empty(), std::format("{}: one set of bounds per step", where).c_str());
    const auto steps = (std::min)(bounds.size(), works.size());
    const auto rich  = [&](std::size_t step) -> const auto& { return works[step].rich; };
    std::cout << std::format("  {}: {} steps\n", where, steps);
    Hold(where, "elementsBuilt", "the edited block's elements + 1", steps, [&](auto s) { return rich(s).elementsBuilt; }, [&](auto s) {
        return bounds[s].elements + 1u;
    });
    Hold(where, "displayUnitsWritten", "the edited block's display units", steps, [&](auto s) { return rich(s).displayUnitsWritten; }, [&](auto s) {
        return bounds[s].displayUnits;
    });
    Hold(where, "semanticBytesCopied", "24 KiB", steps, [&](auto s) { return rich(s).semanticBytesCopied; }, [](auto) { return kCopiedBytes; });
    Hold(where, "markdownBytesCopied", "24 KiB", steps, [&](auto s) { return rich(s).markdownBytesCopied; }, [](auto) { return kCopiedBytes; });
    Hold(where, "markdownSourceUnitsCopied", "the enclosing block + the next", steps, [&](auto s) { return rich(s).markdownSourceUnitsCopied; }, [&](auto s) {
        return bounds[s].sourceUnits;
    });
    Hold(where, "identityMapNodes", "0", steps, [&](auto s) { return rich(s).identityMapNodes; }, [](auto) { return 0u; });
    Hold(where,
         "semantic full builds",
         "0",
         steps,
         [&](auto s)
    {
        const auto& r = rich(s);
        return r.semanticFullBuildNoPrevious + r.semanticFullBuildPresentation + r.semanticFullBuildFootnotes + r.semanticFullBuildReferences +
               r.semanticFullBuildFrontMatter + r.semanticFullBuildAbbreviations + r.semanticFullBuildCapacity + r.semanticFullBuildStructure;
    },
         [](auto) { return 0u; });
    Hold(where, "whole-text parses", "0", steps, [&](auto s) { return rich(s).markdownInlineFullReparses; }, [](auto) { return 0u; });
    std::uint64_t incremental = (std::numeric_limits<std::uint64_t>::max)();
    for (std::size_t step = 0u; step < steps; ++step)
        incremental = (std::min)(incremental, static_cast<std::uint64_t>(rich(step).semanticIncrementalBuilds));
    Check(incremental >= 1u, std::format("{}: every step builds incrementally (semanticIncrementalBuilds at least 1)", where).c_str());
}

inline void HoldReplay(std::string_view shapeName, std::string_view site, const std::vector<Step>& steps)
{
    std::vector<StepBounds> bounds;
    std::vector<DxUi::Detail::WorkCounters> works;
    for (const auto& step : steps)
    {
        bounds.push_back(step.bounds);
        works.push_back(step.work);
    }
    const auto where = std::format("FX8 {} {} (replay)", shapeName, site);
    HoldAll(where, bounds, works);
    // Nothing outside the edited block is copied: every other block is the previous publication's own body, by pointer.
    std::size_t outside = 0u, fewest = (std::numeric_limits<std::size_t>::max)();
    for (const auto& step : steps)
        fewest = (std::min)(fewest, step.outside);
    Hold(where, "blocks outside the edit not shared", "0", steps.size(), [&](auto s) { return steps[s].notShared; }, [](auto) { return 0u; });
    for (const auto& step : steps)
        outside += step.outside;
    std::cout << std::format("    blocks outside the edit compared by pointer: {} over {} steps (at least {} per step)\n", outside, steps.size(), fewest);
    Check(fewest > 0u, std::format("{}: every step compares the blocks outside the edit", where).c_str());
}

// The committed element bounds follow from the fixture's blocks: one element per edited block, two for the split paragraph.
inline void CheckElementConstants(const std::vector<Step>& typed, const std::vector<Step>& enters)
{
    std::uint64_t most = 0u, enterMost = 0u;
    for (const auto& step : typed)
        most = (std::max)(most, step.bounds.elements);
    for (const auto& step : enters)
        enterMost = (std::max)(enterMost, step.bounds.elements);
    Check(most + 1u == kInsertElements, "FX8's edited block of an insert has one element (kInsertElements stands for it plus the root)");
    Check(enterMost + 1u == kEnterElements, "FX8's Enter splits a paragraph into two elements (kEnterElements stands for them plus the root)");
}

// The fixture's edits at both scales: the 100 one-character inserts at each site, and the Enter presses after the prose
// phase's inserts, with each step's bounds.
struct ReplaySet
{
    std::vector<Step> prose, fence, table, enter;
};
inline ReplaySet ReplayFx8(const PerformanceFixtures::Fx8::DocumentShape& shape, std::string_view shapeName)
{
    const auto text  = PerformanceFixtures::Fx8::BuildSource(shape);
    const auto sites = SitesOf(shape, text);
    ReplaySet set;
    set.prose = Replay(text, Typing(sites.prose, kInserts));
    set.fence = Replay(text, Typing(sites.fence, kInserts));
    set.table = Replay(text, Typing(sites.table, kInserts));
    set.enter = Replay(text, Enters(sites.prose, PerformanceFixtures::Fx8::kProseInserts, PerformanceFixtures::Fx8::kEnters));
    HoldReplay(shapeName, "prose", set.prose);
    HoldReplay(shapeName, "fence", set.fence);
    HoldReplay(shapeName, "next to the table", set.table);
    HoldReplay(shapeName, "enter", set.enter);
    CheckElementConstants(set.prose, set.enter);
    return set;
}

// The fixture through the editor: every measured step of each phase held to the bounds of the replay's step.
inline void HoldEditorRun(const PerformanceFixtures::Variant& variant, const ReplaySet& set)
{
    const auto run = PerformanceFixtures::RunEmbedded(PerformanceFixtures::Fx8::kDefinition, variant);
    struct Phase
    {
        std::string_view name;
        const std::vector<Step>* replay;
    };
    for (const auto& phase :
         {Phase{"prose-insert", &set.prose}, Phase{"enter", &set.enter}, Phase{"fence-insert", &set.fence}, Phase{"table-insert", &set.table}})
    {
        const auto& steps = run.Phase(phase.name).steps;
        Check(steps.size() <= phase.replay->size(), "the replay covers every measured step of the fixture's phase");
        std::vector<StepBounds> bounds;
        std::vector<DxUi::Detail::WorkCounters> works;
        for (std::size_t step = 0u; step < steps.size() && step < phase.replay->size(); ++step)
        {
            works.push_back(steps[step].work);
            bounds.push_back((*phase.replay)[step].bounds);
        }
        HoldAll(std::format("FX8 {} {} (editor)", variant.name, phase.name), bounds, works);
    }
    const auto arrows = PerformanceFixtures::Summarize(run.Phase("arrow"), "rich.elementsBuilt");
    Check(arrows.maximum == 0u, "FX8 arrow keys build no semantic element");
}

inline void TestFx8RebuildsOnlyTheEditedBlock()
{
    using namespace PerformanceFixtures::Fx8;
    for (const auto* shape : {&kSmallShape, &kFullShape})
    {
        const bool full                  = shape == &kFullShape;
        const std::string_view shapeName = full ? "full" : "default";
        const auto set                   = ReplayFx8(*shape, shapeName);
#ifdef _DEBUG
        if (full)
        {
            std::cout << "  FX8 full through the editor: Release only (about 70 s in Debug); the replay above is its Debug run\n";
            continue;
        }
#endif
        HoldEditorRun(kVariants[full ? 1u : 0u], set);
    }
    // Negative control of the sharing line: a builder that publishes a copy of every body it would share (the same values)
    // fails it at every step.
    {
        const auto text                                      = BuildSource(kSmallShape);
        const auto sites                                     = SitesOf(kSmallShape, text);
        DxUi::RichText::Detail::testSemanticCopySharedBodies = 1u;
        const auto steps                                     = Replay(text, Typing(sites.prose, 3u));
        DxUi::RichText::Detail::testSemanticCopySharedBodies = 0u;
        std::size_t failing                                  = 0u;
        for (const auto& step : steps)
            failing += step.notShared != 0u ? 1u : 0u;
        std::cout << std::format("  negative control (bodies copied): {} of {} steps fail the sharing line\n", failing, steps.size());
        Check(failing == steps.size() && ! steps.empty(), "a builder that copies shared bodies fails the sharing line at every step");
    }
}
} // namespace SemanticProjectionFx8
