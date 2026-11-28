#pragma once
// W7.1 part 2: reads of held publications from other threads, as UI Automation makes them (UI_InputAndAccessibility: a
// client's calls to a native window run off the owner thread and read the published snapshot). The owner thread parses and
// builds seeded edits with one persistent parser and builder, as the editor does, and publishes each revision; two reader
// threads take the latest publications, keep some of them past later edits, and read every value through the public
// accessors (flattened to revision-5 shapes) and the coordinate queries. Each held publication must read exactly what it
// read when it was published, however many revisions later, and after the owner and the other reader released it. The
// publications hold no mutable state, so this guards that invariant rather than a lock; run it in ASan Debug to catch a
// read of storage a later revision freed or rewrote.
// Included by Embedded.Tests.Embedded.cpp; uses its Check.
#include "Support.Tests.Revision5Shapes.h"
#include "Support.Tests.SemanticProjection.h"

#include <DxUi/MarkdownSyntax.h>
#include <DxUi/RichSemanticDocument.h>

#include <atomic>
#include <format>
#include <iostream>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace SemanticConcurrentReads
{
using namespace DxUi::RichText;

struct Publication
{
    std::shared_ptr<const MarkdownSyntax> syntax;
    std::shared_ptr<const SemanticDocument> document;
    std::uint64_t syntaxHash{}, documentHash{};
};

// Every coordinate query at a spread of offsets; the result is folded into a digest so the reads cannot be optimized away
// and a held publication must give the same digest every time.
inline std::uint64_t QueryDigest(const SemanticDocument& document)
{
    Revision5Shapes::Digest digest;
    const auto& map          = document.Map();
    const auto sourceLength  = map.Source().size();
    const auto displayLength = map.Display().size();
    const auto step          = [](std::size_t length) { return length / 37u + 1u; };
    for (std::size_t offset = 0u; offset <= sourceLength; offset += step(sourceLength))
        for (const auto affinity : {MappingAffinity::Leading, MappingAffinity::Trailing})
        {
            std::size_t output{};
            digest.Value(map.TryToDisplay(offset, affinity, output));
            digest.Value(output);
        }
    for (std::size_t offset = 0u; offset <= displayLength; offset += step(displayLength))
        for (const auto affinity : {MappingAffinity::Leading, MappingAffinity::Trailing})
        {
            std::size_t output{};
            digest.Value(map.TryToSource(offset, affinity, output));
            digest.Value(output);
            digest.Value(map.TrySnapDisplayBoundary(offset, affinity, output));
            digest.Value(output);
        }
    std::vector<MarkdownRange> ranges;
    if (map.TrySourceRanges({0u, displayLength}, ranges) == SourceResult::Success)
        for (const auto& range : ranges)
            digest.Value(range);
    for (const auto& element : document.Elements())
        digest.Value(std::wstring_view(element.name));
    return digest.value;
}

inline void TestHeldPublicationsReadTheSameFromOtherThreads()
{
#ifdef _DEBUG
    constexpr std::size_t kEdits = 300u;
#else
    constexpr std::size_t kEdits = 2000u;
#endif
    std::mutex mutex;
    std::vector<Publication> latest; // The last few publications, newest last.
    std::atomic<bool> done{false};
    std::atomic<std::uint64_t> reads{0u}, mismatches{0u};
    const auto reader = [&](std::uint64_t seed)
    {
        SemanticProjectionTests::Random random{seed};
        std::vector<std::pair<Publication, std::uint64_t>> held; // Kept past later edits, with their query digest.
        while (! done.load(std::memory_order_acquire))
        {
            Publication taken;
            {
                std::lock_guard lock(mutex);
                if (latest.empty())
                    continue;
                taken = latest[random.Below(latest.size())];
            }
            const auto queries = QueryDigest(*taken.document);
            if (Revision5Shapes::Hash(*taken.syntax) != taken.syntaxHash || Revision5Shapes::Hash(*taken.document) != taken.documentHash)
                mismatches.fetch_add(1u, std::memory_order_relaxed);
            held.emplace_back(std::move(taken), queries);
            // Read a held one again, possibly many revisions old, then sometimes drop it.
            const auto index    = random.Below(held.size());
            auto& [old, digest] = held[index];
            if (Revision5Shapes::Hash(*old.syntax) != old.syntaxHash || Revision5Shapes::Hash(*old.document) != old.documentHash ||
                QueryDigest(*old.document) != digest)
                mismatches.fetch_add(1u, std::memory_order_relaxed);
            if (held.size() > 24u || random.Below(3u) == 0u)
                held.erase(held.begin() + static_cast<std::ptrdiff_t>(index));
            reads.fetch_add(1u, std::memory_order_relaxed);
        }
        for (const auto& [old, digest] : held)
            if (Revision5Shapes::Hash(*old.syntax) != old.syntaxHash || Revision5Shapes::Hash(*old.document) != old.documentHash ||
                QueryDigest(*old.document) != digest)
                mismatches.fetch_add(1u, std::memory_order_relaxed);
    };
    std::thread first(reader, 0x71A0'0001u), second(reader, 0x71A0'0002u);
    SemanticProjectionTests::Random random{0x71A0'0000u};
    std::wstring text = SemanticProjectionTests::RichBase();
    MarkdownParser parser;
    SemanticBuilder builder;
    std::size_t published = 0u;
    for (std::size_t edit = 0u; edit <= kEdits; ++edit)
    {
        if (edit)
        {
            const auto at = SemanticProjectionTests::Boundary(text, random.Below(text.size() + 1u));
            if (random.Below(3u) == 0u && text.size() > 8u)
                text.erase(at, SemanticProjectionTests::Boundary(text, at + 1u + random.Below(8u)) - at);
            else
                text.insert(at, SemanticProjectionTests::Snippet(random, false));
            if (text.size() > 12000u)
                text.erase(SemanticProjectionTests::Boundary(text, text.size() / 2u),
                           SemanticProjectionTests::Boundary(text, text.size() / 2u + 4000u) - SemanticProjectionTests::Boundary(text, text.size() / 2u));
        }
        parser.Begin(text, edit + 1u, MarkdownProfile::RichMarkdown);
        while (parser.HasPendingPreparation())
            parser.Advance(4096u);
        Publication publication;
        publication.syntax   = parser.Published();
        publication.document = SemanticProjectionTests::CompleteBuild(builder, publication.syntax, 1u + random.Below(64u));
        if (! publication.syntax || ! publication.document)
            continue;
        publication.syntaxHash   = Revision5Shapes::Hash(*publication.syntax);
        publication.documentHash = Revision5Shapes::Hash(*publication.document);
        ++published;
        std::lock_guard lock(mutex);
        latest.push_back(std::move(publication));
        if (latest.size() > 4u)
            latest.erase(latest.begin());
    }
    {
        std::lock_guard lock(mutex);
        latest.clear(); // The owner releases everything; only the readers' held copies remain.
    }
    done.store(true, std::memory_order_release);
    first.join();
    second.join();
    std::cout << std::format("  W7.1 concurrent reads: {} publications, {} reads on two threads, {} mismatches\n", published, reads.load(), mismatches.load());
    Check(published > kEdits / 2u, "the owner publishes most edits");
    Check(reads.load() > 0u, "the reader threads read held publications");
    Check(mismatches.load() == 0u, "a held publication reads the same from any thread, however many revisions later");
}
} // namespace SemanticConcurrentReads
