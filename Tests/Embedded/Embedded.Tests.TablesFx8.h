#pragma once
// W7.5 gate on FX8 (plan item W7.5, tables), through the editor on the embedded host, on the fixture's rendered variants:
// "default" (Subtle presentation: the 25x5 table's columns are measured) and "plain" (Default presentation: columns share
// the width equally, nothing is measured).
//   - Subtle: table layouts (width-independent column measurements and drawn cells) created per one-character insert or
//     Enter outside the table: 0 (rich.tableProbeLayouts + rich.tableCellLayouts);
//   - Subtle and Default: source units compared to decide the table's reuse per such edit: at most the table's length
//     (rich.tableReuseUnitsCompared);
//   - Subtle: width-independent measurements per width step: 0 (only the drawn cells are laid again).
// The full variants (a 200x5 table, receipt only, too heavy for the ordinary suites) run through the same function when a
// run asks for them: DXUI_FX8_TABLES_FULL=1 adds them, DXUI_FX8_TABLES_VARIANT=<name> runs that variant alone. Every
// variant run is printed before any clause is checked.
// Included by Embedded.Tests.Embedded.cpp after Embedded.Tests.PerformanceFixtures.h; uses its Check.
#include "Embedded.Tests.PerformanceFixtures.h"

#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>

namespace TablesFx8
{
// The table's source length in the fixture's document: from its header row to the end of its last row.
inline size_t TableLength(const PerformanceFixtures::Fx8::DocumentShape& shape)
{
    const std::wstring source = PerformanceFixtures::Fx8::BuildSource(shape);
    const size_t first        = source.find(L"| Name |");
    const size_t last         = source.find(L"\n\n", first);
    Check(first != std::wstring::npos && last != std::wstring::npos, "FX8 holds its table");
    return last + 1u - first;
}

struct Verdict
{
    bool measuredAgain = false, comparedTooMuch = false, cellsLaid = false, resizeLaidNoCell = false, warmWrong = false;
};

inline void RunVariant(const PerformanceFixtures::Variant& variant, Verdict& verdict)
{
    const auto& definition  = PerformanceFixtures::Fx8::kDefinition;
    const bool subtle       = PerformanceFixtures::Fx8::PresentationOf(variant) == PerformanceFixtures::Fx8::Presentation::Semantic;
    const size_t tableUnits = TableLength(PerformanceFixtures::Fx8::ShapeOf(variant));
    const auto run          = PerformanceFixtures::RunEmbedded(definition, variant);
    {
        const auto summarize = [&](std::string_view counter) { return PerformanceFixtures::Summarize(run.Phase("warm"), counter); };
        const auto probes = summarize("rich.tableProbeLayouts"), cells = summarize("rich.tableCellLayouts");
        std::cout << "  FX8 " << variant.name << " warm: table measurements " << probes.total << ", table cell layouts " << cells.total << " (table "
                  << tableUnits << " source units)\n";
        // The first preparation lays the cells; only the Subtle presentation measures the columns.
        verdict.warmWrong = verdict.warmWrong || cells.total == 0u || (subtle ? probes.total == 0u : probes.total != 0u);
    }
    for (const std::string_view phase : {"prose-insert", "enter", "arrow", "fence-insert", "table-insert", "formula-insert", "resize"})
    {
        const auto summarize = [&](std::string_view counter) { return PerformanceFixtures::Summarize(run.Phase(phase), counter); };
        const auto probes = summarize("rich.tableProbeLayouts"), cells = summarize("rich.tableCellLayouts"),
                   compared = summarize("rich.tableReuseUnitsCompared");
        std::cout << "  FX8 " << variant.name << ' ' << phase << " per step (max): table measurements " << probes.maximum << ", table cell layouts "
                  << cells.maximum << ", table units compared " << compared.maximum << " (total " << probes.total << ", " << cells.total << " and "
                  << compared.total << ")\n";
        verdict.measuredAgain   = verdict.measuredAgain || probes.maximum != 0u;
        verdict.comparedTooMuch = verdict.comparedTooMuch || compared.maximum > tableUnits;
        if (phase != "resize" && subtle)
            verdict.cellsLaid = verdict.cellsLaid || cells.maximum != 0u;
        if (phase == "resize" && subtle)
            verdict.resizeLaidNoCell = verdict.resizeLaidNoCell || cells.minimum == 0u;
    }
}

inline void TestFx8TableWorkPerEdit()
{
    const auto environment = [](const char* name)
    {
        char* value = nullptr;
        size_t size = 0u;
        std::string result;
        if (_dupenv_s(&value, &size, name) == 0 && value)
            result = value;
        std::free(value);
        return result;
    };
    const std::string alone = environment("DXUI_FX8_TABLES_VARIANT");
    const bool full         = environment("DXUI_FX8_TABLES_FULL") == "1";
    Verdict verdict;
    for (const auto& variant : PerformanceFixtures::Fx8::kVariants)
    {
        const auto presentation = PerformanceFixtures::Fx8::PresentationOf(variant);
        if (presentation != PerformanceFixtures::Fx8::Presentation::Semantic && presentation != PerformanceFixtures::Fx8::Presentation::Plain)
            continue;
        if (alone.empty() ? variant.receiptOnly && ! full : variant.name != alone)
            continue;
        RunVariant(variant, verdict);
    }
    Check(! verdict.warmWrong, "the first FX8 preparation lays the table's cells, and only the Subtle presentation measures its columns");
    Check(! verdict.measuredAgain, "an FX8 step after the first preparation measures no table cell again: edits outside the table and width steps (W7.5)");
    Check(! verdict.comparedTooMuch, "an FX8 step compares at most the table's length to reuse it (W7.5)");
    Check(! verdict.cellsLaid, "an FX8 edit outside the table lays no table cell (W7.5)");
    Check(! verdict.resizeLaidNoCell, "an FX8 width step lays the table's drawn cells again at their new widths");
}
} // namespace TablesFx8
