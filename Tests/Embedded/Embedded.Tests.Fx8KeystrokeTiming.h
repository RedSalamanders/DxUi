#pragma once
// A measurement, not a check (plan item W7.1): FX8 full through the editor (RichTextEditor, WARP, embedded host), with layout
// and paint, after the fixture's phases: 60 more one-character prose inserts, each with every preparation turn it takes,
// timed one by one, and the work counters of all 60. Run alone (`DxUi.EmbeddedTests.exe --measure-fx8-keystroke`); the time
// on a shared machine is an indication only. Uses only the fixture runner, so the same file builds against older trees.
#include "Embedded.Tests.PerformanceFixtureFx8.h"
#include "Embedded.Tests.PerformanceFixtures.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <iostream>
#include <string_view>
#include <vector>

namespace Fx8KeystrokeTiming
{
inline void Measure()
{
    using namespace PerformanceFixtures;
    const auto& definition = Fx8::kDefinition;
    std::size_t prose      = 0u;
    while (prose < definition.phases.size() && std::string_view(definition.phases[prose].name) != "prose-insert")
        ++prose;
    Check(prose < definition.phases.size(), "FX8 has a prose-insert phase");
    RunOptions options;
    options.afterPhases = [&](EmbeddedInstance& instance, GraphicsFixture& gpu)
    {
        constexpr std::size_t kKeystrokes = 60u;
        std::vector<double> milliseconds;
        const DxUi::Detail::WorkCounterScope scope;
        for (std::size_t step = 0u; step < kKeystrokes; ++step)
        {
            const auto start = std::chrono::steady_clock::now();
            instance.Step(prose, 1000u + step);
            HRESULT framed = instance.Frame(gpu);
            for (std::size_t turn = 1u; SUCCEEDED(framed) && instance.View().NeedsPreparation() && turn < 4096u; ++turn)
                framed = instance.Frame(gpu);
            Hr(framed, "FX8 keystroke frame");
            milliseconds.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
        const auto work = scope.Delta();
        std::string each;
        for (const auto ms : milliseconds)
            each += std::format(" {:.3f}", ms);
        std::ranges::sort(milliseconds);
        double sum = 0.0;
        for (const auto ms : milliseconds)
            sum += ms;
#ifdef _DEBUG
        const char* configuration = "Debug";
#else
        const char* configuration = "Release";
#endif
        std::cout << std::format("FX8KEYSTROKE {} full, {} prose inserts with layout and paint: median {:.3f} ms, mean {:.3f} ms, min {:.3f} ms, "
                                 "quartiles {:.3f} and {:.3f} ms, max {:.3f} ms; per insert elementsBuilt {:.1f}, displayUnitsWritten {:.1f}, "
                                 "semanticBytesCopied {:.0f}, markdownSourceUnitsCopied {:.1f}, preparationTurns {:.1f}, paintExecutions {:.1f}, "
                                 "textLayoutCacheMisses {:.1f}\nFX8KEYSTROKE-EACH{}\n",
                                 configuration,
                                 kKeystrokes,
                                 milliseconds[kKeystrokes / 2u],
                                 sum / static_cast<double>(kKeystrokes),
                                 milliseconds.front(),
                                 milliseconds[kKeystrokes / 4u],
                                 milliseconds[(3u * kKeystrokes) / 4u],
                                 milliseconds.back(),
                                 static_cast<double>(work.rich.elementsBuilt) / kKeystrokes,
                                 static_cast<double>(work.rich.displayUnitsWritten) / kKeystrokes,
                                 static_cast<double>(work.rich.semanticBytesCopied) / kKeystrokes,
                                 static_cast<double>(work.rich.markdownSourceUnitsCopied) / kKeystrokes,
                                 static_cast<double>(work.rich.preparationTurns) / kKeystrokes,
                                 static_cast<double>(work.frame.paintExecutions) / kKeystrokes,
                                 static_cast<double>(work.text.textLayoutCacheMisses) / kKeystrokes,
                                 each)
                  << std::flush;
    };
    static_cast<void>(RunEmbedded(definition, Fx8::kVariants[1], options));
}
} // namespace Fx8KeystrokeTiming
