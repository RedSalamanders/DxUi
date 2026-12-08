#pragma once
// Crisp geometry (plan item W5.13) on the embedded view, WARP: the shared hairline walk (Support.Tests.CrispGeometry.h) at
// 100, 125, 150 and 175%, in Light and High Contrast. `DxUi.EmbeddedTests.exe --test-crisp-geometry` runs it alone.
#include "Embedded.Tests.IncrementalParity.h"
#include "Support.Tests.CrispGeometry.h"

namespace CrispGeometryTests
{
inline void TestEmbeddedHairlinesAreWholeDevicePixels(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispGeometry::RunCrispHairlines<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

inline void TestEmbeddedTranslationSnapsY(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispGeometry::RunSnappedTranslation<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestEmbeddedHairlinesAreWholeDevicePixels(gpu);
    TestEmbeddedTranslationSnapsY(gpu);
}
} // namespace CrispGeometryTests
