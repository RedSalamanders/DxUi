#pragma once
// Crisp geometry (plan item W5.13) on the embedded view, WARP: the shared hairline walk (Support.Tests.CrispGeometry.h) at
// 100, 125, 150 and 175%, in Light and High Contrast, and a card sliding in fractional steps (Embedded.Tests.CrispMotion.h).
// `DxUi.EmbeddedTests.exe --test-crisp-geometry` runs it alone.
#include "Embedded.Tests.IncrementalParity.h"
#include "Support.Tests.CrispGeometry.h"

#include "Embedded.Tests.CrispGrid.h"
#include "Embedded.Tests.CrispMotion.h"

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

// M1: a card sliding by fractional steps, vertically and diagonally, keeps a whole border row and its text's rows, in pixels.
inline void TestEmbeddedSlidingCardKeepsTextOnItsBorder(GraphicsFixture& gpu)
{
    const auto make = [&] { return std::make_unique<EmbeddedParity::EmbeddedParityScene>(gpu.device.get()); };
    CrispMotion::RunSlidingCardKeepsTextOnItsBorder<EmbeddedParity::EmbeddedParityScene>(make, "embedded");
}

inline void RunAll(GraphicsFixture& gpu)
{
    TestEmbeddedHairlinesAreWholeDevicePixels(gpu);
    TestEmbeddedSlidingCardKeepsTextOnItsBorder(gpu);
    TestEmbeddedTranslationSnapsY(gpu);
    CrispGridTests::RunAll(gpu); // L1 to L4 (Embedded.Tests.CrispGrid.h)
}
} // namespace CrispGeometryTests
